/** @file game_menus.h
 * @brief A game's menus: a main menu, a pause menu, the options, saving and
 * loading, the prompt for a gamepad that went, and the fades between them,
 * worked by a controller, the keys and the mouse alike.
 *
 * @code
 * static tb_fade_transition fade = TB_FADE_TRANSITION_INIT;
 * tb_game_menus *menus = NULL;
 *
 * tb_game_menus_create(&(tb_game_menus_desc){.gui = gui,
 *                                            .settings = settings,
 *                                            .engine = &engine,
 *                                            .loop = loop,
 *                                            .saves = saves,
 *                                            .fade = &fade,
 *                                            .fade_seconds = TB_FADE_DEFAULT_SECONDS,
 *                                            .callbacks = {.new_game = start_the_game,
 *                                                          .load = load_a_slot,
 *                                                          .save = save_a_slot,
 *                                                          .user = game}},
 *                      &menus, NULL);
 * tb_game_menus_show(menus, TB_GAME_MENUS_MAIN);
 *
 * // each frame, before or after tb_gui_update()
 * tb_game_menus_update(menus, time->frame_seconds);
 * // and, where the frame is drawn, over the GUI
 * tb_canvas_set_layer(renderer, 1000);
 * tb_fade_draw(&fade.fade, renderer, NULL);
 * @endcode
 *
 * **The two layers.** The *primitive layer* is what the screens are made
 * of, and each of it is usable alone: layout files of the retained GUI
 * (tb_gui_load(), tb_game_menus_layout()), commands by name
 * (tb_gui_register_command()), message dialogs (tb_gui_message_box()), the
 * options over the settings (`badger/options_menu.h`), the loop's pause and
 * its awaited player (`badger/game_loop.h`), a save store's list
 * (tb_save_list()), a sound played (tb_audio_play()) and a fade
 * (`badger/fade.h`). The *productivity layer* is #tb_game_menus, built from
 * those public functions and nothing else: one object that does unasked
 * what a finished game's menus do. A game that wants one screen only takes
 * that screen's primitive; a game that wants the menus with one screen of
 * its own hands that screen over (tb_game_menus_set_screen_widget()).
 *
 * **Made from what it is given.** Only the GUI is required. Each other
 * dependency is a field that may be NULL, and what needs it is then left
 * out, which the report says (#tb_game_menus_report):
 *
 * - without the **settings**, no options screen, and no Options items;
 * - without a **game loop**, nothing is paused, no prompt asks for a
 *   gamepad that went, the pause menu opens only when the game shows it,
 *   and Quit needs the game's `quit`;
 * - without **saves**, or without the game's `load` and `save`, no Continue,
 *   Load or Save;
 * - without an **audio facade**, or a sound's path, silence;
 * - without a **fade**, screens change at once.
 *
 * **What it does.**
 *
 * - **The main menu:** New game, Continue (while a save can be read), Load,
 *   Options and Quit, which asks first.
 * - **The pause menu:** Resume, Options, Save, Return to title and Quit to
 *   desktop, the last two asking first. It opens on the loop's `ui_menu`
 *   action (Escape, a gamepad's Start) while no screen shows, and pauses
 *   the loop; closing it resumes. A loop the game had paused itself stays
 *   paused.
 * - **The options:** the engine's own screen over `badger/options_menu.h`:
 *   display, graphics, audio, controls and interface, with the bindings of
 *   the loop's input listed in the controls and rebound there.
 * - **Loading and saving:** the store's slots, the newest first, a damaged
 *   one marked; the save slots in their order, an empty one said so. Saving
 *   over a save asks. A load that fails says why, and offers the save
 *   before it where the slot has a backup.
 * - **The reconnect prompt:** while the loop awaits a player
 *   (tb_game_loop_awaiting_player()), a prompt over everything names the
 *   player and what to press, and goes when they are back.
 * - **Fades:** a screen gives way to another through the fade, and the
 *   game's `new_game`, `load` and `return_to_title` are called while the
 *   frame is covered. The pause menu opens and closes at once, over the
 *   game it pauses.
 * - **Input:** the first item has the focus when a screen opens, the focus
 *   returns where it was when a screen closes, Back goes back, and nothing
 *   needs a pointer. The GUI is walked by player 0's `ui` actions
 *   (tb_gui_use_input()), and the `ui` context is raised over the game's
 *   own while a screen shows.
 * - **Sound:** one for moving the focus and one for choosing, in the
 *   interface's category, whose volume the settings have.
 *
 * **Every opinion is replaced alone.** A layout is a file of the game's
 * (#tb_game_menus_desc::layouts) or a widget it built
 * (tb_game_menus_set_screen_widget()). An item is turned off by a field
 * (`hidden`), and a question by another (`unasked`). An item of the game's
 * is added with a title and a function (#tb_game_menus_custom_item). Every
 * choice is a callback (#tb_game_menus_callbacks). Every string is an entry
 * of a table (#tb_game_menus_string). The look is the GUI's: the menus add
 * no color and no font.
 *
 * **Names a layout file uses.** The commands `menu_new_game`,
 * `menu_continue`, `menu_load`, `menu_options`, `menu_quit`, `menu_resume`,
 * `menu_save`, `menu_return_to_title` and `menu_back`, and the options'
 * own. The widgets, by their paths under a screen: `panel/title`; a menu's
 * `panel/items` and in it `new_game`, `continue`, `load`, `options`,
 * `quit`, `resume`, `save` and `return_to_title`; a slot screen's
 * `panel/slots`, `panel/empty` and `panel/back`; the prompt's `panel/text`.
 * A screen without one goes without it.
 *
 * Nothing here is needed by a program that is not a game. See
 * docs/menus.md.
 *
 * @par Threading
 * Stage-owned: every function that takes a #tb_game_menus is called on the
 * thread that runs the GUI, which is the loop's; the menus' callbacks are
 * called on it. tb_game_menus_result_name(), tb_game_menus_screen_name(),
 * tb_game_menus_layout() and tb_game_menus_default_string() are
 * thread-safe.
 */
