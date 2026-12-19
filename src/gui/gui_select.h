/* The rows chosen in a kind whose rows are a data source's: a table's, an
 * icon grid's. A bit a row of the source, so that a hundred thousand rows
 * cost a few kilobytes, with the active row the keyboard moves and the
 * anchor a range is chosen from; and a row chosen by the mouse or a key as
 * a list box's modes have it. */
#ifndef TB_GUI_SELECT_H
#define TB_GUI_SELECT_H

#include "gui_internal.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct tb_gui_selection
{
    const tb_blocks *blocks; /* borrowed: the memory of the GUI its widget is of */
    uint8_t *bits;           /* a bit a row; NULL while no row was ever chosen */
    size_t capacity;         /* bytes of `bits` */
    size_t count;            /* rows there are */
    size_t chosen;           /* rows chosen */
    size_t active;           /* a row, or SIZE_MAX */
    size_t anchor;           /* a row, or SIZE_MAX */
} tb_gui_selection;

/* A selection of no row, with no active row, whose bits come from
 * `blocks`: borrowed until it is freed. */
void tb_gui_selection_init(tb_gui_selection *selection, const tb_blocks *blocks);
void tb_gui_selection_free(tb_gui_selection *selection);

/* The rows there are: those past the end are chosen no more, and an active
 * row or an anchor past it is none. */
void tb_gui_selection_resize(tb_gui_selection *selection, size_t count);

bool tb_gui_selection_has(const tb_gui_selection *selection, size_t row);
/* Choose a row or not: whether that changed anything. */
bool tb_gui_selection_set(tb_gui_selection *selection, size_t row, bool selected);
void tb_gui_selection_clear(tb_gui_selection *selection);
/* The rows chosen, least first: how many, of which the first `capacity`
 * are written. */
size_t tb_gui_selection_list(const tb_gui_selection *selection, size_t *rows, size_t capacity);

/* The row shown at a place: `order[place]`, or the place itself when the
 * rows are shown in the source's order (`order` NULL). */
size_t tb_gui_selection_row(const uint32_t *order, size_t place);
/* The place a row is shown at among `places`; SIZE_MAX for none. */
size_t tb_gui_selection_place(const uint32_t *order, size_t places, size_t row);

/* Choose the rows shown from one place to another, both included, and no
 * other: whether that changed anything. */
bool tb_gui_selection_range(tb_gui_selection *selection, const uint32_t *order, size_t places,
                            size_t from, size_t to);

/* A place chosen by the mouse or a key, as a selection mode
 * (tb_listbox_selectmode) has it: the active row moves there, and the
 * selection follows the mode and the modifiers held. `toggle` is a press or
 * Space, which turns a row on and off where the mode allows; a key that
 * only moves passes false. Returns whether the selection changed. */
bool tb_gui_selection_choose(tb_gui_selection *selection, int32_t mode, const uint32_t *order,
                             size_t places, size_t place, uint32_t modifiers, bool toggle);

/* The place a key moves the active row to among `places` (more than 0),
 * `page` rows a page and `across` rows a line (1 for a list; a grid's
 * cells across, where Left and Right move by one); SIZE_MAX for a key that
 * does not move. `from` is the active row's place, or SIZE_MAX. */
size_t tb_gui_selection_key_place(size_t places, size_t from, size_t page, size_t across,
                                  tb_key key);

#endif
