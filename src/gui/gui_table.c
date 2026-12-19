/* The table kind: the rows of a data source in columns under headings. The
 * rows are the application's, asked for as they are drawn: the table holds
 * an order of row numbers, sorted and filtered, a bit a row for the
 * selection, and nothing of a row's content, so a hundred thousand rows
 * cost what the window does. Headings resize and sort their columns, rows
 * are chosen as a list box's are, and a cell is edited in place by a field
 * the table holds. */
#include "gui_select.h"
#include "gui_values.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/sort.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define TB_GUI_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* Units wide a column is, and the least it is dragged to, unless chosen. */
#define TB_GUI_TABLE_COLUMN_WIDTH 100.0f
#define TB_GUI_TABLE_COLUMN_MINIMUM 20.0f
/* Units either side of a heading's edge that take the mouse to resize it. */
#define TB_GUI_TABLE_GRIP 4.0f
/* Rows a notch of the wheel scrolls, and units it scrolls across. */
#define TB_GUI_TABLE_WHEEL_ROWS 3.0f
#define TB_GUI_TABLE_WHEEL_UNITS 48.0f
/* The part of a row a view may lack and still show it whole: a table laid
 * out for four rows is a hair short of them once its edges are on pixels,
 * and still pages by four. */
#define TB_GUI_TABLE_ROW_SLACK 0.01f
/* Rows a table is tall when it is given no height. */
#define TB_GUI_TABLE_ROWS 10
/* Columns a text filter looks in, at most. */
#define TB_GUI_TABLE_FILTER_COLUMNS ((size_t)32)
/* The part of a heading's height its sort mark takes. */
#define TB_GUI_TABLE_MARK 0.2f

static const char *const tb_gui_table_selectmode_names[] = {"browse", "single", "multiple",
                                                            "extended"};

typedef struct tb_gui_table_column
{
    tb_gui_string heading;
    float width;
    float minwidth;
    int32_t align; /* a tb_font_align */
    bool editable;
    bool no_sort;
} tb_gui_table_column;

/* A table: its field first, as tb_gui_field_of() finds it. */
typedef struct tb_gui_table
{
    tb_gui_field edit; /* the text of the cell being edited */
    tb_table_source source;
    tb_table_model *model; /* the model whose rows it shows, or NULL */
    bool follows;          /* the model refreshes it: it was given by tb_table_set_model() */
    tb_gui_table_column *columns;
    size_t column_count;
    size_t column_capacity;
    /* The rows shown: the source's rows the filters accept, in the order
     * they are sorted in. Built again when stale. */
    uint32_t *order;
    size_t row_count;
    size_t order_capacity;
    bool order_stale;
    size_t sort_column; /* SIZE_MAX for the source's order */
    bool descending;
    tb_table_filter_function *filter;
    void *filter_user;
    tb_gui_string filter_text;
    size_t filter_columns[TB_GUI_TABLE_FILTER_COLUMNS];
    size_t filter_column_count; /* 0 for every column */
    tb_gui_selection selection;
    size_t active_column; /* the column last pressed, which F2 edits */
    int32_t selectmode;
    int32_t height;
    float width;
    bool no_headings;
    bool striped;
    /* Units scrolled: down, as a double, since a hundred thousand rows are
     * millions of units and a float would put rows between pixels. */
    double offset;
    float offset_x;
    tb_gui_command command;
    tb_gui_command activate_command;
    tb_gui_command sort_command;
    tb_gui_command edit_command;
    /* As last arranged. */
    tb_canvas_rect headings;
    tb_canvas_rect view;
    tb_canvas_rect track;
    tb_canvas_rect track_x;
    bool bar;
    bool bar_x;
    /* The mouse. */
    size_t resizing;        /* the column whose edge is dragged, or SIZE_MAX */
    size_t pressed_heading; /* the heading pressed, sorted by on release, or SIZE_MAX */
    bool dragging_bar;
    bool dragging_bar_x;
    float grab;
    size_t hot; /* the place under the mouse, or SIZE_MAX */
    bool selecting;
    /* The cell being edited, and how the last edit ended. */
    bool editing;
    size_t edit_row;
    size_t edit_column;
    bool edit_refused; /* the source refused its text: it is ringed as wrong */
    bool edited;       /* an edit has ended */
    size_t last_row;
    size_t last_column;
    bool last_refused;
    tb_gui_string reason;
    const tb_blocks *blocks; /* borrowed: the memory of the GUI the widget is of */
} tb_gui_table;

TB_STATIC_ASSERT(offsetof(tb_gui_table, edit) == 0, "a field is first in its kind's data");

static tb_gui_table *tb_gui_table_of(tb_widget widget);

/* A table's style: a field's elements first, for the cell being edited,
 * whose selection is a chosen row's too; then its rows', its headings' and
 * its bars'. Its padding is each cell's and each heading's. */
enum
{
    TB_GUI_TABLE_SELECTION = TB_GUI_FIELD_SELECTION,
    TB_GUI_TABLE_HOT = TB_GUI_FIELD_ELEMENTS, /* the row under the mouse */
    TB_GUI_TABLE_ACTIVE,                      /* the ring of the active row, with the focus */
    TB_GUI_TABLE_HEADING,                     /* the headings' background */
    TB_GUI_TABLE_HEADING_TEXT,                /* their text */
    TB_GUI_TABLE_SEPARATOR,                   /* the lines between headings */
    TB_GUI_TABLE_ALTERNATE,                   /* every other row, where striped */
    TB_GUI_TABLE_INVALID,                     /* the ring of a cell whose text was refused */
    TB_GUI_TABLE_ELEMENTS = TB_GUI_TABLE_INVALID + 1 + TB_GUI_BAR_ELEMENTS
};

static const tb_style_element tb_gui_table_elements[TB_GUI_TABLE_ELEMENTS] = {
    TB_GUI_FIELD_STYLE_ELEMENTS,
    [TB_GUI_TABLE_HOT] = {"hot_color", TB_STYLE_COLOR},
    [TB_GUI_TABLE_ACTIVE] = {"active_color", TB_STYLE_COLOR},
    [TB_GUI_TABLE_HEADING] = {"heading_background", TB_STYLE_COLOR},
    [TB_GUI_TABLE_HEADING_TEXT] = {"heading_text_color", TB_STYLE_COLOR},
    [TB_GUI_TABLE_SEPARATOR] = {"separator_color", TB_STYLE_COLOR},
    [TB_GUI_TABLE_ALTERNATE] = {"alternate_color", TB_STYLE_COLOR},
    [TB_GUI_TABLE_INVALID] = {"invalid_color", TB_STYLE_COLOR},
    TB_GUI_BAR_STYLE_ELEMENTS};

static const tb_widget_style_desc tb_gui_table_style = {.name = "Table",
                                                        .states =
                                                            TB_WIDGET_FOCUSED | TB_WIDGET_DISABLED,
                                                        .elements = tb_gui_table_elements,
                                                        .element_count = TB_GUI_TABLE_ELEMENTS};

/* ---------------------------------------------------------------------------
 * The source.
 * ------------------------------------------------------------------------- */

static tb_text tb_gui_table_cell(const tb_gui_table *table, size_t row, size_t column, char *buffer)
{
    if (table->source.cell_text == NULL)
    {
        return tb_text_make("", 0);
    }
    return table->source.cell_text(table->source.user, row, column, buffer, TB_GUI_CELL_CAPACITY);
}

/* A cell's text in a buffer of the caller's, whatever the source returned
 * it in: the source may be asked for another cell before it is used. */
static tb_text tb_gui_table_cell_copy(const tb_gui_table *table, size_t row, size_t column,
                                      char *buffer)
{
    const tb_text text = tb_gui_table_cell(table, row, column, buffer);
    const size_t length = text.length < TB_GUI_CELL_CAPACITY ? text.length : TB_GUI_CELL_CAPACITY;

    if (text.bytes != buffer && length > 0)
    {
        memcpy(buffer, text.bytes, length);
    }
    return tb_text_make(buffer, length);
}

static char tb_gui_table_lower(char character)
{
    return character >= 'A' && character <= 'Z' ? (char)(character - 'A' + 'a') : character;
}

/* Whether a text holds another, the case of ASCII letters ignored. */
static bool tb_gui_table_holds(tb_text text, tb_text wanted)
{
    if (wanted.length > text.length)
    {
        return false;
    }
    for (size_t start = 0; start + wanted.length <= text.length; start++)
    {
        size_t at = 0;
        while (at < wanted.length &&
               tb_gui_table_lower(text.bytes[start + at]) == tb_gui_table_lower(wanted.bytes[at]))
        {
            at++;
        }
        if (at == wanted.length)
        {
            return true;
        }
    }
    return false;
}

