#include "window.h"

#include "words/words.h"

#include <string>
#include <string_view>

namespace
{

// Units between the text, the window's edges and what is below it.
constexpr float margin = 12.0f;

Window &window_of(void *user)
{
    return *static_cast<Window *>(user);
}

// The text was typed in.
void on_changed(const tb_gui_event * /*event*/, void *user)
{
    window_of(user).show_count();
}

// File > New, Ctrl+N, and the button.
void on_clear(const tb_gui_event * /*event*/, void *user)
{
    (void)tb_widget_set_text(window_of(user).text, "");
    window_of(user).show_count();
}

// File > Quit, and Ctrl+Q.
void on_quit(const tb_gui_event * /*event*/, void *user)
{
    tb_app_quit(window_of(user).app, 0);
}

// View > Light or dark. badger keeps the choice for the next time.
void on_appearance(const tb_gui_event * /*event*/, void *user)
{
    (void)tb_app_toggle_appearance(window_of(user).app);
}

// The window is open. Returning false ends the program.
bool start(tb_app *app, void *user)
{
    window_of(user).app = app;
    window_of(user).build(tb_app_gui(app));
    return true;
}

} // namespace

void Window::show_count()
{
    const tb_text typed = tb_widget_text(text);
    const std::size_t count = count_words(std::string_view(typed.bytes, typed.length));

    (void)tb_widget_set_text(status,
                             (std::to_string(count) + (count == 1 ? " word" : " words")).c_str());
}

// An item of a menu. The key that `keys` names, such as "Ctrl+N", chooses it from anywhere in
// the window; none where it is null. On a Mac, Ctrl is Command.
void Window::add_item(tb_widget menu, const char *label, const char *keys, tb_gui_callback *command)
{
    tb_menu_item_desc item = {};

    item.label = label;
    item.accelerator = keys;
    item.command = command;
    item.user = this;
    (void)tb_menu_add(menu, &item);
}

void Window::build_menus(tb_widget root)
{
    const tb_widget bar = tb_menubar(root);
    const tb_widget file = tb_menu(bar);
    const tb_widget view = tb_menu(bar);
    tb_grid_options across = {};

    across.sticky = TB_STICKY_EW;
    (void)tb_grid(bar, &across);
    add_item(file, "&New", "Ctrl+N", on_clear);
    add_item(file, "&Quit", "Ctrl+Q", on_quit);
    add_item(view, "&Light or dark", "Ctrl+D", on_appearance);
    (void)tb_menubar_add(bar, "&File", file);
    (void)tb_menubar_add(bar, "&View", view);
}

// The count at the left, and the button at the right.
void Window::build_status(tb_widget root)
{
    const tb_widget bar = tb_statusbar(root);
    tb_grid_options across = {};
    tb_grid_options left = {};
    tb_grid_options right = {};
    tb_grid_track grows = {};
    tb_button_desc clear = {};

    across.row = 2;
    across.sticky = TB_STICKY_EW;
    (void)tb_grid(bar, &across);
    grows.weight = 1;
    (void)tb_grid_column_configure(bar, 0, &grows);
    left.sticky = TB_STICKY_W;
    left.padx = {margin, margin};
    status = tb_label(bar, nullptr);
    (void)tb_grid(status, &left);
    right.column = 1;
    right.padx = {margin, margin};
    right.pady = {4.0f, 4.0f};
    clear.text = "Clear";
    clear.command = on_clear;
    clear.user = this;
    (void)tb_grid(tb_button(bar, &clear), &right);
}

void Window::build(tb_gui *gui)
{
    const tb_widget root = tb_gui_root(gui);
    tb_grid_options middle = {};
    tb_grid_track grows = {};

    // The row and the column that take what room the window has.
    grows.weight = 1;
    (void)tb_grid_row_configure(root, 1, &grows);
    (void)tb_grid_column_configure(root, 0, &grows);
    build_menus(root);
    middle.row = 1;
    middle.sticky = TB_STICKY_NSEW;
    middle.padx = {margin, margin};
    middle.pady = {margin, margin};
    text = tb_text_box(root, nullptr);
    (void)tb_grid(text, &middle);
    (void)tb_bind(text, TB_GUI_EVENT_CHANGED, on_changed, this);
    build_status(root);
    show_count();
    (void)tb_widget_focus(text);
}

tb_app_desc describe_window(Window &window)
{
    tb_app_desc description = {};

    description.profile = tb_app_profile_desktop();
    description.callbacks.start = start;
    description.callbacks.user = &window;
    return description;
}
