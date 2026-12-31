/* A data browser's window: see data_browser_ui.h. Everything here is the
 * GUI's side; the records and their rules are data_store.c's. */
#include "data_browser_ui.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <string.h>

/* ---------------------------------------------------------------------------
 * The store, as the table's data source.
 * ------------------------------------------------------------------------- */

static size_t browser_row_count(void *user)
{
    const data_browser *const browser = (const data_browser *)user;
    return browser->store.count;
}

static tb_text browser_cell_text(void *user, size_t row, size_t column, char *buffer,
                                 size_t capacity)
{
    const data_browser *const browser = (const data_browser *)user;
    return data_store_cell(&browser->store, row, (data_column)column, buffer, capacity);
}

/* A part that has run out is shown in red, where its quantity is. */
static bool browser_cell_color(void *user, size_t row, size_t column, tb_vec4 *color)
{
    const data_browser *const browser = (const data_browser *)user;

    if (column != DATA_COLUMN_QUANTITY || browser->store.records[row].quantity > 0)
    {
        return false;
    }
    *color = TB_LITERAL(tb_vec4){0.95f, 0.35f, 0.3f, 1.0f};
    return true;
}

static int browser_compare(void *user, size_t left, size_t right, size_t column)
{
    const data_browser *const browser = (const data_browser *)user;
    return data_store_compare(&browser->store, left, right, (data_column)column);
}

static bool browser_set_text(void *user, size_t row, size_t column, tb_text text,
                             const char **reason)
{
    data_browser *const browser = (data_browser *)user;
    return data_store_set(&browser->store, row, (data_column)column, text, reason);
}

/* ---------------------------------------------------------------------------
 * What the window says.
 * ------------------------------------------------------------------------- */

static void browser_say(data_browser *browser, const char *message)
{
    (void)tb_widget_set_text(browser->message, message);
}

static void browser_count(data_browser *browser)
{
    char text[96] = {0};
    const size_t chosen = tb_table_view_selection(browser->table, NULL, 0);

    (void)tb_fmt_buffer(text, sizeof(text), "%zu of %zu rows, %zu chosen",
                        tb_table_view_row_count(browser->table), browser->store.count, chosen);
    (void)tb_widget_set_text(browser->status, text);
}

/* The store's rows changed: the table asks again, and nothing stays chosen,
 * since rows are chosen by their numbers. */
static void browser_rows_changed(data_browser *browser)
{
    tb_table_view_clear_selection(browser->table);
    (void)tb_table_view_refresh(browser->table);
    browser_count(browser);
}

/* ---------------------------------------------------------------------------
 * What its buttons do.
 * ------------------------------------------------------------------------- */

void data_browser_add(data_browser *browser)
{
    const size_t row = data_store_add(&browser->store);

    browser_rows_changed(browser);
    (void)tb_table_view_select(browser->table, row, true);
    (void)tb_table_view_activate(browser->table, row);
    (void)tb_table_view_see(browser->table, row);
    browser_count(browser);
    browser_say(browser, "Added a part. Press F2 to name it.");
}

size_t data_browser_delete_selected(data_browser *browser)
{
    const size_t chosen = tb_table_view_selection(browser->table, NULL, 0);
    char text[64] = {0};

    if (chosen == 0)
    {
        browser_say(browser, "Nothing is chosen.");
        return 0;
    }
    size_t *const rows = (size_t *)tb_calloc(chosen, sizeof(*rows));
    (void)tb_table_view_selection(browser->table, rows, chosen);
    const size_t removed = data_store_remove(&browser->store, rows, chosen);
    tb_free(rows);
    browser_rows_changed(browser);
    (void)tb_fmt_buffer(text, sizeof(text), "Deleted %zu rows.", removed);
    browser_say(browser, text);
    return removed;
}

bool data_browser_export(data_browser *browser)
{
    tb_stream file = {0};
    char text[600] = {0};

    if (browser->path[0] == '\0' ||
        tb_stream_open_file(TB_LITERAL(tb_path_view){browser->path, tb_str_length(browser->path)},
                            TB_FILE_WRITE | TB_FILE_CREATE | TB_FILE_TRUNCATE, NULL,
                            &file) != TB_FS_OK)
    {
        browser_say(browser, "The file could not be written.");
        return false;
    }
    const bool written = data_store_export(&browser->store, &file);
    (void)tb_stream_close(&file);
    (void)tb_fmt_buffer(text, sizeof(text),
                        written ? "Exported %zu rows to %s" : "The file could not be written.",
                        browser->store.count, browser->path);
    browser_say(browser, text);
    return written;
}

