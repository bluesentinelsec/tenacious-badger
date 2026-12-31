/* The host: the window, the renderer, the shell and the director, run by
 * the game loop. Each frame reads the host's input, applies the settings,
 * moves the director on, keeps the shell's screen in step with it, then
 * draws the scene or the home screen, the shell, and the fade over all. */
#include "badger/host.h"

#include "host_commands.h"
#include "host_context.h"
#include "host_director.h"
#include "host_input.h"
#include "host_shell.h"

#include "badger/assert.h"
#include "badger/bitmap.h"
#include "badger/canvas.h"
#include "badger/cli.h"
#include "badger/fade.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/game_loop.h"
#include "badger/graphics_presets.h"
#include "badger/log.h"
#include "badger/material.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/picture.h"
#include "badger/renderer.h"
#include "badger/shader_cache.h"
#include "badger/skinning.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/vfs.h"
#include "badger/viewport.h"
#include "badger/window.h"

#include <inttypes.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Bytes of a directory the host finds its files in. */
#define TB_HOST_PATH_CAPACITY 4096

/* Where a macOS application bundle keeps its resources, from its
 * executable's directory, Contents/MacOS. */
#define TB_HOST_BUNDLE_RESOURCES "../Resources"

/* Where each entry's files are in the host's content directory:
 * Demos/<name>. */
#define TB_HOST_FILES_DIRECTORY "Demos"

/* The most displays the options name. */
#define TB_HOST_MOST_DISPLAYS 16

/* The most actions of a test's script, and the bytes of one of its words. */
#define TB_HOST_MOST_NAVIGATION 512
#define TB_HOST_WORD_CAPACITY 32

/* The canvas layer of the fade and of the load's progress: over everything. */
#define TB_HOST_FADE_LAYER 100000

/* The load's progress bar: its height and margin, in units of the design. */
#define TB_HOST_PROGRESS_HEIGHT 6.0f
#define TB_HOST_PROGRESS_MARGIN 96.0f

/* The longest a fade may be, in seconds. */
#define TB_HOST_MOST_FADE_SECONDS 5.0

/* The progress bar's track, over the fade; its fill is the look's accent. */
static const tb_vec4 tb_host_progress_track = {1.0f, 1.0f, 1.0f, 0.12f};

/* The fade's eases, as the `demo.fade_easing` setting lists them, and the
 * library's ease each is. */
#define TB_HOST_EASING_COUNT 3u
#define TB_HOST_EASING_SMOOTH 1u
static const char *const tb_host_easing_choices[TB_HOST_EASING_COUNT] = {"linear", "smooth",
                                                                         "cubic"};
static const tb_fade_ease tb_host_easing_eases[TB_HOST_EASING_COUNT] = {
    TB_FADE_EASE_LINEAR, TB_FADE_EASE_SMOOTH, TB_FADE_EASE_CUBIC};

/* Nanoseconds a second, for the fixed clock. */
#define TB_HOST_NANOSECONDS 1000000000.0

/* A clock that moves a tick each frame, for captures that must be the same
 * on every run. */
typedef struct tb_host_fixed_clock
{
    uint64_t now;  /* nanoseconds */
    uint64_t step; /* a tick's */
} tb_host_fixed_clock;

typedef struct tb_host
{
    const tb_host_options *options;
    const tb_engine_settings *engine;
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_shader_cache *shader_cache;
    tb_vfs *shader_files; /* Beside the executable: Shaders/<backend>.tbsl. */
    tb_vfs *content;
    tb_font_catalog *catalog;
    tb_display displays[TB_HOST_MOST_DISPLAYS];
    size_t display_count;
    tb_gamepad_system *gamepads; /* The loop's; NULL without them. */
    tb_host_input input;
    char files_directory[TB_HOST_PATH_CAPACITY];
    tb_host_context *context;
    tb_host_director *director;
    tb_host_shell *shell;
    tb_game_loop *loop;
    tb_rhi_backend backend;    /* The renderer's, when last looked at. */
    uint64_t settings_version; /* Of the registry, when last looked at. */
    uint64_t vsync_version;
    uint64_t fade_version;
    tb_host_phase phase; /* The director's, when last looked at. */
    bool failure_said;   /* The director's failure was said. */
    const tb_host_entry *start;
    tb_host_input_action navigation[TB_HOST_MOST_NAVIGATION];
    size_t navigation_count;
    size_t navigation_next;
    tb_host_fixed_clock fixed_clock;
    bool pause_checked; /* The device check of options->pause_check was made. */
    int status;
} tb_host;

void tb_host_settings_add(tb_settings *settings, tb_host_settings *host)
{
    tb_settings_add_family(settings,
                           TB_TEMPORARY(tb_settings_family, .name = "demo", .title = "Demo host",
                                        .description = "How the host moves between "
                                                       "its home screen and its scenes.",
                                        .for_players = true));
    host->fade_seconds = tb_settings_add(
        settings,
        TB_TEMPORARY(tb_setting_definition, .name = "demo.fade_seconds",
                     .description = "How long the fades to black and back "
                                    "take, in seconds; 0 cuts.",
                     .type = TB_SETTING_NUMBER, .number = {0.35, 0.0, TB_HOST_MOST_FADE_SECONDS}));
    host->fade_easing = tb_settings_add(
        settings, TB_TEMPORARY(tb_setting_definition, .name = "demo.fade_easing",
                               .description = "How a fade moves: evenly, or slower at "
                                              "its ends.",
                               .type = TB_SETTING_CHOICE,
                               .choice = {tb_host_easing_choices, TB_HOST_EASING_COUNT,
                                          TB_HOST_EASING_SMOOTH}));
}

/* Say why the run ends, on standard error and to a caller that asks. */
static void tb_host_failed(const tb_host_options *options, const char *format, ...)
{
    va_list arguments;

    va_start(arguments, format);
    char *const message = tb_fmt_vstring(NULL, format, arguments);
    va_end(arguments);
    (void)tb_fmt_print_error("%s: error: %s\n", options->name, message);
    if (options->failed != NULL)
    {
        options->failed(message, options->failed_user);
    }
    tb_str_free(NULL, message);
}

/* ---------------------------------------------------------------------------
 * Pausing, returning, and exiting.
 * ------------------------------------------------------------------------- */