#ifndef TB_GAME_MENUS_H
#define TB_GAME_MENUS_H

#include "badger/api.h"
#include "badger/audio.h"
#include "badger/engine_settings.h"
#include "badger/fade.h"
#include "badger/game_loop.h"
#include "badger/gui.h"
#include "badger/options_menu.h"
#include "badger/save.h"
#include "badger/settings.h"
#include "badger/vfs.h"

#include <stdbool.h>
#include <stddef.h>

struct tb_app;

/** @brief A game's menus. Made by tb_game_menus_create(); owned by the
 * caller; released by tb_game_menus_destroy(). */
typedef struct tb_game_menus tb_game_menus;

/** @brief What a call came to. */
typedef enum tb_game_menus_result
{
    TB_GAME_MENUS_OK, /**< Done. */
    /** An argument is malformed: no GUI, a screen that is none, a slot's
     * name that is not one, a command's name the GUI already has. */
    TB_GAME_MENUS_INVALID,
    /** A layout file could not be read or built; the report's error says
     * which, where and why. */
    TB_GAME_MENUS_LAYOUT_FAILED,
    /** What was asked for was left out: a screen or an item whose
     * dependency was not given, or that the game turned off. */
    TB_GAME_MENUS_UNAVAILABLE,
    /** A change of screen is under way, and the call was not taken; the
     * same call succeeds once tb_game_menus_busy() is false. */
    TB_GAME_MENUS_BUSY
} tb_game_menus_result;

/** @brief Name a result: "layout failed". @param result Any value.
 * @return A string with static storage duration, never NULL; "unknown
 * result" for no result. @par Threading Thread-safe. */
TB_API const char *tb_game_menus_result_name(tb_game_menus_result result);

/** @brief A screen of the menus. */
typedef enum tb_game_menus_screen
{
    TB_GAME_MENUS_NONE,        /**< No screen: the game plays. Zero. */
    TB_GAME_MENUS_MAIN,        /**< The main menu. */
    TB_GAME_MENUS_PAUSE,       /**< The pause menu. */
    TB_GAME_MENUS_OPTIONS,     /**< The options. */
    TB_GAME_MENUS_LOAD,        /**< The saves to load. */
    TB_GAME_MENUS_SAVE,        /**< The slots to save in. */
    TB_GAME_MENUS_RECONNECT,   /**< The prompt for a gamepad that went; shown by the menus alone. */
    TB_GAME_MENUS_SCREEN_COUNT /**< The number of screens; not a screen. */
} tb_game_menus_screen;

/** @brief A screen's name: "none", "main", "pause", "options", "load",
 * "save", "reconnect". @param screen Any value. @return Static, never NULL;
 * "" for a value that is none. @par Threading Thread-safe. */
TB_API const char *tb_game_menus_screen_name(tb_game_menus_screen screen);

/**
 * @brief The engine's own layout of a screen, as a layout file's text: the
 * primitive a game builds its own from, with tb_gui_load() or in a file.
 * The load and the save screens share one.
 * @param screen A screen; the options' is tb_options_menu_layout()'s.
 * @param[out] length Optional; receives its bytes, the terminator not
 * counted; 0 for a value that is no screen.
 * @return The text, UTF-8 and terminated, static, never NULL; "" for
 * #TB_GAME_MENUS_NONE and for a value that is no screen.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_game_menus_layout(tb_game_menus_screen screen, size_t *length);

/** @brief An item of the main menu or the pause menu. */
typedef enum tb_game_menus_item
{
    TB_GAME_MENUS_ITEM_NEW_GAME,        /**< Main: start a game. */
    TB_GAME_MENUS_ITEM_CONTINUE,        /**< Main: load the newest save. */
    TB_GAME_MENUS_ITEM_LOAD,            /**< Main: the saves to load. */
    TB_GAME_MENUS_ITEM_OPTIONS,         /**< Main: the options. */
    TB_GAME_MENUS_ITEM_QUIT,            /**< Main: quit, asked first. */
    TB_GAME_MENUS_ITEM_RESUME,          /**< Pause: play on. */
    TB_GAME_MENUS_ITEM_PAUSE_OPTIONS,   /**< Pause: the options. */
    TB_GAME_MENUS_ITEM_SAVE,            /**< Pause: the slots to save in. */
    TB_GAME_MENUS_ITEM_RETURN_TO_TITLE, /**< Pause: the main menu, asked first. */
    TB_GAME_MENUS_ITEM_PAUSE_QUIT,      /**< Pause: quit to the desktop, asked first. */
    TB_GAME_MENUS_ITEM_COUNT            /**< The number of items; not an item. */
} tb_game_menus_item;

