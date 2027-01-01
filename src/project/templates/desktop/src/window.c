#include "window.h"

#include "badger/fmt.h"
#include "words/words.h"

/* Units between the text, the window's edges and what is below it. */
#define MARGIN 12.0f

/* Says how many words there are now. */
static void show_count(window *state)
{
    const tb_text text = tb_widget_text(state->text);
    const size_t count = words_count(text.bytes, text.length);
    char said[64] = {0};

    (void)tb_fmt_buffer(said, sizeof(said), "%zu %s", count, count == 1 ? "word" : "words");
    (void)tb_widget_set_text(state->status, said);
}

/* The text was typed in. */
static void on_changed(const tb_gui_event *event, void *user)
{
    (void)event;
    show_count((window *)user);
}

/* File > New, Ctrl+N, and the button. */
static void on_clear(const tb_gui_event *event, void *user)
{
    window *const state = (window *)user;

    (void)event;
    (void)tb_widget_set_text(state->text, "");
    show_count(state);
}

/* File > Quit, and Ctrl+Q. */
static void on_quit(const tb_gui_event *event, void *user)
{
    (void)event;
    tb_app_quit(((window *)user)->app, 0);
}

/* View > Light or dark. badger keeps the choice for the next time. */
static void on_appearance(const tb_gui_event *event, void *user)
{
    (void)event;
    (void)tb_app_toggle_appearance(((window *)user)->app);
}

/* An item of a menu. The key that `keys` names, such as "Ctrl+N", chooses it from anywhere
 * in the window; NULL for none. On a Mac, Ctrl is Command. */
static void add_item(window *state, tb_widget menu, const char *label, const char *keys,
                     tb_gui_callback *command)
{
    const tb_menu_item_desc item = {
        .label = label, .accelerator = keys, .command = command, .user = state};
    (void)tb_menu_add(menu, &item);
}

static void build_menus(window *state, tb_widget root)
{
    const tb_grid_options across = {.row = 0, .sticky = TB_STICKY_EW};
    const tb_widget bar = tb_menubar(root);
    const tb_widget file = tb_menu(bar);
    const tb_widget view = tb_menu(bar);

    (void)tb_grid(bar, &across);
    add_item(state, file, "&New", "Ctrl+N", on_clear);
    add_item(state, file, "&Quit", "Ctrl+Q", on_quit);
    add_item(state, view, "&Light or dark", "Ctrl+D", on_appearance);
    (void)tb_menubar_add(bar, "&File", file);
    (void)tb_menubar_add(bar, "&View", view);
}

/* The count at the left, and the button at the right. */
static void build_status(window *state, tb_widget root)
{
    const tb_grid_options across = {.row = 2, .sticky = TB_STICKY_EW};
    const tb_grid_options left = {.sticky = TB_STICKY_W, .padx = {MARGIN, MARGIN}};
    const tb_grid_options right = {.column = 1, .padx = {MARGIN, MARGIN}, .pady = {4.0f, 4.0f}};
    const tb_grid_track grows = {.weight = 1};
    const tb_button_desc clear = {.text = "Clear", .command = on_clear, .user = state};
    const tb_widget bar = tb_statusbar(root);

    (void)tb_grid(bar, &across);
    (void)tb_grid_column_configure(bar, 0, &grows);
    state->status = tb_label(bar, NULL);
    (void)tb_grid(state->status, &left);
    (void)tb_grid(tb_button(bar, &clear), &right);
}

void window_build(window *state, tb_gui *gui)
{
    const tb_grid_options middle = {
        .row = 1, .sticky = TB_STICKY_NSEW, .padx = {MARGIN, MARGIN}, .pady = {MARGIN, MARGIN}};
    const tb_grid_track grows = {.weight = 1};
    const tb_widget root = tb_gui_root(gui);

    /* The row and the column that take what room the window has. */
    (void)tb_grid_row_configure(root, 1, &grows);
    (void)tb_grid_column_configure(root, 0, &grows);
    build_menus(state, root);
    state->text = tb_text_box(root, NULL);
    (void)tb_grid(state->text, &middle);
    (void)tb_bind(state->text, TB_GUI_EVENT_CHANGED, on_changed, state);
    build_status(state, root);
    show_count(state);
    tb_widget_focus(state->text);
}

/* The window is open. Returning false ends the program. */
static bool window_start(tb_app *app, void *user)
{
    window *const state = (window *)user;

    state->app = app;
    window_build(state, tb_app_gui(app));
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
