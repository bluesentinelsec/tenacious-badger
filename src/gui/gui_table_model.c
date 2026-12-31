/* A table's model: rows of text the engine holds, as a ready data source,
 * the productivity layer of tables. It holds its cells in one array, a row
 * after another; the tables that follow it are refreshed when it changes. */
#include "gui_values.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/size.h"
#include "badger/sort.h"

#include <stddef.h>
#include <string.h>

/* Rows a model first holds. */
#define TB_GUI_MODEL_FIRST ((size_t)16)

/* A table that shows a model: where it keeps the model, and whether it is
 * refreshed as the model changes or only by its application. */
typedef struct tb_gui_model_table
{
    tb_widget table;
    tb_table_model **holder;
    bool follows;
} tb_gui_model_table;

struct tb_table_model
{
    /* Where it and its cells come from: the engine's heap, a model being
     * an application's own and no GUI's. */
    tb_blocks blocks;
    tb_gui_string *cells; /* `rows` times `columns`, a row after another */
    size_t rows;
    size_t capacity; /* rows */
    size_t columns;
    bool *numeric; /* a column's cells compare as numbers */
    tb_table_view_set_text_function *validate;
    void *validate_user;
    tb_gui_model_table *tables; /* those that show it */
    size_t table_count;
    size_t table_capacity;
};

tb_table_model *tb_table_model_create(size_t column_count)
{
    const tb_blocks blocks = tb_blocks_make(NULL);
    tb_table_model *const model = TB_BLOCKS_NEW(&blocks, tb_table_model);

    TB_ASSERT(column_count > 0);
    model->blocks = blocks;
    model->columns = column_count;
    model->numeric =
        (bool *)tb_blocks_calloc(&model->blocks, column_count, sizeof(*model->numeric));
    return model;
}

void tb_table_model_destroy(tb_table_model *model)
{
    if (model == NULL)
    {
        return;
    }
    /* Every table lets go of the model, a destroyed one whose release waits
     * for the end of an event among them: its holder is cleared, and a table
     * still alive shows nothing from then on. */
    while (model->table_count > 0)
    {
        const tb_gui_model_table shown = model->tables[model->table_count - 1];
        model->table_count--;
        *shown.holder = NULL;
        tb_gui_table_model_gone(shown.table);
    }
    for (size_t cell = 0; cell < model->rows * model->columns; cell++)
    {
        tb_gui_string_free(&model->blocks, &model->cells[cell]);
    }
    tb_blocks_free(&model->blocks, model->cells);
    tb_blocks_free(&model->blocks, model->numeric);
    tb_blocks_free(&model->blocks, model->tables);
    const tb_blocks blocks = model->blocks;
    tb_blocks_free(&blocks, model);
}

/* ---------------------------------------------------------------------------
 * The tables that follow it.
 * ------------------------------------------------------------------------- */

void tb_gui_table_model_follow(tb_table_model *model, tb_widget table, tb_table_model **holder,
                               bool follows)
{
    if (model->table_count == model->table_capacity)
    {
        model->table_capacity = model->table_capacity == 0 ? 4u : model->table_capacity * 2;
        model->tables = (tb_gui_model_table *)tb_blocks_realloc_array(
            &model->blocks, model->tables, model->table_capacity, sizeof(*model->tables));
    }
    model->tables[model->table_count] =
        TB_LITERAL(tb_gui_model_table){.table = table, .holder = holder, .follows = follows};
    model->table_count++;
}

void tb_gui_table_model_forget(tb_table_model *model, tb_table_model *const *holder)
{
    size_t kept = 0;

    for (size_t index = 0; index < model->table_count; index++)
    {
        if (model->tables[index].holder != holder)
        {
            model->tables[kept] = model->tables[index];
            kept++;
        }
    }
    model->table_count = kept;
}

/* The rows changed: each table that follows the model asks it again. */
static void tb_gui_model_changed(tb_table_model *model)
{
    for (size_t index = 0; index < model->table_count; index++)
    {
        if (model->tables[index].follows)
        {
            (void)tb_table_view_refresh(model->tables[index].table);
        }
    }
}

/* ---------------------------------------------------------------------------
 * Rows and cells.
 * ------------------------------------------------------------------------- */

