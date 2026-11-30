/* The host: the window, the renderer, the shell and the director, run by
 * the game loop. Each frame reads the host's input, applies the settings,
 * moves the director on, keeps the shell's screen in step with it, then
 * draws the scene or the home screen, the shell, and the fade over all. */
#include "demo_host.h"

#include "demo_context.h"
#include "demo_director.h"
#include "demo_input.h"
#include "demo_shell.h"

#include "badger/bitmap.h"
#include "badger/canvas.h"
#include "badger/cli.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/game_loop.h"
#include "badger/material.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/renderer.h"
#include "badger/shader_cache.h"
#include "badger/skinning.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/vfs.h"
#include "badger/viewport.h"
#include "badger/window.h"

#include <stdlib.h>
#include <string.h>

#define DEMO_TITLE "badger-demo"

/* Bytes of a directory the host finds its files in. */
#define DEMO_PATH_CAPACITY 4096

/* The host's files beside its executable: its content, and each demo's
 * files under it, in Demos/<name>. */
#define DEMO_CONTENT_DIRECTORY "Demo"
#define DEMO_FILES_DIRECTORY "Demos"

/* The most displays the options name. */
#define DEMO_MOST_DISPLAYS 16

/* The most actions of a test's script, and the bytes of one of its words. */
#define DEMO_MOST_NAVIGATION 512
#define DEMO_WORD_CAPACITY 32

/* The canvas layer of the fade and of the load's progress: over everything. */
#define DEMO_FADE_LAYER 100000

/* The load's progress bar: its height and margin, in units of the design. */
#define DEMO_PROGRESS_HEIGHT 6.0f
#define DEMO_PROGRESS_MARGIN 96.0f

/* The longest a fade may be, in seconds. */
#define DEMO_MOST_FADE_SECONDS 5.0

/* Behind the home screen. */
static const tb_vec4 demo_home_clear = {0.05f, 0.05f, 0.07f, 1.0f};

/* The progress bar's track and fill. */
static const tb_vec4 demo_progress_track = {1.0f, 1.0f, 1.0f, 0.12f};
static const tb_vec4 demo_progress_fill = {0.95f, 0.75f, 0.30f, 0.9f};

static const char *const demo_easing_choices[DEMO_EASING_COUNT] = {"linear", "smooth", "cubic"};

/* Nanoseconds a second, for the fixed clock. */
#define DEMO_NANOSECONDS 1000000000.0

/* A clock that moves a tick each frame, for captures that must be the same
 * on every run. */
typedef struct demo_fixed_clock
{
    uint64_t now;  /* nanoseconds */
    uint64_t step; /* a tick's */
} demo_fixed_clock;

typedef struct demo_host
{
    const demo_host_options *options;
    const tb_engine_settings *engine;
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_shader_cache *shader_cache;
    tb_vfs *shader_files; /* Beside the executable: Shaders/<backend>.tbsl. */
    tb_vfs *content;
    tb_font_catalog *catalog;
    tb_theme *theme;
    tb_display displays[DEMO_MOST_DISPLAYS];
    size_t display_count;
    tb_gamepad_system *gamepads; /* The loop's; NULL without them. */
    demo_input input;
    char files_directory[DEMO_PATH_CAPACITY];
    demo_context *context;
    demo_director *director;
    demo_shell *shell;
    tb_game_loop *loop;
    tb_rhi_backend backend;    /* The renderer's, when last looked at. */
    uint64_t settings_version; /* Of the registry, when last looked at. */
    uint64_t vsync_version;
    uint64_t fade_version;
    demo_phase phase;  /* The director's, when last looked at. */
    bool failure_said; /* The director's failure was said. */
    const demo_entry *start;
    demo_input_action navigation[DEMO_MOST_NAVIGATION];
    size_t navigation_count;
    size_t navigation_next;
    demo_fixed_clock fixed_clock;
    int status;
} demo_host;