static void tb_host_pause(tb_host *host)
{
    if (tb_host_director_phase(host->director) != TB_HOST_PHASE_PLAYING ||
        tb_host_director_paused(host->director))
    {
        return;
    }
    tb_host_director_set_paused(host->director, true);
    (void)tb_window_set_relative_mouse(host->window, false, NULL);
    tb_host_shell_show(host->shell, TB_HOST_SCREEN_PAUSE);
}

static void tb_host_on_play(void *user, const tb_host_entry *entry)
{
    tb_host *const host = (tb_host *)user;

    (void)tb_host_director_open(host->director, entry);
}

static void tb_host_on_resume(void *user)
{
    tb_host *const host = (tb_host *)user;

    tb_host_director_set_paused(host->director, false);
    tb_host_shell_show(host->shell, TB_HOST_SCREEN_NONE);
}

static void tb_host_on_return_home(void *user)
{
    tb_host *const host = (tb_host *)user;

    tb_host_shell_show(host->shell, TB_HOST_SCREEN_NONE);
    (void)tb_host_director_return_home(host->director);
}

static void tb_host_on_exit(void *user)
{
    tb_host *const host = (tb_host *)user;

    tb_host_shell_show(host->shell, TB_HOST_SCREEN_NONE);
    (void)tb_host_director_exit(host->director);
}

/* Closing the window asks first, over the pause menu when a scene plays;
 * a developer build's `developer.quit_without_asking` exits at once. */
static void tb_host_close_requested(tb_host *host)
{
    if (tb_setting_boolean(host->engine->developer.quit_without_asking))
    {
        tb_host_on_exit(host);
        return;
    }
    tb_host_pause(host);
    tb_host_shell_ask_exit(host->shell);
}

/* ---------------------------------------------------------------------------
 * Input.
 * ------------------------------------------------------------------------- */

/* A test's unplugged pad: a fake one comes into the last slot, has a
 * button pressed that no action of the shell is bound to, so that it is
 * the pad the player is using, and goes. */
static void tb_host_unplug_pad(tb_host *host)
{
    const size_t slot = TB_GAMEPAD_SLOT_COUNT - 1u;
    const tb_gamepad_state pressed = {.connected = true,
                                      .buttons = 1u << TB_GAMEPAD_BUTTON_LEFT_PADDLE_2};
    const tb_gamepad_state gone = {0};

    tb_game_loop_inject_gamepad(host->loop, slot, &pressed, NULL);
    tb_game_loop_inject_gamepad(host->loop, slot, &gone, NULL);
}

/* The window lost the focus. A game pauses, so that the player comes back
 * to a game that waited for them; a tool goes on, as a user leaves it to
 * copy something and comes back to type. */
static void tb_host_focus_lost(tb_host *host)
{
    const tb_host_entry *const playing = tb_host_director_entry(host->director);
    const bool tool = playing != NULL && playing->tool;

    if (!tool && tb_setting_boolean(host->engine->gameplay.pause_when_unfocused))
    {
        tb_host_pause(host);
    }
}

/* A pad came or went. When the pad the player was using goes, the scene is
 * paused under the pause menu, as when the window loses the focus, so that
 * the player comes back to a game that waited for them. The shell's menu is
 * what the player resumes from, so the loop's own wait for the player is
 * let go. */
static void tb_host_on_gamepad(void *user, const tb_game_gamepad_event *event)
{
    tb_host *const host = (tb_host *)user;

    if (event->type != TB_GAMEPAD_EVENT_DISCONNECTED || !event->in_use)
    {
        return;
    }
    tb_game_loop_set_awaiting_player(host->loop, event->player, false);
    if (tb_setting_boolean(host->engine->gameplay.pause_when_gamepad_disconnects))
    {
        tb_host_pause(host);
    }
}

static void tb_host_act(tb_host *host, const tb_host_input_action *action)
{
    const tb_host_screen screen = tb_host_shell_screen(host->shell);

    if (!tb_host_director_settled(host->director))
    {
        return;
    }
    if (action->action == TB_HOST_ACTION_UNPLUG)
    {
        tb_host_unplug_pad(host);
        return;
    }
    if (action->action == TB_HOST_ACTION_UNFOCUS)
    {
        tb_host_focus_lost(host);
        return;
    }
    if (action->action == TB_HOST_ACTION_MENU)
    {
        if (screen == TB_HOST_SCREEN_NONE)
        {
            tb_host_pause(host);
        }
        else if (screen == TB_HOST_SCREEN_PAUSE)
        {
            tb_host_on_resume(host);
        }
        return;
    }
    if (action->action == TB_HOST_ACTION_NAVIGATE)
    {
        tb_host_shell_navigate(host->shell, action->nav);
    }
}

/* Whether a test's next action is due: once nothing fades, and once a scene
 * run by itself has begun, before which there is nothing to act on. */
static bool tb_host_navigation_due(const tb_host *host)
{
    const bool begun = !host->options->direct || host->start == NULL;

    return begun && host->navigation_next < host->navigation_count &&
           tb_host_director_settled(host->director);
}

/* What the player asked of the host this frame: a gamepad's menu, and a
 * test's next action when it is due. The GUI navigates by the loop's `ui`
 * actions itself. */
static void tb_host_read_input(tb_host *host)
{
    if (tb_host_input_take_menu(&host->input))
    {
        const tb_host_input_action menu = {TB_HOST_ACTION_MENU, TB_GUI_NAV_NONE};
        tb_host_act(host, &menu);
    }
    if (tb_host_navigation_due(host))
    {
        const tb_host_input_action action = host->navigation[host->navigation_next];
        host->navigation_next++;
        tb_host_act(host, &action);
    }
}

static bool tb_host_is_input(tb_window_event_type type)
{
    return type == TB_WINDOW_EVENT_KEY_DOWN || type == TB_WINDOW_EVENT_KEY_UP ||
           type == TB_WINDOW_EVENT_TEXT_INPUT || type == TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN ||
           type == TB_WINDOW_EVENT_MOUSE_BUTTON_UP || type == TB_WINDOW_EVENT_MOUSE_WHEEL ||
           type == TB_WINDOW_EVENT_MOUSE_MOVED || type == TB_WINDOW_EVENT_MOUSE_RELATIVE_MOTION;
}

