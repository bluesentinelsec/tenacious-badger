#define _CRT_SECURE_NO_WARNINGS /* getenv returns borrowed storage by design. */
/* The screen of badger/screen.h: two grids of cells, what the terminal shows
 * and what has been drawn since, and a flush that writes the difference. */
#include "badger/screen.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/cells.h"
#include "badger/fmt.h"
#include "badger/str.h"
#include "badger/utf8.h"

#include <stdlib.h>
#include <string.h>

/* The sequences of the alternate screen, the cursor, and the default style. */
#define TB_SCREEN_ALTERNATE_ON "\x1b[?1049h"
#define TB_SCREEN_ALTERNATE_OFF "\x1b[?1049l"
#define TB_SCREEN_CURSOR_ON "\x1b[?25h"
#define TB_SCREEN_CURSOR_OFF "\x1b[?25l"
#define TB_SCREEN_RESET "\x1b[0m"
#define TB_SCREEN_CLEAR "\x1b[0m\x1b[H\x1b[2J"

/* The first indexed colors past the 16, and past the 6 by 6 by 6 cube: the
 * 24 grays. */
#define TB_SCREEN_CUBE_FIRST 16u
#define TB_SCREEN_GRAY_FIRST 232u

typedef struct tb_screen_slot
{
    char bytes[TB_SCREEN_CELL_BYTES]; /* The grapheme, terminated; empty after a wide one. */
    uint8_t width;                    /* 1 or 2; 0 for the second cell of a wide grapheme. */
    tb_screen_style style;
} tb_screen_slot;

struct tb_screen
{
    tb_allocator allocator;
    tb_terminal *terminal;
    tb_screen_colors colors;
    bool main_screen;
    tb_terminal_size size;
    size_t count;
    tb_screen_slot *shown; /* What the terminal shows. */
    tb_screen_slot *drawn; /* What has been drawn. */
    bool redraw;           /* The next flush draws everything. */
    bool cursor_wanted;
    uint32_t cursor_column;
    uint32_t cursor_row;
    bool cursor_shown; /* The terminal shows its cursor. */
    /* Where the terminal's cursor is, when known: not after a write into the
     * last column, where terminals differ on where it is. */
    bool position_known;
    uint32_t column;
    uint32_t row;
    tb_array *output; /* char */
};

/* ---------------------------------------------------------------------------
 * Colors.
 * ------------------------------------------------------------------------- */

/* xterm's default palette of the 16 colors. */
static const uint8_t tb_screen_palette[16][3] = {
    {0, 0, 0},     {205, 0, 0},     {0, 205, 0},     {205, 205, 0},   {0, 0, 238}, {205, 0, 205},
    {0, 205, 205}, {229, 229, 229}, {127, 127, 127}, {255, 0, 0},     {0, 255, 0}, {255, 255, 0},
    {92, 92, 255}, {255, 0, 255},   {0, 255, 255},   {255, 255, 255},
};

/* The levels of each channel of the 6 by 6 by 6 cube. */
static const uint8_t tb_screen_levels[6] = {0, 95, 135, 175, 215, 255};

static uint32_t tb_screen_distance(const uint8_t left[3], const uint8_t right[3])
{
    uint32_t distance = 0;
    for (size_t channel = 0; channel < 3; channel++)
    {
        const int difference = (int)left[channel] - (int)right[channel];
        distance += (uint32_t)(difference * difference);
    }
    return distance;
}

/* The RGB of an indexed color. */
static void tb_screen_index_rgb(uint8_t index, uint8_t rgb[3])
{
    if (index < TB_SCREEN_CUBE_FIRST)
    {
        memcpy(rgb, tb_screen_palette[index], 3);
        return;
    }
    if (index >= TB_SCREEN_GRAY_FIRST)
    {
        const uint8_t gray = (uint8_t)(8u + 10u * (unsigned)(index - TB_SCREEN_GRAY_FIRST));
        rgb[0] = gray;
        rgb[1] = gray;
        rgb[2] = gray;
        return;
    }
    const unsigned cube = (unsigned)index - TB_SCREEN_CUBE_FIRST;
    rgb[0] = tb_screen_levels[cube / 36u];
    rgb[1] = tb_screen_levels[(cube / 6u) % 6u];
    rgb[2] = tb_screen_levels[cube % 6u];
}

