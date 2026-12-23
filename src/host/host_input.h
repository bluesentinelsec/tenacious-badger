/* The host's input, in one place: the game loop's input and its `ui`
 * actions (docs/input.md), which the shell's GUI navigates by, gamepads
 * and keyboard alike; `ui_menu` from a gamepad's Start, which pauses a
 * scene and resumes it; Escape, which reaches the host as a window event;
 * and the hints of the controls, in the prompts of the device the player
 * last used. A scene's own input it reads itself, from its events and the
 * gamepads.
 *
 * Threading: stage-owned, on the thread that runs the game loop. */
#ifndef TB_HOST_INPUT_H
#define TB_HOST_INPUT_H

#include "badger/game_loop.h"
#include "badger/gui.h"
#include "badger/input.h"
#include "badger/window.h"

#include <stdbool.h>
#include <stddef.h>

/* What the player asks of the host: a GUI's navigation, or the menu. */
typedef enum tb_host_action
{
    TB_HOST_ACTION_NONE,
    TB_HOST_ACTION_NAVIGATE, /* `nav` says which. */
    TB_HOST_ACTION_MENU,     /* Escape, or Start: pause, or resume. */
    /* A test's: the gamepad the player was using goes, as one unplugged or
     * out of power does. */
    TB_HOST_ACTION_UNPLUG,
    /* A test's: the window loses the focus, as when the user turns to
     * another program. */
    TB_HOST_ACTION_UNFOCUS
} tb_host_action;

typedef struct tb_host_input_action
{
    tb_host_action action;
    tb_gui_nav nav;
} tb_host_input_action;

/* The host's hold on the loop's input. Zero is detached. */
typedef struct tb_host_input
{
    tb_game_loop *loop;      /* NULL while detached. */
    tb_input_player *player; /* The first player, whose actions the host reads. */
    tb_input_context ui;     /* The `ui` context. */
    tb_input_binding menu;   /* `ui_menu`'s callback. */
    tb_gui *gui;             /* The GUI navigating by the actions. */
    bool menu_pressed;       /* A gamepad's `ui_menu` since the last take. */
} tb_host_input;

/* Read the loop's input: the GUI navigates by the first player's `ui`
 * actions, and a gamepad's `ui_menu` is noted for tb_host_input_take_menu().
 * A loop without an input leaves both as they are. */
void tb_host_input_attach(tb_host_input *input, tb_game_loop *loop, tb_gui *gui);

/* Let go of the loop's input, before the loop or the GUI is destroyed. */
void tb_host_input_detach(tb_host_input *input);

/* Whether a gamepad asked for the menu since the last call. The keyboard's
 * Escape, which also drives `ui_menu`, comes as a window event, which the
 * host and the GUI take as they always have. */
bool tb_host_input_take_menu(tb_host_input *input);

/* Whether a window event is the menu: Escape pressed. */
bool tb_host_input_is_menu_event(const tb_window_event *event);

/* Bytes of the hints. */
#define TB_HOST_INPUT_HINTS_CAPACITY 256u

/* The home screen's hints of the controls, in the prompts of the device the
 * player last used: "Enter  Play  ...", or a gamepad family's buttons, as
 * the loop names them (tb_game_loop_action_prompt()). Detached, the
 * keyboard's. */
void tb_host_input_hints(const tb_host_input *input, char hints[TB_HOST_INPUT_HINTS_CAPACITY]);

/* The action a word names, as a test's script writes it: the GUI's ("up",
 * "accept", "back", "tab_next", "page_up", ...), "menu", or "wait" for
 * none. False for any other word. */
bool tb_host_input_named(const char *word, tb_host_input_action *action);

#endif