/** @brief A question the menus ask before doing what cannot be undone. */
typedef enum tb_game_menus_question
{
    TB_GAME_MENUS_ASK_QUIT,            /**< Before quitting. */
    TB_GAME_MENUS_ASK_RETURN_TO_TITLE, /**< Before leaving a game for the main menu. */
    TB_GAME_MENUS_ASK_OVERWRITE,       /**< Before saving over a save. */
    TB_GAME_MENUS_QUESTION_COUNT       /**< The number of questions; not a question. */
} tb_game_menus_question;

/**
 * @brief A string the menus show. The comments give the engine's own, in
 * English (tb_game_menus_default_string()); a game replaces any of them in
 * the table it gives (#tb_game_menus_desc::strings), for another language
 * or its own words.
 */
typedef enum tb_game_menus_string
{
    TB_GAME_MENUS_TEXT_TITLE,           /**< The main menu's title: "Main menu". */
    TB_GAME_MENUS_TEXT_NEW_GAME,        /**< "New game". */
    TB_GAME_MENUS_TEXT_CONTINUE,        /**< "Continue". */
    TB_GAME_MENUS_TEXT_LOAD,            /**< "Load game". */
    TB_GAME_MENUS_TEXT_OPTIONS,         /**< "Options": the items, and the options' title. */
    TB_GAME_MENUS_TEXT_QUIT,            /**< "Quit". */
    TB_GAME_MENUS_TEXT_PAUSED,          /**< The pause menu's title: "Paused". */
    TB_GAME_MENUS_TEXT_RESUME,          /**< "Resume". */
    TB_GAME_MENUS_TEXT_SAVE,            /**< "Save game". */
    TB_GAME_MENUS_TEXT_RETURN_TO_TITLE, /**< "Return to title". */
    TB_GAME_MENUS_TEXT_QUIT_TO_DESKTOP, /**< "Quit to desktop". */
    TB_GAME_MENUS_TEXT_LOAD_TITLE,      /**< The load screen's title: "Load game". */
    TB_GAME_MENUS_TEXT_SAVE_TITLE,      /**< The save screen's title: "Save game". */
    TB_GAME_MENUS_TEXT_NO_SAVES,        /**< A list with nothing in it: "No saved games". */
    TB_GAME_MENUS_TEXT_BACK,            /**< "Back". */
    TB_GAME_MENUS_TEXT_EMPTY_SLOT,      /**< A slot with no save: "Empty". */
    TB_GAME_MENUS_TEXT_DAMAGED,         /**< A save that cannot be read: "damaged". */
    /** A save a newer version of the game wrote: "from a newer version". */
    TB_GAME_MENUS_TEXT_NEWER,
    TB_GAME_MENUS_TEXT_FROM_BACKUP,        /**< A slot read from its backup: "from the backup". */
    TB_GAME_MENUS_TEXT_QUIT_QUESTION,      /**< "Quit?". */
    TB_GAME_MENUS_TEXT_QUIT_WARNING,       /**< "Unsaved progress will be lost.". */
    TB_GAME_MENUS_TEXT_TITLE_QUESTION,     /**< "Return to title?". */
    TB_GAME_MENUS_TEXT_TITLE_WARNING,      /**< "Unsaved progress will be lost.". */
    TB_GAME_MENUS_TEXT_OVERWRITE_QUESTION, /**< "Overwrite this save?". */
    TB_GAME_MENUS_TEXT_OVERWRITE_WARNING,  /**< "The save in this slot will be replaced.". */
    TB_GAME_MENUS_TEXT_LOAD_FAILED,        /**< "The save could not be loaded". */
    TB_GAME_MENUS_TEXT_SAVE_FAILED,        /**< "The game could not be saved". */
    TB_GAME_MENUS_TEXT_BACKUP_QUESTION,    /**< "Load the save before it?". */
    TB_GAME_MENUS_TEXT_RECONNECT_TITLE,    /**< The prompt's title: "Controller disconnected". */
    /** The prompt, `{player}` replaced by the player's number from 1 and
     * `{button}` by what to press: "Player {player}: reconnect your
     * controller, then press {button}.". */
    TB_GAME_MENUS_TEXT_RECONNECT,
    /** The prompt where nothing names a button: "Player {player}:
     * reconnect your controller, then press a button.". */
    TB_GAME_MENUS_TEXT_RECONNECT_ANY,
    TB_GAME_MENUS_TEXT_DEFAULTS,              /**< The options' bar: "Defaults". */
    TB_GAME_MENUS_TEXT_REVERT,                /**< The options' bar: "Revert". */
    TB_GAME_MENUS_TEXT_APPLY,                 /**< The options' bar: "Apply". */
    TB_GAME_MENUS_TEXT_OPTIONS_PENDING,       /**< #tb_options_menu_strings::pending. */
    TB_GAME_MENUS_TEXT_OPTIONS_KEEP_QUESTION, /**< #tb_options_menu_strings::keep_title. */
    TB_GAME_MENUS_TEXT_OPTIONS_KEEP_WARNING,  /**< #tb_options_menu_strings::keep_text. */
    TB_GAME_MENUS_TEXT_OPTIONS_NOT_APPLIED,   /**< #tb_options_menu_strings::not_applied_title. */
    /** #tb_options_menu_strings::not_applied_text. */
    TB_GAME_MENUS_TEXT_OPTIONS_NOT_APPLIED_WARNING,
    /** #tb_options_menu_strings::unavailable_title. */
    TB_GAME_MENUS_TEXT_OPTIONS_RENDERER_UNAVAILABLE,
    TB_GAME_MENUS_TEXT_OPTIONS_SWITCH_TO,   /**< #tb_options_menu_strings::switch_to. */
    TB_GAME_MENUS_TEXT_OPTIONS_PRESS_A_KEY, /**< #tb_options_menu_strings::press_a_key. */
    TB_GAME_MENUS_TEXT_OPTIONS_UNBOUND,     /**< #tb_options_menu_strings::unbound. */
    /** #tb_options_menu_strings::reset_bindings. */
    TB_GAME_MENUS_TEXT_OPTIONS_RESET_BINDINGS,
    /** Why a save or a load failed, one for each #tb_save_result, at this
     * entry plus the result (#TB_GAME_MENUS_TEXT_OF_SAVE_RESULT): by default
     * tb_save_result_name()'s. */
    TB_GAME_MENUS_TEXT_SAVE_RESULT,
    /** The number of strings; not a string. */
    TB_GAME_MENUS_STRING_COUNT = TB_GAME_MENUS_TEXT_SAVE_RESULT + (int)TB_SAVE_REFUSED + 1
} tb_game_menus_string;

