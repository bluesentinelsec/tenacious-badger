// The window: what is in it, and what its menus and buttons do.
#ifndef WINDOW_H
#define WINDOW_H

#include "badger/app.h"

struct Window
{
    tb_app *app = nullptr; // None in a test, which has a GUI and no application.
    tb_widget text = {};
    tb_widget status = {};

    // Fills a GUI with the window's widgets. A test does this with no window on the screen.
    void build(tb_gui *gui);

    // Says how many words there are now.
    void show_count();

  private:
    void add_item(tb_widget menu, const char *label, const char *keys, tb_gui_callback *command);
    void build_menus(tb_widget root);
    void build_status(tb_widget root);
};

// The window as an application: what badger calls to start it. badger opens the window, draws
// it and closes it. `window` is borrowed until then.
tb_app_desc describe_window(Window &window);

#endif