static bool tb_host_on_event(void *user, const tb_window_event *event)
{
    tb_host *const host = (tb_host *)user;
    const tb_window_event_type type = event->type;

    /* A mouse move over the home screen can select a different card between
     * two scripted actions. Keep live input out of navigation runs. */
    if (host->options->navigate != NULL && tb_host_is_input(type))
    {
        return true;
    }
    if (type == TB_WINDOW_EVENT_CLOSE_REQUESTED)
    {
        tb_host_close_requested(host);
        return true;
    }
    if (type == TB_WINDOW_EVENT_FOCUS_LOST)
    {
        tb_host_focus_lost(host);
    }
    if (!tb_host_director_settled(host->director))
    {
        /* Nothing is chosen while a fade covers the screen. */
        return tb_host_is_input(type);
    }
    if (tb_host_shell_screen(host->shell) == TB_HOST_SCREEN_NONE)
    {
        if (tb_host_input_is_menu_event(event))
        {
            tb_host_pause(host);
            return true;
        }
        return tb_host_director_event(host->director, event);
    }
    return tb_host_shell_event(host->shell, event);
}

/* ---------------------------------------------------------------------------
 * Frames.
 * ------------------------------------------------------------------------- */

static void tb_host_on_begin(void *user)
{
    const tb_host *const host = (const tb_host *)user;

    tb_renderer_wait_for_input(host->renderer);
}

static void tb_host_on_tick(void *user, const tb_game_time *time)
{
    tb_host *const host = (tb_host *)user;

    tb_host_director_tick(host->director, time->tick_seconds);
}

/* Each fade's ease: the setting's. */
static tb_fade_ease tb_host_fade_ease(const tb_host *host)
{
    const size_t choice = (size_t)tb_setting_choice(host->options->host->fade_easing);

    return choice < TB_HOST_EASING_COUNT ? tb_host_easing_eases[choice] : TB_FADE_EASE_SMOOTH;
}

/* Each fade's length: the setting's, or none for a scene run by itself. */
static double tb_host_fade_seconds(const tb_host *host)
{
    if (host->options->direct)
    {
        return 0.0;
    }
    return tb_setting_number(host->options->host->fade_seconds);
}

/* Settings the renderer takes as they change, and the scene is told of;
 * the game loop applies the window's. */
static void tb_host_apply_settings(tb_host *host)
{
    const tb_engine_settings *const engine = host->engine;
    const uint64_t vsync = tb_setting_version(engine->display.vsync);
    const uint64_t version = tb_settings_version(host->options->settings);
    const uint64_t fade = tb_setting_version(host->options->host->fade_seconds) +
                          tb_setting_version(host->options->host->fade_easing);
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    tb_viewport_policy policy = TB_VIEWPORT_POLICY_INIT;
    tb_renderer_hdr_output hdr = {0};
    tb_rhi_device_info info = TB_ZERO;
    uint32_t changes = 0;

    if (vsync != host->vsync_version)
    {
        tb_renderer_set_vsync(host->renderer, tb_setting_choice(engine->display.vsync) != 0);
        host->vsync_version = vsync;
    }
    if (fade != host->fade_version)
    {
        tb_host_director_set_fade(host->director, tb_host_fade_seconds(host),
                                  tb_host_fade_ease(host));
        host->fade_version = fade;
    }
    tb_renderer_set_anisotropy(host->renderer, tb_engine_settings_anisotropy(engine));
    tb_renderer_quality_from_settings(engine, &quality);
    tb_renderer_set_quality(host->renderer, &quality);
    tb_renderer_set_latency(host->renderer, tb_renderer_latency_from_settings(engine));
    tb_renderer_hdr_output_from_settings(engine, &hdr);
    tb_renderer_set_hdr_output(host->renderer, &hdr);
    tb_renderer_set_frame_generation(host->renderer,
                                     tb_renderer_frame_generation_from_settings(engine));
    tb_viewport_policy_from_settings(engine, &policy);
    if (tb_host_director_scene_shown(host->director) && tb_host_context_whole_window(host->context))
    {
        /* A tool's scene: logical pixels over the whole window. */
        policy.design_width = 0;
        policy.design_height = 0;
    }
    tb_renderer_set_viewport_policy(host->renderer, &policy,
                                    tb_viewport_aspect_ratio_from_settings(engine));
    if (version != host->settings_version)
    {
        changes |= TB_HOST_CHANGE_SETTINGS;
        host->settings_version = version;
    }
    tb_rhi_device_info_of(tb_renderer_device(host->renderer), &info);
    if (info.backend != host->backend)
    {
        changes |= TB_HOST_CHANGE_RENDERER;
        host->backend = info.backend;
    }
    if (changes != 0)
    {
        tb_host_director_settings_changed(host->director, changes);
    }
}

/* A scene run by itself ended, or was never shown: exit, failing if it
 * was not. */
static void tb_host_end_direct(tb_host *host)
{
    const char *const failure = tb_host_director_failure(host->director);

    if (failure[0] != '\0')
    {
        tb_host_failed(host->options, "%s", failure);
        host->status = EXIT_FAILURE;
    }
    tb_game_loop_quit(host->loop);
}

/* Keep the shell's screen in step with the director, whatever phases a
 * long frame passed through: home while the home screen is settled or
 * fading in, nothing while a fade or a load covers the screen or a scene
 * plays unpaused; and say why a scene was not shown, once. */
static void tb_host_follow_director(tb_host *host)
{
    const tb_host_phase phase = tb_host_director_phase(host->director);
    const tb_host_screen screen = tb_host_shell_screen(host->shell);
    const bool covered = phase == TB_HOST_PHASE_TO_SCENE || phase == TB_HOST_PHASE_LOADING ||
                         phase == TB_HOST_PHASE_TO_EXIT || phase == TB_HOST_PHASE_TO_HOME;
    const bool home = phase == TB_HOST_PHASE_HOME || phase == TB_HOST_PHASE_HOME_IN;
    const bool playing =
        tb_host_director_scene_shown(host->director) && !tb_host_director_paused(host->director);

    if (phase == TB_HOST_PHASE_EXITED)
    {
        tb_game_loop_quit(host->loop);
    }
    if (host->options->direct && host->start == NULL && home)
    {
        tb_host_end_direct(host);
        return;
    }
    if ((covered || playing) && screen != TB_HOST_SCREEN_NONE)
    {
        tb_host_shell_show(host->shell, TB_HOST_SCREEN_NONE);
    }
    if (home && screen == TB_HOST_SCREEN_NONE)
    {
        tb_host_shell_show(host->shell, TB_HOST_SCREEN_HOME);
    }
    if (phase == host->phase)
    {
        return;
    }
    host->phase = phase;
    if (host->options->trace)
    {
        (void)tb_fmt_print("%s: phase %s\n", host->options->name, tb_host_phase_name(phase));
    }
    const char *const failure = tb_host_director_failure(host->director);
    if (home && failure[0] != '\0' && !host->failure_said)
    {
        tb_host_shell_say(host->shell, "The demo did not start", failure);
        host->failure_said = true;
    }
    if (!home)
    {
        host->failure_said = false;
    }
}

