/* A host application's main: its commands (badger/command.h), the
 * studio's settings in their layers, and the run; or the list of its
 * scenes. The command line's choices are kept in one structure for the
 * call, which its option tables point into, so that nothing is left between
 * calls. */
#include "badger/host.h"

#include "host_commands.h"
#include "host_plugins.h"

#include "badger/assert.h"
#include "badger/cli.h"
#include "badger/color.h"
#include "badger/command.h"
#include "badger/crash.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/process.h"
#include "badger/str.h"
#include "badger/version.h"

#include <inttypes.h>
#include <stdlib.h>

/* The most --set options one command line may give. */
#define TB_HOST_MOST_VALUES 64

/* Bytes enough for any int64_t in decimal. */
#define TB_HOST_FRAMES_CAPACITY 24

/* --ui-scale's bounds and default, in percent. */
#define TB_HOST_UI_SCALE_LEAST 50
#define TB_HOST_UI_SCALE_MOST 400
#define TB_HOST_UI_SCALE_DEFAULT 100

/* The host's defaults, over the engine's: screens designed at 1920 by 1080,
 * expanded to fill any window. */
static const char tb_host_defaults[] = "engine.tick_rate = 60\n"
                                       "display.design_width = 1920\n"
                                       "display.design_height = 1080\n"
                                       "display.stretch_aspect = expand\n"
                                       "display.stretch_scale_mode = fractional\n"
                                       "display.bar_color = \"#000000\"\n";

/* What a card's capture runs with, over the defaults and in place of the
 * player's file: a small window of the cards' shape, drawn as fast as it
 * can, never paused, and quitting without asking; and shaders compiled at
 * run time, as a developer build does, for the scenes that compile their
 * own, which a release build does not otherwise. The command line's --set
 * comes after. */
static const char tb_host_card_settings[] = "display.window_mode = windowed\n"
                                            "display.window_width = 640\n"
                                            "display.window_height = 360\n"
                                            "display.vsync = off\n"
                                            "display.frame_limit = 0\n"
                                            "display.background_frame_limit = 0\n"
                                            "gameplay.pause_when_unfocused = false\n"
                                            "developer.quit_without_asking = true\n"
                                            "shaders.runtime_compile = true\n";

/* The command line's choices, and the program they are for. */
typedef struct tb_host_cli
{
    const tb_host_program *program;
    const char *values[TB_HOST_MOST_VALUES];
    size_t value_count;
    const char *renderer_name;
    int64_t frames;
    const char *start;
    /* --plugin: a plugin opened by itself. */
    const char *plugin;
    /* The entries and categories the host is given: the program's and its
     * plugins'; built once, by tb_host_cli_catalog(). */
    tb_host_catalog catalog;
    bool catalog_built;
    const char *navigation;
    const char *capture;
    const char *settings_file;
    const char *log_file;
    const char *program_log_file;
    const char *program_directory;
    bool quiet;
    bool verbose;
    size_t color;
    tb_command_style style;
    bool software;
    bool validation;
    bool inspector;
    bool cpu_skinning;
    int64_t ui_scale;
    bool no_audio;
    bool trace;
    bool card;
    /* The device check at the first pause: at most one of these. */
    const char *switch_on_pause;
    bool recreate_on_pause;
    bool lose_device_on_pause;
    bool stage_scene_on_pause;
} tb_host_cli;

/* Where a layer of settings came from, for its problems. */
typedef struct tb_host_cli_source
{
    const char *program;
    const char *source;
} tb_host_cli_source;

static void tb_host_cli_report(void *context, const tb_settings_problem *problem)
{
    const tb_host_cli_source *const source = context;

    (void)tb_fmt_print_error("%s: %s: %s\n", source->program, source->source, problem->message);
}