/* Whether the filters show a row. */
static bool tb_gui_table_accepts(const tb_gui_table *table, size_t row)
{
    const tb_text wanted = tb_gui_string_text(&table->filter_text);
    const size_t looked =
        table->filter_column_count > 0 ? table->filter_column_count : table->column_count;
    char buffer[TB_GUI_CELL_CAPACITY] = {0};

    if (table->filter != NULL && !table->filter(table->filter_user, row))
    {
        return false;
    }
    if (wanted.length == 0)
    {
        return true;
    }
    for (size_t index = 0; index < looked; index++)
    {
        const size_t column = table->filter_column_count > 0 ? table->filter_columns[index] : index;
        /* A column the table does not have is one its source was never
         * told of. */
        if (column < table->column_count &&
            tb_gui_table_holds(tb_gui_table_cell(table, row, column, buffer), wanted))
        {
            return true;
        }
    }
    return false;
}

typedef struct tb_gui_table_sorting
{
    const tb_gui_table *table;
    size_t column;
    bool descending;
} tb_gui_table_sorting;

static int tb_gui_table_compare(const void *left, const void *right, void *context)
{
    const tb_gui_table_sorting *const sorting = context;
    const tb_gui_table *const table = sorting->table;
    const size_t first = *(const uint32_t *)left;
    const size_t second = *(const uint32_t *)right;
    int order = 0;

    if (table->source.compare != NULL)
    {
        order = table->source.compare(table->source.user, first, second, sorting->column);
    }
    else
    {
        char first_buffer[TB_GUI_CELL_CAPACITY] = {0};
        char second_buffer[TB_GUI_CELL_CAPACITY] = {0};
        const tb_text first_text =
            tb_gui_table_cell_copy(table, first, sorting->column, first_buffer);
        order = tb_text_compare(first_text,
                                tb_gui_table_cell(table, second, sorting->column, second_buffer));
    }
    /* Only its sign: a source may return any number. */
    order = (order > 0) - (order < 0);
    return sorting->descending ? -order : order;
}

/* The rows shown, built again when the source, the filters or the sort
 * changed. The cell being edited goes with its row, or is given up when a
 * filter takes the row away. */
static void tb_gui_table_rows(tb_gui_table *table)
{
    size_t count = 0;

    if (!table->order_stale)
    {
        return;
    }
    table->order_stale = false;
    const size_t rows =
        table->source.row_count != NULL ? table->source.row_count(table->source.user) : 0;
    TB_ASSERT_MSG(rows <= (size_t)UINT32_MAX, "too many rows in a table");
    tb_gui_selection_resize(&table->selection, rows);
    if (rows > table->order_capacity)
    {
        table->order =
            tb_blocks_realloc_array(table->blocks, table->order, rows, sizeof(*table->order));
        table->order_capacity = rows;
    }
    for (size_t row = 0; row < rows; row++)
    {
        if (tb_gui_table_accepts(table, row))
        {
            table->order[count] = (uint32_t)row;
            count++;
        }
    }
    table->row_count = count;
    if (table->sort_column < table->column_count && count > 1)
    {
        tb_gui_table_sorting sorting = {
            .table = table, .column = table->sort_column, .descending = table->descending};
        tb_sort_stable(table->order, count, sizeof(*table->order), tb_gui_table_compare, &sorting,
                       &table->blocks->allocator);
    }
    table->hot = SIZE_MAX;
    if (table->editing && tb_gui_selection_place(table->order, count, table->edit_row) == SIZE_MAX)
    {
        table->editing = false;
    }
}

static void tb_gui_table_changed(tb_widget widget, tb_gui_table *table)
{
    table->order_stale = true;
    tb_gui_mark_widget_layout(widget.gui, widget.index);
}

static size_t tb_gui_table_place_of(tb_gui_table *table, size_t row)
{
    tb_gui_table_rows(table);
    return tb_gui_selection_place(table->order, table->row_count, row);
}

/* ---------------------------------------------------------------------------
 * Rows and columns on the screen.
 * ------------------------------------------------------------------------- */

static float tb_gui_table_row_height(tb_widget widget)
{
    const tb_style *const style = tb_style_in(widget, 0);
    return tb_gui_line_height(widget) + style->padding.top + style->padding.bottom;
}

static float tb_gui_table_columns_width(const tb_gui_table *table)
{
    float width = 0.0f;

    for (size_t column = 0; column < table->column_count; column++)
    {
        width += table->columns[column].width;
    }
    return width;
}

static double tb_gui_table_content_height(tb_widget widget, const tb_gui_table *table)
{
    return (double)table->row_count * (double)tb_gui_table_row_height(widget);
}

static tb_gui_bar tb_gui_table_bar(tb_widget widget, const tb_gui_table *table)
{
    return (tb_gui_bar){.track = table->track,
                        .vertical = true,
                        .offset = (float)table->offset,
                        .view = table->view.height,
                        .content = (float)tb_gui_table_content_height(widget, table)};
}

static tb_gui_bar tb_gui_table_bar_x(const tb_gui_table *table)
{
    return (tb_gui_bar){.track = table->track_x,
                        .vertical = false,
                        .offset = table->offset_x,
                        .view = table->view.width,
                        .content = tb_gui_table_columns_width(table)};
}

static void tb_gui_table_scroll(tb_widget widget, tb_gui_table *table, double offset)
{
    const double most =
        fmax(tb_gui_table_content_height(widget, table) - (double)table->view.height, 0.0);

    table->offset = fmin(fmax(offset, 0.0), most);
}

static void tb_gui_table_scroll_x(tb_gui_table *table, float offset)
{
    const tb_gui_bar bar = tb_gui_table_bar_x(table);
    table->offset_x = tb_gui_bar_clamp(&bar, offset);
}

static tb_canvas_rect tb_gui_table_row_rect(tb_widget widget, const tb_gui_table *table,
                                            size_t place)
{
    const float height = tb_gui_table_row_height(widget);
    const double top = (double)place * (double)height - table->offset;

    return (tb_canvas_rect){table->view.x, table->view.y + (float)top, table->view.width, height};
}

static size_t tb_gui_table_place_at(tb_widget widget, const tb_gui_table *table, tb_vec2 point)
{
    const float height = tb_gui_table_row_height(widget);

    if (!tb_ui_rect_contains(table->view, point) || !(height > 0.0f))
    {
        return SIZE_MAX;
    }
    const double place =
        floor(((double)point.y - (double)table->view.y + table->offset) / (double)height);
    return place >= 0.0 && place < (double)table->row_count ? (size_t)place : SIZE_MAX;
}

/* The left of a column, in units of the GUI, as it is scrolled. */
static float tb_gui_table_column_left(const tb_gui_table *table, size_t index)
{
    float left = table->view.x - table->offset_x;

    for (size_t at = 0; at < index; at++)
    {
        left += table->columns[at].width;
    }
    return left;
}

static size_t tb_gui_table_column_at(const tb_gui_table *table, float x)
{
    float right = table->view.x - table->offset_x;

    for (size_t column = 0; column < table->column_count; column++)
    {
        right += table->columns[column].width;
        if (x < right)
        {
            return column;
        }
    }
    return SIZE_MAX;
}

static tb_canvas_rect tb_gui_table_cell_rect(tb_widget widget, const tb_gui_table *table,
                                             size_t place, size_t column)
{
    const tb_canvas_rect row = tb_gui_table_row_rect(widget, table, place);

    return (tb_canvas_rect){tb_gui_table_column_left(table, column), row.y,
                            table->columns[column].width, row.height};
}

/* Where a cell's text is: its cell less the style's padding at its sides. */
static tb_canvas_rect tb_gui_table_text_rect(tb_widget widget, tb_canvas_rect cell)
{
    const tb_style *const style = tb_style_in(widget, 0);

    return (tb_canvas_rect){cell.x + style->padding.left, cell.y,
                            fmaxf(cell.width - style->padding.left - style->padding.right, 0.0f),
                            cell.height};
}

/* The cell being edited; empty when its row is not shown. */
static tb_canvas_rect tb_gui_table_edit_cell(tb_widget widget, tb_gui_table *table)
{
    const size_t place = tb_gui_table_place_of(table, table->edit_row);

    if (!table->editing || place == SIZE_MAX || table->edit_column >= table->column_count)
    {
        return (tb_canvas_rect){0};
    }
    return tb_gui_table_cell_rect(widget, table, place, table->edit_column);
}

/* Where the text being edited is, in its cell. */
static tb_canvas_rect tb_gui_table_edit_rect(tb_widget widget, tb_gui_table *table)
{
    return tb_gui_table_text_rect(widget, tb_gui_table_edit_cell(widget, table));
}

