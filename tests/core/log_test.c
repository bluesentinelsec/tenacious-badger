#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/log.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/thread.h"
#include "tb_test.h"
#include <string.h>

/* Every case ends with tb_log_shutdown(), which frees the loggers it made and
 * puts the module back as it started, so cases are independent. */

/* What a function handler was given: each record's text, one after another. */
typedef struct capture
{
    char bytes[65536];
    size_t length;
    size_t records;
    size_t flushes;
    bool fail_write;
    bool fail_flush;
} capture;

static bool capture_write(void *context, const tb_log_record *record, const char *text,
                          size_t length)
{
    capture *const state = context;
    (void)record;
    if (state->fail_write || length >= sizeof(state->bytes) - state->length)
    {
        return false;
    }
    memcpy(state->bytes + state->length, text, length);
    state->length += length;
    state->bytes[state->length] = '\0';
    state->records++;
    return true;
}

static bool capture_flush(void *context)
{
    capture *const state = context;
    state->flushes++;
    return !state->fail_flush;
}

/* A handler that captures, with a format, attached to `log`; the logger holds
 * the only reference. */
static void capture_on(tb_log *log, capture *state, const char *format)
{
    tb_log_handler *const handler = tb_log_handler_create(capture_write, capture_flush, state);
    TB_TEST_REQUIRE_UINT(tb_log_handler_set_format(handler, format), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(log, handler), ==, TB_LOG_OK);
    (void)tb_log_handler_release(handler);
}

/* The root's standard error handler is replaced, so a case prints nothing. */
static tb_log *quiet_root(void)
{
    tb_log *const root = tb_log_get("");
    TB_TEST_REQUIRE_UINT(tb_log_clear_handlers(root), ==, TB_LOG_OK);
    return root;
}

/* --- levels ----------------------------------------------------------------------- */

/* The defaults are Python's numbers, TRACE and FATAL sit below DEBUG and
 * above ERROR, and each has its name. */
TB_TEST(core_log, the_default_levels_are_numbers_with_names)
{
    static const struct
    {
        tb_log_level level;
        int number;
        const char *name;
    } levels[] = {{TB_LOG_TRACE, 5, "TRACE"},  {TB_LOG_DEBUG, 10, "DEBUG"},
                  {TB_LOG_INFO, 20, "INFO"},   {TB_LOG_WARNING, 30, "WARNING"},
                  {TB_LOG_ERROR, 40, "ERROR"}, {TB_LOG_FATAL, 50, "FATAL"}};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(levels); index++)
    {
        tb_log_level found = TB_LOG_NOTSET;
        TB_TEST_CONTEXT("%s", levels[index].name);
        TB_TEST_EXPECT_INT(levels[index].level, ==, levels[index].number);
        TB_TEST_EXPECT_STRING(tb_log_level_name(levels[index].level), ==, levels[index].name);
        TB_TEST_REQUIRE(tb_log_level_named(levels[index].name, &found));
        TB_TEST_EXPECT_INT(found, ==, levels[index].level);
    }
    TB_TEST_EXPECT_POINTER(tb_log_level_name(25), ==, NULL);
    TB_TEST_EXPECT(!tb_log_level_named("info", &(tb_log_level){0}));
}

