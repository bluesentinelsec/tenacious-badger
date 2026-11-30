/* The home screen's second view: every demo in a tree of its categories,
 * nested by '/', each category collapsed or expanded, in the screen's
 * `list` tree view. The arrows move, Right opens a category and Left closes
 * it, Enter or Accept opens a category or plays a demo, and a double click
 * plays one.
 *
 * Threading: stage-owned, on the thread that runs the GUI. */
#ifndef DEMO_LIST_H
#define DEMO_LIST_H

#include "demo.h"

#include "badger/gui.h"

#include <stddef.h>

/* Told of the demo the list's focus is on, as the player moves; and of
 * the demo the player chose to play. */
typedef void demo_list_focused(void *user, const demo_entry *entry);
typedef void demo_list_chosen(void *user, const demo_entry *entry);

/* How the list is made. Each pointer is borrowed, and outlives it. */
typedef struct demo_list_desc
{
    tb_widget screen;          /* The home screen, loaded from its file. */
    const demo_entry *entries; /* The demos. */
    size_t count;
    /* The top-level categories, in the order shown; a category of none is
     * after them. */
    const char *const *categories;
    size_t category_count;
    demo_list_focused *focused;
    demo_list_chosen *chosen;
    void *user;
} demo_list_desc;

typedef struct demo_list demo_list;

/* Fill the screen's tree with the demos; a screen of none waits for
 * demo_list_set_screen(). Never NULL. */
demo_list *demo_list_create(const demo_list_desc *desc);

/* Fill the tree of a screen loaded again. */
void demo_list_set_screen(demo_list *list, tb_widget screen);

/* NULL is ignored. The tree stays with the screen. */
void demo_list_destroy(demo_list *list);

/* Once a frame: tell `focused` when the focus moved to another demo. */
void demo_list_update(demo_list *list);

/* The demo of the item the focus is on; NULL on a category. */
const demo_entry *demo_list_focused_entry(const demo_list *list);

/* The tree view, for tests. */
tb_widget demo_list_tree(const demo_list *list);

#endif
