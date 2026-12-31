/* Directory watching on the system the tests run on: a directory of the
 * test's own, real files, and the events the system reports for them.
 *
 * The systems differ in how many events one change makes and in how soon
 * they arrive, so a case waits for the event it expects among whatever else
 * comes, for a generous time, and never asserts that a wait of a fixed
 * length has passed. */
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/platform.h"
#include "badger/str.h"
#include "badger/watch.h"

#include "badger/test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* How long a case waits for an event that must come. */
#define EVENT_DEADLINE_NANOSECONDS UINT64_C(20000000000)
/* One wait within that time. */
#define EVENT_WAIT_NANOSECONDS UINT64_C(100000000)

#define PATH_CAPACITY 4096

/* A directory of the test's own, and the paths made in it. */
typedef struct watch_fixture
{
    char root[PATH_CAPACITY];
    char path[PATH_CAPACITY];
    char other[PATH_CAPACITY];
} watch_fixture;

static tb_path_view view(const char *text)
{
    return TB_LITERAL(tb_path_view){text, tb_str_length(text)};
}

static void fixture_start(watch_fixture *fixture)
{
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, fixture->root, sizeof(fixture->root)), ==,
        TB_FS_OK);
}

/* The full path of a name in the fixture's directory, in `buffer`. */
static tb_path_view fixture_path_in(const watch_fixture *fixture, const char *name, char *buffer)
{
    size_t required = 0;

    TB_TEST_REQUIRE_UINT(tb_path_join(tb_fs_native_style(), view(fixture->root), view(name), buffer,
                                      PATH_CAPACITY, &required),
                         ==, TB_PATH_OK);
    return view(buffer);
}

static tb_path_view fixture_path(watch_fixture *fixture, const char *name)
{
    return fixture_path_in(fixture, name, fixture->path);
}

static void fixture_write(watch_fixture *fixture, const char *name, const char *text)
{
    TB_TEST_REQUIRE_UINT(tb_fs_write_file(fixture_path(fixture, name), text, tb_str_length(text)),
                         ==, TB_FS_OK);
}

static void fixture_make_directory(watch_fixture *fixture, const char *name)
{
    TB_TEST_REQUIRE_UINT(tb_fs_make_directory(fixture_path(fixture, name)), ==, TB_FS_OK);
}

/* Removes a name if it is there: cleaning up after a case that failed half
 * way must not fail again. */
static void fixture_remove(watch_fixture *fixture, const char *name)
{
    (void)tb_fs_remove(fixture_path(fixture, name));
}

static void fixture_end(watch_fixture *fixture)
{
    (void)tb_fs_remove(view(fixture->root));
}

static bool event_is(const tb_watch_event *event, tb_watch_event_kind kind, const char *path)
{
    return event->kind == kind && tb_str_equal(event->path.data, path);
}

/* Reads events until one of `kind` about `path` comes, or the deadline
 * passes. Other events are passed over. */
static bool wait_for_event(tb_watch *watch, tb_watch_event_kind kind, const char *path)
{
    const uint64_t start = tb_platform_clock_nanoseconds();

    while (tb_platform_clock_nanoseconds() - start < EVENT_DEADLINE_NANOSECONDS)
    {
        tb_watch_event event = TB_ZERO;
        const tb_watch_result result = tb_watch_next(watch, EVENT_WAIT_NANOSECONDS, &event);

        if (result == TB_WATCH_OK && event_is(&event, kind, path))
        {
            return true;
        }
        if (result != TB_WATCH_OK && result != TB_WATCH_TIMEOUT)
        {
            return false;
        }
    }
    return false;
}

/* A file that is made, written again, and removed is three kinds of event
 * about its name, relative to the watched directory. */
TB_TEST(platform_watch, a_file_made_changed_and_removed_is_reported)
{
    watch_fixture fixture = TB_ZERO;
    tb_watch *watch = NULL;

    fixture_start(&fixture);
    TB_TEST_REQUIRE_UINT(tb_watch_open(view(fixture.root), NULL, &watch), ==, TB_WATCH_OK);
    TB_TEST_REQUIRE(watch != NULL);

    fixture_write(&fixture, "asset.txt", "one");
    TB_TEST_EXPECT(wait_for_event(watch, TB_WATCH_CREATED, "asset.txt"));

    fixture_write(&fixture, "asset.txt", "one and more");
    TB_TEST_EXPECT(wait_for_event(watch, TB_WATCH_MODIFIED, "asset.txt"));

    fixture_remove(&fixture, "asset.txt");
    TB_TEST_EXPECT(wait_for_event(watch, TB_WATCH_REMOVED, "asset.txt"));

    tb_watch_close(watch);
    fixture_end(&fixture);
}

