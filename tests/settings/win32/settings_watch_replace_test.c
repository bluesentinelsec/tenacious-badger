/* A followed settings file that is out of reach for a moment after it
 * changed: what Windows shows a reader while an editor replaces a file by
 * renaming another over it, made to happen when the test says (#751).
 *
 * The file is marked for deletion through a handle that stays open. Until
 * the handle is closed the name stays, and every open of it is refused, as a
 * reader that meets a rename in progress is refused; then the name is gone
 * for a moment, and the file is made again and, after another moment,
 * written. Marking a file is no change to its directory, so the watch sees the
 * change the test made before it, and loads the file while it is held. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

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
/* The quiet period, on the clock the case moves by hand. */
#define QUIET UINT64_C(1000)
/* What the case sleeps between two looks. */
#define LOOK_NANOSECONDS UINT64_C(5000000)
/* How long the file is held: long beyond the moment the system reports the
 * change, so that the reload meets it held. */
#define HOLD_NANOSECONDS UINT64_C(300000000)
/* How long the file made again is empty: many times the pause between two
 * tries, so that a reload meets it empty. */
#define EMPTY_NANOSECONDS UINT64_C(200000000)
/* How long the followed file tries again: far beyond the hold, so that only
 * a reload that does not try again reports the file unread. */
#define RETRY_NANOSECONDS UINT64_C(10000000000)

typedef struct replace_fixture
{
    char root[PATH_CAPACITY];
    char path[PATH_CAPACITY];
    tb_settings *settings;
    tb_setting *workers;
    uint64_t now;
    size_t calls;
    size_t unread;
    tb_settings_reload_result result;
    tb_fs_result file;
    HANDLE held;
    /* Set as the file is let go: what a poll read since may be half of it. */
    tb_platform_atomic_u32 is_released;
    tb_fs_result emptied;
    tb_fs_result written;
} replace_fixture;

static const char changed[] = "service.workers = 12\n";

static tb_path_view view(const char *text)
{
    return TB_LITERAL(tb_path_view){text, tb_str_length(text)};
}

static uint64_t fixture_clock(void *context)
{
    const replace_fixture *const fixture = (const replace_fixture *)context;

    return fixture->now;
}

static void on_reload(void *context, const tb_settings_reload *reload)
{
    replace_fixture *const fixture = (replace_fixture *)context;

    fixture->calls++;
    fixture->result = reload->result;
    fixture->file = reload->file;
    if (reload->result == TB_SETTINGS_RELOAD_UNREAD)
    {
        fixture->unread++;
    }
}

static void release_later(void *context)
{
    replace_fixture *const fixture = (replace_fixture *)context;

    tb_platform_sleep(HOLD_NANOSECONDS);
    tb_platform_atomic_u32_store(&fixture->is_released, 1);
    (void)CloseHandle(fixture->held);
    fixture->emptied = tb_fs_write_file(view(fixture->path), "", 0);
    tb_platform_sleep(EMPTY_NANOSECONDS);
    fixture->written = tb_fs_write_file(view(fixture->path), changed, sizeof(changed) - 1);
}

/* Mark the file for deletion through a handle kept open: its name stays,
 * and no one may open it, until the handle is closed. */
static HANDLE hold_for_deletion(const char *path)
{
    WCHAR wide[PATH_CAPACITY] = {0};
    FILE_DISPOSITION_INFO disposition = {.DeleteFile = TRUE};
    HANDLE handle = NULL;

    TB_TEST_REQUIRE(MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, PATH_CAPACITY) > 0);
    handle = CreateFileW(wide, DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    TB_TEST_REQUIRE(handle != INVALID_HANDLE_VALUE);
    TB_TEST_REQUIRE(
        SetFileInformationByHandle(handle, FileDispositionInfo, &disposition, sizeof(disposition)));
    return handle;
}

/* A followed file that cannot be opened for a moment after it changed is
 * loaded once it can be and is whole: it is neither reported unread nor
 * loaded while it is empty. */