void demo_host_add_settings(tb_settings *settings, demo_host_settings *host)
{
    tb_settings_add_family(settings,
                           &(tb_settings_family){.name = "demo",
                                                 .title = "Demo host",
                                                 .description = "How badger-demo moves between "
                                                                "its home screen and the demos.",
                                                 .for_players = true});
    host->fade_seconds = tb_settings_add(
        settings, &(tb_setting_definition){.name = "demo.fade_seconds",
                                           .description = "How long the fades to black and back "
                                                          "take, in seconds; 0 cuts.",
                                           .type = TB_SETTING_NUMBER,
                                           .number = {0.35, 0.0, DEMO_MOST_FADE_SECONDS}});
    host->fade_easing = tb_settings_add(
        settings, &(tb_setting_definition){
                      .name = "demo.fade_easing",
                      .description = "How a fade moves: evenly, or slower at "
                                     "its ends.",
                      .type = TB_SETTING_CHOICE,
                      .choice = {demo_easing_choices, DEMO_EASING_COUNT, DEMO_EASING_SMOOTH}});
}

/* ---------------------------------------------------------------------------
 * Pausing, returning, and exiting.
 * ------------------------------------------------------------------------- */

static void demo_host_pause(demo_host *host)
{
    if (demo_director_phase(host->director) != DEMO_PHASE_PLAYING ||
        demo_director_paused(host->director))
    {
        return;
    }
    demo_director_set_paused(host->director, true);
    (void)tb_window_set_relative_mouse(host->window, false, NULL);
    demo_shell_show(host->shell, DEMO_SCREEN_PAUSE);
}

static void demo_host_on_play(void *user, const demo_entry *entry)
{
    demo_host *const host = user;

    (void)demo_director_open(host->director, entry);
}

static void demo_host_on_resume(void *user)
{
    demo_host *const host = user;

    demo_director_set_paused(host->director, false);
    demo_shell_show(host->shell, DEMO_SCREEN_NONE);
}

static void demo_host_on_return_home(void *user)
{
    demo_host *const host = user;

    demo_shell_show(host->shell, DEMO_SCREEN_NONE);
    (void)demo_director_return_home(host->director);
}

static void demo_host_on_exit(void *user)
{
    demo_host *const host = user;

    demo_shell_show(host->shell, DEMO_SCREEN_NONE);
    (void)demo_director_exit(host->director);
}

/* Closing the window asks first, over the pause menu when a scene plays;
 * a developer build's `developer.quit_without_asking` exits at once. */
static void demo_host_close_requested(demo_host *host)
{
    if (tb_setting_boolean(host->engine->developer.quit_without_asking))
    {
        demo_host_on_exit(host);
        return;
    }
    demo_host_pause(host);
    demo_shell_ask_exit(host->shell);
}

/* ---------------------------------------------------------------------------
 * Input.
 * ------------------------------------------------------------------------- */

static void demo_host_act(demo_host *host, const demo_input_action *action)
{
    const demo_screen screen = demo_shell_screen(host->shell);

    if (!demo_director_settled(host->director))
    {
        return;
    }
    if (action->action == DEMO_ACTION_MENU)
    {
        if (screen == DEMO_SCREEN_NONE)
        {
            demo_host_pause(host);
        }
        else if (screen == DEMO_SCREEN_PAUSE)
        {
            demo_host_on_resume(host);
        }
        return;
    }
    if (action->action == DEMO_ACTION_NAVIGATE)
    {
        demo_shell_navigate(host->shell, action->nav);
    }
}

/* What the player asked of the host this frame: a gamepad's menu, and a
 * test's next action once nothing fades. The GUI navigates by the loop's
 * `ui` actions itself. */
static void demo_host_read_input(demo_host *host)
{
    if (demo_input_take_menu(&host->input))
    {
        const demo_input_action menu = {DEMO_ACTION_MENU, TB_GUI_NAV_NONE};
        demo_host_act(host, &menu);
    }
    if (host->navigation_next < host->navigation_count && demo_director_settled(host->director))
    {
        const demo_input_action action = host->navigation[host->navigation_next];
        host->navigation_next++;
        demo_host_act(host, &action);
    }
}

static bool demo_host_is_input(tb_window_event_type type)
{
    return type == TB_WINDOW_EVENT_KEY_DOWN || type == TB_WINDOW_EVENT_KEY_UP ||
           type == TB_WINDOW_EVENT_TEXT_INPUT || type == TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN ||
           type == TB_WINDOW_EVENT_MOUSE_BUTTON_UP || type == TB_WINDOW_EVENT_MOUSE_WHEEL ||
           type == TB_WINDOW_EVENT_MOUSE_MOVED || type == TB_WINDOW_EVENT_MOUSE_RELATIVE_MOTION;
}

