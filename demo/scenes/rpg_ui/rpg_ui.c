/* The RPG interface demo: a complete game interface made with the GUI,
 * over a scene of turning shapes that stands in for the game. Its game is
 * rpg_state, its screens rpg_screens; this file is the scene the studio
 * runs: it owns the GUI, lets the game's time pass, and turns the keyboard
 * and a gamepad into the interface's actions. A design of 1920 by 1080 is
 * fitted to whatever frame the window has, as the game profile does it. */
#include "badger/host_kit.h"

#include "badger/canvas.h"
#include "badger/fmt.h"
#include "badger/gamepad.h"
#include "badger/gui.h"
#include "badger/memory.h"
#include "badger/renderer.h"

#include "rpg_screens.h"

#include <math.h>
#include <stddef.h>

/* How far a stick is pushed before it is a direction, and how a direction
 * held repeats: after a wait, then steadily. */
#define RPG_STICK_PUSH 0.6f
#define RPG_REPEAT_WAIT 0.4
#define RPG_REPEAT_EVERY 0.12
/* Seconds between the things that happen to the hero by themselves. */
#define RPG_EVENT_EVERY 7.0
/* The longest step the game takes in a frame. */
#define RPG_LONGEST_STEP 0.1

typedef struct rpg_scene
{
    tb_host_kit *box;
    void *shapes; /* the kit's turning shapes: the game behind the interface */
    tb_ui_fonts fonts;
    tb_gui *gui;
    rpg_ui *ui;
    rpg_state state;
    uint32_t pad_buttons; /* the buttons down at the last frame */
    double pad_repeat;    /* seconds until a direction held is taken again */
    double seconds;
    double next_event;
    size_t event;
} rpg_scene;

/* What a button of a gamepad is, to the interface. */
static const struct
{
    tb_gamepad_button button;
    tb_gui_nav action;
} rpg_pad_actions[] = {{TB_GAMEPAD_BUTTON_DPAD_UP, TB_GUI_NAV_UP},
                       {TB_GAMEPAD_BUTTON_DPAD_DOWN, TB_GUI_NAV_DOWN},
                       {TB_GAMEPAD_BUTTON_DPAD_LEFT, TB_GUI_NAV_LEFT},
                       {TB_GAMEPAD_BUTTON_DPAD_RIGHT, TB_GUI_NAV_RIGHT},
                       {TB_GAMEPAD_BUTTON_SOUTH, TB_GUI_NAV_ACCEPT},
                       {TB_GAMEPAD_BUTTON_EAST, TB_GUI_NAV_BACK},
                       {TB_GAMEPAD_BUTTON_LEFT_SHOULDER, TB_GUI_NAV_TAB_PREVIOUS},
                       {TB_GAMEPAD_BUTTON_RIGHT_SHOULDER, TB_GUI_NAV_TAB_NEXT}};

#define RPG_PAD_DIRECTIONS 4

static uint32_t rpg_pad_bit(tb_gamepad_button button)
{
    return 1u << (uint32_t)button;
}

/* The buttons down on any gamepad, the left stick counted as a d-pad. */
static uint32_t rpg_pad_read(rpg_scene *scene)
{
    tb_gamepad_system *const pads = tb_host_context_gamepads(scene->box->context);
    uint32_t buttons = 0;

    if (pads == NULL)
    {
        return 0;
    }
    for (size_t slot = 0; slot < TB_GAMEPAD_SLOT_COUNT; slot++)
    {
        tb_gamepad_state pad = {0};
        tb_gamepad_get_state(pads, slot, &pad);
        if (!pad.connected)
        {
            continue;
        }
        buttons |= pad.buttons;
        if (pad.axes[TB_GAMEPAD_AXIS_LEFT_Y] > RPG_STICK_PUSH)
        {
            buttons |= rpg_pad_bit(TB_GAMEPAD_BUTTON_DPAD_UP);
        }
        if (pad.axes[TB_GAMEPAD_AXIS_LEFT_Y] < -RPG_STICK_PUSH)
        {
            buttons |= rpg_pad_bit(TB_GAMEPAD_BUTTON_DPAD_DOWN);
        }
        if (pad.axes[TB_GAMEPAD_AXIS_LEFT_X] < -RPG_STICK_PUSH)
        {
            buttons |= rpg_pad_bit(TB_GAMEPAD_BUTTON_DPAD_LEFT);
        }
        if (pad.axes[TB_GAMEPAD_AXIS_LEFT_X] > RPG_STICK_PUSH)
        {
            buttons |= rpg_pad_bit(TB_GAMEPAD_BUTTON_DPAD_RIGHT);
        }
    }
    return buttons;
}

