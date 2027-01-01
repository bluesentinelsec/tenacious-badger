#include "window.h"

namespace
{

// The window is open. Returning false ends the program.
bool start(tb_app *app, void *user)
{
    static_cast<Window *>(user)->build(tb_app_gui(app));
    return true;
}

} // namespace

void Window::build(tb_gui *gui)
{
    tb_label_desc hello = {};
    tb_grid_options middle = {};

    hello.text = "Hello";
    greeting = tb_label(tb_gui_root(gui), &hello);
    middle.padx = {24.0f, 24.0f};
    middle.pady = {24.0f, 24.0f};
    (void)tb_grid(greeting, &middle);
}

tb_app_desc describe_window(Window &window)
{
    tb_app_desc description = {};

    description.profile = tb_app_profile_desktop();
    description.callbacks.start = start;
    description.callbacks.user = &window;
    return description;
}
