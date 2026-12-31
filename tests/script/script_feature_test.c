/* badger/script.h, features (decision 0009): the catalog, grants, the
 * FeatureMissing a name of a feature not granted raises, and the console
 * feature's streams, ARGV and exit, over a console the test records. */
#include "badger/test.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/script.h"
#include "badger/str.h"
#include "badger/vfs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---------------------------------------------------------------------------
 * A console the test feeds and reads.
 * ------------------------------------------------------------------------- */

typedef struct recorded
{
    char *output;
    char *error;
    /* What it gives as input, a few bytes a read, so lines span reads. */
    const char *input;
    size_t given;
    size_t piece;
    bool refuses_writes;
    size_t flushes;
} recorded;

static bool recorded_write(void *context, tb_script_stream stream, const char *bytes, size_t length)
{
    recorded *console = (recorded *)context;
    if (console->refuses_writes)
    {
        return false;
    }
    char **text = stream == TB_SCRIPT_ERROR ? &console->error : &console->output;
    char *longer = tb_fmt_string(NULL, "%s%.*s", *text, (int)length, bytes);
    tb_str_free(NULL, *text);
    *text = longer;
    return true;
}

static bool recorded_read(void *context, char *bytes, size_t capacity, size_t *length)
{
    recorded *console = (recorded *)context;
    size_t left = tb_str_length(console->input) - console->given;
    size_t take = left < console->piece ? left : console->piece;
    take = take < capacity ? take : capacity;
    for (size_t index = 0; index < take; index++)
    {
        bytes[index] = console->input[console->given + index];
    }
    console->given += take;
    *length = take;
    return true;
}

static bool recorded_flush(void *context)
{
    recorded *console = (recorded *)context;
    console->flushes += 1;
    return true;
}

typedef struct feature_fixture
{
    tb_vfs *vfs;
    tb_script *script;
    recorded console;
    tb_script_console functions;
} feature_fixture;

static const char *const console_feature[] = {"console"};
static const char *const feature_arguments[] = {"build", "--fast", "\xc3\xa9t\xc3\xa9"};

/* A state granted `features`, reading `input`. */
static void feature_start(feature_fixture *fixture, const char *const *features, size_t count,
                          const char *input)
{
    fixture->vfs = tb_vfs_create(NULL);
    fixture->console.output = tb_str_dup(NULL, "");
    fixture->console.error = tb_str_dup(NULL, "");
    fixture->console.input = input;
    fixture->console.piece = 3;
    fixture->functions = TB_LITERAL(tb_script_console){recorded_write, recorded_read,
                                                       recorded_flush, &fixture->console};
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = fixture->vfs;
    config.features = features;
    config.feature_count = count;
    config.console = &fixture->functions;
    config.arguments = feature_arguments;
    config.argument_count = TB_TEST_COUNT_OF(feature_arguments);
    TB_TEST_REQUIRE_UINT(tb_script_create(&config, &fixture->script), ==, TB_SCRIPT_OK);
}

static void feature_stop(feature_fixture *fixture)
{
    tb_script_destroy(fixture->script);
    tb_vfs_destroy(fixture->vfs);
    tb_str_free(NULL, fixture->console.output);
    tb_str_free(NULL, fixture->console.error);
}

static tb_script_result feature_eval(feature_fixture *fixture, const char *source)
{
    return tb_script_eval(fixture->script, "(test)", source, tb_str_length(source));
}

/* Ruby that must run without raising. */
static void feature_expect(feature_fixture *fixture, const char *source)
{
    tb_script_result result = feature_eval(fixture, source);
    if (result != TB_SCRIPT_OK)
    {
        TB_TEST_CONTEXT("%s: %s: %s", source, tb_script_last_error(fixture->script)->class_name,
                        tb_script_last_error(fixture->script)->message);
    }
    TB_TEST_EXPECT_UINT(result, ==, TB_SCRIPT_OK);
}

