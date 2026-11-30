/* badger-demo: every demo the engine has, on a home screen, each a scene
 * the build registered (demo/CMakeLists.txt). This reads the command line
 * and the settings, then runs the host. */
#include "demo_host.h"
#include "demo_registry.h"

#include "badger/assert.h"
#include "badger/cli.h"
#include "badger/crash.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/process.h"
#include "badger/str.h"
#include "badger/version.h"

#include <inttypes.h>
#include <stdlib.h>

/* The most --set options one command line may give. */
#define DEMO_MOST_VALUES 64

/* Bytes enough for any int64_t in decimal. */
#define DEMO_FRAMES_CAPACITY 24

/* The directory of the player's file, in the user's configuration directory. */
#define DEMO_APPLICATION "badger-demo"

/* Whether this build is a developer build: every configuration but Release
 * and MinSizeRel, as the build says. */
#ifndef DEMO_DEVELOPER
#define DEMO_DEVELOPER 1
#endif

/* The host's defaults, over the engine's: screens designed at 1920 by 1080,
 * expanded to fill any window, as Burrow's are. */
static const char demo_defaults[] = "engine.tick_rate = 60\n"
                                    "display.design_width = 1920\n"
                                    "display.design_height = 1080\n"
                                    "display.stretch_aspect = expand\n"
                                    "display.stretch_scale_mode = fractional\n"
                                    "display.bar_color = \"#000000\"\n";

/* --ui-scale's bounds and default, in percent. */
#define DEMO_UI_SCALE_LEAST 50
#define DEMO_UI_SCALE_MOST 400
#define DEMO_UI_SCALE_DEFAULT 100

/* What a card's capture runs with, over the defaults and in place of the
 * player's file: a small window of the cards' shape, drawn as fast as it
 * can, never paused, and quitting without asking; and shaders compiled at
 * run time, as a developer build does, for the demos that compile their
 * own, which a release build does not otherwise. The command line's --set
 * comes after. */
static const char demo_card_settings[] = "display.window_mode = windowed\n"
                                         "display.window_width = 640\n"
                                         "display.window_height = 360\n"
                                         "display.vsync = off\n"
                                         "display.frame_limit = 0\n"
                                         "display.background_frame_limit = 0\n"
                                         "gameplay.pause_when_unfocused = false\n"
                                         "developer.quit_without_asking = true\n"
                                         "shaders.runtime_compile = true\n";

/* The name the defaults' problems are reported under. */
static char demo_defaults_name[] = "the defaults";
static char demo_card_settings_name[] = "the card's settings";

/* The command line's choices. */
static const char *demo_values[DEMO_MOST_VALUES] = {0};
static size_t demo_value_count = 0;
static const char *demo_renderer_name = NULL;
static int64_t demo_frames = 0;
static const char *demo_start = NULL;
static const char *demo_navigation = NULL;
static const char *demo_capture = NULL;
static const char *demo_settings_file = NULL;
static const char *demo_log_file = NULL;
static bool demo_software = false;
static bool demo_validation = false;
static bool demo_inspector = false;
static bool demo_cpu_skinning = false;
static int64_t demo_ui_scale = DEMO_UI_SCALE_DEFAULT;
static bool demo_no_audio = false;
static bool demo_trace = false;
static bool demo_card = false;

static void demo_report(void *context, const tb_settings_problem *problem)
{
    (void)tb_fmt_print_error("badger-demo: %s: %s\n", (const char *)context, problem->message);
}

static int demo_set(tb_settings *settings, const char *name, const char *value, const char *given)
{
    const tb_setting_result result =
        tb_settings_set(settings, TB_SETTING_LAYER_COMMAND_LINE, name, value);

    if (result != TB_SETTING_OK)
    {
        (void)tb_fmt_print_error("badger-demo: error: %s: %s\n", given,
                                 tb_setting_result_name(result));
        return TB_CLI_EXIT_USAGE;
    }
    return EXIT_SUCCESS;
}

/* Each NAME=VALUE of the command line, then --renderer and --frames. */
static int demo_apply_command_line(tb_settings *settings)
{
    int status = EXIT_SUCCESS;

    for (size_t index = 0; index < demo_value_count && status == EXIT_SUCCESS; index++)
    {
        const char *const assignment = demo_values[index];
        const size_t equals = tb_str_find_char(assignment, 0, TB_STR_END, '=');
        if (equals == TB_STR_NOT_FOUND)
        {
            (void)tb_fmt_print_error("badger-demo: error: --set %s: expected NAME=VALUE\n",
                                     assignment);
            return TB_CLI_EXIT_USAGE;
        }
        char *const name = tb_str_sub(NULL, assignment, 0, equals);
        status = demo_set(settings, name, assignment + equals + 1, assignment);
        tb_str_free(NULL, name);
    }
    if (status == EXIT_SUCCESS && demo_renderer_name != NULL)
    {
        status = demo_set(settings, "graphics.renderer", demo_renderer_name, "--renderer");
    }
    if (status == EXIT_SUCCESS && demo_frames > 0)
    {
        char value[DEMO_FRAMES_CAPACITY] = {0};
        (void)tb_fmt_buffer(value, sizeof(value), "%" PRId64, demo_frames);
        status = demo_set(settings, "developer.frame_count", value, "--frames");
    }
    return status;
}