/* The column whose right edge a point on the headings is at, or SIZE_MAX. */
static size_t tb_gui_table_edge_at(const tb_gui_table *table, tb_vec2 point)
{
    float right = table->view.x - table->offset_x;

    if (!tb_ui_rect_contains(table->headings, point))
    {
        return SIZE_MAX;
    }
    for (size_t column = 0; column < table->column_count; column++)
    {
        right += table->columns[column].width;
        if (fabsf(point.x - right) <= TB_GUI_TABLE_GRIP)
        {
            return column;
        }
    }
    return SIZE_MAX;
}

/* ---------------------------------------------------------------------------
 * Columns.
 * ------------------------------------------------------------------------- */

size_t tb_table_add_column(tb_widget table, const tb_table_column_desc *desc)
{
    tb_gui_table *const data = tb_gui_table_of(table);
    const tb_table_column_desc chosen = desc != NULL ? *desc : (tb_table_column_desc){0};

    if (data == NULL || !(chosen.width >= 0.0f) || !(chosen.minwidth >= 0.0f))
    {
        return SIZE_MAX;
    }
    if (data->column_count == data->column_capacity)
    {
        data->column_capacity = data->column_capacity == 0 ? 8u : data->column_capacity * 2;
        data->columns = tb_blocks_realloc_array(data->blocks, data->columns, data->column_capacity,
                                                sizeof(*data->columns));
    }
    tb_gui_table_column *const column = &data->columns[data->column_count];
    *column = (tb_gui_table_column){
        .minwidth = chosen.minwidth > 0.0f ? chosen.minwidth : TB_GUI_TABLE_COLUMN_MINIMUM,
        .align = (int32_t)chosen.align,
        .editable = chosen.editable,
        .no_sort = chosen.no_sort};
    column->width =
        fmaxf(chosen.width > 0.0f ? chosen.width : TB_GUI_TABLE_COLUMN_WIDTH, column->minwidth);
    tb_gui_string_set(data->blocks, &column->heading,
                      tb_text_from_cstr(chosen.heading != NULL ? chosen.heading : ""));
    data->column_count++;
    /* A text filter over every column looks in this one too. */
    tb_gui_table_changed(table, data);
    return data->column_count - 1;
}

size_t tb_table_column_count(tb_widget table)
{
    const tb_gui_table *const data = tb_gui_table_of(table);
    return data != NULL ? data->column_count : 0;
}

float tb_table_column_width(tb_widget table, size_t column)
{
    const tb_gui_table *const data = tb_gui_table_of(table);
    return data != NULL && column < data->column_count ? data->columns[column].width : 0.0f;
}

bool tb_table_set_column_width(tb_widget table, size_t column, float width)
{
    tb_gui_table *const data = tb_gui_table_of(table);

    if (data == NULL || column >= data->column_count || !isfinite(width))
    {
        return false;
    }
    data->columns[column].width = fmaxf(width, data->columns[column].minwidth);
    tb_gui_mark_widget_layout(table.gui, table.index);
    return true;
}

/* ---------------------------------------------------------------------------
 * The source, sorting and filtering.
 * ------------------------------------------------------------------------- */

/* Show another source's rows: nothing is chosen, edited or sorted. */
static void tb_gui_table_take_source(tb_widget widget, tb_gui_table *table,
                                     const tb_table_source *source)
{
    table->source = source != NULL ? *source : (tb_table_source){0};
    table->editing = false;
    table->sort_column = SIZE_MAX;
    table->descending = false;
    tb_gui_selection_clear(&table->selection);
    table->selection.active = SIZE_MAX;
    table->selection.anchor = SIZE_MAX;
    table->offset = 0.0;
    tb_gui_table_changed(widget, table);
}

/* Let go of the model a table holds, if it holds one. */
static void tb_gui_table_release_model(tb_widget widget, tb_gui_table *table)
{
    if (table->model != NULL)
    {
        tb_gui_table_model_forget(table->model, widget);
        table->model = NULL;
    }
    table->follows = false;
}

/* Hold a model, so that it tells the table when it is destroyed, and when
 * it changes if the table follows it. */
static void tb_gui_table_hold_model(tb_widget widget, tb_gui_table *table, tb_table_model *model,
                                    bool follows)
{
    table->model = model;
    table->follows = follows;
    tb_gui_table_model_hold(model, widget);
}

bool tb_table_set_source(tb_widget table, const tb_table_source *source)
{
    tb_gui_table *const data = tb_gui_table_of(table);

    if (data == NULL)
    {
        return false;
    }
    tb_gui_table_release_model(table, data);
    tb_gui_table_take_source(table, data, source);
    /* A model's rows given as a plain source are still the model's: the
     * table is not refreshed by it, and is told when it is destroyed. */
    tb_table_model *const model = tb_gui_table_model_of(source);
    if (model != NULL)
    {
        tb_gui_table_hold_model(table, data, model, false);
    }
    return true;
}

bool tb_table_set_model(tb_widget table, tb_table_model *model)
{
    tb_gui_table *const data = tb_gui_table_of(table);

    if (data == NULL)
    {
        return false;
    }
    tb_gui_table_release_model(table, data);
    if (model == NULL)
    {
        tb_gui_table_take_source(table, data, NULL);
        return true;
    }
    const tb_table_source source = tb_table_model_source(model);
    tb_gui_table_take_source(table, data, &source);
    tb_gui_table_hold_model(table, data, model, true);
    return true;
}

void tb_gui_table_model_changed(tb_widget table)
{
    tb_gui_table *const data = tb_gui_table_of(table);

    if (data != NULL && data->follows)
    {
        tb_gui_table_changed(table, data);
    }
}

void tb_gui_table_model_gone(tb_widget table)
{
    tb_gui_table *const data = tb_gui_table_of(table);

    if (data != NULL)
    {
        data->model = NULL;
        data->follows = false;
        tb_gui_table_take_source(table, data, NULL);
    }
}

void tb_gui_table_forget_model(tb_gui *gui, tb_widget widget)
{
    const tb_gui_node *const node = tb_gui_node_at(gui, widget.index);

    if (node->kind != tb_table_class())
    {
        return;
    }
    tb_gui_table_release_model(widget, node->data);
}

bool tb_table_refresh(tb_widget table)
{
    tb_gui_table *const data = tb_gui_table_of(table);

    if (data == NULL)
    {
        return false;
    }
    tb_gui_table_changed(table, data);
    return true;
}

bool tb_table_sort(tb_widget table, size_t column, bool descending)
{
    tb_gui_table *const data = tb_gui_table_of(table);

    if (data == NULL || (column != SIZE_MAX && column >= data->column_count))
    {
        return false;
    }
    data->sort_column = column;
    data->descending = column != SIZE_MAX && descending;
    tb_gui_table_changed(table, data);
    return true;
}

size_t tb_table_sort_column(tb_widget table, bool *descending)
{
    const tb_gui_table *const data = tb_gui_table_of(table);

    if (descending != NULL)
    {
        *descending = data != NULL && data->descending;
    }
    return data != NULL ? data->sort_column : SIZE_MAX;
}

bool tb_table_set_filter(tb_widget table, tb_table_filter_function *filter, void *user)
{
    tb_gui_table *const data = tb_gui_table_of(table);

    if (data == NULL)
    {
        return false;
    }
    data->filter = filter;
    data->filter_user = user;
    tb_gui_table_changed(table, data);
    return true;
}

bool tb_table_set_filter_text(tb_widget table, const char *text, const size_t *columns,
                              size_t column_count)
{
    tb_gui_table *const data = tb_gui_table_of(table);

    TB_ASSERT(columns != NULL || column_count == 0);
    if (data == NULL)
    {
        return false;
    }
    tb_gui_string_set(data->blocks, &data->filter_text,
                      tb_text_from_cstr(text != NULL ? text : ""));
    data->filter_column_count =
        column_count < TB_GUI_TABLE_FILTER_COLUMNS ? column_count : TB_GUI_TABLE_FILTER_COLUMNS;
    for (size_t index = 0; index < data->filter_column_count; index++)
    {
        data->filter_columns[index] = columns[index];
    }
    tb_gui_table_changed(table, data);
    return true;
}

size_t tb_table_row_count(tb_widget table)
{
    tb_gui_table *const data = tb_gui_table_of(table);

    if (data == NULL)
    {
        return 0;
    }
    tb_gui_table_rows(data);
    return data->row_count;
}

size_t tb_table_row_at(tb_widget table, size_t position)
{
    tb_gui_table *const data = tb_gui_table_of(table);

    if (data == NULL)
    {
        return SIZE_MAX;
    }
    tb_gui_table_rows(data);
    return position < data->row_count ? (size_t)data->order[position] : SIZE_MAX;
}