static bool demo_host_event(void *user, const tb_window_event *event)
{
    demo_host *const host = user;
    const tb_window_event_type type = event->type;

    if (type == TB_WINDOW_EVENT_CLOSE_REQUESTED)
    {
        demo_host_close_requested(host);
        return true;
    }
    if (type == TB_WINDOW_EVENT_FOCUS_LOST &&
        tb_setting_boolean(host->engine->gameplay.pause_when_unfocused))
    {
        demo_host_pause(host);
    }
    if (!demo_director_settled(host->director))
    {
        /* Nothing is chosen while a fade covers the screen. */
        return demo_host_is_input(type);
    }
    if (demo_shell_screen(host->shell) == DEMO_SCREEN_NONE)
    {
        if (demo_input_is_menu_event(event))
        {
            demo_host_pause(host);
            return true;
        }
        return demo_director_event(host->director, event);
    }
    return demo_shell_event(host->shell, event);
}

/* ---------------------------------------------------------------------------
 * Frames.
 * ------------------------------------------------------------------------- */

static void demo_host_tick(void *user, const tb_game_time *time)
{
    demo_host *const host = user;

    demo_director_tick(host->director, time->tick_seconds);
}

/* Each fade's length: the setting's, or none for a scene run by itself. */
static double demo_host_fade_seconds(const demo_host *host)
{
    if (host->options->direct)
    {
        return 0.0;
    }
    return tb_setting_number(host->options->host->fade_seconds);
}

/* Settings the renderer takes as they change, and the scene is told of;
 * the game loop applies the window's. */
static void demo_host_apply_settings(demo_host *host)
{
    const tb_engine_settings *const engine = host->engine;
    const uint64_t vsync = tb_setting_version(engine->display.vsync);
    const uint64_t version = tb_settings_version(host->options->settings);
    const uint64_t fade = tb_setting_version(host->options->host->fade_seconds) +
                          tb_setting_version(host->options->host->fade_easing);
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    tb_viewport_policy policy = TB_VIEWPORT_POLICY_INIT;
    tb_rhi_device_info info = {0};
    uint32_t changes = 0;

    if (vsync != host->vsync_version)
    {
        tb_renderer_set_vsync(host->renderer, tb_setting_choice(engine->display.vsync) != 0);
        host->vsync_version = vsync;
    }
    if (fade != host->fade_version)
    {
        demo_director_set_fade(host->director, demo_host_fade_seconds(host),
                               (demo_easing)tb_setting_choice(host->options->host->fade_easing));
        host->fade_version = fade;
    }
    tb_renderer_set_anisotropy(host->renderer, tb_engine_settings_anisotropy(engine));
    tb_renderer_quality_from_settings(engine, &quality);
    tb_renderer_set_quality(host->renderer, &quality);
    tb_viewport_policy_from_settings(engine, &policy);
    if (demo_director_scene_shown(host->director) && demo_context_whole_window(host->context))
    {
        /* A tool's scene: logical pixels over the whole window. */
        policy.design_width = 0;
        policy.design_height = 0;
    }
    tb_renderer_set_viewport_policy(host->renderer, &policy,
                                    tb_viewport_aspect_ratio_from_settings(engine));
    if (version != host->settings_version)
    {
        changes |= DEMO_CHANGE_SETTINGS;
        host->settings_version = version;
    }
    tb_rhi_device_info_of(tb_renderer_device(host->renderer), &info);
    if (info.backend != host->backend)
    {
        changes |= DEMO_CHANGE_RENDERER;
        host->backend = info.backend;
    }
    if (changes != 0)
    {
        demo_director_settings_changed(host->director, changes);
    }
}

/* A scene run by itself ended, or was never shown: exit, failing if it
 * was not. */
static void demo_host_end_direct(demo_host *host)
{
    const char *const failure = demo_director_failure(host->director);

    if (failure[0] != '\0')
    {
        (void)tb_fmt_print_error("badger-demo: %s\n", failure);
        host->status = EXIT_FAILURE;
    }
    tb_game_loop_quit(host->loop);
}

/* Keep the shell's screen in step with the director, whatever phases a
 * long frame passed through: home while the home screen is settled or
 * fading in, nothing while a fade or a load covers the screen or a scene
 * plays unpaused; and say why a scene was not shown, once. */
