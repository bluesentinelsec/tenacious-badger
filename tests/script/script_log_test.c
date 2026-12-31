/* Badger::Log (docs/logging.md, decision 0020): Ruby's loggers are the
 * engine's, reached by name; a message is one String, made with Ruby's own
 * interpolation; and each failure raises Badger::Log::Error. */
#include "badger/test.h"

#include "script_fixture.h"

#include "badger/fmt.h"
#include "badger/log.h"
#include "badger/script.h"
#include "badger/str.h"
#include "badger/vfs.h"
#include "engine_test.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

/* What a handler was given, each record's text one after another. */
typedef struct heard
{
    char text[4096];
    size_t length;
    bool fail;
} heard;

static bool hear(void *context, const tb_log_record *record, const char *text, size_t length)
{
    heard *const state = (heard *)context;
    (void)record;
    if (state->fail || length >= sizeof(state->text) - state->length)
    {
        return false;
    }
    memcpy(state->text + state->length, text, length);
    state->length += length;
    state->text[state->length] = '\0';
    return true;
}

typedef struct ruby
{
    tb_vfs *vfs;
    tb_script *script;
} ruby;

/* A state over tests/data/script/game, with the tests' checks. */
static ruby ruby_start(void)
{
    static const char *const roots[] = {"Game/scripts"};
    ruby started = {tb_vfs_create(NULL), NULL};
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    size_t length = {0};
    const char *check = NULL;
    script_fixture_mount(started.vfs, "game", "Game/scripts");
    config.vfs = started.vfs;
    config.roots = roots;
    config.root_count = 1;
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &started.script), ==, TB_SCRIPT_OK);
    check = script_fixture_text("support/check.rb", &length);
    TB_TEST_REQUIRE(check != NULL);
    TB_TEST_REQUIRE_UINT(tb_script_eval(started.script, "check.rb", check, length), ==,
                         TB_SCRIPT_OK);
    return started;
}