size_t tb_table_position_of(tb_widget table, size_t row)
{
    tb_gui_table *const data = tb_gui_table_of(table);
    return data != NULL ? tb_gui_table_place_of(data, row) : SIZE_MAX;
}

/* ---------------------------------------------------------------------------
 * The selection.
 * ------------------------------------------------------------------------- */

static bool tb_gui_table_many(const tb_gui_table *table)
{
    return table->selectmode == TB_LISTBOX_MULTIPLE || table->selectmode == TB_LISTBOX_EXTENDED;
}

/* A place chosen by the mouse or a key: the command is called when the
 * selection changed. */
static void tb_gui_table_choose(tb_widget widget, tb_gui_table *table, size_t place,
                                uint32_t modifiers, bool toggle)
{
    if (tb_gui_selection_choose(&table->selection, table->selectmode, table->order,
                                table->row_count, place, modifiers, toggle))
    {
        (void)tb_widget_invoke(widget);
    }
}

bool tb_table_select(tb_widget table, size_t row, bool selected)
{
    tb_gui_table *const data = tb_gui_table_of(table);

    if (data == NULL)
    {
        return false;
    }
    tb_gui_table_rows(data);
    if (row >= data->selection.count)
    {
        return false;
    }
    if (selected && !tb_gui_table_many(data))
    {
        tb_gui_selection_clear(&data->selection);
    }
    (void)tb_gui_selection_set(&data->selection, row, selected);
    return true;
}

void tb_table_clear_selection(tb_widget table)
{
    tb_gui_table *const data = tb_gui_table_of(table);

    if (data != NULL)
    {
        tb_gui_selection_clear(&data->selection);
    }
}

bool tb_table_selected(tb_widget table, size_t row)
{
    const tb_gui_table *const data = tb_gui_table_of(table);
    return data != NULL && tb_gui_selection_has(&data->selection, row);
}

size_t tb_table_selection(tb_widget table, size_t *rows, size_t capacity)
{
    const tb_gui_table *const data = tb_gui_table_of(table);

    TB_ASSERT(rows != NULL || capacity == 0);
    return data != NULL ? tb_gui_selection_list(&data->selection, rows, capacity) : 0;
}

/* Add bytes to text that grows. */
static void tb_gui_table_append(const tb_blocks *blocks, char **text, size_t *length,
                                size_t *capacity, const char *bytes, size_t count)
{
    /* An empty cell adds nothing, and there may be no text yet to add to. */
    if (count == 0)
    {
        return;
    }
    if (*length + count > *capacity)
    {
        *capacity = (*length + count) * 2;
        *text = tb_blocks_realloc(blocks, *text, *capacity);
    }
    memcpy(*text + *length, bytes, count);
    *length += count;
}

size_t tb_table_copy_rows(tb_widget table)
{
    const tb_gui_table *const data = tb_gui_table_of(table);
    char cell[TB_GUI_CELL_CAPACITY] = {0};
    char *text = NULL;
    size_t length = 0;
    size_t capacity = 0;
    size_t copied = 0;

    if (data == NULL)
    {
        return 0;
    }
    /* In the order shown, which is not the order they were chosen in. */
    for (size_t place = 0; place < data->row_count; place++)
    {
        const size_t row = tb_gui_selection_row(data->order, place);
        if (!tb_gui_selection_has(&data->selection, row))
        {
            continue;
        }
        for (size_t column = 0; column < data->column_count; column++)
        {
            const tb_text found = tb_gui_table_cell_copy(data, row, column, cell);
            if (column > 0)
            {
                tb_gui_table_append(data->blocks, &text, &length, &capacity, "\t", 1);
            }
            tb_gui_table_append(data->blocks, &text, &length, &capacity, found.bytes, found.length);
        }
        tb_gui_table_append(data->blocks, &text, &length, &capacity, "\n", 1);
        copied++;
    }
    if (copied > 0)
    {
        tb_gui_set_clipboard(table.gui, tb_text_make(text, length));
    }
    tb_blocks_free(data->blocks, text);
    return copied;
}

size_t tb_table_active(tb_widget table)
{
    const tb_gui_table *const data = tb_gui_table_of(table);
    return data != NULL ? data->selection.active : SIZE_MAX;
}

bool tb_table_activate(tb_widget table, size_t row)
{
    tb_gui_table *const data = tb_gui_table_of(table);

    if (data == NULL || tb_gui_table_place_of(data, row) == SIZE_MAX)
    {
        return false;
    }
    data->selection.active = row;
    return true;
}

bool tb_table_see(tb_widget table, size_t row)
{
    tb_gui_table *const data = tb_gui_table_of(table);

    if (data == NULL)
    {
        return false;
    }
    const size_t place = tb_gui_table_place_of(data, row);
    if (place == SIZE_MAX)
    {
        return false;
    }
    tb_gui_layout(table.gui);
    const double height = (double)tb_gui_table_row_height(table);
    const double top = (double)place * height;
    if (top < data->offset)
    {
        tb_gui_table_scroll(table, data, top);
    }
    else if (top + height > data->offset + (double)data->view.height)
    {
        tb_gui_table_scroll(table, data, top + height - (double)data->view.height);
    }
    tb_gui_see_rect(table.gui, table.index, tb_gui_table_row_rect(table, data, place));
    return true;
}

/* ---------------------------------------------------------------------------
 * A cell edited in place.
 * ------------------------------------------------------------------------- */

/* Call a command of the table's, as invoking it calls its first. */
static void tb_gui_table_call(tb_widget widget, tb_gui_command command)
{
    if (command.callback != NULL)
    {
        const tb_gui_event event = tb_gui_event_for(widget, TB_GUI_EVENT_COMMAND);
        command.callback(&event, command.user);
    }
}

/* Scroll across as little as shows a column. */
static void tb_gui_table_see_column(tb_gui_table *table, size_t column)
{
    const float left = tb_gui_table_column_left(table, column) + table->offset_x - table->view.x;
    const float right = left + table->columns[column].width;

    if (left < table->offset_x)
    {
        tb_gui_table_scroll_x(table, left);
    }
    else if (right > table->offset_x + table->view.width)
    {
        tb_gui_table_scroll_x(table, right - table->view.width);
    }
}

/* The table of a handle whose cell at a row and a column can be edited;
 * NULL for a stale handle, another kind, a column that is not there or not
 * editable, a source that takes no text, and a row that is not shown. */
static tb_gui_table *tb_gui_table_with_cell(tb_widget table, size_t row, size_t column)
{
    tb_gui_table *const data = tb_gui_table_of(table);

    if (data == NULL || column >= data->column_count || !data->columns[column].editable ||
        data->source.set_text == NULL || tb_gui_table_place_of(data, row) == SIZE_MAX)
    {
        return NULL;
    }
    return data;
}

bool tb_table_edit(tb_widget table, size_t row, size_t column)
{
    tb_gui_table *data = tb_gui_table_with_cell(table, row, column);
    char buffer[TB_GUI_CELL_CAPACITY] = {0};

    if (data == NULL)
    {
        return false;
    }
    if (data->editing)
    {
        if (!tb_table_end_edit(table, true))
        {
            return false;
        }
        /* Ending the edit under way gave its text to the source and ran the
         * edit command, either of which may have done anything: destroyed
         * the table, or taken the row or the column away. */
        data = tb_gui_table_with_cell(table, row, column);
        if (data == NULL)
        {
            return false;
        }
    }
    (void)tb_table_see(table, row);
    tb_gui_table_see_column(data, column);
    tb_gui_field_set_text(&data->edit, tb_gui_table_cell(data, row, column, buffer));
    tb_ui_editor_select_all(&data->edit.editor);
    data->edit.scroll = (tb_vec2){0};
    data->edit.blink = table.gui->time;
    data->editing = true;
    data->edit_refused = false;
    data->edit_row = row;
    data->edit_column = column;
    data->selection.active = row;
    data->active_column = column;
    (void)tb_widget_focus(table);
    return true;
}

bool tb_table_editing(tb_widget table, size_t *row, size_t *column)
{
    const tb_gui_table *const data = tb_gui_table_of(table);

    if (data == NULL || !data->editing)
    {
        return false;
    }
    if (row != NULL)
    {
        *row = data->edit_row;
    }
    if (column != NULL)
    {
        *column = data->edit_column;
    }
    return true;
}