static void demo_host_follow_director(demo_host *host)
{
    const demo_phase phase = demo_director_phase(host->director);
    const demo_screen screen = demo_shell_screen(host->shell);
    const bool covered = phase == DEMO_PHASE_TO_SCENE || phase == DEMO_PHASE_LOADING ||
                         phase == DEMO_PHASE_TO_EXIT || phase == DEMO_PHASE_TO_HOME;
    const bool home = phase == DEMO_PHASE_HOME || phase == DEMO_PHASE_HOME_IN;
    const bool playing =
        demo_director_scene_shown(host->director) && !demo_director_paused(host->director);

    if (phase == DEMO_PHASE_EXITED)
    {
        tb_game_loop_quit(host->loop);
    }
    if (host->options->direct && host->start == NULL && home)
    {
        demo_host_end_direct(host);
        return;
    }
    if ((covered || playing) && screen != DEMO_SCREEN_NONE)
    {
        demo_shell_show(host->shell, DEMO_SCREEN_NONE);
    }
    if (home && screen == DEMO_SCREEN_NONE)
    {
        demo_shell_show(host->shell, DEMO_SCREEN_HOME);
    }
    if (phase == host->phase)
    {
        return;
    }
    host->phase = phase;
    if (host->options->trace)
    {
        (void)tb_fmt_print("badger-demo: phase %s\n", demo_phase_name(phase));
    }
    const char *const failure = demo_director_failure(host->director);
    if (home && failure[0] != '\0' && !host->failure_said)
    {
        demo_shell_say(host->shell, "The demo did not start", failure);
        host->failure_said = true;
    }
    if (!home)
    {
        host->failure_said = false;
    }
}

/* The fade over everything, across the whole frame, bars included; and
 * the load's progress over the black. */
static void demo_host_draw_fade(demo_host *host)
{
    const double darkness = demo_director_darkness(host->director);
    const tb_canvas_view pixels = tb_canvas_view_pixels();
    uint32_t width = 0;
    uint32_t height = 0;

    tb_renderer_size(host->renderer, &width, &height);
    tb_canvas_set_view(host->renderer, &pixels);
    tb_canvas_set_layer(host->renderer, DEMO_FADE_LAYER);
    if (darkness > 0.0)
    {
        tb_canvas_fill_rect(host->renderer,
                            (tb_canvas_rect){0.0f, 0.0f, (float)width, (float)height},
                            (tb_vec4){0.0f, 0.0f, 0.0f, (float)darkness});
    }
    if (demo_director_phase(host->director) != DEMO_PHASE_LOADING)
    {
        return;
    }
    const tb_viewport viewport = tb_renderer_viewport(host->renderer);
    const tb_canvas_view design = tb_canvas_view_viewport(&viewport);
    const float across = viewport.size.x - DEMO_PROGRESS_MARGIN * 2.0f;
    const float down = viewport.size.y - DEMO_PROGRESS_MARGIN;
    tb_canvas_set_view(host->renderer, &design);
    tb_canvas_set_layer(host->renderer, DEMO_FADE_LAYER + 1);
    tb_canvas_fill_rect(host->renderer,
                        (tb_canvas_rect){DEMO_PROGRESS_MARGIN, down, across, DEMO_PROGRESS_HEIGHT},
                        demo_progress_track);
    tb_canvas_fill_rect(host->renderer,
                        (tb_canvas_rect){DEMO_PROGRESS_MARGIN, down,
                                         across * demo_director_progress(host->director),
                                         DEMO_PROGRESS_HEIGHT},
                        demo_progress_fill);
}

static void demo_host_recover(demo_host *host)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    if (tb_renderer_recover_device(host->renderer, &error) == TB_RHI_OK)
    {
        (void)tb_fmt_print("badger-demo: recovered the graphics device\n");
        return;
    }
    (void)tb_fmt_print_error("badger-demo: the graphics device was lost: %s\n", error.message);
    host->status = EXIT_FAILURE;
    tb_game_loop_quit(host->loop);
}

static void demo_host_draw(demo_host *host, const demo_frame *frame)
{
    const bool scene = demo_director_scene_shown(host->director);
    const tb_vec4 clear = scene ? demo_context_clear(host->context) : demo_home_clear;
    const tb_camera *const camera = demo_context_camera(host->context);

    if (!tb_renderer_begin_frame(host->renderer, camera, clear))
    {
        if (tb_rhi_wait(tb_renderer_device(host->renderer), 0) == TB_RHI_DEVICE_LOST)
        {
            demo_host_recover(host);
        }
        return;
    }
    demo_director_draw(host->director, frame);
    demo_shell_draw(host->shell, host->renderer);
    demo_host_draw_fade(host);
    if (tb_renderer_end_frame(host->renderer) == TB_RHI_DEVICE_LOST)
    {
        demo_host_recover(host);
    }
}

