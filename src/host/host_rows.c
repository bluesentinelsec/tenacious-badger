/* The home screen's rows of cards: grouping, focus, and eased scrolling. */
#include "host_rows.h"

#include "badger/fmt.h"
#include "badger/str.h"

#include <math.h>
#include <string.h>

/* How fast the scrolls and the growth close on their targets: the share
 * left after a second is e to the minus this. */
#define TB_HOST_ROWS_EASE_RATE 14.0

/* How much of the row above the focused one is seen, in rows. */
#define TB_HOST_ROWS_PEEK 0.3f

/* Closer than this, in units or in growth, is there. */
#define TB_HOST_ROWS_SNAP 0.01f

/* A letter of ASCII in lower case; any other byte as it is. */
static int tb_host_rows_lower(unsigned char byte)
{
    if (byte >= 'A' && byte <= 'Z')
    {
        return byte - 'A' + 'a';
    }
    return byte;
}

/* Compare two names, ignoring the case of ASCII letters. */
static int tb_host_rows_compare(const char *left, size_t left_length, const char *right,
                                size_t right_length)
{
    const size_t shorter = left_length < right_length ? left_length : right_length;

    for (size_t index = 0; index < shorter; index++)
    {
        const int a = tb_host_rows_lower((unsigned char)left[index]);
        const int b = tb_host_rows_lower((unsigned char)right[index]);
        if (a != b)
        {
            return a < b ? -1 : 1;
        }
    }
    if (left_length == right_length)
    {
        return 0;
    }
    return left_length < right_length ? -1 : 1;
}

/* The first part of a category: before its first '/'. */
static size_t tb_host_rows_group_length(const char *category)
{
    const size_t slash = tb_str_find_char(category, 0, TB_STR_END, '/');

    return slash == TB_STR_NOT_FOUND ? tb_str_length(category) : slash;
}

/* Whether a demo belongs to a top-level category: its category's first
 * part is the category's name. */
static bool tb_host_rows_in(const tb_host_entry *entry, const char *category)
{
    const size_t length = tb_host_rows_group_length(entry->category);

    return length == tb_str_length(category) && memcmp(entry->category, category, length) == 0;
}

/* Whether demo `a` goes before demo `b` in a row: by title. */
static bool tb_host_rows_before(const tb_host_entry *a, const tb_host_entry *b)
{
    return tb_host_rows_compare(a->title, tb_str_length(a->title), b->title,
                                tb_str_length(b->title)) < 0;
}

/* Add the demos of a category as a row, by title; none adds no row. */
static void tb_host_rows_add_row(tb_host_rows *rows, const char *category, size_t place,
                                 size_t count)
{
    const size_t first = rows->entry_count;

    for (size_t index = 0; index < count && rows->entry_count < TB_HOST_ROWS_MOST_DEMOS; index++)
    {
        if (!tb_host_rows_in(&rows->entries[index], category))
        {
            continue;
        }
        /* An insertion sort: a row has a handful of demos, not thousands. */
        size_t at = rows->entry_count;
        while (at > first &&
               tb_host_rows_before(&rows->entries[index], &rows->entries[rows->order[at - 1]]))
        {
            rows->order[at] = rows->order[at - 1];
            at--;
        }
        rows->order[at] = index;
        rows->entry_count++;
    }
    if (rows->entry_count == first)
    {
        return;
    }
    tb_host_row *const row = &rows->rows[rows->row_count];
    rows->row_count++;
    (void)tb_fmt_buffer(row->title, sizeof(row->title), "%s", category);
    row->first = first;
    row->category = place;
    row->count = rows->entry_count - first;
}

size_t tb_host_rows_category(const char *category, const char *const *categories, size_t count)
{
    const tb_host_entry probe = {.category = category};

    for (size_t index = 0; index < count; index++)
    {
        if (tb_host_rows_in(&probe, categories[index]))
        {
            return index;
        }
    }
    return count;
}

void tb_host_rows_build(tb_host_rows *rows, const tb_host_entry *entries, size_t count,
                        const char *const *categories, size_t category_count)
{
    *rows = TB_LITERAL(tb_host_rows){0};
    rows->entries = entries;
    for (size_t index = 0; index < category_count && rows->row_count < TB_HOST_ROWS_MOST; index++)
    {
        tb_host_rows_add_row(rows, categories[index], index, count);
    }
}

/* Where a card's column begins along its row, unscrolled. */
static float tb_host_rows_column_x(const tb_host_rows *rows, size_t column)
{
    return rows->layout.margin + (float)column * (rows->layout.card_width + rows->layout.card_gap);
}

/* Scroll the focused row so its focused card is wholly seen, and the rows
 * so the focused row is. */
static void tb_host_rows_follow_focus(tb_host_rows *rows)
{
    const tb_host_rows_layout *const layout = &rows->layout;

    if (rows->row_count == 0)
    {
        return;
    }
    tb_host_row *const row = &rows->rows[rows->row];
    const float left = tb_host_rows_column_x(rows, row->column) - layout->margin;
    const float right = left + layout->card_width + layout->margin * 2.0f;
    if (left < row->scroll_target)
    {
        row->scroll_target = left;
    }
    else if (right > row->scroll_target + layout->width)
    {
        row->scroll_target = right - layout->width;
    }
    /* The focused row sits near the top, the row above it peeking in, as
     * a television's home screen keeps it; the rows stop at their ends. */
    const float total = (float)rows->row_count * layout->row_height;
    const float most = total > layout->height ? total - layout->height : 0.0f;
    float target = (float)rows->row * layout->row_height - layout->row_height * TB_HOST_ROWS_PEEK;
    if (target > most)
    {
        target = most;
    }
    if (target < 0.0f)
    {
        target = 0.0f;
    }
    rows->scroll_target = target;
    if (row->scroll_target < 0.0f)
    {
        row->scroll_target = 0.0f;
    }
}

