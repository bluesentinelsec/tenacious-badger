/* What the application runner's sources share: the application's state, and
 * each front's run. The runner (app.c) opens nothing itself; a front opens
 * what it needs, runs, and closes it:
 *
 *   app.c           the runner: the profile chosen, the front run, and what
 *                   an application reads of any front
 *   app_window.c    a window: settings, a window, a renderer, a GUI, a loop
 *   app_terminal.c  a terminal: its screen, and its events
 *
 * No front has a source for itself when it opens nothing: `main` is called
 * by the runner. */
#ifndef TB_APP_INTERNAL_H
#define TB_APP_INTERNAL_H

#include "badger/app.h"
#include "badger/shader_cache.h"
#include "badger/ui.h"
#include "badger/vfs.h"

#include <stdbool.h>
#include <stdint.h>

struct tb_app
{
    const tb_app_desc *desc;
    tb_app_profile profile; /* the description's, with its changes */
    int status;
    bool quitting;
    bool started; /* start was called, and returned true */

    /* Stop the front's own loop, for tb_app_quit(): set by a front that
     * has one, so that the runner names no front's modules. */
    void (*quit_front)(tb_app *app);

    /* A window's. */
    tb_settings *settings;
    bool owns_settings;
    tb_engine_settings own_engine; /* the engine's settings, when the runner made them */
    const tb_engine_settings *engine;
    char *player_path;         /* the player's settings file, when the runner keeps one */
    uint64_t settings_version; /* of the registry, when the run began */
    tb_window_system *system;
    tb_window *window;
    tb_vfs *shader_files;
    tb_shader_cache *shader_cache;
    tb_renderer *renderer;
    tb_font_catalog *catalog;
    tb_ui_fonts fonts;
    tb_gui *gui;
    tb_game_loop *loop;
    tb_camera camera;
    tb_vec4 clear;
    bool clear_chosen; /* the application set it: it no longer follows the look */
    uint64_t vsync_version;

    /* A terminal's. */
    tb_terminal *terminal;
    bool owns_terminal;
    bool was_raw;
    tb_screen *screen;
};

/* Say that the run failed, on standard error, and make its status a
 * failure's. */
void tb_app_fail(tb_app *app, const char *what, const char *why);

/* Call the application's start; false when it refused. */
bool tb_app_start(tb_app *app);

/* Call the application's stop, when its start was called and returned true. */
void tb_app_stop(tb_app *app);

/* Run an application with a window: open its settings, its window, its
 * renderer, its GUI and its loop, run the loop, and close them all. */
void tb_app_run_window(tb_app *app);

/* Run an application in a terminal: open its screen, draw and wait for
 * events until it quits, and give the terminal back as it was. */
void tb_app_run_terminal(tb_app *app);

#endif
