/* The table: the rows of a data source drawn as they are seen and never
 * copied; headings that sort and resize their columns; filters; rows chosen
 * by the mouse and the keyboard, and kept chosen as the rows are sorted and
 * filtered; rows activated; a cell edited in place, taken or refused by its
 * source; scrolling both ways; and the model, rows of text the engine holds
 * whose tables follow it. */
#include "gui_fixture.h"
#include "tb_test.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/ui.h"

#include <string.h>

#define SHEET_ROWS ((size_t)6)
#define NAME_CAPACITY ((size_t)24)

/* A source of six files: a name, a size and a kind each. */
typedef struct sheet
{
    char names[SHEET_ROWS][NAME_CAPACITY];
    int sizes[SHEET_ROWS];
    const char *kinds[SHEET_ROWS];
    size_t rows;
    bool compares; /* it orders its rows itself: sizes as numbers */
    size_t asked;  /* cells asked for */
    size_t sets;
} sheet;

typedef struct table_case
{
    gui_fixture fixture;
    sheet files;
    tb_widget table;
    float row;
    int changes;
    int activations;
    int sorts;
    int edits;
} table_case;

static size_t sheet_count(void *user)
{
    const sheet *const files = user;
    return files->rows;
}

static tb_text sheet_cell(void *user, size_t row, size_t column, char *buffer, size_t capacity)
{
    sheet *const files = user;

    files->asked++;
    if (column == 0)
    {
        return tb_text_from_cstr(files->names[row]);
    }
    if (column == 1)
    {
        const size_t length = tb_fmt_buffer(buffer, capacity, "%d", files->sizes[row]);
        return tb_text_make(buffer, length);
    }
    return tb_text_from_cstr(files->kinds[row]);
}

static bool sheet_color(void *user, size_t row, size_t column, tb_vec4 *color)
{
    const sheet *const files = user;

    if (column != 0 || !tb_str_equal(files->kinds[row], "dir"))
    {
        return false;
    }
    *color = (tb_vec4){0.25f, 0.5f, 0.75f, 1.0f};
    return true;
}

static int sheet_compare(void *user, size_t left, size_t right, size_t column)
{
    const sheet *const files = user;

    if (column == 1)
    {
        return files->sizes[left] - files->sizes[right];
    }
    return tb_text_compare(tb_text_from_cstr(files->names[left]),
                           tb_text_from_cstr(files->names[right]));
}

static bool sheet_set(void *user, size_t row, size_t column, tb_text text, const char **reason)
{
    sheet *const files = user;

    files->sets++;
    if (column != 0 || text.length == 0 || text.length >= NAME_CAPACITY)
    {
        *reason = "A name is needed";
        return false;
    }
    memcpy(files->names[row], text.bytes, text.length);
    files->names[row][text.length] = '\0';
    return true;
}

static void count_change(const tb_gui_event *event, void *user)
{
    table_case *const made = user;

    TB_TEST_EXPECT_UINT(event->kind, ==, TB_GUI_EVENT_COMMAND);
    made->changes++;
}

static void count_activation(const tb_gui_event *event, void *user)
{
    table_case *const made = user;

    (void)event;
    made->activations++;
}

static void count_sort(const tb_gui_event *event, void *user)
{
    table_case *const made = user;

    (void)event;
    made->sorts++;
}

static void count_edit(const tb_gui_event *event, void *user)
{
    table_case *const made = user;

    (void)event;
    made->edits++;
}

static tb_table_source sheet_source(sheet *files)
{
    return (tb_table_source){.user = files,
                             .row_count = sheet_count,
                             .cell_text = sheet_cell,
                             .cell_color = sheet_color,
                             .compare = files->compares ? sheet_compare : NULL,
                             .set_text = sheet_set};
}

/* A table of four rows' height over the six files, with a column of names
 * that is edited, one of sizes at the right, and one of kinds that does not
 * sort. */
static void open_table(table_case *made, tb_listbox_selectmode mode, bool compares)
{
    static const char *const names[SHEET_ROWS] = {"delta", "Alpha", "charlie",
                                                  "bravo", "echo",  "foxtrot"};
    static const int sizes[SHEET_ROWS] = {40, 9, 100, 9, 7, 55};
    static const char *const kinds[SHEET_ROWS] = {"file", "file", "dir", "file", "dir", "file"};

    gui_fixture_open(&made->fixture, 1.0f);
    made->files = (sheet){.rows = SHEET_ROWS, .compares = compares};
    for (size_t row = 0; row < SHEET_ROWS; row++)
    {
        (void)tb_fmt_buffer(made->files.names[row], NAME_CAPACITY, "%s", names[row]);
        made->files.sizes[row] = sizes[row];
        made->files.kinds[row] = kinds[row];
    }
    made->table = tb_table(tb_gui_root(made->fixture.gui),
                           &(tb_table_desc){.source = sheet_source(&made->files),
                                            .selectmode = mode,
                                            .height = 4,
                                            .command = count_change,
                                            .activate_command = count_activation,
                                            .sort_command = count_sort,
                                            .edit_command = count_edit,
                                            .user = made});
    TB_TEST_REQUIRE(tb_grid(made->table, NULL));
    TB_TEST_REQUIRE_UINT(
        tb_table_add_column(
            made->table,
            &(tb_table_column_desc){.heading = "Name", .width = 120.0f, .editable = true}),
        ==, 0);
    TB_TEST_REQUIRE_UINT(
        tb_table_add_column(made->table, &(tb_table_column_desc){.heading = "Size",
                                                                 .width = 60.0f,
                                                                 .align = TB_FONT_ALIGN_RIGHT}),
        ==, 1);
    TB_TEST_REQUIRE_UINT(tb_table_add_column(made->table, &(tb_table_column_desc){.heading = "Kind",
                                                                                  .width = 80.0f,
                                                                                  .no_sort = true}),
                         ==, 2);
    gui_update(&made->fixture);
    /* Its headings and four rows, inside a border of a unit. */
    made->row = (tb_widget_natural_size(made->table).y - 2.0f) / 5.0f;
}

static float offset_of(const table_case *made)
{
    tb_gui_value offset = {0};

    TB_TEST_REQUIRE(tb_widget_get(made->table, "offset", &offset));
    return offset.number;
}

/* A point in a cell, by its place from the top as scrolled now. */
static tb_vec2 cell_at(const table_case *made, size_t place, size_t column)
{
    const tb_canvas_rect rect = tb_widget_rect(made->table);
    float left = rect.x + 1.0f;

    for (size_t at = 0; at < column; at++)
    {
        left += tb_table_column_width(made->table, at);
    }
    return (tb_vec2){left + 12.0f,
                     rect.y + 1.0f + made->row * ((float)place + 1.5f) - offset_of(made)};
}

static tb_vec2 heading_at(const table_case *made, size_t column)
{
    const tb_vec2 cell = cell_at(made, 0, column);
    return (tb_vec2){cell.x, tb_widget_rect(made->table).y + 1.0f + made->row * 0.5f};
}

static void click_at(table_case *made, tb_vec2 at, tb_mouse_button button, uint32_t modifiers)
{
    tb_window_event down =
        gui_mouse_event(&made->fixture, TB_WINDOW_EVENT_MOUSE_BUTTON_DOWN, at.x, at.y);
    tb_window_event up =
        gui_mouse_event(&made->fixture, TB_WINDOW_EVENT_MOUSE_BUTTON_UP, at.x, at.y);

    down.button = button;
    down.modifiers = modifiers;
    up.button = button;
    gui_move(&made->fixture, at.x, at.y);
    tb_gui_feed_event(made->fixture.gui, &down);
    tb_gui_feed_event(made->fixture.gui, &up);
    gui_update(&made->fixture);
}

static void click_place(table_case *made, size_t place, uint32_t modifiers)
{
    click_at(made, cell_at(made, place, 0), TB_MOUSE_BUTTON_LEFT, modifiers);
}

static void double_click(table_case *made, tb_vec2 at)
{
    gui_click(&made->fixture, at);
    gui_click(&made->fixture, at);
}

/* The source's rows as the table shows them, written as their numbers. */
static const char *shown_rows(const table_case *made, char *text, size_t capacity)
{
    size_t used = 0;

    text[0] = '\0';
    for (size_t place = 0; place < tb_table_row_count(made->table); place++)
    {
        used +=
            tb_fmt_buffer(text + used, capacity - used, "%zu", tb_table_row_at(made->table, place));
    }
    return text;
}

