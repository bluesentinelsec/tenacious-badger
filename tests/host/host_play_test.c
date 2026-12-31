/* A game: one scene that is the whole program, whose files are inside it. Its
 * command line, called as its main calls it; the run with nothing beside the
 * executable, on the null renderer; its pause menu, which has no home to
 * return to; and a program damaged on its way, which is refused before
 * anything plays. */
#include "host/host_commands.h"

#include "badger/cli.h"
#include "badger/fmt.h"
#include "badger/font_catalog.h"
#include "badger/fs.h"
#include "badger/host.h"
#include "badger/package.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/vfs.h"

#include "badger/test.h"

#include <stdlib.h>

/* The most bytes a file of the host's content has. */
#define CONTENT_FILE_MOST ((size_t)1 << 20)

/* A file of the game's own. */
#define GAME_FILE "level/first.txt"

/* What the scene was told. */
typedef struct game_record
{
    int entered;
    int draws;
    int pauses;
    int destroyed;
    bool found_its_file;
} game_record;

static game_record record = {0};

static bool game_create(tb_host_context *context, void **state)
{
    tb_vfs_info info = TB_ZERO;

    (void)state;
    record.found_its_file = tb_vfs_query(tb_host_context_files(context), GAME_FILE,
                                         sizeof(GAME_FILE) - 1, &info) == TB_VFS_OK;
    return true;
}

static void game_enter(tb_host_context *context, void *state)
{
    (void)context;
    (void)state;
    record.entered++;
}

static void game_draw(tb_host_context *context, void *state, const tb_host_time *time)
{
    (void)context;
    (void)state;
    (void)time;
    record.draws++;
}

static void game_pause(tb_host_context *context, void *state)
{
    (void)context;
    (void)state;
    record.pauses++;
}

static void game_destroy(tb_host_context *context, void *state)
{
    (void)context;
    (void)state;
    record.destroyed++;
}

static const tb_host_scene game_scene = {.create = game_create,
                                         .enter = game_enter,
                                         .draw = game_draw,
                                         .pause = game_pause,
                                         .destroy = game_destroy};

/* A game with the host's screens and a file of its own packed inside it. */
typedef struct game_case
{
    tb_stream package;
    tb_vfs_archive files;
    tb_host_game game;
} game_case;

static void open_case(game_case *made)
{
    static const char *const screens[] = {"Content/UI/home.json", "Content/UI/host.theme.json",
                                          "Content/UI/options_menu.json", "Content/UI/pause.json"};
    tb_package_writer *writer = NULL;
    tb_font_catalog *const fonts = tb_font_catalog_create(NULL);
    const size_t font_count = tb_font_catalog_count(fonts);

    tb_font_catalog_destroy(fonts);
    if (font_count == 0)
    {
        TB_TEST_SKIP("this build of the engine carries no fonts");
    }
    tb_stream_open_buffer(NULL, &made->package);
    TB_TEST_REQUIRE_UINT(tb_package_writer_create(&made->package, NULL, NULL, &writer), ==,
                         TB_PACKAGE_OK);
    TB_TEST_REQUIRE_UINT(tb_package_add(writer, GAME_FILE, sizeof(GAME_FILE) - 1, "one", 3, 0), ==,
                         TB_PACKAGE_OK);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(screens); index++)
    {
        char *const path = tb_fmt_string(NULL, "%s/%s", TB_HOST_TEST_CONTENT, screens[index]);
        tb_fs_buffer bytes = {0};
        TB_TEST_REQUIRE_UINT(tb_fs_read_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)},
                                             NULL, CONTENT_FILE_MOST, &bytes),
                             ==, TB_FS_OK);
        TB_TEST_REQUIRE_UINT(tb_package_add(writer, screens[index], tb_str_length(screens[index]),
                                            bytes.data, bytes.length, 1),
                             ==, TB_PACKAGE_OK);
        tb_fs_buffer_free(&bytes);
        tb_str_free(NULL, path);
    }
    TB_TEST_REQUIRE_UINT(tb_package_writer_finish(writer), ==, TB_PACKAGE_OK);
    tb_package_writer_destroy(writer);
    made->files.bytes = tb_stream_buffer_bytes(&made->package, &made->files.size);
    made->game = TB_LITERAL(tb_host_game){.name = "host_play_test",
                                          .title = "Play Test",
                                          .description = "Records what the host tells it.\n\n",
                                          .version = "1.2.3",
                                          .scene = &game_scene,
                                          .files = &made->files,
                                          .developer = true};
    record = TB_LITERAL(game_record){0};
}