static int tb_host_cli_set(const tb_host_cli *cli, tb_settings *settings, const char *name,
                           const char *value, const char *given)
{
    tb_setting_error refused = TB_SETTING_ERROR_INIT;
    const tb_setting_result result =
        tb_settings_set(settings, TB_SETTING_LAYER_COMMAND_LINE, name, value, &refused);

    if (result != TB_SETTING_OK)
    {
        (void)tb_fmt_print_error("%s: error: %s: %s\n", cli->program->name, given, refused.message);
        return TB_CLI_EXIT_USAGE;
    }
    return EXIT_SUCCESS;
}

/* Each NAME=VALUE of the command line, then --renderer and --frames. */
static int tb_host_cli_apply(const tb_host_cli *cli, tb_settings *settings)
{
    int status = EXIT_SUCCESS;

    for (size_t index = 0; index < cli->value_count && status == EXIT_SUCCESS; index++)
    {
        const char *const assignment = cli->values[index];
        const size_t equals = tb_str_find_char(assignment, 0, TB_STR_END, '=');
        if (equals == TB_STR_NOT_FOUND)
        {
            (void)tb_fmt_print_error("%s: error: --set %s: expected NAME=VALUE\n",
                                     cli->program->name, assignment);
            return TB_CLI_EXIT_USAGE;
        }
        char *const name = tb_str_sub(NULL, assignment, 0, equals);
        status = tb_host_cli_set(cli, settings, name, assignment + equals + 1, assignment);
        tb_str_free(NULL, name);
    }
    if (status == EXIT_SUCCESS && cli->renderer_name != NULL)
    {
        status =
            tb_host_cli_set(cli, settings, "graphics.renderer", cli->renderer_name, "--renderer");
    }
    if (status == EXIT_SUCCESS && cli->frames > 0)
    {
        char value[TB_HOST_FRAMES_CAPACITY] = {0};
        (void)tb_fmt_buffer(value, sizeof(value), "%" PRId64, cli->frames);
        status = tb_host_cli_set(cli, settings, "developer.frame_count", value, "--frames");
    }
    return status;
}

/* The player's file: the one the command line names, or the usual one;
 * read when it is there. */
static char *tb_host_cli_load_player_file(const tb_host_cli *cli, tb_settings *settings)
{
    char *path = NULL;

    if (cli->settings_file != NULL)
    {
        path = tb_str_dup(NULL, cli->settings_file);
    }
    else if (tb_settings_player_file_path(cli->program->name, NULL, &path) != TB_FS_OK)
    {
        /* coverage-off: only a system without a configuration directory fails */
        (void)tb_fmt_print_error("%s: no place for the settings file; not saving\n",
                                 cli->program->name);
        return NULL;
        /* coverage-on */
    }
    tb_host_cli_source source = {cli->program->name, path};
    const tb_fs_result result = tb_settings_load_file(settings, TB_SETTING_LAYER_PLAYER_FILE,
                                                      (tb_path_view){path, tb_str_length(path)},
                                                      tb_host_cli_report, &source);
    if (result != TB_FS_OK && result != TB_FS_NOT_FOUND)
    {
        (void)tb_fmt_print_error("%s: %s could not be read: %s; starting from the defaults\n",
                                 cli->program->name, path, tb_fs_result_name(result));
    }
    return path;
}

/* The settings in their layers: the engine's and the host's, the host's
 * defaults, then the player's file or a card's settings in its place, then
 * the command line. */
static int tb_host_cli_settings(const tb_host_cli *cli, tb_settings *settings,
                                tb_engine_settings *engine, tb_host_settings *host,
                                char **player_path)
{
    tb_host_cli_source defaults = {cli->program->name, "the defaults"};
    tb_host_cli_source card = {cli->program->name, "the card's settings"};

    tb_engine_settings_add(
        settings, &(tb_engine_settings_options){.developer = cli->program->developer}, engine);
    tb_host_settings_add(settings, host);
    (void)tb_settings_load_text(settings, TB_SETTING_LAYER_DEFAULT_FILE, tb_host_defaults,
                                sizeof(tb_host_defaults) - 1, tb_host_cli_report, &defaults);
    if (cli->card)
    {
        (void)tb_settings_load_text(settings, TB_SETTING_LAYER_PLAYER_FILE, tb_host_card_settings,
                                    sizeof(tb_host_card_settings) - 1, tb_host_cli_report, &card);
    }
    else
    {
        *player_path = tb_host_cli_load_player_file(cli, settings);
    }
    const int status = tb_host_cli_apply(cli, settings);
    if (status == EXIT_SUCCESS && cli->card && cli->start == NULL)
    {
        (void)tb_fmt_print_error("%s: error: --card needs --demo\n", cli->program->name);
        return TB_CLI_EXIT_USAGE;
    }
    return status;
}