/* Ruby that must raise an exception of a class. */
static void feature_raises(feature_fixture *fixture, const char *source, const char *class_name)
{
    TB_TEST_CONTEXT("%s", source);
    TB_TEST_EXPECT_UINT(feature_eval(fixture, source), ==, TB_SCRIPT_RAISED);
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture->script)->class_name, ==, class_name);
}

#define FEATURE_REQUIRE_CONSOLE()                                                                  \
    if (!tb_script_feature_find("console")->compiled)                                              \
    {                                                                                              \
        TB_TEST_SKIP("this build does not carry the console feature");                             \
        return;                                                                                    \
    }

/* ---------------------------------------------------------------------------
 * The catalog and grants.
 * ------------------------------------------------------------------------- */

TB_TEST(script_feature, the_catalog_names_each_feature_once)
{
    /* console is the first feature, and every feature is found by its name. */
    TB_TEST_REQUIRE_UINT(tb_script_feature_count(), >=, 1);
    const tb_script_feature *console = tb_script_feature_find("console");
    TB_TEST_REQUIRE_POINTER(console, !=, NULL);
    TB_TEST_EXPECT_STRING(console->version, ==, "0.1.0");
    TB_TEST_EXPECT_UINT(console->need_count, ==, 0);
    for (size_t index = 0; index < tb_script_feature_count(); index++)
    {
        const tb_script_feature *feature = tb_script_feature_at(index);
        TB_TEST_EXPECT_POINTER(tb_script_feature_find(feature->name), ==, feature);
        TB_TEST_EXPECT(feature->summary[0] != '\0');
    }
    TB_TEST_EXPECT_POINTER(tb_script_feature_find("files"), ==, NULL);
}

TB_TEST(script_feature, grants_are_checked_before_a_state_is_made)
{
    const char *culprit = NULL;
    TB_TEST_EXPECT_UINT(tb_script_features_check(NULL, 0, &culprit), ==, TB_SCRIPT_OK);
    TB_TEST_EXPECT_POINTER(culprit, ==, NULL);
    static const char *const unknown[] = {"teleport", "console"};
    TB_TEST_EXPECT_UINT(tb_script_features_check(unknown, 2, &culprit), ==, TB_SCRIPT_INVALID);
    TB_TEST_EXPECT_STRING(culprit, ==, "teleport");
    static const char *const missing[] = {NULL};
    TB_TEST_EXPECT_UINT(tb_script_features_check(missing, 1, NULL), ==, TB_SCRIPT_INVALID);
    TB_TEST_EXPECT_UINT(tb_script_features_check(NULL, 1, NULL), ==, TB_SCRIPT_INVALID);
    tb_script_result console = tb_script_features_check(console_feature, 1, &culprit);
    TB_TEST_EXPECT_UINT(console, ==,
                        tb_script_feature_find("console")->compiled ? TB_SCRIPT_OK
                                                                    : TB_SCRIPT_UNAVAILABLE);

    /* A state is refused what the check refuses. */
    tb_vfs *vfs = tb_vfs_create(NULL);
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = vfs;
    config.features = unknown;
    config.feature_count = 2;
    tb_script *script = NULL;
    TB_TEST_EXPECT_UINT(tb_script_create(&config, &script), ==, TB_SCRIPT_INVALID);
    TB_TEST_EXPECT_POINTER(script, ==, NULL);
    config.features = NULL;
    config.feature_count = 0;
    config.argument_count = 1;
    TB_TEST_EXPECT_UINT(tb_script_create(&config, &script), ==, TB_SCRIPT_INVALID);
    tb_vfs_destroy(vfs);
}

