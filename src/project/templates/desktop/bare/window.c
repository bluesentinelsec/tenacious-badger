#include "window.h"

void window_build(window *state, tb_gui *gui)
{
    const tb_label_desc greeting = {.text = "Hello"};
    const tb_grid_options middle = {.padx = {24.0f, 24.0f}, .pady = {24.0f, 24.0f}};

    state->greeting = tb_label(tb_gui_root(gui), &greeting);
    (void)tb_grid(state->greeting, &middle);
}

/* The window is open. Returning false ends the program. */
static bool window_start(tb_app *app, void *user)
{
    window_build((window *)user, tb_app_gui(app));
    return true;
}

tb_app_desc window_describe(window *state)
{
    tb_app_desc description = {0};

    description.profile = tb_app_profile_desktop();
    description.callbacks.start = window_start;
    description.callbacks.user = state;
    return description;
}