/* The device check the command line asks for at the first pause: at most
 * one. Returns false, saying why, for more. */
static bool tb_host_cli_pause_check(const tb_host_cli *cli, tb_host_pause_check *check)
{
    size_t asked = 0;

    *check = (tb_host_pause_check){0};
    if (cli->recreate_on_pause)
    {
        *check = (tb_host_pause_check){.enabled = true, .change = TB_RENDERER_DEVICE_RECREATE};
        asked++;
    }
    if (cli->switch_on_pause != NULL)
    {
        *check = (tb_host_pause_check){
            .enabled = true, .change = TB_RENDERER_DEVICE_SWITCH, .renderer = cli->switch_on_pause};
        asked++;
    }
    if (cli->stage_scene_on_pause)
    {
        *check = (tb_host_pause_check){.enabled = true, .change = TB_RENDERER_DEVICE_STAGE};
        asked++;
    }
    if (cli->lose_device_on_pause)
    {
        *check = (tb_host_pause_check){.enabled = true, .change = TB_RENDERER_DEVICE_LOSE};
        asked++;
    }
    if (asked > 1)
    {
        (void)tb_fmt_print_error("%s: error: give at most one of --recreate-renderer-on-pause, "
                                 "--switch-renderer-on-pause, --stage-scene-on-pause and "
                                 "--lose-device-on-pause\n",
                                 cli->program->name);
        return false;
    }
    return true;
}

/* The program's entries and plugins, built once: false, saying which
 * plugin was refused and why, when one cannot run here. */
static bool tb_host_cli_catalog(tb_host_cli *cli)
{
    char error[TB_HOST_CATALOG_ERROR_CAPACITY] = {0};

    if (cli->catalog_built)
    {
        return true;
    }
    if (!tb_host_catalog_build(cli->program, &cli->catalog, error))
    {
        (void)tb_fmt_print_error("%s: error: %s\n", cli->program->name, error);
        return false;
    }
    cli->catalog_built = true;
    return true;
}

/* What the studio starts with: the demo --demo names, from the home screen;
 * or the plugin --plugin names, by itself. Returns EXIT_SUCCESS, or the
 * status of a wrong command line, which it says. */
static int tb_host_cli_choose_start(const tb_host_cli *cli, const char **start, bool *direct)
{
    *start = cli->start;
    *direct = cli->card;
    if (cli->plugin == NULL)
    {
        return EXIT_SUCCESS;
    }
    if (cli->start != NULL)
    {
        (void)tb_fmt_print_error("%s: error: give --demo or --plugin, not both\n",
                                 cli->program->name);
        return TB_CLI_EXIT_USAGE;
    }
    if (tb_host_plugin_find(cli->program, cli->plugin) == NULL)
    {
        (void)tb_fmt_print_error("%s: error: no plugin is named %s; `%s plugins` names them\n",
                                 cli->program->name, cli->plugin, cli->program->name);
        return TB_CLI_EXIT_USAGE;
    }
    *start = cli->plugin;
    *direct = true;
    return EXIT_SUCCESS;
}

