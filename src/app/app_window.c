/* The application runner's window, and the profiles that name it: the
 * settings, with the profile's defaults; the window system and a window;
 * the VFS; a renderer; the fonts and a GUI in the profile's look, with the
 * system's clipboard; a job scheduler; the sound; and a game loop, each
 * opened with the public functions of its module, stepped, and closed.
 * Everything here that is a default is a field of the description: an
 * input, gamepads, a VFS, a clock, sound options and a scheduler of the
 * caller's are taken in place of the runner's own, and the frame's drawing
 * is a callback's, made of the steps below. */
#include "app_internal.h"

#include "badger/assert.h"
#include "badger/audio.h"
#include "badger/canvas.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/graphics_presets.h"
#include "badger/material.h"
#include "badger/message_box.h"
#include "badger/path.h"
#include "badger/rhi.h"
#include "badger/save.h"
#include "badger/shader_cache.h"
#include "badger/str.h"
#include "badger/ui.h"
#include "badger/vfs.h"

#include <stddef.h>
#include <stdint.h>

#define TB_APP_PATH_CAPACITY 4096
/* A macOS application bundle's resources, from its executable. */
#define TB_APP_BUNDLE_RESOURCES "../Resources"
/* Bytes of a setting written as text, and of a look's name. */
#define TB_APP_VALUE_CAPACITY 64
/* The field of view an application's camera begins with, in radians. */
#define TB_APP_FIELD_OF_VIEW 1.0f

/* ---------------------------------------------------------------------------
 * The profiles with a window.
 * ------------------------------------------------------------------------- */

/* A desktop tool: a window the player sizes, laid out in logical pixels
 * over the whole of it, as an editor is, and used with the mouse first. */
static const tb_app_profile tb_app_desktop = {
    .name = "desktop",
    .title = "Desktop application",
    .summary = "A GUI application for a desktop: a tool, an editor.",
    .version = 1,
    .front = TB_APP_FRONT_WINDOW,
    .driver = &tb_app_window_front,
    .host = TB_APP_HOST_DESKTOP,
    .window_mode = TB_WINDOW_MODE_WINDOWED,
    .window_width = 1280,
    .window_height = 800,
    .policy = TB_VIEWPORT_POLICY_LOGICAL,
    .orientations = TB_ORIENTATION_ANY,
    .input = TB_APP_INPUT_POINTER,
    .look = TB_GUI_DEFAULT_LOOK,
    .appearance = TB_GUI_APPEARANCE_DARK};

/* A game: the whole display without changing its mode, as shipped games
 * open; menus designed at 1080p that fill a display of any shape; walked
 * by a gamepad or the keys alone; dark, as games' menus are. */
static const tb_app_profile tb_app_game = {
    .name = "game",
    .title = "Game",
    .summary = "A video game, or a multi-media application heavy on the system.",
    .version = 1,
    .front = TB_APP_FRONT_WINDOW,
    .driver = &tb_app_window_front,
    .host = TB_APP_HOST_DESKTOP,
    .window_mode = TB_WINDOW_MODE_BORDERLESS,
    .window_width = 1280,
    .window_height = 720,
    .policy = TB_VIEWPORT_POLICY_INIT,
    .orientations = TB_ORIENTATION_ANY,
    .input = TB_APP_INPUT_FOCUS,
    .look = TB_GUI_DEFAULT_LOOK,
    .appearance = TB_GUI_APPEARANCE_DARK};

/* A page's canvas: a design the page's size is fitted to, shown more of
 * where the page is another shape, as a responsive page is. */
static const tb_app_profile tb_app_web = {.name = "web",
                                          .title = "Web application",
                                          .summary = "A GUI in a browser's page.",
                                          .version = 1,
                                          .front = TB_APP_FRONT_WINDOW,
                                          .driver = &tb_app_window_front,
                                          .host = TB_APP_HOST_BROWSER,
                                          .window_mode = TB_WINDOW_MODE_WINDOWED,
                                          .window_width = 1280,
                                          .window_height = 720,
                                          .policy = {.design_width = 1280u,
                                                     .design_height = 720u,
                                                     .aspect = TB_VIEWPORT_ASPECT_EXPAND,
                                                     .scale_mode = TB_VIEWPORT_SCALE_FRACTIONAL,
                                                     .render_mode = TB_VIEWPORT_RENDER_CANVAS,
                                                     .scale = 1.0f,
                                                     .bar_color = {0.0f, 0.0f, 0.0f, 1.0f}},
                                          .orientations = TB_ORIENTATION_ANY,
                                          .input = TB_APP_INPUT_POINTER,
                                          .look = TB_GUI_DEFAULT_LOOK,
                                          .appearance = TB_GUI_APPEARANCE_DARK};