void tb_host_rows_set_layout(tb_host_rows *rows, const tb_host_rows_layout *layout)
{
    rows->layout = *layout;
    tb_host_rows_follow_focus(rows);
}

bool tb_host_rows_focus(tb_host_rows *rows, size_t row, size_t column)
{
    if (row >= rows->row_count || column >= rows->rows[row].count)
    {
        return false;
    }
    if (row != rows->row || column != rows->rows[row].column)
    {
        rows->last_row = rows->row;
        rows->last_column = rows->row_count > 0 ? rows->rows[rows->row].column : 0;
        rows->shrink = rows->growth;
        rows->growth = 0.0f;
    }
    rows->row = row;
    rows->rows[row].column = column;
    tb_host_rows_follow_focus(rows);
    return true;
}

bool tb_host_rows_move(tb_host_rows *rows, int rows_down, int columns_right)
{
    if (rows->row_count == 0)
    {
        return false;
    }
    const tb_host_row *const row = &rows->rows[rows->row];
    if (columns_right < 0 && row->column == 0)
    {
        return false;
    }
    if (columns_right > 0 && row->column + 1 >= row->count)
    {
        return false;
    }
    if (rows_down < 0 && rows->row == 0)
    {
        return false;
    }
    if (rows_down > 0 && rows->row + 1 >= rows->row_count)
    {
        return false;
    }
    if (rows_down != 0)
    {
        const size_t next_row = rows_down < 0 ? rows->row - 1 : rows->row + 1;
        return tb_host_rows_focus(rows, next_row, rows->rows[next_row].column);
    }
    if (columns_right == 0)
    {
        return false;
    }
    const size_t column = columns_right < 0 ? row->column - 1 : row->column + 1;
    return tb_host_rows_focus(rows, rows->row, column);
}

/* Move a value toward a target, eased over real time. */
static float tb_host_rows_ease(float value, float target, double seconds)
{
    const double share = 1.0 - exp(-TB_HOST_ROWS_EASE_RATE * seconds);
    const float next = value + (target - value) * (float)share;

    if (fabsf(target - next) < TB_HOST_ROWS_SNAP)
    {
        return target;
    }
    return next;
}

void tb_host_rows_advance(tb_host_rows *rows, double seconds)
{
    if (seconds <= 0.0)
    {
        return;
    }
    rows->scroll = tb_host_rows_ease(rows->scroll, rows->scroll_target, seconds);
    rows->growth = tb_host_rows_ease(rows->growth, 1.0f, seconds);
    rows->shrink = tb_host_rows_ease(rows->shrink, 0.0f, seconds);
    for (size_t index = 0; index < rows->row_count; index++)
    {
        tb_host_row *const row = &rows->rows[index];
        row->scroll = tb_host_rows_ease(row->scroll, row->scroll_target, seconds);
    }
}

const tb_host_entry *tb_host_rows_entry(const tb_host_rows *rows, size_t row, size_t column)
{
    if (row >= rows->row_count || column >= rows->rows[row].count)
    {
        return NULL;
    }
    return &rows->entries[rows->order[rows->rows[row].first + column]];
}

const tb_host_entry *tb_host_rows_focused(const tb_host_rows *rows)
{
    if (rows->row_count == 0)
    {
        return NULL;
    }
    return tb_host_rows_entry(rows, rows->row, rows->rows[rows->row].column);
}

tb_host_card_place tb_host_rows_card(const tb_host_rows *rows, size_t row, size_t column)
{
    const tb_host_rows_layout *const layout = &rows->layout;
    tb_host_card_place place = {0};

    if (row >= rows->row_count)
    {
        return place;
    }
    const bool focused = row == rows->row && column == rows->rows[row].column;
    const bool last = row == rows->last_row && column == rows->last_column;
    float grown = 0.0f;
    if (focused)
    {
        grown = rows->growth;
    }
    else if (last)
    {
        grown = rows->shrink;
    }
    place.scale = 1.0f + (TB_HOST_ROWS_FOCUS_SCALE - 1.0f) * grown;
    place.width = layout->card_width * place.scale;
    place.height = layout->card_height * place.scale;
    /* A card grows about its middle. */
    place.x = tb_host_rows_column_x(rows, column) - rows->rows[row].scroll -
              (place.width - layout->card_width) * 0.5f;
    place.y = (float)row * layout->row_height + layout->card_top - rows->scroll -
              (place.height - layout->card_height) * 0.5f;
    return place;
}

bool tb_host_rows_hit(const tb_host_rows *rows, float x, float y, size_t *row, size_t *column)
{
    for (size_t index = 0; index < rows->row_count; index++)
    {
        for (size_t at = 0; at < rows->rows[index].count; at++)
        {
            const tb_host_card_place place = tb_host_rows_card(rows, index, at);
            if (x >= place.x && x < place.x + place.width && y >= place.y &&
                y < place.y + place.height)
            {
                *row = index;
                *column = at;
                return true;
            }
        }
    }
    return false;
}