static int tb_host_cli_run(tb_host_cli *cli)
{
    const tb_host_program *const program = cli->program;
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = {0};
    tb_host_settings host = {0};
    char *player_path = NULL;

    tb_host_pause_check pause_check = {0};
    const char *start = NULL;
    bool direct = false;

    int status = tb_host_cli_choose_start(cli, &start, &direct);
    if (status == EXIT_SUCCESS && !tb_host_cli_catalog(cli))
    {
        status = EXIT_FAILURE;
    }
    if (status == EXIT_SUCCESS)
    {
        status = tb_host_cli_settings(cli, settings, &engine, &host, &player_path);
    }
    if (status == EXIT_SUCCESS && !tb_host_cli_pause_check(cli, &pause_check))
    {
        status = TB_CLI_EXIT_USAGE;
    }
    if (status == EXIT_SUCCESS)
    {
        const tb_host_options options = {.name = program->name,
                                         .settings = settings,
                                         .engine = &engine,
                                         .host = &host,
                                         .player_path = player_path,
                                         .entries = cli->catalog.entries,
                                         .entry_count = cli->catalog.entry_count,
                                         .categories = cli->catalog.categories,
                                         .category_count = cli->catalog.category_count,
                                         .content_directory = program->content_directory,
                                         .source_content = program->source_content,
                                         .source_content_count = program->source_content_count,
                                         .start = start,
                                         .direct = direct,
                                         .fixed_clock = cli->card,
                                         .navigate = cli->navigation,
                                         .capture = cli->capture,
                                         .developer = program->developer,
                                         .software = cli->software,
                                         .validation = cli->validation,
                                         .audio = !cli->no_audio && !cli->card,
                                         .trace = cli->trace || cli->navigation != NULL,
                                         .launch = {.ui_scale = (float)cli->ui_scale / 100.0f,
                                                    .inspector = cli->inspector,
                                                    .cpu_skinning = cli->cpu_skinning,
                                                    .card = cli->card},
                                         .pause_check = pause_check};
        status = tb_host_run(&options);
    }
    tb_str_free(NULL, player_path);
    tb_settings_destroy(settings);
    if (!tb_fmt_flush())
    {
        return EXIT_FAILURE;
    }
    return status;
}

/* `NAME selftest`: whether this program is whole, as an export's check
 * asks: its runtime library loaded, and its screens built from its
 * content, without a window. */
static int tb_host_cli_selftest(const tb_command_call *call)
{
    tb_host_cli *const cli = call->context;
    const tb_host_program *const program = cli->program;
    const tb_cli_command command = {
        .name = call->name,
        .description = "Check that this program is whole: that its runtime library loads, that its "
                       "plugins may run with it, and "
                       "that its home, pause and options screens build from its content, "
                       "without opening a window. An export runs it to prove that it starts "
                       "and carries its files.\n\n"};
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    tb_settings *settings = NULL;
    tb_engine_settings engine = {0};
    tb_host_settings host = {0};

    if (tb_cli_parse(&command, call->count, call->arguments, &outcome) != TB_CLI_OK)
    {
        return tb_command_finish(call, &outcome);
    }
    (void)tb_fmt_print("%s %s\nruntime: loaded\n", program->name, TB_VERSION_STRING);
    if (!tb_host_cli_catalog(cli))
    {
        return EXIT_FAILURE;
    }
    settings = tb_settings_create();
    tb_engine_settings_add(settings, &(tb_engine_settings_options){.developer = program->developer},
                           &engine);
    tb_host_settings_add(settings, &host);
    const tb_host_options options = {.name = program->name,
                                     .settings = settings,
                                     .engine = &engine,
                                     .host = &host,
                                     .entries = cli->catalog.entries,
                                     .entry_count = cli->catalog.entry_count,
                                     .categories = cli->catalog.categories,
                                     .category_count = cli->catalog.category_count,
                                     .content_directory = program->content_directory,
                                     .source_content = program->source_content,
                                     .source_content_count = program->source_content_count,
                                     .developer = program->developer};
    const int status = tb_host_check_content(&options);
    tb_settings_destroy(settings);
    if (!tb_fmt_flush())
    {
        return EXIT_FAILURE;
    }
    return status;
}

