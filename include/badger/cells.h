/** @file cells.h
 * @brief Text in a terminal's cells: how many cells a character takes, and
 * where the characters a user sees as one begin and end.
 *
 * A terminal shows text on a grid of cells. Most characters take one; East
 * Asian wide and fullwidth characters and emoji take two; combining marks,
 * joiners and variation selectors take none, and are drawn over the
 * character before them. A grapheme is what a user sees as one character,
 * and moves over as one: a character and the marks that follow it, an emoji
 * joined to others by U+200D, or a pair of regional indicators, which is a
 * flag.
 *
 * The widths are those terminals give, as `wcwidth` gives them: a table of
 * the ranges of Unicode that are wide or take no cell, compiled in. A
 * grapheme takes the cells of its first character, a flag two.
 *
 * @par Threading
 * Thread-safe: no function keeps state. The caller ensures that the text is
 * not changed during a call.
 */
#ifndef TB_CELLS_H
#define TB_CELLS_H

#include "badger/api.h"

#include <stddef.h>
#include <stdint.h>

/**
 * @brief The cells a character takes: 0, 1 or 2.
 * @param scalar A Unicode scalar. A control character, which a terminal
 * does not draw, takes 0; so does a value that is no scalar.
 * @return 0, 1 or 2: 2 for a wide character, 0 for one that takes no cell of its own, 1 for any
 * other.
 */
TB_API unsigned tb_cells_of_scalar(uint32_t scalar);

/**
 * @brief The grapheme that starts at a byte offset: where the next one
 * starts, and the cells it takes.
 * @param bytes UTF-8; NULL only when `length` is 0. A byte that is not part
 * of a character is a grapheme of its own, of one cell, as U+FFFD is shown.
 * @param length Bytes of `bytes`.
 * @param offset Where the grapheme starts; at most `length`.
 * @param[out] next Required: the start of the next grapheme, or `length`;
 * `offset` itself when `offset` is `length`.
 * @return The cells the grapheme takes; 0 at the end of the text.
 */
TB_API unsigned tb_cells_next_grapheme(const char *bytes, size_t length, size_t offset,
                                       size_t *next);

/**
 * @brief The start of the grapheme that ends at a byte offset.
 * @param bytes UTF-8; NULL only when `length` is 0.
 * @param length Bytes of `bytes`.
 * @param offset Where the grapheme ends; at most `length`. It should be the
 * start of a grapheme, as tb_cells_next_grapheme() gives them.
 * @return Where the grapheme before `offset` starts; 0 at the start.
 */
TB_API size_t tb_cells_previous_grapheme(const char *bytes, size_t length, size_t offset);

/**
 * @brief The cells a text takes, the sum of its graphemes'.
 * @param bytes UTF-8; NULL only when `length` is 0.
 * @param length Bytes of `bytes`.
 * @return The cells, as tb_cells_next_grapheme() counts each grapheme; 0 for an empty text.
 */
TB_API size_t tb_cells_of_text(const char *bytes, size_t length);

#endif
