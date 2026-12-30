/* The watcher: one settled change for a burst of events about one path.
 *
 * The events are the system's, about real files in a directory of the
 * test's own. Time is the test's: a clock it moves by hand says when a path
 * has been quiet, so no case waits for a quiet period to pass. What a case
 * does wait for, with a generous limit, is for the system to hand over the
 * events of what it just did. */
#include "badger/fs.h"
#include "badger/platform.h"
#include "badger/str.h"
#include "badger/watcher.h"

#include "badger/test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* How long a case waits for the system to report what it did. */
#define READ_DEADLINE_NANOSECONDS UINT64_C(20000000000)
/* One wait within that time. */
#define READ_WAIT_NANOSECONDS UINT64_C(20000000)
/* The quiet period of the cases, on the clock they move by hand. */
#define QUIET UINT64_C(1000)

#define PATH_CAPACITY 4096

typedef struct watcher_fixture
{
    char root[PATH_CAPACITY];
    char path[PATH_CAPACITY];
    char other[PATH_CAPACITY];
    /* The time on the clock the watcher is given. */
    uint64_t now;
    tb_watcher *watcher;
} watcher_fixture;

static uint64_t fixture_clock(void *context)
{
    const watcher_fixture *const fixture = (const watcher_fixture *)context;

    return fixture->now;
}

static tb_path_view view(const char *text)
{
    return TB_LITERAL(tb_path_view){text, tb_str_length(text)};
}

static tb_path_view fixture_path_in(const watcher_fixture *fixture, const char *name, char *buffer)
{
    size_t required = 0;

    TB_TEST_REQUIRE_UINT(tb_path_join(tb_fs_native_style(), view(fixture->root), view(name), buffer,
                                      PATH_CAPACITY, &required),
                         ==, TB_PATH_OK);
    return view(buffer);
}

static tb_path_view fixture_path(watcher_fixture *fixture, const char *name)
{
    return fixture_path_in(fixture, name, fixture->path);
}

/* Makes the directory and watches it, on the fixture's clock. */
static void fixture_start(watcher_fixture *fixture, size_t pending_limit)
{
    const tb_watcher_options options = {.quiet_nanoseconds = QUIET,
                                        .pending_limit = pending_limit,
                                        .clock = fixture_clock,
                                        .clock_context = fixture};

    fixture->now = 1;
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, fixture->root, sizeof(fixture->root)), ==,
        TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_watcher_open(view(fixture->root), &options, &fixture->watcher), ==,
                         TB_WATCH_OK);
    TB_TEST_REQUIRE(fixture->watcher != NULL);
}

static void fixture_write(watcher_fixture *fixture, const char *name, const char *text)
{
    TB_TEST_REQUIRE_UINT(tb_fs_write_file(fixture_path(fixture, name), text, tb_str_length(text)),
                         ==, TB_FS_OK);
}

static void fixture_remove(watcher_fixture *fixture, const char *name)
{
    (void)tb_fs_remove(fixture_path(fixture, name));
}

static void fixture_end(watcher_fixture *fixture)
{
    tb_watcher_close(fixture->watcher);
    (void)tb_fs_remove(view(fixture->root));
}

/* Reads what the system has, with the clock standing still so that nothing
 * settles, until `count` paths wait or the limit passes. */
static bool read_until_pending(watcher_fixture *fixture, size_t count)
{
    const uint64_t start = tb_platform_clock_nanoseconds();

    while (tb_platform_clock_nanoseconds() - start < READ_DEADLINE_NANOSECONDS)
    {
        tb_watcher_change change = TB_ZERO;

        if (tb_watcher_next(fixture->watcher, READ_WAIT_NANOSECONDS, &change) != TB_WATCH_TIMEOUT)
        {
            return false;
        }
        if (tb_watcher_pending_count(fixture->watcher) == count)
        {
            return true;
        }
    }
    return false;
}

/* What the changes that are due say, taken without waiting: whether each of
 * two names was reported, and how. */
typedef struct settled
{
    size_t count;
    size_t first_changed;
    size_t first_removed;
    size_t second_changed;
    size_t second_removed;
    size_t rescans;
} settled;