/* `NAME demos`: every scene registered. */
static int tb_host_cli_demos(const tb_command_call *call)
{
    const tb_host_cli *const cli = call->context;
    const tb_cli_command command = {.name = call->name,
                                    .description = "List the demos, each with its category and "
                                                   "title; `studio --demo NAME` plays one.\n\n"};
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;

    if (tb_cli_parse(&command, call->count, call->arguments, &outcome) != TB_CLI_OK)
    {
        return tb_command_finish(call, &outcome);
    }
    for (size_t index = 0; index < cli->program->entry_count; index++)
    {
        const tb_host_entry *const entry = &cli->program->entries[index];
        (void)tb_command_print(call, "%-20s %-28s %s\n", entry->name, entry->category,
                               entry->title);
    }
    return EXIT_SUCCESS;
}

/* `NAME plugins`: every native plugin, with its version, and what it reads
 * and writes. */
static int tb_host_cli_plugins(const tb_command_call *call)
{
    const tb_host_cli *const cli = call->context;
    const tb_cli_command command = {
        .name = call->name,
        .description = "List the native plugins linked into this program, each with its version "
                       "and title, and what it reads and writes; `studio --plugin NAME` opens "
                       "one.\n\n"};
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;

    if (tb_cli_parse(&command, call->count, call->arguments, &outcome) != TB_CLI_OK)
    {
        return tb_command_finish(call, &outcome);
    }
    for (size_t index = 0; index < cli->program->plugin_count; index++)
    {
        const tb_host_plugin *const plugin = cli->program->plugins[index];
        (void)tb_command_print(call, "%-20s %-10s %s\n", plugin->name != NULL ? plugin->name : "",
                               plugin->version != NULL ? plugin->version : "",
                               plugin->title != NULL ? plugin->title : "");
        if (plugin->reads != NULL)
        {
            (void)tb_command_print(call, "%-20s reads:  %s\n", "", plugin->reads);
        }
        if (plugin->writes != NULL)
        {
            (void)tb_command_print(call, "%-20s writes: %s\n", "", plugin->writes);
        }
    }
    return EXIT_SUCCESS;
}

/* `NAME studio`: read the studio's options, send the output where
 * --log-file says before anything is written, then run the host. */
