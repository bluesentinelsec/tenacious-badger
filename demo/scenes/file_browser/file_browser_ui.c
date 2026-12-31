/* A file browser's window: see file_browser_ui.h. Everything here is the
 * GUI's side; the entries and their rules are file_list.c's. */
#include "file_browser_ui.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/window.h"

#include <string.h>

/* ---------------------------------------------------------------------------
 * What the window says.
 * ------------------------------------------------------------------------- */

static void browser_say(file_browser *browser, const char *message)
{
    (void)tb_widget_set_text(browser->message, message);
}

static size_t browser_selected(const file_browser *browser)
{
    return browser->view == FILE_VIEW_LIST ? tb_table_view_selection(browser->table, NULL, 0)
                                           : tb_iconview_selection(browser->grid, NULL, 0);
}

static void browser_count(file_browser *browser)
{
    char text[128] = {0};

    (void)tb_fmt_buffer(text, sizeof(text), "%zu of %zu entries, %zu chosen", browser->shown_count,
                        browser->list.count, browser_selected(browser));
    (void)tb_widget_set_text(browser->status, text);
}

/* ---------------------------------------------------------------------------
 * The rows shown: those the search leaves.
 * ------------------------------------------------------------------------- */

static int browser_fold(char letter)
{
    return letter >= 'A' && letter <= 'Z' ? letter - 'A' + 'a' : letter;
}

/* Whether a name holds a text, the case of ASCII letters ignored. */
static bool browser_holds(const char *name, tb_text text)
{
    const size_t length = tb_str_length(name);

    if (text.length == 0)
    {
        return true;
    }
    for (size_t from = 0; from + text.length <= length; from++)
    {
        size_t at = 0;

        while (at < text.length && browser_fold(name[from + at]) == browser_fold(text.bytes[at]))
        {
            at++;
        }
        if (at == text.length)
        {
            return true;
        }
    }
    return false;
}

static bool browser_row_shown(void *user, size_t row)
{
    const file_browser *const browser = (const file_browser *)user;

    return browser_holds(browser->list.entries[row].name, tb_var_get_text(browser->filter));
}

/* The list or the search changed: say again which rows are shown, and
 * have both views ask again. Nothing stays chosen, since entries are
 * chosen by their rows. */
static void browser_refresh(file_browser *browser)
{
    tb_free(browser->shown);
    browser->shown = (size_t *)tb_calloc(browser->list.count > 0 ? browser->list.count : 1,
                                         sizeof(*browser->shown));
    browser->shown_count = 0;
    for (size_t row = 0; row < browser->list.count; row++)
    {
        if (browser_row_shown(browser, row))
        {
            browser->shown[browser->shown_count] = row;
            browser->shown_count++;
        }
    }
    tb_table_view_clear_selection(browser->table);
    tb_iconview_clear_selection(browser->grid);
    (void)tb_table_view_set_filter(browser->table, browser_row_shown, browser);
    (void)tb_table_view_refresh(browser->table);
    (void)tb_iconview_refresh(browser->grid);
    browser_count(browser);
}

size_t file_browser_grid_row(const file_browser *browser, size_t index)
{
    return index < browser->shown_count ? browser->shown[index] : SIZE_MAX;
}

/* ---------------------------------------------------------------------------
 * The list, as the table's data source and the grid's.
 * ------------------------------------------------------------------------- */

static size_t browser_row_count(void *user)
{
    const file_browser *const browser = (const file_browser *)user;
    return browser->list.count;
}

static tb_text browser_cell_text(void *user, size_t row, size_t column, char *buffer,
                                 size_t capacity)
{
    const file_browser *const browser = (const file_browser *)user;
    return file_list_cell(&browser->list, row, (file_column)column, buffer, capacity);
}

static int browser_compare(void *user, size_t left, size_t right, size_t column)
{
    const file_browser *const browser = (const file_browser *)user;
    return file_list_compare(&browser->list, left, right, (file_column)column);
}

/* A name typed into a cell: the entry is renamed, or the list says why not. */
static bool browser_set_text(void *user, size_t row, size_t column, tb_text text,
                             const char **reason)
{
    file_browser *const browser = (file_browser *)user;

    if (column != FILE_COLUMN_NAME)
    {
        *reason = "Only a name is edited.";
        return false;
    }
    return file_list_rename(&browser->list, row, text, reason);
}

static size_t browser_grid_count(void *user)
{
    const file_browser *const browser = (const file_browser *)user;
    return browser->shown_count;
}

