/* The rows chosen in a kind whose rows are a data source's: see
 * gui_select.h. */
#include "gui_select.h"

#include "badger/assert.h"
#include "badger/memory.h"

#include <string.h>

#define TB_GUI_BITS_PER_BYTE ((size_t)8)

void tb_gui_selection_init(tb_gui_selection *selection, const tb_blocks *blocks)
{
    *selection =
        TB_LITERAL(tb_gui_selection){.blocks = blocks, .active = SIZE_MAX, .anchor = SIZE_MAX};
}

void tb_gui_selection_free(tb_gui_selection *selection)
{
    tb_blocks_free(selection->blocks, selection->bits);
    tb_gui_selection_init(selection, selection->blocks);
}

static size_t tb_gui_selection_bytes(size_t count)
{
    return count / TB_GUI_BITS_PER_BYTE + 1u;
}

/* Room for every row there is, made when a row is first chosen: a table
 * nobody chooses from holds no bit. */
static void tb_gui_selection_reserve(tb_gui_selection *selection)
{
    const size_t bytes = tb_gui_selection_bytes(selection->count);

    if (bytes <= selection->capacity)
    {
        return;
    }
    selection->bits = (uint8_t *)tb_blocks_realloc(selection->blocks, selection->bits, bytes);
    memset(selection->bits + selection->capacity, 0, bytes - selection->capacity);
    selection->capacity = bytes;
}

bool tb_gui_selection_has(const tb_gui_selection *selection, size_t row)
{
    if (row >= selection->count || row / TB_GUI_BITS_PER_BYTE >= selection->capacity)
    {
        return false;
    }
    const uint8_t mask = (uint8_t)(1u << (row % TB_GUI_BITS_PER_BYTE));
    return (selection->bits[row / TB_GUI_BITS_PER_BYTE] & mask) != 0;
}

bool tb_gui_selection_set(tb_gui_selection *selection, size_t row, bool selected)
{
    if (row >= selection->count || tb_gui_selection_has(selection, row) == selected)
    {
        return false;
    }
    tb_gui_selection_reserve(selection);
    const uint8_t mask = (uint8_t)(1u << (row % TB_GUI_BITS_PER_BYTE));
    uint8_t *const byte = &selection->bits[row / TB_GUI_BITS_PER_BYTE];
    if (selected)
    {
        *byte = (uint8_t)(*byte | mask);
        selection->chosen++;
    }
    else
    {
        *byte = (uint8_t)(*byte & (uint8_t)~mask);
        selection->chosen--;
    }
    return true;
}

void tb_gui_selection_clear(tb_gui_selection *selection)
{
    if (selection->chosen > 0)
    {
        memset(selection->bits, 0, selection->capacity);
        selection->chosen = 0;
    }
}

void tb_gui_selection_resize(tb_gui_selection *selection, size_t count)
{
    /* The rows past the new end, one by one: there are few, or none. */
    for (size_t row = count; row < selection->count && selection->chosen > 0; row++)
    {
        (void)tb_gui_selection_set(selection, row, false);
    }
    selection->count = count;
    if (selection->active >= count)
    {
        selection->active = SIZE_MAX;
    }
    if (selection->anchor >= count)
    {
        selection->anchor = SIZE_MAX;
    }
}

size_t tb_gui_selection_list(const tb_gui_selection *selection, size_t *rows, size_t capacity)
{
    size_t found = 0;

    TB_ASSERT(rows != NULL || capacity == 0);
    for (size_t row = 0; row < selection->count && found < selection->chosen; row++)
    {
        if (!tb_gui_selection_has(selection, row))
        {
            continue;
        }
        if (found < capacity)
        {
            rows[found] = row;
        }
        found++;
    }
    return found;
}

size_t tb_gui_selection_row(const uint32_t *order, size_t place)
{
    return order != NULL ? (size_t)order[place] : place;
}

size_t tb_gui_selection_place(const uint32_t *order, size_t places, size_t row)
{
    if (order == NULL)
    {
        return row < places ? row : SIZE_MAX;
    }
    for (size_t place = 0; place < places; place++)
    {
        if ((size_t)order[place] == row)
        {
            return place;
        }
    }
    return SIZE_MAX;
}