/* A phone: the whole screen; designed in portrait, as most applications
 * for phones are, its width kept so that a taller phone shows more; and
 * held to portrait unless the application permits landscape too.
 *
 * Its design is in points, not in the screen's pixels: 390 by 844, a
 * phone's size as iOS counts it in points and Android in
 * density-independent pixels, which are 360 to 430 across. A control's size
 * in units is then its size under a finger, a label of 16 units is read as
 * one of 16 points is, and the screen's density, two or three pixels a
 * point, is the viewport's scale. A design of the screen's pixels would
 * draw every control a third of the size it is meant to be. */
static const tb_app_profile tb_app_mobile = {.name = "mobile",
                                             .title = "Mobile application",
                                             .summary = "A GUI on a phone or a tablet.",
                                             .version = 1,
                                             .front = TB_APP_FRONT_WINDOW,
                                             .driver = &tb_app_window_front,
                                             .host = TB_APP_HOST_MOBILE,
                                             .window_mode = TB_WINDOW_MODE_FULLSCREEN,
                                             .policy = {.design_width = 390u,
                                                        .design_height = 844u,
                                                        .aspect = TB_VIEWPORT_ASPECT_KEEP_WIDTH,
                                                        .scale_mode = TB_VIEWPORT_SCALE_FRACTIONAL,
                                                        .render_mode = TB_VIEWPORT_RENDER_CANVAS,
                                                        .scale = 1.0f,
                                                        .bar_color = {0.0f, 0.0f, 0.0f, 1.0f}},
                                             .orientations = TB_ORIENTATION_PORTRAIT,
                                             .input = TB_APP_INPUT_TOUCH,
                                             .look = TB_GUI_DEFAULT_LOOK,
                                             .appearance = TB_GUI_APPEARANCE_DARK};

const tb_app_profile *tb_app_profile_desktop(void)
{
    return &tb_app_desktop;
}

const tb_app_profile *tb_app_profile_game(void)
{
    return &tb_app_game;
}

const tb_app_profile *tb_app_profile_web(void)
{
    return &tb_app_web;
}

const tb_app_profile *tb_app_profile_mobile(void)
{
    return &tb_app_mobile;
}

const tb_app_front_functions *tb_app_front_window(void)
{
    return &tb_app_window_front;
}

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
    (void)tb_setting_parse(setting, TB_SETTING_LAYER_DEFAULT_FILE, text, tb_str_length(text), NULL);
}

