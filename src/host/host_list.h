/* The home screen's second view: every demo in a tree of its categories,
 * nested by '/', each category collapsed or expanded, in the screen's
 * `list` tree view. The arrows move, Right opens a category and Left closes
 * it, Enter or Accept opens a category or plays a demo, and a double click
 * plays one.
 *
 * Threading: stage-owned, on the thread that runs the GUI. */
#ifndef TB_HOST_LIST_H
#define TB_HOST_LIST_H

#include "badger/host.h"

#include "badger/gui.h"

#include <stddef.h>

/* Told of the demo the list's focus is on, as the player moves; and of
 * the demo the player chose to play. */
typedef void tb_host_list_focused(void *user, const tb_host_entry *entry);
typedef void tb_host_list_chosen(void *user, const tb_host_entry *entry);

/* How the list is made. Each pointer is borrowed, and outlives it. */
typedef struct tb_host_list_desc
{
    tb_widget screen;             /* The home screen, loaded from its file. */
    const tb_host_entry *entries; /* The demos. */
    size_t count;
    /* The top-level categories, in the order shown; a category of none is
     * after them. */
    const char *const *categories;
    size_t category_count;
    tb_host_list_focused *focused;
    tb_host_list_chosen *chosen;
    void *user;
} tb_host_list_desc;

typedef struct tb_host_list tb_host_list;

/* Fill the screen's tree with the demos; a screen of none waits for
 * tb_host_list_set_screen(). Never NULL. */
tb_host_list *tb_host_list_create(const tb_host_list_desc *desc);

/* Fill the tree of a screen loaded again. */
void tb_host_list_set_screen(tb_host_list *list, tb_widget screen);

/* NULL is ignored. The tree stays with the screen. */
void tb_host_list_destroy(tb_host_list *list);

/* Once a frame: tell `focused` when the focus moved to another demo. */
void tb_host_list_update(tb_host_list *list);

/* The demo of the item the focus is on; NULL on a category. */
const tb_host_entry *tb_host_list_focused_entry(const tb_host_list *list);

/* The tree view, for tests. */
tb_widget tb_host_list_tree(const tb_host_list *list);

#endif
