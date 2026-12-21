/* VT sequences of badger/vt.h, and the SGR sequence of a style that the
 * screen of badger/screen.h writes too: colors brought down to the nearest
 * a terminal shows, as xterm's palette has them. */
#include "badger/vt.h"

#include "badger/assert.h"
#include "badger/fmt.h"

#include "vt_internal.h"

#include <stdint.h>
#include <string.h>

/* The first indexed colors past the 16, and past the 6 by 6 by 6 cube: the
 * 24 grays. */
#define TB_VT_CUBE_FIRST 16u
#define TB_VT_GRAY_FIRST 232u

/* ---------------------------------------------------------------------------
 * Colors.
 * ------------------------------------------------------------------------- */

/* xterm's default palette of the 16 colors. */
static const uint8_t tb_vt_palette[16][3] = {
    {0, 0, 0},     {205, 0, 0},     {0, 205, 0},     {205, 205, 0},   {0, 0, 238}, {205, 0, 205},
    {0, 205, 205}, {229, 229, 229}, {127, 127, 127}, {255, 0, 0},     {0, 255, 0}, {255, 255, 0},
    {92, 92, 255}, {255, 0, 255},   {0, 255, 255},   {255, 255, 255},
};

/* The levels of each channel of the 6 by 6 by 6 cube. */
static const uint8_t tb_vt_levels[6] = {0, 95, 135, 175, 215, 255};

static uint32_t tb_vt_distance(const uint8_t left[3], const uint8_t right[3])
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
static void tb_vt_index_rgb(uint8_t index, uint8_t rgb[3])
{
    if (index < TB_VT_CUBE_FIRST)
    {
        memcpy(rgb, tb_vt_palette[index], 3);
        return;
    }
    if (index >= TB_VT_GRAY_FIRST)
    {
        const uint8_t gray = (uint8_t)(8u + 10u * (unsigned)(index - TB_VT_GRAY_FIRST));
        rgb[0] = gray;
        rgb[1] = gray;
        rgb[2] = gray;
        return;
    }
    const unsigned cube = (unsigned)index - TB_VT_CUBE_FIRST;
    rgb[0] = tb_vt_levels[cube / 36u];
    rgb[1] = tb_vt_levels[(cube / 6u) % 6u];
    rgb[2] = tb_vt_levels[cube % 6u];
}

static uint8_t tb_vt_nearest_16(const uint8_t rgb[3])
{
    uint8_t best = 0;
    uint32_t best_distance = UINT32_MAX;
    for (uint8_t index = 0; index < 16u; index++)
    {
        const uint32_t distance = tb_vt_distance(rgb, tb_vt_palette[index]);
        if (distance < best_distance)
        {
            best = index;
            best_distance = distance;
        }
    }
    return best;
}

/* The level of the cube nearest a channel's value. */
static unsigned tb_vt_nearest_level(uint8_t value)
{
    unsigned best = 0;
    for (unsigned level = 1; level < 6u; level++)
    {
        const int to_best = (int)value - (int)tb_vt_levels[best];
        const int to_level = (int)value - (int)tb_vt_levels[level];
        if (to_level * to_level < to_best * to_best)
        {
            best = level;
        }
    }
    return best;
}

/* The nearest of the 240 colors past the 16: of the cube, or of the grays. */
static uint8_t tb_vt_nearest_256(const uint8_t rgb[3])
{
    const unsigned red = tb_vt_nearest_level(rgb[0]);
    const unsigned green = tb_vt_nearest_level(rgb[1]);
    const unsigned blue = tb_vt_nearest_level(rgb[2]);
    const uint8_t cube = (uint8_t)(TB_VT_CUBE_FIRST + 36u * red + 6u * green + blue);
    const unsigned average = ((unsigned)rgb[0] + rgb[1] + rgb[2]) / 3u;
    unsigned step = average > 8u ? (average - 8u + 5u) / 10u : 0u;
    step = step > 23u ? 23u : step;
    const uint8_t gray = (uint8_t)(TB_VT_GRAY_FIRST + step);
    uint8_t cube_rgb[3] = {0};
    uint8_t gray_rgb[3] = {0};
    tb_vt_index_rgb(cube, cube_rgb);
    tb_vt_index_rgb(gray, gray_rgb);
    return tb_vt_distance(rgb, gray_rgb) < tb_vt_distance(rgb, cube_rgb) ? gray : cube;
}

/* A sequence being written into a fixed buffer. */
typedef struct tb_vt_writer
{
    char *bytes;
    size_t length;
} tb_vt_writer;

static void tb_vt_write(tb_vt_writer *writer, const char *bytes, size_t length)
{
    TB_ASSERT(writer->length + length <= TB_VT_STYLE_CAPACITY);
    memcpy(writer->bytes + writer->length, bytes, length);
    writer->length += length;
}