static uint8_t tb_screen_nearest_16(const uint8_t rgb[3])
{
    uint8_t best = 0;
    uint32_t best_distance = UINT32_MAX;
    for (uint8_t index = 0; index < 16u; index++)
    {
        const uint32_t distance = tb_screen_distance(rgb, tb_screen_palette[index]);
        if (distance < best_distance)
        {
            best = index;
            best_distance = distance;
        }
    }
    return best;
}

/* The level of the cube nearest a channel's value. */
static unsigned tb_screen_nearest_level(uint8_t value)
{
    unsigned best = 0;
    for (unsigned level = 1; level < 6u; level++)
    {
        const int to_best = (int)value - (int)tb_screen_levels[best];
        const int to_level = (int)value - (int)tb_screen_levels[level];
        if (to_level * to_level < to_best * to_best)
        {
            best = level;
        }
    }
    return best;
}

/* The nearest of the 240 colors past the 16: of the cube, or of the grays. */
static uint8_t tb_screen_nearest_256(const uint8_t rgb[3])
{
    const unsigned red = tb_screen_nearest_level(rgb[0]);
    const unsigned green = tb_screen_nearest_level(rgb[1]);
    const unsigned blue = tb_screen_nearest_level(rgb[2]);
    const uint8_t cube = (uint8_t)(TB_SCREEN_CUBE_FIRST + 36u * red + 6u * green + blue);
    const unsigned average = ((unsigned)rgb[0] + rgb[1] + rgb[2]) / 3u;
    unsigned step = average > 8u ? (average - 8u + 5u) / 10u : 0u;
    step = step > 23u ? 23u : step;
    const uint8_t gray = (uint8_t)(TB_SCREEN_GRAY_FIRST + step);
    uint8_t cube_rgb[3] = {0};
    uint8_t gray_rgb[3] = {0};
    tb_screen_index_rgb(cube, cube_rgb);
    tb_screen_index_rgb(gray, gray_rgb);
    return tb_screen_distance(rgb, gray_rgb) < tb_screen_distance(rgb, cube_rgb) ? gray : cube;
}

/* The SGR parameters of a color, after a ';', as the screen's colors allow. */
static void tb_screen_put_color(tb_array *output, tb_screen_colors colors,
                                const tb_screen_color *color, bool foreground)
{
    char text[32] = {0};
    size_t length = 0;
    const unsigned base = foreground ? 30u : 40u;
    uint8_t rgb[3] = {color->red, color->green, color->blue};
    uint8_t index = color->index;

    if (color->kind == TB_SCREEN_COLOR_DEFAULT || colors == TB_SCREEN_COLORS_NONE)
    {
        return;
    }
    if (color->kind == TB_SCREEN_COLOR_RGB && colors == TB_SCREEN_COLORS_TRUECOLOR)
    {
        length =
            tb_fmt_buffer(text, sizeof(text), ";%u;2;%u;%u;%u", base + 8u, rgb[0], rgb[1], rgb[2]);
        tb_array_append(output, text, length);
        return;
    }
    if (color->kind == TB_SCREEN_COLOR_RGB)
    {
        index = tb_screen_nearest_256(rgb);
    }
    if (colors == TB_SCREEN_COLORS_16 && index >= 16u)
    {
        tb_screen_index_rgb(index, rgb);
        index = tb_screen_nearest_16(rgb);
    }
    if (index < 8u)
    {
        length = tb_fmt_buffer(text, sizeof(text), ";%u", base + index);
    }
    else if (index < 16u)
    {
        length = tb_fmt_buffer(text, sizeof(text), ";%u", base + 60u + index - 8u);
    }
    else
    {
        length = tb_fmt_buffer(text, sizeof(text), ";%u;5;%u", base + 8u, index);
    }
    tb_array_append(output, text, length);
}

/* The SGR sequence of a style, from the default: `ESC [ 0 ; ... m`. */
static void tb_screen_put_style(tb_array *output, tb_screen_colors colors,
                                const tb_screen_style *style)
{
    static const struct
    {
        uint8_t attribute;
        const char *parameter;
    } attributes[] = {
        {TB_SCREEN_BOLD, ";1"},      {TB_SCREEN_DIM, ";2"},     {TB_SCREEN_ITALIC, ";3"},
        {TB_SCREEN_UNDERLINE, ";4"}, {TB_SCREEN_REVERSE, ";7"}, {TB_SCREEN_STRIKETHROUGH, ";9"},
    };
    tb_array_append(output, "\x1b[0", 3);
    for (size_t index = 0; index < sizeof(attributes) / sizeof(attributes[0]); index++)
    {
        if ((style->attributes & attributes[index].attribute) != 0)
        {
            tb_array_append(output, attributes[index].parameter, 2);
        }
    }
    tb_screen_put_color(output, colors, &style->foreground, true);
    tb_screen_put_color(output, colors, &style->background, false);
    TB_ARRAY_PUSH(output, char, 'm');
}