size_t tb_table_model_row_count(const tb_table_model *model)
{
    TB_ASSERT(model != NULL);
    return model->rows;
}

size_t tb_table_model_column_count(const tb_table_model *model)
{
    TB_ASSERT(model != NULL);
    return model->columns;
}

size_t tb_table_model_insert(tb_table_model *model, size_t index, const char *const *cells,
                             size_t cell_count)
{
    TB_ASSERT(model != NULL);
    TB_ASSERT(cells != NULL || cell_count == 0);
    const size_t at = index < model->rows ? index : model->rows;
    size_t cell_capacity = 0;

    if (model->rows == model->capacity)
    {
        model->capacity = model->capacity == 0 ? TB_GUI_MODEL_FIRST : model->capacity * 2;
        const bool fits = tb_size_multiply(model->capacity, model->columns, &cell_capacity);
        TB_ASSERT_MSG(fits, "a table model larger than memory");
        (void)fits;
        model->cells = (tb_gui_string *)tb_blocks_realloc_array(
            &model->blocks, model->cells, cell_capacity, sizeof(*model->cells));
    }
    tb_gui_string *const row = &model->cells[at * model->columns];
    memmove(row + model->columns, row, (model->rows - at) * model->columns * sizeof(*row));
    for (size_t column = 0; column < model->columns; column++)
    {
        row[column] = TB_LITERAL(tb_gui_string){0};
        if (column < cell_count && cells[column] != NULL)
        {
            tb_gui_string_set(&model->blocks, &row[column], tb_text_from_cstr(cells[column]));
        }
    }
    model->rows++;
    tb_gui_model_changed(model);
    return at;
}

size_t tb_table_model_delete(tb_table_model *model, size_t first, size_t count)
{
    TB_ASSERT(model != NULL);
    if (first >= model->rows)
    {
        return 0;
    }
    const size_t removed = count < model->rows - first ? count : model->rows - first;
    tb_gui_string *const from = &model->cells[first * model->columns];
    for (size_t cell = 0; cell < removed * model->columns; cell++)
    {
        tb_gui_string_free(&model->blocks, &from[cell]);
    }
    memmove(from, from + removed * model->columns,
            (model->rows - first - removed) * model->columns * sizeof(*from));
    model->rows -= removed;
    tb_gui_model_changed(model);
    return removed;
}

tb_text tb_table_model_get(const tb_table_model *model, size_t row, size_t column)
{
    TB_ASSERT(model != NULL);
    if (row >= model->rows || column >= model->columns)
    {
        return tb_text_make("", 0);
    }
    return tb_gui_string_text(&model->cells[row * model->columns + column]);
}

bool tb_table_model_set(tb_table_model *model, size_t row, size_t column, const char *text)
{
    TB_ASSERT(model != NULL);
    TB_ASSERT(text != NULL);
    if (row >= model->rows || column >= model->columns)
    {
        return false;
    }
    tb_gui_string_set(&model->blocks, &model->cells[row * model->columns + column],
                      tb_text_from_cstr(text));
    tb_gui_model_changed(model);
    return true;
}

bool tb_table_model_set_numeric(tb_table_model *model, size_t column, bool numeric)
{
    TB_ASSERT(model != NULL);
    if (column >= model->columns)
    {
        return false;
    }
    model->numeric[column] = numeric;
    tb_gui_model_changed(model);
    return true;
}

void tb_table_model_set_validator(tb_table_model *model, tb_table_view_set_text_function *validate,
                                  void *user)
{
    TB_ASSERT(model != NULL);
    model->validate = validate;
    model->validate_user = user;
}

/* ---------------------------------------------------------------------------
 * The model as a data source.
 * ------------------------------------------------------------------------- */

static size_t tb_gui_model_row_count(void *user)
{
    const tb_table_model *const model = (const tb_table_model *)user;
    return model->rows;
}

static tb_text tb_gui_model_cell_text(void *user, size_t row, size_t column, char *buffer,
                                      size_t capacity)
{
    (void)buffer;
    (void)capacity;
    return tb_table_model_get((const tb_table_model *)user, row, column);
}