/* The mixer follows the settings, and the fade: a scene's sound fades with
 * its picture. */
static void demo_host_follow_audio(demo_host *host, const tb_game_time *time)
{
    tb_mixer *const mixer = demo_context_mixer_if_open(host->context);

    if (mixer == NULL)
    {
        return;
    }
    tb_mixer_apply_settings(mixer, host->engine, time->focused);
    const double master = tb_setting_number(host->engine->audio.master_volume);
    const double light = 1.0 - demo_director_darkness(host->director);
    tb_mixer_set_volume(mixer, TB_MIXER_MASTER, (float)(master * light));
}

/* Whether this frame is the last of developer.frame_count, which
 * --capture saves. */
static bool demo_host_capturing(const demo_host *host, const tb_game_time *time)
{
    const int64_t frames = tb_setting_integer(host->engine->developer.frame_count);

    return host->options->capture != NULL && frames > 0 && time->frame + 1 == (uint64_t)frames;
}

/* Save the frame the renderer captured: a BMP file when its name ends in
 * .bmp, a PNG file otherwise. */
static void demo_host_save_capture(demo_host *host)
{
    const char *const path = host->options->capture;
    uint32_t width = 0;
    uint32_t height = 0;
    const uint8_t *const pixels = tb_renderer_captured(host->renderer, &width, &height);
    tb_stream stream = {0};
    bool saved = false;

    if (pixels != NULL && tb_stream_open_file((tb_path_view){path, tb_str_length(path)},
                                              TB_FILE_WRITE | TB_FILE_CREATE | TB_FILE_TRUNCATE,
                                              NULL, &stream) == TB_FS_OK)
    {
        const size_t size = (size_t)width * height * 4u;
        tb_bitmap *const bitmap = tb_bitmap_create_from(pixels, size, width, height,
                                                        (size_t)width * 4u, TB_BITMAP_BGRA8, NULL);
        const tb_bitmap_png_options png = {.color = TB_BITMAP_PNG_RGB8};
        if (tb_str_ends_with(path, ".bmp"))
        {
            saved = tb_bitmap_write_bmp(bitmap, TB_BITMAP_BMP_32, &stream, NULL) == TB_BITMAP_OK;
        }
        else
        {
            saved = tb_bitmap_write_png(bitmap, &png, &stream, NULL) == TB_BITMAP_OK;
        }
        saved = tb_stream_close(&stream) == TB_STREAM_OK && saved;
        tb_bitmap_destroy(bitmap);
    }
    if (saved)
    {
        (void)tb_fmt_print("badger-demo: saved %s\n", path);
        return;
    }
    (void)tb_fmt_print_error("badger-demo: %s could not be written\n", path);
    host->status = EXIT_FAILURE;
}

static void demo_host_frame(void *user, const tb_game_time *time)
{
    demo_host *const host = user;
    uint32_t width = 0;
    uint32_t height = 0;

    demo_host_read_input(host);
    demo_host_apply_settings(host);
    if (host->options->direct && host->start != NULL)
    {
        (void)demo_director_play(host->director, host->start);
        host->start = NULL;
    }
    tb_renderer_size(host->renderer, &width, &height);
    const demo_frame frame = {.seconds = time->frame_seconds,
                              .alpha = time->alpha,
                              .tick_seconds = time->tick_seconds,
                              .width = width,
                              .height = height};
    demo_director_frame(host->director, &frame);
    tb_game_loop_set_paused(host->loop, demo_director_paused(host->director));
    demo_host_follow_director(host);
    if (host->start != NULL && demo_director_phase(host->director) == DEMO_PHASE_HOME)
    {
        (void)demo_director_open(host->director, host->start);
        host->start = NULL;
    }
    const tb_viewport viewport = tb_renderer_viewport(host->renderer);
    char hints[DEMO_INPUT_HINTS_CAPACITY] = {0};
    demo_input_hints(&host->input, hints);
    demo_shell_set_hints(host->shell, hints);
    demo_shell_update(host->shell, &viewport, time->frame_seconds);
    if (demo_shell_screen(host->shell) != DEMO_SCREEN_NONE)
    {
        tb_window_set_cursor(host->window, demo_shell_cursor(host->shell));
    }
    demo_host_follow_audio(host, time);
    demo_context_collect(host->context);
    if (demo_host_capturing(host, time))
    {
        tb_renderer_capture_next_frame(host->renderer);
    }
    demo_host_draw(host, &frame);
    if (demo_host_capturing(host, time))
    {
        demo_host_save_capture(host);
    }
    /* The next frame is a tick later. */
    host->fixed_clock.now += host->fixed_clock.step;
}