/* The player's file: the one the command line names, or the usual one;
 * read when it is there. */
static char *demo_load_player_file(tb_settings *settings)
{
    char *path = NULL;

    if (demo_settings_file != NULL)
    {
        path = tb_str_dup(NULL, demo_settings_file);
    }
    else if (tb_settings_player_file_path(DEMO_APPLICATION, NULL, &path) != TB_FS_OK)
    {
        /* coverage-off: only a system without a configuration directory fails */
        (void)tb_fmt_print_error("badger-demo: no place for the settings file; not saving\n");
        return NULL;
        /* coverage-on */
    }
    const tb_fs_result result =
        tb_settings_load_file(settings, TB_SETTING_LAYER_PLAYER_FILE,
                              (tb_path_view){path, tb_str_length(path)}, demo_report, path);
    if (result != TB_FS_OK && result != TB_FS_NOT_FOUND)
    {
        (void)tb_fmt_print_error("badger-demo: %s could not be read: %s; starting from the "
                                 "defaults\n",
                                 path, tb_fs_result_name(result));
    }
    return path;
}

static int demo_run(const tb_cli_outcome *outcome, void *context)
{
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = {0};
    demo_host_settings host = {0};
    char *player_path = NULL;
    int status = EXIT_SUCCESS;

    (void)outcome;
    (void)context;
    tb_engine_settings_add(settings, &(tb_engine_settings_options){.developer = DEMO_DEVELOPER},
                           &engine);
    demo_host_add_settings(settings, &host);
    (void)tb_settings_load_text(settings, TB_SETTING_LAYER_DEFAULT_FILE, demo_defaults,
                                sizeof(demo_defaults) - 1, demo_report, demo_defaults_name);
    if (demo_card)
    {
        (void)tb_settings_load_text(settings, TB_SETTING_LAYER_PLAYER_FILE, demo_card_settings,
                                    sizeof(demo_card_settings) - 1, demo_report,
                                    demo_card_settings_name);
    }
    else
    {
        player_path = demo_load_player_file(settings);
    }
    status = demo_apply_command_line(settings);
    if (status == EXIT_SUCCESS && demo_card && demo_start == NULL)
    {
        (void)tb_fmt_print_error("badger-demo: error: --card needs --demo\n");
        status = TB_CLI_EXIT_USAGE;
    }
    if (status == EXIT_SUCCESS)
    {
        const demo_host_options options = {.settings = settings,
                                           .engine = &engine,
                                           .host = &host,
                                           .player_path = player_path,
                                           .entries = demo_registry,
                                           .entry_count = demo_registry_count,
                                           .categories = demo_categories,
                                           .category_count = demo_category_count,
                                           .start = demo_start,
                                           .direct = demo_card,
                                           .fixed_clock = demo_card,
                                           .navigate = demo_navigation,
                                           .capture = demo_capture,
                                           .developer = DEMO_DEVELOPER,
                                           .software = demo_software,
                                           .validation = demo_validation,
                                           .audio = !demo_no_audio && !demo_card,
                                           .trace = demo_trace || demo_navigation != NULL,
                                           .launch = {.ui_scale = (float)demo_ui_scale / 100.0f,
                                                      .inspector = demo_inspector,
                                                      .cpu_skinning = demo_cpu_skinning,
                                                      .card = demo_card}};
        status = demo_host_run(&options);
    }
    tb_str_free(NULL, player_path);
    tb_settings_destroy(settings);
    if (!tb_fmt_flush())
    {
        return EXIT_FAILURE;
    }
    return status;
}

/* `badger-demo list`: every demo the build registered. */
static int demo_list(const tb_cli_outcome *outcome, void *context)
{
    (void)outcome;
    (void)context;
    for (size_t index = 0; index < demo_registry_count; index++)
    {
        const demo_entry *const entry = &demo_registry[index];
        (void)tb_fmt_print("%-20s %-28s %s\n", entry->name, entry->category, entry->title);
    }
    return tb_fmt_flush() ? EXIT_SUCCESS : EXIT_FAILURE;
}