/* The fade over everything, across the whole frame, bars included; and
 * the load's progress over the black. */
static void tb_host_draw_fade(tb_host *host)
{
    const tb_fade fade = tb_host_director_fade(host->director);

    tb_canvas_set_layer(host->renderer, TB_HOST_FADE_LAYER);
    tb_fade_draw(&fade, host->renderer, NULL);
    if (tb_host_director_phase(host->director) != TB_HOST_PHASE_LOADING)
    {
        return;
    }
    const tb_viewport viewport = tb_renderer_viewport(host->renderer);
    const tb_canvas_view design = tb_canvas_view_viewport(&viewport);
    const float across = viewport.size.x - TB_HOST_PROGRESS_MARGIN * 2.0f;
    const float down = viewport.size.y - TB_HOST_PROGRESS_MARGIN;
    tb_canvas_set_view(host->renderer, &design);
    tb_canvas_set_layer(host->renderer, TB_HOST_FADE_LAYER + 1);
    tb_canvas_fill_rect(
        host->renderer,
        TB_LITERAL(tb_canvas_rect){TB_HOST_PROGRESS_MARGIN, down, across, TB_HOST_PROGRESS_HEIGHT},
        tb_host_progress_track);
    tb_canvas_fill_rect(
        host->renderer,
        TB_LITERAL(tb_canvas_rect){TB_HOST_PROGRESS_MARGIN, down,
                                   across * tb_host_director_progress(host->director),
                                   TB_HOST_PROGRESS_HEIGHT},
        tb_host_shell_color(host->shell, TB_UI_COLOR_ACCENT));
}

static void tb_host_recover(tb_host *host)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    if (tb_renderer_recover_device(host->renderer, &error) == TB_RHI_OK)
    {
        (void)tb_fmt_print("%s: recovered the graphics device\n", host->options->name);
        return;
    }
    tb_host_failed(host->options, "the graphics device was lost: %s", error.message);
    host->status = EXIT_FAILURE;
    tb_game_loop_quit(host->loop);
}

/* Draw the frame: the scene or the home screen, the shell, and the fade.
 * Returns whether it was drawn. */
static bool tb_host_draw(tb_host *host, const tb_host_frame *frame)
{
    const bool scene = tb_host_director_scene_shown(host->director);
    /* Behind the home screen and what opens over it, the look's window
     * color, shown as the shell's colors are. */
    const tb_vec4 clear =
        scene ? tb_host_context_clear(host->context)
              : tb_renderer_display_clear(host->renderer,
                                          tb_host_shell_color(host->shell, TB_UI_COLOR_WINDOW));
    const tb_camera *const camera = tb_host_context_camera(host->context);

    if (!scene || tb_host_director_paused(host->director) ||
        !tb_host_director_settled(host->director))
    {
        tb_renderer_hold_frame_generation(host->renderer);
    }
    if (!tb_renderer_begin_frame(host->renderer, camera, clear))
    {
        if (tb_rhi_wait(tb_renderer_device(host->renderer), 0) == TB_RHI_DEVICE_LOST)
        {
            tb_host_recover(host);
        }
        return false;
    }
    tb_host_director_draw(host->director, frame);
    tb_host_shell_draw(host->shell, host->renderer);
    tb_host_draw_fade(host);
    if (tb_renderer_end_frame(host->renderer) == TB_RHI_DEVICE_LOST)
    {
        tb_host_recover(host);
        return false;
    }
    return true;
}

/* ---------------------------------------------------------------------------
 * The check of the device at the first pause.
 * ------------------------------------------------------------------------- */

/* Room for how the frames of the check differ, in words. */
#define TB_HOST_CHECK_WHY_BYTES 192

/* What a frame of the check draws: the host's frame, as it was. */
typedef struct tb_host_check_frame
{
    tb_host *host;
    const tb_host_frame *frame;
} tb_host_check_frame;

static bool tb_host_draw_for_check(void *user)
{
    const tb_host_check_frame *const drawn = (const tb_host_check_frame *)user;

    return tb_host_draw(drawn->host, drawn->frame);
}

/* Whether this frame makes the check: the first that shows the pause menu
 * once nothing fades. */
static bool tb_host_check_due(const tb_host *host)
{
    return host->options->pause_check.enabled && !host->pause_checked &&
           tb_host_shell_screen(host->shell) == TB_HOST_SCREEN_PAUSE &&
           tb_host_director_settled(host->director);
}

/* What the check did, for its line of output. */
static const char *tb_host_check_name(tb_renderer_device_change change)
{
    switch (change)
    {
    case TB_RENDERER_DEVICE_RECREATE:
        return "recreated the graphics device";
    case TB_RENDERER_DEVICE_SWITCH:
        return "switched the graphics device and back";
    case TB_RENDERER_DEVICE_STAGE:
        return "staged the scene's resources on a second device";
    case TB_RENDERER_DEVICE_LOSE:
        return "lost the graphics device and recovered it";
    }
    /* coverage-off: every change is one of the above */
    return "changed the graphics device";
    /* coverage-on */
}

static void tb_host_check_failed(tb_host *host, const char *why)
{
    (void)tb_fmt_print_error("%s: the paused device check failed: %s\n", host->options->name, why);
    host->status = EXIT_FAILURE;
    tb_game_loop_quit(host->loop);
}

