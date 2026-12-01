/* The home screen's rows of cards: a row for each top-level category, in
 * the registry's order of them, holding the demos whose category begins
 * with it, by title; a card a demo; and where the focus is and
 * how far each row has scrolled. It knows the layout's sizes, not how
 * anything is drawn, so that its tests move the focus and the scroll frame
 * by frame.
 *
 * The focus moves as on a television's home screen: left and right along a
 * row, which scrolls so the focused card stays in view; up and down between
 * rows, each row keeping the card it last had; the rows scroll so the
 * focused row sits near the top, the row above it peeking in, and several
 * rows are seen at once. Scrolling and the focused card's growth ease
 * toward where they go, at a rate that does not depend on the frame rate.
 *
 * Threading: externally synchronized; the host keeps one, on its thread. */
#ifndef TB_HOST_ROWS_H
#define TB_HOST_ROWS_H

#include "badger/host.h"

#include <stdbool.h>
#include <stddef.h>

/* The most demos, the most rows, and the bytes of a row's title. */
#define TB_HOST_ROWS_MOST_DEMOS 256u
#define TB_HOST_ROWS_MOST 64u
#define TB_HOST_ROWS_TITLE_CAPACITY 64u

/* How large the focused card grows. */
#define TB_HOST_ROWS_FOCUS_SCALE 1.12f

/* The sizes the rows are laid out by, in units. */
typedef struct tb_host_rows_layout
{
    float card_width;  /* A card's width, unfocused. */
    float card_height; /* Its height. */
    float card_gap;    /* Between two cards of a row. */
    float row_height;  /* A row's height: its title, its cards, and the space under them. */
    float card_top;    /* From a row's top to its cards': its title's height. */
    float margin;      /* Before a row's first card, and after its last. */
    float width;       /* The width the rows are seen in. */
    float height;      /* The height. */
} tb_host_rows_layout;

/* A row: its title and its demos, by their indices in the entries given. */
typedef struct tb_host_row
{
    char title[TB_HOST_ROWS_TITLE_CAPACITY];
    size_t category;     /* Its category's place among the categories given. */
    size_t first;        /* The index of its first demo in `order`. */
    size_t count;        /* How many demos it has. */
    size_t column;       /* The card it last had the focus on. */
    float scroll;        /* How far it has scrolled, in units: eased toward `scroll_target`. */
    float scroll_target; /* Where it scrolls to. */
} tb_host_row;

/* The rows. Made by tb_host_rows_build(). */
typedef struct tb_host_rows
{
    const tb_host_entry *entries;
    size_t entry_count;
    size_t order[TB_HOST_ROWS_MOST_DEMOS]; /* The entries' indices, row by row. */
    tb_host_row rows[TB_HOST_ROWS_MOST];
    size_t row_count;
    size_t row;          /* The focused row. */
    float scroll;        /* How far the rows have scrolled down, in units: eased. */
    float scroll_target; /* Where they scroll to. */
    float growth;        /* The focused card's growth, 0 to 1: eased. */
    /* The card that last had the focus, shrinking back: its row, its
     * column, and its growth, eased to 0. */
    size_t last_row;
    size_t last_column;
    float shrink;
    tb_host_rows_layout layout;
} tb_host_rows;

/* Group the entries into rows: a row for each top-level category in
 * `categories`, in their order, with the entries whose category's first
 * part is its name, by title, ignoring case; a category without entries
 * has no row. The focus is on the first card. An entry in no category of
 * the list, or past the capacity, is left out. */
void tb_host_rows_build(tb_host_rows *rows, const tb_host_entry *entries, size_t count,
                        const char *const *categories, size_t category_count);

/* The place of a category's first part among the top-level categories;
 * `count` for none. */
size_t tb_host_rows_category(const char *category, const char *const *categories, size_t count);

/* Lay them out by sizes in units; the scroll targets follow. */
void tb_host_rows_set_layout(tb_host_rows *rows, const tb_host_rows_layout *layout);

/* Move the focus: -1 or +1 a row or a column. False when it cannot move
 * that way, so that the GUI moves the focus out of the rows. */
bool tb_host_rows_move(tb_host_rows *rows, int rows_down, int columns_right);

/* Focus a card, as a click does. False for one that is not there. */
bool tb_host_rows_focus(tb_host_rows *rows, size_t row, size_t column);

/* Ease the scrolls and the growth toward their targets, over real time. */
void tb_host_rows_advance(tb_host_rows *rows, double seconds);

/* The focused demo; NULL with no demos. */
const tb_host_entry *tb_host_rows_focused(const tb_host_rows *rows);

/* A row's demo at a column; NULL for none. */
const tb_host_entry *tb_host_rows_entry(const tb_host_rows *rows, size_t row, size_t column);

/* Where a card is, in units of the rows' area, scrolled, and how much it
 * has grown: 1 unfocused, up to TB_HOST_ROWS_FOCUS_SCALE focused. */
typedef struct tb_host_card_place
{
    float x, y, width, height;
    float scale;
} tb_host_card_place;
tb_host_card_place tb_host_rows_card(const tb_host_rows *rows, size_t row, size_t column);

/* The card at a point of the rows' area, as a click finds it. */
bool tb_host_rows_hit(const tb_host_rows *rows, float x, float y, size_t *row, size_t *column);

#endif
