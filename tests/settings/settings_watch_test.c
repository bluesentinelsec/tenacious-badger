/* A settings file loaded again while the program runs: whole or not at
 * all, with the settings that changed named; and followed, so that it is
 * loaded again when it changes on disk.
 *
 * The files are real, in a directory of the test's own. The cases that
 * follow a file give the watch a clock they move by hand, so none waits for
 * a quiet period; what they wait for, with a generous limit, is for the
 * system to report the change they made. */
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/platform.h"
#include "badger/settings.h"
#include "badger/str.h"
#include "badger/thread.h"

#include "badger/test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PATH_CAPACITY 4096
/* How long a case waits for the system to report a change. */
#define CHANGE_DEADLINE_NANOSECONDS UINT64_C(20000000000)
/* The quiet period of the cases, on the clock they move by hand. */
#define QUIET UINT64_C(1000)
/* What a case sleeps between two looks, so that waiting for the system is
 * not a loop that spins. */
#define LOOK_NANOSECONDS UINT64_C(5000000)

/* What the last attempt to load again came to, copied out of the call. */
typedef struct seen_reload
{
    size_t calls;
    /* Attempts that could not read the file. */
    size_t unread;
    tb_settings_reload_result result;
    tb_fs_result file;
    tb_setting_layer layer;
    size_t problem_count;
    size_t fault_count;
    size_t first_line;
    tb_setting_result first_result;
    char first_message[TB_SETTINGS_MESSAGE_CAPACITY];
    size_t changed_count;
    const tb_setting *changed[4];
} seen_reload;

typedef struct reload_fixture
{
    char root[PATH_CAPACITY];
    char path[PATH_CAPACITY];
    tb_settings *settings;
    tb_setting *workers;
    tb_setting *label;
    tb_setting *verbose;
    seen_reload seen;
    /* The clock a followed file is given. */
    uint64_t now;
} reload_fixture;

static tb_path_view view(const char *text)
{
    return TB_LITERAL(tb_path_view){text, tb_str_length(text)};
}

static void on_reload(void *context, const tb_settings_reload *reload)
{
    seen_reload *const seen = (seen_reload *)context;

    seen->calls++;
    if (reload->result == TB_SETTINGS_RELOAD_UNREAD)
    {
        seen->unread++;
    }
    seen->result = reload->result;
    seen->file = reload->file;
    seen->layer = reload->layer;
    seen->problem_count = reload->problem_count;
    seen->fault_count = reload->fault_count;
    seen->first_line = 0;
    seen->first_message[0] = '\0';
    if (reload->problem_count > 0)
    {
        seen->first_line = reload->problems[0].line;
        seen->first_result = reload->problems[0].result;
        (void)tb_fmt_buffer(seen->first_message, sizeof(seen->first_message), "%s",
                            reload->problems[0].message);
    }
    seen->changed_count = reload->changed_count;
    for (size_t index = 0; index < reload->changed_count && index < 4; index++)
    {
        seen->changed[index] = reload->changed[index];
    }
}

static uint64_t fixture_clock(void *context)
{
    const reload_fixture *const fixture = (const reload_fixture *)context;

    return fixture->now;
}

static void fixture_start(reload_fixture *fixture)
{
    size_t required = 0;

    fixture->now = 1;
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, fixture->root, sizeof(fixture->root)), ==,
        TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_path_join(tb_fs_native_style(), view(fixture->root),
                                      view("service.cfg"), fixture->path, sizeof(fixture->path),
                                      &required),
                         ==, TB_PATH_OK);
    fixture->settings = tb_settings_create();
    tb_settings_add_family(fixture->settings,
                           TB_TEMPORARY(tb_settings_family, .name = "service", .title = "Service"));
    fixture->workers = tb_settings_add(
        fixture->settings,
        TB_TEMPORARY(tb_setting_definition, .name = "service.workers", .type = TB_SETTING_INTEGER,
                     .integer = {.default_value = 4, .minimum = 1, .maximum = 64}));
    fixture->label =
        tb_settings_add(fixture->settings,
                        TB_TEMPORARY(tb_setting_definition, .name = "service.label",
                                     .type = TB_SETTING_TEXT, .text = {.default_value = "none"}));
    fixture->verbose = tb_settings_add(
        fixture->settings,
        TB_TEMPORARY(tb_setting_definition, .name = "service.verbose", .type = TB_SETTING_BOOLEAN));
}