/* The state goes first, releasing the handlers Ruby made; then the loggers. */
static void ruby_stop(ruby *started)
{
    tb_script_destroy(started->script);
    tb_vfs_destroy(started->vfs);
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* Runs Ruby that must succeed, as a file named "check". */
static void ruby_run(const ruby *started, const char *source)
{
    const tb_script_result result =
        tb_script_eval(started->script, "check", source, tb_str_length(source));
    if (result != TB_SCRIPT_OK)
    {
        TB_TEST_CONTEXT("%s: %s", source, tb_script_last_error(started->script)->message);
    }
    TB_TEST_EXPECT_UINT(result, ==, TB_SCRIPT_OK);
}

/* Ruby that must raise Badger::Log::Error, which is a Badger::Error. */
static void ruby_raises(const ruby *started, const char *statement)
{
    char source[1024] = {0};
    (void)tb_fmt_buffer(source, sizeof(source),
                        "raised = nil\n"
                        "begin\n"
                        "  %s\n"
                        "rescue Badger::Log::Error => error\n"
                        "  raised = error\n"
                        "end\n"
                        "Check.that(raised != nil, \"it raised\")\n"
                        "Check.that(raised.is_a?(Badger::Error), \"a Badger::Error\")\n",
                        statement);
    TB_TEST_CONTEXT("%s", statement);
    ruby_run(started, source);
}

/* Each level has its method, the rest go through log(level, message), and a
 * message is made with Ruby's interpolation. */
TB_TEST(script_log, ruby_logs_at_every_level_with_interpolation)
{
    heard state = TB_ZERO;
    ruby started = ruby_start();
    (void)tb_engine_test_log("app.net", hear, &state);
    ruby_run(&started, "log = Badger::Log.get(\"app.net\")\n"
                       "host = \"example.org\"\n"
                       "port = 443\n"
                       "log.debug(\"dialing #{host}\")\n"
                       "log.info(\"connected to #{host} on #{port}\")\n"
                       "log.warning(\"slow\")\n"
                       "log.error(\"lost\")\n"
                       "log.log(:trace, \"detail\")\n"
                       "log.log(:fatal, \"gone\")\n"
                       "log.log(25, \"unnamed\")\n"
                       "Check.that(log.info(\"returns\") == nil, \"nil\")\n");
    TB_TEST_EXPECT_STRING(state.text, ==,
                          "[DEBUG] [app.net] dialing example.org\n"
                          "[INFO] [app.net] connected to example.org on 443\n"
                          "[WARNING] [app.net] slow\n"
                          "[ERROR] [app.net] lost\n"
                          "[TRACE] [app.net] detail\n"
                          "[FATAL] [app.net] gone\n"
                          "[LEVEL 25] [app.net] unnamed\n"
                          "[INFO] [app.net] returns\n");
    ruby_stop(&started);
}

/* A record from Ruby has the Ruby file and line that logged it. */
TB_TEST(script_log, a_ruby_record_has_its_file_and_line)
{
    heard state = TB_ZERO;
    ruby started = ruby_start();
    tb_log *const log = tb_engine_test_log("app", hear, &state);
    tb_log_handler *const handler = tb_log_handler_create(hear, NULL, &state);
    TB_TEST_REQUIRE_UINT(tb_log_clear_handlers(log), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_handler_set_format(handler, "{file}:{line} {message}"), ==,
                         TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(log, handler), ==, TB_LOG_OK);
    tb_log_handler_release(handler);
    ruby_run(&started, "log = Badger::Log.get(\"app\")\n"
                       "\n"
                       "log.info(\"third\")\n");
    TB_TEST_EXPECT_STRING(state.text, ==, "check:3 third\n");
    ruby_stop(&started);
}

/* Custom levels are registered and logged by name, as the engine's are. */
TB_TEST(script_log, custom_levels_are_named_with_symbols)
{
    heard state = TB_ZERO;
    ruby started = ruby_start();
    (void)tb_engine_test_log("app", hear, &state);
    ruby_run(&started, "Check.that(Badger::Log.add_level(25, :audit) == :audit, \"added\")\n"
                       "log = Badger::Log.get(\"app\")\n"
                       "log.log(:audit, \"who did it\")\n"
                       "log.level = :audit\n"
                       "Check.that(log.level == :audit, \"the level\")\n"
                       "Check.that(log.enabled?(:audit), \"audit passes\")\n"
                       "Check.that(!log.enabled?(:info), \"info does not\")\n"
                       "log.info(\"dropped\")\n"
                       "log.level = 26\n"
                       "Check.that(log.level == 26, \"an unnamed level\")\n");
    TB_TEST_EXPECT_STRING(state.text, ==, "[AUDIT] [app] who did it\n");
    TB_TEST_EXPECT_STRING(tb_log_level_name(25), ==, "AUDIT");
    ruby_stop(&started);
}

/* Levels, inheritance and propagation are configured and read from Ruby. */
TB_TEST(script_log, loggers_are_configured_from_ruby)
{
    heard at_root = TB_ZERO;
    ruby started = ruby_start();
    tb_log *const root = tb_log_get("");
    tb_log_handler *const handler = tb_log_handler_create(hear, NULL, &at_root);
    TB_TEST_REQUIRE_UINT(tb_log_clear_handlers(root), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(root, handler), ==, TB_LOG_OK);
    tb_log_handler_release(handler);
    ruby_run(&started, "root = Badger::Log.get(\"\")\n"
                       "Check.that(root.name == \"root\", \"the root's name\")\n"
                       "Check.that(root.level == :debug, \"the root starts at debug\")\n"
                       "Check.that(!root.propagates?, \"the root has no parent\")\n"
                       "http = Badger::Log.get(\"app.net.http\")\n"
                       "Check.that(http.name == \"app.net.http\", \"the name\")\n"
                       "Check.that(http.level == :notset, \"its own level\")\n"
                       "Check.that(http.effective_level == :debug, \"the root's\")\n"
                       "Badger::Log.get(\"app\").level = :warning\n"
                       "Check.that(http.effective_level == :warning, \"app's\")\n"
                       "http.info(\"dropped\")\n"
                       "http.warning(\"kept\")\n"
                       "Badger::Log.get(\"app.net\").propagate = false\n"
                       "Check.that(!Badger::Log.get(\"app.net\").propagates?, \"off\")\n"
                       "http.error(\"stops at app.net\")\n"
                       "root.level = :off\n"
                       "Check.that(root.level == :off, \"off\")\n"
                       "root.info(\"dropped\")\n");
    TB_TEST_EXPECT_STRING(at_root.text, ==, "[WARNING] [app.net.http] kept\n");
    ruby_stop(&started);
}

/* Handlers are made, configured and attached from Ruby; the logger keeps one
 * after Ruby lets it go. */
TB_TEST(script_log, handlers_are_made_and_attached_from_ruby)
{
    ruby started = ruby_start();
    tb_log *const log = tb_log_get("app");
    ruby_run(&started, "log = Badger::Log.get(\"app\")\n"
                       "out = Badger::Log::Handler.stdout\n"
                       "Check.that(out.format == \"[{level}] [{name}] {message}\", \"default\")\n"
                       "Check.that(out.level == :notset, \"default level\")\n"
                       "out.format = \"{level}: {message}\"\n"
                       "Check.that(out.format == \"{level}: {message}\", \"set\")\n"
                       "out.level = :error\n"
                       "Check.that(out.level == :error, \"its level\")\n"
                       "log.add_handler(out)\n"
                       "log.add_handler(Badger::Log::Handler.stderr)\n"
                       "Check.that(log.handler_count == 2, \"two\")\n"
                       "log.remove_handler(out)\n"
                       "Check.that(log.handler_count == 1, \"one\")\n"
                       "log.add_handler(out)\n"
                       "out.flush\n"
                       "log.clear_handlers\n"
                       "Check.that(log.handler_count == 0, \"none\")\n"
                       "log.add_handler(Badger::Log::Handler.stderr)\n");
    TB_TEST_EXPECT_UINT(tb_log_handler_count(log), ==, 1);
    ruby_stop(&started);
}

/* Each failure raises Badger::Log::Error, a Badger::Error. */
TB_TEST(script_log, failures_raise_badger_log_error)
{
    heard state = TB_ZERO;
    ruby started = ruby_start();
    (void)tb_engine_test_log("app", hear, &state);
    ruby_raises(&started, "Badger::Log.get(\"app..net\")");
    ruby_raises(&started, "Badger::Log.get(\"app\").log(:nope, \"x\")");
    ruby_raises(&started, "Badger::Log.get(\"app\").log(:notset, \"x\")");
    ruby_raises(&started, "Badger::Log.get(\"app\").log(1000, \"x\")");
    ruby_raises(&started, "Badger::Log.get(\"app\").level = :nope");
    ruby_raises(&started, "Badger::Log.get(\"app\").level = 5000");
    ruby_raises(&started, "Badger::Log.get(\"app\").level = -1");
    ruby_raises(&started, "Badger::Log.get(\"app\").enabled?(:nope)");
    ruby_raises(&started, "Badger::Log.get(\"app\").info(\"\\xff\")");
    ruby_raises(&started, "Badger::Log.add_level(0, :zero)");
    ruby_raises(&started, "Badger::Log.add_level(25, :notset)");
    ruby_raises(&started, "Badger::Log.add_level(25, :this_name_is_longer_than_the_most_allowed)");
    ruby_raises(&started, "Badger::Log.add_level(25, :audit)\n"
                          "  Badger::Log.add_level(25, :other)");
    ruby_raises(&started, "Badger::Log::Handler.stdout.format = \"{nope}\"");
    ruby_raises(&started, "Badger::Log::Handler.stdout.level = :nope");
    /* What is no logger or handler is Ruby's own TypeError and NoMethodError. */
    ruby_run(&started, "raised = nil\n"
                       "begin\n"
                       "  Badger::Log.get(\"app\").add_handler(1)\n"
                       "rescue TypeError => error\n"
                       "  raised = error\n"
                       "end\n"
                       "Check.that(raised != nil, \"a TypeError\")\n"
                       "raised = nil\n"
                       "begin\n"
                       "  Badger::Log.new\n"
                       "rescue NoMethodError => error\n"
                       "  raised = error\n"
                       "end\n"
                       "Check.that(raised != nil, \"no new\")\n");
    TB_TEST_EXPECT_STRING(state.text, ==, "");
    ruby_stop(&started);
}

/* A handler that fails to write is reported and counted by the engine, and
 * the script carries on: no level method raises for it, and the record
 * still reaches every other handler (decision 0020's addendum). */
TB_TEST(script_log, a_failing_handler_never_raises_into_ruby)
{
    heard broken = TB_ZERO;
    heard working = TB_ZERO;
    ruby started = ruby_start();
    tb_log *const log = tb_engine_test_log("app", hear, &working);
    tb_log_handler *const failing = tb_log_handler_create(hear, NULL, &broken);
    TB_TEST_REQUIRE_UINT(tb_log_handler_set_format(failing, "{message}"), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(log, failing), ==, TB_LOG_OK);
    broken.fail = true;
    ruby_run(&started, "log = Badger::Log.get(\"app\")\n"
                       "log.debug(\"one\")\n"
                       "log.info(\"two\")\n"
                       "log.warning(\"three\")\n"
                       "log.error(\"four\")\n"
                       "log.log(:fatal, \"five\")\n"
                       "out = Badger::Log::Handler.stdout\n"
                       "Check.that(out.failures == 0, \"a new handler has none\")\n");
    TB_TEST_EXPECT_UINT(tb_log_handler_failures(failing), ==, 5);
    TB_TEST_EXPECT_STRING(working.text, ==,
                          "[DEBUG] [app] one\n[INFO] [app] two\n[WARNING] [app] three\n"
                          "[ERROR] [app] four\n[FATAL] [app] five\n");
    broken.fail = false;
    ruby_run(&started, "Badger::Log.get(\"app\").info(\"six\")\n");
    TB_TEST_EXPECT_STRING(broken.text, ==, "six\n");
    tb_log_handler_release(failing);
    ruby_stop(&started);
}