bool tb_table_end_edit(tb_widget table, bool commit)
{
    tb_gui_table *const data = tb_gui_table_of(table);
    const char *reason = NULL;
    bool taken = true;

    if (data == NULL || !data->editing)
    {
        return true;
    }
    if (!commit)
    {
        data->editing = false;
        data->edit_refused = false;
        return true;
    }
    if (data->source.set_text != NULL)
    {
        taken = data->source.set_text(data->source.user, data->edit_row, data->edit_column,
                                      tb_gui_field_text(&data->edit), &reason);
    }
    /* The source may have done anything: destroyed the table, or changed it. */
    tb_gui_table *const after = tb_gui_table_of(table);
    if (after == NULL)
    {
        return taken;
    }
    after->edited = true;
    after->last_row = after->edit_row;
    after->last_column = after->edit_column;
    after->last_refused = !taken;
    tb_gui_string_set(after->blocks, &after->reason,
                      tb_text_from_cstr(!taken && reason != NULL ? reason : ""));
    after->edit_refused = !taken;
    after->editing = !taken;
    tb_gui_table_call(table, after->edit_command);
    return taken;
}

bool tb_table_last_edit(tb_widget table, tb_table_edit_result *result)
{
    const tb_gui_table *const data = tb_gui_table_of(table);

    TB_ASSERT(result != NULL);
    if (data == NULL || !data->edited)
    {
        *result = (tb_table_edit_result){.reason = ""};
        return false;
    }
    *result =
        (tb_table_edit_result){.row = data->last_row,
                               .column = data->last_column,
                               .refused = data->last_refused,
                               .reason = data->reason.bytes != NULL ? data->reason.bytes : ""};
    return true;
}

/* ---------------------------------------------------------------------------
 * The kind's functions.
 * ------------------------------------------------------------------------- */

static void tb_gui_table_init(tb_widget widget, void *data)
{
    tb_gui_table *const table = data;

    table->blocks = &widget.gui->blocks;
    tb_gui_field_init(&table->edit, &widget.gui->blocks, false);
    /* Its text is the table's until the edit ends. */
    table->edit.deferred = true;
    tb_gui_selection_init(&table->selection, table->blocks);
    table->sort_column = SIZE_MAX;
    table->resizing = SIZE_MAX;
    table->pressed_heading = SIZE_MAX;
    table->hot = SIZE_MAX;
    table->order_stale = true;
}

static void tb_gui_table_destroy(tb_widget widget, void *data)
{
    tb_gui_table *const table = data;

    /* A table destroyed by its handle let go of its model then
     * (tb_gui_table_forget_model()); one released with its GUI does now. */
    tb_gui_table_release_model(widget, table);
    for (size_t column = 0; column < table->column_count; column++)
    {
        tb_gui_string_free(table->blocks, &table->columns[column].heading);
    }
    tb_blocks_free(table->blocks, table->columns);
    tb_blocks_free(table->blocks, table->order);
    tb_gui_string_free(table->blocks, &table->filter_text);
    tb_gui_string_free(table->blocks, &table->reason);
    tb_gui_selection_free(&table->selection);
    tb_gui_field_free(&table->edit);
}

static tb_vec2 tb_gui_table_measure(tb_widget widget, const void *data)
{
    tb_gui_table *const table = tb_widget_data(widget);
    const float border = tb_style_in(widget, 0)->border_width;
    const float row = tb_gui_table_row_height(widget);
    const float columns = tb_gui_table_columns_width(table);
    const size_t shown = table->height > 0 ? (size_t)table->height : (size_t)TB_GUI_TABLE_ROWS;

    (void)data;
    tb_gui_table_rows(table);
    const float width =
        table->width > 0.0f ? table->width : (columns > 0.0f ? columns : TB_GUI_TABLE_COLUMN_WIDTH);
    const float headings = table->no_headings ? 0.0f : row;
    const float bar = table->row_count > shown ? tb_gui_bar_width(widget) : 0.0f;
    return (tb_vec2){width + bar + 2.0f * border, headings + (float)shown * row + 2.0f * border};
}

static void tb_gui_table_arrange(tb_widget widget, void *data, tb_canvas_rect rect)
{
    tb_gui_table *const table = data;
    const float border = tb_style_in(widget, 0)->border_width;
    const float bar_width = tb_gui_bar_width(widget);
    const tb_canvas_rect inner = tb_ui_rect_inset(rect, border, border);
    const float row = tb_gui_table_row_height(widget);
    const float headings = table->no_headings ? 0.0f : row;

    tb_gui_table_rows(table);
    const double content = tb_gui_table_content_height(widget, table);
    table->view = (tb_canvas_rect){inner.x, inner.y + headings, inner.width,
                                   fmaxf(inner.height - headings, 0.0f)};
    table->bar = content > (double)table->view.height;
    if (table->bar)
    {
        table->view.width = fmaxf(inner.width - bar_width, 0.0f);
    }
    table->bar_x = tb_gui_table_columns_width(table) > table->view.width;
    if (table->bar_x)
    {
        table->view.height = fmaxf(table->view.height - bar_width, 0.0f);
        /* The bar across may leave too little room down for the rows. */
        if (!table->bar && content > (double)table->view.height)
        {
            table->bar = true;
            table->view.width = fmaxf(inner.width - bar_width, 0.0f);
        }
    }
    table->headings = (tb_canvas_rect){inner.x, inner.y, table->view.width, headings};
    table->track = (tb_canvas_rect){table->view.x + table->view.width, table->view.y, bar_width,
                                    table->view.height};
    table->track_x = (tb_canvas_rect){table->view.x, table->view.y + table->view.height,
                                      table->view.width, bar_width};
    tb_gui_table_scroll(widget, table, table->offset);
    tb_gui_table_scroll_x(table, table->offset_x);
}

static tb_gui_anchor tb_gui_table_anchor(int32_t align)
{
    switch ((tb_font_align)align)
    {
    case TB_FONT_ALIGN_CENTER:
        return TB_GUI_ANCHOR_CENTER;
    case TB_FONT_ALIGN_RIGHT:
        return TB_GUI_ANCHOR_E;
    case TB_FONT_ALIGN_LEFT:
        break;
    }
    return TB_GUI_ANCHOR_W;
}

/* An arrow beside a heading's text: up for the least first, down for the
 * largest. */
static void tb_gui_table_draw_mark(tb_gui_paint *paint, tb_canvas_rect cell, bool descending,
                                   tb_vec4 color, float thickness)
{
    const float size = cell.height * TB_GUI_TABLE_MARK;
    const tb_vec2 middle = {cell.x + cell.width - size * 2.0f, cell.y + cell.height * 0.5f};
    const float tip = descending ? middle.y + size * 0.5f : middle.y - size * 0.5f;
    const float base = descending ? middle.y - size * 0.5f : middle.y + size * 0.5f;

    tb_gui_paint_line(paint, (tb_vec2){middle.x - size, base}, (tb_vec2){middle.x, tip}, thickness,
                      color);
    tb_gui_paint_line(paint, (tb_vec2){middle.x, tip}, (tb_vec2){middle.x + size, base}, thickness,
                      color);
}

static void tb_gui_table_draw_headings(const tb_gui_table *table, tb_gui_paint *paint,
                                       const tb_style *style)
{
    tb_gui_paint headings = *paint;
    float left = table->headings.x - table->offset_x;

    headings.clip = tb_ui_rect_intersect(paint->clip, table->headings);
    tb_gui_paint_fill(&headings, table->headings, 0.0f,
                      tb_style_color(style, TB_GUI_TABLE_HEADING));
    for (size_t column = 0; column < table->column_count; column++)
    {
        const tb_gui_table_column *const at = &table->columns[column];
        const tb_canvas_rect cell = {left, table->headings.y, at->width, table->headings.height};
        const tb_gui_text_block block = {.text = tb_gui_string_text(&at->heading),
                                         .anchor = tb_gui_table_anchor(at->align)};
        const tb_vec4 color = tb_style_color(style, TB_GUI_TABLE_HEADING_TEXT);

        left += at->width;
        if (tb_ui_rect_empty(tb_ui_rect_intersect(headings.clip, cell)))
        {
            continue;
        }
        tb_gui_paint cut = headings;
        cut.clip = tb_ui_rect_intersect(headings.clip, cell);
        tb_gui_paint_text(&cut, &block, tb_ui_rect_inset(cell, style->padding.left, 0.0f), color);
        if (column == table->sort_column)
        {
            tb_gui_table_draw_mark(&cut, cell, table->descending, color,
                                   fmaxf(style->border_width, 1.0f));
        }
        tb_gui_paint_line(&headings, (tb_vec2){cell.x + cell.width, cell.y},
                          (tb_vec2){cell.x + cell.width, cell.y + cell.height}, style->border_width,
                          tb_style_color(style, TB_GUI_TABLE_SEPARATOR));
    }
}