static void tb_app_default_unsigned(tb_setting *setting, uint32_t value)
{
    char text[TB_APP_VALUE_CAPACITY] = {0};

    (void)tb_fmt_buffer(text, sizeof(text), "%u", (unsigned)value);
    tb_app_default(setting, text);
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

/* ---------------------------------------------------------------------------
 * A window: its settings.
 * ------------------------------------------------------------------------- */

/* The setting an argument names: `--renderer` and `--frames` are the short
 * names of two that every program is started with now and then. */
static const char *tb_app_argument_setting(const char *name)
{
    if (tb_str_equal(name, "renderer"))
    {
        return "graphics.renderer";
    }
    if (tb_str_equal(name, "frames"))
    {
        return "developer.frame_count";
    }
    return name;
}

/* Set one setting from an argument, `--NAME=VALUE`, at the command line's
 * layer. An argument of another shape, or that names no setting, is the
 * application's own and is left to it. False, with the failure reported,
 * for a value the setting refuses. */
static bool tb_app_apply_argument(tb_app *app, const char *argument)
{
    char name[TB_APP_VALUE_CAPACITY * 2] = {0};
    const size_t equals = tb_str_find_char(argument, 0, TB_STR_END, '=');
    const char *setting = NULL;
    tb_setting_result result = TB_SETTING_OK;
    tb_setting_error refused = TB_SETTING_ERROR_INIT;

    if (!tb_str_starts_with(argument, "--") || equals == TB_STR_NOT_FOUND || equals < 3 ||
        equals - 2 >= sizeof(name))
    {
        return true;
    }
    for (size_t index = 2; index < equals; index++)
    {
        name[index - 2] = argument[index];
    }
    setting = tb_app_argument_setting(name);
    if (tb_settings_find(app->settings, setting) == NULL)
    {
        return true;
    }
    result = tb_settings_set(app->settings, TB_SETTING_LAYER_COMMAND_LINE, setting,
                             argument + equals + 1, &refused);
    if (result != TB_SETTING_OK)
    {
        tb_app_fail(app, TB_APP_INVALID, argument, refused.message);
        return false;
    }
    return true;
}

/* The command line's settings, as a player gives them: `--renderer=vulkan`,
 * `--display.window_mode=windowed`. The first argument is the program. */
static bool tb_app_apply_arguments(tb_app *app)
{
    const tb_app_desc *const desc = app->desc;

    if (desc->no_arguments || desc->arguments == NULL)
    {
        return true;
    }
    for (int index = 1; index < desc->argument_count; index++)
    {
        if (desc->arguments[index] != NULL && !tb_app_apply_argument(app, desc->arguments[index]))
        {
            return false;
        }
    }
    return true;
}

/* The settings: the caller's, or the runner's own with the player's file,
 * kept in the user's configuration directory under the application's name;
 * then the command line's, and the description's. False when one was refused. */
static bool tb_app_open_settings(tb_app *app)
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
        tb_settings_player_file_path(desc->name, &app->allocator, &app->player_path) == TB_FS_OK)
    {
        (void)tb_settings_load_file(
            app->settings, TB_SETTING_LAYER_PLAYER_FILE,
            TB_LITERAL(tb_path_view){app->player_path, tb_str_length(app->player_path)}, NULL,
            NULL);
    }
    if (!tb_app_apply_arguments(app))
    {
        return false;
    }
    if (desc->renderer != NULL)
    {
        tb_setting_error refused = TB_SETTING_ERROR_INIT;
        if (tb_setting_parse(app->engine->graphics.renderer, TB_SETTING_LAYER_COMMAND_LINE,
                             desc->renderer, tb_str_length(desc->renderer),
                             &refused) != TB_SETTING_OK)
        {
            tb_app_fail(app, TB_APP_INVALID, desc->renderer, refused.message);
            return false;
        }
    }
    if (desc->frames > 0)
    {
        char frames[TB_APP_VALUE_CAPACITY] = {0};
        (void)tb_fmt_buffer(frames, sizeof(frames), "%llu", (unsigned long long)desc->frames);
        (void)tb_setting_parse(app->engine->developer.frame_count, TB_SETTING_LAYER_COMMAND_LINE,
                               frames, tb_str_length(frames), NULL);
    }
    app->settings_version = tb_settings_version(app->settings);
    return true;
}

/* Keep the player's choices, when the run changed any, and release what
 * the runner made. */
static void tb_app_close_settings(tb_app *app)
{
    if (app->owns_settings && app->player_path != NULL &&
        tb_settings_version(app->settings) != app->settings_version)
    {
        (void)tb_settings_save_file(
            app->settings,
            TB_LITERAL(tb_path_view){app->player_path, tb_str_length(app->player_path)});
    }
    tb_str_free(&app->allocator, app->player_path);
    app->player_path = NULL;
    if (app->owns_settings)
    {
        tb_settings_destroy(app->settings);
    }
    app->settings = NULL;
    app->engine = NULL;
}

/* ---------------------------------------------------------------------------
 * A window: where its resources are read from.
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
    return tb_path_join(style, TB_LITERAL(tb_path_view){executable, tb_str_length(executable)},
                        TB_LITERAL(tb_path_view){relative, tb_str_length(relative)}, joined,
                        sizeof(joined), &required) == TB_PATH_OK &&
           tb_path_normalize(style, TB_LITERAL(tb_path_view){joined, tb_str_length(joined)}, path,
                             TB_APP_PATH_CAPACITY, &required) == TB_PATH_OK;
}

/* Mounts what the program carries over what is beside it. False, said. */
static bool tb_app_mount_carried(tb_app *app, const tb_vfs_archive *archive)
{
    char problem[TB_APP_PATH_CAPACITY] = {0};
    if (tb_vfs_mount_carried(app->vfs, "", 0, archive, 1, problem, sizeof(problem)) != TB_VFS_OK)
    {
        tb_app_fail(app, TB_APP_INVALID, "the files the program carries", problem);
        return false;
    }
    return true;
}

/* The VFS: the caller's, or the runner's own, with what a build puts
 * beside the executable, or in a macOS bundle's Resources, at its root:
 * the shader libraries, and the application's data; and over it, the files
 * the program carries. And the user's shader cache, while shaders may be
 * compiled at run time. False, having said why, when what the program
 * carries cannot be read. */