static void fixture_write(reload_fixture *fixture, const char *text)
{
    TB_TEST_REQUIRE_UINT(tb_fs_write_file(view(fixture->path), text, tb_str_length(text)), ==,
                         TB_FS_OK);
}

static void fixture_end(reload_fixture *fixture)
{
    tb_settings_destroy(fixture->settings);
    (void)tb_fs_remove(view(fixture->path));
    (void)tb_fs_remove(view(fixture->root));
}

static tb_settings_reload_result fixture_reload(reload_fixture *fixture, bool unknown_is_fault)
{
    return tb_settings_reload_file(fixture->settings, TB_SETTING_LAYER_DEFAULT_FILE,
                                   view(fixture->path), unknown_is_fault, on_reload,
                                   &fixture->seen);
}

/* A file with no fault replaces the layer, and the report names the
 * settings whose values changed and no others. */
TB_TEST(settings_reload, a_good_file_is_applied_and_names_what_changed)
{
    reload_fixture fixture = TB_ZERO;

    fixture_start(&fixture);
    fixture_write(&fixture, "service.workers = 8\nservice.label = \"first\"\n");
    TB_TEST_EXPECT_UINT(fixture_reload(&fixture, false), ==, TB_SETTINGS_RELOAD_OK);
    TB_TEST_EXPECT(fixture.seen.calls > 0);
    TB_TEST_EXPECT_UINT(fixture.seen.result, ==, TB_SETTINGS_RELOAD_OK);
    TB_TEST_EXPECT_UINT(fixture.seen.file, ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(fixture.seen.layer, ==, TB_SETTING_LAYER_DEFAULT_FILE);
    TB_TEST_EXPECT_UINT(fixture.seen.problem_count, ==, 0);
    TB_TEST_EXPECT_UINT(fixture.seen.fault_count, ==, 0);
    TB_TEST_REQUIRE_UINT(fixture.seen.changed_count, ==, 2);
    TB_TEST_EXPECT(fixture.seen.changed[0] == fixture.workers);
    TB_TEST_EXPECT(fixture.seen.changed[1] == fixture.label);
    TB_TEST_EXPECT_INT(tb_setting_integer(fixture.workers), ==, 8);

    /* Loaded again with one value different and one line gone: the first
     * changes, the second goes back to its default, the third is as it
     * was. */
    fixture_write(&fixture, "service.workers = 16\n");
    TB_TEST_EXPECT_UINT(fixture_reload(&fixture, false), ==, TB_SETTINGS_RELOAD_OK);
    TB_TEST_REQUIRE_UINT(fixture.seen.changed_count, ==, 2);
    TB_TEST_EXPECT(fixture.seen.changed[0] == fixture.workers);
    TB_TEST_EXPECT(fixture.seen.changed[1] == fixture.label);
    TB_TEST_EXPECT_INT(tb_setting_integer(fixture.workers), ==, 16);

    /* The same file again changes nothing, and says so. */
    TB_TEST_EXPECT_UINT(fixture_reload(&fixture, false), ==, TB_SETTINGS_RELOAD_OK);
    TB_TEST_EXPECT_UINT(fixture.seen.changed_count, ==, 0);
    TB_TEST_EXPECT_UINT(fixture.seen.calls, ==, 3);
    fixture_end(&fixture);
}

/* A file with a line that is wrong changes nothing, not even through the
 * lines that are right, and the report says which line and why. */
TB_TEST(settings_reload, a_file_at_fault_changes_nothing_and_says_its_line)
{
    reload_fixture fixture = TB_ZERO;
    char label[32] = {0};
    uint64_t version = 0;

    fixture_start(&fixture);
    fixture_write(&fixture, "service.workers = 8\nservice.label = \"kept\"\n");
    TB_TEST_REQUIRE_UINT(fixture_reload(&fixture, false), ==, TB_SETTINGS_RELOAD_OK);
    version = tb_settings_version(fixture.settings);

    fixture_write(&fixture,
                  "# A comment\nservice.label = \"new\"\nservice.workers = 900\nservice.verbose\n");
    TB_TEST_EXPECT_UINT(fixture_reload(&fixture, false), ==, TB_SETTINGS_RELOAD_AT_FAULT);
    TB_TEST_EXPECT_UINT(fixture.seen.result, ==, TB_SETTINGS_RELOAD_AT_FAULT);
    TB_TEST_EXPECT_UINT(fixture.seen.file, ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(fixture.seen.problem_count, ==, 2);
    TB_TEST_EXPECT_UINT(fixture.seen.fault_count, ==, 2);
    TB_TEST_EXPECT_UINT(fixture.seen.first_line, ==, 3);
    TB_TEST_EXPECT_UINT(fixture.seen.first_result, ==, TB_SETTING_OUT_OF_RANGE);
    TB_TEST_EXPECT(tb_str_starts_with(fixture.seen.first_message, "line 3: "));
    TB_TEST_EXPECT_UINT(fixture.seen.changed_count, ==, 0);

    TB_TEST_EXPECT_UINT(tb_settings_version(fixture.settings), ==, version);
    TB_TEST_EXPECT_INT(tb_setting_integer(fixture.workers), ==, 8);
    (void)tb_setting_text(fixture.label, label, sizeof(label));
    TB_TEST_EXPECT_STRING(label, ==, "kept");
    fixture_end(&fixture);
}

/* A name that no setting has is reported and kept, as loading a file keeps
 * it, unless the caller counts it a fault. */
TB_TEST(settings_reload, an_unknown_name_is_a_fault_only_when_asked)
{
    reload_fixture fixture = TB_ZERO;

    fixture_start(&fixture);
    fixture_write(&fixture, "service.workers = 8\nservice.wrokers = 9\n");

    TB_TEST_EXPECT_UINT(fixture_reload(&fixture, true), ==, TB_SETTINGS_RELOAD_AT_FAULT);
    TB_TEST_EXPECT_UINT(fixture.seen.problem_count, ==, 1);
    TB_TEST_EXPECT_UINT(fixture.seen.fault_count, ==, 1);
    TB_TEST_EXPECT_UINT(fixture.seen.first_line, ==, 2);
    TB_TEST_EXPECT_UINT(fixture.seen.first_result, ==, TB_SETTING_UNKNOWN);
    TB_TEST_EXPECT_INT(tb_setting_integer(fixture.workers), ==, 4);

    TB_TEST_EXPECT_UINT(fixture_reload(&fixture, false), ==, TB_SETTINGS_RELOAD_OK);
    TB_TEST_EXPECT_UINT(fixture.seen.problem_count, ==, 1);
    TB_TEST_EXPECT_UINT(fixture.seen.fault_count, ==, 0);
    TB_TEST_EXPECT_UINT(fixture.seen.first_result, ==, TB_SETTING_UNKNOWN);
    TB_TEST_EXPECT_INT(tb_setting_integer(fixture.workers), ==, 8);
    fixture_end(&fixture);
}

/* A file that is not there is not a file at fault: nothing changes, and
 * the report says why it was not read. The result alone is given to a
 * caller that passes no function. */
TB_TEST(settings_reload, a_file_that_cannot_be_read_changes_nothing)
{
    reload_fixture fixture = TB_ZERO;

    fixture_start(&fixture);
    fixture_write(&fixture, "service.workers = 8\n");
    TB_TEST_REQUIRE_UINT(fixture_reload(&fixture, false), ==, TB_SETTINGS_RELOAD_OK);
    TB_TEST_REQUIRE_UINT(tb_fs_remove(view(fixture.path)), ==, TB_FS_OK);

    TB_TEST_EXPECT_UINT(fixture_reload(&fixture, false), ==, TB_SETTINGS_RELOAD_UNREAD);
    TB_TEST_EXPECT_UINT(fixture.seen.result, ==, TB_SETTINGS_RELOAD_UNREAD);
    TB_TEST_EXPECT_UINT(fixture.seen.file, ==, TB_FS_NOT_FOUND);
    TB_TEST_EXPECT_UINT(fixture.seen.changed_count, ==, 0);
    TB_TEST_EXPECT_INT(tb_setting_integer(fixture.workers), ==, 8);
    TB_TEST_EXPECT_UINT(tb_settings_reload_file(fixture.settings, TB_SETTING_LAYER_DEFAULT_FILE,
                                                view(fixture.path), false, NULL, NULL),
                        ==, TB_SETTINGS_RELOAD_UNREAD);
    fixture_end(&fixture);
}

/* A setting that a higher layer hides keeps its value when the file changes
 * beneath it, so it is not among the changed. */
TB_TEST(settings_reload, a_value_hidden_by_a_higher_layer_is_not_changed)
{
    reload_fixture fixture = TB_ZERO;

    fixture_start(&fixture);
    TB_TEST_REQUIRE_UINT(tb_setting_set_integer(fixture.workers, 2), ==, TB_SETTING_OK);
    fixture_write(&fixture, "service.workers = 8\nservice.verbose = true\n");
    TB_TEST_EXPECT_UINT(fixture_reload(&fixture, false), ==, TB_SETTINGS_RELOAD_OK);
    TB_TEST_REQUIRE_UINT(fixture.seen.changed_count, ==, 1);
    TB_TEST_EXPECT(fixture.seen.changed[0] == fixture.verbose);
    TB_TEST_EXPECT_INT(tb_setting_integer(fixture.workers), ==, 2);
    fixture_end(&fixture);
}

TB_TEST(settings_reload, results_have_names)
{
    TB_TEST_EXPECT_STRING(tb_settings_reload_result_name(TB_SETTINGS_RELOAD_OK), ==, "ok");
    TB_TEST_EXPECT_STRING(tb_settings_reload_result_name(TB_SETTINGS_RELOAD_AT_FAULT), ==,
                          "file at fault");
    TB_TEST_EXPECT_STRING(tb_settings_reload_result_name(TB_SETTINGS_RELOAD_UNREAD), ==,
                          "file not read");
    TB_TEST_EXPECT_STRING(tb_settings_reload_result_name((tb_settings_reload_result)99), ==,
                          "unknown result");
}

/* Looks at a followed file, moving the clock on with every look so that
 * whatever the system has reported has settled, until the file has been
 * loaded again `calls` times in all or the limit passes. */
static bool poll_until_reloaded(reload_fixture *fixture, tb_settings_watch *watch, size_t calls)
{
    const uint64_t start = tb_platform_clock_nanoseconds();

    while (fixture->seen.calls < calls &&
           tb_platform_clock_nanoseconds() - start < CHANGE_DEADLINE_NANOSECONDS)
    {
        fixture->now += QUIET;
        if (tb_settings_watch_poll(watch) == TB_WATCH_TIMEOUT)
        {
            tb_platform_sleep(LOOK_NANOSECONDS);
        }
    }
    return fixture->seen.calls >= calls;
}

static tb_settings_watch *fixture_follow_retrying(reload_fixture *fixture, uint64_t nanoseconds)
{
    const tb_settings_watch_options options = {.quiet_nanoseconds = QUIET,
                                               .clock = fixture_clock,
                                               .clock_context = fixture,
                                               .on_reload = on_reload,
                                               .context = &fixture->seen,
                                               .retry = {.total_nanoseconds = nanoseconds}};
    tb_settings_watch *watch = NULL;

    TB_TEST_REQUIRE_UINT(tb_settings_watch_file(fixture->settings, TB_SETTING_LAYER_DEFAULT_FILE,
                                                view(fixture->path), &options, &watch),
                         ==, TB_WATCH_OK);
    TB_TEST_REQUIRE(watch != NULL);
    return watch;
}

static tb_settings_watch *fixture_follow(reload_fixture *fixture)
{
    return fixture_follow_retrying(fixture, 0);
}

/* A followed file is loaded again when it changes, by the thread that
 * polls, and nothing is loaded while it does not change. */
TB_TEST(settings_watch, a_followed_file_is_loaded_again_when_it_changes)
{
    reload_fixture fixture = TB_ZERO;
    tb_settings_watch *watch = NULL;

    fixture_start(&fixture);
    fixture_write(&fixture, "service.workers = 8\n");
    watch = fixture_follow(&fixture);
    /* Following loads nothing by itself: the program loads its file. */
    TB_TEST_EXPECT_UINT(tb_settings_watch_poll(watch), ==, TB_WATCH_TIMEOUT);
    TB_TEST_EXPECT_INT(tb_setting_integer(fixture.workers), ==, 4);
    TB_TEST_REQUIRE_UINT(tb_settings_load_file(fixture.settings, TB_SETTING_LAYER_DEFAULT_FILE,
                                               view(fixture.path), NULL, NULL),
                         ==, TB_FS_OK);
    TB_TEST_EXPECT_INT(tb_setting_integer(fixture.workers), ==, 8);
    TB_TEST_EXPECT_UINT(fixture.seen.calls, ==, 0);

    fixture_write(&fixture, "service.workers = 32\nservice.verbose = on\n");
    TB_TEST_REQUIRE(poll_until_reloaded(&fixture, watch, 1));
    TB_TEST_EXPECT_UINT(fixture.seen.result, ==, TB_SETTINGS_RELOAD_OK);
    TB_TEST_EXPECT_UINT(fixture.seen.changed_count, ==, 2);
    TB_TEST_EXPECT_INT(tb_setting_integer(fixture.workers), ==, 32);
    TB_TEST_EXPECT(tb_setting_boolean(fixture.verbose));

    tb_settings_watch_close(watch);
    fixture_end(&fixture);
}

/* A followed file that is saved with a fault leaves the program on the
 * settings it had, tells it the line, and is taken when it is right again. */
TB_TEST(settings_watch, a_followed_file_at_fault_is_refused_until_it_is_right)
{
    reload_fixture fixture = TB_ZERO;
    tb_settings_watch *watch = NULL;

    fixture_start(&fixture);
    fixture_write(&fixture, "service.workers = 8\n");
    watch = fixture_follow(&fixture);
    TB_TEST_REQUIRE_UINT(tb_settings_load_file(fixture.settings, TB_SETTING_LAYER_DEFAULT_FILE,
                                               view(fixture.path), NULL, NULL),
                         ==, TB_FS_OK);

    fixture_write(&fixture, "service.workers = eight\n");
    TB_TEST_REQUIRE(poll_until_reloaded(&fixture, watch, 1));
    TB_TEST_EXPECT_UINT(fixture.seen.result, ==, TB_SETTINGS_RELOAD_AT_FAULT);
    TB_TEST_EXPECT_UINT(fixture.seen.first_line, ==, 1);
    TB_TEST_EXPECT_UINT(fixture.seen.first_result, ==, TB_SETTING_INVALID);
    TB_TEST_EXPECT_INT(tb_setting_integer(fixture.workers), ==, 8);

    fixture.seen.result = TB_SETTINGS_RELOAD_UNREAD;
    fixture_write(&fixture, "service.workers = 12 \n");
    /* Until an attempt succeeds: a system may report the first save again. */
    for (size_t calls = 2; calls < 8 && fixture.seen.result != TB_SETTINGS_RELOAD_OK; calls++)
    {
        TB_TEST_REQUIRE(poll_until_reloaded(&fixture, watch, calls));
    }
    TB_TEST_EXPECT_UINT(fixture.seen.result, ==, TB_SETTINGS_RELOAD_OK);
    TB_TEST_EXPECT_INT(tb_setting_integer(fixture.workers), ==, 12);

    tb_settings_watch_close(watch);
    fixture_end(&fixture);
}

/* A file that does not exist yet can be followed: it is loaded when it
 * appears, and its removal is told as a file that cannot be read. */
TB_TEST(settings_watch, a_followed_file_may_appear_and_go)
{
    reload_fixture fixture = TB_ZERO;
    tb_settings_watch *watch = NULL;

    fixture_start(&fixture);
    watch = fixture_follow(&fixture);

    fixture_write(&fixture, "service.label = \"here\"\n");
    TB_TEST_REQUIRE(poll_until_reloaded(&fixture, watch, 1));
    TB_TEST_EXPECT_UINT(fixture.seen.result, ==, TB_SETTINGS_RELOAD_OK);

    fixture.seen.result = TB_SETTINGS_RELOAD_OK;
    TB_TEST_REQUIRE_UINT(tb_fs_remove(view(fixture.path)), ==, TB_FS_OK);
    for (size_t calls = fixture.seen.calls + 1;
         calls < 8 && fixture.seen.result != TB_SETTINGS_RELOAD_UNREAD; calls++)
    {
        TB_TEST_REQUIRE(poll_until_reloaded(&fixture, watch, calls));
    }
    TB_TEST_EXPECT_UINT(fixture.seen.result, ==, TB_SETTINGS_RELOAD_UNREAD);
    TB_TEST_EXPECT_UINT(fixture.seen.file, ==, TB_FS_NOT_FOUND);

    tb_settings_watch_close(watch);
    tb_settings_watch_close(NULL);
    fixture_end(&fixture);
}

/* A path that names no file, or a directory that is not there, is refused
 * with the reason, and leaves no watch. */
TB_TEST(settings_watch, a_path_that_cannot_be_followed_is_refused)
{
    reload_fixture fixture = TB_ZERO;
    char missing[PATH_CAPACITY] = {0};
    size_t required = 0;
    tb_settings_watch *watch = NULL;

    fixture_start(&fixture);
    TB_TEST_REQUIRE_UINT(tb_path_join(tb_fs_native_style(), view(fixture.root),
                                      view("missing/service.cfg"), missing, sizeof(missing),
                                      &required),
                         ==, TB_PATH_OK);
    TB_TEST_EXPECT_UINT(tb_settings_watch_file(fixture.settings, TB_SETTING_LAYER_DEFAULT_FILE,
                                               view(missing), NULL, &watch),
                        ==, TB_WATCH_NOT_FOUND);
    TB_TEST_EXPECT(watch == NULL);
    TB_TEST_EXPECT_UINT(tb_settings_watch_file(fixture.settings, TB_SETTING_LAYER_DEFAULT_FILE,
                                               TB_LITERAL(tb_path_view){0}, NULL, &watch),
                        ==, TB_WATCH_INVALID);
    TB_TEST_EXPECT(watch == NULL);
    fixture_end(&fixture);
}

/* What makes a followed file again and, after a moment, writes it. */
typedef struct slow_writer
{
    const char *path;
    const char *text;
    /* Set as the file is made: what is read from now on may be half of it. */
    tb_platform_atomic_u32 has_begun;
    tb_fs_result made;
    tb_fs_result written;
} slow_writer;

/* How long the file is gone, and how long it is then empty: each many times
 * the pause between two tries of a followed file, so that one try meets the
 * file gone and another meets it empty. */
#define SLOW_WRITER_NANOSECONDS UINT64_C(200000000)
/* How long the followed file tries again: far beyond the writer. */
#define SLOW_WRITER_RETRY_NANOSECONDS UINT64_C(10000000000)

static void make_then_write(void *context)
{
    slow_writer *const writer = (slow_writer *)context;

    tb_platform_sleep(SLOW_WRITER_NANOSECONDS);
    tb_platform_atomic_u32_store(&writer->has_begun, 1);
    writer->made = tb_fs_write_file(view(writer->path), "", 0);
    tb_platform_sleep(SLOW_WRITER_NANOSECONDS);
    writer->written =
        tb_fs_write_file(view(writer->path), writer->text, tb_str_length(writer->text));
}

/* A followed file that is empty between being made and being written is not
 * loaded while it is empty, which would give every setting its default: it is
 * loaded once, when it is whole. */
TB_TEST(settings_watch, a_followed_file_is_not_loaded_before_it_is_written)
{
    reload_fixture fixture = TB_ZERO;
    slow_writer writer = {.text = "service.workers = 12\n"};
    tb_settings_watch *watch = NULL;
    tb_thread thread = {0};
    uint64_t start = 0;
    bool is_joined = false;

    fixture_start(&fixture);
    fixture_write(&fixture, "service.workers = 8\n");
    watch = fixture_follow_retrying(&fixture, SLOW_WRITER_RETRY_NANOSECONDS);
    TB_TEST_REQUIRE_UINT(tb_settings_load_file(fixture.settings, TB_SETTING_LAYER_DEFAULT_FILE,
                                               view(fixture.path), NULL, NULL),
                         ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_fs_remove(view(fixture.path)), ==, TB_FS_OK);
    writer.path = fixture.path;
    tb_thread_create(&thread, make_then_write, &writer);
    start = tb_platform_clock_nanoseconds();
    while (fixture.seen.calls == 0 &&
           tb_platform_clock_nanoseconds() - start < CHANGE_DEADLINE_NANOSECONDS)
    {
        fixture.now += QUIET;
        if (tb_settings_watch_poll(watch) == TB_WATCH_TIMEOUT)
        {
            tb_platform_sleep(LOOK_NANOSECONDS);
        }
        /* The clock the case moves would call the file quiet while it is
         * written, so it stands still until the writer is done. */
        if (!is_joined && tb_platform_atomic_u32_load(&writer.has_begun) != 0)
        {
            tb_thread_join(&thread);
            is_joined = true;
        }
    }
    if (!is_joined)
    {
        tb_thread_join(&thread);
    }
    TB_TEST_EXPECT_UINT(writer.made, ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(writer.written, ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(fixture.seen.calls, ==, 1);
    TB_TEST_EXPECT_UINT(fixture.seen.result, ==, TB_SETTINGS_RELOAD_OK);
    TB_TEST_EXPECT_INT(tb_setting_integer(fixture.workers), ==, 12);

    tb_settings_watch_close(watch);
    fixture_end(&fixture);
}

/* What replaces a followed file again and again, on a thread of its own. */
typedef struct replacing_writer
{
    const char *path;
    size_t rounds;
    /* The replacements that were made. */
    size_t replaced;
    /* The last failure that was not a refusal; TB_FS_OK for none. */
    tb_fs_result failure;
    tb_platform_atomic_u32 done;
} replacing_writer;

#define REPLACEMENT_ROUNDS 400

static void replace_again_and_again(void *context)
{
    replacing_writer *const writer = (replacing_writer *)context;

    for (size_t round = 0; round < writer->rounds; round++)
    {
        const char *const text =
            round % 2 == 0 ? "service.workers = 9\n" : "service.workers = 10\n";
        const tb_fs_result result =
            tb_fs_replace_file_cached(view(writer->path), text, tb_str_length(text));
        /* Windows may refuse a replacement for as long as the file is read
         * without a pause, as the case reads it: that is the system's to
         * say, and a program's to try again. */
        if (result == TB_FS_OK)
        {
            writer->replaced++;
        }
        else if (result != TB_FS_ACCESS)
        {
            writer->failure = result;
        }
    }
    tb_platform_atomic_u32_store(&writer->done, 1);
}

/* A followed file that an editor replaces while it is being loaded again is
 * loaded, never reported unread. On Windows a rename over a name is not
 * atomic to a reader that looks it up at that instant, which then finds no
 * file or is refused (#751); the followed file tries again for a moment, as
 * hot reload does in Unreal and Godot, before it reports. */
TB_TEST(settings_watch, a_followed_file_replaced_while_it_is_read_is_never_reported_unread)
{
    reload_fixture fixture = TB_ZERO;
    replacing_writer writer = {0};
    tb_settings_watch *watch = NULL;
    tb_thread thread = {0};
    const char *const last = "service.workers = 12\n";
    tb_fs_result replaced = TB_FS_OK;
    uint64_t start = 0;

    fixture_start(&fixture);
    fixture_write(&fixture, "service.workers = 8\n");
    watch = fixture_follow(&fixture);
    writer.path = fixture.path;
    writer.rounds = REPLACEMENT_ROUNDS;
    tb_thread_create(&thread, replace_again_and_again, &writer);
    /* Every look moves the clock past the quiet period, so that each change
     * the system reports is loaded at once, while the writer still writes. */
    while (tb_platform_atomic_u32_load(&writer.done) == 0)
    {
        fixture.now += QUIET;
        (void)tb_settings_watch_poll(watch);
    }
    tb_thread_join(&thread);
    TB_TEST_EXPECT_STRING(tb_fs_result_name(writer.failure), ==, tb_fs_result_name(TB_FS_OK));
    TB_TEST_EXPECT(writer.replaced > 0);
    start = tb_platform_clock_nanoseconds();
    do
    {
        replaced = tb_fs_replace_file(view(fixture.path), last, tb_str_length(last));
    } while (replaced == TB_FS_ACCESS &&
             tb_platform_clock_nanoseconds() - start < CHANGE_DEADLINE_NANOSECONDS);
    TB_TEST_REQUIRE_UINT(replaced, ==, TB_FS_OK);
    while (fixture.seen.result != TB_SETTINGS_RELOAD_OK ||
           tb_setting_integer(fixture.workers) != 12)
    {
        const size_t calls = fixture.seen.calls + 1;
        if (!poll_until_reloaded(&fixture, watch, calls))
        {
            break;
        }
    }
    TB_TEST_EXPECT(fixture.seen.calls > 0);
    TB_TEST_EXPECT_UINT(fixture.seen.unread, ==, 0);
    TB_TEST_EXPECT_INT(tb_setting_integer(fixture.workers), ==, 12);

    tb_settings_watch_close(watch);
    fixture_end(&fixture);
}
