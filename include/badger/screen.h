/** @file screen.h
 * @brief A terminal's screen as a grid of cells to draw into, as curses
 * has: text with styles and colors, in windows, written to the terminal as
 * only what changed.
 *
 * A screen keeps two grids of the terminal's size: what the terminal shows,
 * and what the program has drawn since. A program draws into windows, which
 * are rectangles of the screen, then flushes: the screen writes the cells
 * that differ, moving the cursor the shortest way it knows, in one write.
 *
 * @code
 * tb_screen *screen = NULL;
 * if (tb_screen_open(terminal, NULL, &screen, &error) != TB_TERMINAL_OK)
 * {
 *     report(error.message);
 * }
 * const tb_screen_window whole = tb_screen_window_of(screen);
 * const tb_screen_window status = tb_screen_window_sub(&whole, 0, whole.rows - 1, whole.columns,
 * 1); tb_screen_style reverse = TB_SCREEN_STYLE_INIT; reverse.attributes = TB_SCREEN_REVERSE;
 * tb_screen_fill(&status, &reverse);
 * (void)tb_screen_put_text(&status, 0, 0, &reverse, "ready", 5);
 * (void)tb_screen_flush(screen, &error);
 * ...on TB_TERMINAL_EVENT_RESIZE: tb_screen_resize(screen, &event.size), and draw again...
 * tb_screen_close(screen);
 * @endcode
 *
 * **The terminal's screen.** Opening a screen puts the terminal on its
 * alternate screen, as full-screen programs do, and hides the cursor;
 * closing it gives the user back the screen they had. A screen whose options
 * ask for the main screen clears it and draws on it instead.
 *
 * **Text.** Text is UTF-8, drawn a grapheme to a cell, or two cells for a
 * wide one (see badger/cells.h). A wide grapheme that would cross a window's
 * right edge is a space instead. Control characters and graphemes of no
 * cells, such as a combining mark with nothing before it, are not drawn. A
 * grapheme longer than #TB_SCREEN_CELL_BYTES - 1 bytes keeps its first
 * character only.
 *
 * **Colors.** A color is the terminal's default, one of 256 indexed colors
 * (the first 16 are the terminal's own palette), or a 24-bit RGB color.
 * Terminals that show fewer get the nearest they show: RGB becomes the
 * nearest of the 256, and both become the nearest of the 16, as the screen's
 * color depth says. #TB_SCREEN_COLORS_AUTOMATIC reads the environment, as
 * tb_screen_colors_from_environment() says.
 *
 * @par Threading
 * Externally synchronized: the caller serializes every call that names the
 * same screen, or a window of it. Different screens are independent.
 */
#ifndef TB_SCREEN_H
#define TB_SCREEN_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/language.h"
#include "badger/terminal.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief A screen. Opened by tb_screen_open(); owned by the caller; closed
 * by tb_screen_close(). */
typedef struct tb_screen tb_screen;

/** @brief Bytes a cell holds for its grapheme, its NUL included. */
#define TB_SCREEN_CELL_BYTES 16

/** @brief The colors a terminal shows. */
typedef enum tb_screen_colors
{
    TB_SCREEN_COLORS_AUTOMATIC, /**< As tb_screen_colors_from_environment() says. */
    TB_SCREEN_COLORS_NONE,      /**< None: attributes only, as `NO_COLOR` asks. */
    TB_SCREEN_COLORS_16,        /**< The 16 of the terminal's palette. */
    TB_SCREEN_COLORS_256,       /**< xterm's 256. */
    TB_SCREEN_COLORS_TRUECOLOR  /**< 24-bit RGB. */
} tb_screen_colors;

/** @brief What kind of color a #tb_screen_color is. */
typedef enum tb_screen_color_kind
{
    TB_SCREEN_COLOR_DEFAULT, /**< The terminal's own foreground or background. */
    TB_SCREEN_COLOR_INDEXED, /**< One of 256: `index`. */
    TB_SCREEN_COLOR_RGB      /**< `red`, `green` and `blue`. */
} tb_screen_color_kind;

/** @brief A color. Zero is the terminal's default. */
typedef struct tb_screen_color
{
    uint8_t kind;  /**< A #tb_screen_color_kind. */
    uint8_t index; /**< For an indexed color: which, 0 to 255. */
    uint8_t red;   /**< For an RGB color: red, 0 to 255. */
    uint8_t green; /**< For an RGB color: green. */
    uint8_t blue;  /**< For an RGB color: blue. */
} tb_screen_color;

