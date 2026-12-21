/** @file vt.h
 * @brief VT sequences, written into a text builder: the cursor moved,
 * shown or hidden, parts of a line or the screen erased, and styles set,
 * for a program that draws on a terminal's main screen a part at a time.
 *
 * A line editor redraws its rows; a progress line redraws itself; a REPL
 * colors its prompt. Each builds what it writes with these, and writes it
 * once with tb_terminal_write(). A program that owns the whole screen draws
 * with badger/screen.h instead, which writes the same sequences.
 *
 * @code
 * tb_text_builder output = TB_TEXT_BUILDER_INIT;
 * tb_text_builder_init(&output, NULL);
 * tb_vt_cursor_up(&output, 2);
 * tb_vt_cursor_column(&output, 0);
 * tb_vt_erase_screen(&output, TB_VT_ERASE_TO_END);
 * const tb_screen_style green = {.foreground = TB_SCREEN_INDEXED(2)};
 * tb_vt_style(&output, &green, TB_SCREEN_COLORS_256);
 * tb_text_builder_append(&output, TB_TEXT(">>> "));
 * tb_vt_reset_style(&output);
 * const tb_text bytes = tb_text_builder_text(&output);
 * (void)tb_terminal_write(terminal, bytes.bytes, bytes.length, NULL);
 * @endcode
 *
 * Rows and columns are counted from 0 and written as VT counts them, from
 * 1. A move of 0 cells writes nothing, since a VT terminal moves one for a
 * count of 0.
 *
 * **Layers.** These are primitives. badger/screen.h is the productivity
 * layer for a whole screen, and badger/line_editor.h draws with these.
 *
 * @par Threading
 * Thread-safe: no function keeps state. The caller serializes the use of
 * one builder.
 */
#ifndef TB_VT_H
#define TB_VT_H

#include "badger/api.h"
#include "badger/screen.h"
#include "badger/text_builder.h"

#include <stdbool.h>
#include <stddef.h>

/** @brief What part an erase takes, from the cursor. */
typedef enum tb_vt_erase
{
    TB_VT_ERASE_TO_END,   /**< From the cursor to the end, the cursor's cell included. */
    TB_VT_ERASE_TO_START, /**< From the start to the cursor, its cell included. */
    TB_VT_ERASE_ALL       /**< All of it. */
} tb_vt_erase;

/**
 * @brief Move the cursor to a cell: `CSI row;column H`.
 * @param output Required: initialized; the sequence is added to its end.
 * @param row From 0 at the top.
 * @param column From 0 at the left.
 */
TB_API void tb_vt_cursor_to(tb_text_builder *output, size_t row, size_t column);

/**
 * @brief Move the cursor up: `CSI n A`; nothing for 0.
 * @param output Required: initialized; the sequence is added to its end.
 * @param rows How many; the terminal stops at the top.
 */
TB_API void tb_vt_cursor_up(tb_text_builder *output, size_t rows);

/**
 * @brief Move the cursor down: `CSI n B`; nothing for 0.
 * @param output Required: initialized; the sequence is added to its end.
 * @param rows How many; the terminal stops at the bottom, without scrolling.
 */
TB_API void tb_vt_cursor_down(tb_text_builder *output, size_t rows);

/**
 * @brief Move the cursor right: `CSI n C`; nothing for 0.
 * @param output Required: initialized; the sequence is added to its end.
 * @param columns How many; the terminal stops at the right edge.
 */
TB_API void tb_vt_cursor_forward(tb_text_builder *output, size_t columns);

/**
 * @brief Move the cursor left: `CSI n D`; nothing for 0.
 * @param output Required: initialized; the sequence is added to its end.
 * @param columns How many; the terminal stops at the left edge.
 */
TB_API void tb_vt_cursor_back(tb_text_builder *output, size_t columns);

/**
 * @brief Move the cursor to a column of its row: a carriage return for 0,
 * `CSI n G` for any other.
 * @param output Required: initialized; the sequence is added to its end.
 * @param column From 0 at the left.
 */
TB_API void tb_vt_cursor_column(tb_text_builder *output, size_t column);

/**
 * @brief Show or hide the cursor: `CSI ?25h` or `CSI ?25l`.
 * @param output Required: initialized; the sequence is added to its end.
 * @param visible true to show it.
 */
TB_API void tb_vt_show_cursor(tb_text_builder *output, bool visible);

/**
 * @brief Erase part of the cursor's line: `CSI K`, `CSI 1K` or `CSI 2K`.
 * The cursor does not move.
 * @param output Required: initialized; the sequence is added to its end.
 * @param part Which part.
 */
TB_API void tb_vt_erase_line(tb_text_builder *output, tb_vt_erase part);

/**
 * @brief Erase part of the screen: `CSI J`, `CSI 1J` or `CSI 2J`. The
 * cursor does not move.
 * @param output Required: initialized; the sequence is added to its end.
 * @param part Which part.
 */
TB_API void tb_vt_erase_screen(tb_text_builder *output, tb_vt_erase part);

/**
 * @brief Set a style, from the terminal's default: `CSI 0;... m`, with the
 * colors a terminal of `colors` shows nearest to the style's, as
 * badger/screen.h writes them.
 * @param output Required: initialized; the sequence is added to its end.
 * @param style Required.
 * @param colors The colors the terminal shows; with #TB_SCREEN_COLORS_NONE, only the
 * attributes are written; #TB_SCREEN_COLORS_AUTOMATIC reads the environment, as
 * tb_screen_colors_from_environment() does.
 */
TB_API void tb_vt_style(tb_text_builder *output, const tb_screen_style *style,
                        tb_screen_colors colors);

/**
 * @brief Go back to the terminal's default style: `CSI 0m`.
 * @param output Required: initialized; the sequence is added to its end.
 */
TB_API void tb_vt_reset_style(tb_text_builder *output);

#endif
