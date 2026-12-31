/* The window: what is in it, and what its menus and buttons do. */
#ifndef WINDOW_H
#define WINDOW_H

#include "badger/app.h"

typedef struct window
{
    tb_app *app; /* NULL in a test, which has a GUI and no application. */
    tb_widget text;
    tb_widget status;
} window;

/* The window as an application: what badger calls to start it. badger opens the window,
 * draws it and closes it. `state` is borrowed until then. */
tb_app_desc window_describe(window *state);

/* Fills a GUI with the window's widgets. A test does this with no window on the screen. */
void window_build(window *state, tb_gui *gui);

#endif
