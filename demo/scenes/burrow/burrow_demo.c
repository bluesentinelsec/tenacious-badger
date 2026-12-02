/* Burrow in badger: the game of the burrow_game library, the same room,
 * player, controls and HUD as the burrow executable plays, run through the
 * host's scene interface instead of a game loop of its own.
 *
 * The host's shell replaces Burrow's menus: there is no main menu, the game
 * plays as it enters, and Escape or Start pauses into the host's pause menu,
 * whose Options are the engine's options menu over the host's settings, the
 * mouse's sensitivity, the field of view and the renderer among them. While
 * the host pauses, the mouse is free; it is held again on resuming.
 *
 * Burrow's controls are its gameplay context, loaded from the demo's files
 * into an input of the scene's own, which the scene feeds with the window's
 * events and the gamepads' states and ticks at the simulation's rate, as the
 * executable's game loop does for it. The host's input keeps the `ui`
 * actions its shell navigates by. */
#include "badger/host.h"

#include "badger/first_person.h"
#include "burrow_controls.h"
#include "burrow_hud.h"
#include "burrow_room.h"
#include "burrow_scene.h"

#include "badger/input.h"
#include "badger/memory.h"

/* What is behind the sky, as the executable has it. */
static const tb_vec4 burrow_demo_clear = {0.35f, 0.42f, 0.52f, 1.0f};

typedef struct burrow_demo
{
    const burrow_room *room;
    burrow_scene *scene;
    burrow_hud *hud;
    /* The scene's input, holding Burrow's actions and gameplay context. */
    tb_input *input;
    burrow_controls controls;
    tb_first_person player;
    tb_camera camera;
} burrow_demo;

/* Hold the mouse for looking, or let it go, as the executable does. Where
 * the system cannot hold it, the view does not turn, and the HUD asks for a
 * click. */
static void burrow_demo_capture_mouse(tb_host_context *context, burrow_demo *demo, bool captured)
{
    tb_window *const window = tb_host_context_window(context);
    tb_window_result result = TB_WINDOW_UNAVAILABLE;

    if (window != NULL)
    {
        result = tb_window_set_relative_mouse(window, captured, NULL);
    }
    demo->player.captured = captured && result == TB_WINDOW_OK;
}

/* Every key and button the scene's input holds is let go, as when the
 * window loses the focus: the events of a pause do not reach the scene, so
 * a key released then would otherwise stay held. */
static void burrow_demo_let_go(burrow_demo *demo)
{
    const tb_window_event unfocused = {.type = TB_WINDOW_EVENT_FOCUS_LOST};

    (void)tb_input_feed_window_event(demo->input, &unfocused);
    tb_first_person_let_go(&demo->player);
}

static bool burrow_demo_create(tb_host_context *context, void **state)
{
    burrow_demo *const demo = tb_calloc(1, sizeof(*demo));
    char error[BURROW_CONTROLS_ERROR_CAPACITY] = {0};

    *state = demo;
    demo->room = burrow_room_graybox();
    demo->input = tb_input_create(NULL);
    tb_input_follow_settings(demo->input, tb_host_context_engine_settings(context));
    for (size_t slot = 0; slot < TB_GAMEPAD_SLOT_COUNT; slot++)
    {
        tb_input_assign_device(demo->input, TB_INPUT_DEVICE_GAMEPAD(slot), 0);
    }
    if (!burrow_controls_open(&demo->controls, demo->input, tb_host_context_files(context), error))
    {
        tb_host_context_log(context, "no controls: %s", error);
        return false;
    }
    demo->scene = burrow_scene_create(tb_host_context_renderer(context), demo->room);
    demo->hud = burrow_hud_create();
    demo->player = tb_first_person_spawn(demo->room->spawn, demo->room->spawn_yaw);
    demo->camera = tb_camera_perspective(tb_first_person_vertical_fov((float)tb_setting_number(
        tb_host_context_engine_settings(context)->graphics.field_of_view)));
    return true;
}

static void burrow_demo_enter(tb_host_context *context, void *state)
{
    burrow_demo *const demo = state;

    tb_host_context_set_clear(context, burrow_demo_clear);
    burrow_controls_set_playing(&demo->controls, true);
    burrow_demo_capture_mouse(context, demo, true);
    tb_host_context_log(context, "playing; the mouse is %s",
                        demo->player.captured ? "held" : "free");
}

/* A tick: the gamepads' states and the actions of the tick, then the player
 * flies as they ask. Burrow's own pause action is the host's to take, as
 * `ui_menu`, so it is passed over here. */
