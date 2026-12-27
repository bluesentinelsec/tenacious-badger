/** @file options_menu.h
 * @brief An options menu over the engine's settings: a screen of the
 * retained GUI, laid out by a layout file, whose widgets are bound to the
 * settings, with Apply, Revert, Defaults, Back, and the graphics device
 * switched while the game runs.
 *
 * @code
 * // The options screen alone: a GUI and the settings, and nothing else.
 * tb_options_menu *const options = tb_options_menu_create(
 *     gui, &(tb_options_menu_desc){.settings = settings, .engine = &engine, .closed = on_closed});
 * size_t length = 0;
 * const char *const layout = tb_options_menu_layout(&length);
 * tb_widget screen = TB_WIDGET_NONE;
 * tb_gui_load(tb_gui_root(gui), layout, length, "options.json", &screen, NULL);
 * tb_options_menu_set_screen(options, screen);
 * @endcode
 *
 * **The two layers.** The screen is plain GUI, the primitive: a layout
 * file (tb_gui_load()), whose variables bind its widgets to settings,
 * deferred, as an options menu's are (tb_var_bind_setting_deferred()), and
 * the GUI's own tb_gui_apply_settings(), tb_gui_revert_settings() and
 * tb_gui_restore_default_settings(). The options menu is the productivity
 * layer over it, built from those alone; it needs a GUI and the settings,
 * and no loop, no saves and no sound. The engine's own layout travels in
 * the library (tb_options_menu_layout()); a game loads its own file in its
 * place and keeps the commands. A game's whole set of menus, of which this
 * is one screen, is `badger/game_menus.h`.
 *
 * The options menu gives the screen what every options menu does:
 *
 * - **Commands**, by the names the layout file gives its buttons:
 *   `apply_options` gives the settings the changes and saves the player's
 *   file; `revert_options` puts the widgets back as the settings are;
 *   `default_options` sets them to the defaults; `switch_renderer` moves the
 *   renderer to the next backend this build has, at once; `back_options`
 *   goes back.
 * - **Back** (tb_options_menu_back(), and Escape or a gamepad's B on the
 *   screen): with changes not applied, asks whether to keep them (Yes
 *   applies, No reverts, Cancel stays); then tells the game, which shows the
 *   screen it came from.
 * - **What code fills in**: the displays' names in the monitor's list, the
 *   switch button's text, and a status line while changes wait.
 * - **What the machine can do**, where the menu is given a renderer: the lists
 *   of ray tracing, upscalers, frame generation and low latency offer the
 *   choices that can run, and the one that is set; a list with nothing to
 *   choose is hidden with its label; and a note says why what was asked for
 *   does not run. The file gives such a list the text of every choice of its
 *   setting, a line each, and names two variables: one bound to the setting,
 *   and the widget's own, the same name and `_position`, an integer bound to
 *   none.
 * - **Graphics presets**: a list named `preset`, of a line for each preset and
 *   one more for none of them, with an integer variable of the same name bound
 *   to none. Choosing one changes the settings it is, which wait for Apply; and
 *   the list shows which preset the settings are, whichever row changed them.
 * - **Bindings**, where the menu is given an input (`badger/input.h`): a
 *   row for each mapping of the game's contexts, with the key it is bound
 *   to. Choosing a row listens for the next key of the row's kind of device
 *   (tb_input_listen()) and binds it (tb_input_rebind()), at once; a key
 *   that another mapping of the context has is swapped with it, so that
 *   none is left without; Escape or a gamepad's Start keeps the key it had.
 *   A button puts every binding back. The game is told, to save them
 *   (tb_input_save_bindings()).
 * - **Text**, each from a table the game replaces
 *   (#tb_options_menu_strings).
 *
 * The widgets are found by their paths under the screen, as the engine's
 * options file names them: `panel/tabs/display/monitor`,
 * `panel/tabs/graphics/switch_renderer`, `lighting`, `upscaler`,
 * `frame_generation` and `low_latency` beside it, each with a label of its name
 * and `_label`, `ray_reconstruction` and `note` there too, `panel/bar/status`, and
 * `panel/tabs/controls/bindings` with its `bindings_heading` beside it. A
 * screen without one goes without it.
 *
 * See docs/menus.md for the menus, docs/gui.md for layout files and
 * docs/settings.md for the settings.
 *
 * @par Threading
 * Stage-owned: every function is called on the thread that runs the GUI,
 * which renders. tb_options_menu_layout() is thread-safe.
 */