TB_TEST(script_feature, a_feature_not_granted_is_absent_and_raises_feature_missing)
{
    /* Its names are not defined, so a script can ask; using one raises
     * Badger::FeatureMissing, naming the feature and the fix; any other
     * missing name raises what it always did. */
    feature_fixture fixture = {0};
    feature_start(&fixture, NULL, 0, "");
    feature_expect(&fixture, "raise('ARGV') if Object.const_defined?(:ARGV)");
    feature_expect(&fixture, "raise('IO') if Object.const_defined?(:IO)");
    feature_expect(&fixture, "raise('exit') if respond_to?(:exit, true)");
    feature_expect(&fixture, "raise('gets') if respond_to?(:gets, true)");
    static const char *const uses[] = {"ARGV",  "STDOUT.puts(1)", "exit(0)", "gets",
                                       "abort", "warn('x')",      "IO",      "SystemExit"};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(uses); index++)
    {
        feature_raises(&fixture, uses[index], "Badger::FeatureMissing");
    }
    /* The fix it names: granting it, where the build carries it. */
    const char *fix = tb_script_feature_find("console")->compiled
                          ? "add \"console\" to \"features\" in project.json"
                          : "which this build of the engine does not carry";
    TB_TEST_EXPECT(tb_str_find(tb_script_last_error(fixture.script)->message, 0, TB_STR_END, fix) !=
                   TB_STR_NOT_FOUND);
    feature_expect(&fixture, "begin\n  ARGV\nrescue Badger::Error => error\n"
                             "  raise('feature') unless error.feature == 'console'\nend");
    feature_raises(&fixture, "Nowhere", "NameError");
    feature_raises(&fixture, "nowhere(1)", "NoMethodError");
    feature_raises(&fixture, "1.nowhere", "NoMethodError");
    /* What a script defines for itself is its own. */
    feature_expect(&fixture, "class Shell\n  def method_missing(name, *arguments)\n"
                             "    name\n  end\nend\nraise('own') unless Shell.new.exit == :exit");
    /* Without the console, puts writes to the log, as it always did. */
    feature_expect(&fixture, "puts('to the log')");
    TB_TEST_EXPECT_STRING(fixture.console.output, ==, "");
    feature_stop(&fixture);
}

/* ---------------------------------------------------------------------------
 * The console.
 * ------------------------------------------------------------------------- */

TB_TEST(script_feature, the_console_writes_the_real_streams)
{
    FEATURE_REQUIRE_CONSOLE();
    feature_fixture fixture = {0};
    feature_start(&fixture, console_feature, 1, "");
    feature_expect(&fixture, "puts('one', [2, [3]], nil)");
    feature_expect(&fixture, "puts");
    feature_expect(&fixture, "print('a', 1, :b)");
    feature_expect(&fixture, "raise('p') unless p(1, 'two') == [1, 'two']");
    feature_expect(&fixture, "raise('write') unless $stdout.write('ab', 'c') == 3");
    feature_expect(&fixture, "STDOUT << 'x' << 'y' << \"\\n\"");
    feature_expect(&fixture, "puts(\"ends\\n\")");
    TB_TEST_EXPECT_STRING(fixture.console.output, ==,
                          "one\n2\n3\n\n\na1b1\n\"two\"\nabcxy\nends\n");
    feature_expect(&fixture, "STDERR.puts('error')");
    feature_expect(&fixture, "warn('careful', 'now')");
    feature_expect(&fixture, "warn");
    TB_TEST_EXPECT_STRING(fixture.console.error, ==, "error\ncareful\nnow\n");
    feature_expect(&fixture, "STDOUT.flush");
    TB_TEST_EXPECT_UINT(fixture.console.flushes, ==, 1);
    feature_expect(&fixture, "raise('fileno') unless [STDIN, STDOUT, STDERR].map(&:fileno) == "
                             "[0, 1, 2]");
    feature_expect(&fixture, "raise('inspect') unless STDERR.inspect == '#<IO:<STDERR>>'");
    feature_expect(&fixture, "raise('globals') unless $stdin.equal?(STDIN) && "
                             "$stderr.equal?(STDERR)");
    feature_raises(&fixture, "STDOUT.gets", "IOError");
    feature_raises(&fixture, "STDIN.puts('x')", "IOError");
    feature_raises(&fixture, "IO.new", "NoMethodError");
    /* A stream that refuses what is written is an IOError. */
    fixture.console.refuses_writes = true;
    feature_raises(&fixture, "puts('lost')", "IOError");
    feature_stop(&fixture);
}