static int tb_host_cli_studio(const tb_command_call *call)
{
    tb_host_cli *const cli = call->context;
    const tb_cli_option options[] = {
        {.long_name = "demo",
         .name = "NAME",
         .text = &cli->start,
         .help = "Play this demo at once, from the home screen; the demos command names them."},
        {.long_name = "plugin",
         .name = "NAME",
         .text = &cli->plugin,
         .help = "Open this plugin by itself, with no home screen, and exit when it ends; the "
                 "plugins command names them."},
        {.long_name = "set",
         .name = "NAME=VALUE",
         .texts = cli->values,
         .capacity = TB_HOST_MOST_VALUES,
         .count = &cli->value_count,
         .help = "Give a setting a value for this session; may be given more than once."},
        {.long_name = "renderer",
         .name = "NAME",
         .text = &cli->renderer_name,
         .help = "The graphics API to draw through: auto, d3d12, d3d11, vulkan, opengl, metal, "
                 "software, or null; the same as --set graphics.renderer=NAME."},
        {.long_name = "frames",
         .name = "COUNT",
         .integer = &cli->frames,
         .minimum = 1,
         .maximum = INT64_MAX,
         .help = "Stop after this many frames, as tests do; the same as --set "
                 "developer.frame_count=COUNT."},
        {.long_name = "navigate",
         .name = "ACTIONS",
         .text = &cli->navigation,
         .help = "Give the host these actions, one a frame while nothing fades, as tests do: up, "
                 "down, left, right, accept, back, next, previous, tab_next, tab_previous, menu, "
                 "or wait, joined by commas; each screen and scene is then written out."},
        {.long_name = "capture",
         .name = "FILE",
         .text = &cli->capture,
         .help = "With --frames, save the last frame as this file: BMP when it ends in .bmp, PNG "
                 "otherwise."},
        {.long_name = "card",
         .flag = &cli->card,
         .help = "Capture the card of the demo --demo names, as the build does: the demo by "
                 "itself, with no home screen, fades or overlays, in a small window, one tick a "
                 "frame, so that with --frames and --capture each run saves the same picture."},
        {.long_name = "trace",
         .flag = &cli->trace,
         .help = "Write each screen shown and each choice to standard output."},
        {.long_name = "no-audio",
         .flag = &cli->no_audio,
         .help = "Open no audio device: the demos' sounds play to nothing."},
        {.long_name = "settings-file",
         .name = "FILE",
         .text = &cli->settings_file,
         .help = "Use this settings file in place of the player's usual one."},
        {.long_name = "software",
         .flag = &cli->software,
         .help = "Request a software graphics adapter, including when switching renderers."},
        {.long_name = "validation",
         .flag = &cli->validation,
         .help = "Turn on the graphics API's validation, such as the D3D12 debug layer."},
        {.long_name = "inspector",
         .flag = &cli->inspector,
         .help = "Start the demos that have an inspector with it shown: every setting, and the "
                 "frame's statistics. F1 or the backquote shows and hides it."},
        {.long_name = "cpu-skinning",
         .flag = &cli->cpu_skinning,
         .help = "Skin meshes on the CPU, as a device that cannot skin on the GPU does."},
        {.long_name = "ui-scale",
         .name = "PERCENT",
         .integer = &cli->ui_scale,
         .minimum = TB_HOST_UI_SCALE_LEAST,
         .maximum = TB_HOST_UI_SCALE_MOST,
         .help = "Draw the demos' own interfaces at this share of the display's scale: 150 is "
                 "half as large again. The default is 100."},
        {.long_name = "log-file",
         .name = "FILE",
         .text = &cli->log_file,
         .help = "Write the log and all other output to this file, made or emptied, in place of "
                 "standard output and standard error, which nothing reads under Proton; as the "
                 "program's own --log-file, given here for the studio alone."},
        {.long_name = "recreate-renderer-on-pause",
         .flag = &cli->recreate_on_pause,
         .help = "At the first pause, make the graphics device again, and fail unless the "
                 "paused frame is the same after, as tests do."},
        {.long_name = "switch-renderer-on-pause",
         .name = "NAME",
         .text = &cli->switch_on_pause,
         .help = "At the first pause, draw the paused scene with this backend, switch back, and "
                 "fail unless the frame is the same, as tests do."},
        {.long_name = "stage-scene-on-pause",
         .flag = &cli->stage_scene_on_pause,
         .help = "At the first pause, refuse a destination too small for the scene, stage the "
                 "scene on a second device, and fail unless the frame is the same, as tests do."},
        {.long_name = "lose-device-on-pause",
         .flag = &cli->lose_device_on_pause,
         .help = "At the first pause, report the graphics device lost, recover it, and fail "
                 "unless the frame is the same, as tests do."},
    };
    const tb_cli_command command = {
        .name = call->name,
        .description = cli->program->description,
        .epilog = "The studio is what runs when no command is named; its options may then be "
                  "given without the command's name.\n\n",
        .options = options,
        .option_count = TB_CLI_COUNT_OF(options),
    };
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;

    if (tb_cli_parse(&command, call->count, call->arguments, &outcome) != TB_CLI_OK)
    {
        return tb_command_finish(call, &outcome);
    }
    if (cli->log_file != NULL && !tb_process_write_output_to(cli->log_file))
    {
        tb_command_error(call, "--log-file %s: the file could not be made", cli->log_file);
        return EXIT_FAILURE;
    }
    return tb_host_cli_run(cli);
}

int tb_host_open_plugin(const tb_command_call *call, const char *name)
{
    tb_host_cli *const cli = call->context;

    if (cli == NULL)
    {
        tb_command_error(call, "this program opens no plugins");
        return EXIT_FAILURE;
    }
    cli->plugin = name;
    return tb_host_cli_run(cli);
}

/* Once the program's own options are read: send the output where its
 * --log-file says, before any command writes. */