static tb_text browser_grid_label(void *user, size_t index, char *buffer, size_t capacity)
{
    const file_browser *const browser = (const file_browser *)user;

    (void)buffer;
    (void)capacity;
    return tb_text_from_cstr(browser->list.entries[browser->shown[index]].name);
}

static const tb_image *browser_grid_image(void *user, size_t index)
{
    const file_browser *const browser = (const file_browser *)user;

    return browser->list.entries[browser->shown[index]].directory ? browser->folder_image
                                                                  : browser->file_image;
}

/* What a cell dragged out of the grid carries: its entry's row. */
static bool browser_grid_drag(void *user, size_t index, tb_gui_drag_desc *desc)
{
    file_browser *const browser = (file_browser *)user;

    *desc = TB_LITERAL(tb_gui_drag_desc){.type = FILE_DRAG_TYPE,
                                         .data = &browser->shown[index],
                                         .size = sizeof(browser->shown[index]),
                                         .text = browser->list.entries[browser->shown[index]].name};
    return true;
}

/* ---------------------------------------------------------------------------
 * Going about.
 * ------------------------------------------------------------------------- */

bool file_browser_go(file_browser *browser, const char *path)
{
    const char *reason = "";

    if (!file_list_read(&browser->list, path, &reason))
    {
        browser_say(browser, reason);
        /* The address shows where the browser is, not where it could not go. */
        (void)tb_var_set_text(browser->path, browser->list.path);
        return false;
    }
    (void)tb_var_set_text(browser->path, browser->list.path);
    (void)tb_table_view_sort(browser->table, SIZE_MAX, false);
    browser_refresh(browser);
    browser_say(browser, browser->list.skipped > 0 ? "Some names were too long to show." : "");
    return true;
}

bool file_browser_up(file_browser *browser)
{
    char parent[FILE_PATH_SIZE] = {0};

    if (!file_list_parent(&browser->list, parent, sizeof(parent)))
    {
        browser_say(browser, "There is nothing above this.");
        return false;
    }
    return file_browser_go(browser, parent);
}

bool file_browser_activate(file_browser *browser, size_t row)
{
    char path[FILE_PATH_SIZE] = {0};
    char text[FILE_NAME_SIZE + 64] = {0};

    if (row >= browser->list.count)
    {
        return false;
    }
    const file_entry *const entry = &browser->list.entries[row];
    if (!entry->directory)
    {
        char size[32] = {0};

        file_size_text(entry->size, size, sizeof(size));
        (void)tb_fmt_buffer(text, sizeof(text), "%s: %s, %s", entry->name, file_entry_kind(entry),
                            size);
        browser_say(browser, text);
        return true;
    }
    if (!file_list_path_of(&browser->list, row, path, sizeof(path)))
    {
        browser_say(browser, "A folder that is on no disk has nothing in it.");
        return true;
    }
    (void)file_browser_go(browser, path);
    return true;
}

void file_browser_set_view(file_browser *browser, file_view view)
{
    browser->view = view;
    tb_widget_set_visible(browser->table, view == FILE_VIEW_LIST);
    tb_widget_set_visible(browser->grid, view == FILE_VIEW_GRID);
    (void)tb_segmented_select(browser->views, (size_t)view);
    (void)tb_widget_focus(view == FILE_VIEW_LIST ? browser->table : browser->grid);
    browser_count(browser);
}

/* ---------------------------------------------------------------------------
 * Its widgets' commands.
 * ------------------------------------------------------------------------- */

static void browser_on_up(const tb_gui_event *event, void *user)
{
    (void)event;
    (void)file_browser_up((file_browser *)user);
}

/* The Disk button: the directory the program named. */
static void browser_on_disk(const tb_gui_event *event, void *user)
{
    file_browser *const browser = (file_browser *)user;

    (void)event;
    if (browser->home[0] == '\0')
    {
        browser_say(browser, "This program was given no folder to show.");
        return;
    }
    (void)file_browser_go(browser, browser->home);
}

/* Enter in the address: go where it says. */
static void browser_on_address(const tb_gui_event *event, void *user)
{
    file_browser *const browser = (file_browser *)user;
    const tb_text typed = tb_var_get_text(browser->path);
    char path[FILE_PATH_SIZE] = {0};

    if (event->key != TB_KEY_ENTER || typed.length == 0 || typed.length >= sizeof(path))
    {
        return;
    }
    memcpy(path, typed.bytes, typed.length);
    (void)file_browser_go(browser, path);
    tb_gui_accept_event(event);
}

static void browser_on_search(const tb_gui_event *event, void *user)
{
    (void)event;
    browser_refresh((file_browser *)user);
}