TB_TEST(settings_watch, a_followed_file_out_of_reach_for_a_moment_after_it_changed_is_still_loaded)
{
    replace_fixture fixture = {0};
    tb_settings_watch_options options = {0};
    tb_settings_watch *watch = NULL;
    tb_thread thread = {0};
    size_t required = 0;
    uint64_t start = 0;
    bool is_joined = false;

    fixture.now = 1;
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, fixture.root, sizeof(fixture.root)), ==,
        TB_FS_OK);
    TB_TEST_REQUIRE_UINT(tb_path_join(tb_fs_native_style(), view(fixture.root), view("service.cfg"),
                                      fixture.path, sizeof(fixture.path), &required),
                         ==, TB_PATH_OK);
    fixture.settings = tb_settings_create();
    tb_settings_add_family(fixture.settings,
                           TB_TEMPORARY(tb_settings_family, .name = "service", .title = "Service"));
    fixture.workers = tb_settings_add(
        fixture.settings,
        TB_TEMPORARY(tb_setting_definition, .name = "service.workers", .type = TB_SETTING_INTEGER,
                     .integer = {.default_value = 4, .minimum = 1, .maximum = 64}));
    TB_TEST_REQUIRE_UINT(tb_fs_write_file(view(fixture.path), "service.workers = 8\n", 20), ==,
                         TB_FS_OK);
    options.quiet_nanoseconds = QUIET;
    options.clock = fixture_clock;
    options.clock_context = &fixture;
    options.on_reload = on_reload;
    options.context = &fixture;
    options.retry.total_nanoseconds = RETRY_NANOSECONDS;
    TB_TEST_REQUIRE_UINT(tb_settings_watch_file(fixture.settings, TB_SETTING_LAYER_DEFAULT_FILE,
                                                view(fixture.path), &options, &watch),
                         ==, TB_WATCH_OK);
    TB_TEST_REQUIRE_UINT(tb_settings_load_file(fixture.settings, TB_SETTING_LAYER_DEFAULT_FILE,
                                               view(fixture.path), NULL, NULL),
                         ==, TB_FS_OK);

    TB_TEST_REQUIRE_UINT(tb_fs_write_file(view(fixture.path), changed, sizeof(changed) - 1), ==,
                         TB_FS_OK);
    fixture.held = hold_for_deletion(fixture.path);
    {
        tb_fs_buffer refused = {0};
        /* The primitive, asked now, is refused: it does not try again. */
        TB_TEST_EXPECT_UINT(tb_fs_read_file(view(fixture.path), NULL, 100, &refused), ==,
                            TB_FS_ACCESS);
    }
    tb_thread_create(&thread, release_later, &fixture);
    start = tb_platform_clock_nanoseconds();
    while (fixture.calls == 0 &&
           tb_platform_clock_nanoseconds() - start < CHANGE_DEADLINE_NANOSECONDS)
    {
        fixture.now += QUIET;
        if (tb_settings_watch_poll(watch) == TB_WATCH_TIMEOUT)
        {
            tb_platform_sleep(LOOK_NANOSECONDS);
        }
        /* The clock the case moves would call the file quiet while it is
         * written, so it stands still until the writer is done. */
        if (!is_joined && tb_platform_atomic_u32_load(&fixture.is_released) != 0)
        {
            tb_thread_join(&thread);
            is_joined = true;
        }
    }
    if (!is_joined)
    {
        tb_thread_join(&thread);
    }
    TB_TEST_EXPECT_UINT(fixture.emptied, ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(fixture.written, ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(fixture.calls, ==, 1);
    TB_TEST_EXPECT_UINT(fixture.unread, ==, 0);
    TB_TEST_EXPECT_UINT(fixture.file, ==, TB_FS_OK);
    TB_TEST_EXPECT_UINT(fixture.result, ==, TB_SETTINGS_RELOAD_OK);
    TB_TEST_EXPECT_INT(tb_setting_integer(fixture.workers), ==, 12);

    tb_settings_watch_close(watch);
    tb_settings_destroy(fixture.settings);
    (void)tb_fs_remove(view(fixture.path));
    (void)tb_fs_remove(view(fixture.root));
}
