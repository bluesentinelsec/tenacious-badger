/* Burrow's game: a window as the settings describe it, a renderer on it,
 * the menus, and the game loop, which flies the player through the graybox
 * room at its fixed ticks and draws the room, the HUD, and the menus
 * between them. Without a window the same loop runs the player, and draws
 * nothing. */
#include "burrow_game.h"

#include "burrow_controls.h"
#include "burrow_hud.h"
#include "burrow_menus.h"
#include "burrow_player.h"
#include "burrow_room.h"
#include "burrow_scene.h"

#include "badger/canvas.h"
#include "badger/cli.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/game_loop.h"
#include "badger/hash.h"
#include "badger/material.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/renderer.h"
#include "badger/settings.h"
#include "badger/shader_cache.h"
#include "badger/str.h"
#include "badger/vfs.h"
#include "badger/window.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

#define BURROW_TITLE "Burrow"

/* Bytes enough for the directories Burrow finds its files in. */
#define BURROW_PATH_CAPACITY 4096

/* Where a macOS bundle keeps its resources, from its executable's
 * directory, Contents/MacOS. */
#define BURROW_BUNDLE_RESOURCES "../Resources"

/* Bytes of a word of a script of navigation. */
#define BURROW_WORD_CAPACITY 32

/* The most displays the options name. */
#define BURROW_MOST_DISPLAYS 16

/* The canvas layer of the shade over the room while a menu shows: under
 * the menus' (TB_GUI_DEFAULT_LAYER). */
#define BURROW_SHADE_LAYER 40

/* How much the shade darkens the room behind the main menu, which moves
 * behind it, against the room frozen behind the others. */
#define BURROW_MAIN_SHADE 0.35f

/* What is behind the sky, which covers it: seen only where the device draws
 * no sky. */
static const tb_vec4 burrow_clear = {0.35f, 0.42f, 0.52f, 1.0f};

/* The shade over the room while a menu shows. */
static const tb_vec4 burrow_shade = {0.02f, 0.02f, 0.03f, 0.55f};

/* What runs while Burrow plays. */
typedef struct burrow_game
{
    const burrow_settings *loaded;
    const tb_engine_settings *engine;
    const burrow_room *room;
    tb_window_system *system;      /* NULL without a window. */
    tb_window *window;             /* NULL without a window. */
    tb_renderer *renderer;         /* NULL without a window. */
    tb_shader_cache *shader_cache; /* The user's; NULL for none. */
    burrow_scene *scene;
    burrow_hud *hud;
    tb_game_loop *loop;
    /* The input the loop feeds and ticks, which outlives the loop for the
     * menus that navigate by it; Burrow's controls in it, when its file
     * loaded; and where the player's rebinds are saved, or "". */
    tb_input *input;
    burrow_controls controls;
    bool has_controls;
    char bindings_path[BURROW_PATH_CAPACITY];
    burrow_player player;
    tb_camera camera;
    uint64_t vsync_version; /* Of display.vsync, when the renderer last took it. */
    int status;
    bool developer;
    const char *switch_on_pause;
    bool recreate_on_pause;
    tb_rhi_adapter_preference adapter;
    bool stage_scene_on_pause;
    bool lose_device_on_pause;
    /* The menus, and what they are made with; NULL menus where they could
     * not be made, and the game plays without them. */
    burrow_menus *menus;
    tb_vfs *content;
    tb_font_catalog *catalog;
    tb_theme *theme;
    tb_display displays[BURROW_MOST_DISPLAYS];
    size_t display_count;
    burrow_screen screen; /* The screen the game last acted on. */
    double orbit_seconds; /* The main menu's camera, since it last showed. */
    /* A test's navigation, one action a frame. */
    tb_gui_nav navigation[BURROW_MOST_NAVIGATION];
    size_t navigation_count;
    size_t navigation_next;
} burrow_game;

/* A tick: the player does as the tick's actions ask, and Pause, Escape or
 * Start, opens the pause menu. */
static void burrow_tick(void *context, const tb_game_time *time)
{
    burrow_game *const game = context;

    if (game->has_controls)
    {
        burrow_controls_read(&game->controls, &game->player.intent);
    }
    if (game->player.intent.pause && game->menus != NULL &&
        burrow_menus_state(game->menus)->screen == BURROW_SCREEN_PLAYING)
    {
        (void)burrow_menus_choose(game->menus, BURROW_CHOICE_PAUSE);
        burrow_player_let_go(&game->player);
        return;
    }
    burrow_player_tick(&game->player, time->tick_seconds);
}

