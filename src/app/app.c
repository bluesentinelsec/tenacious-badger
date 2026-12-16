/* The application runner, the productivity layer of badger/app.h: what a
 * profile's front needs, opened with the public functions of the modules
 * beneath it, run, and closed. Each opinion here is a field of the profile
 * or a setting, and everything opened is handed to the application. */
#include "badger/app.h"

#include "badger/assert.h"
#include "badger/canvas.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/material.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/rhi.h"
#include "badger/shader_cache.h"
#include "badger/str.h"
#include "badger/ui.h"
#include "badger/vfs.h"

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#define TB_APP_PATH_CAPACITY 4096
/* A macOS application bundle's resources, from its executable. */
#define TB_APP_BUNDLE_RESOURCES "../Resources"
/* Bytes of a setting written as text, and of a look's name. */
#define TB_APP_VALUE_CAPACITY 64
/* The longer side of the window a stub is simulated in, in logical units:
 * what fits a laptop's display with room around it. */
#define TB_APP_SIMULATED_SIDE 800u
/* The field of view an application's camera begins with, in radians. */
#define TB_APP_FIELD_OF_VIEW 1.0f

struct tb_app
{
    const tb_app_desc *desc;
    tb_app_profile profile; /* the description's, with its changes */
    int status;
    bool quitting;
    bool started; /* start was called, and returned true */

    /* A window's. */
    tb_settings *settings;
    bool owns_settings;
    tb_engine_settings own_engine; /* the engine's settings, when the runner made them */
    const tb_engine_settings *engine;
    char *player_path;         /* the player's settings file, when the runner keeps one */
    uint64_t settings_version; /* of the registry, when the run began */
    tb_window_system *system;
    tb_window *window;
    tb_vfs *shader_files;
    tb_shader_cache *shader_cache;
    tb_renderer *renderer;
    tb_font_catalog *catalog;
    tb_ui_fonts fonts;
    tb_gui *gui;
    tb_game_loop *loop;
    tb_camera camera;
    tb_vec4 clear;
    bool clear_chosen; /* the application set it: it no longer follows the look */
    uint64_t vsync_version;

    /* A terminal's. */
    tb_terminal *terminal;
    bool owns_terminal;
    bool was_raw;
    tb_screen *screen;
};

/* ---------------------------------------------------------------------------
 * The profile's defaults, as settings.
 * ------------------------------------------------------------------------- */

/* Give a setting a value at the default file's layer, where an
 * application's own file of defaults has not: the player's file and the
 * command line stay above it. */
static void tb_app_default(tb_setting *setting, const char *text)
{
    if (tb_setting_has_layer(setting, TB_SETTING_LAYER_DEFAULT_FILE))
    {
        return;
    }
    (void)tb_setting_parse(setting, TB_SETTING_LAYER_DEFAULT_FILE, text, tb_str_length(text));
}

static void tb_app_default_unsigned(tb_setting *setting, uint32_t value)
{
    char text[TB_APP_VALUE_CAPACITY] = {0};

    (void)tb_fmt_buffer(text, sizeof(text), "%u", (unsigned)value);
    tb_app_default(setting, text);
}

/* The size of the window a stub is simulated in: its design's shape, its
 * longer side TB_APP_SIMULATED_SIDE units. */
static void tb_app_simulated_size(const tb_app_profile *profile, uint32_t *width, uint32_t *height)
{
    const uint32_t design_width = profile->policy.design_width;
    const uint32_t design_height = profile->policy.design_height;
    const uint32_t longer = design_width > design_height ? design_width : design_height;

    if (design_width == 0 || design_height == 0)
    {
        return;
    }
    *width = (uint32_t)((uint64_t)design_width * TB_APP_SIMULATED_SIDE / longer);
    *height = (uint32_t)((uint64_t)design_height * TB_APP_SIMULATED_SIDE / longer);
}