static int tb_host_cli_start(const tb_command_program *commands, void *context)
{
    tb_host_cli *const cli = context;

    if (cli->program_log_file != NULL && !tb_process_write_output_to(cli->program_log_file))
    {
        (void)tb_fmt_print_error("%s: error: --log-file %s: the file could not be made\n",
                                 commands->name, cli->program_log_file);
        return EXIT_FAILURE;
    }
    /* -C DIR: run as if started there, as go, git and cargo do. */
    if (cli->program_directory != NULL && !tb_process_set_current_directory(cli->program_directory))
    {
        (void)tb_fmt_print_error("%s: error: -C %s: no such directory\n", commands->name,
                                 cli->program_directory);
        return TB_CLI_EXIT_USAGE;
    }
    if (cli->quiet && cli->verbose)
    {
        (void)tb_fmt_print_error("%s: error: --quiet and --verbose cannot both be given\n",
                                 commands->name);
        return TB_CLI_EXIT_USAGE;
    }
    cli->style.verbosity = 0;
    if (cli->quiet)
    {
        cli->style.verbosity = -1;
    }
    else if (cli->verbose)
    {
        cli->style.verbosity = 1;
    }
    /* --color, for every command and everything else the process writes,
     * once the streams are where --log-file sends them (decision 0019). */
    cli->style.color = (tb_color_when)cli->color;
    tb_color_set_when(cli->style.color);
    return EXIT_SUCCESS;
}

/* --color's choices, in the order of tb_color_when. */
static const char *const tb_host_color_choices[] = {"auto", "always", "never"};

/* The commands every host has, then the program's own. */
static void tb_host_cli_register(tb_command_registry *registry, tb_host_cli *cli)
{
    const tb_host_program *const program = cli->program;
    const tb_command studio = {.name = "studio",
                               .summary = "Open the studio, the home screen of demos; what runs "
                                          "when no command is named.",
                               .run = tb_host_cli_studio,
                               .context = cli,
                               .version = 1};
    const tb_command demos = {.name = "demos",
                              .summary = "List the demos, with their categories.",
                              .run = tb_host_cli_demos,
                              .context = cli,
                              .version = 1};
    const tb_command plugins = {.name = "plugins",
                                .summary = "List the native plugins, with what they read and "
                                           "write.",
                                .run = tb_host_cli_plugins,
                                .context = cli,
                                .version = 1};
    const tb_command selftest = {.name = "selftest",
                                 .summary = "Check that this program is whole: its runtime and its "
                                            "content.",
                                 .run = tb_host_cli_selftest,
                                 .context = cli,
                                 .version = 1};

    const tb_command create = {.name = "new",
                               .summary = "Create a project, asking for what is not given.",
                               .run = tb_host_command_new,
                               .version = 1};
    /* The same command under Cargo's other name for it. */
    const tb_command initialize = {.name = "init",
                                   .summary = "Create a project: the same as new.",
                                   .run = tb_host_command_new,
                                   .version = 1};

    (void)tb_command_register(registry, &studio);
    (void)tb_command_register(registry, &demos);
    (void)tb_command_register(registry, &plugins);
    (void)tb_command_register(registry, &selftest);
    const tb_command run = {.name = "run",
                            .summary = "Run the tool project here, with its program's arguments.",
                            .run = tb_host_command_run,
                            .version = 1};

    const tb_command repl = {.name = "repl",
                             .summary = "Evaluate Ruby as it is typed, in the project here.",
                             .run = tb_host_command_repl,
                             .context = cli,
                             .version = 1};

    const tb_command doc = {.name = "doc",
                            .summary = "Show the documentation of the project here.",
                            .run = tb_host_command_doc,
                            .version = 1};

    const tb_command test = {.name = "test",
                             .summary = "Run the tests of the tool project here.",
                             .run = tb_host_command_test,
                             .version = 1};

    const tb_command format = {.name = "format",
                               .summary = "Format the Ruby of the project here, as gofmt does.",
                               .run = tb_host_command_format,
                               .version = 1};
    /* The same command under Go's name for it. */
    const tb_command format_short = {.name = "fmt",
                                     .summary = "Format the project here: the same as format.",
                                     .run = tb_host_command_format,
                                     .version = 1};

    const tb_command build = {.name = "build",
                              .summary = "Ship the tool project here as one native program.",
                              .run = tb_host_command_build,
                              .version = 1};
    /* The same command under the names the author approved for it (#498). */
    const tb_command package = {.name = "package",
                                .summary = "Ship the tool project here: the same as build.",
                                .run = tb_host_command_build,
                                .version = 1};
    const tb_command dist = {.name = "dist",
                             .summary = "Ship the tool project here: the same as build.",
                             .run = tb_host_command_build,
                             .version = 1};

    (void)tb_command_register(registry, &create);
    (void)tb_command_register(registry, &initialize);
    (void)tb_command_register(registry, &run);
    (void)tb_command_register(registry, &repl);
    (void)tb_command_register(registry, &build);
    (void)tb_command_register(registry, &package);
    (void)tb_command_register(registry, &dist);
    (void)tb_command_register(registry, &test);
    (void)tb_command_register(registry, &doc);
    (void)tb_command_register(registry, &format);
    (void)tb_command_register(registry, &format_short);
    for (size_t index = 0; index < program->command_count; index++)
    {
        const tb_command_result result = tb_command_register(registry, &program->commands[index]);
        TB_ASSERT(result == TB_COMMAND_OK);
        (void)result;
    }
}