/* ---------------------------------------------------------------------------
 * Files.
 * ------------------------------------------------------------------------- */

/* A directory beside the executable, normalized; false when it cannot be
 * named. */
static bool demo_host_beside(const char *relative, char path[DEMO_PATH_CAPACITY])
{
    char executable[DEMO_PATH_CAPACITY] = {0};
    char joined[DEMO_PATH_CAPACITY] = {0};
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
                             DEMO_PATH_CAPACITY, &required) == TB_PATH_OK;
}

/* The host's content: beside the executable, in Demo/; in a developer
 * build, the source tree's over it, where an author edits it as it runs. */
static tb_vfs *demo_host_content(bool developer)
{
    tb_vfs *const vfs = tb_vfs_create(NULL);
    char directory[DEMO_PATH_CAPACITY] = {0};

    if (demo_host_beside(DEMO_CONTENT_DIRECTORY, directory))
    {
        (void)tb_vfs_mount_directory(vfs, "", 0, directory, 0);
    }
#ifdef DEMO_SOURCE_OPTIONS
    if (developer)
    {
        (void)tb_vfs_mount_directory(vfs, "", 0, DEMO_SOURCE_OPTIONS, 1);
    }
#endif
#ifdef DEMO_SOURCE_CONTENT
    if (developer)
    {
        (void)tb_vfs_mount_directory(vfs, "", 0, DEMO_SOURCE_CONTENT, 2);
    }
#endif
    (void)developer;
    return vfs;
}

/* Where the renderer finds the shader libraries the build writes, beside
 * the executable; and the user's shader cache, while shaders may be
 * compiled at run time. */
static void demo_host_shader_files(demo_host *host)
{
    char directory[DEMO_PATH_CAPACITY] = {0};
    char cache[DEMO_PATH_CAPACITY] = {0};

    host->shader_files = tb_vfs_create(NULL);
    if (demo_host_beside(".", directory))
    {
        (void)tb_vfs_mount_directory(host->shader_files, "", 0, directory, 0);
    }
    if (tb_setting_boolean(host->engine->shaders.runtime_compile) &&
        tb_shader_cache_default_directory(cache, sizeof(cache)))
    {
        (void)tb_shader_cache_open(cache, &host->shader_cache);
    }
}

/* Read a script of actions: words joined by commas. */
static bool demo_host_read_navigation(demo_host *host, const char *script)
{
    const size_t length = tb_str_length(script);
    size_t start = 0;

    for (size_t at = 0; at <= length; at++)
    {
        if (at < length && script[at] != ',')
        {
            continue;
        }
        char word[DEMO_WORD_CAPACITY] = {0};
        const size_t size = at - start;
        demo_input_action action = {0};
        if (size >= sizeof(word) || host->navigation_count >= DEMO_MOST_NAVIGATION)
        {
            (void)tb_fmt_print_error("badger-demo: error: --navigate: too long\n");
            return false;
        }
        memcpy(word, script + start, size);
        if (!demo_input_named(word, &action))
        {
            (void)tb_fmt_print_error("badger-demo: error: --navigate: '%s' is not an action\n",
                                     word);
            return false;
        }
        host->navigation[host->navigation_count] = action;
        host->navigation_count++;
        start = at + 1;
    }
    return true;
}

/* ---------------------------------------------------------------------------
 * Starting and stopping.
 * ------------------------------------------------------------------------- */

static void demo_host_trace(void *user, const demo_entry *entry, const char *what)
{
    (void)user;
    (void)tb_fmt_print("badger-demo: scene %s: %s\n", entry->name, what);
}