bool data_browser_import(data_browser *browser)
{
    tb_stream file = {0};
    uint64_t size = 0;
    size_t line = 0;
    const char *reason = "";
    char text[200] = {0};
    char *bytes = NULL;
    bool read = false;

    if (browser->path[0] == '\0' ||
        tb_stream_open_file(TB_LITERAL(tb_path_view){browser->path, tb_str_length(browser->path)},
                            TB_FILE_READ, NULL, &file) != TB_FS_OK)
    {
        browser_say(browser, "There is no exported file to import.");
        return false;
    }
    if (tb_stream_size(&file, &size) == TB_STREAM_OK && size < SIZE_MAX)
    {
        bytes = (char *)tb_malloc((size_t)size + 1);
        read = tb_stream_read_exact(&file, bytes, (size_t)size) == TB_STREAM_OK;
    }
    (void)tb_stream_close(&file);
    if (!read)
    {
        tb_free(bytes);
        browser_say(browser, "The file could not be read.");
        return false;
    }
    const bool imported =
        data_store_import(&browser->store, tb_text_make(bytes, (size_t)size), &line, &reason);
    tb_free(bytes);
    if (!imported)
    {
        (void)tb_fmt_buffer(text, sizeof(text), "Line %zu: %s Nothing was imported.", line, reason);
        browser_say(browser, text);
        return false;
    }
    browser_rows_changed(browser);
    (void)tb_fmt_buffer(text, sizeof(text), "Imported %zu rows.", browser->store.count);
    browser_say(browser, text);
    return true;
}

/* ---------------------------------------------------------------------------
 * Its widgets' commands.
 * ------------------------------------------------------------------------- */

static void browser_on_add(const tb_gui_event *event, void *user)
{
    (void)event;
    data_browser_add((data_browser *)user);
}

static void browser_on_delete(const tb_gui_event *event, void *user)
{
    (void)event;
    (void)data_browser_delete_selected((data_browser *)user);
}

static void browser_on_export(const tb_gui_event *event, void *user)
{
    (void)event;
    (void)data_browser_export((data_browser *)user);
}

static void browser_on_import(const tb_gui_event *event, void *user)
{
    (void)event;
    (void)data_browser_import((data_browser *)user);
}

static void browser_on_select(const tb_gui_event *event, void *user)
{
    (void)event;
    browser_count((data_browser *)user);
}

/* The search field changed: only the rows that hold its text are shown. */
static void browser_on_search(const tb_gui_event *event, void *user)
{
    data_browser *const browser = (data_browser *)user;
    const tb_text typed = tb_var_get_text(browser->filter);
    char text[64] = {0};
    const size_t length = typed.length < sizeof(text) - 1 ? typed.length : sizeof(text) - 1;

    (void)event;
    if (length > 0)
    {
        memcpy(text, typed.bytes, length);
    }
    (void)tb_table_view_set_filter_text(browser->table, text, NULL, 0);
    browser_count(browser);
}

static void browser_on_sort(const tb_gui_event *event, void *user)
{
    data_browser *const browser = (data_browser *)user;
    bool descending = false;
    const size_t column = tb_table_view_sort_column(browser->table, &descending);
    char text[64] = {0};

    (void)event;
    if (column < DATA_COLUMN_COUNT)
    {
        (void)tb_fmt_buffer(text, sizeof(text), "Sorted by %s, %s.",
                            data_column_name((data_column)column),
                            descending ? "largest first" : "smallest first");
        browser_say(browser, text);
    }
}

/* An edit ended: say what the store said of it. */
static void browser_on_edit(const tb_gui_event *event, void *user)
{
    data_browser *const browser = (data_browser *)user;
    tb_table_view_edit_result result = {0};

    (void)event;
    if (!tb_table_view_last_edit(browser->table, &result))
    {
        return;
    }
    browser_say(browser, result.refused ? result.reason : "Saved.");
}

/* ---------------------------------------------------------------------------
 * The window.
 * ------------------------------------------------------------------------- */