#ifndef TB_OPTIONS_MENU_H
#define TB_OPTIONS_MENU_H

#include "badger/api.h"
#include "badger/engine_settings.h"
#include "badger/gamepad.h"
#include "badger/graphics_presets.h"
#include "badger/gui.h"
#include "badger/input.h"
#include "badger/renderer.h"
#include "badger/settings.h"
#include "badger/vfs.h"
#include "badger/window.h"

#include <stdbool.h>
#include <stddef.h>

/** @brief An options menu. Made by tb_options_menu_create(); owned by the
 * caller; released by tb_options_menu_destroy(). */
typedef struct tb_options_menu tb_options_menu;

/** @brief Told that Back left the options menu, its changes applied or
 * reverted: the game shows the screen before. */
typedef void tb_options_menu_closed(void *user);

/** @brief Told what the options menu did, for a log or a test: "options
 * applied", "options reverted", "options set to their defaults", "renderer
 * switched to d3d11", "bound jump to F", "bindings reset". */
typedef void tb_options_menu_trace(void *user, const char *what);

/** @brief Told that the player bound a key, or put the bindings back: the
 * game saves them (tb_input_save_bindings()). */
typedef void tb_options_menu_rebound(void *user);

/** @brief The text an options menu shows, for another language. Each is
 * UTF-8; NULL for the engine's own, in English, which the comments give. */
typedef struct tb_options_menu_strings
{
    const char *pending;    /**< The status line while changes wait: "Changes not applied". */
    const char *keep_title; /**< Back's question: "Keep your changes?". */
    const char *keep_text;  /**< Under it: "Some options were changed and not applied.". */
    const char *not_applied_title; /**< A value was refused: "Not applied". */
    /** Under it: "A value was out of its range, and kept as it was.". */
    const char *not_applied_text;
    const char *unavailable_title; /**< A backend could not draw: "Renderer unavailable". */
    /** The switch button, `{backend}` replaced by the backend's name:
     * "Switch to {backend}". */
    const char *switch_to;
    const char *press_a_key;    /**< A binding that listens: "Press a key...". */
    const char *unbound;        /**< A mapping with no key: "Unbound". */
    const char *reset_bindings; /**< The button under the bindings: "Reset bindings". */
} tb_options_menu_strings;

/** @brief How an options menu is made. Each pointer is borrowed and
 * outlives the menu. */
typedef struct tb_options_menu_desc
{
    /** The screen, loaded from its layout file under the GUI's root; or
     * none, for a menu made before its file is loaded, as the file's
     * commands must be known by then, and given by
     * tb_options_menu_set_screen() once it is. */
    tb_widget screen;
    tb_settings *settings;            /**< Required: the registry the screen's variables bind. */
    const tb_engine_settings *engine; /**< Required: the same, by field. */
    /** Optional: the renderer `switch_renderer` moves and the Graphics tab's
     * lists ask what can run; NULL hides the switch, and the lists offer only
     * what is set and what every machine has. */
    tb_renderer *renderer;
    tb_rhi_adapter_preference adapter; /**< The adapter a switched device asks for. */
    /** Where the shader libraries are, for the switched device's shaders;
     * NULL for none. */
    tb_vfs *shader_files;
    /** The player's settings file, which Apply saves; NULL saves nothing. */
    const char *player_path;
    /** The displays, to name in the monitor's list; none leaves the file's
     * names. */
    const tb_display *displays;
    size_t display_count;
    /** The graphics presets its Graphics tab offers, in the order of the file's
     * lines; NULL for the engine's (badger/graphics_presets.h). Borrowed. */
    const tb_graphics_preset *presets;
    size_t preset_count;            /**< Entries of `presets`. */
    tb_options_menu_closed *closed; /**< Optional: Back left the menu. */
    tb_options_menu_trace *trace;   /**< Optional: what the menu did. */
    void *user;                     /**< Given to `closed` and `trace`. */
    /** The menu's text; NULL for the engine's own. The table is copied;
     * its texts are borrowed, and outlive the menu or the next
     * tb_options_menu_set_strings(). */
    const tb_options_menu_strings *strings;
    /** The input whose bindings the Controls tab lists and rebinds; NULL
     * for none, and the tab's bindings are hidden. */
    tb_input *input;
    /** The player whose bindings they are, below tb_input_player_count(). */
    size_t binding_player;
    /** The contexts listed, by name; NULL for every context of the input
     * but the engine's `ui`. */
    const char *const *binding_contexts;
    size_t binding_context_count; /**< Entries of `binding_contexts`. */
    /** The family of gamepad a pad's keys are labelled for, until
     * tb_options_menu_show_bindings() gives another. */
    tb_gamepad_family gamepad_family;
    tb_options_menu_rebound *rebound; /**< Optional: a binding changed. Given `user`. */
} tb_options_menu_desc;