static bool tb_app_open_files(tb_app *app)
{
    const tb_vfs_archive *const archive = app->desc->archive;
    char directory[TB_APP_PATH_CAPACITY] = {0};
    char bundled[TB_APP_PATH_CAPACITY] = {0};
    char cache[TB_APP_PATH_CAPACITY] = {0};
    tb_fs_info info = TB_ZERO;

    if (tb_setting_boolean(app->engine->shaders.runtime_compile) &&
        tb_shader_cache_default_directory(cache, sizeof(cache)))
    {
        (void)tb_shader_cache_open(cache, &app->shader_cache);
    }
    app->vfs = app->desc->vfs;
    if (app->vfs != NULL)
    {
        if (archive != NULL)
        {
            tb_app_fail(app, TB_APP_INVALID, "the application's files",
                        "give a VFS or an archive, not both: mount the archive on the VFS");
            return false;
        }
        return true;
    }
    app->vfs = tb_vfs_create(&app->allocator);
    app->owns_vfs = true;
    if (tb_app_beside(TB_APP_BUNDLE_RESOURCES, bundled) &&
        tb_fs_query(TB_LITERAL(tb_path_view){bundled, tb_str_length(bundled)}, &info) == TB_FS_OK &&
        info.kind == TB_FS_DIRECTORY)
    {
        (void)tb_vfs_mount_directory(app->vfs, "", 0, bundled, 0);
    }
    else if (tb_app_beside(".", directory))
    {
        (void)tb_vfs_mount_directory(app->vfs, "", 0, directory, 0);
    }
    return archive == NULL || tb_app_mount_carried(app, archive);
}

/* ---------------------------------------------------------------------------
 * A window: the look.
 * ------------------------------------------------------------------------- */

/* Draw the GUI by the look and the appearance the settings name: a
 * player's choice, an options menu's, or tb_app_set_look()'s. */
static void tb_app_follow_look(tb_app *app)
{
    (void)tb_gui_follow_look_settings(app->gui, app->engine);
}

/* The color behind everything: the application's, a color of its scene;
 * or the look's window, shown on the screen as the GUI's colors are. */
static tb_vec4 tb_app_clear_color(const tb_app *app)
{
    if (app->clear_chosen || app->gui == NULL)
    {
        return app->clear;
    }
    return tb_renderer_display_clear(app->renderer,
                                     tb_gui_theme(app->gui)->colors[TB_UI_COLOR_WINDOW]);
}

/* ---------------------------------------------------------------------------
 * A window: settings as they change.
 * ------------------------------------------------------------------------- */

/* The backend the renderer draws through. */
static tb_rhi_backend tb_app_backend(const tb_app *app)
{
    tb_rhi_device_info info = TB_ZERO;

    tb_rhi_device_info_of(tb_renderer_device(app->renderer), &info);
    return info.backend;
}

/* Switch the renderer to the backend `graphics.renderer` has come to name:
 * a player's choice in an options menu, a console's, or the application's
 * own. A backend that cannot be switched to is reported, the run goes on
 * with the one it has, and the setting says so again. */
static void tb_app_follow_renderer(tb_app *app)
{
    tb_setting *const setting = app->engine->graphics.renderer;
    const uint64_t version = tb_setting_version(setting);
    const tb_rhi_backend current = tb_app_backend(app);
    tb_rhi_device_options options = {.adapter = TB_RHI_ADAPTER_HIGH_PERFORMANCE};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    char what[TB_APP_VALUE_CAPACITY * 2] = {0};

    if (app->desc->no_renderer_switch || version == app->renderer_version)
    {
        return;
    }
    app->renderer_version = version;
    tb_engine_settings_device_options(app->engine, &options);
    if (options.backend == TB_RHI_BACKEND_AUTOMATIC || options.backend == current)
    {
        return;
    }
    if (tb_renderer_switch_device(app->renderer, &options, app->vfs, &error) == TB_RHI_OK)
    {
        return;
    }
    (void)tb_fmt_buffer(what, sizeof(what), "the renderer stays on %s, not switched to %s",
                        tb_rhi_backend_name(current), tb_rhi_backend_name(options.backend));
    tb_app_note(app, TB_APP_SWITCH_REFUSED, what, error.message);
    (void)tb_setting_set_choice(setting, (size_t)current);
    app->renderer_version = tb_setting_version(setting);
}