/** @brief The string that says why a save or a load failed with a result:
 * the entry of a table of strings a game gives its own words for
 * "damaged" in. @param result A #tb_save_result. */
#define TB_GAME_MENUS_TEXT_OF_SAVE_RESULT(result)                                                  \
    ((tb_game_menus_string)((int)TB_GAME_MENUS_TEXT_SAVE_RESULT + (int)(result)))

/** @brief The engine's own text of a string, in English.
 * @param string Any value. @return Static, never NULL; "" for a value
 * that is no string. @par Threading Thread-safe. */
TB_API const char *tb_game_menus_default_string(tb_game_menus_string string);

/** @brief Bytes of a reason a game gives for a save or a load that failed,
 * and of a slot's line in a list, each with its terminator. */
#define TB_GAME_MENUS_TEXT_CAPACITY 256

/** @brief The save slots the save screen shows when a game says no number. */
#define TB_GAME_MENUS_DEFAULT_SAVE_SLOTS 8

/** @brief The most slots a list shows: the newest of a store that has more. */
#define TB_GAME_MENUS_MOST_SLOTS 16

/** @brief The priority the menus give the `ui` context on every player's
 * stack while a screen shows, over a game's own contexts; it goes back to
 * #TB_GAME_LOOP_UI_PRIORITY when none does. */
#define TB_GAME_MENUS_UI_PRIORITY 1000

/**
 * @brief Load a slot's save into the game: what the game does for
 * Continue, and for a slot chosen to load. Called while the frame is
 * covered, where the menus fade.
 * @param user As the callbacks have it.
 * @param slot The slot's name.
 * @param backup Load the save before the slot's newest (tb_save_read_backup()),
 * which the player asked for after the newest failed.
 * @param[out] reason Room for a sentence on why it failed, shown to the
 * player beside the result's name; terminated and empty when called.
 * @param capacity Bytes of `reason`: #TB_GAME_MENUS_TEXT_CAPACITY.
 * @return #TB_SAVE_OK when the game is loaded, and the menus then close;
 * any other result, which the menus say.
 */
typedef tb_save_result tb_game_menus_load_function(void *user, const char *slot, bool backup,
                                                   char *reason, size_t capacity);

/**
 * @brief Save the game in a slot: what the game does for a slot chosen to
 * save in, once the player has agreed to write over what it held.
 * @param user As the callbacks have it. @param slot The slot's name.
 * @param[out] reason As #tb_game_menus_load_function's.
 * @param capacity Bytes of `reason`.
 * @return #TB_SAVE_OK when it is saved, and the menus then go back to the
 * pause menu; any other result, which the menus say.
 */
typedef tb_save_result tb_game_menus_save_function(void *user, const char *slot, char *reason,
                                                   size_t capacity);

/**
 * @brief Write a slot's line of a list, in place of the menus' own, which
 * is the slot's name, its description and when it was written, in UTC.
 * @param user As the callbacks have it.
 * @param info The slot's save; for an empty save slot, its name alone, and
 * a `state` of #TB_SAVE_NOT_FOUND.
 * @param[out] text Receives the line, terminated; required.
 * @param capacity Bytes of `text`: #TB_GAME_MENUS_TEXT_CAPACITY.
 */
