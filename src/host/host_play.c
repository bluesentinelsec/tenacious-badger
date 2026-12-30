/* A game's main (tb_host_play()): one scene in the host's shell, with its
 * settings in their layers and a few options.
 *
 * It names nothing of the studio's commands (host_main.c), the project
 * toolchain or Ruby, so that a game linked with the static library holds
 * none of them. */
#include "badger/host.h"

#include "host_commands.h"
#include "host_layers.h"

#include "badger/assert.h"
#include "badger/cli.h"
#include "badger/crash.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/message_box.h"
#include "badger/process.h"
#include "badger/str.h"
#include "badger/version.h"

#include <stdlib.h>

/* The most --set options one command line may give. */
#define TB_HOST_MOST_VALUES 64

/* The home screen's one row, which a game never shows. */
static const char *const tb_host_play_categories[] = {"Games"};

/* The command line's choices, and the game they are for. */
typedef struct tb_host_play_cli
{
    const tb_host_game *game;
    const char *values[TB_HOST_MOST_VALUES];
    size_t value_count;
    const char *renderer;
    int64_t frames;
    const char *capture;
    const char *navigation;
    const char *settings_file;
    const char *log_file;
    bool no_audio;
    bool software;
    bool selftest;
    bool discarded; /* nothing reads what it writes, as of a game started from a desktop */
    char *kept_log; /* the file that keeps it then; NULL for none */
    char *failure;  /* why the run ended, the last said */
} tb_host_play_cli;

/* Keep what a failure said, to be told once the window is gone. */
static void tb_host_play_on_failed(const char *message, void *user)
{
    tb_host_play_cli *const cli = (tb_host_play_cli *)user;

    tb_str_free(NULL, cli->failure);
    cli->failure = tb_fmt_string(NULL, "%s", message);
}

/* Show a player who started the game from a desktop why it ended. */
static void tb_host_play_tell(const tb_host_play_cli *cli)
{
    const tb_host_game *const game = cli->game;
    const bool tested = cli->frames > 0 || cli->navigation != NULL || cli->selftest;

    if (cli->failure == NULL || !cli->discarded || tested || game->no_message_box)
    {
        return;
    }
    char *const message = tb_fmt_string(NULL, "%s%s%s", cli->failure,
                                        cli->kept_log != NULL ? "\n\nMore is written in " : "",
                                        cli->kept_log != NULL ? cli->kept_log : "");
    const tb_message_box_desc desc = {.kind = TB_MESSAGE_BOX_ERROR,
                                      .title = game->title != NULL ? game->title : game->name,
                                      .message = message};
    (void)tb_message_box_show(&desc, NULL);
    tb_str_free(NULL, message);
}

/* Run the game, or check that it is whole. */
static int tb_host_play_run(tb_host_play_cli *cli)
{
    const tb_host_game *const game = cli->game;
    const char *const title = game->title != NULL ? game->title : game->name;
    const tb_host_entry entry = {.name = game->name,
                                 .title = title,
                                 .category = tb_host_play_categories[0],
                                 .description = game->description != NULL ? game->description : "",
                                 .backends = "",
                                 .scene = game->scene};
    /* A check reads and saves no player's file. */
    const tb_host_layers layers = {.program = game->name,
                                   .developer = game->developer,
                                   .in_place_of_player = cli->selftest ? "" : NULL,
                                   .settings_file = cli->settings_file,
                                   .values = cli->values,
                                   .value_count = cli->value_count,
                                   .renderer = cli->renderer,
                                   .frames = cli->frames};
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = TB_ZERO;
    tb_host_settings host = {0};
    char *player_path = NULL;
    int status = tb_host_layers_load(&layers, settings, &engine, &host, &player_path);

    if (status == EXIT_SUCCESS)
    {
        const tb_host_options options = {.name = game->name,
                                         .title = title,
                                         .settings = settings,
                                         .engine = &engine,
                                         .host = &host,
                                         .player_path = player_path,
                                         .entries = &entry,
                                         .entry_count = 1,
                                         .categories = tb_host_play_categories,
                                         .category_count = 1,
                                         .content_directory = game->content_directory,
                                         .archive = game->files,
                                         .start = game->name,
                                         .direct = true,
                                         .navigate = cli->navigation,
                                         .capture = cli->capture,
                                         .developer = game->developer,
                                         .software = cli->software,
                                         .audio = !cli->no_audio,
                                         .trace = cli->navigation != NULL,
                                         .launch = {.ui_scale = 1.0f},
                                         .failed = tb_host_play_on_failed,
                                         .failed_user = cli};
        status = cli->selftest ? tb_host_check_content(&options) : tb_host_run(&options);
    }
    tb_str_free(NULL, player_path);
    tb_settings_destroy(settings);
    return tb_fmt_flush() ? status : EXIT_FAILURE;
}

/* Keep what a game started from a desktop writes, whose output goes nowhere:
 * in log.txt beside the player's settings file. */