/* What the renderer takes from the settings as they change: its backend,
 * the display policy, turned to the frame where the application permits
 * it, vertical sync, and the quality. The loop applies the window's. */
static void tb_app_apply_settings(tb_app *app)
{
    const tb_engine_settings *const engine = app->engine;
    const uint64_t vsync = tb_setting_version(engine->display.vsync);
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    tb_viewport_policy policy = TB_VIEWPORT_POLICY_INIT;
    tb_renderer_hdr_output hdr = {0};
    uint32_t width = 0;
    uint32_t height = 0;

    tb_app_follow_renderer(app);
    if (vsync != app->vsync_version)
    {
        tb_renderer_set_vsync(app->renderer, tb_setting_choice(engine->display.vsync) != 0);
        app->vsync_version = vsync;
    }
    tb_renderer_set_anisotropy(app->renderer, tb_engine_settings_anisotropy(engine));
    tb_renderer_quality_from_settings(engine, &quality);
    tb_renderer_set_quality(app->renderer, &quality);
    tb_renderer_set_latency(app->renderer, tb_renderer_latency_from_settings(engine));
    tb_renderer_hdr_output_from_settings(engine, &hdr);
    tb_renderer_set_hdr_output(app->renderer, &hdr);
    tb_renderer_set_frame_generation(app->renderer,
                                     tb_renderer_frame_generation_from_settings(engine));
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

/* ---------------------------------------------------------------------------
 * A window: the frame's drawing, a step at a time.
 * ------------------------------------------------------------------------- */

/* The device was lost: recover it, or end the run. */
/* coverage-off: no device a test draws with is lost */
static void tb_app_recover(tb_app *app)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    if (tb_renderer_recover_device(app->renderer, &error) == TB_RHI_OK)
    {
        return;
    }
    tb_app_fail(app, TB_APP_DEVICE_LOST, "the graphics device was lost", error.message);
}
/* coverage-on */

bool tb_app_begin_frame(tb_app *app)
{
    TB_ASSERT(app != NULL);
    TB_ASSERT_MSG(app->renderer != NULL, "an application with a window");
    TB_ASSERT_MSG(!app->in_frame, "a frame is begun once before it is ended");
    if (app->loop != NULL && tb_game_loop_paused(app->loop))
    {
        tb_renderer_hold_frame_generation(app->renderer);
    }
    if (!tb_renderer_begin_frame(app->renderer, &app->camera, tb_app_clear_color(app)))
    {
        /* coverage-off: a window that shows nothing, or a device that was lost */
        if (tb_rhi_wait(tb_renderer_device(app->renderer), 0) == TB_RHI_DEVICE_LOST)
        {
            tb_app_recover(app);
        }
        return false;
        /* coverage-on */
    }
    app->in_frame = true;
    return true;
}

void tb_app_draw_scene(tb_app *app, const tb_game_time *time)
{
    TB_ASSERT(app != NULL);
    TB_ASSERT(time != NULL);
    TB_ASSERT_MSG(app->in_frame, "a scene is drawn in a frame begun");
    const tb_app_callbacks *const callbacks = &app->desc->callbacks;

    if (callbacks->draw != NULL)
    {
        callbacks->draw(app, time, callbacks->user);
    }
}

void tb_app_draw_gui(tb_app *app)
{
    TB_ASSERT(app != NULL);
    TB_ASSERT_MSG(app->in_frame, "a GUI is drawn in a frame begun");
    if (app->gui != NULL)
    {
        tb_gui_draw(app->gui, app->renderer);
        tb_window_set_cursor(app->window, tb_gui_cursor(app->gui));
    }
    tb_app_ride_draw(app);
}

void tb_app_end_frame(tb_app *app)
{
    TB_ASSERT(app != NULL);
    TB_ASSERT_MSG(app->in_frame, "a frame is ended once it is begun");
    app->in_frame = false;
    /* coverage-off: no device a test draws with is lost */
    if (tb_renderer_end_frame(app->renderer) == TB_RHI_DEVICE_LOST)
    {
        tb_app_recover(app);
    }
    /* coverage-on */
}

void tb_app_draw_frame(tb_app *app, const tb_game_time *time)
{
    TB_ASSERT(app != NULL);
    TB_ASSERT(time != NULL);
    if (!tb_app_begin_frame(app))
    {
        return;
    }
    tb_app_draw_scene(app, time);
    tb_app_draw_gui(app);
    tb_app_end_frame(app);
}

