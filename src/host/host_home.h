/* The home screen: the focused demo's hero, over one of two views: rows of
 * cards (below), or a tree of categories (host_list.h), which the bar's
 * `view` button and Control+Tab, or a gamepad's shoulders, switch between.
 *
 * The rows: the focused demo's hero (its title, category,
 * description and backends, in the screen's `hero` labels) over rows of
 * cards by category, drawn in the screen's `rows` widget, of the kind
 * "host_rows", which takes the focus, the arrows, Accept, the mouse and the
 * wheel. Each card is the
 * picture captured of its demo, or one made for it (host_cards.h).
 *
 * Threading: stage-owned, on the thread that runs the GUI, which renders. */
#ifndef TB_HOST_HOME_H
#define TB_HOST_HOME_H

#include "badger/host.h"
#include "host_rows.h"

#include "badger/gui.h"

#include <stdbool.h>
#include <stddef.h>

/* Told that the player chose a demo. */
typedef void tb_host_home_chosen(void *user, const tb_host_entry *entry);

/* How the home is made. Each pointer is borrowed, and outlives it. */
typedef struct tb_host_home_desc
{
    tb_widget screen;             /* The home screen, loaded from its file. */
    const tb_host_entry *entries; /* The demos. */
    size_t count;
    /* The top-level categories, a row each, in this order. */
    const char *const *categories;
    size_t category_count;
    tb_renderer *renderer; /* Makes the cards' pictures; NULL for none. */
    tb_vfs *files;         /* Where the captured cards are: Cards/<name>.png. */
    tb_host_home_chosen *chosen;
    void *user;
} tb_host_home_desc;

typedef struct tb_host_home tb_host_home;

/* Register the rows' kind, "host_rows", with a GUI, before a layout file
 * that has one is loaded. */
void tb_host_home_register(tb_gui *gui);

/* Make the home over its screen. Never NULL. */
tb_host_home *tb_host_home_create(const tb_host_home_desc *desc);

/* Take the screen loaded again. */
void tb_host_home_set_screen(tb_host_home *home, tb_widget screen);

/* Release it and its cards' pictures, outside a frame. NULL is ignored. */
void tb_host_home_destroy(tb_host_home *home);

/* Ease its scrolling and the focused card's growth over real time: once a
 * frame, before the GUI updates. */
void tb_host_home_update(tb_host_home *home, double seconds);

/* Switch between the rows and the tree of categories, giving the view
 * shown the focus. */
void tb_host_home_toggle_view(tb_host_home *home);

/* Whether the tree of categories is the view shown. */
bool tb_host_home_listing(const tb_host_home *home);

/* Give the view shown the focus. */
void tb_host_home_focus(tb_host_home *home);

/* The rows, for tests. */
const tb_host_rows *tb_host_home_rows(const tb_host_home *home);

#endif