static void tb_app_apply_profile(tb_app *app)
{
    const tb_engine_settings *const engine = app->engine;
    const tb_app_profile *const profile = &app->profile;
    const tb_viewport_policy *const policy = &profile->policy;
    char text[TB_APP_VALUE_CAPACITY] = {0};

    /* A mode that is none of the window's is no default: the setting keeps
     * its own. */
    if ((size_t)profile->window_mode < tb_setting_choice_count(engine->display.window_mode))
    {
        tb_app_default(
            engine->display.window_mode,
            tb_setting_choice_name(engine->display.window_mode, (size_t)profile->window_mode));
    }
    if (profile->window_width > 0 && profile->window_height > 0)
    {
        tb_app_default_unsigned(engine->display.window_width, profile->window_width);
        tb_app_default_unsigned(engine->display.window_height, profile->window_height);
    }
    tb_app_default_unsigned(engine->display.design_width, policy->design_width);
    tb_app_default_unsigned(engine->display.design_height, policy->design_height);
    tb_app_default(engine->display.stretch_aspect, tb_viewport_aspect_name(policy->aspect));
    tb_app_default(engine->display.stretch_scale_mode,
                   tb_viewport_scale_mode_name(policy->scale_mode));
    tb_app_default(engine->display.stretch_render_mode,
                   tb_viewport_render_mode_name(policy->render_mode));
    if (policy->scale > 0.0f)
    {
        (void)tb_fmt_buffer(text, sizeof(text), "%.4f", (double)policy->scale);
        tb_app_default(engine->display.stretch_scale, text);
    }
    tb_app_default(engine->user_interface.look,
                   profile->look != NULL ? profile->look : TB_GUI_DEFAULT_LOOK);
    tb_app_default(engine->user_interface.appearance, tb_gui_appearance_name(profile->appearance));
}

/* The description's profile, with the description's own changes, and the
 * shape of a desktop window for a stub that is simulated. */
static void tb_app_choose_profile(tb_app *app)
{
    const tb_app_desc *const desc = app->desc;

    app->profile = desc->profile != NULL ? *desc->profile : *tb_app_profile_desktop();
    if (desc->design_width > 0 && desc->design_height > 0)
    {
        app->profile.policy.design_width = desc->design_width;
        app->profile.policy.design_height = desc->design_height;
    }
    if (desc->orientations != 0)
    {
        app->profile.orientations = desc->orientations;
    }
    if (desc->look != NULL)
    {
        app->profile.look = desc->look;
    }
    if (desc->simulate && app->profile.host != TB_APP_HOST_DESKTOP)
    {
        app->profile.window_mode = TB_WINDOW_MODE_WINDOWED;
        tb_app_simulated_size(&app->profile, &app->profile.window_width,
                              &app->profile.window_height);
    }
}

/* ---------------------------------------------------------------------------
 * A window: its settings.
 * ------------------------------------------------------------------------- */

/* The settings: the caller's, or the runner's own with the player's file,
 * kept in the user's configuration directory under the application's name. */
static void tb_app_open_settings(tb_app *app)
{
    const tb_app_desc *const desc = app->desc;

    if (desc->settings != NULL)
    {
        TB_ASSERT_MSG(desc->engine != NULL, "settings given without the engine's");
        app->settings = desc->settings;
        app->engine = desc->engine;
    }
    else
    {
        app->settings = tb_settings_create();
        app->owns_settings = true;
        tb_engine_settings_add(app->settings, NULL, &app->own_engine);
        app->engine = &app->own_engine;
    }
    tb_app_apply_profile(app);
    if (app->owns_settings &&
        tb_settings_player_file_path(desc->name, NULL, &app->player_path) == TB_FS_OK)
    {
        (void)tb_settings_load_file(
            app->settings, TB_SETTING_LAYER_PLAYER_FILE,
            (tb_path_view){app->player_path, tb_str_length(app->player_path)}, NULL, NULL);
    }
    if (desc->renderer != NULL)
    {
        (void)tb_setting_parse(app->engine->graphics.renderer, TB_SETTING_LAYER_COMMAND_LINE,
                               desc->renderer, tb_str_length(desc->renderer));
    }
    if (desc->frames > 0)
    {
        char frames[TB_APP_VALUE_CAPACITY] = {0};
        (void)tb_fmt_buffer(frames, sizeof(frames), "%llu", (unsigned long long)desc->frames);
        (void)tb_setting_parse(app->engine->developer.frame_count, TB_SETTING_LAYER_COMMAND_LINE,
                               frames, tb_str_length(frames));
    }
    app->settings_version = tb_settings_version(app->settings);
}