/**
 * @brief The engine's own options screen, as a layout file's text: tabs of
 * display, graphics, audio, controls and interface settings, each widget
 * bound to its setting, deferred, and a bar of Defaults, Revert, Apply and
 * Back by the menu's commands. The primitive a game builds its screen from:
 * load it with tb_gui_load() once the menu is made, or copy it into a file
 * of the game's own and change it.
 * @param[out] length Optional; receives its bytes, the terminator not
 * counted.
 * @return The text, UTF-8 and terminated, with static storage duration;
 * never NULL.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_options_menu_layout(size_t *length);

/**
 * @brief Make an options menu over a screen: register its commands with the
 * GUI, bind Back on the screen, and fill in what code gives it. The
 * productivity layer over the GUI's deferred variables
 * (tb_gui_apply_settings() and its peers), which stay in reach.
 * @param gui Required: the GUI the screen is in, which must outlive the
 * menu. The commands are the GUI's until the menu is destroyed; a command
 * of one of their names registered before is left as it was, and the
 * screen's button then calls that one.
 * @param desc Required; copied.
 * @return The menu, owned by the caller; never NULL.
 * @par Errors Exhaustion calls the memory failure handler and ends the process.
 */
TB_API tb_options_menu *tb_options_menu_create(tb_gui *gui, const tb_options_menu_desc *desc);

/** @brief Release a menu, unregistering its commands. The screen stays.
 * @param menu NULL is ignored. */
TB_API void tb_options_menu_destroy(tb_options_menu *menu);

/**
 * @brief Take the screen once its file is loaded, or loaded again, as a
 * watch of its file reloads it: bind it as the first was.
 * @param menu Required. @param screen The screen now; none for none.
 */
TB_API void tb_options_menu_set_screen(tb_options_menu *menu, tb_widget screen);

/**
 * @brief Show the menu's text from another table, as a game does when its
 * player changes the language: the status line and the switch follow at
 * the next tb_options_menu_update().
 * @param menu Required. @param strings The table, copied, its texts
 * borrowed until the menu is destroyed or this is called again; NULL for
 * the engine's own.
 */
TB_API void tb_options_menu_set_strings(tb_options_menu *menu,
                                        const tb_options_menu_strings *strings);

/** @brief Give the settings the screen's changes, and save the player's
 * file; a value out of its range is kept as it was, and a dialog says so.
 * A file that could not be saved is told to `trace`, and to standard error.
 * @param menu Required. @return Whether every change was taken. */
TB_API bool tb_options_menu_apply(tb_options_menu *menu);

/** @brief Put the widgets back as the settings are. @param menu Required. */
TB_API void tb_options_menu_revert(tb_options_menu *menu);

/** @brief Set the widgets to the settings' defaults, to be applied.
 * @param menu Required. */
TB_API void tb_options_menu_restore_defaults(tb_options_menu *menu);

/** @brief Go back: with changes not applied, ask first; then call
 * `closed`. @param menu Required. */
TB_API void tb_options_menu_back(tb_options_menu *menu);

/**
 * @brief Move the renderer to the next backend this build has, after the
 * one it draws with, and set `graphics.renderer` to it. A backend the
 * machine cannot draw with is said in a dialog, and the renderer stays.
 * @param menu Required.
 * @return Whether the renderer moved; false without a renderer that
 * presents, or with no other backend.
 */
TB_API bool tb_options_menu_switch_renderer(tb_options_menu *menu);

/**
 * @brief Write the bindings' rows again, a pad's keys labelled for a family
 * of gamepads: what a game calls when the pad in a player's hands is
 * another, or when it changed a binding by itself. A row that listens for
 * a key stops listening.
 * @param menu Required. @param family The family; a value that is none is
 * generic.
 */
TB_API void tb_options_menu_show_bindings(tb_options_menu *menu, tb_gamepad_family family);

/** @brief Show whether changes wait in the status line, and the switch's
 * backend, and bind the key a row that listens was given: once a frame,
 * before or after tb_gui_update(). @param menu Required. */
TB_API void tb_options_menu_update(tb_options_menu *menu);

#endif
