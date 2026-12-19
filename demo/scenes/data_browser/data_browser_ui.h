/* A data browser's window, built on any GUI: a tool bar with a search
 * field, a table over the store's records, and a status bar. The studio's
 * demo shows it in a window; its tests build it in a GUI without one. */
#ifndef DEMO_DATA_BROWSER_UI_H
#define DEMO_DATA_BROWSER_UI_H

#include "data_store.h"

#include "badger/gui.h"

typedef struct data_browser
{
    data_store store;
    tb_gui *gui;
    tb_widget table;
    tb_widget search;  /* the entry that filters */
    tb_widget status;  /* how many rows are shown and chosen */
    tb_widget message; /* what the last edit, import or export said */
    tb_var filter;     /* the search field's text */
    /* Where Export writes and Import reads; "" when the demo found no
     * place of the user's. */
    char path[512];
} data_browser;

/* Build the window in a GUI's root over a store of `count` generated
 * records. The browser outlives the GUI's widgets, and is closed with
 * data_browser_close(). */
void data_browser_open(data_browser *browser, tb_gui *gui, size_t count);
void data_browser_close(data_browser *browser);

/* What its buttons do, for the demo's menu and its tests alike. */
void data_browser_add(data_browser *browser);
size_t data_browser_delete_selected(data_browser *browser);
bool data_browser_export(data_browser *browser);
bool data_browser_import(data_browser *browser);

#endif