/* Capture the mouse for looking, or let it go. Where the system cannot
 * capture it, the view does not turn, and the HUD keeps asking for a
 * click. */
static void burrow_capture_mouse(burrow_game *game, bool captured)
{
    const tb_window_result result = tb_window_set_relative_mouse(game->window, captured, NULL);

    game->player.captured = captured && result == TB_WINDOW_OK;
}

/* An event while the menus are there: a menu shown takes it; while
 * playing, the window losing the focus pauses, and Escape, which pauses as
 * an action at the next tick, is not the loop's to quit by. */
static bool burrow_menus_take(burrow_game *game, const tb_window_event *event, bool *taken)
{
    const tb_window_event_type type = event->type;

    if (type == TB_WINDOW_EVENT_FOCUS_LOST)
    {
        burrow_player_let_go(&game->player);
    }
    if (burrow_menus_state(game->menus)->screen != BURROW_SCREEN_PLAYING)
    {
        *taken = burrow_menus_event(game->menus, event);
        return true;
    }
    /* The window losing the focus pauses as `gameplay.pause_when_unfocused`
     * says, as the game loop pauses the world. */
    const bool unfocused = type == TB_WINDOW_EVENT_FOCUS_LOST &&
                           tb_setting_boolean(game->engine->gameplay.pause_when_unfocused);
    if (unfocused)
    {
        (void)burrow_menus_choose(game->menus, BURROW_CHOICE_PAUSE);
        return true;
    }
    if (type == TB_WINDOW_EVENT_KEY_DOWN && event->key == TB_KEY_ESCAPE)
    {
        /* Without the controls, Escape pauses here. */
        if (!game->has_controls)
        {
            (void)burrow_menus_choose(game->menus, BURROW_CHOICE_PAUSE);
        }
        *taken = true;
        return true;
    }
    return false;
}

static bool burrow_event(void *context, const tb_window_event *event)
{
    burrow_game *const game = context;
    const burrow_look_options look = {
        .sensitivity = (float)tb_setting_number(game->engine->controls.mouse_sensitivity),
        .invert_y = tb_setting_boolean(game->engine->controls.mouse_invert_y)};
    burrow_mouse_request request = BURROW_MOUSE_KEEP;
    bool taken = false;

    if (game->menus != NULL && burrow_menus_take(game, event, &taken))
    {
        return taken;
    }
    taken = burrow_player_event(&game->player, event, &look, &request);
    if (request != BURROW_MOUSE_KEEP)
    {
        burrow_capture_mouse(game, request == BURROW_MOUSE_CAPTURE);
    }
    return taken;
}

/* Settings the renderer and the camera take as they change; the game loop
 * applies the window's. */
static void burrow_apply_settings(burrow_game *game)
{
    const uint64_t vsync = tb_setting_version(game->engine->display.vsync);
    const float fov = (float)tb_setting_number(game->engine->graphics.field_of_view);

    if (vsync != game->vsync_version)
    {
        tb_renderer_set_vsync(game->renderer, tb_setting_choice(game->engine->display.vsync) != 0);
        game->vsync_version = vsync;
    }
    tb_renderer_set_anisotropy(game->renderer, tb_engine_settings_anisotropy(game->engine));
    game->camera.vertical_fov = burrow_vertical_fov(fov);
    /* The display policy, from Burrow's default file, and the player's
     * aspect ratio. */
    tb_viewport_policy policy = TB_VIEWPORT_POLICY_INIT;
    tb_viewport_policy_from_settings(game->engine, &policy);
    tb_renderer_set_viewport_policy(game->renderer, &policy,
                                    tb_viewport_aspect_ratio_from_settings(game->engine));
}

/* ---------------------------------------------------------------------------
 * The menus' screens, as the game follows them.
 * ------------------------------------------------------------------------- */

/* Act on the screen the menus moved to: the mouse is the player's only
 * while playing, the world moves only then, and a game left for the main
 * menu starts afresh. */
static void burrow_follow_menus(burrow_game *game)
{
    const burrow_menu *const menu = burrow_menus_state(game->menus);

    if (menu->quitting)
    {
        tb_game_loop_quit(game->loop);
        return;
    }
    if (menu->screen == game->screen)
    {
        return;
    }
    game->screen = menu->screen;
    tb_game_loop_set_paused(game->loop, !burrow_menu_simulates(menu));
    burrow_player_let_go(&game->player);
    if (game->has_controls)
    {
        burrow_controls_set_playing(&game->controls, menu->screen == BURROW_SCREEN_PLAYING);
    }
    burrow_capture_mouse(game, menu->screen == BURROW_SCREEN_PLAYING);
    if (menu->screen == BURROW_SCREEN_MAIN && !menu->in_game)
    {
        game->player = burrow_player_spawn(game->room->spawn, game->room->spawn_yaw);
        game->orbit_seconds = 0.0;
    }
}