static settled take_settled(watcher_fixture *fixture, const char *first, const char *second)
{
    settled result = {0};
    tb_watcher_change change = TB_ZERO;

    while (tb_watcher_next(fixture->watcher, 0, &change) == TB_WATCH_OK)
    {
        const bool is_first = tb_str_equal(change.path.data, first);
        const bool is_second = second != NULL && tb_str_equal(change.path.data, second);

        result.count++;
        if (change.kind == TB_WATCHER_RESCAN)
        {
            result.rescans++;
        }
        else if (change.kind == TB_WATCHER_CHANGED)
        {
            result.first_changed += is_first ? 1 : 0;
            result.second_changed += is_second ? 1 : 0;
        }
        else
        {
            result.first_removed += is_first ? 1 : 0;
            result.second_removed += is_second ? 1 : 0;
        }
    }
    return result;
}

/* A file written four times, as an editor writes one, is one change. The
 * marker made after it shows that every event about the file has been read
 * before the clock moves: events come in the order of what happened. */
TB_TEST(core_watcher, a_burst_of_events_about_one_path_is_one_change)
{
    watcher_fixture fixture = TB_ZERO;
    settled result = {0};

    fixture_start(&fixture, 0);
    fixture_write(&fixture, "settings.cfg", "one");
    fixture_write(&fixture, "settings.cfg", "one two");
    fixture_write(&fixture, "settings.cfg", "one two three");
    fixture_write(&fixture, "settings.cfg", "one two three four");
    fixture_write(&fixture, "marker", "text");
    TB_TEST_REQUIRE(read_until_pending(&fixture, 2));

    fixture.now += QUIET;
    result = take_settled(&fixture, "settings.cfg", "marker");
    TB_TEST_EXPECT_UINT(result.count, ==, 2);
    TB_TEST_EXPECT_UINT(result.first_changed, ==, 1);
    TB_TEST_EXPECT_UINT(result.second_changed, ==, 1);
    TB_TEST_EXPECT_UINT(tb_watcher_pending_count(fixture.watcher), ==, 0);

    fixture_remove(&fixture, "settings.cfg");
    fixture_remove(&fixture, "marker");
    fixture_end(&fixture);
}

/* A path is held back until it has been quiet for the whole period, and
 * given the moment it has. */
TB_TEST(core_watcher, a_path_is_reported_once_it_has_been_quiet)
{
    watcher_fixture fixture = TB_ZERO;
    tb_watcher_change change = {.kind = TB_WATCHER_RESCAN, .path = {"junk", 4}};

    fixture_start(&fixture, 0);
    fixture_write(&fixture, "asset.png", "pixels");
    TB_TEST_REQUIRE(read_until_pending(&fixture, 1));

    fixture.now += QUIET - 1;
    TB_TEST_EXPECT_UINT(tb_watcher_next(fixture.watcher, 0, &change), ==, TB_WATCH_TIMEOUT);
    TB_TEST_EXPECT(change.path.data == NULL);
    TB_TEST_EXPECT(tb_watcher_is_pending(fixture.watcher, "asset.png"));
    TB_TEST_EXPECT(!tb_watcher_is_pending(fixture.watcher, "asset"));
    TB_TEST_EXPECT_UINT(tb_watcher_pending_count(fixture.watcher), ==, 1);

    fixture.now += 1;
    TB_TEST_REQUIRE_UINT(tb_watcher_next(fixture.watcher, 0, &change), ==, TB_WATCH_OK);
    TB_TEST_EXPECT_UINT(change.kind, ==, TB_WATCHER_CHANGED);
    TB_TEST_EXPECT_STRING(change.path.data, ==, "asset.png");
    TB_TEST_EXPECT_UINT(change.path.length, ==, tb_str_length("asset.png"));
    TB_TEST_EXPECT(!tb_watcher_is_pending(fixture.watcher, "asset.png"));
    TB_TEST_EXPECT_UINT(tb_watcher_next(fixture.watcher, 0, &change), ==, TB_WATCH_TIMEOUT);

    fixture_remove(&fixture, "asset.png");
    fixture_end(&fixture);
}