static void burrow_demo_tick(tb_host_context *context, void *state, const tb_host_time *time)
{
    burrow_demo *const demo = state;
    tb_gamepad_system *const gamepads = tb_host_context_gamepads(context);

    for (size_t slot = 0; gamepads != NULL && slot < TB_GAMEPAD_SLOT_COUNT; slot++)
    {
        tb_gamepad_state pad = {0};
        tb_gamepad_get_state(gamepads, slot, &pad);
        tb_input_feed_gamepad(demo->input, TB_INPUT_DEVICE_GAMEPAD(slot), &pad);
    }
    tb_input_tick(demo->input, time->tick_seconds);
    burrow_controls_read(&demo->controls, &demo->player.intent);
    demo->player.intent.pause = false;
    tb_first_person_tick(&demo->player, time->tick_seconds);
}

/* The eye between the last two ticks, at the field of view the options
 * set. */
static void burrow_demo_update(tb_host_context *context, void *state, const tb_host_time *time)
{
    burrow_demo *const demo = state;
    const tb_engine_settings *const engine = tb_host_context_engine_settings(context);

    burrow_hud_count_frame(demo->hud, time->frame_seconds);
    demo->camera.vertical_fov =
        tb_first_person_vertical_fov((float)tb_setting_number(engine->graphics.field_of_view));
    demo->camera.position = tb_first_person_eye(&demo->player, time->alpha);
    demo->camera.orientation = tb_first_person_orientation(demo->player.yaw, demo->player.pitch);
    tb_host_context_set_camera(context, &demo->camera);
}

static void burrow_demo_draw(tb_host_context *context, void *state, const tb_host_time *time)
{
    burrow_demo *const demo = state;
    tb_renderer *const renderer = tb_host_context_renderer(context);

    burrow_scene_draw(demo->scene, renderer);
    if (!time->paused)
    {
        burrow_hud_draw(demo->hud, renderer, tb_host_context_engine_settings(context),
                        demo->player.captured, true);
    }
}

/* A window event while playing: the keys and buttons for the controls, and
 * the mouse for looking. A click holds the mouse again. */
static bool burrow_demo_event(tb_host_context *context, void *state, const tb_window_event *event)
{
    burrow_demo *const demo = state;
    const tb_first_person_look_options look =
        tb_first_person_look_from_settings(tb_host_context_engine_settings(context));
    tb_first_person_mouse request = TB_FIRST_PERSON_MOUSE_KEEP;

    (void)tb_input_feed_window_event(demo->input, event);
    const bool taken = tb_first_person_event(&demo->player, event, &look, &request);
    if (request != TB_FIRST_PERSON_MOUSE_KEEP)
    {
        burrow_demo_capture_mouse(context, demo, request == TB_FIRST_PERSON_MOUSE_CAPTURE);
    }
    return taken;
}

static void burrow_demo_pause(tb_host_context *context, void *state)
{
    burrow_demo *const demo = state;

    burrow_demo_let_go(demo);
    burrow_controls_set_playing(&demo->controls, false);
    burrow_demo_capture_mouse(context, demo, false);
    tb_host_context_log(context, "paused; the mouse is free");
}

static void burrow_demo_resume(tb_host_context *context, void *state)
{
    burrow_demo *const demo = state;

    burrow_controls_set_playing(&demo->controls, true);
    burrow_demo_capture_mouse(context, demo, true);
    tb_host_context_log(context, "playing; the mouse is %s",
                        demo->player.captured ? "held" : "free");
}

/* The room's meshes and materials are the renderer's to rebuild on another
 * backend, from their descriptions; the scene keeps its handles. */
static void burrow_demo_settings_changed(tb_host_context *context, void *state, uint32_t changes)
{
    tb_rhi_device_info info = {0};

    (void)state;
    if ((changes & TB_HOST_CHANGE_RENDERER) == 0)
    {
        return;
    }
    tb_rhi_device_info_of(tb_renderer_device(tb_host_context_renderer(context)), &info);
    tb_host_context_log(context, "drawing with %s", tb_rhi_backend_name(info.backend));
}

static void burrow_demo_leave(tb_host_context *context, void *state)
{
    burrow_demo *const demo = state;

    burrow_demo_let_go(demo);
    burrow_demo_capture_mouse(context, demo, false);
}

static void burrow_demo_destroy(tb_host_context *context, void *state)
{
    burrow_demo *const demo = state;
    tb_renderer *const renderer = tb_host_context_renderer(context);

    if (demo == NULL)
    {
        return;
    }
    burrow_hud_destroy(demo->hud, renderer);
    burrow_scene_destroy(demo->scene, renderer);
    tb_input_destroy(demo->input);
    tb_free(demo);
}

const tb_host_scene demo_scene_burrow = {.create = burrow_demo_create,
                                         .enter = burrow_demo_enter,
                                         .tick = burrow_demo_tick,
                                         .update = burrow_demo_update,
                                         .draw = burrow_demo_draw,
                                         .event = burrow_demo_event,
                                         .pause = burrow_demo_pause,
                                         .resume = burrow_demo_resume,
                                         .settings_changed = burrow_demo_settings_changed,
                                         .leave = burrow_demo_leave,
                                         .destroy = burrow_demo_destroy};