/* Keep the player's choices, when the run changed any, and release what
 * the runner made. */
static void tb_app_close_settings(tb_app *app)
{
    if (app->owns_settings && app->player_path != NULL &&
        tb_settings_version(app->settings) != app->settings_version)
    {
        (void)tb_settings_save_file(
            app->settings, (tb_path_view){app->player_path, tb_str_length(app->player_path)});
    }
    tb_str_free(NULL, app->player_path);
    app->player_path = NULL;
    if (app->owns_settings)
    {
        tb_settings_destroy(app->settings);
    }
    app->settings = NULL;
    app->engine = NULL;
}

/* ---------------------------------------------------------------------------
 * A window: the renderer's files.
 * ------------------------------------------------------------------------- */

/* A directory beside the executable, normalized; false when it cannot be
 * named. */
static bool tb_app_beside(const char *relative, char path[TB_APP_PATH_CAPACITY])
{
    char executable[TB_APP_PATH_CAPACITY] = {0};
    char joined[TB_APP_PATH_CAPACITY] = {0};
    size_t required = 0;
    const tb_path_style style = tb_fs_native_style();

    if (tb_fs_get_location(TB_FS_EXECUTABLE, executable, sizeof(executable), &required) != TB_FS_OK)
    {
        return false;
    }
    return tb_path_join(style, (tb_path_view){executable, tb_str_length(executable)},
                        (tb_path_view){relative, tb_str_length(relative)}, joined, sizeof(joined),
                        &required) == TB_PATH_OK &&
           tb_path_normalize(style, (tb_path_view){joined, tb_str_length(joined)}, path,
                             TB_APP_PATH_CAPACITY, &required) == TB_PATH_OK;
}

/* Where the renderer finds the shader libraries a build writes: beside the
 * executable, or in a macOS bundle's Resources; and the user's shader
 * cache, while shaders may be compiled at run time. */
static void tb_app_open_shader_files(tb_app *app)
{
    char directory[TB_APP_PATH_CAPACITY] = {0};
    char bundled[TB_APP_PATH_CAPACITY] = {0};
    char cache[TB_APP_PATH_CAPACITY] = {0};
    tb_fs_info info = {0};

    app->shader_files = tb_vfs_create(NULL);
    if (tb_app_beside(TB_APP_BUNDLE_RESOURCES, bundled) &&
        tb_fs_query((tb_path_view){bundled, tb_str_length(bundled)}, &info) == TB_FS_OK &&
        info.kind == TB_FS_DIRECTORY)
    {
        (void)tb_vfs_mount_directory(app->shader_files, "", 0, bundled, 0);
    }
    else if (tb_app_beside(".", directory))
    {
        (void)tb_vfs_mount_directory(app->shader_files, "", 0, directory, 0);
    }
    if (tb_setting_boolean(app->engine->shaders.runtime_compile) &&
        tb_shader_cache_default_directory(cache, sizeof(cache)))
    {
        (void)tb_shader_cache_open(cache, &app->shader_cache);
    }
}

/* ---------------------------------------------------------------------------
 * A window: the look.
 * ------------------------------------------------------------------------- */

/* Draw the GUI by the look and the appearance the settings name, when they
 * are not the ones it is drawn by: a player's choice, an options menu's, or
 * tb_app_set_look()'s. */