static int demo_host_open_renderer(demo_host *host)
{
    tb_renderer_options options = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_device_info info = {0};

    demo_host_shader_files(host);
    options.window = host->window;
    options.device.adapter =
        host->options->software ? TB_RHI_ADAPTER_SOFTWARE : TB_RHI_ADAPTER_HIGH_PERFORMANCE;
    options.device.validation = host->options->validation;
    options.vsync = tb_setting_choice(host->engine->display.vsync) != 0;
    options.anisotropy = tb_engine_settings_anisotropy(host->engine);
    options.shader_vfs = host->shader_files;
    options.shader_cache = host->shader_cache;
    options.shader_library_only = !tb_setting_boolean(host->engine->shaders.runtime_compile);
    tb_engine_settings_device_options(host->engine, &options.device);
    if (tb_renderer_create(&options, &host->renderer, &error) != TB_RHI_OK)
    {
        (void)tb_fmt_print_error("badger-demo: error: no renderer: %s; --renderer=null runs "
                                 "without drawing\n",
                                 error.message);
        return EXIT_FAILURE;
    }
    tb_renderer_force_cpu_skinning(host->renderer, host->options->launch.cpu_skinning);
    tb_rhi_device_info_of(tb_renderer_device(host->renderer), &info);
    host->backend = info.backend;
    host->vsync_version = tb_setting_version(host->engine->display.vsync);
    (void)tb_fmt_print("badger-demo: drawing with %s on %s\n", tb_rhi_backend_name(info.backend),
                       info.adapter);
    return EXIT_SUCCESS;
}

