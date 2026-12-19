/* What the sources of a game's menus share: the menus themselves, and the
 * functions one source has for another. */
#ifndef TB_GAME_MENUS_INTERNAL_H
#define TB_GAME_MENUS_INTERNAL_H

#include "badger/game_menus.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The commands a layout file's buttons name. */
typedef enum tb_menus_command
{
    TB_MENUS_COMMAND_NEW_GAME,
    TB_MENUS_COMMAND_CONTINUE,
    TB_MENUS_COMMAND_LOAD,
    TB_MENUS_COMMAND_OPTIONS,
    TB_MENUS_COMMAND_QUIT,
    TB_MENUS_COMMAND_RESUME,
    TB_MENUS_COMMAND_SAVE,
    TB_MENUS_COMMAND_RETURN_TO_TITLE,
    TB_MENUS_COMMAND_BACK,
    TB_MENUS_COMMAND_COUNT
} tb_menus_command;

/* What is done once the frame is covered, or at once without a fade. */
typedef enum tb_menus_action
{
    TB_MENUS_ACTION_NONE,
    TB_MENUS_ACTION_SHOW,     /* Show a screen. */
    TB_MENUS_ACTION_RETURN,   /* Show the screen the one shown came from, its focus given back. */
    TB_MENUS_ACTION_NEW_GAME, /* Close, and tell the game to start. */
    TB_MENUS_ACTION_LOAD,     /* Have the game load a slot, and close if it did. */
    TB_MENUS_ACTION_TITLE     /* Show the main menu, and tell the game it was left. */
} tb_menus_action;

/* The lists of slots: the load screen's and the save screen's. */
#define TB_MENUS_LIST_LOAD 0
#define TB_MENUS_LIST_SAVE 1
#define TB_MENUS_LIST_COUNT 2

/* What a command, a custom item's button or a slot's button is given: the
 * menus, and which of them it is. */
typedef struct tb_menus_target
{
    tb_game_menus *menus;
    size_t index;
    tb_game_menus_screen screen; /* For a slot and a watch: its screen. */
} tb_menus_target;

/* What the application runner's menus quit by, in place of the loop. */
typedef void tb_menus_quit_function(void *context);

struct tb_game_menus
{
    tb_game_menus_desc desc;
    tb_gui *gui;
    tb_widget parent;
    tb_save_store *store; /* The description's, or its saves'; NULL for none. */
    tb_options_menu *options;
    tb_widget screens[TB_GAME_MENUS_SCREEN_COUNT];
    bool made[TB_GAME_MENUS_SCREEN_COUNT];
    tb_menus_target watches[TB_GAME_MENUS_SCREEN_COUNT];
    tb_menus_target commands[TB_MENUS_COMMAND_COUNT];
    bool registered[TB_MENUS_COMMAND_COUNT];
    tb_menus_target *customs; /* One for each of the description's items. */

    tb_game_menus_screen screen; /* The screen shown. */
    /* Where the options and the lists go back to, and the widget that had
     * the focus there. */
    tb_game_menus_screen return_to[TB_GAME_MENUS_SCREEN_COUNT];
    tb_widget return_focus[TB_GAME_MENUS_SCREEN_COUNT];
    uint64_t changes; /* Screens shown and questions answered, counted. */

    tb_menus_action pending; /* What waits for the frame to be covered. */
    tb_game_menus_screen pending_screen;
    char pending_slot[TB_SAVE_SLOT_CAPACITY];
    bool pending_backup;

    bool paused_loop; /* The menus paused the loop, and resume it. */
    bool raised_ui;   /* The `ui` context is raised on every player's stack. */
    /* The menus closed with `ui` raised: it goes back once every key of it
     * is let go, so that the press that chose in a menu is not the game's. */
    bool lowering_ui;
    /* `ui_menu` opened the pause menu in this update: a Back from the same
     * key is not the menu's. */
    bool opened_by_menu;
    bool pause_allowed;              /* `ui_menu` opens the pause menu. */
    bool menu_pressed;               /* `ui_menu` was triggered since the last update. */
    uint64_t menu_stamp;             /* `changes` when it was. */
    tb_input_binding *menu_bindings; /* One for each player of the loop's input. */
    size_t menu_binding_count;

    size_t awaited;     /* The player the prompt is shown for, or none. */
    bool prompt_linger; /* The player is back: the prompt goes at the next update. */

    tb_widget last_focus; /* As the last update found them, for the sound of a move. */
    tb_widget last_modal;
    bool skip_move;     /* A screen changed: the focus that moved with it makes no sound. */
    bool move_failed;   /* The sound could not be played, and is not tried again. */
    bool choose_failed; /* The same, for choosing. */

    tb_save_info slots[TB_MENUS_LIST_COUNT][TB_GAME_MENUS_MOST_SLOTS];
    tb_menus_target slot_targets[TB_MENUS_LIST_COUNT][TB_GAME_MENUS_MOST_SLOTS];
    size_t slot_counts[TB_MENUS_LIST_COUNT];
    char question_slot[TB_SAVE_SLOT_CAPACITY]; /* The slot a question is about. */

    tb_menus_quit_function *quit; /* The runner's; NULL for the loop's. */
    void *quit_context;
};

/* game_menus.c */

/* tb_game_menus_create(), with what Quit does where the game gives none
 * and the loop's own is not it: the application runner's. */
tb_game_menus_result tb_menus_create(const tb_game_menus_desc *desc, tb_menus_quit_function *quit,
                                     void *quit_context, tb_game_menus **menus,
                                     tb_game_menus_report *report);
/* A string: the game's, or the engine's own. */
const char *tb_menus_text(const tb_game_menus *menus, tb_game_menus_string string);
/* Tell the game what the menus did, formatted. */
void tb_menus_trace(const tb_game_menus *menus, const char *format, ...);
/* Do an action: through the fade where the menus have one and it applies,
 * at once otherwise. */
tb_game_menus_result tb_menus_request(tb_game_menus *menus, tb_menus_action action,
                                      tb_game_menus_screen screen, const char *slot, bool backup);
/* Show a screen now, in place of the one shown. */
void tb_menus_show_now(tb_game_menus *menus, tb_game_menus_screen screen);
/* Play the sound of choosing. */
void tb_menus_play_choose(tb_game_menus *menus);
/* A question was answered: what was pressed for it is not also the loop's
 * `ui_menu`. */
void tb_menus_answered(tb_game_menus *menus);

/* game_menus_slots.c */

/* The save Continue loads; false when there is none. */
bool tb_menus_newest(tb_game_menus *menus, tb_save_info *info);
/* Fill a list's screen with the store's slots. */
void tb_menus_fill_slots(tb_game_menus *menus, tb_game_menus_screen screen);
/* Have the game load the pending slot, once the frame is covered. */
void tb_menus_perform_load(tb_game_menus *menus);

#endif