/** @brief An indexed color, as an expression: `TB_SCREEN_INDEXED(9)`. */
#define TB_SCREEN_INDEXED(index)                                                                   \
    (TB_LITERAL(tb_screen_color){TB_SCREEN_COLOR_INDEXED, (uint8_t)(index), 0, 0, 0})

/** @brief An RGB color, as an expression: `TB_SCREEN_RGB(255, 128, 0)`. */
#define TB_SCREEN_RGB(red, green, blue)                                                            \
    (TB_LITERAL(tb_screen_color){TB_SCREEN_COLOR_RGB, 0, (uint8_t)(red), (uint8_t)(green),         \
                                 (uint8_t)(blue)})

/** @brief Attributes of a style, as bits of its `attributes`. */
typedef enum tb_screen_attribute
{
    TB_SCREEN_BOLD = 1u << 0,         /**< Bold, or bright. */
    TB_SCREEN_DIM = 1u << 1,          /**< Dim. */
    TB_SCREEN_ITALIC = 1u << 2,       /**< Italic. */
    TB_SCREEN_UNDERLINE = 1u << 3,    /**< Underlined. */
    TB_SCREEN_REVERSE = 1u << 4,      /**< Foreground and background swapped. */
    TB_SCREEN_STRIKETHROUGH = 1u << 5 /**< Struck through. */
} tb_screen_attribute;

/** @brief How text is drawn. Zero is the terminal's default. */
typedef struct tb_screen_style
{
    tb_screen_color foreground; /**< The text's color. */
    tb_screen_color background; /**< The cell's color. */
    uint8_t attributes;         /**< #tb_screen_attribute bits. */
} tb_screen_style;

/** @brief The terminal's default style. */
#define TB_SCREEN_STYLE_INIT {{0}, {0}, 0}

/** @brief How to open a screen. Zero-initialize; every zero is a sound
 * choice. */
typedef struct tb_screen_options
{
    /** Where the screen gets its memory; NULL for the heap. Copied. */
    const tb_allocator *allocator;
    tb_screen_colors colors; /**< The colors the terminal shows. */
    /** Draw on the main screen, which the first flush clears, rather than
     * on the alternate screen. */
    bool main_screen;
} tb_screen_options;

/**
 * @brief A rectangle of a screen to draw into, in cells. A value: copy it
 * freely. Made by tb_screen_window_of() and tb_screen_window_sub(); valid
 * while its screen is open.
 */
typedef struct tb_screen_window
{
    tb_screen *screen; /**< The screen it is of. */
    uint32_t column;   /**< Its left edge on the screen, from 0. */
    uint32_t row;      /**< Its top edge on the screen, from 0. */
    uint32_t columns;  /**< Its width. */
    uint32_t rows;     /**< Its height. */
} tb_screen_window;

/**
 * @brief Open a screen on a terminal, the terminal's size, blank.
 *
 * The terminal should be raw, and is the screen's to write while the screen
 * is open.
 *
 * @param terminal Required; it must outlive the screen.
 * @param options NULL for all zero.
 * @param[out] screen Required; the screen on success, the caller's to close with tb_screen_close()
 * before its terminal; NULL otherwise.
 * @param[out] error Optional; says why on failure.
 * @return TB_TERMINAL_OK, or why the terminal could not be written.
 */
TB_API tb_terminal_result tb_screen_open(tb_terminal *terminal, const tb_screen_options *options,
                                         tb_screen **screen, tb_terminal_error *error);

/**
 * @brief Close a screen: give the terminal back its style and its cursor,
 * and the main screen.
 * @param screen NULL is accepted and does nothing.
 */
TB_API void tb_screen_close(tb_screen *screen);

/**
 * @brief The size of a screen.
 * @param screen Required.
 * @param[out] size Required.
 */
TB_API void tb_screen_size_of(const tb_screen *screen, tb_terminal_size *size);

/**
 * @brief The colors a screen draws with, automatic resolved.
 * @param screen Required.
 * @return The colors; never #TB_SCREEN_COLORS_AUTOMATIC.
 */
TB_API tb_screen_colors tb_screen_colors_of(const tb_screen *screen);

/**
 * @brief Give a screen a new size, after the terminal said it changed. The
 * screen is blank, and drawn whole by the next flush: draw it again.
 * @param screen Required.
 * @param size Required; at least 1 by 1.
 */
