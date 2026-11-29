/* The home screen's demos: a button for each, in the screen's `panel/demos`
 * frame, which plays it.
 *
 * Threading: stage-owned, on the thread that runs the GUI. */
#ifndef DEMO_HOME_H
#define DEMO_HOME_H

#include "demo.h"

#include "badger/gui.h"

#include <stddef.h>

/* Where the demos go, under the home screen. */
#define DEMO_HOME_DEMOS_PATH "panel/demos"

/* Told that the player chose a demo. */
typedef void demo_home_chosen(void *user, const demo_entry *entry);

typedef struct demo_home demo_home;

/* Make the home's demos under a screen. `entries` is borrowed. Never NULL. */
demo_home *demo_home_create(tb_widget screen, const demo_entry *entries, size_t count,
                            demo_home_chosen *chosen, void *user);

/* Make them again under a screen loaded again. */
void demo_home_set_screen(demo_home *home, tb_widget screen);

/* NULL is ignored. The widgets stay with the screen. */
void demo_home_destroy(demo_home *home);

#endif
