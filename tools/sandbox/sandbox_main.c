/* badger-sandbox: one of badger-demo's demos, run by itself in a window,
 * for the tests that drive a scene by name and capture its last frame. It
 * is a command line over badger-demo's host and registry (demo/), so that
 * each scene has one copy: `--scene NAME` plays the demo of that name at
 * once, with no home screen and no fades, and exits when it ends. With
 * --frames it stops after that many frames, and with --capture it saves
 * the last first. */
#include "demo_host.h"
#include "demo_registry.h"

#include "badger/assert.h"
#include "badger/cli.h"
#include "badger/crash.h"
#include "badger/fmt.h"
#include "badger/process.h"
#include "badger/str.h"
#include "badger/version.h"

#include <inttypes.h>
#include <stdlib.h>

/* The most --set options one command line may give. */
#define SANDBOX_MOST_VALUES 32

/* Bytes enough for any int64_t in decimal. */
#define SANDBOX_FRAMES_CAPACITY 24

/* --ui-scale's bounds and default, in percent. */
#define SANDBOX_UI_SCALE_LEAST 50
#define SANDBOX_UI_SCALE_MOST 400
#define SANDBOX_UI_SCALE_DEFAULT 100

/* The command line. */
static const char *sandbox_renderer_name = NULL;
static const char *sandbox_scene_name = "shapes";
static int64_t sandbox_frames = 0;
static const char *sandbox_capture_path = NULL;
static int64_t sandbox_ui_scale = SANDBOX_UI_SCALE_DEFAULT;
static bool sandbox_show_inspector = false;
static bool sandbox_software = false;
static bool sandbox_cpu_skinning = false;
static bool sandbox_validation = false;
static const char *sandbox_values[SANDBOX_MOST_VALUES] = {0};
static size_t sandbox_value_count = 0;
static const char *sandbox_log_file = NULL;

static int sandbox_set(tb_settings *settings, const char *name, const char *value,
                       const char *given)
{
    const tb_setting_result result =
        tb_settings_set(settings, TB_SETTING_LAYER_COMMAND_LINE, name, value);

    if (result != TB_SETTING_OK)
    {
        (void)tb_fmt_print_error("badger-sandbox: error: %s: %s\n", given,
                                 tb_setting_result_name(result));
        return TB_CLI_EXIT_USAGE;
    }
    return EXIT_SUCCESS;
}

/* Each NAME=VALUE of the command line, then --renderer and --frames. */
static int sandbox_apply_command_line(tb_settings *settings)
{
    int status = EXIT_SUCCESS;

    for (size_t index = 0; index < sandbox_value_count && status == EXIT_SUCCESS; index++)
    {
        const char *const assignment = sandbox_values[index];
        const size_t equals = tb_str_find_char(assignment, 0, TB_STR_END, '=');
        if (equals == TB_STR_NOT_FOUND)
        {
            (void)tb_fmt_print_error("badger-sandbox: error: --set %s: expected NAME=VALUE\n",
                                     assignment);
            return TB_CLI_EXIT_USAGE;
        }
        char *const name = tb_str_sub(NULL, assignment, 0, equals);
        status = sandbox_set(settings, name, assignment + equals + 1, assignment);
        tb_str_free(NULL, name);
    }
    if (status == EXIT_SUCCESS && sandbox_renderer_name != NULL)
    {
        status = sandbox_set(settings, "graphics.renderer", sandbox_renderer_name, "--renderer");
    }
    if (status == EXIT_SUCCESS && sandbox_frames > 0)
    {
        char value[SANDBOX_FRAMES_CAPACITY] = {0};
        (void)tb_fmt_buffer(value, sizeof(value), "%" PRId64, sandbox_frames);
        status = sandbox_set(settings, "developer.frame_count", value, "--frames");
    }
    return status;
}

static int sandbox_run(const tb_cli_outcome *outcome, void *context)
{
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = {0};
    demo_host_settings host = {0};
    int status = EXIT_SUCCESS;

    (void)outcome;
    (void)context;
    tb_engine_settings_add(settings, &(tb_engine_settings_options){.developer = true}, &engine);
    demo_host_add_settings(settings, &host);
    status = sandbox_apply_command_line(settings);
    if (status == EXIT_SUCCESS)
    {
        const demo_host_options options = {.settings = settings,
                                           .engine = &engine,
                                           .host = &host,
                                           .entries = demo_registry,
                                           .entry_count = demo_registry_count,
                                           .categories = demo_categories,
                                           .category_count = demo_category_count,
                                           .start = sandbox_scene_name,
                                           .direct = true,
                                           .capture = sandbox_capture_path,
                                           .developer = true,
                                           .software = sandbox_software,
                                           .validation = sandbox_validation,
                                           .audio = true,
                                           .launch = {.ui_scale = (float)sandbox_ui_scale / 100.0f,
                                                      .inspector = sandbox_show_inspector,
                                                      .cpu_skinning = sandbox_cpu_skinning}};
        status = demo_host_run(&options);
    }
    tb_settings_destroy(settings);
    if (!tb_fmt_flush())
    {
        return EXIT_FAILURE;
    }
    return status;
}