TB_API void tb_screen_resize(tb_screen *screen, const tb_terminal_size *size);

/**
 * @brief Draw the whole screen at the next flush, not only what changed: after
 * something else wrote to the terminal.
 * @param screen Required.
 */
TB_API void tb_screen_invalidate(tb_screen *screen);

/**
 * @brief The window of the whole screen.
 * @param screen Required.
 * @return The window, by value: the size the screen has when this is called.
 */
TB_API tb_screen_window tb_screen_window_of(tb_screen *screen);

/**
 * @brief A window inside another, cut to fit inside it.
 * @param parent Required.
 * @param column Its left edge, in the parent.
 * @param row Its top edge, in the parent.
 * @param columns Its width.
 * @param rows Its height.
 * @return The window; of no cells when it is all outside the parent.
 */
TB_API tb_screen_window tb_screen_window_sub(const tb_screen_window *parent, uint32_t column,
                                             uint32_t row, uint32_t columns, uint32_t rows);

/**
 * @brief Fill a window with spaces of a style.
 * @param window Required.
 * @param style NULL for the default.
 */
TB_API void tb_screen_fill(const tb_screen_window *window, const tb_screen_style *style);

/**
 * @brief Draw text on a row of a window, as far as the window goes.
 * @param window Required.
 * @param column Where it starts, in the window.
 * @param row Which row of the window.
 * @param style NULL for the default.
 * @param text UTF-8; NULL only when `length` is 0.
 * @param length Bytes of `text`.
 * @return The cells drawn.
 */
TB_API uint32_t tb_screen_put_text(const tb_screen_window *window, uint32_t column, uint32_t row,
                                   const tb_screen_style *style, const char *text, size_t length);

/**
 * @brief Show the cursor at a cell of a window, from the next flush.
 * @param window Required. A cell outside the window or the screen hides it.
 * @param column The cell's column, in the window.
 * @param row The cell's row, in the window.
 */
TB_API void tb_screen_show_cursor(const tb_screen_window *window, uint32_t column, uint32_t row);

/**
 * @brief Hide the cursor, from the next flush.
 * @param screen Required.
 */
TB_API void tb_screen_hide_cursor(tb_screen *screen);

/**
 * @brief What a cell of a screen holds, as drawn since the last flush.
 * @param screen Required.
 * @param column The cell's column; less than the screen's width.
 * @param row The cell's row; less than the screen's height.
 * @param[out] text Optional: the cell's grapheme, terminated; empty for the
 * second cell of a wide one. At least #TB_SCREEN_CELL_BYTES bytes.
 * @param[out] style Optional: the cell's style.
 */
TB_API void tb_screen_cell(const tb_screen *screen, uint32_t column, uint32_t row, char *text,
                           tb_screen_style *style);

/**
 * @brief Write to the terminal what changed since the last flush, in one
 * write, and put the cursor where it is to be shown.
 * @param screen Required.
 * @param[out] error Optional; says why on failure.
 * @return TB_TERMINAL_OK, or why the terminal could not be written.
 */
TB_API tb_terminal_result tb_screen_flush(tb_screen *screen, tb_terminal_error *error);

/**
 * @brief The colors the environment says the terminal shows: none where
 * `NO_COLOR` is set and not empty; truecolor where `COLORTERM` is
 * `truecolor` or `24bit`, or where `WT_SESSION` says Windows Terminal runs
 * it, or where `TERM` is not set, as in a Windows console; 256 where `TERM`
 * names 256 colors; 16 otherwise.
 * @param no_color The value of `NO_COLOR`, or NULL.
 * @param colorterm The value of `COLORTERM`, or NULL.
 * @param term The value of `TERM`, or NULL.
 * @param wt_session The value of `WT_SESSION`, or NULL.
 * @return Never #TB_SCREEN_COLORS_AUTOMATIC.
 * @par Threading Thread-safe.
 */
TB_API tb_screen_colors tb_screen_colors_from(const char *no_color, const char *colorterm,
                                              const char *term, const char *wt_session);

/**
 * @brief tb_screen_colors_from() of the process's environment.
 * @return The colors; never #TB_SCREEN_COLORS_AUTOMATIC.
 * @par Threading Thread-safe, while nothing changes the environment.
 */
TB_API tb_screen_colors tb_screen_colors_from_environment(void);

#endif
