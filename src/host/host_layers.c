/* A host program's settings, in their layers (host_layers.h). */
#include "host_layers.h"

#include "badger/cli.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/str.h"

#include <inttypes.h>
#include <stdlib.h>

/* Bytes enough for any int64_t in decimal. */
#define TB_HOST_FRAMES_CAPACITY 24

/* The host's defaults, over the engine's: screens designed at 1920 by 1080,
 * expanded to fill any window. */
static const char tb_host_layers_defaults[] = "engine.tick_rate = 60\n"
                                              "display.design_width = 1920\n"
                                              "display.design_height = 1080\n"
                                              "display.stretch_aspect = expand\n"
                                              "display.stretch_scale_mode = fractional\n"
                                              "display.bar_color = \"#000000\"\n";

/* Where a layer of settings came from, for its problems. */
typedef struct tb_host_layer_source
{
    const char *program;
    const char *source;
} tb_host_layer_source;

static void tb_host_layers_report(void *context, const tb_settings_problem *problem)
{
    const tb_host_layer_source *const source = (const tb_host_layer_source *)context;

    (void)tb_fmt_print_error("%s: %s: %s\n", source->program, source->source, problem->message);
}

static int tb_host_layers_set(const tb_host_layers *layers, tb_settings *settings, const char *name,
                              const char *value, const char *given)
{
    tb_setting_error refused = TB_SETTING_ERROR_INIT;
    const tb_setting_result result =
        tb_settings_set(settings, TB_SETTING_LAYER_COMMAND_LINE, name, value, &refused);

    if (result != TB_SETTING_OK)
    {
        (void)tb_fmt_print_error("%s: error: %s: %s\n", layers->program, given, refused.message);
        return TB_CLI_EXIT_USAGE;
    }
    return EXIT_SUCCESS;
}

/* Each NAME=VALUE of the command line, then --renderer and --frames. */
static int tb_host_layers_apply(const tb_host_layers *layers, tb_settings *settings)
{
    int status = EXIT_SUCCESS;

    for (size_t index = 0; index < layers->value_count && status == EXIT_SUCCESS; index++)
    {
        const char *const assignment = layers->values[index];
        const size_t equals = tb_str_find_char(assignment, 0, TB_STR_END, '=');
        if (equals == TB_STR_NOT_FOUND)
        {
            (void)tb_fmt_print_error("%s: error: --set %s: expected NAME=VALUE\n", layers->program,
                                     assignment);
            return TB_CLI_EXIT_USAGE;
        }
        char *const name = tb_str_sub(NULL, assignment, 0, equals);
        status = tb_host_layers_set(layers, settings, name, assignment + equals + 1, assignment);
        tb_str_free(NULL, name);
    }
    if (status == EXIT_SUCCESS && layers->renderer != NULL)
    {
        status = tb_host_layers_set(layers, settings, "graphics.renderer", layers->renderer,
                                    "--renderer");
    }
    if (status == EXIT_SUCCESS && layers->frames > 0)
    {
        char value[TB_HOST_FRAMES_CAPACITY] = {0};
        (void)tb_fmt_buffer(value, sizeof(value), "%" PRId64, layers->frames);
        status = tb_host_layers_set(layers, settings, "developer.frame_count", value, "--frames");
    }
    return status;
}

/* The player's file: the one the command line names, or the usual one;
 * read when it is there. */
static char *tb_host_layers_load_player_file(const tb_host_layers *layers, tb_settings *settings)
{
    char *path = NULL;

    if (layers->settings_file != NULL)
    {
        path = tb_str_dup(NULL, layers->settings_file);
    }
    else if (tb_settings_player_file_path(layers->program, NULL, &path) != TB_FS_OK)
    {
        /* coverage-off: only a system without a configuration directory fails */
        (void)tb_fmt_print_error("%s: no place for the settings file; not saving\n",
                                 layers->program);
        return NULL;
        /* coverage-on */
    }
    tb_host_layer_source source = {layers->program, path};
    const tb_fs_result result = tb_settings_load_file(settings, TB_SETTING_LAYER_PLAYER_FILE,
                                                      (tb_path_view){path, tb_str_length(path)},
                                                      tb_host_layers_report, &source);
    if (result != TB_FS_OK && result != TB_FS_NOT_FOUND)
    {
        (void)tb_fmt_print_error("%s: %s could not be read: %s; starting from the defaults\n",
                                 layers->program, path, tb_fs_result_name(result));
    }
    return path;
}

int tb_host_layers_load(const tb_host_layers *layers, tb_settings *settings,
                        tb_engine_settings *engine, tb_host_settings *host, char **player_path)
{
    tb_host_layer_source defaults = {layers->program, "the defaults"};
    tb_host_layer_source replaced = {layers->program, "the settings in place of the player's"};

    tb_engine_settings_add(
        settings, TB_TEMPORARY(tb_engine_settings_options, .developer = layers->developer), engine);
    tb_host_settings_add(settings, host);
    (void)tb_settings_load_text(settings, TB_SETTING_LAYER_DEFAULT_FILE, tb_host_layers_defaults,
                                sizeof(tb_host_layers_defaults) - 1, tb_host_layers_report,
                                &defaults);
    if (layers->in_place_of_player != NULL)
    {
        (void)tb_settings_load_text(
            settings, TB_SETTING_LAYER_PLAYER_FILE, layers->in_place_of_player,
            tb_str_length(layers->in_place_of_player), tb_host_layers_report, &replaced);
    }
    else
    {
        *player_path = tb_host_layers_load_player_file(layers, settings);
    }
    return tb_host_layers_apply(layers, settings);
}