/* A rename is one event with both names where the system gives both
 * together, and otherwise the old name removed and the new one created.
 * Either way both names are told, and a renamed event carries the old one. */
TB_TEST(platform_watch, a_rename_tells_both_names)
{
    watch_fixture fixture = TB_ZERO;
    tb_watch *watch = NULL;
    uint64_t start = 0;
    bool old_is_told = false;
    bool new_is_told = false;

    fixture_start(&fixture);
    fixture_write(&fixture, "before.txt", "text");
    TB_TEST_REQUIRE_UINT(tb_watch_open(view(fixture.root), NULL, &watch), ==, TB_WATCH_OK);

    TB_TEST_REQUIRE_UINT(tb_fs_rename(fixture_path_in(&fixture, "before.txt", fixture.path),
                                      fixture_path_in(&fixture, "after.txt", fixture.other)),
                         ==, TB_FS_OK);
    start = tb_platform_clock_nanoseconds();
    while ((!old_is_told || !new_is_told) &&
           tb_platform_clock_nanoseconds() - start < EVENT_DEADLINE_NANOSECONDS)
    {
        tb_watch_event event = TB_ZERO;

        if (tb_watch_next(watch, EVENT_WAIT_NANOSECONDS, &event) != TB_WATCH_OK)
        {
            continue;
        }
        if (event_is(&event, TB_WATCH_RENAMED, "after.txt"))
        {
            TB_TEST_REQUIRE(event.old_path.data != NULL);
            TB_TEST_EXPECT_STRING(event.old_path.data, ==, "before.txt");
            TB_TEST_EXPECT_UINT(event.old_path.length, ==, tb_str_length("before.txt"));
            old_is_told = true;
            new_is_told = true;
        }
        else if (event_is(&event, TB_WATCH_REMOVED, "before.txt"))
        {
            TB_TEST_EXPECT(event.old_path.data == NULL);
            old_is_told = true;
        }
        else if (event_is(&event, TB_WATCH_CREATED, "after.txt"))
        {
            new_is_told = true;
        }
    }
    TB_TEST_EXPECT(old_is_told);
    TB_TEST_EXPECT(new_is_told);

    tb_watch_close(watch);
    fixture_remove(&fixture, "after.txt");
    fixture_remove(&fixture, "before.txt");
    fixture_end(&fixture);
}

/* Without the option, what happens inside a subdirectory is not the
 * watch's business: only the subdirectory's own coming is. The file made
 * in the watched directory afterwards shows that the events before it have
 * all been read. */
TB_TEST(platform_watch, a_subdirectory_is_not_watched_unless_asked)
{
    watch_fixture fixture = TB_ZERO;
    tb_watch *watch = NULL;
    uint64_t start = 0;
    bool directory_is_told = false;
    bool inner_is_told = false;
    bool marker_is_told = false;

    fixture_start(&fixture);
    TB_TEST_REQUIRE_UINT(tb_watch_open(view(fixture.root), NULL, &watch), ==, TB_WATCH_OK);

    fixture_make_directory(&fixture, "sub");
    fixture_write(&fixture, "sub/inner.txt", "text");
    fixture_write(&fixture, "marker.txt", "text");
    start = tb_platform_clock_nanoseconds();
    while (!marker_is_told && tb_platform_clock_nanoseconds() - start < EVENT_DEADLINE_NANOSECONDS)
    {
        tb_watch_event event = TB_ZERO;

        if (tb_watch_next(watch, EVENT_WAIT_NANOSECONDS, &event) != TB_WATCH_OK)
        {
            continue;
        }
        directory_is_told = directory_is_told || event_is(&event, TB_WATCH_CREATED, "sub");
        marker_is_told = event_is(&event, TB_WATCH_CREATED, "marker.txt");
        if (tb_str_starts_with(event.path.data, "sub/"))
        {
            inner_is_told = true;
        }
    }
    TB_TEST_EXPECT(directory_is_told);
    TB_TEST_EXPECT(marker_is_told);
    TB_TEST_EXPECT(!inner_is_told);

    tb_watch_close(watch);
    fixture_remove(&fixture, "marker.txt");
    fixture_remove(&fixture, "sub/inner.txt");
    fixture_remove(&fixture, "sub");
    fixture_end(&fixture);
}