/* The command that draws a text, among those of the last update. */
static const tb_ui_command *text_command(const table_case *made, const char *text)
{
    size_t count = 0;
    const tb_ui_command *const commands = tb_gui_commands(made->fixture.gui, &count);

    for (size_t index = 0; index < count; index++)
    {
        if (commands[index].type == TB_UI_COMMAND_TEXT &&
            tb_text_equal(commands[index].text, tb_text_from_cstr(text)))
        {
            return &commands[index];
        }
    }
    return NULL;
}

/* ---------------------------------------------------------------------------
 * Many rows.
 * ------------------------------------------------------------------------- */

typedef struct ledger
{
    size_t rows;
    size_t asked;
} ledger;

static size_t ledger_count(void *user)
{
    const ledger *const book = user;
    return book->rows;
}

static tb_text ledger_cell(void *user, size_t row, size_t column, char *buffer, size_t capacity)
{
    ledger *const book = user;

    book->asked++;
    return tb_text_make(buffer,
                        tb_fmt_buffer(buffer, capacity, column == 0 ? "Record %zu" : "%zu", row));
}

/* A hundred thousand rows are no widget each and no copy: the source is
 * asked for the cells in view, wherever the table is scrolled to, and an
 * update at rest allocates nothing. */
TB_TEST(gui_table, a_hundred_thousand_rows_cost_what_the_window_does)
{
    gui_fixture fixture = {0};
    ledger book = {.rows = 100000};
    tb_gui_stats stats = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget table =
        tb_table(tb_gui_root(fixture.gui),
                 &(tb_table_desc){
                     .source = {.user = &book, .row_count = ledger_count, .cell_text = ledger_cell},
                     .height = 12,
                     .striped = true});
    TB_TEST_REQUIRE(tb_grid(table, NULL));
    (void)tb_table_add_column(table, &(tb_table_column_desc){.heading = "Record"});
    (void)tb_table_add_column(table, &(tb_table_column_desc){.heading = "Number"});
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(tb_table_row_count(table), ==, 100000);
    tb_gui_stats_of(fixture.gui, &stats);
    TB_TEST_EXPECT_UINT(stats.widgets, ==, 2);
    TB_TEST_EXPECT_UINT(stats.commands, <, 80);

    /* A frame asks for the cells of the rows in view, and no other. */
    book.asked = 0;
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(book.asked, >=, 24);
    TB_TEST_EXPECT_UINT(book.asked, <=, 28);
    TB_TEST_REQUIRE(tb_table_see(table, 77777));
    book.asked = 0;
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(book.asked, <=, 28);
    tb_gui_stats_of(fixture.gui, &stats);
    TB_TEST_EXPECT_UINT(stats.commands, <, 80);
    size_t count = 0;
    const tb_ui_command *const commands = tb_gui_commands(fixture.gui, &count);
    bool seen = false;
    for (size_t index = 0; index < count; index++)
    {
        seen = seen || (commands[index].type == TB_UI_COMMAND_TEXT &&
                        tb_text_equal(commands[index].text, TB_TEXT("Record 77777")));
    }
    TB_TEST_EXPECT(seen);

    /* At rest, and scrolled, an update allocates nothing. */
    for (int32_t frame = 0; frame < 8; frame++)
    {
        const tb_gui_value offset = tb_gui_float((float)frame * 500.0f);
        const size_t made = tb_memory_allocations_made();

        TB_TEST_REQUIRE(tb_widget_set(table, "offset", &offset));
        gui_update(&fixture);
        if (frame > 1)
        {
            TB_TEST_EXPECT_UINT(tb_memory_allocations_made() - made, ==, 0);
        }
    }
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * Sorting and filtering.
 * ------------------------------------------------------------------------- */

/* A click on a heading sorts the rows by its column, and again the other
 * way round, with rows that compare equal left in the order they had. */
TB_TEST(gui_table, a_heading_sorts_its_column_one_way_then_the_other)
{
    table_case made = {0};
    char text[32] = {0};
    bool descending = true;

    open_table(&made, TB_LISTBOX_BROWSE, true);
    TB_TEST_EXPECT_STRING(shown_rows(&made, text, sizeof(text)), ==, "012345");
    TB_TEST_EXPECT_UINT(tb_table_sort_column(made.table, &descending), ==, SIZE_MAX);
    TB_TEST_EXPECT(!descending);

    /* By size, as numbers: 7, 9, 9, 40, 55, 100. */
    gui_click(&made.fixture, heading_at(&made, 1));
    TB_TEST_EXPECT_STRING(shown_rows(&made, text, sizeof(text)), ==, "413052");
    TB_TEST_EXPECT_UINT(tb_table_sort_column(made.table, &descending), ==, 1);
    TB_TEST_EXPECT(!descending);
    TB_TEST_EXPECT_INT(made.sorts, ==, 1);
    gui_click(&made.fixture, heading_at(&made, 1));
    TB_TEST_EXPECT_STRING(shown_rows(&made, text, sizeof(text)), ==, "250134");
    TB_TEST_EXPECT_UINT(tb_table_sort_column(made.table, &descending), ==, 1);
    TB_TEST_EXPECT(descending);
    TB_TEST_EXPECT_INT(made.sorts, ==, 2);

    /* Another heading starts from the least again; one that does not sort
     * leaves the rows be. */
    gui_click(&made.fixture, heading_at(&made, 0));
    TB_TEST_EXPECT_STRING(shown_rows(&made, text, sizeof(text)), ==, "132045");
    gui_click(&made.fixture, heading_at(&made, 2));
    TB_TEST_EXPECT_STRING(shown_rows(&made, text, sizeof(text)), ==, "132045");
    TB_TEST_EXPECT_INT(made.sorts, ==, 3);

    /* Sorted by a program, the sort command is not called. */
    TB_TEST_EXPECT(tb_table_sort(made.table, 1, true));
    TB_TEST_EXPECT_STRING(shown_rows(&made, text, sizeof(text)), ==, "250134");
    TB_TEST_EXPECT(tb_table_sort(made.table, SIZE_MAX, true));
    TB_TEST_EXPECT_STRING(shown_rows(&made, text, sizeof(text)), ==, "012345");
    TB_TEST_EXPECT(!tb_table_sort(made.table, 3, false));
    TB_TEST_EXPECT_INT(made.sorts, ==, 3);
    gui_fixture_close(&made.fixture);
}

/* A source that orders nothing is sorted by its cells' text, byte by byte:
 * sizes as text put 100 before 40. */
TB_TEST(gui_table, a_source_without_an_order_is_sorted_by_its_text)
{
    table_case made = {0};
    char text[32] = {0};

    open_table(&made, TB_LISTBOX_BROWSE, false);
    TB_TEST_EXPECT(tb_table_sort(made.table, 1, false));
    TB_TEST_EXPECT_STRING(shown_rows(&made, text, sizeof(text)), ==, "205413");
    TB_TEST_EXPECT(tb_table_sort(made.table, 0, true));
    TB_TEST_EXPECT_STRING(shown_rows(&made, text, sizeof(text)), ==, "540231");
    gui_fixture_close(&made.fixture);
}

static bool only_files(void *user, size_t row)
{
    const sheet *const files = user;
    return tb_str_equal(files->kinds[row], "file");
}

/* Filters leave rows out, by a text in some columns with the case of
 * letters ignored and by a function, both at once; the rows chosen stay
 * chosen through them and through a sort. */
TB_TEST(gui_table, filters_leave_rows_out_and_the_rows_chosen_stay_chosen)
{
    table_case made = {0};
    char text[32] = {0};
    size_t chosen[8] = {0};
    const size_t names[] = {0};

    open_table(&made, TB_LISTBOX_EXTENDED, true);
    TB_TEST_REQUIRE(tb_table_select(made.table, 1, true));
    TB_TEST_REQUIRE(tb_table_select(made.table, 4, true));

    /* "A" is in delta, Alpha, charlie and bravo; "FILE" in the kinds too
     * when every column is looked in. */
    TB_TEST_REQUIRE(tb_table_set_filter_text(made.table, "A", names, 1));
    TB_TEST_EXPECT_STRING(shown_rows(&made, text, sizeof(text)), ==, "0123");
    TB_TEST_EXPECT_UINT(tb_table_row_count(made.table), ==, 4);
    TB_TEST_EXPECT_UINT(tb_table_position_of(made.table, 3), ==, 3);
    TB_TEST_EXPECT_UINT(tb_table_position_of(made.table, 4), ==, SIZE_MAX);
    TB_TEST_EXPECT_UINT(tb_table_row_at(made.table, 4), ==, SIZE_MAX);
    TB_TEST_REQUIRE(tb_table_set_filter_text(made.table, "FILE", NULL, 0));
    TB_TEST_EXPECT_STRING(shown_rows(&made, text, sizeof(text)), ==, "0135");

    /* A function beside the text: files with an "a". */
    TB_TEST_REQUIRE(tb_table_set_filter_text(made.table, "a", names, 1));
    TB_TEST_REQUIRE(tb_table_set_filter(made.table, only_files, &made.files));
    TB_TEST_EXPECT_STRING(shown_rows(&made, text, sizeof(text)), ==, "013");
    /* Sorted, the rows left are those left. */
    TB_TEST_EXPECT(tb_table_sort(made.table, 0, true));
    TB_TEST_EXPECT_STRING(shown_rows(&made, text, sizeof(text)), ==, "031");

    /* Row 4, left out, is chosen still; and row 1 wherever it is shown. */
    TB_TEST_EXPECT(tb_table_selected(made.table, 4));
    TB_TEST_EXPECT(tb_table_selected(made.table, 1));
    TB_TEST_EXPECT_UINT(tb_table_selection(made.table, chosen, 8), ==, 2);
    TB_TEST_EXPECT_UINT(chosen[0], ==, 1);
    TB_TEST_EXPECT_UINT(chosen[1], ==, 4);
    /* A row left out is not made active, nor scrolled to, nor edited. */
    TB_TEST_EXPECT(!tb_table_activate(made.table, 4));
    TB_TEST_EXPECT(!tb_table_see(made.table, 4));
    TB_TEST_EXPECT(!tb_table_edit(made.table, 4, 0));

    TB_TEST_REQUIRE(tb_table_set_filter_text(made.table, NULL, NULL, 0));
    TB_TEST_REQUIRE(tb_table_set_filter(made.table, NULL, NULL));
    TB_TEST_EXPECT_UINT(tb_table_row_count(made.table), ==, 6);
    TB_TEST_EXPECT_STRING(shown_rows(&made, text, sizeof(text)), ==, "540231");

    /* The source's rows change: the table asks again, and a row past the
     * new end is chosen no more. */
    made.files.rows = 3;
    TB_TEST_REQUIRE(tb_table_refresh(made.table));
    TB_TEST_EXPECT_STRING(shown_rows(&made, text, sizeof(text)), ==, "021");
    TB_TEST_EXPECT_UINT(tb_table_selection(made.table, chosen, 8), ==, 1);
    gui_fixture_close(&made.fixture);
}

/* ---------------------------------------------------------------------------
 * The selection.
 * ------------------------------------------------------------------------- */

/* Rows are chosen as a list box's are, by where they are shown: a range
 * from the anchor follows the order on the screen, not the source's. */
TB_TEST(gui_table, rows_are_chosen_by_the_mouse_and_the_keys_as_they_are_shown)
{
    table_case made = {0};
    size_t chosen[8] = {0};

    open_table(&made, TB_LISTBOX_EXTENDED, true);
    /* By size: rows 4, 1, 3, 0, 5, 2. */
    TB_TEST_REQUIRE(tb_table_sort(made.table, 1, false));
    gui_update(&made.fixture);
    click_place(&made, 1, 0);
    TB_TEST_EXPECT_UINT(tb_table_active(made.table), ==, 1);
    TB_TEST_EXPECT_INT(made.changes, ==, 1);
    click_place(&made, 3, TB_MODIFIER_SHIFT);
    TB_TEST_REQUIRE_UINT(tb_table_selection(made.table, chosen, 8), ==, 3);
    TB_TEST_EXPECT_UINT(chosen[0], ==, 0);
    TB_TEST_EXPECT_UINT(chosen[1], ==, 1);
    TB_TEST_EXPECT_UINT(chosen[2], ==, 3);
    click_place(&made, 0, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_table_selected(made.table, 4));
    click_place(&made, 1, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(!tb_table_selected(made.table, 1));
    TB_TEST_EXPECT_INT(made.changes, ==, 4);

    /* A plain click chooses one again; the arrows move down the screen. */
    click_place(&made, 0, 0);
    TB_TEST_EXPECT_UINT(tb_table_selection(made.table, chosen, 8), ==, 1);
    TB_TEST_EXPECT_UINT(chosen[0], ==, 4);
    gui_key(&made.fixture, TB_KEY_DOWN, 0);
    TB_TEST_EXPECT_UINT(tb_table_active(made.table), ==, 1);
    TB_TEST_EXPECT(tb_table_selected(made.table, 1));
    gui_key(&made.fixture, TB_KEY_DOWN, TB_MODIFIER_SHIFT);
    TB_TEST_EXPECT_UINT(tb_table_selection(made.table, chosen, 8), ==, 2);
    gui_key(&made.fixture, TB_KEY_DOWN, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT_UINT(tb_table_active(made.table), ==, 0);
    TB_TEST_EXPECT_UINT(tb_table_selection(made.table, chosen, 8), ==, 2);
    gui_key(&made.fixture, TB_KEY_SPACE, 0);
    TB_TEST_EXPECT(tb_table_selected(made.table, 0));

    /* End, Home and the pages; the table scrolls to its active row. */
    gui_key(&made.fixture, TB_KEY_END, 0);
    TB_TEST_EXPECT_UINT(tb_table_active(made.table), ==, 2);
    TB_TEST_EXPECT_FLOAT_NEAR(offset_of(&made), made.row * 2.0f, 0.1);
    gui_key(&made.fixture, TB_KEY_PAGE_UP, 0);
    TB_TEST_EXPECT_UINT(tb_table_active(made.table), ==, 1);
    gui_key(&made.fixture, TB_KEY_HOME, 0);
    TB_TEST_EXPECT_UINT(tb_table_active(made.table), ==, 4);
    TB_TEST_EXPECT_FLOAT_NEAR(offset_of(&made), 0.0f, 1e-3);
    gui_key(&made.fixture, TB_KEY_PAGE_DOWN, 0);
    TB_TEST_EXPECT_UINT(tb_table_active(made.table), ==, 5);

    /* Control+A chooses every row shown; a press of the right button
     * chooses the row under it unless it is chosen already. */
    gui_key(&made.fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT_UINT(tb_table_selection(made.table, chosen, 8), ==, 6);
    click_at(&made, cell_at(&made, 2, 0), TB_MOUSE_BUTTON_RIGHT, 0);
    TB_TEST_EXPECT_UINT(tb_table_selection(made.table, chosen, 8), ==, 6);
    tb_table_clear_selection(made.table);
    click_at(&made, cell_at(&made, 2, 0), TB_MOUSE_BUTTON_RIGHT, 0);
    TB_TEST_EXPECT_UINT(tb_table_selection(made.table, chosen, 8), ==, 1);

    /* A program chooses without the command. */
    const int before = made.changes;
    TB_TEST_EXPECT(tb_table_select(made.table, 2, true));
    TB_TEST_EXPECT(tb_table_select(made.table, 2, false));
    TB_TEST_EXPECT(!tb_table_select(made.table, 6, true));
    TB_TEST_EXPECT(tb_table_activate(made.table, 3));
    TB_TEST_EXPECT_UINT(tb_table_active(made.table), ==, 3);
    TB_TEST_EXPECT_INT(made.changes, ==, before);
    gui_fixture_close(&made.fixture);
}

/* A browse table chooses one row, which follows the mouse dragged; a
 * multiple one turns each row on and off. */
TB_TEST(gui_table, a_browse_table_follows_the_mouse_and_a_multiple_one_toggles)
{
    table_case made = {0};
    size_t chosen[8] = {0};

    open_table(&made, TB_LISTBOX_BROWSE, true);
    const tb_vec2 from = cell_at(&made, 0, 0);
    const tb_vec2 to = cell_at(&made, 2, 0);
    gui_move(&made.fixture, from.x, from.y);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&made.fixture, to.x, to.y);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    TB_TEST_EXPECT_UINT(tb_table_selection(made.table, chosen, 8), ==, 1);
    TB_TEST_EXPECT_UINT(chosen[0], ==, 2);
    /* Choosing one in a mode of one leaves it alone chosen. */
    TB_TEST_EXPECT(tb_table_select(made.table, 5, true));
    TB_TEST_EXPECT_UINT(tb_table_selection(made.table, chosen, 8), ==, 1);

    const tb_gui_value multiple = tb_gui_enum(TB_LISTBOX_MULTIPLE);
    TB_TEST_REQUIRE(tb_widget_set(made.table, "selectmode", &multiple));
    click_place(&made, 0, 0);
    click_place(&made, 1, 0);
    TB_TEST_EXPECT_UINT(tb_table_selection(made.table, chosen, 8), ==, 3);
    click_place(&made, 0, 0);
    TB_TEST_EXPECT_UINT(tb_table_selection(made.table, chosen, 8), ==, 2);
    gui_key(&made.fixture, TB_KEY_DOWN, 0);
    TB_TEST_EXPECT_UINT(tb_table_active(made.table), ==, 1);
    TB_TEST_EXPECT_UINT(tb_table_selection(made.table, chosen, 8), ==, 2);
    gui_fixture_close(&made.fixture);
}

/* ---------------------------------------------------------------------------
 * Activating and editing.
 * ------------------------------------------------------------------------- */

/* A double click on a cell that is not edited, or Enter, activates the row;
 * a cell's own color is its text's. */
TB_TEST(gui_table, a_double_click_or_enter_activates_a_row)
{
    table_case made = {0};

    open_table(&made, TB_LISTBOX_BROWSE, true);
    double_click(&made, cell_at(&made, 2, 1));
    TB_TEST_EXPECT_INT(made.activations, ==, 1);
    TB_TEST_EXPECT_UINT(tb_table_active(made.table), ==, 2);
    TB_TEST_EXPECT(!tb_table_editing(made.table, NULL, NULL));
    gui_key(&made.fixture, TB_KEY_DOWN, 0);
    gui_key(&made.fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT_INT(made.activations, ==, 2);
    TB_TEST_EXPECT_UINT(tb_table_active(made.table), ==, 3);

    /* A directory's name is drawn in the source's color, a file's in the
     * style's; a size sits at its column's right. */
    const tb_ui_command *const colored = text_command(&made, "charlie");
    const tb_ui_command *const plain = text_command(&made, "delta");
    const tb_ui_command *const size = text_command(&made, "100");
    TB_TEST_REQUIRE_POINTER(colored, !=, NULL);
    TB_TEST_REQUIRE_POINTER(plain, !=, NULL);
    TB_TEST_REQUIRE_POINTER(size, !=, NULL);
    TB_TEST_EXPECT_FLOAT_NEAR(colored->color.z, 0.75f, 1e-3);
    TB_TEST_EXPECT(plain->color.z != colored->color.z || plain->color.x != colored->color.x);
    const float right = tb_widget_rect(made.table).x + 1.0f + 180.0f;
    TB_TEST_EXPECT(size->rect.x + size->rect.width <= right);
    TB_TEST_EXPECT(size->rect.x + size->rect.width > right - 20.0f);
    gui_fixture_close(&made.fixture);
}

/* F2, or a double click on a cell that is edited, puts a field over the
 * cell. Enter gives its text to the source; a source that refuses keeps
 * the editor open and says why; Escape puts the cell back. */
TB_TEST(gui_table, a_cell_is_edited_in_place_and_its_source_may_refuse)
{
    table_case made = {0};
    tb_table_edit_result result = {0};
    size_t row = 99;
    size_t column = 99;

    open_table(&made, TB_LISTBOX_BROWSE, true);
    TB_TEST_EXPECT(!tb_table_last_edit(made.table, &result));
    TB_TEST_EXPECT_STRING(result.reason, ==, "");
    click_place(&made, 1, 0);
    gui_key(&made.fixture, TB_KEY_F2, 0);
    TB_TEST_REQUIRE(tb_table_editing(made.table, &row, &column));
    TB_TEST_EXPECT_UINT(row, ==, 1);
    TB_TEST_EXPECT_UINT(column, ==, 0);
    /* Its text is selected: what is typed takes its place. */
    gui_type(&made.fixture, "Zulu");
    /* The keys are the field's while it is open: Down moves no row. */
    gui_key(&made.fixture, TB_KEY_DOWN, 0);
    TB_TEST_EXPECT_UINT(tb_table_active(made.table), ==, 1);
    TB_TEST_EXPECT_STRING(made.files.names[1], ==, "Alpha");
    gui_key(&made.fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT(!tb_table_editing(made.table, NULL, NULL));
    TB_TEST_EXPECT_STRING(made.files.names[1], ==, "Zulu");
    TB_TEST_EXPECT_INT(made.edits, ==, 1);
    TB_TEST_REQUIRE(tb_table_last_edit(made.table, &result));
    TB_TEST_EXPECT_UINT(result.row, ==, 1);
    TB_TEST_EXPECT_UINT(result.column, ==, 0);
    TB_TEST_EXPECT(!result.refused);
    TB_TEST_EXPECT_STRING(result.reason, ==, "");
    /* Enter ended the edit; it did not activate the row. */
    TB_TEST_EXPECT_INT(made.activations, ==, 0);

    /* A double click on a name edits it. An empty name is refused: the
     * editor stays, and the edit command is told why. */
    double_click(&made, cell_at(&made, 2, 0));
    TB_TEST_REQUIRE(tb_table_editing(made.table, &row, &column));
    TB_TEST_EXPECT_UINT(row, ==, 2);
    TB_TEST_EXPECT_INT(made.activations, ==, 0);
    gui_key(&made.fixture, TB_KEY_A, TB_MODIFIER_CONTROL);
    gui_key(&made.fixture, TB_KEY_BACKSPACE, 0);
    gui_key(&made.fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT(tb_table_editing(made.table, NULL, NULL));
    TB_TEST_EXPECT_INT(made.edits, ==, 2);
    TB_TEST_REQUIRE(tb_table_last_edit(made.table, &result));
    TB_TEST_EXPECT(result.refused);
    TB_TEST_EXPECT_UINT(result.row, ==, 2);
    TB_TEST_EXPECT_STRING(result.reason, ==, "A name is needed");
    TB_TEST_EXPECT(!tb_table_end_edit(made.table, true));
    TB_TEST_EXPECT_STRING(made.files.names[2], ==, "charlie");
    /* Typed right, it is taken. */
    gui_type(&made.fixture, "Carol");
    gui_key(&made.fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT(!tb_table_editing(made.table, NULL, NULL));
    TB_TEST_EXPECT_STRING(made.files.names[2], ==, "Carol");

    /* Escape gives the edit up, and the source is not asked. */
    const size_t sets = made.files.sets;
    TB_TEST_REQUIRE(tb_table_edit(made.table, 0, 0));
    gui_type(&made.fixture, "Nothing");
    gui_key(&made.fixture, TB_KEY_ESCAPE, 0);
    TB_TEST_EXPECT(!tb_table_editing(made.table, NULL, NULL));
    TB_TEST_EXPECT_STRING(made.files.names[0], ==, "delta");
    TB_TEST_EXPECT_UINT(made.files.sets, ==, sets);

    /* A press elsewhere in the table, and the focus leaving, take the
     * text as Enter does. */
    TB_TEST_REQUIRE(tb_table_edit(made.table, 0, 0));
    gui_type(&made.fixture, "Dora");
    click_place(&made, 3, 0);
    TB_TEST_EXPECT(!tb_table_editing(made.table, NULL, NULL));
    TB_TEST_EXPECT_STRING(made.files.names[0], ==, "Dora");
    TB_TEST_EXPECT_UINT(tb_table_active(made.table), ==, 3);
    TB_TEST_REQUIRE(tb_table_edit(made.table, 3, 0));
    gui_type(&made.fixture, "Bea");
    tb_gui_clear_focus(made.fixture.gui);
    gui_update(&made.fixture);
    TB_TEST_EXPECT(!tb_table_editing(made.table, NULL, NULL));
    TB_TEST_EXPECT_STRING(made.files.names[3], ==, "Bea");
    /* Refused as the focus leaves, the editor stays for the user to come
     * back to, and a press in its cell goes on editing. */
    TB_TEST_REQUIRE(tb_table_edit(made.table, 3, 0));
    gui_key(&made.fixture, TB_KEY_BACKSPACE, 0);
    tb_gui_clear_focus(made.fixture.gui);
    gui_update(&made.fixture);
    TB_TEST_EXPECT(tb_table_editing(made.table, NULL, NULL));
    TB_TEST_REQUIRE(tb_table_last_edit(made.table, &result));
    TB_TEST_EXPECT(result.refused);
    gui_click(&made.fixture, cell_at(&made, tb_table_position_of(made.table, 3), 0));
    TB_TEST_EXPECT(tb_table_editing(made.table, NULL, NULL));
    gui_type(&made.fixture, "Bo");
    gui_key(&made.fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT_STRING(made.files.names[3], ==, "Bo");
    /* A filter over a column the table does not have looks nowhere. */
    const size_t nowhere[] = {9};
    TB_TEST_REQUIRE(tb_table_set_filter_text(made.table, "o", nowhere, 1));
    TB_TEST_EXPECT_UINT(tb_table_row_count(made.table), ==, 0);
    TB_TEST_REQUIRE(tb_table_set_filter_text(made.table, "", NULL, 0));
    TB_TEST_EXPECT_UINT(tb_table_row_count(made.table), ==, 6);

    /* A column that is not edited, and a cell past the end, are not. */
    TB_TEST_EXPECT(!tb_table_edit(made.table, 0, 1));
    TB_TEST_EXPECT(!tb_table_edit(made.table, 0, 7));
    TB_TEST_EXPECT(!tb_table_edit(made.table, 9, 0));
    TB_TEST_EXPECT(tb_table_end_edit(made.table, true));
    gui_fixture_close(&made.fixture);
}

/* The mouse places the caret in the cell being edited, and selects in it. */
TB_TEST(gui_table, the_mouse_edits_the_text_of_the_cell_it_is_in)
{
    table_case made = {0};
    size_t caret = 0;
    size_t anchor = 0;

    open_table(&made, TB_LISTBOX_BROWSE, true);
    TB_TEST_REQUIRE(tb_table_edit(made.table, 2, 0));
    gui_update(&made.fixture);
    TB_TEST_REQUIRE(tb_widget_selection(made.table, &caret, &anchor));
    TB_TEST_EXPECT_UINT(caret > anchor ? caret - anchor : anchor - caret, ==, 7);
    const tb_vec2 cell = cell_at(&made, 2, 0);
    const float left = tb_widget_rect(made.table).x + 1.0f;
    /* A click at the cell's left puts the caret before its text. */
    gui_click(&made.fixture, (tb_vec2){left + 2.0f, cell.y});
    TB_TEST_REQUIRE(tb_widget_selection(made.table, &caret, &anchor));
    TB_TEST_EXPECT_UINT(caret, ==, 0);
    TB_TEST_EXPECT_UINT(anchor, ==, 0);
    TB_TEST_EXPECT(tb_table_editing(made.table, NULL, NULL));
    /* Dragged, later, so that the press is not the second of a double
     * click, it selects; a double click selects the word. */
    tb_gui_update(made.fixture.gui, 2.0);
    gui_move(&made.fixture, left + 2.0f, cell.y);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&made.fixture, left + 110.0f, cell.y);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    TB_TEST_REQUIRE(tb_widget_selection(made.table, &caret, &anchor));
    TB_TEST_EXPECT_UINT(caret, ==, 7);
    TB_TEST_EXPECT_UINT(anchor, ==, 0);
    double_click(&made, (tb_vec2){left + 20.0f, cell.y});
    TB_TEST_REQUIRE(tb_widget_selection(made.table, &caret, &anchor));
    TB_TEST_EXPECT_UINT(caret > anchor ? caret - anchor : anchor - caret, ==, 7);
    TB_TEST_EXPECT(tb_table_editing(made.table, NULL, NULL));
    /* The field is drawn in the cell, with what was typed. */
    gui_type(&made.fixture, "Cy");
    gui_update(&made.fixture);
    TB_TEST_EXPECT_POINTER(text_command(&made, "Cy"), !=, NULL);
    TB_TEST_EXPECT_POINTER(text_command(&made, "charlie"), ==, NULL);
    gui_fixture_close(&made.fixture);
}

/* ---------------------------------------------------------------------------
 * Columns and scrolling.
 * ------------------------------------------------------------------------- */

TB_TEST(gui_table, a_heading_s_edge_is_dragged_to_resize_its_column)
{
    table_case made = {0};

    open_table(&made, TB_LISTBOX_BROWSE, true);
    TB_TEST_EXPECT_UINT(tb_table_column_count(made.table), ==, 3);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_table_column_width(made.table, 0), 120.0f, 1e-3);
    const tb_canvas_rect rect = tb_widget_rect(made.table);
    const float heading = rect.y + 1.0f + made.row * 0.5f;
    gui_move(&made.fixture, rect.x + 1.0f + 120.0f, heading);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&made.fixture, rect.x + 1.0f + 150.0f, heading);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_table_column_width(made.table, 0), 150.0f, 1e-3);
    /* Dragging an edge sorts nothing. */
    TB_TEST_EXPECT_INT(made.sorts, ==, 0);
    /* Not narrower than its least. */
    gui_move(&made.fixture, rect.x + 1.0f + 150.0f, heading);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&made.fixture, rect.x - 40.0f, heading);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_table_column_width(made.table, 0), 20.0f, 1e-3);
    TB_TEST_EXPECT(tb_table_set_column_width(made.table, 0, 5.0f));
    TB_TEST_EXPECT_FLOAT_NEAR(tb_table_column_width(made.table, 0), 20.0f, 1e-3);
    TB_TEST_EXPECT(tb_table_set_column_width(made.table, 2, 90.0f));
    TB_TEST_EXPECT_FLOAT_NEAR(tb_table_column_width(made.table, 2), 90.0f, 1e-3);
    TB_TEST_EXPECT(!tb_table_set_column_width(made.table, 3, 90.0f));
    TB_TEST_EXPECT_FLOAT_NEAR(tb_table_column_width(made.table, 3), 0.0f, 1e-3);
    TB_TEST_EXPECT_UINT(tb_table_add_column(made.table, &(tb_table_column_desc){.width = -1.0f}),
                        ==, SIZE_MAX);
    gui_fixture_close(&made.fixture);
}

/* A table too small for its rows and its columns scrolls both ways, by the
 * wheel and by its bars. */
TB_TEST(gui_table, a_table_scrolls_down_and_across)
{
    table_case made = {0};
    size_t row = 99;
    size_t column = 99;

    open_table(&made, TB_LISTBOX_BROWSE, true);
    const tb_gui_value narrow = tb_gui_float(130.0f);
    TB_TEST_REQUIRE(tb_widget_set(made.table, "width", &narrow));
    /* A fourth column, edited, so that a double click says when it is
     * under the mouse. */
    (void)tb_table_add_column(made.table,
                              &(tb_table_column_desc){.width = 60.0f, .editable = true});
    gui_update(&made.fixture);
    const tb_canvas_rect rect = tb_widget_rect(made.table);
    const tb_vec2 cell = cell_at(&made, 0, 0);

    /* Down by the wheel, three rows a notch, as far as the rows go. */
    gui_move(&made.fixture, cell.x, cell.y);
    gui_wheel(&made.fixture, -1.0f);
    TB_TEST_EXPECT(offset_of(&made) > made.row * 2.0f);
    const float most = offset_of(&made);
    gui_wheel(&made.fixture, -1.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(offset_of(&made), most, 1e-3);
    gui_wheel(&made.fixture, 5.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(offset_of(&made), 0.0f, 1e-3);

    /* Across by a wheel that turns sideways: the fourth column, 260 units
     * in, comes under the mouse. */
    tb_window_event sideways =
        gui_mouse_event(&made.fixture, TB_WINDOW_EVENT_MOUSE_WHEEL, cell.x, cell.y);
    sideways.delta_x = -20.0;
    tb_gui_feed_event(made.fixture.gui, &sideways);
    gui_update(&made.fixture);
    double_click(&made, (tb_vec2){rect.x + rect.width - 30.0f, cell.y});
    TB_TEST_REQUIRE(tb_table_editing(made.table, &row, &column));
    TB_TEST_EXPECT_UINT(column, ==, 3);
    TB_TEST_REQUIRE(tb_table_end_edit(made.table, false));
    /* Editing the first column scrolls back to it. */
    TB_TEST_REQUIRE(tb_table_edit(made.table, 0, 0));
    TB_TEST_REQUIRE(tb_table_end_edit(made.table, false));
    double_click(&made, (tb_vec2){rect.x + 20.0f, cell.y});
    TB_TEST_REQUIRE(tb_table_editing(made.table, &row, &column));
    TB_TEST_EXPECT_UINT(column, ==, 0);
    TB_TEST_REQUIRE(tb_table_end_edit(made.table, false));

    /* The bar down its right: a press under the thumb pages, and the thumb
     * is dragged. The bar across its bottom likewise. */
    gui_click(&made.fixture, (tb_vec2){rect.x + rect.width - 4.0f, rect.y + rect.height - 20.0f});
    TB_TEST_EXPECT(offset_of(&made) > 0.0f);
    gui_move(&made.fixture, rect.x + rect.width - 4.0f, rect.y + rect.height - 24.0f);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&made.fixture, rect.x + rect.width - 4.0f, rect.y);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    TB_TEST_EXPECT_FLOAT_NEAR(offset_of(&made), 0.0f, 1e-3);
    gui_click(&made.fixture, (tb_vec2){rect.x + rect.width - 30.0f, rect.y + rect.height - 4.0f});
    /* A page across: the column of sizes, which is not edited, is under
     * the mouse, so a double click there activates its row. */
    double_click(&made, (tb_vec2){rect.x + 20.0f, cell.y});
    TB_TEST_EXPECT(!tb_table_editing(made.table, NULL, NULL));
    TB_TEST_EXPECT_INT(made.activations, ==, 1);
    gui_move(&made.fixture, rect.x + 80.0f, rect.y + rect.height - 4.0f);
    gui_press(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    gui_move(&made.fixture, rect.x - 200.0f, rect.y + rect.height - 4.0f);
    gui_release(&made.fixture, TB_MOUSE_BUTTON_LEFT);
    double_click(&made, (tb_vec2){rect.x + 20.0f, cell.y});
    TB_TEST_REQUIRE(tb_table_editing(made.table, &row, &column));
    TB_TEST_EXPECT_UINT(column, ==, 0);

    /* The offset is a property; a negative one is refused. */
    const tb_gui_value down = tb_gui_float(made.row);
    const tb_gui_value up = tb_gui_float(-1.0f);
    TB_TEST_EXPECT(tb_widget_set(made.table, "offset", &down));
    TB_TEST_EXPECT_FLOAT_NEAR(offset_of(&made), made.row, 1e-3);
    TB_TEST_EXPECT(!tb_widget_set(made.table, "offset", &up));
    gui_fixture_close(&made.fixture);
}

/* A table's properties are set and read, its kind is registered, and every
 * function refuses a stale handle and a widget of another kind. */
TB_TEST(gui_table, properties_are_set_and_other_widgets_are_refused)
{
    table_case made = {0};
    tb_gui_value value = {0};
    tb_table_edit_result result = {0};

    open_table(&made, TB_LISTBOX_BROWSE, true);
    TB_TEST_EXPECT_POINTER(tb_gui_find_class(made.fixture.gui, "table"), ==, tb_table_class());
    const tb_gui_value height = tb_gui_int(7);
    const tb_gui_value negative = tb_gui_int(-1);
    const tb_gui_value width = tb_gui_float(300.0f);
    const tb_gui_value narrower = tb_gui_float(-3.0f);
    const tb_gui_value on = tb_gui_bool(true);
    TB_TEST_EXPECT(tb_widget_set(made.table, "height", &height));
    TB_TEST_EXPECT(!tb_widget_set(made.table, "height", &negative));
    TB_TEST_REQUIRE(tb_widget_get(made.table, "height", &value));
    TB_TEST_EXPECT_INT(value.integer, ==, 7);
    TB_TEST_EXPECT(tb_widget_set(made.table, "width", &width));
    TB_TEST_EXPECT(!tb_widget_set(made.table, "width", &narrower));
    TB_TEST_REQUIRE(tb_widget_get(made.table, "width", &value));
    TB_TEST_EXPECT_FLOAT_NEAR(value.number, 300.0f, 1e-3);
    TB_TEST_EXPECT(tb_widget_set(made.table, "no_headings", &on));
    TB_TEST_EXPECT(tb_widget_set(made.table, "striped", &on));
    gui_update(&made.fixture);
    /* Seven rows and no headings, 300 units and a border. */
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_natural_size(made.table).y, made.row * 7.0f + 2.0f, 1e-3);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_widget_natural_size(made.table).x, 302.0f, 1e-3);

    /* A table of no source shows no row, and one of no column has a size. */
    TB_TEST_EXPECT(tb_table_set_source(made.table, NULL));
    TB_TEST_EXPECT_UINT(tb_table_row_count(made.table), ==, 0);
    gui_key(&made.fixture, TB_KEY_DOWN, 0);
    TB_TEST_EXPECT_UINT(tb_table_active(made.table), ==, SIZE_MAX);
    const tb_widget bare = tb_table(tb_gui_root(made.fixture.gui), NULL);
    TB_TEST_REQUIRE(tb_grid(bare, &(tb_grid_options){.row = 1}));
    gui_update(&made.fixture);
    TB_TEST_EXPECT(tb_widget_natural_size(bare).x > 100.0f);

    const tb_widget other = tb_gui_root(made.fixture.gui);
    TB_TEST_EXPECT_UINT(tb_table_add_column(other, NULL), ==, SIZE_MAX);
    TB_TEST_EXPECT_UINT(tb_table_column_count(other), ==, 0);
    TB_TEST_EXPECT(!tb_table_set_source(other, NULL));
    TB_TEST_EXPECT(!tb_table_set_model(other, NULL));
    TB_TEST_EXPECT(!tb_table_refresh(TB_WIDGET_NONE));
    TB_TEST_EXPECT(!tb_table_sort(other, 0, false));
    TB_TEST_EXPECT_UINT(tb_table_sort_column(other, NULL), ==, SIZE_MAX);
    TB_TEST_EXPECT(!tb_table_set_filter(other, NULL, NULL));
    TB_TEST_EXPECT(!tb_table_set_filter_text(other, "x", NULL, 0));
    TB_TEST_EXPECT_UINT(tb_table_row_count(other), ==, 0);
    TB_TEST_EXPECT_UINT(tb_table_row_at(other, 0), ==, SIZE_MAX);
    TB_TEST_EXPECT_UINT(tb_table_position_of(other, 0), ==, SIZE_MAX);
    TB_TEST_EXPECT(!tb_table_select(other, 0, true));
    tb_table_clear_selection(other);
    TB_TEST_EXPECT(!tb_table_selected(other, 0));
    TB_TEST_EXPECT_UINT(tb_table_selection(other, NULL, 0), ==, 0);
    TB_TEST_EXPECT_UINT(tb_table_active(other), ==, SIZE_MAX);
    TB_TEST_EXPECT(!tb_table_activate(other, 0));
    TB_TEST_EXPECT(!tb_table_see(other, 0));
    TB_TEST_EXPECT(!tb_table_edit(other, 0, 0));
    TB_TEST_EXPECT(!tb_table_editing(other, NULL, NULL));
    TB_TEST_EXPECT(tb_table_end_edit(other, true));
    TB_TEST_EXPECT(!tb_table_last_edit(other, &result));
    gui_fixture_close(&made.fixture);
}

/* ---------------------------------------------------------------------------
 * The model.
 * ------------------------------------------------------------------------- */

static bool no_digits(void *user, size_t row, size_t column, tb_text text, const char **reason)
{
    (void)user;
    (void)row;
    (void)column;
    for (size_t at = 0; at < text.length; at++)
    {
        if (text.bytes[at] >= '0' && text.bytes[at] <= '9')
        {
            *reason = "No digits in a name";
            return false;
        }
    }
    return true;
}

/* A model holds rows of text and is a table's source with no callback of
 * the application's: the table follows its rows as they are inserted,
 * changed, deleted and sorted, and a column of numbers sorts as numbers. */
TB_TEST(gui_table, a_model_is_a_ready_source_that_its_tables_follow)
{
    gui_fixture fixture = {0};
    tb_table_model *const model = tb_table_model_create(2);
    tb_table_edit_result result = {0};

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget table = tb_table(tb_gui_root(fixture.gui), NULL);
    TB_TEST_REQUIRE(tb_grid(table, NULL));
    (void)tb_table_add_column(table, &(tb_table_column_desc){.heading = "Item", .editable = true});
    (void)tb_table_add_column(table, &(tb_table_column_desc){.heading = "Count"});
    TB_TEST_REQUIRE(tb_table_set_model(table, model));
    TB_TEST_EXPECT_UINT(tb_table_row_count(table), ==, 0);
    TB_TEST_EXPECT_UINT(tb_table_model_column_count(model), ==, 2);

    TB_TEST_EXPECT_UINT(tb_table_model_insert(model, SIZE_MAX, (const char *[]){"rope", "10"}, 2),
                        ==, 0);
    TB_TEST_EXPECT_UINT(
        tb_table_model_insert(model, SIZE_MAX, (const char *[]){"axe", "9", "extra"}, 3), ==, 1);
    TB_TEST_EXPECT_UINT(tb_table_model_insert(model, 0, (const char *[]){"torch"}, 1), ==, 0);
    TB_TEST_EXPECT_UINT(tb_table_model_insert(model, 99, (const char *[]){NULL, "x"}, 2), ==, 3);
    TB_TEST_EXPECT_UINT(tb_table_model_row_count(model), ==, 4);
    /* The table follows without being told. */
    TB_TEST_EXPECT_UINT(tb_table_row_count(table), ==, 4);
    TB_TEST_EXPECT(tb_text_equal(tb_table_model_get(model, 0, 0), TB_TEXT("torch")));
    TB_TEST_EXPECT(tb_text_equal(tb_table_model_get(model, 0, 1), TB_TEXT("")));
    TB_TEST_EXPECT(tb_text_equal(tb_table_model_get(model, 2, 1), TB_TEXT("9")));
    TB_TEST_EXPECT(tb_text_equal(tb_table_model_get(model, 3, 0), TB_TEXT("")));
    TB_TEST_EXPECT(tb_text_equal(tb_table_model_get(model, 9, 0), TB_TEXT("")));
    TB_TEST_EXPECT(tb_text_equal(tb_table_model_get(model, 0, 2), TB_TEXT("")));
    TB_TEST_EXPECT(tb_table_model_set(model, 0, 1, "3"));
    TB_TEST_EXPECT(!tb_table_model_set(model, 4, 0, "none"));
    TB_TEST_EXPECT(!tb_table_model_set(model, 0, 2, "none"));

    /* As text, "10" comes before "3" and "9"; as numbers after, and a cell
     * that is no number comes first. */
    TB_TEST_REQUIRE(tb_table_sort(table, 1, false));
    TB_TEST_EXPECT_UINT(tb_table_row_at(table, 0), ==, 1);
    TB_TEST_EXPECT(tb_table_model_set_numeric(model, 1, true));
    TB_TEST_EXPECT(!tb_table_model_set_numeric(model, 2, true));
    TB_TEST_EXPECT_UINT(tb_table_row_at(table, 0), ==, 3);
    TB_TEST_EXPECT_UINT(tb_table_row_at(table, 1), ==, 0);
    TB_TEST_EXPECT_UINT(tb_table_row_at(table, 2), ==, 2);
    TB_TEST_EXPECT_UINT(tb_table_row_at(table, 3), ==, 1);

    /* The model's own rows are put in order for good: by count, largest
     * first, then by name. */
    TB_TEST_EXPECT(tb_table_model_sort(model, 1, true));
    TB_TEST_EXPECT(tb_text_equal(tb_table_model_get(model, 0, 0), TB_TEXT("rope")));
    TB_TEST_EXPECT(tb_text_equal(tb_table_model_get(model, 3, 1), TB_TEXT("x")));
    TB_TEST_EXPECT(tb_table_model_sort(model, 0, false));
    TB_TEST_EXPECT(tb_text_equal(tb_table_model_get(model, 1, 0), TB_TEXT("axe")));
    TB_TEST_EXPECT(tb_text_equal(tb_table_model_get(model, 3, 0), TB_TEXT("torch")));
    TB_TEST_EXPECT(!tb_table_model_sort(model, 2, false));

    /* A cell edited in the table is the model's; a validator may refuse. */
    TB_TEST_REQUIRE(tb_table_sort(table, SIZE_MAX, false));
    gui_update(&fixture);
    TB_TEST_REQUIRE(tb_table_edit(table, 1, 0));
    gui_type(&fixture, "hatchet");
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT(tb_text_equal(tb_table_model_get(model, 1, 0), TB_TEXT("hatchet")));
    tb_table_model_set_validator(model, no_digits, NULL);
    TB_TEST_REQUIRE(tb_table_edit(table, 1, 0));
    gui_type(&fixture, "axe2");
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_REQUIRE(tb_table_last_edit(table, &result));
    TB_TEST_EXPECT(result.refused);
    TB_TEST_EXPECT_STRING(result.reason, ==, "No digits in a name");
    TB_TEST_EXPECT(tb_text_equal(tb_table_model_get(model, 1, 0), TB_TEXT("hatchet")));
    gui_key(&fixture, TB_KEY_ESCAPE, 0);

    TB_TEST_EXPECT_UINT(tb_table_model_delete(model, 1, 2), ==, 2);
    TB_TEST_EXPECT_UINT(tb_table_model_delete(model, 5, 1), ==, 0);
    TB_TEST_EXPECT_UINT(tb_table_model_delete(model, 1, 9), ==, 1);
    TB_TEST_EXPECT_UINT(tb_table_row_count(table), ==, 1);
    TB_TEST_EXPECT(tb_table_model_sort(model, 0, false));

    /* A second table shows the same model; one that lets go of it is told
     * of it no more, and a model destroyed leaves its tables empty. */
    const tb_widget second = tb_table(tb_gui_root(fixture.gui), NULL);
    TB_TEST_REQUIRE(tb_table_set_model(second, model));
    TB_TEST_REQUIRE(tb_table_set_model(table, NULL));
    (void)tb_table_model_insert(model, SIZE_MAX, NULL, 0);
    TB_TEST_EXPECT_UINT(tb_table_row_count(second), ==, 2);
    TB_TEST_EXPECT_UINT(tb_table_row_count(table), ==, 0);
    /* As a plain source, a table is refreshed by its application. */
    const tb_table_source source = tb_table_model_source(model);
    TB_TEST_REQUIRE(tb_table_set_source(table, &source));
    TB_TEST_EXPECT_UINT(tb_table_row_count(table), ==, 2);
    (void)tb_table_model_insert(model, SIZE_MAX, NULL, 0);
    TB_TEST_EXPECT_UINT(tb_table_row_count(table), ==, 2);
    TB_TEST_REQUIRE(tb_table_refresh(table));
    TB_TEST_EXPECT_UINT(tb_table_row_count(table), ==, 3);
    TB_TEST_REQUIRE(tb_table_set_source(table, NULL));
    const tb_widget third = tb_table(tb_gui_root(fixture.gui), NULL);
    TB_TEST_REQUIRE(tb_table_set_model(third, model));
    tb_widget_destroy(third);
    (void)tb_table_model_insert(model, SIZE_MAX, NULL, 0);
    TB_TEST_REQUIRE(tb_table_set_model(second, model));
    tb_table_model_destroy(model);
    TB_TEST_EXPECT_UINT(tb_table_row_count(second), ==, 0);
    tb_table_model_destroy(NULL);
    gui_update(&fixture);
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * What a source or a command may do while it is called.
 * ------------------------------------------------------------------------- */

/* A source whose set_text does something to the table it is the source of. */
typedef struct unruly
{
    table_case *made;
    bool destroys; /* it destroys the table */
    size_t leaves; /* it leaves this many rows, and says so; SIZE_MAX leaves all */
} unruly;

static size_t unruly_count(void *user)
{
    const unruly *const source = user;
    return source->made->files.rows;
}

static tb_text unruly_cell(void *user, size_t row, size_t column, char *buffer, size_t capacity)
{
    const unruly *const source = user;
    return sheet_cell(&source->made->files, row, column, buffer, capacity);
}

static bool unruly_set(void *user, size_t row, size_t column, tb_text text, const char **reason)
{
    unruly *const source = user;
    table_case *const made = source->made;

    (void)row;
    (void)column;
    (void)text;
    (void)reason;
    made->files.sets++;
    if (source->leaves != SIZE_MAX)
    {
        made->files.rows = source->leaves;
        TB_TEST_EXPECT(tb_table_refresh(made->table));
    }
    if (source->destroys)
    {
        tb_widget_destroy(made->table);
    }
    return true;
}

static void open_unruly(table_case *made, unruly *source)
{
    const tb_table_source functions = {.user = source,
                                       .row_count = unruly_count,
                                       .cell_text = unruly_cell,
                                       .set_text = unruly_set};

    open_table(made, TB_LISTBOX_BROWSE, false);
    *source = (unruly){.made = made, .leaves = SIZE_MAX};
    TB_TEST_REQUIRE(tb_table_set_source(made->table, &functions));
    gui_update(&made->fixture);
}

/* tb_table_edit() ends the edit under way first, which gives its text to
 * the source, and the source may do anything. It used to go on with the
 * table it had looked up before: a table the source destroyed was written
 * to after its memory was released. */
TB_TEST(gui_table, an_edit_begun_over_one_whose_source_destroys_the_table_is_refused)
{
    table_case made = {0};
    unruly source = {0};

    open_unruly(&made, &source);
    TB_TEST_REQUIRE(tb_table_edit(made.table, 1, 0));
    source.destroys = true;
    TB_TEST_EXPECT(!tb_table_edit(made.table, 2, 0));
    TB_TEST_EXPECT_UINT(made.files.sets, ==, 1);
    TB_TEST_EXPECT(!tb_widget_alive(made.table));
    TB_TEST_EXPECT(!tb_table_editing(made.table, NULL, NULL));
    gui_update(&made.fixture);
    gui_fixture_close(&made.fixture);
}

/* And a row the source took away while it was given the last edit's text
 * became the row being edited, with true returned. */
TB_TEST(gui_table, an_edit_begun_over_one_whose_source_takes_the_row_away_is_refused)
{
    table_case made = {0};
    unruly source = {0};

    open_unruly(&made, &source);
    TB_TEST_REQUIRE(tb_table_edit(made.table, 1, 0));
    source.leaves = 2;
    TB_TEST_EXPECT(!tb_table_edit(made.table, 4, 0));
    TB_TEST_EXPECT_UINT(made.files.sets, ==, 1);
    TB_TEST_EXPECT_UINT(tb_table_row_count(made.table), ==, 2);
    TB_TEST_EXPECT(!tb_table_editing(made.table, NULL, NULL));
    /* A row that is still there is edited as ever. */
    source.leaves = SIZE_MAX;
    TB_TEST_EXPECT(tb_table_edit(made.table, 1, 0));
    TB_TEST_EXPECT(tb_table_end_edit(made.table, false));
    gui_fixture_close(&made.fixture);
}

typedef struct model_case
{
    gui_fixture fixture;
    tb_widget table;
    tb_table_model *model;
    int calls;
} model_case;

/* A button's command that destroys a table, then the model it shows. */
static void destroy_table_then_model(const tb_gui_event *event, void *user)
{
    model_case *const made = user;

    (void)event;
    made->calls++;
    tb_widget_destroy(made->table);
    tb_table_model_destroy(made->model);
    made->model = NULL;
}

/* Inside a command a destroyed widget's memory is released after the
 * events. The model skipped the table, whose handle was stale by then, and
 * the table's release then told the model, which was gone, to forget it. */
TB_TEST(gui_table, a_table_and_then_its_model_are_destroyed_inside_one_command)
{
    model_case made = {0};

    gui_fixture_open(&made.fixture, 1.0f);
    made.model = tb_table_model_create(1);
    (void)tb_table_model_insert(made.model, SIZE_MAX, (const char *[]){"rope"}, 1);
    made.table = tb_table(tb_gui_root(made.fixture.gui), NULL);
    TB_TEST_REQUIRE(tb_grid(made.table, NULL));
    TB_TEST_REQUIRE(tb_table_set_model(made.table, made.model));
    const tb_widget button = tb_button(
        tb_gui_root(made.fixture.gui),
        &(tb_button_desc){.text = "Close", .command = destroy_table_then_model, .user = &made});
    TB_TEST_REQUIRE(tb_grid(button, &(tb_grid_options){.row = 1}));
    gui_update(&made.fixture);
    gui_click(&made.fixture, gui_middle(tb_widget_rect(button)));
    gui_update(&made.fixture);
    TB_TEST_EXPECT_INT(made.calls, ==, 1);
    TB_TEST_EXPECT(!tb_widget_alive(made.table));
    TB_TEST_EXPECT_POINTER(made.model, ==, NULL);
    gui_fixture_close(&made.fixture);
}

/* A table that was destroyed left its handle in the model's list for good,
 * since the handle its release named was already the slot's next one; with
 * its GUI destroyed too, a change to the model asked a GUI that was gone to
 * refresh the table. */
TB_TEST(gui_table, a_model_outlives_the_gui_of_a_table_that_was_destroyed)
{
    gui_fixture fixture = {0};
    tb_table_model *const model = tb_table_model_create(1);

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget table = tb_table(tb_gui_root(fixture.gui), NULL);
    TB_TEST_REQUIRE(tb_table_set_model(table, model));
    const tb_widget kept = tb_table(tb_gui_root(fixture.gui), NULL);
    TB_TEST_REQUIRE(tb_table_set_model(kept, model));
    tb_widget_destroy(table);
    gui_fixture_close(&fixture);
    TB_TEST_EXPECT_UINT(tb_table_model_insert(model, SIZE_MAX, (const char *[]){"rope"}, 1), ==, 0);
    TB_TEST_EXPECT_UINT(tb_table_model_row_count(model), ==, 1);
    tb_table_model_destroy(model);
}

/* A table given a model's rows as a plain source (tb_table_model_source())
 * was not told when the model was destroyed, and went on asking it. */
TB_TEST(gui_table, a_table_given_a_model_as_a_source_shows_nothing_once_the_model_is_destroyed)
{
    gui_fixture fixture = {0};
    tb_table_model *const model = tb_table_model_create(1);

    gui_fixture_open(&fixture, 1.0f);
    (void)tb_table_model_insert(model, SIZE_MAX, (const char *[]){"rope"}, 1);
    (void)tb_table_model_insert(model, SIZE_MAX, (const char *[]){"axe"}, 1);
    const tb_table_source source = tb_table_model_source(model);
    const tb_widget table = tb_table(tb_gui_root(fixture.gui), &(tb_table_desc){.source = source});
    TB_TEST_REQUIRE(tb_grid(table, NULL));
    TB_TEST_REQUIRE_UINT(tb_table_add_column(table, &(tb_table_column_desc){.heading = "Name"}), ==,
                         0);
    const tb_widget other = tb_table(tb_gui_root(fixture.gui), NULL);
    TB_TEST_REQUIRE(tb_table_set_source(other, &source));
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(tb_table_row_count(table), ==, 2);
    TB_TEST_EXPECT_UINT(tb_table_row_count(other), ==, 2);
    /* Such a table is still refreshed by its application, not by the model. */
    (void)tb_table_model_insert(model, SIZE_MAX, (const char *[]){"torch"}, 1);
    TB_TEST_EXPECT_UINT(tb_table_row_count(table), ==, 2);
    TB_TEST_REQUIRE(tb_table_refresh(table));
    TB_TEST_EXPECT_UINT(tb_table_row_count(table), ==, 3);
    /* One given another source is the model's no more. */
    TB_TEST_REQUIRE(tb_table_set_source(other, NULL));

    tb_table_model_destroy(model);
    TB_TEST_EXPECT_UINT(tb_table_row_count(table), ==, 0);
    TB_TEST_EXPECT(tb_table_refresh(table));
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(tb_table_row_count(table), ==, 0);
    gui_fixture_close(&fixture);
}