static int demo_host_open_shell(demo_host *host)
{
    char error[DEMO_SHELL_ERROR_CAPACITY] = {0};
    const demo_host_options *const options = host->options;

    host->content = demo_host_content(options->developer);
    host->catalog = tb_font_catalog_create(NULL);
    host->theme = tb_theme_create_game(host->renderer, TB_THEME_GAME_FANTASY);
    host->display_count = tb_window_system_display_count(host->system);
    if (host->display_count > DEMO_MOST_DISPLAYS)
    {
        host->display_count = DEMO_MOST_DISPLAYS;
    }
    for (size_t index = 0; index < host->display_count; index++)
    {
        tb_window_system_display(host->system, index, &host->displays[index]);
    }
    const demo_shell_options shell = {
        .content = host->content,
        .catalog = host->catalog,
        .settings = options->settings,
        .engine = host->engine,
        .renderer = host->renderer,
        .adapter = options->software ? TB_RHI_ADAPTER_SOFTWARE : TB_RHI_ADAPTER_HIGH_PERFORMANCE,
        .shader_files = host->shader_files,
        .player_path = options->player_path,
        .theme = host->theme,
        .displays = host->displays,
        .display_count = host->display_count,
        .entries = options->entries,
        .entry_count = options->entry_count,
        .categories = options->categories,
        .category_count = options->category_count,
        .callbacks = {.play = demo_host_on_play,
                      .resume = demo_host_on_resume,
                      .return_home = demo_host_on_return_home,
                      .exit = demo_host_on_exit,
                      .user = host},
        .watch = options->developer,
        .trace = options->trace};
    host->shell = demo_shell_create(&shell, error);
    if (host->shell == NULL)
    {
        (void)tb_fmt_print_error("badger-demo: error: the home screen cannot be built: %s\n",
                                 error);
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}

static uint64_t demo_fixed_now(void *context)
{
    const demo_fixed_clock *const clock = context;

    return clock->now;
}

static void demo_fixed_wait_until(void *context, uint64_t nanoseconds)
{
    /* The fixed clock never waits: its frames run as fast as they can. */
    (void)context;
    (void)nanoseconds;
}

/* The game loop, which gathers input and opens the gamepads; the shell's
 * GUI navigates by its `ui` actions. */
static void demo_host_open_loop(demo_host *host)
{
    const double rate = (double)tb_setting_integer(host->engine->engine.tick_rate);
    const tb_game_clock fixed = {
        .now = demo_fixed_now, .wait_until = demo_fixed_wait_until, .context = &host->fixed_clock};

    host->fixed_clock.step = (uint64_t)(DEMO_NANOSECONDS / (rate > 0.0 ? rate : 60.0));
    host->loop = tb_game_loop_create(
        &(tb_game_loop_options){.system = host->system,
                                .window = host->window,
                                .settings = host->engine,
                                .clock = host->options->fixed_clock ? &fixed : NULL,
                                .callbacks = {.tick = demo_host_tick,
                                              .frame = demo_host_frame,
                                              .event = demo_host_event,
                                              .context = host}});
    host->gamepads = tb_game_loop_gamepads(host->loop);
    demo_input_attach(&host->input, host->loop, demo_shell_gui(host->shell));
}

static void demo_host_open_scenes(demo_host *host)
{
    (void)demo_host_beside(DEMO_CONTENT_DIRECTORY "/" DEMO_FILES_DIRECTORY, host->files_directory);
    const demo_context_desc context = {.renderer = host->renderer,
                                       .system = host->system,
                                       .window = host->window,
                                       .settings = host->options->settings,
                                       .engine = host->engine,
                                       .gamepads = host->gamepads,
                                       .fonts = host->catalog,
                                       .files_directory = host->files_directory,
                                       .launch = host->options->launch,
                                       .audio = host->options->audio};
    host->context = demo_context_create(&context);
    host->director = demo_director_create(&(demo_director_options){
        .context = host->context,
        .fade_seconds = demo_host_fade_seconds(host),
        .easing = (demo_easing)tb_setting_choice(host->options->host->fade_easing),
        .trace = demo_host_trace,
        .user = host});
    host->fade_version = tb_setting_version(host->options->host->fade_seconds) +
                         tb_setting_version(host->options->host->fade_easing);
}

static void demo_host_close(demo_host *host)
{
    if (host->renderer != NULL)
    {
        (void)tb_rhi_wait_idle(tb_renderer_device(host->renderer));
    }
    /* The scene leaves, and the GUI lets go of the loop's input, before the
     * loop and its gamepads go. */
    demo_director_destroy(host->director);
    demo_context_destroy(host->context);
    demo_input_detach(&host->input);
    tb_game_loop_destroy(host->loop);
    demo_shell_destroy(host->shell, host->renderer);
    tb_theme_destroy(host->theme);
    tb_font_catalog_destroy(host->catalog);
    tb_vfs_destroy(host->content);
    tb_renderer_destroy(host->renderer);
    tb_vfs_destroy(host->shader_files);
    tb_shader_cache_close(host->shader_cache);
    tb_window_destroy(host->window);
    tb_window_system_close(host->system);
}

static const demo_entry *demo_host_find(const demo_host_options *options, const char *name)
{
    for (size_t index = 0; index < options->entry_count; index++)
    {
        if (tb_str_equal(options->entries[index].name, name))
        {
            return &options->entries[index];
        }
    }
    return NULL;
}

static int demo_host_open(demo_host *host)
{
    tb_window_options window = {0};
    tb_window_error error = TB_WINDOW_ERROR_INIT;

    if (tb_window_system_open(NULL, &host->system, &error) != TB_WINDOW_OK)
    {
        (void)tb_fmt_print_error("badger-demo: error: no window: %s\n", error.message);
        return EXIT_FAILURE;
    }
    tb_engine_settings_window_options(host->engine, DEMO_TITLE, &window);
    /* coverage-off: only a system out of resources refuses a window */
    if (tb_window_create(host->system, &window, &host->window, &error) != TB_WINDOW_OK)
    {
        (void)tb_fmt_print_error("badger-demo: error: the window could not be made: %s\n",
                                 error.message);
        return EXIT_FAILURE;
    }
    /* coverage-on */
    if (demo_host_open_renderer(host) != EXIT_SUCCESS || demo_host_open_shell(host) != EXIT_SUCCESS)
    {
        return EXIT_FAILURE;
    }
    demo_host_open_loop(host);
    demo_host_open_scenes(host);
    return EXIT_SUCCESS;
}

int demo_host_run(const demo_host_options *options)
{
    demo_host *const host = tb_calloc(1, sizeof(*host));
    int status = EXIT_SUCCESS;

    host->options = options;
    host->engine = options->engine;
    host->status = EXIT_SUCCESS;
    if (options->direct && options->start == NULL)
    {
        (void)tb_fmt_print_error("badger-demo: error: no demo to play\n");
        tb_free(host);
        return TB_CLI_EXIT_USAGE;
    }
    if (options->start != NULL)
    {
        host->start = demo_host_find(options, options->start);
        if (host->start == NULL)
        {
            (void)tb_fmt_print_error("badger-demo: error: no demo is named %s; `badger-demo list` "
                                     "names them\n",
                                     options->start);
            tb_free(host);
            return TB_CLI_EXIT_USAGE;
        }
    }
    if (options->navigate != NULL && !demo_host_read_navigation(host, options->navigate))
    {
        tb_free(host);
        return TB_CLI_EXIT_USAGE;
    }
    status = demo_host_open(host);
    if (status == EXIT_SUCCESS)
    {
        tb_game_loop_run(host->loop);
        status = host->status;
    }
    demo_host_close(host);
    tb_free(host);
    return status;
}