bool tb_gui_selection_range(tb_gui_selection *selection, const uint32_t *order, size_t places,
                            size_t from, size_t to)
{
    const size_t low = from < to ? from : to;
    const size_t high = from < to ? to : from;
    const size_t chosen_before = selection->chosen;
    size_t chosen_in_range = 0;
    size_t wanted = 0;

    for (size_t place = low; place <= high && place < places; place++)
    {
        wanted++;
        chosen_in_range +=
            tb_gui_selection_has(selection, tb_gui_selection_row(order, place)) ? 1u : 0u;
    }
    /* Unchanged when the range alone was chosen before. */
    if (chosen_before == wanted && chosen_in_range == wanted)
    {
        return false;
    }
    tb_gui_selection_clear(selection);
    for (size_t place = low; place <= high && place < places; place++)
    {
        (void)tb_gui_selection_set(selection, tb_gui_selection_row(order, place), true);
    }
    return true;
}

bool tb_gui_selection_choose(tb_gui_selection *selection, int32_t mode, const uint32_t *order,
                             size_t places, size_t place, uint32_t modifiers, bool toggle)
{
    const bool shift = (modifiers & TB_MODIFIER_SHIFT) != 0;
    const bool control = (modifiers & TB_MODIFIER_CONTROL) != 0;
    const size_t row = tb_gui_selection_row(order, place);
    const size_t anchor = selection->anchor != SIZE_MAX
                              ? tb_gui_selection_place(order, places, selection->anchor)
                              : SIZE_MAX;

    TB_ASSERT(place < places);
    selection->active = row;
    switch ((tb_listbox_selectmode)mode)
    {
    case TB_LISTBOX_MULTIPLE:
        if (!toggle)
        {
            return false;
        }
        return tb_gui_selection_set(selection, row, !tb_gui_selection_has(selection, row));
    case TB_LISTBOX_EXTENDED:
        if (shift && anchor != SIZE_MAX)
        {
            return tb_gui_selection_range(selection, order, places, anchor, place);
        }
        selection->anchor = row;
        if (control && toggle)
        {
            return tb_gui_selection_set(selection, row, !tb_gui_selection_has(selection, row));
        }
        return tb_gui_selection_range(selection, order, places, place, place);
    case TB_LISTBOX_BROWSE:
    case TB_LISTBOX_SINGLE:
        break;
    }
    selection->anchor = row;
    return tb_gui_selection_range(selection, order, places, place, place);
}

size_t tb_gui_selection_key_place(size_t places, size_t from, size_t page, size_t across,
                                  tb_key key)
{
    const size_t last = places - 1;
    const size_t line = across > 0 ? across : 1u;
    const size_t jump = page > 0 ? page : 1u;
    const bool grid = line > 1;

    TB_ASSERT(places > 0);
    if (from == SIZE_MAX)
    {
        /* No active row yet: the first key that moves goes to the first, or
         * End to the last. */
        const bool moves = key == TB_KEY_UP || key == TB_KEY_DOWN || key == TB_KEY_PAGE_UP ||
                           key == TB_KEY_PAGE_DOWN || key == TB_KEY_HOME ||
                           (grid && (key == TB_KEY_LEFT || key == TB_KEY_RIGHT));
        if (key == TB_KEY_END)
        {
            return last;
        }
        return moves ? 0 : SIZE_MAX;
    }
    if (key == TB_KEY_UP)
    {
        return from >= line ? from - line : from;
    }
    if (key == TB_KEY_DOWN)
    {
        return last - from >= line ? from + line : (grid ? from : last);
    }
    if (key == TB_KEY_LEFT && grid)
    {
        return from > 0 ? from - 1 : 0;
    }
    if (key == TB_KEY_RIGHT && grid)
    {
        return from < last ? from + 1 : last;
    }
    if (key == TB_KEY_PAGE_UP)
    {
        return from > jump ? from - jump : 0;
    }
    if (key == TB_KEY_PAGE_DOWN)
    {
        return last - from > jump ? from + jump : last;
    }
    if (key == TB_KEY_HOME)
    {
        return 0;
    }
    if (key == TB_KEY_END)
    {
        return last;
    }
    return SIZE_MAX;
}