static tb_widget browser_button(tb_widget bar, const char *text, int32_t column,
                                tb_gui_callback *command, data_browser *browser)
{
    const tb_widget button = tb_button(
        bar, TB_TEMPORARY(tb_button_desc, .text = text, .command = command, .user = browser));

    (void)tb_grid(button, TB_TEMPORARY(tb_grid_options, .column = column, .padx = {0.0f, 6.0f}));
    return button;
}

void data_browser_open(data_browser *browser, tb_gui *gui, size_t count)
{
    static const float widths[DATA_COLUMN_COUNT] = {90.0f, 260.0f, 140.0f, 110.0f, 110.0f};
    const tb_widget root = tb_gui_root(gui);
    const tb_widget bar = tb_toolbar(root);
    const tb_widget status = tb_statusbar(root);

    browser->gui = gui;
    data_store_generate(&browser->store, count, 20261217u);
    browser->filter = tb_var_string(gui, "");
    (void)tb_grid_column_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_row_configure(root, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid(bar, TB_TEMPORARY(tb_grid_options, .row = 0, .sticky = TB_STICKY_EW));
    (void)tb_grid(status, TB_TEMPORARY(tb_grid_options, .row = 2, .sticky = TB_STICKY_EW));

    (void)tb_grid(tb_label(bar, TB_TEMPORARY(tb_label_desc, .text = "Search")),
                  TB_TEMPORARY(tb_grid_options, .column = 0, .padx = {0.0f, 6.0f}));
    browser->search =
        tb_entry(bar, TB_TEMPORARY(tb_entry_desc, .variable = browser->filter,
                                   .placeholder = "a name, a category, a number", .width = 28));
    (void)tb_grid(browser->search,
                  TB_TEMPORARY(tb_grid_options, .column = 1, .padx = {0.0f, 16.0f}));
    (void)tb_bind(browser->search, TB_GUI_EVENT_CHANGED, browser_on_search, browser);
    (void)tb_widget_set_accessible_name(browser->search, "Search");
    (void)browser_button(bar, "Add", 2, browser_on_add, browser);
    (void)browser_button(bar, "Delete", 3, browser_on_delete, browser);
    (void)browser_button(bar, "Import", 4, browser_on_import, browser);
    (void)browser_button(bar, "Export", 5, browser_on_export, browser);

    browser->table = tb_table_view(
        root, TB_TEMPORARY(tb_table_view_desc,
                           .source = {.user = browser,
                                      .row_count = browser_row_count,
                                      .cell_text = browser_cell_text,
                                      .cell_color = browser_cell_color,
                                      .compare = browser_compare,
                                      .set_text = browser_set_text},
                           .selectmode = TB_LISTBOX_EXTENDED, .height = 20, .striped = true,
                           .command = browser_on_select, .sort_command = browser_on_sort,
                           .edit_command = browser_on_edit, .user = browser));
    for (int32_t column = 0; column < DATA_COLUMN_COUNT; column++)
    {
        const bool number = column == DATA_COLUMN_ID || column == DATA_COLUMN_QUANTITY ||
                            column == DATA_COLUMN_PRICE;
        (void)tb_table_view_add_column(
            browser->table,
            TB_TEMPORARY(tb_table_view_column_desc,
                         .heading = data_column_name((data_column)column), .width = widths[column],
                         .align = number ? TB_FONT_ALIGN_RIGHT : TB_FONT_ALIGN_LEFT,
                         .editable = column != DATA_COLUMN_ID));
    }
    (void)tb_grid(browser->table,
                  TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_NSEW));

    browser->status = tb_label(status, TB_TEMPORARY(tb_label_desc, .text = ""));
    browser->message =
        tb_label(status, TB_TEMPORARY(tb_label_desc, .text = "Double-click a cell to edit it."));
    (void)tb_grid_column_configure(status, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid(browser->status,
                  TB_TEMPORARY(tb_grid_options, .column = 0, .sticky = TB_STICKY_W));
    (void)tb_grid(browser->message,
                  TB_TEMPORARY(tb_grid_options, .column = 1, .sticky = TB_STICKY_E));
    browser_count(browser);
}

void data_browser_close(data_browser *browser)
{
    data_store_free(&browser->store);
}