static void tb_host_play_keep_log(tb_host_play_cli *cli, const char *version)
{
    const tb_host_game *const game = cli->game;
    char *path = NULL;

    cli->discarded =
        tb_process_is_discarded(TB_PROCESS_OUTPUT) && tb_process_is_discarded(TB_PROCESS_ERROR);
    if (!cli->discarded || tb_settings_player_file_path(game->name, NULL, &path) != TB_FS_OK)
    {
        return;
    }
    const size_t slash = tb_str_rfind_any(path, 0, TB_STR_END, "/\\");
    if (slash != TB_STR_NOT_FOUND)
    {
        char *const directory = tb_str_sub(NULL, path, 0, slash);
        char *const log = tb_fmt_string(NULL, "%s/log.txt", directory);
        (void)tb_fs_make_directories(TB_LITERAL(tb_path_view){directory, slash});
        if (tb_process_write_output_to(log))
        {
            (void)tb_fmt_print("%s %s\n", game->name, version);
            cli->kept_log = log;
        }
        else
        {
            tb_str_free(NULL, log);
        }
        tb_str_free(NULL, directory);
    }
    tb_str_free(NULL, path);
}

/* Read the command line, send the output where --log-file says before
 * anything is written, and run. */
static int tb_host_play_read(tb_host_play_cli *cli, size_t count, const char *const *arguments)
{
    const tb_host_game *const game = cli->game;
    const tb_cli_option options[] = {
        {.long_name = "set",
         .name = "NAME=VALUE",
         .help = "Give a setting a value for this session; may be given more than once.",
         .texts = cli->values,
         .capacity = TB_HOST_MOST_VALUES,
         .count = &cli->value_count},
        {.long_name = "renderer",
         .name = "NAME",
         .help = "The graphics API to draw through: auto, d3d12, d3d11, vulkan, opengl, metal, "
                 "software, or null; the same as --set graphics.renderer=NAME.",
         .text = &cli->renderer},
        {.long_name = "frames",
         .name = "COUNT",
         .help = "Stop after this many frames, as tests do.",
         .integer = &cli->frames,
         .minimum = 1,
         .maximum = INT64_MAX},
        {.long_name = "capture",
         .name = "FILE",
         .help = "With --frames, save the last frame as this file: BMP when it ends in .bmp, PNG "
                 "otherwise.",
         .text = &cli->capture},
        {.long_name = "navigate",
         .name = "ACTIONS",
         .help = "Give the menus these actions, one a frame, as tests do: up, down, left, right, "
                 "accept, back, menu or wait, joined by commas; each screen is then written out.",
         .text = &cli->navigation},
        {.long_name = "settings-file",
         .name = "FILE",
         .help = "Use this settings file in place of the player's usual one.",
         .text = &cli->settings_file},
        {.long_name = "no-audio",
         .help = "Open no audio device: sounds play to nothing.",
         .flag = &cli->no_audio},
        {.long_name = "software",
         .help = "Ask for a software graphics adapter.",
         .flag = &cli->software},
        {.long_name = "log-file",
         .name = "FILE",
         .help = "Write the log and all other output to this file, made or emptied, in place of "
                 "standard output and standard error.",
         .text = &cli->log_file},
        {.long_name = "selftest",
         .help = "Check that this program is whole, without opening a window, and exit.",
         .flag = &cli->selftest},
    };
    const tb_cli_command command = {.name = game->name,
                                    .description = game->description,
                                    .version =
                                        game->version != NULL ? game->version : TB_VERSION_STRING,
                                    .options = options,
                                    .option_count = TB_CLI_COUNT_OF(options)};
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;

    if (tb_cli_parse(&command, count, arguments, &outcome) != TB_CLI_OK)
    {
        return tb_cli_finish(&outcome);
    }
    if (cli->log_file != NULL && !tb_process_write_output_to(cli->log_file))
    {
        (void)tb_fmt_print_error("%s: error: --log-file %s: the file could not be made\n",
                                 game->name, cli->log_file);
        return EXIT_FAILURE;
    }
    if (cli->log_file == NULL)
    {
        tb_host_play_keep_log(cli, command.version);
    }
    return tb_host_play_run(cli);
}

int tb_host_play_command(const tb_host_game *game, size_t count, const char *const *arguments)
{
    tb_host_play_cli *const cli = (tb_host_play_cli *)tb_calloc(1, sizeof(*cli));
    int status = EXIT_FAILURE;

    cli->game = game;
    status = tb_host_play_read(cli, count, arguments);
    tb_host_play_tell(cli);
    tb_str_free(NULL, cli->failure);
    tb_str_free(NULL, cli->kept_log);
    tb_free(cli);
    return status;
}

int tb_host_play(const tb_host_game *game, int count, char **values)
{
    tb_arguments arguments = TB_ARGUMENTS_INIT;
    int status = EXIT_FAILURE;

    TB_ASSERT(game != NULL && game->name != NULL && game->scene != NULL);
    TB_ASSERT(game->files != NULL || game->content_directory != NULL);
    tb_crash_catch();
    (void)tb_crash_write_dumps(NULL);
    /* coverage-off: only a system out of memory cannot give them */
    if (!tb_process_get_arguments(count, values, &arguments))
    {
        (void)tb_fmt_print_error("%s: the command line could not be read\n", game->name);
        return EXIT_FAILURE;
    }
    /* coverage-on */
    status = tb_host_play_command(game, arguments.count, arguments.values);
    tb_process_release_arguments(&arguments);
    return status;
}