/* A recursive watch reports what happens beneath: in a directory that was
 * there when the watch was opened, and in one that came later. The paths
 * have a slash between their names on every system. */
TB_TEST(platform_watch, a_recursive_watch_reports_what_is_beneath)
{
    const tb_watch_options options = {.recursive = true};
    watch_fixture fixture = TB_ZERO;
    tb_watch *watch = NULL;

    fixture_start(&fixture);
    fixture_make_directory(&fixture, "early");
    TB_TEST_REQUIRE_UINT(tb_watch_open(view(fixture.root), &options, &watch), ==, TB_WATCH_OK);

    fixture_write(&fixture, "early/inner.txt", "text");
    TB_TEST_EXPECT(wait_for_event(watch, TB_WATCH_CREATED, "early/inner.txt"));

    fixture_make_directory(&fixture, "late");
    fixture_write(&fixture, "late/inner.txt", "text");
    TB_TEST_EXPECT(wait_for_event(watch, TB_WATCH_CREATED, "late/inner.txt"));

    fixture_make_directory(&fixture, "late/deeper");
    fixture_write(&fixture, "late/deeper/leaf.txt", "text");
    TB_TEST_EXPECT(wait_for_event(watch, TB_WATCH_CREATED, "late/deeper/leaf.txt"));

    tb_watch_close(watch);
    fixture_remove(&fixture, "late/deeper/leaf.txt");
    fixture_remove(&fixture, "late/deeper");
    fixture_remove(&fixture, "late/inner.txt");
    fixture_remove(&fixture, "late");
    fixture_remove(&fixture, "early/inner.txt");
    fixture_remove(&fixture, "early");
    fixture_end(&fixture);
}

/* A recursive watch keeps up with a tree that changes shape: a directory
 * that is renamed is still watched under its new name; one that is moved
 * out of the tree is reported gone, and what happens in it afterwards is
 * no longer the watch's business; and one that is removed is forgotten.
 * More directories than a table of them first has room for are watched. */
TB_TEST(platform_watch, a_recursive_watch_follows_a_tree_that_changes_shape)
{
    enum
    {
        SIBLING_COUNT = 20
    };
    const tb_watch_options options = {.recursive = true};
    watch_fixture fixture = TB_ZERO;
    watch_fixture outside = TB_ZERO;
    tb_watch *watch = NULL;
    uint64_t start = 0;
    bool marker_is_told = false;
    bool moved_is_told = false;
    char name[32] = {0};

    fixture_start(&fixture);
    fixture_start(&outside);
    fixture_make_directory(&fixture, "old");
    fixture_make_directory(&fixture, "old/deep");
    for (size_t index = 0; index < SIBLING_COUNT; index++)
    {
        (void)tb_fmt_buffer(name, sizeof(name), "sibling-%02zu", index);
        fixture_make_directory(&fixture, name);
    }
    TB_TEST_REQUIRE_UINT(tb_watch_open(view(fixture.root), &options, &watch), ==, TB_WATCH_OK);

    /* Watched beneath every one of them. */
    fixture_write(&fixture, "sibling-19/inner.txt", "text");
    TB_TEST_EXPECT(wait_for_event(watch, TB_WATCH_CREATED, "sibling-19/inner.txt"));

    /* Renamed: what happens beneath is told under the new name. */
    TB_TEST_REQUIRE_UINT(tb_fs_rename(fixture_path_in(&fixture, "old", fixture.path),
                                      fixture_path_in(&fixture, "new", fixture.other)),
                         ==, TB_FS_OK);
    fixture_write(&fixture, "new/deep/leaf.txt", "text");
    TB_TEST_EXPECT(wait_for_event(watch, TB_WATCH_CREATED, "new/deep/leaf.txt"));

    /* Moved out of the tree: it is gone, and so is the watch's interest. */
    TB_TEST_REQUIRE_UINT(tb_fs_rename(fixture_path_in(&fixture, "new", fixture.path),
                                      fixture_path_in(&outside, "moved", outside.other)),
                         ==, TB_FS_OK);
    TB_TEST_EXPECT(wait_for_event(watch, TB_WATCH_REMOVED, "new"));
    fixture_write(&outside, "moved/deep/after.txt", "text");
    fixture_write(&fixture, "marker.txt", "text");
    start = tb_platform_clock_nanoseconds();
    while (!marker_is_told && tb_platform_clock_nanoseconds() - start < EVENT_DEADLINE_NANOSECONDS)
    {
        tb_watch_event event = TB_ZERO;

        if (tb_watch_next(watch, EVENT_WAIT_NANOSECONDS, &event) != TB_WATCH_OK)
        {
            continue;
        }
        marker_is_told = event_is(&event, TB_WATCH_CREATED, "marker.txt");
        if (tb_str_ends_with(event.path.data, "after.txt"))
        {
            moved_is_told = true;
        }
    }
    TB_TEST_EXPECT(marker_is_told);
    TB_TEST_EXPECT(!moved_is_told);

    /* Made and removed: both are told, and the watch goes on. */
    fixture_make_directory(&fixture, "brief");
    TB_TEST_EXPECT(wait_for_event(watch, TB_WATCH_CREATED, "brief"));
    fixture_remove(&fixture, "brief");
    TB_TEST_EXPECT(wait_for_event(watch, TB_WATCH_REMOVED, "brief"));
    fixture_write(&fixture, "sibling-00/last.txt", "text");
    TB_TEST_EXPECT(wait_for_event(watch, TB_WATCH_CREATED, "sibling-00/last.txt"));

    tb_watch_close(watch);
    fixture_remove(&outside, "moved/deep/after.txt");
    fixture_remove(&outside, "moved/deep/leaf.txt");
    fixture_remove(&outside, "moved/deep");
    fixture_remove(&outside, "moved");
    fixture_end(&outside);
    fixture_remove(&fixture, "marker.txt");
    fixture_remove(&fixture, "sibling-19/inner.txt");
    fixture_remove(&fixture, "sibling-00/last.txt");
    for (size_t index = 0; index < SIBLING_COUNT; index++)
    {
        (void)tb_fmt_buffer(name, sizeof(name), "sibling-%02zu", index);
        fixture_remove(&fixture, name);
    }
    fixture_end(&fixture);
}