static void close_case(game_case *made)
{
    (void)tb_stream_close(&made->package);
}

/* Play with the arguments every run here gives, and two of its own: nothing
 * drawn, nothing heard, a window that need not have the focus, and no
 * player's file read. */
static int play(const game_case *made, const char *first, const char *second)
{
    const char *const arguments[] = {"host_play_test",
                                     "--renderer=null",
                                     "--no-audio",
                                     "--settings-file=host_play_test_has_no_settings.cfg",
                                     "--set=gameplay.pause_when_unfocused=false",
                                     "--set=display.window_mode=windowed",
                                     "--log-file=host_play_test.log",
                                     first,
                                     second};

    return tb_host_play_command(&made->game, TB_TEST_COUNT_OF(arguments), arguments);
}

static void require_windowing(void)
{
    tb_window_system *system = NULL;

    if (tb_window_system_open(NULL, &system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    tb_window_system_close(system);
}

/* What needs no window: help and the version, a check that the program is
 * whole, and each mistake, which is a usage error. */
TB_TEST(host_play, a_command_line_is_read_before_anything_opens)
{
    static const struct
    {
        const char *argument;
        int status;
    } cases[] = {{"--help", EXIT_SUCCESS},
                 {"--version", EXIT_SUCCESS},
                 {"--selftest", EXIT_SUCCESS},
                 {"--colour", TB_CLI_EXIT_USAGE},
                 {"--set=nothing", TB_CLI_EXIT_USAGE},
                 {"--set=no.such_setting=1", TB_CLI_EXIT_USAGE},
                 {"--renderer=crayons", TB_CLI_EXIT_USAGE},
                 {"--navigate=jump", TB_CLI_EXIT_USAGE},
                 {"--log-file=no/such/directory/file.log", EXIT_FAILURE}};
    game_case made = TB_ZERO;

    open_case(&made);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(cases); index++)
    {
        const char *const arguments[] = {"host_play_test",
                                         "--settings-file=host_play_test_has_no_settings.cfg",
                                         cases[index].argument};
        TB_TEST_CONTEXT("%s", cases[index].argument);
        TB_TEST_EXPECT_INT(tb_host_play_command(&made.game, TB_TEST_COUNT_OF(arguments), arguments),
                           ==, cases[index].status);
    }
    tb_test_context_clear();
    TB_TEST_EXPECT_INT(record.entered, ==, 0);
    close_case(&made);
}

/* With no directory beside the executable, the scene plays from what the
 * program carries, its own file among it. */
TB_TEST(host_play, a_game_plays_from_the_files_it_carries)
{
    game_case made = TB_ZERO;

    require_windowing();
    open_case(&made);
    TB_TEST_EXPECT_INT(play(&made, "--frames=20", "--software"), ==, EXIT_SUCCESS);
    TB_TEST_EXPECT_INT(record.entered, ==, 1);
    TB_TEST_EXPECT_INT(record.draws, >, 0);
    TB_TEST_EXPECT_INT(record.destroyed, ==, 1);
    TB_TEST_EXPECT(record.found_its_file);
    close_case(&made);
}

/* The last item of the pause menu, two down, is the exit: the return to a
 * home screen, which would be between them, is not there. */
TB_TEST(host_play, the_pause_menu_has_no_home_to_return_to)
{
    game_case made = TB_ZERO;

    require_windowing();
    open_case(&made);
    TB_TEST_EXPECT_INT(play(&made, "--frames=2000", "--navigate=menu,down,down,accept,accept"), ==,
                       EXIT_SUCCESS);
    TB_TEST_EXPECT_INT(record.pauses, ==, 1);
    TB_TEST_EXPECT_INT(record.destroyed, ==, 1);
    TB_TEST_EXPECT_INT(record.draws, <, 1000);
    close_case(&made);
}

/* Cut short as a download may be, what it carries is refused, and nothing
 * plays. */
TB_TEST(host_play, a_damaged_program_is_refused)
{
    game_case made = TB_ZERO;

    open_case(&made);
    made.files.size -= 1;
    TB_TEST_EXPECT_INT(play(&made, "--selftest", "--frames=1"), ==, EXIT_FAILURE);
    TB_TEST_EXPECT_INT(play(&made, "--frames=1", "--software"), ==, EXIT_FAILURE);
    TB_TEST_EXPECT_INT(record.entered, ==, 0);
    close_case(&made);
}