/* ---------------------------------------------------------------------------
 * A window: frames and events.
 * ------------------------------------------------------------------------- */

static void tb_app_on_begin(void *context)
{
    const tb_app *const app = (const tb_app *)context;

    tb_renderer_wait_for_input(app->renderer);
}

static void tb_app_on_tick(void *context, const tb_game_time *time)
{
    tb_app *const app = (tb_app *)context;

    if (app->desc->callbacks.tick != NULL)
    {
        app->desc->callbacks.tick(app, time, app->desc->callbacks.user);
    }
}

/* The sound's part of a frame: held while the loop is paused, and updated. */
static void tb_app_update_audio(tb_app *app, const tb_game_time *time)
{
    if (app->audio == NULL)
    {
        return;
    }
    if (time->paused != app->audio_paused)
    {
        tb_audio_set_paused(app->audio, time->paused);
        app->audio_paused = time->paused;
    }
    tb_audio_update(app->audio, time->frame_seconds);
}

static void tb_app_on_frame(void *context, const tb_game_time *time)
{
    tb_app *const app = (tb_app *)context;
    const tb_app_callbacks *const callbacks = &app->desc->callbacks;

    /* A frame the window system asks for while it holds the thread comes
     * from no step: what was posted is run here too. */
    tb_app_run_posted(app);
    tb_app_apply_settings(app);
    tb_app_ride_frame(app, time);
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
    tb_app_update_audio(app, time);
    if (callbacks->render == NULL)
    {
        tb_app_draw_frame(app, time);
        return;
    }
    callbacks->render(app, time, callbacks->user);
    /* A replacement that began a frame and did not end it has it ended:
     * a frame left open would stop the next. */
    if (app->in_frame)
    {
        tb_app_end_frame(app);
    }
}

static bool tb_app_on_event(void *context, const tb_window_event *event)
{
    tb_app *const app = (tb_app *)context;
    const tb_app_callbacks *const callbacks = &app->desc->callbacks;

    if (app->audio != NULL &&
        (event->type == TB_WINDOW_EVENT_FOCUS_GAINED || event->type == TB_WINDOW_EVENT_FOCUS_LOST))
    {
        tb_audio_set_focused(app->audio, event->type == TB_WINDOW_EVENT_FOCUS_GAINED);
    }
    /* What is attached comes before the GUI and the application, and what
     * it takes neither sees. */
    if (tb_app_ride_event(app, event))
    {
        return true;
    }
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
    tb_app *const app = (tb_app *)context;
    const tb_app_callbacks *const callbacks = &app->desc->callbacks;

    (void)reason;
    return callbacks->closing == NULL || callbacks->closing(app, callbacks->user);
}

static void tb_app_on_gamepad(void *context, const tb_game_gamepad_event *event)
{
    tb_app *const app = (tb_app *)context;
    const tb_app_callbacks *const callbacks = &app->desc->callbacks;

    if (callbacks->gamepad != NULL)
    {
        callbacks->gamepad(app, event, callbacks->user);
    }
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
        tb_app_fail(app, TB_APP_NO_WINDOW, "no window", error.message);
        return false;
    }
    tb_engine_settings_window_options(app->engine, app->desc->name, &options);
    /* coverage-off: only a system out of resources refuses a window */
    if (tb_window_create(app->system, &options, &app->window, &error) != TB_WINDOW_OK)
    {
        tb_app_fail(app, TB_APP_NO_WINDOW, "the window could not be made", error.message);
        return false;
    }
    /* coverage-on */
    return true;
}

/* Begin with a picture the GPU can hold a rate with, until the player chooses. */
static void tb_app_begin_preset(const tb_app *app)
{
    tb_rhi_device_info info = TB_ZERO;
    tb_window_state state = TB_ZERO;
    tb_display display = TB_ZERO;
    size_t preset = TB_GRAPHICS_PRESET_COUNT;

    if (!app->desc->device_preset)
    {
        return;
    }
    tb_rhi_device_info_of(tb_renderer_device(app->renderer), &info);
    preset = tb_graphics_preset_for_device(&info);
    if (preset == TB_GRAPHICS_PRESET_COUNT)
    {
        return;
    }
    /* coverage-off: no test opens a window on a device that begins with one */
    tb_window_state_of(app->window, &state);
    if (state.display < tb_window_system_display_count(app->system))
    {
        tb_window_system_display(app->system, state.display, &display);
    }
    tb_graphics_preset_begin(&tb_graphics_presets(NULL)[preset], app->engine, &info,
                             display.refresh_millihertz);
    /* coverage-on */
}