/* A wait with no limit returns when the event comes. */
TB_TEST(platform_watch, a_wait_with_no_limit_ends_with_the_event)
{
    watch_fixture fixture = TB_ZERO;
    tb_watch *watch = NULL;
    tb_watch_event event = TB_ZERO;

    fixture_start(&fixture);
    TB_TEST_REQUIRE_UINT(tb_watch_open(view(fixture.root), NULL, &watch), ==, TB_WATCH_OK);
    fixture_write(&fixture, "awaited.txt", "text");
    TB_TEST_REQUIRE_UINT(tb_watch_next(watch, TB_WATCH_WAIT_FOREVER, &event), ==, TB_WATCH_OK);
    TB_TEST_EXPECT_STRING(event.path.data, ==, "awaited.txt");

    tb_watch_close(watch);
    fixture_remove(&fixture, "awaited.txt");
    fixture_end(&fixture);
}

/* A name is UTF-8 on every system, whatever the system keeps it as. */
TB_TEST(platform_watch, a_name_is_reported_in_utf8)
{
    /* "café 日本.txt" */
    static const char name[] = "caf\xC3\xA9 \xE6\x97\xA5\xE6\x9C\xAC.txt";
    watch_fixture fixture = TB_ZERO;
    tb_watch *watch = NULL;

    fixture_start(&fixture);
    TB_TEST_REQUIRE_UINT(tb_watch_open(view(fixture.root), NULL, &watch), ==, TB_WATCH_OK);

    fixture_write(&fixture, name, "text");
    TB_TEST_EXPECT(wait_for_event(watch, TB_WATCH_CREATED, name));

    tb_watch_close(watch);
    fixture_remove(&fixture, name);
    fixture_end(&fixture);
}

/* A watch on a directory where nothing happens has nothing to say: a poll
 * returns at once and a short wait ends, both with a timeout, and the event
 * is zeroed. */
TB_TEST(platform_watch, a_quiet_directory_times_out)
{
    watch_fixture fixture = TB_ZERO;
    tb_watch *watch = NULL;
    tb_watch_event event = {.kind = TB_WATCH_OVERFLOW, .path = {"junk", 4}};

    fixture_start(&fixture);
    TB_TEST_REQUIRE_UINT(tb_watch_open(view(fixture.root), NULL, &watch), ==, TB_WATCH_OK);

    TB_TEST_EXPECT_UINT(tb_watch_next(watch, 0, &event), ==, TB_WATCH_TIMEOUT);
    TB_TEST_EXPECT(event.path.data == NULL);
    TB_TEST_EXPECT_UINT(event.path.length, ==, 0);
    TB_TEST_EXPECT_UINT(tb_watch_next(watch, 1000000, &event), ==, TB_WATCH_TIMEOUT);

    tb_watch_close(watch);
    fixture_end(&fixture);
}