/* What a change says is what the last event about its path said: a file
 * that was made and then removed is gone. */
TB_TEST(core_watcher, a_file_that_ends_removed_is_reported_removed)
{
    watcher_fixture fixture = TB_ZERO;
    settled result = {0};

    fixture_start(&fixture, 0);
    fixture_write(&fixture, "scratch.tmp", "text");
    fixture_remove(&fixture, "scratch.tmp");
    fixture_write(&fixture, "marker", "text");
    TB_TEST_REQUIRE(read_until_pending(&fixture, 2));

    fixture.now += QUIET;
    result = take_settled(&fixture, "scratch.tmp", "marker");
    TB_TEST_EXPECT_UINT(result.count, ==, 2);
    TB_TEST_EXPECT_UINT(result.first_removed, ==, 1);
    TB_TEST_EXPECT_UINT(result.first_changed, ==, 0);
    TB_TEST_EXPECT_UINT(result.second_changed, ==, 1);

    fixture_remove(&fixture, "marker");
    fixture_end(&fixture);
}

/* An editor that saves by writing another file and renaming it over the
 * first leaves the first changed and the other gone, however the system
 * tells the rename. */
TB_TEST(core_watcher, a_rename_is_the_old_path_gone_and_the_new_one_changed)
{
    watcher_fixture fixture = TB_ZERO;
    settled result = {0};

    fixture_start(&fixture, 0);
    fixture_write(&fixture, "document.txt.tmp", "new text");
    TB_TEST_REQUIRE_UINT(tb_fs_rename(fixture_path_in(&fixture, "document.txt.tmp", fixture.path),
                                      fixture_path_in(&fixture, "document.txt", fixture.other)),
                         ==, TB_FS_OK);
    TB_TEST_REQUIRE(read_until_pending(&fixture, 2));

    fixture.now += QUIET;
    result = take_settled(&fixture, "document.txt", "document.txt.tmp");
    TB_TEST_EXPECT_UINT(result.count, ==, 2);
    TB_TEST_EXPECT_UINT(result.first_changed, ==, 1);
    TB_TEST_EXPECT_UINT(result.second_removed, ==, 1);

    fixture_remove(&fixture, "document.txt");
    fixture_end(&fixture);
}

/* A watcher keeps no more paths waiting than it was told to. One more, and
 * it drops them all and asks for a rescan, once; then it starts again. */
TB_TEST(core_watcher, more_paths_than_the_limit_become_one_rescan)
{
    watcher_fixture fixture = TB_ZERO;
    uint64_t start = tb_platform_clock_nanoseconds();
    tb_watcher_change change = TB_ZERO;
    tb_watch_result result = TB_WATCH_TIMEOUT;
    bool marker_is_told = false;

    fixture_start(&fixture, 2);
    fixture_write(&fixture, "one", "text");
    fixture_write(&fixture, "two", "text");
    fixture_write(&fixture, "three", "text");
    /* The clock stands still: only a rescan can be due. */
    start = tb_platform_clock_nanoseconds();
    while (result == TB_WATCH_TIMEOUT &&
           tb_platform_clock_nanoseconds() - start < READ_DEADLINE_NANOSECONDS)
    {
        result = tb_watcher_next(fixture.watcher, READ_WAIT_NANOSECONDS, &change);
    }
    TB_TEST_REQUIRE_UINT(result, ==, TB_WATCH_OK);
    TB_TEST_EXPECT_UINT(change.kind, ==, TB_WATCHER_RESCAN);
    TB_TEST_EXPECT_UINT(change.path.length, ==, 0);
    TB_TEST_EXPECT_STRING(change.path.data, ==, "");

    /* It starts again: a file made now is reported as any other is. Late
     * events about the first three may wait beside it, so the clock moves
     * on with every look until the marker has settled. */
    fixture_write(&fixture, "marker", "text");
    start = tb_platform_clock_nanoseconds();
    while (!marker_is_told && tb_platform_clock_nanoseconds() - start < READ_DEADLINE_NANOSECONDS)
    {
        fixture.now += QUIET;
        if (tb_watcher_next(fixture.watcher, READ_WAIT_NANOSECONDS, &change) != TB_WATCH_OK)
        {
            continue;
        }
        TB_TEST_EXPECT(change.kind != TB_WATCHER_RESCAN);
        marker_is_told =
            change.kind == TB_WATCHER_CHANGED && tb_str_equal(change.path.data, "marker");
    }
    TB_TEST_EXPECT(marker_is_told);

    fixture_remove(&fixture, "one");
    fixture_remove(&fixture, "two");
    fixture_remove(&fixture, "three");
    fixture_remove(&fixture, "marker");
    fixture_end(&fixture);
}