/* A test's next action of navigation, one a frame. */
static void burrow_navigate(burrow_game *game)
{
    if (game->navigation_next >= game->navigation_count)
    {
        return;
    }
    const tb_gui_nav action = game->navigation[game->navigation_next];
    game->navigation_next++;
    if (action != TB_GUI_NAV_NONE)
    {
        burrow_menus_navigate(game->menus, action);
    }
}

static void burrow_update_menus(burrow_game *game, const tb_game_time *time)
{
    if (game->menus == NULL)
    {
        return;
    }
    burrow_navigate(game);
    const tb_viewport viewport = tb_renderer_viewport(game->renderer);
    burrow_menus_update(game->menus, &viewport, time->frame_seconds);
    burrow_follow_menus(game);
    if (game->screen != BURROW_SCREEN_PLAYING)
    {
        tb_window_set_cursor(game->window, burrow_menus_cursor(game->menus));
    }
}

/* Where the camera is: orbiting the room behind the main menu, or the
 * player's eye. */
static void burrow_place_camera(burrow_game *game, const tb_game_time *time)
{
    float yaw = game->player.yaw;
    float pitch = game->player.pitch;

    game->camera.position = burrow_player_eye(&game->player, time->alpha);
    if (game->menus != NULL && game->screen == BURROW_SCREEN_MAIN)
    {
        game->orbit_seconds += time->frame_seconds;
        burrow_orbit_view(game->orbit_seconds, &game->camera.position, &yaw, &pitch);
    }
    game->camera.orientation = burrow_view_orientation(yaw, pitch);
}

/* A shade over the room, under the menu shown, so that its text reads. */
static void burrow_draw_shade(burrow_game *game)
{
    const tb_canvas_view view = tb_canvas_view_logical(game->renderer);
    uint32_t width = 0;
    uint32_t height = 0;
    tb_vec4 shade = burrow_shade;

    if (!burrow_menus_state(game->menus)->in_game)
    {
        shade.w = BURROW_MAIN_SHADE;
    }
    tb_renderer_size(game->renderer, &width, &height);
    tb_canvas_set_view(game->renderer, &view);
    tb_canvas_set_layer(game->renderer, BURROW_SHADE_LAYER);
    tb_canvas_fill_rect(
        game->renderer,
        (tb_canvas_rect){0.0f, 0.0f, (float)width / view.scale, (float)height / view.scale}, shade);
}

static bool burrow_recover_device(burrow_game *game)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    if (tb_renderer_recover_device(game->renderer, &error) == TB_RHI_OK)
    {
        (void)tb_fmt_print("burrow: recovered graphics device from CPU scene data\n");
        return true;
    }
    (void)tb_fmt_print_error("burrow: graphics device recovery failed: %s\n", error.message);
    game->status = EXIT_FAILURE;
    tb_game_loop_quit(game->loop);
    return false;
}

static bool burrow_draw_frame(burrow_game *game)
{
    if (!tb_renderer_begin_frame(game->renderer, &game->camera, burrow_clear))
    {
        if (tb_rhi_wait(tb_renderer_device(game->renderer), 0) == TB_RHI_DEVICE_LOST)
        {
            (void)burrow_recover_device(game);
        }
        return false;
    }
    burrow_scene_draw(game->scene, game->renderer);
    if (game->menus == NULL || game->screen == BURROW_SCREEN_PLAYING)
    {
        burrow_hud_draw(game->hud, game->renderer, game->engine, game->player.captured,
                        game->menus != NULL);
    }
    else
    {
        burrow_draw_shade(game);
        burrow_menus_draw(game->menus, game->renderer);
    }
    if (tb_renderer_end_frame(game->renderer) == TB_RHI_DEVICE_LOST)
    {
        (void)burrow_recover_device(game);
        return false;
    }
    return game->status == EXIT_SUCCESS;
}

/* Own the reference pixels across drawable and device changes. Only the
 * paused-frame diagnostic takes these copies. */
typedef struct burrow_capture
{
    uint32_t width, height;
    uint8_t *pixels;
    uint64_t hash;
} burrow_capture;