/* The cell being edited: its ground, the field, and a ring that says
 * whether its text was refused. */
static void tb_gui_table_draw_editor(tb_widget widget, const tb_gui_table *table,
                                     tb_gui_paint *rows, tb_canvas_rect cell, const tb_style *style)
{
    tb_gui_paint cut = *rows;
    const tb_vec4 ring =
        tb_style_color(style, table->edit_refused ? TB_GUI_TABLE_INVALID : TB_GUI_TABLE_ACTIVE);

    cut.clip = tb_ui_rect_intersect(rows->clip, cell);
    tb_gui_paint_fill(&cut, cell, 0.0f, style->background);
    tb_gui_field_draw(widget, &table->edit, &cut, tb_gui_table_text_rect(widget, cell),
                      tb_gui_field_text(&table->edit));
    tb_gui_paint_outline(&cut, cell, 0.0f, fmaxf(style->border_width, 1.0f), ring);
}

static void tb_gui_table_draw_row(tb_widget widget, const tb_gui_table *table, tb_gui_paint *rows,
                                  size_t place, const tb_style *style)
{
    const size_t row = table->order[place];
    const tb_canvas_rect rect = tb_gui_table_row_rect(widget, table, place);
    const bool focused = (tb_widget_state(widget) & TB_WIDGET_FOCUSED) != 0;
    char buffer[TB_GUI_CELL_CAPACITY] = {0};
    float left = table->view.x - table->offset_x;

    if (tb_gui_selection_has(&table->selection, row))
    {
        tb_gui_paint_fill(rows, rect, 0.0f, tb_style_color(style, TB_GUI_TABLE_SELECTION));
    }
    else if (place == table->hot)
    {
        tb_gui_paint_fill(rows, rect, 0.0f, tb_style_color(style, TB_GUI_TABLE_HOT));
    }
    else if (table->striped && place % 2 == 1)
    {
        tb_gui_paint_fill(rows, rect, 0.0f, tb_style_color(style, TB_GUI_TABLE_ALTERNATE));
    }
    if (row == table->selection.active && focused)
    {
        tb_gui_paint_outline(rows, rect, 0.0f, style->border_width,
                             tb_style_color(style, TB_GUI_TABLE_ACTIVE));
    }
    for (size_t column = 0; column < table->column_count; column++)
    {
        const tb_gui_table_column *const at = &table->columns[column];
        const tb_canvas_rect cell = {left, rect.y, at->width, rect.height};
        tb_vec4 color = style->text_color;

        left += at->width;
        /* A column scrolled out of sight asks its source for nothing. */
        if (tb_ui_rect_empty(tb_ui_rect_intersect(rows->clip, cell)))
        {
            continue;
        }
        if (table->editing && row == table->edit_row && column == table->edit_column)
        {
            tb_gui_table_draw_editor(widget, table, rows, cell, style);
            continue;
        }
        const tb_gui_text_block block = {.text = tb_gui_table_cell(table, row, column, buffer),
                                         .anchor = tb_gui_table_anchor(at->align)};
        if (table->source.cell_color != NULL)
        {
            (void)table->source.cell_color(table->source.user, row, column, &color);
        }
        /* Each cell's text is cut off at its column's edge. */
        tb_gui_paint cut = *rows;
        cut.clip = tb_ui_rect_intersect(rows->clip, cell);
        tb_gui_paint_text(&cut, &block, tb_gui_table_text_rect(widget, cell), color);
    }
}

static void tb_gui_table_draw(tb_widget widget, const void *data, tb_gui_paint *paint)
{
    const tb_gui_table *const table = data;
    const tb_style *const style = tb_style_of(widget);
    const float height = tb_gui_table_row_height(widget);
    tb_gui_paint rows = *paint;

    rows.clip = tb_ui_rect_intersect(paint->clip, table->view);
    tb_gui_paint_box(paint, paint->rect, style);
    /* Rows are drawn within the view, and only those that can be seen. An
     * order waiting to be built is built by the layout before the draw. */
    if (!tb_ui_rect_empty(rows.clip) && height > 0.0f && !table->order_stale)
    {
        const double top = (double)rows.clip.y - (double)table->view.y + table->offset;
        const double first = fmax(floor(top / (double)height), 0.0);
        const double last =
            fmin(ceil((top + (double)rows.clip.height) / (double)height), (double)table->row_count);
        for (size_t place = (size_t)first; (double)place < last; place++)
        {
            tb_gui_table_draw_row(widget, table, &rows, place, style);
        }
    }
    if (!table->no_headings)
    {
        tb_gui_table_draw_headings(table, paint, style);
    }
    if (table->bar)
    {
        const tb_gui_bar bar = tb_gui_table_bar(widget, table);
        tb_gui_bar_draw(paint, &bar, table->dragging_bar, style);
    }
    if (table->bar_x)
    {
        const tb_gui_bar bar = tb_gui_table_bar_x(table);
        tb_gui_bar_draw(paint, &bar, table->dragging_bar_x, style);
    }
}

/* ---------------------------------------------------------------------------
 * The mouse.
 * ------------------------------------------------------------------------- */

/* A press on one of the bars: whether it was. */
static bool tb_gui_table_press_bars(tb_widget widget, tb_gui_table *table,
                                    const tb_gui_event *event)
{
    const tb_gui_bar down = tb_gui_table_bar(widget, table);
    const tb_gui_bar across = tb_gui_table_bar_x(table);
    const tb_gui_bar_part down_part =
        table->bar ? tb_gui_bar_part_at(&down, event->position) : TB_GUI_BAR_NONE;
    const tb_gui_bar_part across_part =
        table->bar_x ? tb_gui_bar_part_at(&across, event->position) : TB_GUI_BAR_NONE;

    if (down_part == TB_GUI_BAR_THUMB)
    {
        table->dragging_bar = true;
        table->grab = tb_gui_bar_grab(&down, event->position);
        return true;
    }
    if (down_part != TB_GUI_BAR_NONE)
    {
        tb_gui_table_scroll(widget, table, (double)tb_gui_bar_page(&down, down_part));
        return true;
    }
    if (across_part == TB_GUI_BAR_THUMB)
    {
        table->dragging_bar_x = true;
        table->grab = tb_gui_bar_grab(&across, event->position);
        return true;
    }
    if (across_part != TB_GUI_BAR_NONE)
    {
        tb_gui_table_scroll_x(table, tb_gui_bar_page(&across, across_part));
        return true;
    }
    return false;
}

static bool tb_gui_table_press(tb_widget widget, tb_gui_table *table, const tb_gui_event *event)
{
    const tb_canvas_rect editor = tb_gui_table_edit_cell(widget, table);

    if (event->button != TB_MOUSE_BUTTON_LEFT && event->button != TB_MOUSE_BUTTON_RIGHT)
    {
        return false;
    }
    if (table->editing)
    {
        /* In the cell being edited, the press places the caret; anywhere
         * else, it ends the edit first, and is lost when the text is refused. */
        if (event->button == TB_MOUSE_BUTTON_LEFT && tb_ui_rect_contains(editor, event->position))
        {
            return tb_gui_field_event(widget, &table->edit, event,
                                      tb_gui_table_text_rect(widget, editor));
        }
        if (!tb_table_end_edit(widget, true) || tb_gui_table_of(widget) == NULL)
        {
            return true;
        }
        tb_gui_table_rows(table);
    }
    const size_t place = tb_gui_table_place_at(widget, table, event->position);
    if (event->button == TB_MOUSE_BUTTON_RIGHT)
    {
        /* The row a context menu is opened over is chosen, unless it is
         * one of those chosen already. */
        if (place != SIZE_MAX && !tb_gui_selection_has(&table->selection, table->order[place]))
        {
            tb_gui_table_choose(widget, table, place, 0, false);
        }
        return false;
    }
    table->resizing = tb_gui_table_edge_at(table, event->position);
    if (table->resizing != SIZE_MAX)
    {
        return true;
    }
    if (tb_ui_rect_contains(table->headings, event->position))
    {
        table->pressed_heading = tb_gui_table_column_at(table, event->position.x);
        return true;
    }
    if (tb_gui_table_press_bars(widget, table, event))
    {
        return true;
    }
    if (place == SIZE_MAX)
    {
        return true;
    }
    const size_t column = tb_gui_table_column_at(table, event->position.x);
    table->active_column = column != SIZE_MAX ? column : table->active_column;
    table->selecting = true;
    tb_gui_table_choose(widget, table, place, event->modifiers, true);
    return true;
}

