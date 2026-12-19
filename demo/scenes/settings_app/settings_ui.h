/* A settings application's window, built on any GUI: the pages' names in a
 * list, the page chosen as an inspector made from the preferences' table of
 * fields, and Defaults, Cancel and Apply. What is applied changes the
 * window itself: its look, and whether it is dark. The studio's demo shows
 * it in a window; its tests build it in a GUI without one. */
#ifndef DEMO_SETTINGS_UI_H
#define DEMO_SETTINGS_UI_H

#include "prefs.h"

#include "badger/gui.h"

/* A settings window is built where it stays: its widgets point at it. */
typedef struct settings_app
{
    prefs applied; /* what is in force, and in the file */
    prefs edited;  /* what the window shows: applied, and what was changed */
    tb_gui *gui;
    tb_widget pages;     /* the list of categories */
    tb_widget inspector; /* the fields of the page chosen */
    tb_widget apply;
    tb_widget cancel;
    tb_widget defaults;
    tb_widget message;
    prefs_category page;
    /* The page's fields as the inspector's source: read and written
     * through this window, so that an edit is checked first. */
    tb_inspector_source page_source;
    /* Where Apply writes the preferences, and where they are read at
     * first; "" keeps them in memory alone. */
    char path[512];
} settings_app;

/* Build the window in a GUI's root. With a path, the preferences are read
 * from its file when there is one. Closed with settings_app_close(), which
 * releases nothing of the GUI's. */
void settings_app_open(settings_app *app, tb_gui *gui, const char *path);
void settings_app_close(settings_app *app);

/* Whether what the window shows differs from what is applied. */
bool settings_app_dirty(const settings_app *app);

void settings_app_show_page(settings_app *app, prefs_category page);

/* What its buttons do. Apply puts the edits in force, in the window and in
 * the file; false when the file could not be written, with the edits in
 * force all the same. Cancel shows what is applied again. Defaults shows
 * the defaults, which Apply then puts in force. */
bool settings_app_apply(settings_app *app);
void settings_app_cancel(settings_app *app);
void settings_app_defaults(settings_app *app);

#endif