static void tb_app_follow_look(tb_app *app)
{
    const tb_engine_settings *const engine = app->engine;
    const tb_gui_appearance appearance =
        tb_setting_choice(engine->user_interface.appearance) == (size_t)TB_GUI_APPEARANCE_DARK
            ? TB_GUI_APPEARANCE_DARK
            : TB_GUI_APPEARANCE_LIGHT;
    const tb_gui_look *const current = tb_gui_look_of(app->gui);
    char name[TB_APP_VALUE_CAPACITY + 1] = {0};

    (void)tb_setting_text(engine->user_interface.look, name, sizeof(name));
    if (current != NULL && tb_str_equal(current->name, name) &&
        tb_gui_appearance_of(app->gui) == appearance)
    {
        return;
    }
    /* A look the GUI does not have, as a settings file from another
     * program may name, is the engine's own. */
    if (!tb_gui_set_look(app->gui, name, appearance))
    {
        (void)tb_gui_set_look(app->gui, TB_GUI_DEFAULT_LOOK, appearance);
    }
}

/* The color behind everything: the application's, or the look's window. */
static tb_vec4 tb_app_clear_color(const tb_app *app)
{
    if (app->clear_chosen || app->gui == NULL)
    {
        return app->clear;
    }
    return tb_gui_theme(app->gui)->colors[TB_UI_COLOR_WINDOW];
}

/* ---------------------------------------------------------------------------
 * A window: frames and events.
 * ------------------------------------------------------------------------- */

static void tb_app_fail(tb_app *app, const char *what, const char *why)
{
    (void)tb_fmt_print_error("%s: error: %s: %s\n", app->desc->name, what, why);
    app->status = EXIT_FAILURE;
}

/* What the renderer takes from the settings as they change: the display
 * policy, turned to the frame where the application permits it, vertical
 * sync, and the quality. The loop applies the window's. */
static void tb_app_apply_settings(tb_app *app)
{
    const tb_engine_settings *const engine = app->engine;
    const uint64_t vsync = tb_setting_version(engine->display.vsync);
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    tb_viewport_policy policy = TB_VIEWPORT_POLICY_INIT;
    uint32_t width = 0;
    uint32_t height = 0;

    if (vsync != app->vsync_version)
    {
        tb_renderer_set_vsync(app->renderer, tb_setting_choice(engine->display.vsync) != 0);
        app->vsync_version = vsync;
    }
    tb_renderer_set_anisotropy(app->renderer, tb_engine_settings_anisotropy(engine));
    tb_renderer_quality_from_settings(engine, &quality);
    tb_renderer_set_quality(app->renderer, &quality);
    tb_viewport_policy_from_settings(engine, &policy);
    tb_renderer_size(app->renderer, &width, &height);
    policy = tb_viewport_policy_oriented(&policy, app->profile.orientations, width, height);
    tb_renderer_set_viewport_policy(app->renderer, &policy,
                                    tb_viewport_aspect_ratio_from_settings(engine));
    if (app->gui != NULL)
    {
        tb_gui_set_scale(app->gui, (float)tb_setting_number(engine->user_interface.scale));
        tb_app_follow_look(app);
    }
}

/* The device was lost: recover it, or stop. */
/* coverage-off: no device a test draws with is lost */
static void tb_app_recover(tb_app *app)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    if (tb_renderer_recover_device(app->renderer, &error) == TB_RHI_OK)
    {
        return;
    }
    tb_app_fail(app, "the graphics device was lost", error.message);
    tb_game_loop_quit(app->loop);
}
/* coverage-on */

static void tb_app_on_tick(void *context, const tb_game_time *time)
{
    tb_app *const app = context;

    if (app->desc->callbacks.tick != NULL)
    {
        app->desc->callbacks.tick(app, time, app->desc->callbacks.user);
    }
}