static const tb_cli_option demo_options[] = {
    {.long_name = "demo",
     .name = "NAME",
     .text = &demo_start,
     .help = "Play this demo at once, from the home screen; `badger-demo list` names them."},
    {.long_name = "set",
     .name = "NAME=VALUE",
     .texts = demo_values,
     .capacity = DEMO_MOST_VALUES,
     .count = &demo_value_count,
     .help = "Give a setting a value for this session; may be given more than once."},
    {.long_name = "renderer",
     .name = "NAME",
     .text = &demo_renderer_name,
     .help = "The graphics API to draw through: auto, d3d12, d3d11, vulkan, opengl, metal, "
             "software, or null; the same as --set graphics.renderer=NAME."},
    {.long_name = "frames",
     .name = "COUNT",
     .integer = &demo_frames,
     .minimum = 1,
     .maximum = INT64_MAX,
     .help = "Stop after this many frames, as tests do; the same as --set "
             "developer.frame_count=COUNT."},
    {.long_name = "navigate",
     .name = "ACTIONS",
     .text = &demo_navigation,
     .help = "Give the host these actions, one a frame while nothing fades, as tests do: up, "
             "down, left, right, accept, back, next, previous, tab_next, tab_previous, menu, or "
             "wait, joined by commas; each screen and scene is then written out."},
    {.long_name = "capture",
     .name = "FILE",
     .text = &demo_capture,
     .help = "With --frames, save the last frame as this PNG file."},
    {.long_name = "card",
     .flag = &demo_card,
     .help = "Capture the card of the demo --demo names, as the build does: the demo by itself, "
             "with no home screen, fades or overlays, in a small window, one tick a frame, so "
             "that with --frames and --capture each run saves the same picture."},
    {.long_name = "trace",
     .flag = &demo_trace,
     .help = "Write each screen shown and each choice to standard output."},
    {.long_name = "no-audio",
     .flag = &demo_no_audio,
     .help = "Open no audio device: the demos' sounds play to nothing."},
    {.long_name = "settings-file",
     .name = "FILE",
     .text = &demo_settings_file,
     .help = "Use this settings file in place of the player's usual one."},
    {.long_name = "software",
     .flag = &demo_software,
     .help = "Request a software graphics adapter, including when switching renderers."},
    {.long_name = "validation",
     .flag = &demo_validation,
     .help = "Turn on the graphics API's validation, such as the D3D12 debug layer."},
    {.long_name = "inspector",
     .flag = &demo_inspector,
     .help = "Start the demos that have an inspector with it shown: every setting, and the "
             "frame's statistics. F1 or the backquote shows and hides it."},
    {.long_name = "cpu-skinning",
     .flag = &demo_cpu_skinning,
     .help = "Skin meshes on the CPU, as a device that cannot skin on the GPU does."},
    {.long_name = "ui-scale",
     .name = "PERCENT",
     .integer = &demo_ui_scale,
     .minimum = DEMO_UI_SCALE_LEAST,
     .maximum = DEMO_UI_SCALE_MOST,
     .help = "Draw the demos' own interfaces at this share of the display's scale: 150 is half "
             "as large again. The default is 100."},
    {.long_name = "log-file",
     .name = "FILE",
     .text = &demo_log_file,
     .help = "Write the log and all other output to this file, made or emptied, in place of "
             "standard output and standard error."},
};

static const tb_cli_command demo_commands[] = {
    {.name = "list", .summary = "List the demos, with their categories.", .run = demo_list},
};

static const tb_cli_command demo_program = {
    .name = "badger-demo",
    .version = TB_VERSION_STRING,
    .description = "Every demo of the Tenacious Badger engine, on a home screen: choose one to "
                   "play it, Escape or Start to pause it, and return home from its menu.",
    .options = demo_options,
    .option_count = TB_CLI_COUNT_OF(demo_options),
    .commands = demo_commands,
    .command_count = TB_CLI_COUNT_OF(demo_commands),
    .command_optional = true,
    .run = demo_run,
};

static int demo_main(const tb_arguments *arguments)
{
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;

    if (tb_cli_parse(&demo_program, arguments->count, arguments->values, &outcome) != TB_CLI_OK)
    {
        return tb_cli_finish(&outcome);
    }
    if (demo_log_file != NULL && !tb_process_write_output_to(demo_log_file))
    {
        (void)tb_fmt_print_error("badger-demo: error: --log-file %s: the file could not be made\n",
                                 demo_log_file);
        return EXIT_FAILURE;
    }
    TB_ASSERT(outcome.command != NULL && outcome.command->run != NULL);
    return outcome.command->run(&outcome, NULL);
}

int main(int count, char **values)
{
    tb_arguments arguments = TB_ARGUMENTS_INIT;
    int status = EXIT_FAILURE;

    tb_crash_catch();
    (void)tb_crash_write_dumps(NULL);
    /* coverage-off: only a system out of memory cannot give them */
    if (!tb_process_get_arguments(count, values, &arguments))
    {
        (void)tb_fmt_print_error("badger-demo: the command line could not be read\n");
        return EXIT_FAILURE;
    }
    /* coverage-on */
    status = demo_main(&arguments);
    tb_process_release_arguments(&arguments);
    return status;
}