static bool tb_app_open_renderer(tb_app *app)
{
    tb_renderer_options options = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    if (!tb_app_open_files(app))
    {
        return false;
    }
    options.window = app->window;
    options.device.adapter = TB_RHI_ADAPTER_HIGH_PERFORMANCE;
    options.vsync = tb_setting_choice(app->engine->display.vsync) != 0;
    options.anisotropy = tb_engine_settings_anisotropy(app->engine);
    options.shader_vfs = app->vfs;
    options.shader_cache = app->shader_cache;
    options.shader_library_only = !tb_setting_boolean(app->engine->shaders.runtime_compile);
    tb_engine_settings_device_options(app->engine, &options.device);
    if (tb_renderer_create(&options, &app->renderer, &error) != TB_RHI_OK)
    {
        tb_app_fail(app, TB_APP_NO_RENDERER, "no renderer", error.message);
        return false;
    }
    /* What `graphics.upscaler` names, where the machine has it. */
    (void)tb_renderer_add_upscaler(app->renderer, tb_upscaler_dlss());
    (void)tb_renderer_add_upscaler(app->renderer, tb_upscaler_metalfx());
    (void)tb_renderer_add_latency_reducer(app->renderer, tb_latency_reflex());
    (void)tb_renderer_add_frame_generator(app->renderer, tb_frame_generator_dlss());
    tb_app_begin_preset(app);
    app->vsync_version = tb_setting_version(app->engine->display.vsync);
    app->renderer_version = tb_setting_version(app->engine->graphics.renderer);
    return true;
}

/* The GUI, in the engine's fonts and the profile's look, with the system's
 * clipboard. A build of the engine that carries no fonts has no GUI: the
 * application draws its own. */
static void tb_app_open_gui(tb_app *app)
{
    tb_ui_theme palette = tb_ui_theme_dark();

    app->catalog = tb_font_catalog_create(&app->allocator);
    if (!tb_ui_fonts_open(app->catalog, NULL, &app->fonts))
    {
        return;
    }
    tb_ui_theme_set_fonts(&palette, &app->fonts);
    app->gui =
        tb_gui_create(TB_TEMPORARY(tb_gui_options, .theme = &palette, .catalog = app->catalog));
    if (!app->desc->no_clipboard)
    {
        tb_gui_use_system_clipboard(app->gui, app->system);
    }
    tb_app_follow_look(app);
}

/* The sound: the default device, at the settings' volumes, its music fed
 * by the runner's scheduler and its files read through the runner's VFS;
 * or as the description's options say. On the null renderer it is opened
 * offline, whatever the options say, so that a test is never heard. */
static bool tb_app_open_audio(tb_app *app)
{
    tb_audio_options options = TB_ZERO;
    tb_audio_report report = TB_ZERO;

    if (app->desc->no_audio)
    {
        return true;
    }
    if (app->desc->audio != NULL)
    {
        options = *app->desc->audio;
    }
    else
    {
        options.settings = app->engine;
        options.jobs = tb_app_make_jobs(app);
        options.vfs = app->vfs;
    }
    if (tb_app_backend(app) == TB_RHI_BACKEND_NULL)
    {
        options.offline = true;
        options.require_device = false;
    }
    if (tb_audio_open(&options, &app->audio, &report) != TB_AUDIO_OK)
    {
        tb_app_fail(app, TB_APP_NO_SOUND, "no sound", report.message);
        return false;
    }
    return true;
}

/* The game's saved games, when the description asks for them: its own,
 * under its name, where the options name no place, and written in the
 * background on the runner's scheduler where they name none. */
static bool tb_app_open_saves(tb_app *app)
{
    tb_save_games_options options = TB_ZERO;
    tb_save_result result = TB_SAVE_OK;

    if (app->desc->saves == NULL)
    {
        return true;
    }
    options = *app->desc->saves;
    if (options.store.directory == NULL && options.store.application == NULL)
    {
        options.store.application = app->desc->name;
    }
    if (options.jobs == NULL)
    {
        options.jobs = tb_app_make_jobs(app);
    }
    result = tb_save_games_open(&options, &app->saves);
    if (result != TB_SAVE_OK)
    {
        tb_app_fail(app, TB_APP_NO_SAVES, "no saved games", tb_save_result_name(result));
        return false;
    }
    return true;
}