static void tb_app_on_frame(void *context, const tb_game_time *time)
{
    tb_app *const app = context;
    const tb_app_callbacks *const callbacks = &app->desc->callbacks;

    tb_app_apply_settings(app);
    if (callbacks->frame != NULL)
    {
        callbacks->frame(app, time, callbacks->user);
    }
    if (app->gui != NULL)
    {
        const tb_viewport viewport = tb_renderer_viewport(app->renderer);
        tb_gui_set_viewport(app->gui, &viewport);
        tb_gui_update(app->gui, time->frame_seconds);
    }
    if (!tb_renderer_begin_frame(app->renderer, &app->camera, tb_app_clear_color(app)))
    {
        /* coverage-off: a window that shows nothing, or a device that was lost */
        if (tb_rhi_wait(tb_renderer_device(app->renderer), 0) == TB_RHI_DEVICE_LOST)
        {
            tb_app_recover(app);
        }
        return;
        /* coverage-on */
    }
    if (callbacks->draw != NULL)
    {
        callbacks->draw(app, time, callbacks->user);
    }
    if (app->gui != NULL)
    {
        tb_gui_draw(app->gui, app->renderer);
        tb_window_set_cursor(app->window, tb_gui_cursor(app->gui));
    }
    /* coverage-off: no device a test draws with is lost */
    if (tb_renderer_end_frame(app->renderer) == TB_RHI_DEVICE_LOST)
    {
        tb_app_recover(app);
    }
    /* coverage-on */
}

static bool tb_app_on_event(void *context, const tb_window_event *event)
{
    tb_app *const app = context;
    const tb_app_callbacks *const callbacks = &app->desc->callbacks;

    if (app->gui != NULL)
    {
        tb_gui_feed_event(app->gui, event);
    }
    if (callbacks->event != NULL && callbacks->event(app, event, callbacks->user))
    {
        return true;
    }
    /* Escape is the application's, a menu's or a dialog's: the loop does
     * not quit by it. */
    return event->type == TB_WINDOW_EVENT_KEY_DOWN && event->key == TB_KEY_ESCAPE;
}

static bool tb_app_on_confirm_quit(void *context, tb_game_quit_reason reason)
{
    tb_app *const app = context;
    const tb_app_callbacks *const callbacks = &app->desc->callbacks;

    (void)reason;
    return callbacks->closing == NULL || callbacks->closing(app, callbacks->user);
}

/* ---------------------------------------------------------------------------
 * A window: opening and closing.
 * ------------------------------------------------------------------------- */

static bool tb_app_open_window(tb_app *app)
{
    tb_window_options options = {0};
    tb_window_error error = TB_WINDOW_ERROR_INIT;

    if (tb_window_system_open(NULL, &app->system, &error) != TB_WINDOW_OK)
    {
        tb_app_fail(app, "no window", error.message);
        return false;
    }
    tb_engine_settings_window_options(app->engine, app->desc->name, &options);
    /* coverage-off: only a system out of resources refuses a window */
    if (tb_window_create(app->system, &options, &app->window, &error) != TB_WINDOW_OK)
    {
        tb_app_fail(app, "the window could not be made", error.message);
        return false;
    }
    /* coverage-on */
    return true;
}

static bool tb_app_open_renderer(tb_app *app)
{
    tb_renderer_options options = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    tb_app_open_shader_files(app);
    options.window = app->window;
    options.device.adapter = TB_RHI_ADAPTER_HIGH_PERFORMANCE;
    options.vsync = tb_setting_choice(app->engine->display.vsync) != 0;
    options.anisotropy = tb_engine_settings_anisotropy(app->engine);
    options.shader_vfs = app->shader_files;
    options.shader_cache = app->shader_cache;
    options.shader_library_only = !tb_setting_boolean(app->engine->shaders.runtime_compile);
    tb_engine_settings_device_options(app->engine, &options.device);
    if (tb_renderer_create(&options, &app->renderer, &error) != TB_RHI_OK)
    {
        tb_app_fail(app, "no renderer", error.message);
        return false;
    }
    app->vsync_version = tb_setting_version(app->engine->display.vsync);
    return true;
}

/* The GUI, in the engine's fonts and the profile's look. A build of the
 * engine that carries no fonts has no GUI: the application draws its own. */
static void tb_app_open_gui(tb_app *app)
{
    tb_ui_theme palette = tb_ui_theme_dark();

    app->catalog = tb_font_catalog_create(NULL);
    if (!tb_ui_fonts_open(app->catalog, NULL, &app->fonts))
    {
        return;
    }
    tb_ui_theme_set_fonts(&palette, &app->fonts);
    app->gui = tb_gui_create(&(tb_gui_options){.theme = &palette, .catalog = app->catalog});
    tb_app_follow_look(app);
}