static bool burrow_capture_scene(burrow_game *game, burrow_capture *capture)
{
    tb_renderer_capture_next_frame(game->renderer);
    if (!burrow_draw_frame(game))
    {
        return false;
    }
    const uint8_t *const pixels =
        tb_renderer_captured(game->renderer, &capture->width, &capture->height);
    if (pixels == NULL)
    {
        return false;
    }
    /* The renderer has allocated and packed these exact rows. */
    const size_t bytes = (size_t)capture->width * capture->height * 4;
    capture->hash = tb_hash_bytes(pixels, bytes);
    capture->pixels = tb_malloc(bytes);
    memcpy(capture->pixels, pixels, bytes);
    return true;
}

typedef struct burrow_pixel_difference
{
    size_t count, over_four;
    uint64_t total;
} burrow_pixel_difference;

static burrow_pixel_difference burrow_compare(const burrow_capture *a, const burrow_capture *b)
{
    burrow_pixel_difference diff = {0};
    if (a->width != b->width || a->height != b->height)
    {
        return diff;
    }
    diff.count = (size_t)a->width * a->height;
    for (size_t i = 0; i < diff.count; i++)
    {
        unsigned worst = 0;
        for (unsigned c = 0; c < 4; c++)
        {
            const unsigned change =
                (unsigned)abs((int)a->pixels[i * 4 + c] - (int)b->pixels[i * 4 + c]);
            diff.total += change;
            if (change > worst)
            {
                worst = change;
            }
        }
        diff.over_four += worst > 4;
    }
    return diff;
}

static bool burrow_switch_paused(burrow_game *game, const burrow_capture *reference,
                                 tb_rhi_error *error)
{
    tb_rhi_device_info original = {0};
    tb_rhi_device_info_of(tb_renderer_device(game->renderer), &original);
    const tb_setting *const choice = game->engine->graphics.renderer;
    const size_t index = tb_setting_find_choice(choice, game->switch_on_pause);
    if (index == tb_setting_choice_count(choice))
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message), "Unknown renderer %s",
                            game->switch_on_pause);
        return false;
    }
    tb_rhi_device_options options = {.adapter = game->adapter};
    tb_engine_settings_device_options(game->engine, &options);
    options.backend = (tb_rhi_backend)index;
    if (tb_renderer_switch_device(game->renderer, &options, game->content, error) != TB_RHI_OK)
    {
        return false;
    }
    burrow_capture middle = {0};
    bool matches = false;
    if (burrow_capture_scene(game, &middle))
    {
        const burrow_pixel_difference diff = burrow_compare(reference, &middle);
        matches = diff.count > 0 && diff.over_four <= diff.count / 200 &&
                  diff.total <= (uint64_t)diff.count * 4;
        (void)tb_fmt_print("burrow: drew paused scene with %s, frame %016" PRIx64
                           ", %zu of %zu pixels differ by over 4\n",
                           tb_rhi_backend_name(options.backend), middle.hash, diff.over_four,
                           diff.count);
    }
    tb_free(middle.pixels);
    options.backend = original.backend;
    if (tb_renderer_switch_device(game->renderer, &options, game->content, error) != TB_RHI_OK)
    {
        matches = false;
    }
    else if (!matches)
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message),
                            "Destination frame differs from the paused scene");
    }
    return matches;
}

static bool burrow_reset_paused_device(burrow_game *game, const burrow_capture *reference,
                                       tb_rhi_error *error)
{
    tb_rhi_device *const device = tb_renderer_device(game->renderer);
    if (game->switch_on_pause != NULL)
    {
        return burrow_switch_paused(game, reference, error);
    }
    if (game->stage_scene_on_pause)
    {
        tb_rhi_device_info info = {0};
        tb_rhi_device_info_of(device, &info);
        tb_rhi_device_options options = {.adapter = game->adapter};
        tb_engine_settings_device_options(game->engine, &options);
        options.backend = info.backend;
        options.bindless_resources = info.bindless_resources;
        options.bindless_samplers = 1;
        tb_rhi_device *staged = NULL;
        const tb_rhi_result probe =
            tb_renderer_stage_resources(game->renderer, &options, NULL, &staged, error);
        tb_rhi_device_destroy(staged);
        if (probe != TB_RHI_UNAVAILABLE)
        {
            return false;
        }
        options.bindless_samplers = info.bindless_samplers;
        if (tb_renderer_stage_resources(game->renderer, &options, NULL, &staged, error) !=
            TB_RHI_OK)
        {
            return false;
        }
        tb_rhi_device_destroy(staged);
        return true;
    }
    if (game->lose_device_on_pause)
    {
        tb_rhi_device_report_loss(device);
        return burrow_recover_device(game);
    }
    return tb_rhi_device_recreate(device, error) == TB_RHI_OK;
}