static void tb_gui_table_motion(tb_widget widget, tb_gui_table *table, const tb_gui_event *event)
{
    if (table->resizing != SIZE_MAX)
    {
        tb_gui_table_column *const column = &table->columns[table->resizing];
        column->width = fmaxf(event->position.x - tb_gui_table_column_left(table, table->resizing),
                              column->minwidth);
        tb_gui_mark_widget_layout(widget.gui, widget.index);
        return;
    }
    if (table->dragging_bar)
    {
        const tb_gui_bar bar = tb_gui_table_bar(widget, table);
        tb_gui_table_scroll(widget, table,
                            (double)tb_gui_bar_drag(&bar, event->position, table->grab));
        return;
    }
    if (table->dragging_bar_x)
    {
        const tb_gui_bar bar = tb_gui_table_bar_x(table);
        tb_gui_table_scroll_x(table, tb_gui_bar_drag(&bar, event->position, table->grab));
        return;
    }
    if (table->editing && table->edit.dragging)
    {
        (void)tb_gui_field_event(widget, &table->edit, event,
                                 tb_gui_table_edit_rect(widget, table));
        return;
    }
    table->hot = tb_gui_table_place_at(widget, table, event->position);
    /* Over a heading's edge, the cursor says it is dragged. */
    tb_widget_set_cursor(widget, tb_gui_table_edge_at(table, event->position) != SIZE_MAX
                                     ? TB_CURSOR_RESIZE_HORIZONTAL
                                     : TB_CURSOR_COUNT);
    /* Dragged over rows, a browse table follows the mouse, and an extended
     * one selects from its anchor. */
    if (table->selecting && table->hot != SIZE_MAX &&
        table->order[table->hot] != table->selection.active &&
        (table->selectmode == TB_LISTBOX_BROWSE || table->selectmode == TB_LISTBOX_EXTENDED))
    {
        const uint32_t modifiers =
            table->selectmode == TB_LISTBOX_EXTENDED ? TB_MODIFIER_SHIFT : 0u;
        tb_gui_table_choose(widget, table, table->hot, modifiers, false);
    }
}

/* A heading clicked: its column sorts the rows, the other way round when
 * it sorted them already. */
static void tb_gui_table_click_heading(tb_widget widget, tb_gui_table *table, size_t column)
{
    if (column >= table->column_count || table->columns[column].no_sort)
    {
        return;
    }
    table->descending = table->sort_column == column && !table->descending;
    table->sort_column = column;
    tb_gui_table_changed(widget, table);
    tb_gui_table_call(widget, table->sort_command);
}

static void tb_gui_table_release(tb_widget widget, tb_gui_table *table, const tb_gui_event *event)
{
    const size_t heading = table->pressed_heading;

    table->resizing = SIZE_MAX;
    table->pressed_heading = SIZE_MAX;
    table->dragging_bar = false;
    table->dragging_bar_x = false;
    table->selecting = false;
    if (table->editing)
    {
        (void)tb_gui_field_event(widget, &table->edit, event,
                                 tb_gui_table_edit_rect(widget, table));
    }
    if (heading != SIZE_MAX && tb_ui_rect_contains(table->headings, event->position) &&
        tb_gui_table_column_at(table, event->position.x) == heading)
    {
        tb_gui_table_click_heading(widget, table, heading);
    }
}

static bool tb_gui_table_double_click(tb_widget widget, tb_gui_table *table,
                                      const tb_gui_event *event)
{
    const size_t place = tb_gui_table_place_at(widget, table, event->position);
    const size_t column = tb_gui_table_column_at(table, event->position.x);

    if (event->button != TB_MOUSE_BUTTON_LEFT)
    {
        return false;
    }
    if (table->editing)
    {
        return tb_gui_field_event(widget, &table->edit, event,
                                  tb_gui_table_edit_rect(widget, table));
    }
    if (place == SIZE_MAX)
    {
        return true;
    }
    const size_t row = table->order[place];
    table->selection.active = row;
    /* A cell that is edited is edited; any other activates its row. */
    if (column != SIZE_MAX && tb_table_edit(widget, row, column))
    {
        return true;
    }
    tb_gui_table_call(widget, table->activate_command);
    return true;
}

/* ---------------------------------------------------------------------------
 * The keyboard.
 * ------------------------------------------------------------------------- */

/* A key while a cell is edited: Enter takes its text, Escape gives it up,
 * and every other key is the field's, so that none moves the focus away. */
static bool tb_gui_table_edit_key(tb_widget widget, tb_gui_table *table, const tb_gui_event *event)
{
    if (event->key == TB_KEY_ENTER)
    {
        (void)tb_table_end_edit(widget, true);
        return true;
    }
    if (event->key == TB_KEY_ESCAPE)
    {
        (void)tb_table_end_edit(widget, false);
        return true;
    }
    (void)tb_gui_field_event(widget, &table->edit, event, tb_gui_table_edit_rect(widget, table));
    return true;
}

/* The column F2 edits: the one last pressed where it is edited, or else
 * the first that is. SIZE_MAX for none. */
static size_t tb_gui_table_edit_column(const tb_gui_table *table)
{
    if (table->active_column < table->column_count && table->columns[table->active_column].editable)
    {
        return table->active_column;
    }
    for (size_t column = 0; column < table->column_count; column++)
    {
        if (table->columns[column].editable)
        {
            return column;
        }
    }
    return SIZE_MAX;
}

static bool tb_gui_table_key(tb_widget widget, tb_gui_table *table, const tb_gui_event *event)
{
    const bool control = (event->modifiers & TB_MODIFIER_CONTROL) != 0;
    const float height = tb_gui_table_row_height(widget);
    const size_t page =
        height > 0.0f
            ? (size_t)fmaxf(floorf(table->view.height / height + TB_GUI_TABLE_ROW_SLACK), 1.0f)
            : 1u;
    const size_t active =
        tb_gui_selection_place(table->order, table->row_count, table->selection.active);

    if (table->editing)
    {
        return tb_gui_table_edit_key(widget, table, event);
    }
    if (table->row_count == 0)
    {
        return false;
    }
    if (event->key == TB_KEY_A && control && tb_gui_table_many(table))
    {
        if (tb_gui_selection_range(&table->selection, table->order, table->row_count, 0,
                                   table->row_count - 1))
        {
            (void)tb_widget_invoke(widget);
        }
        return true;
    }
    if (event->key == TB_KEY_C && control)
    {
        (void)tb_table_copy_rows(widget);
        return true;
    }
    if (event->key == TB_KEY_F2 && active != SIZE_MAX)
    {
        const size_t column = tb_gui_table_edit_column(table);
        return column != SIZE_MAX && tb_table_edit(widget, table->selection.active, column);
    }
    if (event->key == TB_KEY_ENTER && active != SIZE_MAX)
    {
        tb_gui_table_call(widget, table->activate_command);
        return true;
    }
    if (event->key == TB_KEY_SPACE && active != SIZE_MAX)
    {
        tb_gui_table_choose(widget, table, active, event->modifiers | TB_MODIFIER_CONTROL, true);
        return true;
    }
    const size_t place = tb_gui_selection_key_place(table->row_count, active, page, 1, event->key);
    if (place == SIZE_MAX)
    {
        return false;
    }
    /* The row, before the command is called: it may show other rows. */
    const size_t row = table->order[place];
    /* A table of many moves only its active row, unless Shift extends it. */
    if (table->selectmode == TB_LISTBOX_MULTIPLE ||
        (table->selectmode == TB_LISTBOX_EXTENDED && control))
    {
        table->selection.active = row;
    }
    else
    {
        tb_gui_table_choose(widget, table, place, event->modifiers, false);
    }
    (void)tb_table_see(widget, row);
    return true;
}

static bool tb_gui_table_wheel(tb_widget widget, tb_gui_table *table, const tb_gui_event *event)
{
    const bool across = (event->modifiers & TB_MODIFIER_SHIFT) != 0;
    const float turned_across = across ? event->wheel.y : event->wheel.x;
    const float turned_down = across ? 0.0f : event->wheel.y;
    const double before = table->offset;
    const float before_x = table->offset_x;

    tb_gui_table_scroll(widget, table,
                        table->offset - (double)(turned_down * tb_gui_table_row_height(widget) *
                                                 TB_GUI_TABLE_WHEEL_ROWS));
    tb_gui_table_scroll_x(table, table->offset_x - turned_across * TB_GUI_TABLE_WHEEL_UNITS);
    return table->offset != before || table->offset_x != before_x;
}