/* A gamepad drives the interface by the GUI's actions: a button going down
 * is its action once, and a direction held is taken again and again. */
static void rpg_scene_pad(rpg_scene *scene, double seconds)
{
    const uint32_t buttons = rpg_pad_read(scene);
    const uint32_t went_down = buttons & ~scene->pad_buttons;
    bool held = false;

    for (size_t index = 0; index < sizeof(rpg_pad_actions) / sizeof(rpg_pad_actions[0]); index++)
    {
        const uint32_t bit = rpg_pad_bit(rpg_pad_actions[index].button);
        const bool direction = index < RPG_PAD_DIRECTIONS;
        bool act = (went_down & bit) != 0;
        if (direction && (buttons & bit) != 0)
        {
            if (act)
            {
                scene->pad_repeat = RPG_REPEAT_WAIT;
            }
            else if (!held && scene->pad_repeat <= 0.0)
            {
                scene->pad_repeat = RPG_REPEAT_EVERY;
                act = true;
            }
            held = true;
        }
        if (act)
        {
            tb_gui_feed_navigation(scene->gui, rpg_pad_actions[index].action);
        }
    }
    if (held)
    {
        scene->pad_repeat -= seconds;
    }
    /* The buttons that are the game's own, not the GUI's. */
    if ((went_down & rpg_pad_bit(TB_GAMEPAD_BUTTON_WEST)) != 0)
    {
        (void)rpg_ui_context(scene->ui);
    }
    if ((went_down & rpg_pad_bit(TB_GAMEPAD_BUTTON_NORTH)) != 0)
    {
        (void)rpg_ui_key(scene->ui, TB_KEY_I);
    }
    if ((went_down & rpg_pad_bit(TB_GAMEPAD_BUTTON_START)) != 0)
    {
        (void)rpg_ui_key(scene->ui, TB_KEY_M);
    }
    scene->pad_buttons = buttons;
}

/* What happens to the hero by itself, so that the display has something to
 * show: a blow, a find, a quest that moves on, the damp. */
static void rpg_scene_happen(rpg_scene *scene)
{
    rpg_state *const state = &scene->state;
    char text[96] = {0};

    switch (scene->event % 4)
    {
    case 0:
        state->health = fmaxf(state->health - 18.0f, 12.0f);
        rpg_ui_notify(scene->ui, "A marsh wolf bites: -18 health");
        break;
    case 1:
        (void)rpg_bag_add(state, RPG_ITEM_FEATHER, 1);
        rpg_ui_notify(scene->ui, "Found: Heron Feather");
        break;
    case 2:
        if (!rpg_quest_finished(state, 1))
        {
            (void)rpg_quest_advance(state, 1);
            (void)tb_fmt_buffer(text, sizeof(text), "%s: %d / %d", state->quests[1].title,
                                (int)state->quests[1].done, (int)state->quests[1].total);
            rpg_ui_notify(scene->ui, text);
        }
        break;
    default:
        state->effects[1].remaining = state->effects[1].duration;
        rpg_ui_notify(scene->ui, "The rain soaks through: Damp");
        break;
    }
    scene->event++;
}

static bool rpg_scene_create(tb_host_kit *box, void **state)
{
    rpg_scene *const scene = (rpg_scene *)tb_calloc(1, sizeof(*scene));
    tb_ui_theme palette = tb_ui_theme_dark();

    *state = scene;
    scene->box = box;
    scene->next_event = RPG_EVENT_EVERY * 0.5;
    rpg_state_init(&scene->state);
    (void)tb_host_kit_shapes_create(box, &scene->shapes);
    if (!tb_ui_fonts_open(box->catalog, NULL, &scene->fonts))
    {
        (void)tb_fmt_print("badger: rpg_ui: this build of the engine carries no fonts, so the "
                           "game has no interface\n");
        return true;
    }
    tb_ui_theme_set_fonts(&palette, &scene->fonts);
    scene->gui =
        tb_gui_create(TB_TEMPORARY(tb_gui_options, .theme = &palette, .catalog = box->catalog));
    scene->ui = rpg_ui_create(scene->gui, &scene->state);
    /* The player's interface scale, over the scale the screens are made at. */
    tb_gui_set_scale(scene->gui, RPG_UI_SCALE * (box->ui_scale > 0.0f ? box->ui_scale : 1.0f));
    return true;
}