static bool tb_screen_same_color(const tb_screen_color *left, const tb_screen_color *right)
{
    if (left->kind != right->kind)
    {
        return false;
    }
    if (left->kind == TB_SCREEN_COLOR_INDEXED)
    {
        return left->index == right->index;
    }
    if (left->kind == TB_SCREEN_COLOR_RGB)
    {
        return left->red == right->red && left->green == right->green && left->blue == right->blue;
    }
    return true;
}

static bool tb_screen_same_style(const tb_screen_style *left, const tb_screen_style *right)
{
    return left->attributes == right->attributes &&
           tb_screen_same_color(&left->foreground, &right->foreground) &&
           tb_screen_same_color(&left->background, &right->background);
}

tb_screen_colors tb_screen_colors_from(const char *no_color, const char *colorterm,
                                       const char *term, const char *wt_session)
{
    if (no_color != NULL && no_color[0] != '\0')
    {
        return TB_SCREEN_COLORS_NONE;
    }
    if (colorterm != NULL &&
        (tb_str_equal(colorterm, "truecolor") || tb_str_equal(colorterm, "24bit")))
    {
        return TB_SCREEN_COLORS_TRUECOLOR;
    }
    if (wt_session != NULL || term == NULL || term[0] == '\0')
    {
        return TB_SCREEN_COLORS_TRUECOLOR;
    }
    if (tb_str_find(term, 0, TB_STR_END, "256") != TB_STR_NOT_FOUND)
    {
        return TB_SCREEN_COLORS_256;
    }
    return TB_SCREEN_COLORS_16;
}

tb_screen_colors tb_screen_colors_from_environment(void)
{
    return tb_screen_colors_from(getenv("NO_COLOR"), getenv("COLORTERM"), getenv("TERM"),
                                 getenv("WT_SESSION"));
}

/* ---------------------------------------------------------------------------
 * Cells.
 * ------------------------------------------------------------------------- */

static tb_screen_slot tb_screen_blank(const tb_screen_style *style)
{
    tb_screen_slot cell = {0};
    cell.bytes[0] = ' ';
    cell.width = 1;
    cell.style = *style;
    return cell;
}

static void tb_screen_blank_all(tb_screen_slot *cells, size_t count)
{
    const tb_screen_style style = TB_SCREEN_STYLE_INIT;
    for (size_t index = 0; index < count; index++)
    {
        cells[index] = tb_screen_blank(&style);
    }
}

static bool tb_screen_same_cell(const tb_screen_slot *left, const tb_screen_slot *right)
{
    return left->width == right->width && tb_str_equal(left->bytes, right->bytes) &&
           tb_screen_same_style(&left->style, &right->style);
}

/* Before a drawn cell is replaced, the wide grapheme it is half of, if any,
 * becomes a space in its other half. */
static void tb_screen_unpair(tb_screen *screen, size_t index, uint32_t column)
{
    tb_screen_slot *cell = &screen->drawn[index];
    if (cell->width == 0 && column > 0)
    {
        screen->drawn[index - 1u] = tb_screen_blank(&screen->drawn[index - 1u].style);
    }
    else if (cell->width == 2 && column + 1u < screen->size.columns)
    {
        screen->drawn[index + 1u] = tb_screen_blank(&screen->drawn[index + 1u].style);
    }
}

/* Draw a grapheme of `width` cells at a cell of the screen; the caller has
 * checked that it fits. */
static void tb_screen_set(tb_screen *screen, uint32_t column, uint32_t row, const char *bytes,
                          size_t length, uint8_t width, const tb_screen_style *style)
{
    const size_t index = (size_t)row * screen->size.columns + column;
    TB_ASSERT(length < TB_SCREEN_CELL_BYTES && width >= 1 && width <= 2);
    TB_ASSERT(column + width <= screen->size.columns && row < screen->size.rows);
    tb_screen_unpair(screen, index, column);
    if (width == 2)
    {
        tb_screen_unpair(screen, index + 1u, column + 1u);
    }
    tb_screen_slot cell = {0};
    memcpy(cell.bytes, bytes, length);
    cell.width = width;
    cell.style = *style;
    screen->drawn[index] = cell;
    if (width == 2)
    {
        tb_screen_slot second = {0};
        second.style = *style;
        screen->drawn[index + 1u] = second;
    }
}