static void browser_on_view(const tb_gui_event *event, void *user)
{
    file_browser *const browser = (file_browser *)user;

    (void)event;
    file_browser_set_view(browser, (file_view)tb_segmented_current(browser->views));
}

static void browser_on_select(const tb_gui_event *event, void *user)
{
    (void)event;
    browser_count((file_browser *)user);
}

static void browser_on_table_activate(const tb_gui_event *event, void *user)
{
    file_browser *const browser = (file_browser *)user;

    (void)event;
    (void)file_browser_activate(browser, tb_table_view_active(browser->table));
}

static void browser_on_grid_activate(const tb_gui_event *event, void *user)
{
    file_browser *const browser = (file_browser *)user;

    (void)event;
    (void)file_browser_activate(browser,
                                file_browser_grid_row(browser, tb_iconview_active(browser->grid)));
}

/* A name was edited, or refused. */
static void browser_on_edit(const tb_gui_event *event, void *user)
{
    file_browser *const browser = (file_browser *)user;
    tb_table_view_edit_result result = {0};

    (void)event;
    if (tb_table_view_last_edit(browser->table, &result))
    {
        browser_say(browser, result.refused ? result.reason : "Renamed.");
    }
}

/* Backspace in either view goes up, as a file manager's does. */
static void browser_on_key(const tb_gui_event *event, void *user)
{
    file_browser *const browser = (file_browser *)user;

    if (event->key == TB_KEY_BACKSPACE &&
        !tb_table_view_editing(browser->table, TB_TEMPORARY_ZERO(size_t),
                               TB_TEMPORARY_ZERO(size_t)))
    {
        (void)file_browser_up(browser);
        tb_gui_accept_event(event);
    }
}

/* An entry dragged in the grid was dropped: onto a folder, it moves there. */
static void browser_on_drop(const tb_gui_event *event, void *user)
{
    file_browser *const browser = (file_browser *)user;
    const char *reason = "";
    size_t row = 0;
    char text[FILE_NAME_SIZE * 2 + 32] = {0};

    if (event->drag == NULL || !tb_str_equal(event->drag->type, FILE_DRAG_TYPE) ||
        event->drag->size != sizeof(row))
    {
        return;
    }
    memcpy(&row, event->drag->data, sizeof(row));
    const size_t into =
        file_browser_grid_row(browser, tb_iconview_item_at(browser->grid, event->position));
    tb_gui_accept_event(event);
    if (into == SIZE_MAX || row >= browser->list.count)
    {
        browser_say(browser, "Drop an entry on a folder to move it there.");
        return;
    }
    (void)tb_fmt_buffer(text, sizeof(text), "Moved %s into %s.", browser->list.entries[row].name,
                        browser->list.entries[into].name);
    if (!file_list_move(&browser->list, row, into, &reason))
    {
        browser_say(browser, reason);
        return;
    }
    browser_refresh(browser);
    browser_say(browser, text);
}

/* ---------------------------------------------------------------------------
 * The window.
 * ------------------------------------------------------------------------- */