/* Make the check, and say what it found. */
static void tb_host_check_paused(tb_host *host, const tb_host_frame *frame)
{
    const tb_host_pause_check *const asked = &host->options->pause_check;
    tb_host_check_frame drawn = {host, frame};
    tb_rhi_device *const device = tb_renderer_device(host->renderer);
    tb_renderer_device_check check = {.change = asked->change,
                                      .shaders = host->shader_files,
                                      .draw = tb_host_draw_for_check,
                                      .user = &drawn};
    tb_renderer_device_report report = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    const char *const name = host->options->name;

    host->pause_checked = true;
    check.device.adapter =
        host->options->software ? TB_RHI_ADAPTER_SOFTWARE : TB_RHI_ADAPTER_HIGH_PERFORMANCE;
    tb_engine_settings_device_options(host->engine, &check.device);
    if (asked->change == TB_RENDERER_DEVICE_SWITCH)
    {
        const tb_setting *const choice = host->engine->graphics.renderer;
        const size_t index =
            asked->renderer != NULL ? tb_setting_find_choice(choice, asked->renderer) : SIZE_MAX;
        if (index >= tb_setting_choice_count(choice))
        {
            tb_host_check_failed(host, "no such renderer to switch to");
            return;
        }
        check.device.backend = (tb_rhi_backend)index;
    }
    const tb_rhi_result result = tb_renderer_check_device(host->renderer, &check, &report, &error);
    /* A scene that holds the device, or objects of its own on it, follows a
     * new one, as it does after the options switch it. It is told once the
     * check is over, so that it makes its objects again on the device it
     * keeps, not on a switch's destination; while the check draws, it draws
     * through the renderer alone. */
    if (tb_renderer_device(host->renderer) != device)
    {
        tb_host_director_settings_changed(host->director, TB_HOST_CHANGE_RENDERER);
    }
    if (result != TB_RHI_OK)
    {
        tb_host_check_failed(host, error.message);
        return;
    }
    if (asked->change == TB_RENDERER_DEVICE_SWITCH)
    {
        (void)tb_fmt_print(
            "%s: drew the paused scene with %s%s, frame %016" PRIx64
            ", %zu of %zu pixels differ by over 4, total channel error %" PRIu64 "\n",
            name, asked->renderer, report.switched_software ? " on a software rasterizer" : "",
            report.switched, report.switched_changed, report.pixels, report.switched_error);
    }
    (void)tb_fmt_print("%s: %s; paused frame %016" PRIx64 " -> %016" PRIx64 "\n", name,
                       tb_host_check_name(asked->change), report.before, report.after);
    if (report.tolerant)
    {
        (void)tb_fmt_print("%s: restored software OpenGL, %zu of %zu pixels differ by over 4, "
                           "total channel error %" PRIu64 "\n",
                           name, report.changed, report.pixels, report.error);
    }
    if (!report.matches)
    {
        char why[TB_HOST_CHECK_WHY_BYTES] = {0};
        (void)tb_fmt_buffer(why, sizeof(why),
                            "the frame after the change differs from the frame before: %zu of "
                            "%zu pixels by over 4, total channel error %" PRIu64,
                            report.changed, report.pixels, report.error);
        tb_host_check_failed(host, why);
    }
}

/* The mixer follows the settings, and the fade: a scene's sound fades with
 * its picture. */
static void tb_host_follow_audio(tb_host *host, const tb_game_time *time)
{
    tb_mixer *const mixer = tb_host_context_mixer_if_open(host->context);

    if (mixer == NULL)
    {
        return;
    }
    tb_mixer_apply_settings(mixer, host->engine, time->focused);
    const double master = tb_setting_number(host->engine->audio.master_volume);
    const double light = 1.0 - tb_host_director_darkness(host->director);
    tb_mixer_set_volume(mixer, TB_MIXER_MASTER, (float)(master * light));
}

/* Whether this frame is the last of developer.frame_count, which
 * --capture saves. */
static bool tb_host_capturing(const tb_host *host, const tb_game_time *time)
{
    const int64_t frames = tb_setting_integer(host->engine->developer.frame_count);

    return host->options->capture != NULL && frames > 0 && time->frame + 1 == (uint64_t)frames;
}

/* Save the frame the renderer captured: a BMP file when its name ends in
 * .bmp, a PNG file otherwise. */
static void tb_host_save_capture(tb_host *host)
{
    const char *const path = host->options->capture;
    uint32_t width = 0;
    uint32_t height = 0;
    const uint8_t *const pixels = tb_renderer_captured(host->renderer, &width, &height);
    tb_stream stream = {0};
    bool saved = false;

    if (pixels != NULL && tb_stream_open_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)},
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
        (void)tb_fmt_print("%s: saved %s\n", host->options->name, path);
        return;
    }
    (void)tb_fmt_print_error("%s: %s could not be written\n", host->options->name, path);
    host->status = EXIT_FAILURE;
}

static void tb_host_on_frame(void *user, const tb_game_time *time)
{
    tb_host *const host = (tb_host *)user;
    uint32_t width = 0;
    uint32_t height = 0;

    tb_host_read_input(host);
    tb_host_apply_settings(host);
    if (host->options->direct && host->start != NULL)
    {
        (void)tb_host_director_play(host->director, host->start);
        host->start = NULL;
    }
    tb_renderer_size(host->renderer, &width, &height);
    const tb_host_frame frame = {.seconds = time->frame_seconds,
                                 .alpha = time->alpha,
                                 .tick_seconds = time->tick_seconds,
                                 .width = width,
                                 .height = height};
    tb_host_director_frame(host->director, &frame);
    tb_game_loop_set_paused(host->loop, tb_host_director_paused(host->director));
    tb_host_follow_director(host);
    if (host->start != NULL && tb_host_director_phase(host->director) == TB_HOST_PHASE_HOME)
    {
        (void)tb_host_director_open(host->director, host->start);
        host->start = NULL;
    }
    const tb_viewport viewport = tb_renderer_viewport(host->renderer);
    char hints[TB_HOST_INPUT_HINTS_CAPACITY] = {0};
    tb_host_input_hints(&host->input, hints);
    tb_host_shell_set_hints(host->shell, hints);
    tb_host_shell_update(host->shell, &viewport, time->frame_seconds);
    if (tb_host_shell_screen(host->shell) != TB_HOST_SCREEN_NONE)
    {
        tb_window_set_cursor(host->window, tb_host_shell_cursor(host->shell));
    }
    tb_host_follow_audio(host, time);
    tb_host_context_collect(host->context);
    if (tb_host_check_due(host))
    {
        tb_host_check_paused(host, &frame);
    }
    else
    {
        if (tb_host_capturing(host, time))
        {
            tb_renderer_capture_next_frame(host->renderer);
        }
        (void)tb_host_draw(host, &frame);
        if (tb_host_capturing(host, time))
        {
            tb_host_save_capture(host);
        }
    }
    /* The next frame is a tick later. */
    host->fixed_clock.now += host->fixed_clock.step;
}