typedef void tb_game_menus_slot_text_function(void *user, const tb_save_info *info, char *text,
                                              size_t capacity);

/**
 * @brief What the menus call. Each is optional. With none, the menus do
 * the default where there is one, and nothing otherwise.
 */
typedef struct tb_game_menus_callbacks
{
    /** New game was chosen: start one. Called once the menus have closed,
     * while the frame is covered where the menus fade. A game that shows
     * another screen first calls tb_game_menus_show() from here. NULL: the
     * menus close and nothing else. */
    void (*new_game)(void *user);
    /** Load a slot. NULL: Continue and Load are left out. */
    tb_game_menus_load_function *load;
    /** Save in a slot. NULL: Save is left out. */
    tb_game_menus_save_function *save;
    /** The player left the game for the main menu, which is shown: unload
     * the game. Called while the frame is covered where the menus fade.
     * NULL: the main menu is shown and nothing else. */
    void (*return_to_title)(void *user);
    /** The player quits, and has said so: in place of the default, which
     * is tb_game_loop_quit() of the loop. NULL without a loop: the Quit
     * items are left out. */
    void (*quit)(void *user);
    /** The screen shown changed, after the menus did all they do for it. */
    void (*screen_changed)(void *user, tb_game_menus_screen from, tb_game_menus_screen to);
    /** A slot's line of a list. NULL: the menus' own. */
    tb_game_menus_slot_text_function *slot_text;
    /** What the menus did, for a log or a test: "screen pause", "new
     * game", "loaded slot-1", "sound not played: move.wav: not found". */
    void (*trace)(void *user, const char *what);
    void *user; /**< Given to each. */
} tb_game_menus_callbacks;

/** @brief Called when a game's own item is chosen. @param user As the item
 * has it. @param menus The menus, to show a screen or to close them. */
typedef void tb_game_menus_item_function(void *user, tb_game_menus *menus);

/** @brief An item of the game's own, in the main menu or the pause menu. */
typedef struct tb_game_menus_custom_item
{
    /** #TB_GAME_MENUS_MAIN or #TB_GAME_MENUS_PAUSE. */
    tb_game_menus_screen screen;
    /** Its widget's name under `panel/items`: a button of that name in the
     * screen's layout is used, and one is made when the layout has none.
     * Required; unique in its screen. */
    const char *name;
    const char *title; /**< Its text; required. */
    /** Where it goes. A screen's own items are at 10, 20, 30, 40 and 50, in
     * the order of #tb_game_menus_item, so 25 is after the second. 0 is 45:
     * above the way out. */
    int32_t order;
    tb_game_menus_item_function *chosen; /**< Called when it is chosen; required. */
    void *user;                          /**< Given to `chosen`. */
} tb_game_menus_custom_item;

/** @brief A widget's text by its path, in place of what its layout says:
 * how a label the menus do not know of, such as an option's, is given
 * another language without another layout file. */
typedef struct tb_game_menus_text
{
    tb_game_menus_screen screen; /**< The screen the widget is in. */
    const char *path; /**< Its path under the screen: "panel/tabs/audio/master_volume_label". */
    const char *text; /**< Its text. */
} tb_game_menus_text;

/**
 * @brief How the menus are made. Zero-initialize, then give the GUI and
 * what the game has. Every pointer is borrowed, and outlives the menus.
 */