static void browser_build_bar(file_browser *browser, tb_widget bar)
{
    const tb_widget up = tb_button(
        bar, TB_TEMPORARY(tb_button_desc, .text = "Up", .command = browser_on_up, .user = browser));
    const tb_widget search = tb_entry(bar, TB_TEMPORARY(tb_entry_desc, .variable = browser->filter,
                                                        .placeholder = "Search", .width = 18));
    browser->search = search;

    const tb_widget disk =
        tb_button(bar, TB_TEMPORARY(tb_button_desc, .text = "Disk", .command = browser_on_disk,
                                    .user = browser));

    (void)tb_grid(disk, TB_TEMPORARY(tb_grid_options, .column = 4, .padx = {8.0f, 0.0f}));
    (void)tb_tooltip(disk, TB_TEMPORARY(tb_tooltip_desc, .text = "Show a folder of this computer"));
    (void)tb_grid(up, TB_TEMPORARY(tb_grid_options, .column = 0, .padx = {0.0f, 8.0f}));
    (void)tb_tooltip(
        up, TB_TEMPORARY(tb_tooltip_desc, .text = "The folder above this one (Backspace)"));
    browser->address =
        tb_entry(bar, TB_TEMPORARY(tb_entry_desc, .variable = browser->path, .width = 40));
    (void)tb_grid(browser->address, TB_TEMPORARY(tb_grid_options, .column = 1,
                                                 .sticky = TB_STICKY_EW, .padx = {0.0f, 8.0f}));
    (void)tb_grid_column_configure(bar, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_bind(browser->address, TB_GUI_EVENT_KEY, browser_on_address, browser);
    (void)tb_widget_set_accessible_name(browser->address, "Path");
    (void)tb_grid(search, TB_TEMPORARY(tb_grid_options, .column = 2, .padx = {0.0f, 8.0f}));
    (void)tb_bind(search, TB_GUI_EVENT_CHANGED, browser_on_search, browser);
    (void)tb_widget_set_accessible_name(search, "Search");
    browser->views = tb_segmented(bar, TB_TEMPORARY(tb_segmented_desc, .values = "List\nGrid",
                                                    .command = browser_on_view, .user = browser));
    (void)tb_grid(browser->views, TB_TEMPORARY(tb_grid_options, .column = 3));
}

void file_browser_open(file_browser *browser, tb_gui *gui, size_t count)
{
    static const float widths[FILE_COLUMN_COUNT] = {360.0f, 110.0f, 170.0f, 110.0f};
    const tb_widget root = tb_gui_root(gui);
    const tb_widget bar = tb_toolbar(root);
    const tb_widget status = tb_statusbar(root);

    browser->gui = gui;
    browser->path = tb_var_string(gui, "");
    browser->filter = tb_var_string(gui, "");
    file_list_generate(&browser->list, count, 20261217u);
    (void)tb_grid_column_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_row_configure(root, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid(bar, TB_TEMPORARY(tb_grid_options, .row = 0, .sticky = TB_STICKY_EW));
    (void)tb_grid(status, TB_TEMPORARY(tb_grid_options, .row = 2, .sticky = TB_STICKY_EW));
    browser_build_bar(browser, bar);

    browser->table =
        tb_table_view(root, TB_TEMPORARY(tb_table_view_desc,
                                         .source = {.user = browser,
                                                    .row_count = browser_row_count,
                                                    .cell_text = browser_cell_text,
                                                    .compare = browser_compare,
                                                    .set_text = browser_set_text},
                                         .selectmode = TB_LISTBOX_EXTENDED, .height = 18,
                                         .striped = true, .command = browser_on_select,
                                         .activate_command = browser_on_table_activate,
                                         .edit_command = browser_on_edit, .user = browser));
    for (int32_t column = 0; column < FILE_COLUMN_COUNT; column++)
    {
        (void)tb_table_view_add_column(
            browser->table,
            TB_TEMPORARY(tb_table_view_column_desc,
                         .heading = file_column_name((file_column)column), .width = widths[column],
                         .align =
                             column == FILE_COLUMN_SIZE ? TB_FONT_ALIGN_RIGHT : TB_FONT_ALIGN_LEFT,
                         .editable = column == FILE_COLUMN_NAME));
    }
    (void)tb_grid(browser->table,
                  TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_NSEW));
    (void)tb_bind(browser->table, TB_GUI_EVENT_KEY, browser_on_key, browser);

    /* The grid is in the table's cell: one of them is shown. */
    browser->grid = tb_iconview(
        root, TB_TEMPORARY(tb_iconview_desc,
                           .source = {.user = browser,
                                      .count = browser_grid_count,
                                      .label = browser_grid_label,
                                      .image = browser_grid_image,
                                      .drag = browser_grid_drag},
                           .selectmode = TB_LISTBOX_EXTENDED, .cell_width = 132.0f,
                           .cell_height = 104.0f, .command = browser_on_select,
                           .activate_command = browser_on_grid_activate, .user = browser));
    (void)tb_grid(browser->grid, TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_NSEW));
    (void)tb_bind(browser->grid, TB_GUI_EVENT_KEY, browser_on_key, browser);
    (void)tb_bind(browser->grid, TB_GUI_EVENT_DROP, browser_on_drop, browser);

    browser->status = tb_label(status, TB_TEMPORARY(tb_label_desc, .text = ""));
    browser->message = tb_label(
        status, TB_TEMPORARY(tb_label_desc,
                             .text = "Double-click a folder to open it; press F2 to rename."));
    (void)tb_grid_column_configure(status, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid(browser->status,
                  TB_TEMPORARY(tb_grid_options, .column = 0, .sticky = TB_STICKY_W));
    (void)tb_grid(browser->message,
                  TB_TEMPORARY(tb_grid_options, .column = 1, .sticky = TB_STICKY_E));
    browser_refresh(browser);
    file_browser_set_view(browser, FILE_VIEW_LIST);
}

void file_browser_close(file_browser *browser)
{
    tb_free(browser->shown);
    browser->shown = NULL;
    browser->shown_count = 0;
    file_list_free(&browser->list);
}