static void burrow_frame(void *context, const tb_game_time *time)
{
    burrow_game *const game = context;

    if (game->renderer == NULL)
    {
        return;
    }
    burrow_hud_count_frame(game->hud, time->frame_seconds);
    burrow_apply_settings(game);
    burrow_update_menus(game, time);
    burrow_place_camera(game, time);
    if (game->recreate_on_pause && game->screen == BURROW_SCREEN_PAUSE)
    {
        burrow_capture before = {0}, after = {0};
        tb_rhi_error error = TB_RHI_ERROR_INIT;
        /* Consecutive captures need identical projections and no temporal blending. */
        tb_renderer_quality saved = TB_RENDERER_QUALITY_INIT;
        tb_renderer_quality_of(game->renderer, &saved);
        tb_renderer_quality capture = saved;
        capture.temporal_aa = false;
        tb_renderer_set_quality(game->renderer, &capture);
        game->recreate_on_pause = false;
        if (burrow_capture_scene(game, &before) &&
            burrow_reset_paused_device(game, &before, &error) && burrow_capture_scene(game, &after))
        {
            (void)tb_fmt_print("burrow: %s; paused frame %016" PRIx64 " -> %016" PRIx64 "\n",
                               game->switch_on_pause != NULL ? "switched graphics device and back"
                               : game->stage_scene_on_pause
                                   ? "staged scene resources on a second device"
                                   : "recreated graphics device",
                               before.hash, after.hash);
            const burrow_pixel_difference diff = burrow_compare(&before, &after);
            bool matches = diff.count > 0 && diff.total == 0;
            tb_rhi_device_info info = {0};
            tb_rhi_device_info_of(tb_renderer_device(game->renderer), &info);
            if (game->switch_on_pause && info.backend == TB_RHI_BACKEND_OPENGL && info.software)
            {
                /* Apple's software GL varies even across draws on one context.
                 * Bound both raster-edge changes and aggregate channel error. */
                matches = diff.count > 0 && diff.over_four <= diff.count / 10000 &&
                          diff.total <= (uint64_t)diff.count / 5;
                (void)tb_fmt_print(
                    "burrow: restored software OpenGL, %zu of %zu pixels differ by over 4,"
                    " total channel error %" PRIu64 "\n",
                    diff.over_four, diff.count, diff.total);
            }
            if (!matches)
            {
                game->status = EXIT_FAILURE;
                tb_game_loop_quit(game->loop);
            }
        }
        else
        {
            (void)tb_fmt_print_error("burrow: paused renderer check failed: %s\n", error.message);
            game->status = EXIT_FAILURE;
            tb_game_loop_quit(game->loop);
        }
        tb_free(after.pixels);
        tb_free(before.pixels);
        tb_renderer_set_quality(game->renderer, &saved);
        return;
    }
    (void)burrow_draw_frame(game);
}

static void burrow_run_loop(burrow_game *game, tb_window_system *system)
{
    const tb_game_loop_callbacks callbacks = {
        .tick = burrow_tick, .frame = burrow_frame, .event = burrow_event, .context = game};

    game->loop = tb_game_loop_create(&(tb_game_loop_options){.system = system,
                                                             .window = game->window,
                                                             .settings = game->engine,
                                                             .callbacks = callbacks,
                                                             .input = game->input});
    if (game->menus != NULL)
    {
        /* The main menu: the world waits for Play. */
        tb_game_loop_set_paused(game->loop, true);
    }
    tb_game_loop_run(game->loop);
    tb_game_loop_destroy(game->loop);
    game->loop = NULL;
}

/* ---------------------------------------------------------------------------
 * Burrow's files: the shader libraries and the content.
 * ------------------------------------------------------------------------- */

/* Mount a directory, relative to the executable's, where Burrow's files may
 * be: one that is missing is passed over. */
static void burrow_mount_beside(tb_vfs *vfs, const char *executable, const char *relative,
                                int priority)
{
    const tb_path_style style = tb_fs_native_style();
    char joined[BURROW_PATH_CAPACITY] = {0};
    char normal[BURROW_PATH_CAPACITY] = {0};
    size_t required = 0;

    if (tb_path_join(style, (tb_path_view){executable, tb_str_length(executable)},
                     (tb_path_view){relative, tb_str_length(relative)}, joined, sizeof(joined),
                     &required) != TB_PATH_OK ||
        tb_path_normalize(style, (tb_path_view){joined, tb_str_length(joined)}, normal,
                          sizeof(normal), &required) != TB_PATH_OK)
    {
        return;
    }
    (void)tb_vfs_mount_directory(vfs, "", 0, normal, priority);
}