/* Stop the loop, when the application quits or the run fails. */
static void tb_app_quit_window(tb_app *app)
{
    if (app->loop != NULL)
    {
        tb_game_loop_quit(app->loop);
    }
}

/* End the window system's wait, from any thread. */
static void tb_app_wake_window(tb_app *app)
{
    if (app->system != NULL)
    {
        tb_window_system_wake(app->system);
    }
}

static void tb_app_open_loop(tb_app *app)
{
    const tb_app_desc *const desc = app->desc;

    app->loop = tb_game_loop_create(TB_TEMPORARY(
        tb_game_loop_options, .system = app->system, .window = app->window, .settings = app->engine,
        .callbacks = {.begin = tb_app_on_begin,
                      .tick = tb_app_on_tick,
                      .frame = tb_app_on_frame,
                      .event = tb_app_on_event,
                      .confirm_quit = tb_app_on_confirm_quit,
                      .gamepad = tb_app_on_gamepad,
                      .context = app},
        .clock = desc->clock, .input = desc->input, .disable_input = desc->no_input,
        .gamepads = desc->gamepads, .disable_gamepads = desc->no_gamepads,
        .tick_rate = desc->tick_rate, .max_frame_seconds = desc->max_frame_seconds,
        .disable_pacing = desc->no_pacing, .prompt_events = desc->prompt_events));
    app->input = tb_game_loop_input(app->loop);
    app->gamepads = tb_game_loop_gamepads(app->loop);
    /* A gamepad walks the GUI by the first player's `ui` actions. */
    if (app->gui != NULL && app->input != NULL && tb_input_player_count(app->input) > 0)
    {
        tb_gui_use_input(
            app->gui, TB_TEMPORARY(tb_gui_input_desc, .player = tb_input_player_at(app->input, 0)));
    }
}

static bool tb_app_open_front(tb_app *app)
{
    app->camera = tb_camera_perspective(TB_APP_FIELD_OF_VIEW);
    if (!tb_app_open_settings(app) || !tb_app_open_window(app) || !tb_app_open_renderer(app))
    {
        return false;
    }
    tb_app_open_gui(app);
    /* A window's scheduler is started with it: its sound's music is fed
     * from a worker. */
    (void)tb_app_make_jobs(app);
    if (!tb_app_open_audio(app) || !tb_app_open_saves(app))
    {
        return false;
    }
    tb_app_open_loop(app);
    return true;
}

/* One frame. A request to stop is a request to close the window, as its
 * player's is: the application's `closing` answers it. */
static bool tb_app_step_window(tb_app *app)
{
    if (tb_app_stop_requested(app))
    {
        tb_game_loop_inject(app->loop,
                            TB_TEMPORARY(tb_window_event, .type = TB_WINDOW_EVENT_CLOSE_REQUESTED));
    }
    return tb_game_loop_step(app->loop);
}

static void tb_app_close_front(tb_app *app)
{
    if (app->renderer != NULL)
    {
        (void)tb_rhi_wait_idle(tb_renderer_device(app->renderer));
    }
    /* The sound lets go of the scheduler before the scheduler goes, and
     * what its jobs posted is run while the window and the GUI still are. */
    tb_audio_close(app->audio);
    app->audio = NULL;
    /* The saves finish the writes under way, on the scheduler too. */
    tb_save_games_close(app->saves);
    app->saves = NULL;
    tb_app_finish_work(app);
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
    if (app->owns_vfs)
    {
        tb_vfs_destroy(app->vfs);
    }
    tb_shader_cache_close(app->shader_cache);
    tb_window_destroy(app->window);
    tb_window_system_close(app->system);
    app->loop = NULL;
    app->input = NULL;
    app->gamepads = NULL;
    app->gui = NULL;
    app->catalog = NULL;
    app->renderer = NULL;
    app->vfs = NULL;
    app->shader_cache = NULL;
    app->window = NULL;
    app->system = NULL;
    tb_app_close_settings(app);
}

const tb_app_front_functions tb_app_window_front = {.front = TB_APP_FRONT_WINDOW,
                                                    .open_front = tb_app_open_front,
                                                    .step = tb_app_step_window,
                                                    .close_front = tb_app_close_front,
                                                    .quit = tb_app_quit_window,
                                                    .wake = tb_app_wake_window,
                                                    .tell = tb_message_box_tell_failure};

/* ---------------------------------------------------------------------------
 * The look, as an application sets it.
 * ------------------------------------------------------------------------- */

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