/* `badger-sandbox list`: every demo, by the names --scene takes. */
static int sandbox_list(const tb_cli_outcome *outcome, void *context)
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

static const tb_cli_option sandbox_options[] = {
    {.long_name = "renderer",
     .name = "NAME",
     .text = &sandbox_renderer_name,
     .help = "The backend to draw with, as graphics.renderer names it: auto, d3d12, null..."},
    {.long_name = "scene",
     .name = "NAME",
     .text = &sandbox_scene_name,
     .help = "The demo to play; `badger-sandbox list` names them. The default is shapes."},
    {.long_name = "frames",
     .name = "COUNT",
     .integer = &sandbox_frames,
     .minimum = 1,
     .maximum = INT64_MAX,
     .help = "Stop after this many frames."},
    {.long_name = "capture",
     .name = "FILE",
     .text = &sandbox_capture_path,
     .help = "With --frames, save the last frame as this file: BMP when it ends in .bmp, PNG "
             "otherwise."},
    {.long_name = "ui-scale",
     .name = "PERCENT",
     .integer = &sandbox_ui_scale,
     .minimum = SANDBOX_UI_SCALE_LEAST,
     .maximum = SANDBOX_UI_SCALE_MOST,
     .help = "Draw the interface at this share of the display's scale: 150 is half as large "
             "again. The default is 100."},
    {.long_name = "inspector",
     .flag = &sandbox_show_inspector,
     .help = "Start with the inspector shown: every setting, and the frame's statistics. F1 or "
             "the backquote shows and hides it."},
    {.long_name = "software",
     .flag = &sandbox_software,
     .help = "Draw on the system's GPU on the CPU (WARP on Windows), which draws the same "
             "pixels on every machine."},
    {.long_name = "cpu-skinning",
     .flag = &sandbox_cpu_skinning,
     .help = "Skin meshes on the CPU, as a device that cannot skin on the GPU does; the "
             "inspector switches between the two."},
    {.long_name = "validation",
     .flag = &sandbox_validation,
     .help = "Turn on the graphics API's validation, such as the D3D12 debug layer."},
    {.long_name = "set",
     .name = "NAME=VALUE",
     .texts = sandbox_values,
     .capacity = SANDBOX_MOST_VALUES,
     .count = &sandbox_value_count,
     .help = "Give a setting a value, such as display.vsync=off; may be given more than once."},
    {.long_name = "log-file",
     .name = "FILE",
     .text = &sandbox_log_file,
     .help = "Write the log and all other output to this file, made or emptied, in place of "
             "standard output and standard error, which nothing reads under Proton."},
};

static const tb_cli_command sandbox_commands[] = {
    {.name = "list", .summary = "List the demos it plays.", .run = sandbox_list},
};

static const tb_cli_command sandbox_program = {
    .name = "badger-sandbox",
    .version = TB_VERSION_STRING,
    .description = "Play one of badger-demo's demos by itself in a window, as the tests do: by "
                   "name, for a number of frames, capturing the last.",
    .options = sandbox_options,
    .option_count = TB_CLI_COUNT_OF(sandbox_options),
    .commands = sandbox_commands,
    .command_count = TB_CLI_COUNT_OF(sandbox_commands),
    .command_optional = true,
    .run = sandbox_run,
};

/* Read the command line, send the output where --log-file says before
 * anything is written, then run the command chosen. */
static int sandbox_parse_and_run(const tb_arguments *arguments)
{
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;

    if (tb_cli_parse(&sandbox_program, arguments->count, arguments->values, &outcome) != TB_CLI_OK)
    {
        return tb_cli_finish(&outcome);
    }
    if (sandbox_log_file != NULL && !tb_process_write_output_to(sandbox_log_file))
    {
        (void)tb_fmt_print_error("badger-sandbox: error: --log-file %s: the file could not be "
                                 "made\n",
                                 sandbox_log_file);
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
    /* coverage-off: only a system out of memory cannot give them */
    if (!tb_process_get_arguments(count, values, &arguments))
    {
        (void)tb_fmt_print_error("badger-sandbox: the command line could not be read\n");
        return EXIT_FAILURE;
    }
    /* coverage-on */
    status = sandbox_parse_and_run(&arguments);
    tb_process_release_arguments(&arguments);
    return status;
}