/* Two rows by a column: as numbers where the column is numeric and both
 * cells are numbers, a cell that is no number before one that is; and by
 * their text otherwise. */
static int tb_gui_model_compare(void *user, size_t left, size_t right, size_t column)
{
    const tb_table_model *const model = (const tb_table_model *)user;
    const tb_text first = tb_table_model_get(model, left, column);
    const tb_text second = tb_table_model_get(model, right, column);
    double first_number = 0.0;
    double second_number = 0.0;

    if (column < model->columns && model->numeric[column])
    {
        const bool first_reads = tb_gui_read_number(first, &first_number);
        const bool second_reads = tb_gui_read_number(second, &second_number);
        if (first_reads && second_reads)
        {
            return (first_number > second_number) - (first_number < second_number);
        }
        if (first_reads != second_reads)
        {
            return first_reads ? 1 : -1;
        }
    }
    return tb_text_compare(first, second);
}

/* Text typed into a cell of a table: checked, then kept. The tables that
 * follow the model are not refreshed, so that the row being edited is not
 * sorted away from under its user; they draw the cell as it is now. */
static bool tb_gui_model_set_text(void *user, size_t row, size_t column, tb_text text,
                                  const char **reason)
{
    tb_table_model *const model = (tb_table_model *)user;

    if (row >= model->rows || column >= model->columns)
    {
        return false;
    }
    if (model->validate != NULL &&
        !model->validate(model->validate_user, row, column, text, reason))
    {
        return false;
    }
    tb_gui_string_set(&model->blocks, &model->cells[row * model->columns + column], text);
    return true;
}

tb_table_view_source tb_table_model_source(tb_table_model *model)
{
    TB_ASSERT(model != NULL);
    return TB_LITERAL(tb_table_view_source){.user = model,
                                            .row_count = tb_gui_model_row_count,
                                            .cell_text = tb_gui_model_cell_text,
                                            .compare = tb_gui_model_compare,
                                            .set_text = tb_gui_model_set_text};
}

tb_table_model *tb_gui_table_model_of_source(const tb_table_view_source *source)
{
    if (source == NULL || source->row_count != tb_gui_model_row_count)
    {
        return NULL;
    }
    return (tb_table_model *)source->user;
}

/* ---------------------------------------------------------------------------
 * The model's own order.
 * ------------------------------------------------------------------------- */

typedef struct tb_gui_model_sorting
{
    tb_table_model *model;
    size_t column;
    bool descending;
} tb_gui_model_sorting;

static int tb_gui_model_sort_compare(const void *left, const void *right, void *context)
{
    const tb_gui_model_sorting *const sorting = (const tb_gui_model_sorting *)context;
    const int order = tb_gui_model_compare(sorting->model, *(const size_t *)left,
                                           *(const size_t *)right, sorting->column);
    const int sign = (order > 0) - (order < 0);

    return sorting->descending ? -sign : sign;
}

bool tb_table_model_sort(tb_table_model *model, size_t column, bool descending)
{
    TB_ASSERT(model != NULL);
    tb_gui_model_sorting sorting = {.model = model, .column = column, .descending = descending};

    if (column >= model->columns)
    {
        return false;
    }
    if (model->rows < 2)
    {
        return true;
    }
    /* The rows' places are sorted, then the cells are moved to them. */
    size_t *const order = (size_t *)tb_blocks_calloc(&model->blocks, model->rows, sizeof(*order));
    tb_gui_string *const sorted = (tb_gui_string *)tb_blocks_calloc(
        &model->blocks, model->rows * model->columns, sizeof(*sorted));
    for (size_t row = 0; row < model->rows; row++)
    {
        order[row] = row;
    }
    tb_sort_stable(order, model->rows, sizeof(*order), tb_gui_model_sort_compare, &sorting,
                   &model->blocks.allocator);
    for (size_t row = 0; row < model->rows; row++)
    {
        memcpy(&sorted[row * model->columns], &model->cells[order[row] * model->columns],
               model->columns * sizeof(*sorted));
    }
    memcpy(model->cells, sorted, model->rows * model->columns * sizeof(*sorted));
    tb_blocks_free(&model->blocks, sorted);
    tb_blocks_free(&model->blocks, order);
    tb_gui_model_changed(model);
    return true;
}