/* ---------------------------------------------------------------------------
 * Files.
 * ------------------------------------------------------------------------- */

/* A directory beside the executable, normalized; false when it cannot be
 * named. */
static bool tb_host_beside(const char *relative, char path[TB_HOST_PATH_CAPACITY])
{
    char executable[TB_HOST_PATH_CAPACITY] = {0};
    char joined[TB_HOST_PATH_CAPACITY] = {0};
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
                             TB_HOST_PATH_CAPACITY, &required) == TB_PATH_OK;
}

/* A directory of the host's files: beside the executable, or in a macOS
 * application bundle's Resources when it is there. False when neither can
 * be named; `path` then holds the first. */
static bool tb_host_files(const char *relative, char path[TB_HOST_PATH_CAPACITY])
{
    char resources[TB_HOST_PATH_CAPACITY] = {0};
    char bundled[TB_HOST_PATH_CAPACITY] = {0};
    tb_fs_info info = TB_ZERO;

    if (!tb_host_beside(relative, path))
    {
        return false;
    }
    (void)tb_fmt_buffer(resources, sizeof(resources), "%s/%s", TB_HOST_BUNDLE_RESOURCES, relative);
    if (tb_host_beside(resources, bundled) &&
        tb_fs_query(TB_LITERAL(tb_path_view){bundled, tb_str_length(bundled)}, &info) == TB_FS_OK &&
        info.kind == TB_FS_DIRECTORY)
    {
        (void)tb_fmt_buffer(path, TB_HOST_PATH_CAPACITY, "%s", bundled);
    }
    return true;
}

/* What the program carries, over the directories mounted before it. False,
 * having said why, when it cannot be read. */
static bool tb_host_mount_carried(const tb_host_options *options, tb_vfs *vfs)
{
    const tb_vfs_archive *const archive = options->archive;

    if (archive == NULL)
    {
        return true;
    }
    const tb_vfs_result result =
        tb_vfs_mount_archive_memory(vfs, "", 0, archive->bytes, archive->size, archive->key, 0);
    if (result != TB_VFS_OK)
    {
        tb_host_failed(options,
                       "the files this program carries cannot be read: %s; "
                       "the program is damaged: get it again",
                       tb_vfs_result_name(result));
    }
    return result == TB_VFS_OK;
}

/* The host's content: beside the executable, in its content directory, or
 * in a macOS bundle's Resources; what the program carries over it; and in a
 * developer build, the source tree's over both, where an author edits it as
 * it runs. NULL, having said why, when what it carries cannot be read. */
static tb_vfs *tb_host_content(const tb_host_options *options)
{
    tb_vfs *const vfs = tb_vfs_create(NULL);
    char directory[TB_HOST_PATH_CAPACITY] = {0};

    if (options->content_directory != NULL && tb_host_files(options->content_directory, directory))
    {
        (void)tb_vfs_mount_directory(vfs, "", 0, directory, 0);
    }
    if (!tb_host_mount_carried(options, vfs))
    {
        tb_vfs_destroy(vfs);
        return NULL;
    }
    if (!options->developer)
    {
        return vfs;
    }
    for (size_t index = 0; index < options->source_content_count; index++)
    {
        const int priority = index < (size_t)INT_MAX - 1 ? (int)index + 1 : INT_MAX;
        (void)tb_vfs_mount_directory(vfs, "", 0, options->source_content[index], priority);
    }
    return vfs;
}

/* Where the renderer finds the shader libraries the build writes, beside
 * the executable or in a macOS bundle's Resources, and those the program
 * carries over them; and the user's shader cache, while shaders may be
 * compiled at run time. */
static bool tb_host_shader_files(tb_host *host)
{
    char directory[TB_HOST_PATH_CAPACITY] = {0};
    char cache[TB_HOST_PATH_CAPACITY] = {0};

    host->shader_files = tb_vfs_create(NULL);
    if (tb_host_files(".", directory))
    {
        (void)tb_vfs_mount_directory(host->shader_files, "", 0, directory, 0);
    }
    if (tb_setting_boolean(host->engine->shaders.runtime_compile) &&
        tb_shader_cache_default_directory(cache, sizeof(cache)))
    {
        (void)tb_shader_cache_open(cache, &host->shader_cache);
    }
    return tb_host_mount_carried(host->options, host->shader_files);
}