static void tb_app_open_loop(tb_app *app)
{
    tb_input *input = NULL;

    app->loop = tb_game_loop_create(
        &(tb_game_loop_options){.system = app->system,
                                .window = app->window,
                                .settings = app->engine,
                                .callbacks = {.tick = tb_app_on_tick,
                                              .frame = tb_app_on_frame,
                                              .event = tb_app_on_event,
                                              .confirm_quit = tb_app_on_confirm_quit,
                                              .context = app}});
    input = tb_game_loop_input(app->loop);
    /* A gamepad walks the GUI by the first player's `ui` actions. */
    if (app->gui != NULL && input != NULL && tb_input_player_count(input) > 0)
    {
        tb_gui_use_input(app->gui, &(tb_gui_input_desc){.player = tb_input_player_at(input, 0)});
    }
}

static void tb_app_close_window(tb_app *app)
{
    if (app->renderer != NULL)
    {
        (void)tb_rhi_wait_idle(tb_renderer_device(app->renderer));
    }
    /* The GUI lets go of the loop's input before the loop goes. */
    if (app->gui != NULL)
    {
        tb_gui_use_input(app->gui, NULL);
    }
    tb_game_loop_destroy(app->loop);
    if (app->gui != NULL && app->renderer != NULL)
    {
        tb_gui_forget_fonts(app->gui, app->renderer);
    }
    tb_gui_destroy(app->gui);
    for (size_t font = 0; font < TB_UI_FONT_COUNT; font++)
    {
        if (app->fonts.fonts[font] != NULL && app->renderer != NULL)
        {
            tb_canvas_forget_font(app->renderer, app->fonts.fonts[font]);
        }
    }
    tb_ui_fonts_close(&app->fonts);
    tb_font_catalog_destroy(app->catalog);
    tb_renderer_destroy(app->renderer);
    tb_vfs_destroy(app->shader_files);
    tb_shader_cache_close(app->shader_cache);
    tb_window_destroy(app->window);
    tb_window_system_close(app->system);
    app->loop = NULL;
    app->gui = NULL;
    app->catalog = NULL;
    app->renderer = NULL;
    app->shader_files = NULL;
    app->shader_cache = NULL;
    app->window = NULL;
    app->system = NULL;
}

/* Call the application's start; false when it refused. */
static bool tb_app_start(tb_app *app)
{
    const tb_app_callbacks *const callbacks = &app->desc->callbacks;

    if (callbacks->start != NULL && !callbacks->start(app, callbacks->user))
    {
        tb_app_fail(app, "the application could not start", "its start returned false");
        return false;
    }
    app->started = true;
    return true;
}

static void tb_app_stop(tb_app *app)
{
    const tb_app_callbacks *const callbacks = &app->desc->callbacks;

    if (app->started && callbacks->stop != NULL)
    {
        callbacks->stop(app, callbacks->user);
    }
    app->started = false;
}

static void tb_app_run_window(tb_app *app)
{
    tb_app_open_settings(app);
    if (tb_app_open_window(app) && tb_app_open_renderer(app))
    {
        tb_app_open_gui(app);
        tb_app_open_loop(app);
        if (tb_app_start(app) && !app->quitting)
        {
            tb_game_loop_run(app->loop);
        }
        tb_app_stop(app);
    }
    tb_app_close_window(app);
    tb_app_close_settings(app);
}

/* ---------------------------------------------------------------------------
 * A terminal.
 * ------------------------------------------------------------------------- */