/* ---------------------------------------------------------------------------
 * The screen.
 * ------------------------------------------------------------------------- */

static void tb_screen_allocate(tb_screen *screen, const tb_terminal_size *size)
{
    TB_ASSERT(size->columns > 0 && size->rows > 0);
    screen->size = *size;
    screen->count = (size_t)size->columns * size->rows;
    screen->shown = TB_ALLOCATOR_NEW_ARRAY(&screen->allocator, tb_screen_slot, screen->count);
    screen->drawn = TB_ALLOCATOR_NEW_ARRAY(&screen->allocator, tb_screen_slot, screen->count);
    tb_screen_blank_all(screen->shown, screen->count);
    tb_screen_blank_all(screen->drawn, screen->count);
    screen->redraw = true;
}

static void tb_screen_release_cells(tb_screen *screen)
{
    TB_ALLOCATOR_DELETE_ARRAY(&screen->allocator, tb_screen_slot, screen->shown, screen->count);
    TB_ALLOCATOR_DELETE_ARRAY(&screen->allocator, tb_screen_slot, screen->drawn, screen->count);
    screen->shown = NULL;
    screen->drawn = NULL;
}

tb_terminal_result tb_screen_open(tb_terminal *terminal, const tb_screen_options *options,
                                  tb_screen **screen, tb_terminal_error *error)
{
    const tb_screen_options defaults = {0};
    const tb_screen_options *chosen = options != NULL ? options : &defaults;
    const tb_allocator allocator = tb_allocator_resolve(chosen->allocator);
    tb_terminal_size size = {0};

    TB_ASSERT(terminal != NULL && screen != NULL);
    *screen = NULL;
    const char *start =
        chosen->main_screen ? TB_SCREEN_CURSOR_OFF : TB_SCREEN_ALTERNATE_ON TB_SCREEN_CURSOR_OFF;
    const tb_terminal_result result =
        tb_terminal_write(terminal, start, tb_str_length(start), error);
    if (result != TB_TERMINAL_OK)
    {
        return result;
    }
    tb_screen *made = TB_ALLOCATOR_NEW(&allocator, tb_screen);
    made->allocator = allocator;
    made->terminal = terminal;
    made->colors = chosen->colors != TB_SCREEN_COLORS_AUTOMATIC
                       ? chosen->colors
                       : tb_screen_colors_from_environment();
    made->main_screen = chosen->main_screen;
    made->output = TB_ARRAY_CREATE(&made->allocator, char);
    tb_terminal_size_of(terminal, &size);
    tb_screen_allocate(made, &size);
    *screen = made;
    return TB_TERMINAL_OK;
}

void tb_screen_close(tb_screen *screen)
{
    if (screen == NULL)
    {
        return;
    }
    const char *end = screen->main_screen
                          ? TB_SCREEN_RESET TB_SCREEN_CURSOR_ON
                          : TB_SCREEN_RESET TB_SCREEN_CURSOR_ON TB_SCREEN_ALTERNATE_OFF;
    /* Closing goes on whether or not the terminal takes the bytes. */
    (void)tb_terminal_write(screen->terminal, end, tb_str_length(end), NULL);
    tb_screen_release_cells(screen);
    tb_array_destroy(screen->output);
    const tb_allocator allocator = screen->allocator;
    TB_ALLOCATOR_DELETE(&allocator, tb_screen, screen);
}

void tb_screen_size_of(const tb_screen *screen, tb_terminal_size *size)
{
    TB_ASSERT(screen != NULL && size != NULL);
    *size = screen->size;
}

tb_screen_colors tb_screen_colors_of(const tb_screen *screen)
{
    TB_ASSERT(screen != NULL);
    return screen->colors;
}

void tb_screen_resize(tb_screen *screen, const tb_terminal_size *size)
{
    TB_ASSERT(screen != NULL && size != NULL);
    tb_screen_release_cells(screen);
    tb_screen_allocate(screen, size);
}

void tb_screen_invalidate(tb_screen *screen)
{
    TB_ASSERT(screen != NULL);
    screen->redraw = true;
}

/* ---------------------------------------------------------------------------
 * Windows and drawing.
 * ------------------------------------------------------------------------- */

tb_screen_window tb_screen_window_of(tb_screen *screen)
{
    TB_ASSERT(screen != NULL);
    const tb_screen_window window = {screen, 0, 0, screen->size.columns, screen->size.rows};
    return window;
}