typedef struct tb_game_menus_desc
{
    /** The GUI the screens are made in. Required. */
    tb_gui *gui;
    /** The widget the screens are made under, each in its first cell; none
     * for the GUI's root, whose first row and column are then given a
     * weight of 1, so that a screen fills the frame. */
    tb_widget parent;
    /** The registry the options' widgets bind; NULL for no options. */
    tb_settings *settings;
    /** The engine's settings, by field; required with `settings`. */
    const tb_engine_settings *engine;
    /** What the options screen is given beyond the settings: the renderer
     * its switch moves, the player's file Apply saves, the displays, the
     * contexts whose bindings it lists, and who is told of a binding that
     * changed, with the callbacks' `user`. Its `screen`, `settings`,
     * `engine`, `strings`, `closed`, `trace` and `user` are the menus' to
     * set; its `input`, where it is NULL, is the loop's. The settings are
     * given to the GUI (tb_gui_set_settings()), for the screen's variables. */
    tb_options_menu_desc options;
    /** The game loop the pause menu pauses, whose awaited player the prompt
     * names, whose input walks the GUI, and which Quit quits; NULL for
     * none. */
    tb_game_loop *loop;
    /** The game's saves, for Continue (tb_save_games_continue()) and the
     * lists; NULL for none. Their store must not be a worker's while a
     * screen lists it: see tb_save_games_store(). */
    tb_save_games *saves;
    /** A save store, for a game that keeps saves without #tb_save_games;
     * NULL for `saves`' own. */
    tb_save_store *store;
    /** How many slots the save screen shows, `slot-1` to `slot-N`; 0 is
     * #TB_GAME_MENUS_DEFAULT_SAVE_SLOTS; at most #TB_GAME_MENUS_MOST_SLOTS. */
    size_t save_slots;
    /** The audio facade the menus' sounds play through; NULL for silence. */
    tb_audio *audio;
    const char *
        move_sound; /**< Played when the focus moves, as tb_audio_play() takes it; NULL for none. */
    const char *choose_sound; /**< Played when an item is chosen; NULL for none. */
    /** The sounds' gain, from 0 to 1, under the interface's volume; 0 is 1. */
    float sound_gain;
    /** The transition screens come and go by: the menus start it and move
     * it on (tb_game_menus_update()), and the game draws its fade over the
     * GUI (tb_fade_draw()). It is the menus' alone while they are busy
     * (tb_game_menus_busy()): a game that starts it then takes the change
     * of screen away. NULL for none. */
    tb_fade_transition *fade;
    /** The seconds a screen takes to fade out, and the next to fade in; 0
     * changes screens at once. #TB_FADE_DEFAULT_SECONDS is a good length. */
    double fade_seconds;
    tb_vec4 fade_color;                /**< The color faded to; one with no alpha is black. */
    tb_game_menus_callbacks callbacks; /**< What the menus call. */
    /** Items left out, by #tb_game_menus_item. */
    bool hidden[TB_GAME_MENUS_ITEM_COUNT];
    /** Questions not asked, by #tb_game_menus_question: the choice is done
     * at once. */
    bool unasked[TB_GAME_MENUS_QUESTION_COUNT];
    const tb_game_menus_custom_item *items; /**< Items of the game's own; NULL for none. */
    size_t item_count;                      /**< How many. */
    /** The menus' text, by #tb_game_menus_string; a NULL entry, and one
     * past `string_count`, is the engine's own. NULL for the engine's. */
    const char *const *strings;
    size_t string_count;             /**< Entries of `strings`. */
    const tb_game_menus_text *texts; /**< Widgets' text by path; NULL for none. */
    size_t text_count;               /**< How many. */
    /** The VFS a screen's own layout file is read through; required with
     * any of `layouts`. */
    tb_vfs *files;
    /** A screen's layout file, by #tb_game_menus_screen, as a path in
     * `files`; NULL for the engine's own, which travels in the library. */
    const char *layouts[TB_GAME_MENUS_SCREEN_COUNT];
    /** Load a screen's file again whenever it changes (tb_gui_watch()), for
     * development. */
    bool watch;
    /** A theme nearer than the look for the screens' widgets, such as sizes
     * for a design resolution; NULL for the look alone. */
    tb_theme *theme;
    /** Change nothing of the loop's input: the game walks the GUI by its
     * own means (tb_gui_use_input(), tb_gui_feed_navigation()), orders its
     * contexts itself, and shows the pause menu itself. */
    bool leave_input;
} tb_game_menus_desc;

/** @brief Bytes of a report's message, its terminator included. */
#define TB_GAME_MENUS_MESSAGE_CAPACITY 512

/** @brief What tb_game_menus_create() made, and what it left out. */
typedef struct tb_game_menus_report
{
    /** The screens that were made, by #tb_game_menus_screen. */
    bool screens[TB_GAME_MENUS_SCREEN_COUNT];
    /** The items that can be chosen, by #tb_game_menus_item: not hidden,
     * and with what they need. Continue is counted when a save could be
     * loaded, whether or not one exists yet. */
    bool items[TB_GAME_MENUS_ITEM_COUNT];
    bool pauses; /**< The pause menu pauses a loop. */
    bool input;  /**< The loop's input walks the GUI and opens the pause menu. */
    bool sounds; /**< A sound has a path and a facade to play through. */
    bool fades;  /**< Screens change through a fade. */
    /** What was left out and why, for a log: "no options: no settings; no
     * saves: no load callback"; on failure, what failed. "" when nothing
     * was. */
    char message[TB_GAME_MENUS_MESSAGE_CAPACITY];
    /** For #TB_GAME_MENUS_LAYOUT_FAILED: where the layout is wrong. */
    tb_gui_file_error layout_error;
} tb_game_menus_report;

/**
 * @brief Make a game's menus: register their commands, build every screen
 * that has what it needs, hidden, and bind the loop's input. No screen is
 * shown until tb_game_menus_show() shows one.
 *
 * The productivity layer over the primitives the header names. On failure
 * nothing is left in the GUI.
 * @param desc Required; copied, but for what its pointers point to, which
 * is borrowed until the menus are destroyed.
 * @param[out] menus Required; the menus on #TB_GAME_MENUS_OK, for
 * tb_game_menus_destroy(); NULL otherwise.
 * @param[out] report Optional; what was made and left out, and on failure
 * why.
 * @return #TB_GAME_MENUS_OK; #TB_GAME_MENUS_INVALID without a GUI, with
 * settings and no engine settings, with a layout's path and no VFS, for a
 * custom item without a name, a title or a function or of another screen
 * than the two menus, or when the GUI already has a command of one of the
 * menus' names, as it has while other menus are in it;
 * #TB_GAME_MENUS_LAYOUT_FAILED when a layout could not be read or built.
 * @par Errors Running out of memory ends the process.
 */