/* The SGR parameters of a color, after a ';', as the colors allow. */
static void tb_vt_put_color(tb_vt_writer *writer, tb_screen_colors colors,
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
        tb_vt_write(writer, text, length);
        return;
    }
    if (color->kind == TB_SCREEN_COLOR_RGB)
    {
        index = tb_vt_nearest_256(rgb);
    }
    if (colors == TB_SCREEN_COLORS_16 && index >= 16u)
    {
        tb_vt_index_rgb(index, rgb);
        index = tb_vt_nearest_16(rgb);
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
    tb_vt_write(writer, text, length);
}

size_t tb_vt_style_sequence(const tb_screen_style *style, tb_screen_colors colors,
                            char sequence[TB_VT_STYLE_CAPACITY])
{
    static const struct
    {
        uint8_t attribute;
        const char *parameter;
    } attributes[] = {
        {TB_SCREEN_BOLD, ";1"},      {TB_SCREEN_DIM, ";2"},     {TB_SCREEN_ITALIC, ";3"},
        {TB_SCREEN_UNDERLINE, ";4"}, {TB_SCREEN_REVERSE, ";7"}, {TB_SCREEN_STRIKETHROUGH, ";9"},
    };
    tb_vt_writer writer = {sequence, 0};

    TB_ASSERT(style != NULL && sequence != NULL);
    if (colors == TB_SCREEN_COLORS_AUTOMATIC)
    {
        colors = tb_screen_colors_from_environment();
    }
    tb_vt_write(&writer, "\x1b[0", 3);
    for (size_t index = 0; index < sizeof(attributes) / sizeof(attributes[0]); index++)
    {
        if ((style->attributes & attributes[index].attribute) != 0)
        {
            tb_vt_write(&writer, attributes[index].parameter, 2);
        }
    }
    tb_vt_put_color(&writer, colors, &style->foreground, true);
    tb_vt_put_color(&writer, colors, &style->background, false);
    tb_vt_write(&writer, "m", 1);
    return writer.length;
}

/* ---------------------------------------------------------------------------
 * Sequences.
 * ------------------------------------------------------------------------- */

/* `CSI n <final>`, for a count of at least 1. */
static void tb_vt_counted(tb_text_builder *output, size_t count, char final)
{
    TB_ASSERT(output != NULL);
    if (count == 0)
    {
        return;
    }
    (void)tb_text_builder_append_format(output, "\x1b[%zu%c", count, final);
}

void tb_vt_cursor_to(tb_text_builder *output, size_t row, size_t column)
{
    TB_ASSERT(output != NULL);
    (void)tb_text_builder_append_format(output, "\x1b[%zu;%zuH", row + 1u, column + 1u);
}

void tb_vt_cursor_up(tb_text_builder *output, size_t rows)
{
    tb_vt_counted(output, rows, 'A');
}

void tb_vt_cursor_down(tb_text_builder *output, size_t rows)
{
    tb_vt_counted(output, rows, 'B');
}

void tb_vt_cursor_forward(tb_text_builder *output, size_t columns)
{
    tb_vt_counted(output, columns, 'C');
}

void tb_vt_cursor_back(tb_text_builder *output, size_t columns)
{
    tb_vt_counted(output, columns, 'D');
}

void tb_vt_cursor_column(tb_text_builder *output, size_t column)
{
    TB_ASSERT(output != NULL);
    if (column == 0)
    {
        tb_text_builder_append_byte(output, '\r');
        return;
    }
    tb_vt_counted(output, column + 1u, 'G');
}

void tb_vt_show_cursor(tb_text_builder *output, bool visible)
{
    TB_ASSERT(output != NULL);
    tb_text_builder_append(output, visible ? TB_TEXT("\x1b[?25h") : TB_TEXT("\x1b[?25l"));
}

static void tb_vt_erase_part(tb_text_builder *output, tb_vt_erase part, char final)
{
    TB_ASSERT(output != NULL);
    switch (part)
    {
    case TB_VT_ERASE_TO_END:
        (void)tb_text_builder_append_format(output, "\x1b[%c", final);
        return;
    case TB_VT_ERASE_TO_START:
        (void)tb_text_builder_append_format(output, "\x1b[1%c", final);
        return;
    case TB_VT_ERASE_ALL:
        (void)tb_text_builder_append_format(output, "\x1b[2%c", final);
        return;
    }
    TB_ASSERT_MSG(false, "an erase takes a part of tb_vt_erase");
}

void tb_vt_erase_line(tb_text_builder *output, tb_vt_erase part)
{
    tb_vt_erase_part(output, part, 'K');
}

void tb_vt_erase_screen(tb_text_builder *output, tb_vt_erase part)
{
    tb_vt_erase_part(output, part, 'J');
}

void tb_vt_style(tb_text_builder *output, const tb_screen_style *style, tb_screen_colors colors)
{
    char sequence[TB_VT_STYLE_CAPACITY] = {0};
    TB_ASSERT(output != NULL && style != NULL);
    const size_t length = tb_vt_style_sequence(style, colors, sequence);
    tb_text_builder_append(output, tb_text_make(sequence, length));
}

void tb_vt_reset_style(tb_text_builder *output)
{
    TB_ASSERT(output != NULL);
    tb_text_builder_append(output, TB_TEXT("\x1b[0m"));
}
