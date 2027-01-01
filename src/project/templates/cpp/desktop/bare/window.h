// The window: what is in it.
#ifndef WINDOW_H
#define WINDOW_H

#include "badger/app.h"

struct Window
{
    tb_widget greeting = {};

    // Fills a GUI with the window's widgets. A test does this with no window on the screen.
    void build(tb_gui *gui);
};

// The window as an application: what badger calls to start it. badger opens the window, draws
// it and closes it. `window` is borrowed until then.
tb_app_desc describe_window(Window &window);

#endif