static bool tb_gui_table_event(tb_widget widget, void *data, const tb_gui_event *event)
{
    tb_gui_table *const table = data;

    tb_gui_table_rows(table);
    switch (event->kind)
    {
    case TB_GUI_EVENT_PRESS:
        return tb_gui_table_press(widget, table, event);
    case TB_GUI_EVENT_DOUBLE_CLICK:
        return tb_gui_table_double_click(widget, table, event);
    case TB_GUI_EVENT_MOTION:
        tb_gui_table_motion(widget, table, event);
        return true;
    case TB_GUI_EVENT_RELEASE:
        tb_gui_table_release(widget, table, event);
        return true;
    case TB_GUI_EVENT_LEAVE:
        table->hot = SIZE_MAX;
        return false;
    case TB_GUI_EVENT_WHEEL:
        return tb_gui_table_wheel(widget, table, event);
    case TB_GUI_EVENT_KEY:
        return tb_gui_table_key(widget, table, event);
    case TB_GUI_EVENT_TEXT:
        return table->editing && tb_gui_field_event(widget, &table->edit, event,
                                                    tb_gui_table_edit_rect(widget, table));
    case TB_GUI_EVENT_FOCUS_OUT:
        /* The focus leaving takes the text, as Enter does; refused, the
         * editor stays, ringed as wrong, for the user to come back to. */
        table->edit.dragging = false;
        (void)tb_table_end_edit(widget, true);
        return false;
    case TB_GUI_EVENT_COMMAND:
        if (table->command.callback != NULL)
        {
            table->command.callback(event, table->command.user);
        }
        return true;
    case TB_GUI_EVENT_VALIDATE:
        /* Each keystroke of an edit, for the bindings that watch it. */
        return true;
    case TB_GUI_EVENT_ENTER:
    case TB_GUI_EVENT_CLICK:
    case TB_GUI_EVENT_FOCUS_IN:
    case TB_GUI_EVENT_RESIZE:
    case TB_GUI_EVENT_POPUP_CLOSE:
    case TB_GUI_EVENT_CHANGED:
    case TB_GUI_EVENT_BACK:
    case TB_GUI_EVENT_DRAG_ENTER:
    case TB_GUI_EVENT_DRAG_MOTION:
    case TB_GUI_EVENT_DRAG_LEAVE:
    case TB_GUI_EVENT_DROP:
    case TB_GUI_EVENT_DRAG_END:
    case TB_GUI_EVENT_COUNT:
        break;
    }
    return false;
}

/* ---------------------------------------------------------------------------
 * Properties.
 * ------------------------------------------------------------------------- */

static bool tb_gui_table_set_height(tb_widget widget, void *data, const tb_gui_value *value)
{
    tb_gui_table *const table = data;

    (void)widget;
    if (value->integer < 0)
    {
        return false;
    }
    table->height = value->integer;
    return true;
}

static bool tb_gui_table_get_height(tb_widget widget, const void *data, tb_gui_value *value)
{
    const tb_gui_table *const table = data;

    (void)widget;
    *value = tb_gui_int(table->height);
    return true;
}

static bool tb_gui_table_set_width(tb_widget widget, void *data, const tb_gui_value *value)
{
    tb_gui_table *const table = data;

    (void)widget;
    if (value->number < 0.0f)
    {
        return false;
    }
    table->width = value->number;
    return true;
}

static bool tb_gui_table_get_width(tb_widget widget, const void *data, tb_gui_value *value)
{
    const tb_gui_table *const table = data;

    (void)widget;
    *value = tb_gui_float(table->width);
    return true;
}

static bool tb_gui_table_set_offset(tb_widget widget, void *data, const tb_gui_value *value)
{
    tb_gui_table *const table = data;

    if (value->number < 0.0f)
    {
        return false;
    }
    tb_gui_table_rows(table);
    tb_gui_table_scroll(widget, table, (double)value->number);
    return true;
}

static bool tb_gui_table_get_offset(tb_widget widget, const void *data, tb_gui_value *value)
{
    const tb_gui_table *const table = data;

    (void)widget;
    *value = tb_gui_float((float)table->offset);
    return true;
}

static const tb_gui_property tb_gui_table_properties[] = {
    {.name = "selectmode",
     .type = TB_GUI_TYPE_ENUM,
     .offset = offsetof(tb_gui_table, selectmode),
     .names = tb_gui_table_selectmode_names,
     .name_count = TB_GUI_COUNT_OF(tb_gui_table_selectmode_names)},
    {.name = "height",
     .type = TB_GUI_TYPE_INT,
     .flags = TB_GUI_PROPERTY_LAYOUT,
     .get = tb_gui_table_get_height,
     .set = tb_gui_table_set_height},
    {.name = "width",
     .type = TB_GUI_TYPE_FLOAT,
     .flags = TB_GUI_PROPERTY_LAYOUT,
     .get = tb_gui_table_get_width,
     .set = tb_gui_table_set_width},
    {.name = "no_headings",
     .type = TB_GUI_TYPE_BOOL,
     .offset = offsetof(tb_gui_table, no_headings),
     .flags = TB_GUI_PROPERTY_LAYOUT},
    {.name = "striped", .type = TB_GUI_TYPE_BOOL, .offset = offsetof(tb_gui_table, striped)},
    {.name = "offset",
     .type = TB_GUI_TYPE_FLOAT,
     .get = tb_gui_table_get_offset,
     .set = tb_gui_table_set_offset},
    {.name = "command", .type = TB_GUI_TYPE_COMMAND, .offset = offsetof(tb_gui_table, command)},
    {.name = "activate_command",
     .type = TB_GUI_TYPE_COMMAND,
     .offset = offsetof(tb_gui_table, activate_command)},
    {.name = "sort_command",
     .type = TB_GUI_TYPE_COMMAND,
     .offset = offsetof(tb_gui_table, sort_command)},
    {.name = "edit_command",
     .type = TB_GUI_TYPE_COMMAND,
     .offset = offsetof(tb_gui_table, edit_command)},
};

/* What a layout file cannot hold yet (tb_widget_class::unsaved). */
static const char *tb_gui_table_unsaved(tb_widget widget, const void *data)
{
    const tb_gui_table *const table = data;

    (void)widget;
    if (table->source.row_count != NULL)
    {
        return "table source";
    }
    return table->column_count > 0 ? "table columns" : NULL;
}

static const tb_widget_class tb_gui_table_kind = {
    .name = "table",
    .role = TB_GUI_ROLE_TABLE,
    .data_size = sizeof(tb_gui_table),
    .properties = tb_gui_table_properties,
    .property_count = TB_GUI_COUNT_OF(tb_gui_table_properties),
    .flags = TB_WIDGET_CLASS_FOCUSABLE | TB_WIDGET_CLASS_FOCUS_ON_CLICK | TB_WIDGET_CLASS_ENGAGES,
    .mouse_filter = TB_GUI_MOUSE_STOP,
    .init = tb_gui_table_init,
    .destroy = tb_gui_table_destroy,
    .measure = tb_gui_table_measure,
    .arrange = tb_gui_table_arrange,
    .draw = tb_gui_table_draw,
    .event = tb_gui_table_event,
    .style = &tb_gui_table_style,
    .unsaved = tb_gui_table_unsaved};

static tb_gui_table *tb_gui_table_of(tb_widget widget)
{
    return tb_widget_class_of(widget) == &tb_gui_table_kind ? tb_widget_data(widget) : NULL;
}

const tb_widget_class *tb_table_class(void)
{
    return &tb_gui_table_kind;
}

tb_widget tb_table(tb_widget parent, const tb_table_desc *desc)
{
    const tb_table_desc chosen = desc != NULL ? *desc : (tb_table_desc){0};
    const tb_widget widget = tb_widget_create(parent, &tb_gui_table_kind);
    const tb_gui_value values[] = {tb_gui_enum((int32_t)chosen.selectmode),
                                   tb_gui_int(chosen.height),
                                   tb_gui_float(chosen.width),
                                   tb_gui_bool(chosen.no_headings),
                                   tb_gui_bool(chosen.striped),
                                   tb_gui_command_of(chosen.command, chosen.user),
                                   tb_gui_command_of(chosen.activate_command, chosen.user),
                                   tb_gui_command_of(chosen.sort_command, chosen.user),
                                   tb_gui_command_of(chosen.edit_command, chosen.user)};
    static const char *const names[] = {"selectmode",       "height",       "width",
                                        "no_headings",      "striped",      "command",
                                        "activate_command", "sort_command", "edit_command"};

    for (size_t index = 0; index < TB_GUI_COUNT_OF(names); index++)
    {
        (void)tb_widget_set(widget, names[index], &values[index]);
    }
    (void)tb_table_set_source(widget, &chosen.source);
    return widget;
}

void tb_gui_register_table(tb_gui *gui)
{
    (void)tb_gui_register_class(gui, &tb_gui_table_kind);
}