int tb_host_main(const tb_host_program *program, int count, char **values)
{
    tb_arguments arguments = TB_ARGUMENTS_INIT;
    tb_host_cli *const cli = tb_calloc(1, sizeof(*cli));
    tb_command_registry *const registry = tb_command_registry_create();
    const tb_cli_option options[] = {
        {.short_name = 'C',
         .name = "DIR",
         .text = &cli->program_directory,
         .help = "Run as if started in DIR, as go, git and cargo do."},
        {.long_name = "quiet", .flag = &cli->quiet, .help = "Say less."},
        {.long_name = "verbose", .flag = &cli->verbose, .help = "Say more."},
        {.long_name = "color",
         .name = "WHEN",
         .choice = &cli->color,
         .choices = tb_host_color_choices,
         .choice_count = TB_CLI_COUNT_OF(tb_host_color_choices),
         .help = "Color the output: auto (each stream at a terminal, unless NO_COLOR is set or "
                 "TERM is dumb; FORCE_COLOR forces it), always, or never."},
        {.long_name = "log-file",
         .name = "FILE",
         .text = &cli->program_log_file,
         .help = "Write the log and all other output of the command to this file, made or "
                 "emptied, in place of standard output and standard error, which nothing reads "
                 "under Proton."},
    };
    const tb_command_program commands = {.name = program->name,
                                         .version = TB_VERSION_STRING,
                                         .description = program->description,
                                         .default_command = "studio",
                                         .options = options,
                                         .option_count = TB_CLI_COUNT_OF(options),
                                         .start = tb_host_cli_start,
                                         .context = cli,
                                         .style = &cli->style};
    int status = EXIT_FAILURE;

    TB_ASSERT(program->name != NULL && program->content_directory != NULL);
    tb_crash_catch();
    (void)tb_crash_write_dumps(NULL);
    cli->program = program;
    cli->ui_scale = TB_HOST_UI_SCALE_DEFAULT;
    /* coverage-off: only a system out of memory cannot give them */
    if (!tb_process_get_arguments(count, values, &arguments))
    {
        (void)tb_fmt_print_error("%s: the command line could not be read\n", program->name);
        tb_command_registry_destroy(registry);
        tb_free(cli);
        return EXIT_FAILURE;
    }
    /* coverage-on */
    tb_host_cli_register(registry, cli);
    status = tb_command_main(registry, &commands, arguments.count, arguments.values, NULL);
    tb_host_catalog_release(&cli->catalog);
    tb_process_release_arguments(&arguments);
    tb_command_registry_destroy(registry);
    tb_free(cli);
    return status;
}