tb_screen_window tb_screen_window_sub(const tb_screen_window *parent, uint32_t column, uint32_t row,
                                      uint32_t columns, uint32_t rows)
{
    tb_screen_window window = {0};
    TB_ASSERT(parent != NULL);
    window.screen = parent->screen;
    if (column >= parent->columns || row >= parent->rows)
    {
        window.column = parent->column;
        window.row = parent->row;
        return window;
    }
    window.column = parent->column + column;
    window.row = parent->row + row;
    window.columns = columns < parent->columns - column ? columns : parent->columns - column;
    window.rows = rows < parent->rows - row ? rows : parent->rows - row;
    return window;
}

/* The cells of a window's row that are on the screen; 0 for a row that is
 * not. */
static uint32_t tb_screen_room(const tb_screen_window *window, uint32_t row)
{
    const tb_screen *screen = window->screen;
    if (row >= window->rows || window->row + row >= screen->size.rows ||
        window->column >= screen->size.columns)
    {
        return 0;
    }
    const uint32_t on_screen = screen->size.columns - window->column;
    return window->columns < on_screen ? window->columns : on_screen;
}

void tb_screen_fill(const tb_screen_window *window, const tb_screen_style *style)
{
    const tb_screen_style plain = TB_SCREEN_STYLE_INIT;
    TB_ASSERT(window != NULL && window->screen != NULL);
    for (uint32_t row = 0; row < window->rows; row++)
    {
        const uint32_t room = tb_screen_room(window, row);
        for (uint32_t column = 0; column < room; column++)
        {
            tb_screen_set(window->screen, window->column + column, window->row + row, " ", 1, 1,
                          style != NULL ? style : &plain);
        }
    }
}

uint32_t tb_screen_put_text(const tb_screen_window *window, uint32_t column, uint32_t row,
                            const tb_screen_style *style, const char *text, size_t length)
{
    static const char replacement[] = "\xEF\xBF\xBD";
    const tb_screen_style plain = TB_SCREEN_STYLE_INIT;
    const tb_screen_style *chosen = style != NULL ? style : &plain;
    size_t offset = 0;
    uint32_t at = column;

    TB_ASSERT(window != NULL && window->screen != NULL);
    TB_ASSERT(text != NULL || length == 0);
    const uint32_t room = tb_screen_room(window, row);
    while (offset < length && at < room)
    {
        size_t next = 0;
        const unsigned cells = tb_cells_next_grapheme(text, length, offset, &next);
        const char *bytes = text + offset;
        size_t size = next - offset;
        uint32_t scalar = 0;
        size_t first = 0;
        offset = next;
        if (cells == 0)
        {
            continue;
        }
        if (at + cells > room)
        {
            /* A wide grapheme that would cross the edge. */
            tb_screen_set(window->screen, window->column + at, window->row + row, " ", 1, 1,
                          chosen);
            at++;
            break;
        }
        if (!tb_utf8_decode(bytes, size, 0, &scalar, &first))
        {
            bytes = replacement;
            size = sizeof(replacement) - 1u;
        }
        else if (size >= TB_SCREEN_CELL_BYTES)
        {
            size = first;
        }
        tb_screen_set(window->screen, window->column + at, window->row + row, bytes, size,
                      (uint8_t)cells, chosen);
        at += cells;
    }
    return at > column ? at - column : 0;
}

void tb_screen_show_cursor(const tb_screen_window *window, uint32_t column, uint32_t row)
{
    TB_ASSERT(window != NULL && window->screen != NULL);
    tb_screen *screen = window->screen;
    const bool inside = column < window->columns && row < window->rows &&
                        window->column + column < screen->size.columns &&
                        window->row + row < screen->size.rows;
    screen->cursor_wanted = inside;
    screen->cursor_column = window->column + column;
    screen->cursor_row = window->row + row;
}

void tb_screen_hide_cursor(tb_screen *screen)
{
    TB_ASSERT(screen != NULL);
    screen->cursor_wanted = false;
}

void tb_screen_cell(const tb_screen *screen, uint32_t column, uint32_t row, char *text,
                    tb_screen_style *style)
{
    TB_ASSERT(screen != NULL && column < screen->size.columns && row < screen->size.rows);
    const tb_screen_slot *cell = &screen->drawn[(size_t)row * screen->size.columns + column];
    if (text != NULL)
    {
        memcpy(text, cell->bytes, TB_SCREEN_CELL_BYTES);
    }
    if (style != NULL)
    {
        *style = cell->style;
    }
}

