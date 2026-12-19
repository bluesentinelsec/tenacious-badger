/* A file browser's window, built on any GUI: a bar with the path, a search
 * field and the choice of view; the entries as a list in columns (a table)
 * or as a grid of icons (an icon view) over the same list; and a status
 * bar. The studio's demo shows it in a window; its tests build it in a GUI
 * without one. */
#ifndef DEMO_FILE_BROWSER_UI_H
#define DEMO_FILE_BROWSER_UI_H

#include "file_list.h"

#include "badger/canvas.h"
#include "badger/gui.h"

/* How the entries are shown. */
typedef enum file_view
{
    FILE_VIEW_LIST,
    FILE_VIEW_GRID
} file_view;

/* The type of what is dragged from the grid: the row of an entry. */
#define FILE_DRAG_TYPE "file-browser-entry"

/* A browser is built where it stays: its widgets' commands point at it. */
typedef struct file_browser
{
    file_list list;
    tb_gui *gui;
    tb_widget table;   /* the list view */
    tb_widget grid;    /* the grid view */
    tb_widget address; /* the entry that holds the path */
    tb_widget search;  /* the entry that filters */
    tb_widget views;   /* the segmented control that chooses the view */
    tb_widget status;
    tb_widget message;
    tb_var path;   /* the address's text */
    tb_var filter; /* the search field's text */
    file_view view;
    /* The rows shown, of the list's: those the search leaves, for the grid,
     * which has no filter of its own. */
    size_t *shown;
    size_t shown_count;
    /* The pictures of the grid's cells; NULL draws labels alone. Borrowed. */
    const tb_image *folder_image;
    const tb_image *file_image;
    /* The directory the Disk button shows; "" when the program gave none. */
    char home[FILE_PATH_SIZE];
} file_browser;

/* Build the window in a GUI's root over `count` generated entries. Closed
 * with file_browser_close(). */
void file_browser_open(file_browser *browser, tb_gui *gui, size_t count);
void file_browser_close(file_browser *browser);

/* Show a directory of the disk; false leaves what is shown, and the status
 * bar says why. file_browser_up() shows the directory above. */
bool file_browser_go(file_browser *browser, const char *path);
bool file_browser_up(file_browser *browser);

/* Open an entry as a double click does: a folder is shown; a file is named
 * in the status bar. false for a row that is not there. */
bool file_browser_activate(file_browser *browser, size_t row);

void file_browser_set_view(file_browser *browser, file_view view);

/* The row of the list a cell of the grid shows. */
size_t file_browser_grid_row(const file_browser *browser, size_t index);

#endif