/* With the defaults, time is the engine's clock, and a wait is long enough
 * for the quiet period to pass inside it. */
TB_TEST(core_watcher, the_default_clock_settles_a_change_within_a_wait)
{
    const tb_watcher_options options = {.quiet_nanoseconds = 20000000};
    char root[PATH_CAPACITY] = {0};
    char path[PATH_CAPACITY] = {0};
    size_t required = 0;
    tb_watcher *watcher = NULL;
    tb_watcher_change change = TB_ZERO;

    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, root, sizeof(root)), ==,
                         TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_path_join(tb_fs_native_style(), view(root), view("level.json"), path,
                                      sizeof(path), &required),
                         ==, TB_PATH_OK);
    TB_TEST_REQUIRE_UINT(tb_watcher_open(view(root), &options, &watcher), ==, TB_WATCH_OK);

    TB_TEST_REQUIRE_UINT(tb_fs_write_file(view(path), "{}", 2), ==, TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_watcher_next(watcher, READ_DEADLINE_NANOSECONDS, &change), ==,
                         TB_WATCH_OK);
    TB_TEST_EXPECT_UINT(change.kind, ==, TB_WATCHER_CHANGED);
    TB_TEST_EXPECT_STRING(change.path.data, ==, "level.json");

    tb_watcher_close(watcher);
    (void)tb_fs_remove(view(path));
    (void)tb_fs_remove(view(root));
}

/* A watcher is closed with paths still waiting, and nothing is left behind:
 * the case's check for leaks is the assertion. */
TB_TEST(core_watcher, closing_drops_what_had_not_settled)
{
    watcher_fixture fixture = TB_ZERO;

    fixture_start(&fixture, 0);
    fixture_write(&fixture, "one", "text");
    fixture_write(&fixture, "two", "text");
    TB_TEST_REQUIRE(read_until_pending(&fixture, 2));

    fixture_remove(&fixture, "one");
    fixture_remove(&fixture, "two");
    fixture_end(&fixture);
    tb_watcher_close(NULL);
}

/* A directory that cannot be watched is refused with the watch's reason. */
TB_TEST(core_watcher, a_missing_directory_is_refused)
{
    char root[PATH_CAPACITY] = {0};
    char path[PATH_CAPACITY] = {0};
    size_t required = 0;
    tb_watcher *watcher = NULL;

    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, root, sizeof(root)), ==,
                         TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_path_join(tb_fs_native_style(), view(root), view("missing"), path,
                                      sizeof(path), &required),
                         ==, TB_PATH_OK);
    TB_TEST_EXPECT_UINT(tb_watcher_open(view(path), NULL, &watcher), ==, TB_WATCH_NOT_FOUND);
    TB_TEST_EXPECT(watcher == NULL);
    (void)tb_fs_remove(view(root));
}

TB_TEST(core_watcher, kinds_of_change_have_names)
{
    TB_TEST_EXPECT_STRING(tb_watcher_change_kind_name(TB_WATCHER_CHANGED), ==, "changed");
    TB_TEST_EXPECT_STRING(tb_watcher_change_kind_name(TB_WATCHER_REMOVED), ==, "removed");
    TB_TEST_EXPECT_STRING(tb_watcher_change_kind_name(TB_WATCHER_RESCAN), ==, "rescan");
    TB_TEST_EXPECT_STRING(tb_watcher_change_kind_name((tb_watcher_change_kind)99), ==,
                          "unknown change");
}