static bool tb_app_open_terminal(tb_app *app)
{
    const tb_terminal_options options = {.mouse = true, .bracketed_paste = true};
    tb_terminal_error error = TB_TERMINAL_ERROR_INIT;

    app->terminal = app->desc->terminal;
    if (app->terminal == NULL)
    {
        if (tb_terminal_open(&options, &app->terminal, &error) != TB_TERMINAL_OK)
        {
            tb_app_fail(app, "no terminal", error.message);
            return false;
        }
        app->owns_terminal = true;
    }
    app->was_raw = tb_terminal_is_raw(app->terminal);
    /* coverage-off: only a terminal the system takes away refuses these */
    if (!app->was_raw && tb_terminal_enter_raw(app->terminal, &error) != TB_TERMINAL_OK)
    {
        tb_app_fail(app, "the terminal could not be made raw", error.message);
        return false;
    }
    if (tb_screen_open(app->terminal, NULL, &app->screen, &error) != TB_TERMINAL_OK)
    {
        tb_app_fail(app, "the terminal's screen could not be opened", error.message);
        return false;
    }
    /* coverage-on */
    return true;
}

/* Give the user back the terminal as it was. */
static void tb_app_close_terminal(tb_app *app)
{
    tb_screen_close(app->screen);
    app->screen = NULL;
    if (app->terminal != NULL && !app->was_raw && tb_terminal_is_raw(app->terminal))
    {
        tb_terminal_leave_raw(app->terminal);
    }
    if (app->owns_terminal)
    {
        tb_terminal_close(app->terminal);
    }
    app->terminal = NULL;
}

/* Draw the screen, and write what changed. False when the terminal could
 * not be written. */
static bool tb_app_draw_terminal(tb_app *app)
{
    const tb_app_callbacks *const callbacks = &app->desc->callbacks;
    tb_terminal_error error = TB_TERMINAL_ERROR_INIT;

    if (callbacks->terminal_draw != NULL)
    {
        callbacks->terminal_draw(app, app->screen, callbacks->user);
    }
    /* coverage-off: only a terminal the system takes away cannot be written */
    if (tb_screen_flush(app->screen, &error) != TB_TERMINAL_OK)
    {
        tb_app_fail(app, "the terminal could not be written", error.message);
        return false;
    }
    /* coverage-on */
    return true;
}

/* Draw, then wait for an event and give it to the application, until it
 * quits, the terminal's input ends, or the frames asked for are drawn. */
static void tb_app_loop_terminal(tb_app *app)
{
    const tb_app_callbacks *const callbacks = &app->desc->callbacks;
    uint64_t drawn = 0;

    while (!app->quitting)
    {
        tb_terminal_event event = {0};
        tb_terminal_error error = TB_TERMINAL_ERROR_INIT;
        if (!tb_app_draw_terminal(app))
        {
            return;
        }
        drawn++;
        if (app->desc->frames > 0 && drawn >= app->desc->frames)
        {
            return;
        }
        const tb_terminal_result result =
            tb_terminal_read(app->terminal, TB_TERMINAL_WAIT_FOREVER, &event, &error);
        if (result == TB_TERMINAL_CLOSED)
        {
            return;
        }
        /* coverage-off: a wait without end does not time out, and only a
         * terminal the system takes away cannot be read */
        if (result == TB_TERMINAL_TIMEOUT)
        {
            continue;
        }
        if (result != TB_TERMINAL_OK)
        {
            tb_app_fail(app, "the terminal could not be read", error.message);
            return;
        }
        /* coverage-on */
        if (event.type == TB_TERMINAL_EVENT_RESIZE && event.size.columns > 0 && event.size.rows > 0)
        {
            tb_screen_resize(app->screen, &event.size);
        }
        if (callbacks->terminal_event != NULL)
        {
            callbacks->terminal_event(app, &event, callbacks->user);
        }
    }
}

static void tb_app_run_terminal(tb_app *app)
{
    if (tb_app_open_terminal(app))
    {
        if (tb_app_start(app))
        {
            tb_app_loop_terminal(app);
        }
        tb_app_stop(app);
    }
    tb_app_close_terminal(app);
}

/* ---------------------------------------------------------------------------
 * The runner.
 * ------------------------------------------------------------------------- */