/* Burrow's files, as the build lays them out: beside the executable on
 * Windows and Linux, and in the bundle's Resources on macOS, mounted over
 * it. A developer build reads its content from the source tree first,
 * where an author edits it while the game runs. In a VFS for the caller to
 * destroy. */
static tb_vfs *burrow_files(bool developer)
{
    char executable[BURROW_PATH_CAPACITY] = {0};
    size_t required = 0;
    tb_vfs *const vfs = tb_vfs_create(NULL);

    if (tb_fs_get_location(TB_FS_EXECUTABLE, executable, sizeof(executable), &required) == TB_FS_OK)
    {
        burrow_mount_beside(vfs, executable, ".", 0);
        burrow_mount_beside(vfs, executable, BURROW_BUNDLE_RESOURCES, 1);
    }
#ifdef BURROW_SOURCE_CONTENT
    if (developer)
    {
        (void)tb_vfs_mount_directory(vfs, "", 0, BURROW_SOURCE_CONTENT, 2);
    }
#else
    (void)developer;
#endif
    return vfs;
}

/* Where the renderer finds the shader libraries the build writes,
 * Shaders/<backend>.tbsl, among Burrow's files. While shaders may be
 * compiled at run time, the user's shader cache keeps them between runs. */
static tb_vfs *burrow_shader_sources(burrow_game *game)
{
    char cache[BURROW_PATH_CAPACITY] = {0};

    if (tb_setting_boolean(game->engine->shaders.runtime_compile) &&
        tb_shader_cache_default_directory(cache, sizeof(cache)))
    {
        (void)tb_shader_cache_open(cache, &game->shader_cache);
    }
    return burrow_files(false);
}

/* ---------------------------------------------------------------------------
 * The menus.
 * ------------------------------------------------------------------------- */

/* The options for menus made from the game's content. */
static burrow_menus_options burrow_menus_options_of(burrow_game *game)
{
    return (burrow_menus_options){.content = game->content,
                                  .renderer = game->renderer,
                                  .adapter = game->adapter,
                                  .catalog = game->catalog,
                                  .settings = game->loaded->settings,
                                  .engine = game->engine,
                                  .player_path = game->loaded->player_path,
                                  .theme = game->theme,
                                  .displays = game->displays,
                                  .display_count = game->display_count,
                                  .watch = game->developer,
                                  .trace = game->navigation_count > 0,
                                  .controls = game->has_controls ? &game->controls : NULL,
                                  .system = game->system,
                                  .bindings_path =
                                      game->bindings_path[0] != '\0' ? game->bindings_path : NULL};
}

/* Make the menus, in the game theme; without them, the game plays at once,
 * as it did before it had menus. */
static void burrow_open_menus(burrow_game *game)
{
    char error[BURROW_MENUS_ERROR_CAPACITY] = {0};

    game->content = burrow_files(game->developer);
    game->catalog = tb_font_catalog_create(NULL);
    game->theme = tb_theme_create_game(game->renderer, TB_THEME_GAME_FANTASY);
    game->display_count = tb_window_system_display_count(game->system);
    if (game->display_count > BURROW_MOST_DISPLAYS)
    {
        game->display_count = BURROW_MOST_DISPLAYS;
    }
    for (size_t index = 0; index < game->display_count; index++)
    {
        tb_window_system_display(game->system, index, &game->displays[index]);
    }
    const burrow_menus_options options = burrow_menus_options_of(game);
    game->menus = burrow_menus_create(&options, error);
    if (game->menus == NULL)
    {
        (void)tb_fmt_print_error("burrow: no menus: %s; playing without them\n", error);
        return;
    }
    game->screen = burrow_menus_state(game->menus)->screen;
    if (game->has_controls)
    {
        burrow_controls_set_playing(&game->controls, game->screen == BURROW_SCREEN_PLAYING);
    }
    if (options.trace)
    {
        (void)tb_fmt_print("burrow: menu: %s\n", burrow_screen_name(game->screen));
    }
}

static void burrow_close_menus(burrow_game *game)
{
    burrow_menus_destroy(game->menus, game->renderer);
    game->menus = NULL;
    tb_theme_destroy(game->theme);
    game->theme = NULL;
    tb_font_catalog_destroy(game->catalog);
    game->catalog = NULL;
    tb_vfs_destroy(game->content);
    game->content = NULL;
}

