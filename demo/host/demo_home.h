/* The home screen: the focused demo's hero, over one of two views: rows of
 * cards (below), or a tree of categories (demo_list.h), which the bar's
 * `view` button and Control+Tab, or a gamepad's shoulders, switch between.
 *
 * The rows: the focused demo's hero (its title, category,
 * description and backends, in the screen's `hero` labels) over rows of
 * cards by category, drawn in the screen's `rows` widget, of the kind
 * "demo_rows", which takes the focus, the arrows, Accept, the mouse and the
 * wheel. Each card is the
 * picture captured of its demo, or one made for it (demo_cards.h).
 *
 * Threading: stage-owned, on the thread that runs the GUI, which renders. */
#ifndef DEMO_HOME_H
#define DEMO_HOME_H

#include "demo.h"
#include "demo_rows.h"

#include "badger/gui.h"

#include <stdbool.h>
#include <stddef.h>

/* Told that the player chose a demo. */
typedef void demo_home_chosen(void *user, const demo_entry *entry);

/* How the home is made. Each pointer is borrowed, and outlives it. */
typedef struct demo_home_desc
{
    tb_widget screen;          /* The home screen, loaded from its file. */
    const demo_entry *entries; /* The demos. */
    size_t count;
    /* The top-level categories, a row each, in this order. */
    const char *const *categories;
    size_t category_count;
    tb_renderer *renderer; /* Makes the cards' pictures; NULL for none. */
    tb_vfs *files;         /* Where the captured cards are: Cards/<name>.png. */
    demo_home_chosen *chosen;
    void *user;
} demo_home_desc;

typedef struct demo_home demo_home;

/* Register the rows' kind, "demo_rows", with a GUI, before a layout file
 * that has one is loaded. */
void demo_home_register(tb_gui *gui);

/* Make the home over its screen. Never NULL. */
demo_home *demo_home_create(const demo_home_desc *desc);

/* Take the screen loaded again. */
void demo_home_set_screen(demo_home *home, tb_widget screen);

/* Release it and its cards' pictures, outside a frame. NULL is ignored. */
void demo_home_destroy(demo_home *home);

/* Ease its scrolling and the focused card's growth over real time: once a
 * frame, before the GUI updates. */
void demo_home_update(demo_home *home, double seconds);

/* Switch between the rows and the tree of categories, giving the view
 * shown the focus. */
void demo_home_toggle_view(demo_home *home);

/* Whether the tree of categories is the view shown. */
bool demo_home_listing(const demo_home *home);

/* Give the view shown the focus. */
void demo_home_focus(demo_home *home);

/* The rows, for tests. */
const demo_rows *demo_home_rows(const demo_home *home);

#endif