TB_TEST(script_feature, the_console_reads_lines_across_reads)
{
    FEATURE_REQUIRE_CONSOLE();
    feature_fixture fixture = {0};
    feature_start(&fixture, console_feature, 1, "first line\nsecond\n\nlast, unended");
    feature_expect(&fixture, "raise('1') unless gets == \"first line\\n\"");
    feature_expect(&fixture, "raise('2') unless STDIN.gets == \"second\\n\"");
    feature_expect(&fixture, "raise('3') unless $stdin.gets == \"\\n\"");
    feature_expect(&fixture, "raise('4') unless gets == 'last, unended'");
    feature_expect(&fixture, "raise('end') unless gets.nil? && STDIN.read == ''");
    feature_stop(&fixture);

    feature_fixture lines = {0};
    feature_start(&lines, console_feature, 1, "a\nbb\nccc\n");
    feature_expect(&lines, "seen = []\nSTDIN.each_line { |line| seen << line.chomp }\n"
                           "raise(seen.inspect) unless seen == ['a', 'bb', 'ccc']");
    feature_stop(&lines);

    feature_fixture whole = {0};
    feature_start(&whole, console_feature, 1, "all of it\nat once");
    feature_expect(&whole, "raise('read') unless STDIN.read == \"all of it\\nat once\"");
    feature_stop(&whole);
}

TB_TEST(script_feature, argv_is_the_programs_arguments)
{
    FEATURE_REQUIRE_CONSOLE();
    feature_fixture fixture = {0};
    feature_start(&fixture, console_feature, 1, "");
    feature_expect(&fixture,
                   "raise(ARGV.inspect) unless ARGV == ['build', '--fast', \"\\u00e9t\\u00e9\"]");
    /* A tool takes its options from ARGV, as Ruby's do. */
    feature_expect(&fixture, "raise('shift') unless ARGV.shift == 'build' && ARGV.size == 2");
    feature_stop(&fixture);
}

TB_TEST(script_feature, exit_raises_system_exit_with_its_status)
{
    FEATURE_REQUIRE_CONSOLE();
    feature_fixture fixture = {0};
    feature_start(&fixture, console_feature, 1, "");
    static const struct
    {
        const char *source;
        int32_t status;
    } exits[] = {{"exit", 0}, {"exit(true)", 0}, {"exit(false)", 1}, {"exit(3)", 3}, {"abort", 1}};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(exits); index++)
    {
        feature_raises(&fixture, exits[index].source, "SystemExit");
        TB_TEST_EXPECT_INT(tb_script_last_error(fixture.script)->exit_status, ==,
                           exits[index].status);
    }
    feature_raises(&fixture, "abort('it broke')", "SystemExit");
    TB_TEST_EXPECT_INT(tb_script_last_error(fixture.script)->exit_status, ==, 1);
    TB_TEST_EXPECT_STRING(tb_script_last_error(fixture.script)->message, ==, "it broke");
    TB_TEST_EXPECT_STRING(fixture.console.error, ==, "it broke\n");
    feature_raises(&fixture, "exit('soon')", "TypeError");
    /* SystemExit is no StandardError: a bare rescue does not stop it, and
     * rescuing it by name does. */
    feature_raises(&fixture, "begin\n  exit(4)\nrescue => error\n  nil\nend", "SystemExit");
    feature_expect(&fixture, "begin\n  exit(5)\nrescue SystemExit => error\n"
                             "  raise('status') unless error.status == 5 && !error.success?\nend");
    /* Any other error carries no status. */
    feature_raises(&fixture, "raise('plain')", "RuntimeError");
    TB_TEST_EXPECT_INT(tb_script_last_error(fixture.script)->exit_status, ==, 0);
    feature_stop(&fixture);
}

TB_TEST(script_feature, the_standard_console_is_the_process_streams)
{
    /* Its functions are the process's: nothing is read here, since a test's
     * standard input is whatever ran it, and an empty write succeeds. */
    const tb_script_console *console = tb_script_standard_console();
    TB_TEST_REQUIRE_POINTER(console, !=, NULL);
    TB_TEST_EXPECT(console->write_stream(console->context, TB_SCRIPT_OUTPUT, "", 0));
    TB_TEST_EXPECT(console->flush(console->context));
}