TB_API tb_game_menus_result tb_game_menus_create(const tb_game_menus_desc *desc,
                                                 tb_game_menus **menus,
                                                 tb_game_menus_report *report);

/**
 * @brief Make the menus of an application on the runner (`badger/app.h`),
 * from what the runner opened: its GUI, its game loop, its settings and
 * the engine's, where the description gives none. Quit stops the run
 * (tb_app_quit()) where the game gives no `quit`. Sound and saves are the
 * description's, as for tb_game_menus_create().
 *
 * Call it from the application's `start`; call tb_game_menus_update() from
 * its `frame`, draw the fade from its `draw`, on a layer over the GUI's,
 * and destroy the menus in its `stop`. Its primitive is
 * tb_game_menus_create(), with the runner's getters.
 * @param app Required; a window's application, which outlives the menus.
 * @param desc How; NULL for every default. As tb_game_menus_create() takes
 * it.
 * @param[out] menus Required; as tb_game_menus_create().
 * @param[out] report Optional; as tb_game_menus_create().
 * @return As tb_game_menus_create(); #TB_GAME_MENUS_INVALID also for an
 * application without a GUI.
 */
TB_API tb_game_menus_result tb_game_menus_create_for_app(struct tb_app *app,
                                                         const tb_game_menus_desc *desc,
                                                         tb_game_menus **menus,
                                                         tb_game_menus_report *report);

/** @brief Release the menus: their screens, their commands and their
 * bindings of the loop's input. A loop the menus paused is resumed, and the
 * `ui` context is put back. A fade on its way out goes on and changes
 * nothing. The GUI goes on being walked by the loop's input; stop that
 * with tb_gui_use_input().
 * @param menus The menus, or NULL to do nothing. */
TB_API void tb_game_menus_destroy(tb_game_menus *menus);

/**
 * @brief Do a frame's work: move the fade on, open or close the pause menu
 * for the loop's `ui_menu`, show or hide the prompt for a gamepad that
 * went, write the options' status line, and play the sound of a focus that
 * moved. Once a frame, before or after tb_gui_update().
 * @param menus Required.
 * @param seconds Real time since the last update, which the fade takes; 0
 * or less is none.
 */
TB_API void tb_game_menus_update(tb_game_menus *menus, double seconds);

/**
 * @brief Whether a window's event is one the menus act on through the
 * loop's input, so that the loop must not: Escape, which opens the pause
 * menu and goes back, and by which a loop would ask to quit. A game on a
 * loop of its own returns this from its `event` callback; the application
 * runner never quits by Escape, and needs no such call.
 * @param menus Required. @param event Required.
 * @return true for Escape pressed, while the menus have a loop whose input
 * they follow.
 */
TB_API bool tb_game_menus_takes_event(const tb_game_menus *menus, const tb_window_event *event);

/**
 * @brief Show a screen, in place of the one shown: through the fade where
 * the menus have one, at once otherwise, and at once between the game and
 * the pause menu. The options and the lists go back, by Back, to the
 * screen they were shown from.
 * @param menus Required.
 * @param screen #TB_GAME_MENUS_NONE to close the menus; not
 * #TB_GAME_MENUS_RECONNECT, which the menus show themselves.
 * @return #TB_GAME_MENUS_OK, also for the screen already shown;
 * #TB_GAME_MENUS_INVALID for a value that is no screen, and for the
 * prompt; #TB_GAME_MENUS_UNAVAILABLE for a screen that was left out;
 * #TB_GAME_MENUS_BUSY while another change is under way.
 */
TB_API tb_game_menus_result tb_game_menus_show(tb_game_menus *menus, tb_game_menus_screen screen);

/** @brief The screen shown. While a fade is on its way out, still the
 * screen it leaves.
 * @param menus Required.
 * @return The screen; #TB_GAME_MENUS_NONE while the game plays. */
TB_API tb_game_menus_screen tb_game_menus_current(const tb_game_menus *menus);

/** @brief Whether a change of screen is under way, fading out: choices are
 * not taken until it is made.
 * @param menus Required.
 * @return true while one is; always false without a fade. */
TB_API bool tb_game_menus_busy(const tb_game_menus *menus);

/**
 * @brief Do what choosing an item does, as its button does: for a screen
 * the game built itself, and for tests.
 * @param menus Required. @param item An item.
 * @return #TB_GAME_MENUS_OK; #TB_GAME_MENUS_INVALID for a value that is no
 * item; #TB_GAME_MENUS_UNAVAILABLE for an item that is hidden or lacks what
 * it needs, Continue with no save to load among them;
 * #TB_GAME_MENUS_BUSY while a change of screen is under way.
 */
TB_API tb_game_menus_result tb_game_menus_choose(tb_game_menus *menus, tb_game_menus_item item);

/**
 * @brief Load a slot, as choosing it in the load screen does: the game's
 * `load` is called, through the fade, and the menus close when it
 * succeeds; when it fails, a dialog says why and offers the slot's backup
 * where it has one.
 * @param menus Required. @param slot The slot's name.
 * @param backup Load the save before the slot's newest.
 * @return #TB_GAME_MENUS_OK when the load was begun, which is not yet
 * whether it succeeded; #TB_GAME_MENUS_INVALID for a name that is no
 * slot's; #TB_GAME_MENUS_UNAVAILABLE without a `load`;
 * #TB_GAME_MENUS_BUSY while a change of screen is under way.
 */
