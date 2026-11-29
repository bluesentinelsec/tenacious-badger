/* The host's input, in one place: the keys and gamepad buttons that move
 * through its screens and pause a scene, turned into actions. A scene's
 * own input it reads itself, from its events and the gamepads.
 *
 * This is the adapter between the host and the engine's input. Until the
 * game loop gathers input and the GUI navigates by the `ui_*` actions
 * (#441), it reads the window's events and polls the gamepads itself;
 * moving onto those actions changes this file alone.
 *
 * Threading: stage-owned, on the thread that runs the game loop. */
#ifndef DEMO_INPUT_H
#define DEMO_INPUT_H

#include "badger/gamepad.h"
#include "badger/gui.h"
#include "badger/window.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* What the player asks of the host: a GUI's navigation, or the menu. */
typedef enum demo_action
{
    DEMO_ACTION_NONE,
    DEMO_ACTION_NAVIGATE, /* `nav` says which. */
    DEMO_ACTION_MENU      /* Escape, or Start: pause, or resume. */
} demo_action;

typedef struct demo_input_action
{
    demo_action action;
    tb_gui_nav nav;
} demo_input_action;

/* The most actions one poll gives. */
#define DEMO_INPUT_MOST_ACTIONS 16u

typedef struct demo_input
{
    tb_gamepad_system *gamepads;              /* NULL for none. */
    uint32_t buttons[TB_GAMEPAD_SLOT_COUNT];  /* Down at the last poll. */
    uint32_t virtuals[TB_GAMEPAD_SLOT_COUNT]; /* The sticks' buttons, likewise. */
    tb_gui_nav held;                          /* The direction held, for repeating it. */
    /* The player last used a gamepad, of this family; else the keyboard
     * and mouse. */
    bool gamepad;
    tb_gamepad_family family;
    double held_seconds; /* How long until it repeats. */
} demo_input;

/* Start reading. `gamepads` is borrowed; NULL for none. */
void demo_input_init(demo_input *input, tb_gamepad_system *gamepads);

/* Whether a window event is the menu: Escape pressed. */
bool demo_input_is_menu_event(const tb_window_event *event);

/* Read the gamepads, once a frame after they were polled: their presses as
 * actions, and a direction held repeating. Returns how many. */
size_t demo_input_poll(demo_input *input, double seconds,
                       demo_input_action actions[DEMO_INPUT_MOST_ACTIONS]);

/* Note a window event: a key or the mouse makes the keyboard the
 * player's device, for the hints. */
void demo_input_note_event(demo_input *input, const tb_window_event *event);

/* Bytes of the hints. */
#define DEMO_INPUT_HINTS_CAPACITY 256u

/* The home screen's hints of the controls, in the prompts of the device the
 * player last used: "Enter Play   Arrows Move   Escape Exit", or a
 * gamepad family's buttons. */
void demo_input_hints(const demo_input *input, char hints[DEMO_INPUT_HINTS_CAPACITY]);

/* The action a word names, as a test's script writes it: the GUI's ("up",
 * "accept", "back", "tab_next", ...), "menu", or "wait" for none. False for
 * any other word. */
bool demo_input_named(const char *word, demo_input_action *action);

#endif