/* Out of the box the root is at DEBUG: everything but TRACE passes. */
TB_TEST(core_log, the_default_root_passes_debug_and_above)
{
    tb_log *const root = quiet_root();
    tb_log *const log = tb_log_get("app");
    capture state = {0};
    capture_on(root, &state, "{level} {message}");
    TB_TEST_EXPECT_INT(tb_log_level_of(root), ==, TB_LOG_DEBUG);
    TB_TEST_EXPECT_INT(tb_log_effective_level(log), ==, TB_LOG_DEBUG);
    TB_TEST_EXPECT_UINT(tb_log_log(log, TB_LOG_TRACE, "hidden"), ==, TB_LOG_FILTERED);
    TB_TEST_EXPECT_UINT(tb_log_debug(log, "d %d", 1), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_info(log, "i %d", 2), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_warning(log, "w %d", 3), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_error(log, "e %d", 4), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_log(log, TB_LOG_FATAL, "f %d", 5), ==, TB_LOG_OK);
    TB_TEST_EXPECT_STRING(state.bytes, ==,
                          "DEBUG d 1\nINFO i 2\nWARNING w 3\nERROR e 4\nFATAL f 5\n");
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* A threshold passes its own level and above; OFF passes nothing; a level
 * that is no level is refused, as a record and as a threshold. */
TB_TEST(core_log, thresholds_filter_by_number)
{
    tb_log *const root = quiet_root();
    capture state = {0};
    capture_on(root, &state, "{message}");
    TB_TEST_REQUIRE_UINT(tb_log_set_level(root, TB_LOG_WARNING), ==, TB_LOG_OK);
    TB_TEST_EXPECT(!tb_log_is_enabled(root, TB_LOG_INFO));
    TB_TEST_EXPECT(tb_log_is_enabled(root, TB_LOG_WARNING));
    TB_TEST_EXPECT(tb_log_is_enabled(root, 31));
    TB_TEST_EXPECT_UINT(tb_log_log(root, 29, "no"), ==, TB_LOG_FILTERED);
    TB_TEST_EXPECT_UINT(tb_log_log(root, 30, "yes"), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_set_level(root, TB_LOG_OFF), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_log(root, TB_LOG_LEVEL_MOST, "no"), ==, TB_LOG_FILTERED);
    TB_TEST_REQUIRE_UINT(tb_log_set_level(root, TB_LOG_NOTSET), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_log(root, 1, "all"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_log(root, 0, "no"), ==, TB_LOG_INVALID);
    TB_TEST_EXPECT_UINT(tb_log_log(root, TB_LOG_OFF, "no"), ==, TB_LOG_INVALID);
    TB_TEST_EXPECT_UINT(tb_log_log(root, -1, "no"), ==, TB_LOG_INVALID);
    TB_TEST_EXPECT(!tb_log_is_enabled(root, 0));
    TB_TEST_EXPECT_UINT(tb_log_set_level(root, -1), ==, TB_LOG_INVALID);
    TB_TEST_EXPECT_UINT(tb_log_set_level(root, TB_LOG_OFF + 1), ==, TB_LOG_INVALID);
    TB_TEST_EXPECT_STRING(state.bytes, ==, "yes\nall\n");
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* A program names levels of its own, which then read as any other; a level
 * with no name reads as its number. Shutdown forgets them. */
TB_TEST(core_log, custom_levels_are_registered_by_number_and_name)
{
    tb_log *const root = quiet_root();
    capture state = {0};
    tb_log_level found = TB_LOG_NOTSET;
    capture_on(root, &state, "{level}: {message}");
    TB_TEST_EXPECT_UINT(tb_log_add_level(25, "AUDIT"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_add_level(25, "AUDIT"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_STRING(tb_log_level_name(25), ==, "AUDIT");
    TB_TEST_REQUIRE(tb_log_level_named("AUDIT", &found));
    TB_TEST_EXPECT_INT(found, ==, 25);
    TB_TEST_EXPECT_UINT(tb_log_log(root, 25, "who did %s", "it"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_log(root, 26, "unnamed"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_STRING(state.bytes, ==, "AUDIT: who did it\nLEVEL 26: unnamed\n");
    /* Each number has one name, and each name one number. */
    TB_TEST_EXPECT_UINT(tb_log_add_level(25, "OTHER"), ==, TB_LOG_INVALID);
    TB_TEST_EXPECT_UINT(tb_log_add_level(26, "AUDIT"), ==, TB_LOG_INVALID);
    TB_TEST_EXPECT_UINT(tb_log_add_level(20, "NOTICE"), ==, TB_LOG_INVALID);
    TB_TEST_EXPECT_UINT(tb_log_add_level(21, "INFO"), ==, TB_LOG_INVALID);
    /* Names are upper case, start with a letter, and fit. */
    TB_TEST_EXPECT_UINT(tb_log_add_level(27, "audit"), ==, TB_LOG_INVALID);
    TB_TEST_EXPECT_UINT(tb_log_add_level(27, "9LIVES"), ==, TB_LOG_INVALID);
    TB_TEST_EXPECT_UINT(tb_log_add_level(27, ""), ==, TB_LOG_INVALID);
    TB_TEST_EXPECT_UINT(tb_log_add_level(27, "A-B"), ==, TB_LOG_INVALID);
    TB_TEST_EXPECT_UINT(tb_log_add_level(27, "ABCDEFGHIJKLMNOPQRSTUVWXYZ012345"), ==,
                        TB_LOG_INVALID);
    TB_TEST_EXPECT_UINT(tb_log_add_level(27, "ABCDEFGHIJKLMNOPQRSTUVWXYZ_0123"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_add_level(0, "ZERO"), ==, TB_LOG_INVALID);
    TB_TEST_EXPECT_UINT(tb_log_add_level(TB_LOG_OFF, "OFF"), ==, TB_LOG_INVALID);
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
    TB_TEST_EXPECT_POINTER(tb_log_level_name(25), ==, NULL);
    TB_TEST_EXPECT_STRING(tb_log_level_name(TB_LOG_INFO), ==, "INFO");
}

/* The registry holds a fixed number of a program's levels. */
TB_TEST(core_log, the_level_registry_is_bounded)
{
    for (int index = 0; index < TB_LOG_CUSTOM_LEVEL_MOST; index++)
    {
        char name[16] = {0};
        (void)tb_fmt_buffer(name, sizeof(name), "CUSTOM_%d", index);
        TB_TEST_REQUIRE_UINT(tb_log_add_level(100 + index, name), ==, TB_LOG_OK);
    }
    TB_TEST_EXPECT_UINT(tb_log_add_level(200, "ONE_TOO_MANY"), ==, TB_LOG_TOO_LARGE);
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_add_level(200, "ONE_TOO_MANY"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* --- the hierarchy ------------------------------------------------------------------ */

/* One name is one logger; its ancestors are made with it; the root is "". */
TB_TEST(core_log, loggers_are_found_by_dotted_name)
{
    tb_log *const net = tb_log_get("app.net.http");
    TB_TEST_REQUIRE_POINTER(net, !=, NULL);
    TB_TEST_EXPECT_POINTER(tb_log_get("app.net.http"), ==, net);
    TB_TEST_EXPECT_STRING(tb_log_name(net), ==, "app.net.http");
    TB_TEST_EXPECT_STRING(tb_log_name(tb_log_get("app.net")), ==, "app.net");
    TB_TEST_EXPECT_STRING(tb_log_name(tb_log_get("")), ==, "root");
    TB_TEST_EXPECT_POINTER(tb_log_get("app.ne"), !=, tb_log_get("app.net"));
    TB_TEST_EXPECT_STRING(tb_log_name(tb_log_get("caf\xc3\xa9")), ==, "caf\xc3\xa9");
    TB_TEST_EXPECT_POINTER(tb_log_get("."), ==, NULL);
    TB_TEST_EXPECT_POINTER(tb_log_get(".app"), ==, NULL);
    TB_TEST_EXPECT_POINTER(tb_log_get("app."), ==, NULL);
    TB_TEST_EXPECT_POINTER(tb_log_get("app..net"), ==, NULL);
    TB_TEST_EXPECT_POINTER(tb_log_get("\xff"), ==, NULL);
    {
        char longest[TB_LOG_NAME_MOST + 2] = {0};
        memset(longest, 'a', TB_LOG_NAME_MOST);
        TB_TEST_EXPECT_POINTER(tb_log_get(longest), !=, NULL);
        longest[TB_LOG_NAME_MOST] = 'a';
        TB_TEST_EXPECT_POINTER(tb_log_get(longest), ==, NULL);
    }
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* A logger with no level of its own takes its nearest ancestor's, and
 * follows it when it changes, wherever the change is made. */
TB_TEST(core_log, levels_are_inherited_from_the_nearest_ancestor)
{
    tb_log *const root = tb_log_get("");
    tb_log *const app = tb_log_get("app");
    tb_log *const http = tb_log_get("app.net.http");
    TB_TEST_EXPECT_INT(tb_log_level_of(http), ==, TB_LOG_NOTSET);
    TB_TEST_EXPECT_INT(tb_log_effective_level(http), ==, TB_LOG_DEBUG);
    TB_TEST_REQUIRE_UINT(tb_log_set_level(app, TB_LOG_ERROR), ==, TB_LOG_OK);
    TB_TEST_EXPECT_INT(tb_log_effective_level(http), ==, TB_LOG_ERROR);
    TB_TEST_REQUIRE_UINT(tb_log_set_level(tb_log_get("app.net"), TB_LOG_INFO), ==, TB_LOG_OK);
    TB_TEST_EXPECT_INT(tb_log_effective_level(http), ==, TB_LOG_INFO);
    TB_TEST_REQUIRE_UINT(tb_log_set_level(root, TB_LOG_WARNING), ==, TB_LOG_OK);
    TB_TEST_EXPECT_INT(tb_log_effective_level(http), ==, TB_LOG_INFO);
    TB_TEST_EXPECT_INT(tb_log_effective_level(tb_log_get("other")), ==, TB_LOG_WARNING);
    TB_TEST_REQUIRE_UINT(tb_log_set_level(tb_log_get("app.net"), TB_LOG_NOTSET), ==, TB_LOG_OK);
    TB_TEST_EXPECT_INT(tb_log_effective_level(http), ==, TB_LOG_ERROR);
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
    TB_TEST_EXPECT_INT(tb_log_level_of(tb_log_get("")), ==, TB_LOG_DEBUG);
}

/* A record goes to its logger's handlers, then up to each ancestor's, until
 * a logger that does not propagate; the logger's threshold alone decides
 * whether it goes at all. */
TB_TEST(core_log, records_propagate_to_ancestors_handlers)
{
    tb_log *const root = quiet_root();
    tb_log *const app = tb_log_get("app");
    tb_log *const http = tb_log_get("app.net.http");
    capture at_root = {0};
    capture at_app = {0};
    capture at_http = {0};
    capture_on(root, &at_root, "root {name} {message}");
    capture_on(app, &at_app, "app {name} {message}");
    capture_on(http, &at_http, "http {name} {message}");
    TB_TEST_EXPECT_UINT(tb_log_info(http, "one"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_info(tb_log_get("app.net"), "two"), ==, TB_LOG_OK);
    TB_TEST_EXPECT(tb_log_propagates(app));
    TB_TEST_EXPECT(!tb_log_propagates(root));
    TB_TEST_REQUIRE_UINT(tb_log_set_propagate(app, false), ==, TB_LOG_OK);
    TB_TEST_EXPECT(!tb_log_propagates(app));
    TB_TEST_EXPECT_UINT(tb_log_info(http, "three"), ==, TB_LOG_OK);
    /* The root's level does not stop a record that http's passed. */
    TB_TEST_REQUIRE_UINT(tb_log_set_propagate(app, true), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_set_level(root, TB_LOG_OFF), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_set_level(http, TB_LOG_INFO), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_info(http, "four"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_STRING(at_http.bytes, ==,
                          "http app.net.http one\nhttp app.net.http three\n"
                          "http app.net.http four\n");
    TB_TEST_EXPECT_STRING(at_app.bytes, ==,
                          "app app.net.http one\napp app.net two\napp app.net.http three\n"
                          "app app.net.http four\n");
    TB_TEST_EXPECT_STRING(at_root.bytes, ==,
                          "root app.net.http one\nroot app.net two\nroot app.net.http four\n");
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* --- handlers and formats --------------------------------------------------------- */

/* Each handler has its own level and format; one logger feeds several. */
TB_TEST(core_log, each_handler_has_its_own_level_and_format)
{
    tb_log *const root = quiet_root();
    tb_log *const log = tb_log_get("game.save");
    capture everything = {0};
    capture problems = {0};
    tb_log_handler *const loud = tb_log_handler_create(capture_write, NULL, &problems);
    char format[64] = {0};
    capture_on(log, &everything, "[{level}] {message}");
    TB_TEST_REQUIRE_UINT(tb_log_handler_set_format(loud, "!! {name}: {message} ({level})"), ==,
                         TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_handler_set_level(loud, TB_LOG_WARNING), ==, TB_LOG_OK);
    TB_TEST_EXPECT_INT(tb_log_handler_level(loud), ==, TB_LOG_WARNING);
    TB_TEST_EXPECT_UINT(tb_log_handler_format(loud, format, sizeof(format)), ==, 30);
    TB_TEST_EXPECT_STRING(format, ==, "!! {name}: {message} ({level})");
    TB_TEST_EXPECT_UINT(tb_log_add_handler(root, loud), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_add_handler(root, loud), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_handler_count(root), ==, 1);
    TB_TEST_EXPECT_UINT(tb_log_info(log, "saved slot %d", 2), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_warning(log, "disk %d%% full", 95), ==, TB_LOG_OK);
    TB_TEST_EXPECT_STRING(everything.bytes, ==, "[INFO] saved slot 2\n[WARNING] disk 95% full\n");
    TB_TEST_EXPECT_STRING(problems.bytes, ==, "!! game.save: disk 95% full (WARNING)\n");
    /* Removed, the handler hears no more; released, it is gone. */
    TB_TEST_EXPECT_UINT(tb_log_remove_handler(root, loud), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_remove_handler(root, loud), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_error(log, "lost"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(problems.records, ==, 1);
    (void)tb_log_handler_release(loud);
    (void)tb_log_handler_release(NULL);
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* The default format is `[LEVEL] [name] message`. */
TB_TEST(core_log, a_new_handler_has_the_default_format)
{
    tb_log *const root = quiet_root();
    capture state = {0};
    tb_log_handler *const handler = tb_log_handler_create(capture_write, NULL, &state);
    char format[64] = {0};
    TB_TEST_EXPECT_UINT(tb_log_handler_format(handler, format, sizeof(format)), ==,
                        tb_str_length(TB_LOG_DEFAULT_FORMAT));
    TB_TEST_EXPECT_STRING(format, ==, TB_LOG_DEFAULT_FORMAT);
    TB_TEST_EXPECT_UINT(tb_log_handler_format(handler, format, 4), ==,
                        tb_str_length(TB_LOG_DEFAULT_FORMAT));
    TB_TEST_EXPECT_STRING(format, ==, "[{l");
    TB_TEST_EXPECT_INT(tb_log_handler_level(handler), ==, TB_LOG_NOTSET);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(root, handler), ==, TB_LOG_OK);
    (void)tb_log_handler_release(handler);
    TB_TEST_EXPECT_UINT(tb_log_info(tb_log_get("app.net"), "connected to %s", "example.org"), ==,
                        TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_info(root, "plain"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_STRING(state.bytes, ==,
                          "[INFO] [app.net] connected to example.org\n[INFO] [root] plain\n");
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* Formats name their fields in braces; anything else is refused. */
TB_TEST(core_log, formats_are_checked)
{
    static const char *const valid[] = {"",
                                        "plain",
                                        "{time}{level}{name}{message}{file}{line}{thread}{fields}",
                                        "{{literal}}",
                                        "}}{{",
                                        "caf\xc3\xa9 {message}"};
    static const char *const invalid[] = {
        "{", "}", "{nope}", "{message", "message}", "{{message}", "{level:8}", "\xff", "{}"};
    tb_log_handler *const handler = tb_log_handler_create_stderr();
    for (size_t index = 0; index < TB_TEST_COUNT_OF(valid); index++)
    {
        TB_TEST_CONTEXT("%s", valid[index]);
        TB_TEST_EXPECT(tb_log_format_is_valid(valid[index]));
    }
    for (size_t index = 0; index < TB_TEST_COUNT_OF(invalid); index++)
    {
        TB_TEST_CONTEXT("%s", invalid[index]);
        TB_TEST_EXPECT(!tb_log_format_is_valid(invalid[index]));
        TB_TEST_EXPECT_UINT(tb_log_handler_set_format(handler, invalid[index]), ==, TB_LOG_INVALID);
    }
    (void)tb_log_handler_release(handler);
}

/* Every field, written byte for byte from a record of a known time. */
TB_TEST(core_log, every_field_is_written_as_documented)
{
    const tb_log_record record = {.level = TB_LOG_WARNING,
                                  .level_name = "WARNING",
                                  .name = "app.net",
                                  .message = "slow {reply}",
                                  .length = 12,
                                  .file = "C:\\src\\game/net\\client.c",
                                  .line = 42,
                                  .thread = 7,
                                  .seconds = 1796117405, /* 2026-12-01T09:30:05Z */
                                  .nanoseconds = 123456789};
    char text[256] = {0};
    TB_TEST_EXPECT_UINT(
        tb_log_format_record("{time} {level} {name} {file}:{line} [{thread}] {message} {{x}}",
                             &record, text, sizeof(text)),
        ==, 73);
    TB_TEST_EXPECT_STRING(text, ==,
                          "2026-12-01T09:30:05.123Z WARNING app.net client.c:42 [7] slow {reply} "
                          "{x}");
    /* Truncated to the buffer, the whole length is still told. */
    TB_TEST_EXPECT_UINT(tb_log_format_record("{name}", &record, text, 4), ==, 7);
    TB_TEST_EXPECT_STRING(text, ==, "app");
    TB_TEST_EXPECT_UINT(tb_log_format_record("{name}", &record, NULL, 0), ==, 7);
}

/* Dates far from now: the epoch, a leap day, before 1970, and years that are
 * not four digits wide. */
TB_TEST(core_log, times_are_utc_calendar_dates)
{
    static const struct
    {
        int64_t seconds;
        int32_t nanoseconds;
        const char *text;
    } times[] = {{0, 0, "1970-01-01T00:00:00.000Z"},
                 {951825600, 999999999, "2000-02-29T12:00:00.999Z"},
                 {-1, 0, "1969-12-31T23:59:59.000Z"},
                 {4102444799, 0, "2099-12-31T23:59:59.000Z"},
                 {-62135596800, 0, "0001-01-01T00:00:00.000Z"},
                 {253402300799, 0, "9999-12-31T23:59:59.000Z"},
                 {253402300800, 0, "10000-01-01T00:00:00.000Z"},
                 {-62198755200, 0, "-001-01-01T00:00:00.000Z"}};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(times); index++)
    {
        tb_log_record record = {0};
        char text[64] = {0};
        record.seconds = times[index].seconds;
        record.nanoseconds = times[index].nanoseconds;
        TB_TEST_CONTEXT("%s", times[index].text);
        (void)tb_log_format_record("{time}", &record, text, sizeof(text));
        TB_TEST_EXPECT_STRING(text, ==, times[index].text);
    }
}

/* A record knows where and when it was made, and on which thread. */
TB_TEST(core_log, records_carry_their_source_thread_and_time)
{
    tb_log *const root = quiet_root();
    capture state = {0};
    char expected[128] = {0};
    capture_on(root, &state, "{file}:{line} {thread}");
    const int line = __LINE__ + 1;
    TB_TEST_REQUIRE_UINT(tb_log_info(root, "here"), ==, TB_LOG_OK);
    (void)tb_fmt_buffer(expected, sizeof(expected), "log_test.c:%d %llu\n", line,
                        (unsigned long long)tb_thread_current_id());
    TB_TEST_EXPECT_STRING(state.bytes, ==, expected);
    state = (capture){0};
    TB_TEST_REQUIRE_UINT(tb_log_write(root, TB_LOG_INFO, NULL, 0, "x", 1, NULL, 0), ==, TB_LOG_OK);
    (void)tb_fmt_buffer(expected, sizeof(expected), ":0 %llu\n",
                        (unsigned long long)tb_thread_current_id());
    TB_TEST_EXPECT_STRING(state.bytes, ==, expected);
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

static bool check_the_time(void *context, const tb_log_record *record, const char *text,
                           size_t length)
{
    int64_t *const seconds = context;
    (void)text;
    (void)length;
    *seconds = record->seconds;
    return record->nanoseconds >= 0 && record->nanoseconds < 1000000000;
}

TB_TEST(core_log, records_are_stamped_with_the_current_time)
{
    tb_log *const root = quiet_root();
    int64_t seconds = {0};
    tb_log_handler *const handler = tb_log_handler_create(check_the_time, NULL, &seconds);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(root, handler), ==, TB_LOG_OK);
    (void)tb_log_handler_release(handler);
    TB_TEST_REQUIRE_UINT(tb_log_info(root, "now"), ==, TB_LOG_OK);
    /* After this was written, and before 2100. */
    TB_TEST_EXPECT_INT(seconds, >, 1764547200);
    TB_TEST_EXPECT_INT(seconds, <, 4102444800);
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* The styler wraps the level, and only the level: the seam for color. */
static void bracket_errors(void *context, tb_log_level level, const char **before,
                           const char **after)
{
    size_t *const calls = context;
    (*calls)++;
    if (level >= TB_LOG_ERROR)
    {
        *before = "<";
        *after = ">";
    }
}

TB_TEST(core_log, a_styler_wraps_the_level)
{
    tb_log *const root = quiet_root();
    capture state = {0};
    size_t calls = {0};
    tb_log_handler *const handler = tb_log_handler_create(capture_write, NULL, &state);
    TB_TEST_REQUIRE_UINT(tb_log_handler_set_format(handler, "{level} {message} {level}"), ==,
                         TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_handler_set_styler(handler, bracket_errors, &calls), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(root, handler), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_error(root, "bad"), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_info(root, "fine"), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_handler_set_styler(handler, NULL, NULL), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_error(root, "plain"), ==, TB_LOG_OK);
    (void)tb_log_handler_release(handler);
    TB_TEST_EXPECT_STRING(state.bytes, ==,
                          "<ERROR> bad <ERROR>\nINFO fine INFO\nERROR plain ERROR\n");
    TB_TEST_EXPECT_UINT(calls, ==, 2);
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* A logger holds a bounded number of handlers. */
TB_TEST(core_log, a_logger_holds_a_bounded_number_of_handlers)
{
    tb_log *const log = tb_log_get("many");
    tb_log_handler *handlers[TB_LOG_HANDLER_MOST + 1] = {0};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(handlers); index++)
    {
        handlers[index] = tb_log_handler_create_stdout();
    }
    for (size_t index = 0; index < TB_LOG_HANDLER_MOST; index++)
    {
        TB_TEST_EXPECT_UINT(tb_log_add_handler(log, handlers[index]), ==, TB_LOG_OK);
    }
    TB_TEST_EXPECT_UINT(tb_log_add_handler(log, handlers[TB_LOG_HANDLER_MOST]), ==,
                        TB_LOG_TOO_LARGE);
    TB_TEST_EXPECT_UINT(tb_log_handler_count(log), ==, TB_LOG_HANDLER_MOST);
    TB_TEST_EXPECT_UINT(tb_log_clear_handlers(log), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_handler_count(log), ==, 0);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(handlers); index++)
    {
        (void)tb_log_handler_release(handlers[index]);
    }
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* A handler is freed, and flushed, when its last reference goes: the
 * creator's or the last logger's, whichever is later. Shutdown detaches one
 * its creator still holds, and leaves it to the creator. */
TB_TEST(core_log, handlers_are_freed_with_their_last_reference)
{
    tb_log *const first = tb_log_get("first");
    tb_log *const second = tb_log_get("second");
    capture state = {0};
    tb_log_handler *const handler = tb_log_handler_create(capture_write, capture_flush, &state);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(first, handler), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(second, handler), ==, TB_LOG_OK);
    (void)tb_log_handler_release(handler);
    TB_TEST_REQUIRE_UINT(tb_log_remove_handler(first, handler), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(state.flushes, ==, 0);
    TB_TEST_REQUIRE_UINT(tb_log_info(second, "still here"), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_handler_flush(handler), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(state.flushes, ==, 1);
    TB_TEST_REQUIRE_UINT(tb_log_clear_handlers(second), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(state.flushes, ==, 2);
    TB_TEST_EXPECT_STRING(state.bytes, ==, "[INFO] [second] still here\n");

    state = (capture){0};
    tb_log_handler *const kept = tb_log_handler_create(capture_write, capture_flush, &state);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(first, kept), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(state.flushes, ==, 1);
    TB_TEST_REQUIRE_UINT(tb_log_handler_set_level(kept, TB_LOG_INFO), ==, TB_LOG_OK);
    (void)tb_log_handler_release(kept);
    TB_TEST_EXPECT_UINT(state.flushes, ==, 2);
}

/* A handler that fails makes the record IO, and the others still run; a
 * failed flush is IO too. */
TB_TEST(core_log, a_failing_handler_is_reported_and_the_rest_still_run)
{
    tb_log *const root = quiet_root();
    capture broken = {0};
    capture working = {0};
    tb_log_handler *const handler = tb_log_handler_create(capture_write, capture_flush, &broken);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(root, handler), ==, TB_LOG_OK);
    capture_on(root, &working, "{message}");
    broken.fail_write = true;
    TB_TEST_EXPECT_UINT(tb_log_handler_failures(handler), ==, 0);
    TB_TEST_EXPECT_UINT(tb_log_error(root, "first"), ==, TB_LOG_IO);
    TB_TEST_EXPECT_UINT(tb_log_info(root, "again"), ==, TB_LOG_IO);
    TB_TEST_EXPECT_UINT(tb_log_handler_failures(handler), ==, 2);
    broken.fail_write = false;
    TB_TEST_EXPECT_UINT(tb_log_error(root, "second"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_STRING(working.bytes, ==, "first\nagain\nsecond\n");
    TB_TEST_EXPECT_STRING(broken.bytes, ==, "[ERROR] [root] second\n");
    TB_TEST_EXPECT_UINT(tb_log_handler_failures(handler), ==, 2);
    broken.fail_flush = true;
    TB_TEST_EXPECT_UINT(tb_log_handler_flush(handler), ==, TB_LOG_IO);
    TB_TEST_EXPECT_UINT(tb_log_handler_failures(handler), ==, 3);
    (void)tb_log_handler_release(handler);
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_IO);
}

/* A handler whose last reference goes is flushed and freed there, and that
 * flush may fail. Detaching it, detaching every handler and releasing it
 * each said OK all the same, and only standard error was told. */
TB_TEST(core_log, a_last_flush_that_fails_is_returned_by_what_freed_the_handler)
{
    tb_log *const log = tb_log_get("test.detach");
    capture broken = {.fail_flush = true};
    tb_log_handler *handler = NULL;

    (void)quiet_root();
    TB_TEST_REQUIRE_UINT(tb_log_set_propagate(log, false), ==, TB_LOG_OK);
    /* Detached by its logger, which held the last reference. */
    handler = tb_log_handler_create(capture_write, capture_flush, &broken);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(log, handler), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_handler_release(handler), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(broken.flushes, ==, 0);
    TB_TEST_EXPECT_UINT(tb_log_remove_handler(log, handler), ==, TB_LOG_IO);
    TB_TEST_EXPECT_UINT(broken.flushes, ==, 1);
    TB_TEST_EXPECT_UINT(tb_log_handler_count(log), ==, 0);
    /* Detached with every other. */
    handler = tb_log_handler_create(capture_write, capture_flush, &broken);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(log, handler), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_handler_release(handler), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_clear_handlers(log), ==, TB_LOG_IO);
    TB_TEST_EXPECT_UINT(broken.flushes, ==, 2);
    TB_TEST_EXPECT_UINT(tb_log_handler_count(log), ==, 0);
    /* Released by its maker, who held the last reference. */
    handler = tb_log_handler_create(capture_write, capture_flush, &broken);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(log, handler), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_remove_handler(log, handler), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(broken.flushes, ==, 2);
    TB_TEST_EXPECT_UINT(tb_log_handler_release(handler), ==, TB_LOG_IO);
    TB_TEST_EXPECT_UINT(broken.flushes, ==, 3);
    /* One that flushes is OK each way, and so is none. */
    broken.fail_flush = false;
    handler = tb_log_handler_create(capture_write, capture_flush, &broken);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(log, handler), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_handler_release(handler), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_clear_handlers(log), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_handler_release(NULL), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* --- messages ---------------------------------------------------------------------- */

static size_t formatted = {0};

static void count_formatting(tb_fmt_output *output, const tb_fmt_spec *spec, va_list *arguments)
{
    (void)spec;
    (void)va_arg(*arguments, int);
    formatted++;
    tb_fmt_put(output, "#", 1);
}

/* A message is formatted only once its level passes, of any length, and
 * must be UTF-8 without NUL. */
TB_TEST(core_log, messages_are_formatted_only_when_they_pass)
{
    tb_log *const root = quiet_root();
    capture state = {0};
    char *const long_message = tb_malloc(10001);
    tb_fmt_conversion *const previous = tb_fmt_register('Q', count_formatting);
    capture_on(root, &state, "{message}");
    TB_TEST_REQUIRE_UINT(tb_log_set_level(root, TB_LOG_INFO), ==, TB_LOG_OK);
    formatted = 0;
    TB_TEST_EXPECT_UINT(tb_log_debug(root, "%Q", 1), ==, TB_LOG_FILTERED);
    TB_TEST_EXPECT_UINT(formatted, ==, 0);
    TB_TEST_EXPECT_UINT(tb_log_info(root, "%Q", 1), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(formatted, ==, 1);
    (void)tb_fmt_register('Q', previous);

    memset(long_message, 'x', 10000);
    long_message[10000] = '\0';
    TB_TEST_EXPECT_UINT(tb_log_info(root, "%s", long_message), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(state.length, ==, 2 + 10001);
    tb_free(long_message);

    TB_TEST_EXPECT_UINT(tb_log_info(root, "%c", 0), ==, TB_LOG_INVALID);
    TB_TEST_EXPECT_UINT(tb_log_info(root, "%s", "\xff"), ==, TB_LOG_INVALID);
    TB_TEST_EXPECT_UINT(tb_log_write(root, TB_LOG_INFO, NULL, 0, "x\0y", 3, NULL, 0), ==,
                        TB_LOG_INVALID);
    TB_TEST_EXPECT_UINT(tb_log_write(root, TB_LOG_INFO, NULL, 0, NULL, 0, NULL, 0), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_write(root, TB_LOG_INFO, "here.c", 3, "caf\xc3\xa9", 5, NULL, 0), ==,
                        TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_write(root, TB_LOG_DEBUG, NULL, 0, "\xff", 1, NULL, 0), ==,
                        TB_LOG_FILTERED);
    TB_TEST_EXPECT_UINT(tb_log_write(root, 0, NULL, 0, "x", 1, NULL, 0), ==, TB_LOG_INVALID);
    TB_TEST_EXPECT_STRING(state.bytes + 2 + 10001, ==, "\ncaf\xc3\xa9\n");
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* --- files --------------------------------------------------------------------------- */

static char *read_text(const char *path)
{
    tb_fs_buffer content = {0};
    char *text = NULL;
    TB_TEST_REQUIRE_UINT(
        tb_fs_read_file((tb_path_view){path, tb_str_length(path)}, NULL, 65536, &content), ==,
        TB_FS_OK);
    text = tb_malloc(content.length + 1);
    memcpy(text, content.data, content.length);
    text[content.length] = '\0';
    tb_fs_buffer_free(&content);
    return text;
}

/* A file handler writes each record whole and flushed; it adds to the file
 * unless asked to empty it, and closes it when freed. */
TB_TEST(core_log, a_file_handler_writes_to_a_file_it_owns)
{
    char path[4096] = {0};
    tb_file file = {0};
    tb_log *const log = tb_log_get("files");
    tb_log_handler *handler = NULL;
    char *text = NULL;
    TB_TEST_REQUIRE_UINT(tb_fs_temp_file((tb_path_view){0}, path, sizeof(path), &file), ==,
                         TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_file_write(&file, "old\n", 4, &(size_t){0}), ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_file_close(&file), ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_log_set_propagate(log, false), ==, TB_LOG_OK);

    TB_TEST_REQUIRE_UINT(tb_log_handler_open_file(path, NULL, &handler), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(log, handler), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_warning(log, "Unicode: \xc3\xa9 %u", 42U), ==, TB_LOG_OK);
    /* Written already, before the handler is freed. */
    text = read_text(path);
    TB_TEST_EXPECT_STRING(text, ==, "old\n[WARNING] [files] Unicode: \xc3\xa9 42\n");
    tb_free(text);
    (void)tb_log_handler_release(handler);
    TB_TEST_REQUIRE_UINT(tb_log_clear_handlers(log), ==, TB_LOG_OK);

    TB_TEST_REQUIRE_UINT(
        tb_log_handler_open_file(path, &(tb_log_file_options){.truncate = true}, &handler), ==,
        TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_handler_set_format(handler, "{level}|{message}"), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(log, handler), ==, TB_LOG_OK);
    (void)tb_log_handler_release(handler);
    TB_TEST_EXPECT_UINT(tb_log_info(log, "fresh"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
    text = read_text(path);
    TB_TEST_EXPECT_STRING(text, ==, "INFO|fresh\n");
    tb_free(text);
    TB_TEST_EXPECT_UINT(tb_fs_remove((tb_path_view){path, tb_str_length(path)}), ==, TB_FS_OK);

    handler = (tb_log_handler *)&path;
    TB_TEST_EXPECT_UINT(
        tb_log_handler_open_file("no such directory/for logs/at all.log", NULL, &handler), ==,
        TB_LOG_OS_ERROR);
    TB_TEST_EXPECT_POINTER(handler, ==, NULL);
}

/* --- reentrancy ---------------------------------------------------------------------- */

typedef struct reentry
{
    tb_log *log;
    tb_log_handler *handler;
    tb_log_result results[12];
    tb_log_level level;
    bool propagates;
    const char *level_name;
    tb_log *found;
    size_t calls;
} reentry;

/* A handler that calls back into the module: changes and records are
 * refused, reads are answered. */
static bool reenter(void *context, const tb_log_record *record, const char *text, size_t length)
{
    reentry *const state = context;
    char format[32] = {0};
    (void)record;
    (void)text;
    (void)length;
    state->calls++;
    state->results[0] = tb_log_info(state->log, "nested");
    state->results[1] = tb_log_write(state->log, TB_LOG_INFO, NULL, 0, "x", 1, NULL, 0);
    state->results[2] = tb_log_set_level(state->log, TB_LOG_ERROR);
    state->results[3] = tb_log_set_propagate(state->log, false);
    state->results[4] = tb_log_add_handler(state->log, state->handler);
    state->results[5] = tb_log_remove_handler(state->log, state->handler);
    state->results[6] = tb_log_clear_handlers(state->log);
    state->results[7] = tb_log_add_level(25, "AUDIT");
    state->results[8] = tb_log_handler_set_level(state->handler, TB_LOG_ERROR);
    state->results[9] = tb_log_handler_set_format(state->handler, "{message}");
    state->results[10] = tb_log_handler_set_styler(state->handler, NULL, NULL);
    state->results[11] = tb_log_handler_flush(state->handler);
    state->found = tb_log_get("elsewhere");
    state->level = tb_log_level_of(state->log);
    state->propagates = tb_log_propagates(state->log);
    state->level_name = tb_log_level_name(TB_LOG_WARNING);
    (void)tb_log_handler_level(state->handler);
    (void)tb_log_handler_format(state->handler, format, sizeof(format));
    (void)tb_log_handler_count(state->log);
    (void)tb_log_level_named("INFO", &(tb_log_level){0});
    return true;
}

TB_TEST(core_log, a_handler_that_logs_is_refused_not_deadlocked)
{
    reentry state = {0};
    state.log = tb_log_get("reentry");
    state.handler = tb_log_handler_create(reenter, NULL, &state);
    TB_TEST_REQUIRE_UINT(tb_log_set_propagate(state.log, false), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(state.log, state.handler), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(tb_log_info(state.log, "outer"), ==, TB_LOG_OK);
    TB_TEST_EXPECT_UINT(state.calls, ==, 1);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(state.results); index++)
    {
        TB_TEST_CONTEXT("call %zu", index);
        TB_TEST_EXPECT_UINT(state.results[index], ==, TB_LOG_REENTRANT);
    }
    TB_TEST_EXPECT_POINTER(state.found, ==, NULL);
    TB_TEST_EXPECT_INT(state.level, ==, TB_LOG_NOTSET);
    TB_TEST_EXPECT(!state.propagates);
    TB_TEST_EXPECT_STRING(state.level_name, ==, "WARNING");
    /* Nothing changed, and the module works after. */
    TB_TEST_EXPECT_UINT(tb_log_handler_count(state.log), ==, 1);
    TB_TEST_EXPECT_INT(tb_log_handler_level(state.handler), ==, TB_LOG_NOTSET);
    (void)tb_log_handler_release(state.handler);
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* A conversion of the program's own runs inside the record too. */
static tb_log_result conversion_result = TB_LOG_OK;

static void log_from_a_conversion(tb_fmt_output *output, const tb_fmt_spec *spec,
                                  va_list *arguments)
{
    tb_log *const log = va_arg(*arguments, tb_log *);
    (void)spec;
    conversion_result = tb_log_info(log, "inner");
    tb_fmt_put(output, "c", 1);
}

TB_TEST(core_log, a_conversion_that_logs_is_refused)
{
    tb_log *const root = quiet_root();
    capture state = {0};
    tb_fmt_conversion *const previous = tb_fmt_register('Q', log_from_a_conversion);
    capture_on(root, &state, "{message}");
    TB_TEST_EXPECT_UINT(tb_log_info(root, "a%Qb", root), ==, TB_LOG_OK);
    (void)tb_fmt_register('Q', previous);
    TB_TEST_EXPECT_UINT(conversion_result, ==, TB_LOG_REENTRANT);
    TB_TEST_EXPECT_STRING(state.bytes, ==, "acb\n");
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* --- threads ------------------------------------------------------------------------- */

#define WRITERS 4
#define RECORDS_EACH 500

typedef struct writer
{
    tb_log *log;
    unsigned id;
    size_t failures;
} writer;

static void write_records(void *context)
{
    writer *const state = context;
    for (unsigned sequence = 0; sequence < RECORDS_EACH; sequence++)
    {
        if (tb_log_info(state->log, "<%u:%u>", state->id, sequence) != TB_LOG_OK)
        {
            state->failures++;
        }
    }
}

/* Threads log while another reconfigures everything around them: other
 * handlers, formats, levels, propagation of other loggers, new loggers and
 * levels. Every record reaches the handler that stays, whole and once, in
 * the order each thread wrote it. */
TB_TEST(core_log, records_stay_whole_while_threads_log_and_reconfigure)
{
    tb_log *const root = quiet_root();
    tb_log *const workers = tb_log_get("load.workers");
    capture state = {0};
    capture other = {0};
    tb_thread threads[WRITERS] = {0};
    writer writers[WRITERS] = {0};
    tb_log_handler *const changing = tb_log_handler_create(capture_write, NULL, &other);
    capture_on(root, &state, "{name} {message}");
    for (unsigned index = 0; index < WRITERS; index++)
    {
        writers[index] = (writer){workers, index, 0};
        tb_thread_create(&threads[index], write_records, &writers[index]);
    }
    for (unsigned change = 0; change < 300; change++)
    {
        char name[32] = {0};
        (void)tb_fmt_buffer(name, sizeof(name), "load.workers.n%u", change % 17);
        TB_TEST_REQUIRE_UINT(tb_log_add_handler(workers, changing), ==, TB_LOG_OK);
        TB_TEST_REQUIRE_UINT(
            tb_log_handler_set_format(changing, change % 2 == 0 ? "{message}" : "{level}"), ==,
            TB_LOG_OK);
        TB_TEST_REQUIRE_UINT(tb_log_handler_set_level(changing, change % 2 == 0 ? 1 : 40), ==,
                             TB_LOG_OK);
        TB_TEST_REQUIRE_POINTER(tb_log_get(name), !=, NULL);
        TB_TEST_REQUIRE_UINT(tb_log_set_level(tb_log_get(name), TB_LOG_ERROR), ==, TB_LOG_OK);
        TB_TEST_REQUIRE_UINT(tb_log_set_propagate(tb_log_get("load.other"), change % 3 != 0), ==,
                             TB_LOG_OK);
        TB_TEST_REQUIRE_UINT(tb_log_set_level(tb_log_get("load"), TB_LOG_NOTSET), ==, TB_LOG_OK);
        TB_TEST_REQUIRE_UINT(tb_log_add_level(100 + (int)(change % 8), "STEP"), !=,
                             TB_LOG_REENTRANT);
        TB_TEST_REQUIRE_UINT(tb_log_remove_handler(workers, changing), ==, TB_LOG_OK);
    }
    for (size_t index = 0; index < WRITERS; index++)
    {
        tb_thread_join(&threads[index]);
        TB_TEST_EXPECT_UINT(writers[index].failures, ==, 0);
    }
    (void)tb_log_handler_release(changing);
    TB_TEST_EXPECT_UINT(state.records, ==, WRITERS * RECORDS_EACH);
    /* Whole lines, each thread's in its own order. */
    {
        unsigned next[WRITERS] = {0};
        const char *line = state.bytes;
        while (*line != '\0')
        {
            unsigned id = {0};
            unsigned sequence = {0};
            char expected[64] = {0};
            const size_t found = tb_str_find_char(line, 0, TB_STR_END, '\n');
            const char *end = NULL;
            TB_TEST_REQUIRE_UINT(found, !=, TB_STR_NOT_FOUND);
            end = line + found;
            TB_TEST_REQUIRE(tb_str_starts_with(line, "load.workers <"));
            id = (unsigned)(line[14] - '0');
            TB_TEST_REQUIRE_UINT(id, <, WRITERS);
            sequence = next[id];
            (void)tb_fmt_buffer(expected, sizeof(expected), "load.workers <%u:%u>\n", id, sequence);
            TB_TEST_REQUIRE_UINT((size_t)(end - line) + 1, ==, tb_str_length(expected));
            TB_TEST_REQUIRE(memcmp(line, expected, tb_str_length(expected)) == 0);
            next[id]++;
            line = end + 1;
        }
        for (size_t index = 0; index < WRITERS; index++)
        {
            TB_TEST_EXPECT_UINT(next[index], ==, RECORDS_EACH);
        }
    }
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* Threads ask for the same new names at once, and all get one logger each. */
static void get_loggers(void *context)
{
    tb_log **const found = context;
    for (size_t index = 0; index < 64; index++)
    {
        char name[32] = {0};
        (void)tb_fmt_buffer(name, sizeof(name), "shared.n%zu.leaf", index);
        found[index] = tb_log_get(name);
    }
}

TB_TEST(core_log, threads_making_the_same_logger_share_it)
{
    tb_thread threads[WRITERS] = {0};
    tb_log *found[WRITERS][64] = {0};
    for (size_t index = 0; index < WRITERS; index++)
    {
        tb_thread_create(&threads[index], get_loggers, found[index]);
    }
    for (size_t index = 0; index < WRITERS; index++)
    {
        tb_thread_join(&threads[index]);
    }
    for (size_t name = 0; name < 64; name++)
    {
        for (size_t index = 1; index < WRITERS; index++)
        {
            TB_TEST_EXPECT_POINTER(found[index][name], ==, found[0][name]);
        }
    }
    TB_TEST_EXPECT_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}

/* --- contracts ----------------------------------------------------------------------- */

static void bad_log_contract(void *context)
{
    const size_t *const choice = context;
    tb_log *const root = tb_log_get("");
    switch (*choice)
    {
    case 0:
        (void)tb_log_get(NULL);
        break;
    case 1:
        (void)tb_log_info(NULL, "x");
        break;
    case 2:
        (void)tb_log_format(root, TB_LOG_INFO, NULL, 0, NULL, 0, NULL);
        break;
    case 3:
        (void)tb_log_write(root, TB_LOG_INFO, NULL, 0, NULL, 1, NULL, 0);
        break;
    case 4:
        (void)tb_log_set_level(NULL, TB_LOG_INFO);
        break;
    case 5:
        (void)tb_log_add_handler(root, NULL);
        break;
    case 6:
        (void)tb_log_handler_create(NULL, NULL, NULL);
        break;
    case 7:
        (void)tb_log_add_level(25, NULL);
        break;
    case 8:
        (void)tb_log_handler_set_format(NULL, "{message}");
        break;
    default:
        break;
    }
}

TB_TEST(core_log, required_arguments_are_asserted)
{
    if (!tb_assert_library_enabled())
    {
        TB_TEST_SKIP("assertions disabled");
    }
    for (size_t choice = 0; choice < 9; choice++)
    {
        TB_TEST_CONTEXT("choice %zu", choice);
        TB_TEST_EXPECT_TRAP(bad_log_contract, &choice, "assertion failed");
    }
}