TB_API tb_game_menus_result tb_game_menus_load_slot(tb_game_menus *menus, const char *slot,
                                                    bool backup);

/**
 * @brief Save in a slot, as choosing it in the save screen does: where the
 * slot holds a save, ask first; then the game's `save` is called, and the
 * menus go back to the screen the save screen was shown from when it
 * succeeds; when it fails, a dialog says why.
 * @param menus Required. @param slot The slot's name.
 * @return #TB_GAME_MENUS_OK when the save was made or the question asked;
 * #TB_GAME_MENUS_INVALID for a name that is no slot's;
 * #TB_GAME_MENUS_UNAVAILABLE without a `save` or a store;
 * #TB_GAME_MENUS_BUSY while a change of screen is under way.
 */
TB_API tb_game_menus_result tb_game_menus_save_slot(tb_game_menus *menus, const char *slot);

/**
 * @brief Look at the saves again: whether Continue shows, and the slots of
 * a list that is shown. The menus do it whenever a screen is shown, and
 * after a save; a game calls it when it wrote or deleted a save by itself
 * while a screen shows.
 * @param menus Required.
 */
TB_API void tb_game_menus_refresh(tb_game_menus *menus);

/**
 * @brief Whether the pause menu may open on the loop's `ui_menu`: a game
 * turns it off for a cutscene or a screen of its own, and on again after.
 * It is on when the menus are made.
 * @param menus Required. @param allowed Whether it may open.
 */
TB_API void tb_game_menus_set_pause_allowed(tb_game_menus *menus, bool allowed);

/**
 * @brief A screen's widget: the primitive beneath, for a game that changes
 * one thing of a screen in code.
 * @param menus Required. @param screen A screen.
 * @return The widget, the menus' until the screen is loaded again or
 * handed over; none for a screen that was left out, for
 * #TB_GAME_MENUS_NONE and for a value that is no screen.
 */
TB_API tb_widget tb_game_menus_screen_widget(const tb_game_menus *menus,
                                             tb_game_menus_screen screen);

/**
 * @brief Hand over a screen the game built itself, in code or from a file
 * of its own, in place of the menus': the menus destroy the one they had
 * and treat the game's as they did it. Its buttons call the menus'
 * commands by name, or tb_game_menus_choose(); widgets of the names the
 * header lists are found and used, and the others are the game's alone.
 * @param menus Required.
 * @param screen A screen that was made; not #TB_GAME_MENUS_NONE.
 * @param widget The widget, alive, in the menus' GUI; the menus own it
 * from now on.
 * @return #TB_GAME_MENUS_OK; #TB_GAME_MENUS_INVALID for a value that is no
 * screen, #TB_GAME_MENUS_NONE, or a widget that is stale or of another
 * GUI; #TB_GAME_MENUS_UNAVAILABLE for a screen that was left out.
 */
TB_API tb_game_menus_result tb_game_menus_set_screen_widget(tb_game_menus *menus,
                                                            tb_game_menus_screen screen,
                                                            tb_widget widget);

/**
 * @brief Build a screen again from its layout, the game's file or the
 * engine's own, keeping what is shown and where the menus are: what a
 * watch does when the file changes, for a game that watches by itself.
 * @param menus Required. @param screen A screen that was made.
 * @param[out] error Optional; where and why the layout failed.
 * @return #TB_GAME_MENUS_OK; #TB_GAME_MENUS_INVALID for a value that is no
 * screen or #TB_GAME_MENUS_NONE; #TB_GAME_MENUS_UNAVAILABLE for a screen
 * that was left out; #TB_GAME_MENUS_LAYOUT_FAILED when the layout could
 * not be read or built, and the screen stays as it was.
 */
TB_API tb_game_menus_result tb_game_menus_reload(tb_game_menus *menus, tb_game_menus_screen screen,
                                                 tb_gui_file_error *error);

/**
 * @brief Show the menus' text from another table, as a game does when its
 * player changes the language: every screen's text is written again.
 * @param menus Required.
 * @param strings As #tb_game_menus_desc::strings; borrowed until the menus
 * are destroyed or this is called again.
 * @param count Entries of `strings`.
 */
TB_API void tb_game_menus_set_strings(tb_game_menus *menus, const char *const *strings,
                                      size_t count);

/** @brief The options menu beneath the options screen, for its own
 * functions: tb_options_menu_apply() and its peers.
 * @param menus Required. @return The menu, the menus', valid until they
 * are destroyed; NULL without an options screen. */
TB_API tb_options_menu *tb_game_menus_options(tb_game_menus *menus);

/** @brief The player the reconnect prompt is shown for.
 * @param menus Required. @return The player's index;
 * #TB_INPUT_NO_PLAYER while the prompt is not shown. */
TB_API size_t tb_game_menus_awaited_player(const tb_game_menus *menus);

#endif