/* Read a script of navigation: words joined by commas. */
static bool burrow_read_navigation(burrow_game *game, const char *script)
{
    const size_t length = tb_str_length(script);
    size_t start = 0;

    for (size_t at = 0; at <= length; at++)
    {
        if (at < length && script[at] != ',')
        {
            continue;
        }
        char word[BURROW_WORD_CAPACITY] = {0};
        const size_t size = at - start;
        tb_gui_nav action = TB_GUI_NAV_NONE;
        if (size >= sizeof(word) || game->navigation_count >= BURROW_MOST_NAVIGATION)
        {
            (void)tb_fmt_print_error("burrow: error: --navigate: too long\n");
            return false;
        }
        memcpy(word, script + start, size);
        if (!burrow_nav_named(word, &action))
        {
            (void)tb_fmt_print_error("burrow: error: --navigate: '%s' is not an action; the "
                                     "actions are up, down, left, right, accept, back, next, "
                                     "previous, tab_next, tab_previous, and wait\n",
                                     word);
            return false;
        }
        game->navigation[game->navigation_count] = action;
        game->navigation_count++;
        start = at + 1;
    }
    return true;
}

/* ---------------------------------------------------------------------------
 * The controls.
 * ------------------------------------------------------------------------- */

/* The input the loop feeds and ticks, with the engine's ui actions and
 * Burrow's controls from its content, and the player's rebinds from the
 * bindings file beside the settings. Without the controls' file, Burrow
 * plays on with the mouse alone, and says why. */
static void burrow_open_controls(burrow_game *game)
{
    char error[BURROW_CONTROLS_ERROR_CAPACITY] = {0};
    tb_input_file_error failure = {0};
    tb_vfs *const content = burrow_files(game->developer);

    game->input = tb_input_create(NULL);
    tb_input_follow_settings(game->input, game->engine);
    if (tb_input_load_ui(game->input, &failure) == TB_INPUT_FILE_OK &&
        burrow_controls_open(&game->controls, game->input, content, error))
    {
        game->has_controls = true;
    }
    else
    {
        (void)tb_fmt_print_error("burrow: no controls: %s\n",
                                 error[0] != '\0' ? error : failure.message);
    }
    tb_vfs_destroy(content);
    if (game->has_controls && game->loaded->player_path != NULL &&
        burrow_bindings_path(game->loaded->player_path, game->bindings_path,
                             sizeof(game->bindings_path)))
    {
        (void)burrow_controls_load_bindings(&game->controls, game->bindings_path);
    }
}

/* ---------------------------------------------------------------------------
 * The renderer and the window.
 * ------------------------------------------------------------------------- */

/* Make the renderer, and what it draws: the room, the HUD, and the menus. */
static int burrow_open_renderer(burrow_game *game)
{
    tb_renderer_options options = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_device_info info = {0};
    tb_vfs *const shaders = burrow_shader_sources(game);
    tb_rhi_result made = TB_RHI_OK;

    options.window = game->window;
    options.device.adapter = game->adapter;
    /* Compare the same quality tier on both sides of a diagnostic switch,
     * including when one driver rasterizes on the CPU. */
    if (game->switch_on_pause != NULL)
    {
        options.profile = TB_RENDERER_PROFILE_FULL;
    }
    options.vsync = tb_setting_choice(game->engine->display.vsync) != 0;
    options.anisotropy = tb_engine_settings_anisotropy(game->engine);
    options.shader_vfs = shaders;
    options.shader_cache = game->shader_cache;
    options.shader_library_only = !tb_setting_boolean(game->engine->shaders.runtime_compile);
    tb_engine_settings_device_options(game->engine, &options.device);
    made = tb_renderer_create(&options, &game->renderer, &error);
    tb_vfs_destroy(shaders);
    if (made != TB_RHI_OK)
    {
        (void)tb_fmt_print_error("burrow: error: no renderer: %s; --renderer=null runs without "
                                 "drawing\n",
                                 error.message);
        return EXIT_FAILURE;
    }
    tb_rhi_device_info_of(tb_renderer_device(game->renderer), &info);
    (void)tb_fmt_print("burrow: drawing with %s on %s\n", tb_rhi_backend_name(info.backend),
                       info.adapter);
    game->vsync_version = tb_setting_version(game->engine->display.vsync);
    game->camera = tb_camera_perspective(
        burrow_vertical_fov((float)tb_setting_number(game->engine->graphics.field_of_view)));
    game->scene = burrow_scene_create(game->renderer, game->room);
    game->hud = burrow_hud_create();
    burrow_open_menus(game);
    return EXIT_SUCCESS;
}