/* Each way a path can fail to be a directory to watch has its own result,
 * and leaves no watch behind. */
TB_TEST(platform_watch, what_is_not_a_directory_is_refused_with_a_reason)
{
    static const char with_nul[] = "a\0b";
    watch_fixture fixture = TB_ZERO;
    tb_watch *watch = NULL;

    fixture_start(&fixture);
    fixture_write(&fixture, "file.txt", "text");

    TB_TEST_EXPECT_UINT(tb_watch_open(fixture_path(&fixture, "missing"), NULL, &watch), ==,
                        TB_WATCH_NOT_FOUND);
    TB_TEST_EXPECT(watch == NULL);
    TB_TEST_EXPECT_UINT(tb_watch_open(fixture_path(&fixture, "file.txt"), NULL, &watch), ==,
                        TB_WATCH_NOT_DIRECTORY);
    TB_TEST_EXPECT(watch == NULL);
    TB_TEST_EXPECT_UINT(tb_watch_open(TB_LITERAL(tb_path_view){0}, NULL, &watch), ==,
                        TB_WATCH_INVALID);
    TB_TEST_EXPECT_UINT(tb_watch_open(TB_LITERAL(tb_path_view){with_nul, 3}, NULL, &watch), ==,
                        TB_WATCH_INVALID);
    TB_TEST_EXPECT(watch == NULL);

    fixture_remove(&fixture, "file.txt");
    fixture_end(&fixture);
}

/* When the watched directory itself is removed, the watch says so, and
 * goes on saying so. */
TB_TEST(platform_watch, a_removed_directory_ends_the_watch)
{
    watch_fixture fixture = TB_ZERO;
    tb_watch *watch = NULL;
    uint64_t start = 0;
    tb_watch_result result = TB_WATCH_TIMEOUT;
    tb_watch_event event = TB_ZERO;

    fixture_start(&fixture);
    TB_TEST_REQUIRE_UINT(tb_watch_open(view(fixture.root), NULL, &watch), ==, TB_WATCH_OK);

    TB_TEST_REQUIRE_UINT(tb_fs_remove(view(fixture.root)), ==, TB_FS_OK);
    start = tb_platform_clock_nanoseconds();
    while ((result == TB_WATCH_TIMEOUT || result == TB_WATCH_OK) &&
           tb_platform_clock_nanoseconds() - start < EVENT_DEADLINE_NANOSECONDS)
    {
        result = tb_watch_next(watch, EVENT_WAIT_NANOSECONDS, &event);
    }
    TB_TEST_EXPECT_UINT(result, ==, TB_WATCH_NOT_FOUND);
    TB_TEST_EXPECT_UINT(tb_watch_next(watch, 0, &event), ==, TB_WATCH_NOT_FOUND);

    tb_watch_close(watch);
}

/* With the smallest buffer and many files made at once, a system either
 * reports every one of them or says that it lost some. It never does
 * neither. */
TB_TEST(platform_watch, many_changes_are_all_reported_or_an_overflow_says_so)
{
    enum
    {
        FILE_COUNT = 300
    };
    const tb_watch_options options = {.buffer_size = 1};
    watch_fixture fixture = TB_ZERO;
    tb_watch *watch = NULL;
    uint64_t start = 0;
    bool is_seen[FILE_COUNT] = {false};
    size_t seen_count = 0;
    bool has_overflowed = false;
    char name[32] = {0};

    fixture_start(&fixture);
    TB_TEST_REQUIRE_UINT(tb_watch_open(view(fixture.root), &options, &watch), ==, TB_WATCH_OK);

    for (size_t index = 0; index < FILE_COUNT; index++)
    {
        (void)tb_fmt_buffer(name, sizeof(name), "file-%03zu.txt", index);
        fixture_write(&fixture, name, "text");
    }
    start = tb_platform_clock_nanoseconds();
    while (seen_count < FILE_COUNT && !has_overflowed &&
           tb_platform_clock_nanoseconds() - start < EVENT_DEADLINE_NANOSECONDS)
    {
        tb_watch_event event = TB_ZERO;

        if (tb_watch_next(watch, EVENT_WAIT_NANOSECONDS, &event) != TB_WATCH_OK)
        {
            continue;
        }
        if (event.kind == TB_WATCH_OVERFLOW)
        {
            TB_TEST_EXPECT_UINT(event.path.length, ==, 0);
            TB_TEST_EXPECT_STRING(event.path.data, ==, "");
            has_overflowed = true;
            continue;
        }
        for (size_t index = 0; index < FILE_COUNT && event.kind == TB_WATCH_CREATED; index++)
        {
            (void)tb_fmt_buffer(name, sizeof(name), "file-%03zu.txt", index);
            if (!is_seen[index] && tb_str_equal(event.path.data, name))
            {
                is_seen[index] = true;
                seen_count++;
            }
        }
    }
    TB_TEST_CONTEXT("%zu of %d files reported, overflow %d", seen_count, (int)FILE_COUNT,
                    (int)has_overflowed);
    TB_TEST_EXPECT(has_overflowed || seen_count == FILE_COUNT);

    tb_watch_close(watch);
    for (size_t index = 0; index < FILE_COUNT; index++)
    {
        (void)tb_fmt_buffer(name, sizeof(name), "file-%03zu.txt", index);
        fixture_remove(&fixture, name);
    }
    fixture_end(&fixture);
}