int tb_app_run(const tb_app_desc *desc)
{
    TB_ASSERT(desc != NULL);
    TB_ASSERT_MSG(desc->name != NULL, "an application without a name");
    tb_app *const app = tb_calloc(1, sizeof(*app));
    char why[256] = {0};
    int status = EXIT_SUCCESS;

    app->desc = desc;
    app->camera = tb_camera_perspective(TB_APP_FIELD_OF_VIEW);
    tb_app_choose_profile(app);
    if (!desc->simulate &&
        tb_app_profile_status(&app->profile, why, sizeof(why)) == TB_APP_PROFILE_NOT_IMPLEMENTED)
    {
        (void)tb_fmt_print_error("%s: error: app: tb_app_run: %s\n", desc->name, why);
        tb_free(app);
        return TB_APP_EXIT_NOT_IMPLEMENTED;
    }
    switch (app->profile.front)
    {
    case TB_APP_FRONT_WINDOW:
        tb_app_run_window(app);
        break;
    case TB_APP_FRONT_TERMINAL:
        tb_app_run_terminal(app);
        break;
    case TB_APP_FRONT_NONE:
    case TB_APP_FRONT_COUNT:
        if (desc->callbacks.main != NULL)
        {
            app->status = desc->callbacks.main(app, desc->argument_count, desc->arguments,
                                               desc->callbacks.user);
        }
        break;
    }
    status = app->status;
    tb_free(app);
    return status;
}

const tb_app_profile *tb_app_profile_of(const tb_app *app)
{
    TB_ASSERT(app != NULL);
    return &app->profile;
}

const char *tb_app_name(const tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->desc->name;
}

tb_window *tb_app_window(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->window;
}

tb_window_system *tb_app_window_system(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->system;
}

tb_renderer *tb_app_renderer(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->renderer;
}

tb_gui *tb_app_gui(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->gui;
}

tb_game_loop *tb_app_loop(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->loop;
}

tb_settings *tb_app_settings(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->settings;
}

const tb_engine_settings *tb_app_engine_settings(const tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->engine;
}

tb_font_catalog *tb_app_fonts(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->catalog;
}

tb_terminal *tb_app_terminal(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->terminal;
}

tb_screen *tb_app_screen(tb_app *app)
{
    TB_ASSERT(app != NULL);
    return app->screen;
}

void tb_app_set_camera(tb_app *app, const tb_camera *camera)
{
    TB_ASSERT(app != NULL);
    TB_ASSERT(camera != NULL);
    app->camera = *camera;
}

void tb_app_set_clear(tb_app *app, tb_vec4 color)
{
    TB_ASSERT(app != NULL);
    app->clear = color;
    app->clear_chosen = true;
}

void tb_app_quit(tb_app *app, int status)
{
    TB_ASSERT(app != NULL);
    app->status = status;
    app->quitting = true;
    if (app->loop != NULL)
    {
        tb_game_loop_quit(app->loop);
    }
}

bool tb_app_set_look(tb_app *app, const char *name, tb_gui_appearance appearance)
{
    TB_ASSERT(app != NULL);
    TB_ASSERT(name != NULL);
    if (app->gui == NULL || tb_gui_find_look(app->gui, name) == NULL ||
        (size_t)appearance >= TB_GUI_APPEARANCE_COUNT)
    {
        return false;
    }
    /* The settings hold the choice, as a player's; the GUI follows them. */
    if (tb_setting_set_text(app->engine->user_interface.look, name) != TB_SETTING_OK ||
        tb_setting_set_choice(app->engine->user_interface.appearance, (size_t)appearance) !=
            TB_SETTING_OK)
    {
        return false;
    }
    tb_app_follow_look(app);
    return true;
}

tb_gui_appearance tb_app_toggle_appearance(tb_app *app)
{
    TB_ASSERT(app != NULL);
    if (app->gui == NULL)
    {
        return TB_GUI_APPEARANCE_LIGHT;
    }
    const tb_gui_look *const look = tb_gui_look_of(app->gui);
    const tb_gui_appearance next = tb_gui_appearance_of(app->gui) == TB_GUI_APPEARANCE_DARK
                                       ? TB_GUI_APPEARANCE_LIGHT
                                       : TB_GUI_APPEARANCE_DARK;

    (void)tb_app_set_look(app, look != NULL ? look->name : TB_GUI_DEFAULT_LOOK, next);
    return tb_gui_appearance_of(app->gui);
}