static void burrow_close_renderer(burrow_game *game)
{
    if (game->renderer == NULL)
    {
        return;
    }
    burrow_close_menus(game);
    burrow_hud_destroy(game->hud, game->renderer);
    burrow_scene_destroy(game->scene, game->renderer);
    tb_renderer_destroy(game->renderer);
    game->renderer = NULL;
}

static int burrow_play_windowed(burrow_game *game)
{
    tb_window_options options = {0};
    tb_window_error error = TB_WINDOW_ERROR_INIT;

    if (tb_window_system_open(NULL, &game->system, &error) != TB_WINDOW_OK)
    {
        (void)tb_fmt_print_error("burrow: error: no window: %s; --headless runs without one\n",
                                 error.message);
        return EXIT_FAILURE;
    }
    tb_engine_settings_window_options(game->engine, BURROW_TITLE, &options);
    /* coverage-off: only a system out of resources refuses a window */
    if (tb_window_create(game->system, &options, &game->window, &error) != TB_WINDOW_OK)
    {
        (void)tb_fmt_print_error("burrow: error: the window could not be made: %s\n",
                                 error.message);
        tb_window_system_close(game->system);
        return EXIT_FAILURE;
    }
    /* coverage-on */
    game->status = burrow_open_renderer(game);
    if (game->status == EXIT_SUCCESS)
    {
        /* Without menus, a shooter starts looking: the first click is not
         * needed. With them, the main menu has the mouse. */
        burrow_capture_mouse(game, game->menus == NULL);
        burrow_run_loop(game, game->system);
        burrow_capture_mouse(game, false);
    }
    burrow_close_renderer(game);
    tb_shader_cache_close(game->shader_cache);
    tb_window_destroy(game->window);
    tb_window_system_close(game->system);
    return game->status;
}

int burrow_play(const burrow_settings *loaded, const burrow_play_options *options)
{
    burrow_game *const game = tb_calloc(1, sizeof(*game));
    int status = EXIT_SUCCESS;

    game->loaded = loaded;
    game->engine = &loaded->engine;
    game->room = burrow_room_graybox();
    game->player = burrow_player_spawn(game->room->spawn, game->room->spawn_yaw);
    game->status = EXIT_SUCCESS;
    game->developer = options->developer;
    game->adapter = options->software ? TB_RHI_ADAPTER_SOFTWARE : TB_RHI_ADAPTER_HIGH_PERFORMANCE;
    game->switch_on_pause = options->switch_on_pause;
    game->recreate_on_pause = options->switch_on_pause != NULL || options->recreate_on_pause ||
                              options->lose_device_on_pause || options->stage_scene_on_pause;
    game->stage_scene_on_pause = options->stage_scene_on_pause;
    game->lose_device_on_pause = options->lose_device_on_pause;
    game->screen = BURROW_SCREEN_PLAYING;
    if (options->navigate != NULL && !burrow_read_navigation(game, options->navigate))
    {
        tb_free(game);
        return TB_CLI_EXIT_USAGE;
    }
    burrow_open_controls(game);
    if (options->headless)
    {
        burrow_run_loop(game, NULL);
        status = game->status;
    }
    else
    {
        status = burrow_play_windowed(game);
    }
    tb_input_destroy(game->input);
    tb_free(game);
    return status;
}

int burrow_check_content(const burrow_settings *loaded, bool developer)
{
    tb_vfs *const content = burrow_files(developer);
    tb_font_catalog *const catalog = tb_font_catalog_create(NULL);
    char error[BURROW_MENUS_ERROR_CAPACITY] = {0};
    int status = EXIT_SUCCESS;

    if (tb_font_catalog_count(catalog) > 0)
    {
        const burrow_menus_options options = {.content = content,
                                              .catalog = catalog,
                                              .settings = loaded->settings,
                                              .engine = &loaded->engine};
        burrow_menus *const menus = burrow_menus_create(&options, error);
        if (menus == NULL)
        {
            (void)tb_fmt_print_error("burrow: error: the menus cannot be built: %s\n", error);
            status = EXIT_FAILURE;
        }
        burrow_menus_destroy(menus, NULL);
    }
    tb_font_catalog_destroy(catalog);
    tb_vfs_destroy(content);
    return status;
}
