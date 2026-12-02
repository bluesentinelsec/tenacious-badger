/** @file options_menu.h
 * @brief An options menu over the engine's settings: a screen of the
 * retained GUI, laid out by a layout file, whose widgets are bound to the
 * settings, with Apply, Revert, Defaults, Back, and the graphics device
 * switched while the game runs.
 *
 * A game loads the screen from its layout file (tb_gui_load_file()), whose
 * variables bind its widgets to settings, deferred, as an options menu's
 * are (tb_var_bind_setting_deferred()). The options menu then gives the
 * screen what every options menu does:
 *
 * - **Commands**, by the names the layout file gives its buttons:
 *   `apply_options` gives the settings the changes and saves the player's
 *   file; `revert_options` puts the widgets back as the settings are;
 *   `default_options` sets them to the defaults; `switch_renderer` moves the
 *   renderer to the next backend this build has, at once.
 * - **Back** (tb_options_menu_back(), and Escape or a gamepad's B on the
 *   screen): with changes not applied, asks whether to keep them (Yes
 *   applies, No reverts, Cancel stays); then tells the game, which shows the
 *   screen it came from.
 * - **What code fills in**: the displays' names in the monitor's list, the
 *   switch button's text, and a status line while changes wait.
 *
 * The widgets are found by their paths under the screen, as the host's options
 * file names them: `panel/tabs/display/monitor`, `panel/tabs/graphics/switch_renderer`,
 * and `panel/bar/status`. A screen without one goes without it.
 *
 * See docs/gui.md for layout files and docs/settings.md for the settings.
 *
 * @par Threading
 * Stage-owned: every function is called on the thread that runs the GUI,
 * which renders.
 */
#ifndef TB_OPTIONS_MENU_H
#define TB_OPTIONS_MENU_H

#include "badger/api.h"
#include "badger/engine_settings.h"
#include "badger/gui.h"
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
 * switched to d3d11". */
typedef void tb_options_menu_trace(void *user, const char *what);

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
    /** Optional: the renderer `switch_renderer` moves; NULL hides the
     * switch. */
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
    tb_options_menu_closed *closed; /**< Optional: Back left the menu. */
    tb_options_menu_trace *trace;   /**< Optional: what the menu did. */
    void *user;                     /**< Given to `closed` and `trace`. */
} tb_options_menu_desc;

/**
 * @brief Make an options menu over a screen: register its commands with the
 * GUI, bind Back on the screen, and fill in what code gives it.
 * @param gui Required: the GUI the screen is in. The commands are the GUI's
 * until the menu is destroyed.
 * @param desc Required.
 * @return The menu; never NULL.
 * @par Errors Exhaustion calls the memory failure handler and ends the process.
 */
TB_API tb_options_menu *tb_options_menu_create(tb_gui *gui, const tb_options_menu_desc *desc);

/** @brief Release a menu, unregistering its commands. The screen stays.
 * @param menu NULL is ignored. */
TB_API void tb_options_menu_destroy(tb_options_menu *menu);

/**
 * @brief Take the screen once its file is loaded, or loaded again, as a
 * watch of its file reloads it: bind it as the first was.
 * @param menu Required. @param screen The screen now.
 */
TB_API void tb_options_menu_set_screen(tb_options_menu *menu, tb_widget screen);

/** @brief Give the settings the screen's changes, and save the player's
 * file; a value out of its range is kept as it was, and a dialog says so.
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
 * @return Whether the renderer moved.
 */
TB_API bool tb_options_menu_switch_renderer(tb_options_menu *menu);

/** @brief Show whether changes wait in the status line, and the switch's
 * backend: once a frame, after tb_gui_update(). @param menu Required. */
TB_API void tb_options_menu_update(tb_options_menu *menu);

#endif