/* Read a script of actions: words joined by commas. */
static bool tb_host_read_navigation(tb_host *host, const char *script)
{
    const size_t length = tb_str_length(script);
    size_t start = 0;

    for (size_t at = 0; at <= length; at++)
    {
        if (at < length && script[at] != ',')
        {
            continue;
        }
        char word[TB_HOST_WORD_CAPACITY] = {0};
        const size_t size = at - start;
        tb_host_input_action action = TB_ZERO;
        if (size >= sizeof(word) || host->navigation_count >= TB_HOST_MOST_NAVIGATION)
        {
            (void)tb_fmt_print_error("%s: error: --navigate: too long\n", host->options->name);
            return false;
        }
        memcpy(word, script + start, size);
        if (!tb_host_input_named(word, &action))
        {
            (void)tb_fmt_print_error("%s: error: --navigate: '%s' is not an action\n",
                                     host->options->name, word);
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

static void tb_host_trace(void *user, const tb_host_entry *entry, const char *what)
{
    const tb_host *const host = (const tb_host *)user;

    (void)tb_fmt_print("%s: scene %s: %s\n", host->options->name, entry->name, what);
}

static int tb_host_open_renderer(tb_host *host)
{
    tb_renderer_options options = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_device_info info = TB_ZERO;

    if (!tb_host_shader_files(host))
    {
        return EXIT_FAILURE;
    }
    options.window = host->window;
    options.device.adapter =
        host->options->software ? TB_RHI_ADAPTER_SOFTWARE : TB_RHI_ADAPTER_HIGH_PERFORMANCE;
    options.device.validation = host->options->validation;
    /* Both sides of a switch the pause check makes draw the same tier,
     * including when one driver rasterizes on the CPU. */
    if (host->options->pause_check.enabled &&
        host->options->pause_check.change == TB_RENDERER_DEVICE_SWITCH)
    {
        options.profile = TB_RENDERER_PROFILE_FULL;
    }
    /* A check that fails says what the graphics API said. */
    if (host->options->pause_check.enabled)
    {
        options.log = tb_log_get("renderer");
    }
    options.vsync = tb_setting_choice(host->engine->display.vsync) != 0;
    options.anisotropy = tb_engine_settings_anisotropy(host->engine);
    options.shader_vfs = host->shader_files;
    options.shader_cache = host->shader_cache;
    options.shader_library_only = !tb_setting_boolean(host->engine->shaders.runtime_compile);
    tb_engine_settings_device_options(host->engine, &options.device);
    if (tb_renderer_create(&options, &host->renderer, &error) != TB_RHI_OK)
    {
        tb_host_failed(host->options, "no renderer: %s; --renderer=null runs without drawing",
                       error.message);
        return EXIT_FAILURE;
    }
    /* What `graphics.upscaler` names, where the machine has it. */
    (void)tb_renderer_add_upscaler(host->renderer, tb_upscaler_dlss());
    (void)tb_renderer_add_upscaler(host->renderer, tb_upscaler_metalfx());
    (void)tb_renderer_add_latency_reducer(host->renderer, tb_latency_reflex());
    (void)tb_renderer_add_frame_generator(host->renderer, tb_frame_generator_dlss());
    tb_renderer_force_cpu_skinning(host->renderer, host->options->launch.cpu_skinning);
    tb_rhi_device_info_of(tb_renderer_device(host->renderer), &info);
    host->backend = info.backend;
    host->vsync_version = tb_setting_version(host->engine->display.vsync);
    (void)tb_fmt_print("%s: drawing with %s on %s\n", host->options->name,
                       tb_rhi_backend_name(info.backend), info.adapter);
    return EXIT_SUCCESS;
}

/* Begin with a picture the GPU can hold a rate with, until the player chooses. */
static void tb_host_begin_preset(const tb_host *host)
{
    tb_rhi_device_info info = TB_ZERO;
    tb_window_state state = TB_ZERO;
    size_t preset = TB_GRAPHICS_PRESET_COUNT;

    if (host->options->no_device_preset || host->renderer == NULL)
    {
        return;
    }
    tb_rhi_device_info_of(tb_renderer_device(host->renderer), &info);
    preset = tb_graphics_preset_for_device(&info);
    if (preset == TB_GRAPHICS_PRESET_COUNT)
    {
        return;
    }
    tb_window_state_of(host->window, &state);
    tb_graphics_preset_begin(&tb_graphics_presets(NULL)[preset], host->engine, &info,
                             state.display < host->display_count
                                 ? host->displays[state.display].refresh_millihertz
                                 : 0u);
}

static int tb_host_open_shell(tb_host *host)
{
    char error[TB_HOST_SHELL_ERROR_CAPACITY] = {0};
    const tb_host_options *const options = host->options;

    host->content = tb_host_content(options);
    if (host->content == NULL)
    {
        return EXIT_FAILURE;
    }
    host->catalog = tb_font_catalog_create(NULL);
    host->display_count = tb_window_system_display_count(host->system);
    if (host->display_count > TB_HOST_MOST_DISPLAYS)
    {
        host->display_count = TB_HOST_MOST_DISPLAYS;
    }
    for (size_t index = 0; index < host->display_count; index++)
    {
        tb_window_system_display(host->system, index, &host->displays[index]);
    }
    tb_host_begin_preset(host);
    const tb_host_shell_options shell = {
        .name = options->name,
        .title = options->title,
        .content = host->content,
        .catalog = host->catalog,
        .settings = options->settings,
        .engine = host->engine,
        .renderer = host->renderer,
        .window_system = host->system,
        .adapter = options->software ? TB_RHI_ADAPTER_SOFTWARE : TB_RHI_ADAPTER_HIGH_PERFORMANCE,
        .shader_files = host->shader_files,
        .player_path = options->player_path,
        .displays = host->displays,
        .display_count = host->display_count,
        .entries = options->entries,
        .entry_count = options->entry_count,
        .alone = options->direct,
        .categories = options->categories,
        .category_count = options->category_count,
        .callbacks = {.play = tb_host_on_play,
                      .resume = tb_host_on_resume,
                      .return_home = tb_host_on_return_home,
                      .exit = tb_host_on_exit,
                      .user = host},
        .watch = options->developer,
        .trace = options->trace};
    host->shell = tb_host_shell_create(&shell, error);
    if (host->shell == NULL)
    {
        tb_host_failed(host->options, "the home screen cannot be built: %s", error);
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}

static uint64_t tb_host_fixed_now(void *context)
{
    const tb_host_fixed_clock *const clock = (const tb_host_fixed_clock *)context;

    return clock->now;
}

static void tb_host_fixed_wait_until(void *context, uint64_t nanoseconds)
{
    /* The fixed clock never waits: its frames run as fast as they can. */
    (void)context;
    (void)nanoseconds;
}

/* The game loop, which gathers input and opens the gamepads; the shell's
 * GUI navigates by its `ui` actions. */
static void tb_host_open_loop(tb_host *host)
{
    const double rate = (double)tb_setting_integer(host->engine->engine.tick_rate);
    const tb_game_clock fixed = {.now = tb_host_fixed_now,
                                 .wait_until = tb_host_fixed_wait_until,
                                 .context = &host->fixed_clock};

    host->fixed_clock.step = (uint64_t)(TB_HOST_NANOSECONDS / (rate > 0.0 ? rate : 60.0));
    if (host->options->fixed_clock && host->renderer != NULL)
    {
        tb_renderer_set_frame_seconds(
            host->renderer, (float)((double)host->fixed_clock.step / TB_HOST_NANOSECONDS));
    }
    host->loop =
        tb_game_loop_create(TB_TEMPORARY(tb_game_loop_options, .system = host->system,
                                         .window = host->window, .settings = host->engine,
                                         .callbacks = {.begin = tb_host_on_begin,
                                                       .tick = tb_host_on_tick,
                                                       .frame = tb_host_on_frame,
                                                       .event = tb_host_on_event,
                                                       .gamepad = tb_host_on_gamepad,
                                                       .context = host},
                                         .clock = host->options->fixed_clock ? &fixed : NULL));
    host->gamepads = tb_game_loop_gamepads(host->loop);
    if (host->options->navigate == NULL)
    {
        tb_host_input_attach(&host->input, host->loop, tb_host_shell_gui(host->shell));
    }
}

static void tb_host_open_scenes(tb_host *host)
{
    char files[TB_HOST_PATH_CAPACITY] = {0};

    if (host->options->content_directory != NULL)
    {
        (void)tb_fmt_buffer(files, sizeof(files), "%s/%s", host->options->content_directory,
                            TB_HOST_FILES_DIRECTORY);
        (void)tb_host_files(files, host->files_directory);
    }
    const tb_host_context_desc context = {
        .name = host->options->name,
        .renderer = host->renderer,
        .system = host->system,
        .window = host->window,
        .settings = host->options->settings,
        .engine = host->engine,
        .gamepads = host->gamepads,
        .fonts = host->catalog,
        .files_directory = host->files_directory[0] != '\0' ? host->files_directory : NULL,
        .archive = host->options->archive,
        .launch = host->options->launch,
        .audio = host->options->audio};
    host->context = tb_host_context_create(&context);
    host->director = tb_host_director_create(
        TB_TEMPORARY(tb_host_director_options, .context = host->context,
                     .fade_seconds = tb_host_fade_seconds(host), .ease = tb_host_fade_ease(host),
                     .trace = tb_host_trace, .user = host));
    host->fade_version = tb_setting_version(host->options->host->fade_seconds) +
                         tb_setting_version(host->options->host->fade_easing);
}

static void tb_host_close(tb_host *host)
{
    if (host->renderer != NULL)
    {
        (void)tb_rhi_wait_idle(tb_renderer_device(host->renderer));
    }
    /* The scene leaves, and the GUI lets go of the loop's input, before the
     * loop and its gamepads go. */
    tb_host_director_destroy(host->director);
    tb_host_context_destroy(host->context);
    tb_host_input_detach(&host->input);
    tb_game_loop_destroy(host->loop);
    tb_host_shell_destroy(host->shell, host->renderer);
    tb_font_catalog_destroy(host->catalog);
    tb_vfs_destroy(host->content);
    tb_renderer_destroy(host->renderer);
    tb_vfs_destroy(host->shader_files);
    tb_shader_cache_close(host->shader_cache);
    tb_window_destroy(host->window);
    tb_window_system_close(host->system);
}

static const tb_host_entry *tb_host_find(const tb_host_options *options, const char *name)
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

static int tb_host_open(tb_host *host)
{
    tb_window_options window = {0};
    tb_window_error error = TB_WINDOW_ERROR_INIT;

    if (tb_window_system_open(NULL, &host->system, &error) != TB_WINDOW_OK)
    {
        tb_host_failed(host->options, "no window: %s", error.message);
        return EXIT_FAILURE;
    }
    tb_engine_settings_window_options(
        host->engine, host->options->title != NULL ? host->options->title : host->options->name,
        &window);
    /* coverage-off: only a system out of resources refuses a window */
    if (tb_window_create(host->system, &window, &host->window, &error) != TB_WINDOW_OK)
    {
        tb_host_failed(host->options, "the window could not be made: %s", error.message);
        return EXIT_FAILURE;
    }
    /* coverage-on */
    if (tb_host_open_renderer(host) != EXIT_SUCCESS || tb_host_open_shell(host) != EXIT_SUCCESS)
    {
        return EXIT_FAILURE;
    }
    tb_host_open_loop(host);
    tb_host_open_scenes(host);
    return EXIT_SUCCESS;
}

int tb_host_run(const tb_host_options *options)
{
    tb_host *const host = (tb_host *)tb_calloc(1, sizeof(*host));
    int status = EXIT_SUCCESS;

    /* Every field the options call required, so that what a context hands
     * on (tb_host_context_settings()) is never NULL. */
    TB_ASSERT(options != NULL);
    TB_ASSERT(options->name != NULL);
    TB_ASSERT(options->content_directory != NULL || options->archive != NULL);
    TB_ASSERT(options->settings != NULL && options->engine != NULL && options->host != NULL);
    host->options = options;
    host->engine = options->engine;
    host->status = EXIT_SUCCESS;
    if (options->direct && options->start == NULL)
    {
        (void)tb_fmt_print_error("%s: error: no demo to play\n", host->options->name);
        tb_free(host);
        return TB_CLI_EXIT_USAGE;
    }
    if (options->start != NULL)
    {
        host->start = tb_host_find(options, options->start);
        if (host->start == NULL)
        {
            (void)tb_fmt_print_error("%s: error: no demo is named %s; `%s demos` names them\n",
                                     options->name, options->start, options->name);
            tb_free(host);
            return TB_CLI_EXIT_USAGE;
        }
    }
    if (options->navigate != NULL && !tb_host_read_navigation(host, options->navigate))
    {
        tb_free(host);
        return TB_CLI_EXIT_USAGE;
    }
    status = tb_host_open(host);
    if (status == EXIT_SUCCESS)
    {
        tb_game_loop_run(host->loop);
        status = host->status;
    }
    tb_host_close(host);
    tb_free(host);
    return status;
}

int tb_host_check_content(const tb_host_options *options)
{
    tb_host_shell_options shell = TB_ZERO;
    tb_host_shell *made = NULL;
    tb_vfs *const content = tb_host_content(options);
    tb_font_catalog *const catalog = tb_font_catalog_create(NULL);
    char error[TB_HOST_SHELL_ERROR_CAPACITY] = {0};
    int status = EXIT_SUCCESS;

    if (content == NULL)
    {
        status = EXIT_FAILURE;
        goto cleanup;
    }
    if (tb_font_catalog_count(catalog) == 0)
    {
        (void)tb_fmt_print("content: not built; this build of the runtime carries no fonts\n");
        goto cleanup;
    }
    shell = TB_LITERAL(tb_host_shell_options){.name = options->name,
                                              .content = content,
                                              .catalog = catalog,
                                              .settings = options->settings,
                                              .engine = options->engine,
                                              .entries = options->entries,
                                              .entry_count = options->entry_count,
                                              .alone = options->direct,
                                              .categories = options->categories,
                                              .category_count = options->category_count};
    made = tb_host_shell_create(&shell, error);
    if (made == NULL)
    {
        tb_host_failed(options, "the home screen cannot be built: %s", error);
        status = EXIT_FAILURE;
        goto cleanup;
    }
    tb_host_shell_destroy(made, NULL);
    (void)tb_fmt_print("content: the home, pause and options screens build\n");

cleanup:
    tb_font_catalog_destroy(catalog);
    tb_vfs_destroy(content);
    return status;
}