/* ---------------------------------------------------------------------------
 * Flushing.
 * ------------------------------------------------------------------------- */

static void tb_screen_put(tb_screen *screen, const char *text)
{
    tb_array_append(screen->output, text, tb_str_length(text));
}

/* Move the terminal's cursor to a cell, the shortest way this knows. */
static void tb_screen_move(tb_screen *screen, uint32_t column, uint32_t row)
{
    char text[32] = {0};
    size_t length = 0;
    const bool known = screen->position_known;

    if (known && screen->row == row && screen->column == column)
    {
        return;
    }
    if (known && screen->row == row && column == 0)
    {
        length = tb_fmt_buffer(text, sizeof(text), "\r");
    }
    else if (known && screen->row == row && column > screen->column)
    {
        const uint32_t steps = column - screen->column;
        length = steps == 1 ? tb_fmt_buffer(text, sizeof(text), "\x1b[C")
                            : tb_fmt_buffer(text, sizeof(text), "\x1b[%uC", steps);
    }
    else if (known && screen->row == row)
    {
        const uint32_t steps = screen->column - column;
        length = steps == 1 ? tb_fmt_buffer(text, sizeof(text), "\x1b[D")
                            : tb_fmt_buffer(text, sizeof(text), "\x1b[%uD", steps);
    }
    else if (known && row == screen->row + 1u && column == 0)
    {
        length = tb_fmt_buffer(text, sizeof(text), "\r\n");
    }
    else if (row == 0 && column == 0)
    {
        length = tb_fmt_buffer(text, sizeof(text), "\x1b[H");
    }
    else
    {
        length = tb_fmt_buffer(text, sizeof(text), "\x1b[%u;%uH", row + 1u, column + 1u);
    }
    tb_array_append(screen->output, text, length);
    screen->position_known = true;
    screen->column = column;
    screen->row = row;
}

tb_terminal_result tb_screen_flush(tb_screen *screen, tb_terminal_error *error)
{
    const tb_screen_style plain = TB_SCREEN_STYLE_INIT;
    tb_screen_style current = TB_SCREEN_STYLE_INIT;

    TB_ASSERT(screen != NULL);
    tb_array_clear(screen->output);
    if (screen->redraw)
    {
        tb_screen_put(screen, TB_SCREEN_CLEAR);
        tb_screen_blank_all(screen->shown, screen->count);
        screen->position_known = true;
        screen->column = 0;
        screen->row = 0;
        screen->redraw = false;
    }
    const uint32_t columns = screen->size.columns;
    for (uint32_t row = 0; row < screen->size.rows; row++)
    {
        for (uint32_t column = 0; column < columns; column++)
        {
            const size_t index = (size_t)row * columns + column;
            const tb_screen_slot *drawn = &screen->drawn[index];
            if (drawn->width == 0 || tb_screen_same_cell(drawn, &screen->shown[index]))
            {
                continue;
            }
            tb_screen_move(screen, column, row);
            if (!tb_screen_same_style(&drawn->style, &current))
            {
                tb_screen_put_style(screen->output, screen->colors, &drawn->style);
                current = drawn->style;
            }
            tb_screen_put(screen, drawn->bytes);
            screen->shown[index] = *drawn;
            if (drawn->width == 2)
            {
                screen->shown[index + 1u] = screen->drawn[index + 1u];
            }
            screen->column += drawn->width;
            /* After the last column, terminals differ on where the cursor is. */
            screen->position_known = screen->column < columns;
        }
    }
    if (!tb_screen_same_style(&current, &plain))
    {
        tb_screen_put(screen, TB_SCREEN_RESET);
    }
    if (screen->cursor_wanted)
    {
        tb_screen_move(screen, screen->cursor_column, screen->cursor_row);
    }
    if (screen->cursor_wanted != screen->cursor_shown)
    {
        tb_screen_put(screen, screen->cursor_wanted ? TB_SCREEN_CURSOR_ON : TB_SCREEN_CURSOR_OFF);
        screen->cursor_shown = screen->cursor_wanted;
    }
    const size_t length = tb_array_length(screen->output);
    if (length == 0)
    {
        if (error != NULL)
        {
            *error = (tb_terminal_error)TB_TERMINAL_ERROR_INIT;
        }
        return TB_TERMINAL_OK;
    }
    return tb_terminal_write(screen->terminal, TB_ARRAY_DATA(screen->output, char), length, error);
}