static void rpg_scene_destroy(tb_host_kit *box, void *state)
{
    rpg_scene *const scene = (rpg_scene *)state;

    if (scene == NULL)
    {
        return;
    }
    tb_window_set_cursor(box->window, TB_CURSOR_ARROW);
    rpg_ui_destroy(scene->ui);
    if (scene->gui != NULL)
    {
        tb_gui_forget_fonts(scene->gui, box->renderer);
    }
    tb_gui_destroy(scene->gui);
    for (size_t font = 0; font < TB_UI_FONT_COUNT; font++)
    {
        if (scene->fonts.fonts[font] != NULL)
        {
            tb_canvas_forget_font(box->renderer, scene->fonts.fonts[font]);
        }
    }
    tb_ui_fonts_close(&scene->fonts);
    if (scene->shapes != NULL)
    {
        tb_host_kit_shapes_destroy(box, scene->shapes);
    }
    tb_free(scene);
}

static bool rpg_scene_event(tb_host_kit *box, void *state, const tb_window_event *event)
{
    rpg_scene *const scene = (rpg_scene *)state;
    const tb_window_event_type type = event->type;

    (void)box;
    if (scene->gui == NULL)
    {
        return false;
    }
    if (type == TB_WINDOW_EVENT_KEY_DOWN && !event->repeat && rpg_ui_key(scene->ui, event->key))
    {
        return true;
    }
    tb_gui_feed_event(scene->gui, event);
    if (type == TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN || type == TB_WINDOW_EVENT_MOUSE_WHEEL)
    {
        /* Through the display's quiet parts, the mouse is the game's. */
        return tb_gui_wants_mouse(scene->gui);
    }
    /* Escape is the host's, and pauses. */
    return type == TB_WINDOW_EVENT_KEY_DOWN && event->key != TB_KEY_ESCAPE;
}

static void rpg_scene_draw(tb_host_kit *box, void *state, const tb_host_kit_frame *frame)
{
    rpg_scene *const scene = (rpg_scene *)state;
    const double seconds =
        frame->delta_seconds < RPG_LONGEST_STEP ? frame->delta_seconds : RPG_LONGEST_STEP;
    const float around = (float)frame->seconds * 0.08f;
    const tb_vec3 eye = {sinf(around) * 9.0f, 3.4f, cosf(around) * 9.0f};

    /* The game: the kit's shapes, seen from a camera that walks round them. */
    (void)tb_camera_look_at(&box->camera, eye, TB_LITERAL(tb_vec3){0.0f, 0.9f, 0.0f});
    if (scene->shapes != NULL)
    {
        tb_host_kit_shapes_draw(box, scene->shapes, frame);
    }
    if (scene->gui == NULL)
    {
        return;
    }
    rpg_scene_pad(scene, seconds);
    /* The game's time stands still in the menus, as a paused game's does. */
    const rpg_screen shown = rpg_ui_screen(scene->ui);
    if (shown != RPG_SCREEN_MAIN && shown != RPG_SCREEN_SETTINGS && shown != RPG_SCREEN_SAVES)
    {
        scene->seconds += seconds;
        rpg_state_tick(&scene->state, seconds);
        if (scene->seconds >= scene->next_event)
        {
            scene->next_event = scene->seconds + RPG_EVENT_EVERY;
            rpg_scene_happen(scene);
        }
    }
    rpg_ui_update(scene->ui, seconds);

    const tb_viewport viewport = tb_renderer_viewport(box->renderer);
    tb_gui_set_viewport(scene->gui, &viewport);
    tb_gui_update(scene->gui, frame->delta_seconds);
    tb_gui_draw(scene->gui, box->renderer);
    tb_window_set_cursor(box->window, tb_gui_cursor(scene->gui));
}

static const tb_host_kit_scene rpg_ui_kit = {.create = rpg_scene_create,
                                             .draw = rpg_scene_draw,
                                             .destroy = rpg_scene_destroy,
                                             .event = rpg_scene_event,
                                             .clear = {0.07f, 0.09f, 0.12f, 1.0f},
                                             .own_camera = true,
                                             .no_status = true};

TB_EXTERN_C const tb_host_scene demo_scene_rpg_ui = {.kit = &rpg_ui_kit};