/* Closing a watch that still holds events it was never asked for releases
 * them: the case's check for leaks is the assertion. */
TB_TEST(platform_watch, closing_drops_the_events_that_were_not_read)
{
    watch_fixture fixture = TB_ZERO;
    tb_watch *watch = NULL;

    fixture_start(&fixture);
    TB_TEST_REQUIRE_UINT(tb_watch_open(view(fixture.root), NULL, &watch), ==, TB_WATCH_OK);
    fixture_write(&fixture, "one.txt", "text");
    fixture_write(&fixture, "two.txt", "text");
    /* Read up to the first, which leaves the second waiting in the watch
     * on the systems that hand over several at once. */
    TB_TEST_EXPECT(wait_for_event(watch, TB_WATCH_CREATED, "one.txt"));
    tb_watch_close(watch);
    tb_watch_close(NULL);

    fixture_remove(&fixture, "one.txt");
    fixture_remove(&fixture, "two.txt");
    fixture_end(&fixture);
}

TB_TEST(platform_watch, results_and_kinds_have_names)
{
    TB_TEST_EXPECT_STRING(tb_watch_result_name(TB_WATCH_OK), ==, "ok");
    TB_TEST_EXPECT_STRING(tb_watch_result_name(TB_WATCH_TIMEOUT), ==, "timeout");
    TB_TEST_EXPECT_STRING(tb_watch_result_name(TB_WATCH_NOT_FOUND), ==, "not found");
    TB_TEST_EXPECT_STRING(tb_watch_result_name(TB_WATCH_NOT_DIRECTORY), ==, "not a directory");
    TB_TEST_EXPECT_STRING(tb_watch_result_name(TB_WATCH_ACCESS), ==, "access denied");
    TB_TEST_EXPECT_STRING(tb_watch_result_name(TB_WATCH_INVALID), ==, "invalid argument");
    TB_TEST_EXPECT_STRING(tb_watch_result_name(TB_WATCH_NO_MEMORY), ==, "out of memory");
    TB_TEST_EXPECT_STRING(tb_watch_result_name(TB_WATCH_UNAVAILABLE), ==, "unavailable");
    TB_TEST_EXPECT_STRING(tb_watch_result_name(TB_WATCH_OS_ERROR), ==, "operating system error");
    TB_TEST_EXPECT_STRING(tb_watch_result_name((tb_watch_result)99), ==, "unknown result");

    TB_TEST_EXPECT_STRING(tb_watch_event_kind_name(TB_WATCH_CREATED), ==, "created");
    TB_TEST_EXPECT_STRING(tb_watch_event_kind_name(TB_WATCH_MODIFIED), ==, "modified");
    TB_TEST_EXPECT_STRING(tb_watch_event_kind_name(TB_WATCH_REMOVED), ==, "removed");
    TB_TEST_EXPECT_STRING(tb_watch_event_kind_name(TB_WATCH_RENAMED), ==, "renamed");
    TB_TEST_EXPECT_STRING(tb_watch_event_kind_name(TB_WATCH_OVERFLOW), ==, "overflow");
    TB_TEST_EXPECT_STRING(tb_watch_event_kind_name((tb_watch_event_kind)99), ==, "unknown event");
}
