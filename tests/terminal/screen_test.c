/* badger/screen.h on a virtual terminal: what each flush writes, compared
 * byte for byte, for text, cursor motion, styles in each color depth, wide
 * characters, windows and resizes. */
#include "badger/fmt.h"
#include "badger/screen.h"
#include "badger/str.h"

#include "badger/test.h"

#include <string.h>

typedef struct fixture
{
    tb_terminal *terminal;
    tb_screen *screen;
    tb_screen_window whole;
} fixture;

static fixture open_fixture(uint32_t columns, uint32_t rows, tb_screen_colors colors)
{
    fixture made = {0};
    const tb_terminal_virtual_options options = {TB_TERMINAL_OPTIONS_INIT, columns, rows};
    tb_screen_options screen_options = {0};
    screen_options.colors = colors;
    tb_terminal_open_virtual(&options, &made.terminal);
    (void)tb_screen_open(made.terminal, &screen_options, &made.screen, NULL);
    made.whole = tb_screen_window_of(made.screen);
    return made;
}

static void close_fixture(fixture *made)
{
    tb_screen_close(made->screen);
    tb_terminal_close(made->terminal);
}

/* Flush, and whether exactly `expected` was written. */
static bool flushed(fixture *made, const char *expected)
{
    size_t length = 0;
    tb_terminal_clear_output(made->terminal);
    if (tb_screen_flush(made->screen, NULL) != TB_TERMINAL_OK)
    {
        return false;
    }
    const char *output = tb_terminal_output(made->terminal, &length);
    const size_t wanted = tb_str_length(expected);
    const bool same = length == wanted && (length == 0 || memcmp(output, expected, length) == 0);
    if (!same)
    {
        TB_TEST_FAIL("flushed %zu bytes: %.*s", length, (int)length, output != NULL ? output : "");
    }
    return same;
}

static void put(fixture *made, uint32_t column, uint32_t row, const char *text)
{
    (void)tb_screen_put_text(&made->whole, column, row, NULL, text, tb_str_length(text));
}

/* Opening goes to the alternate screen and hides the cursor; the first flush
 * clears the screen and writes what was drawn; closing gives all back. */
TB_TEST(terminal_screen, opening_flushing_and_closing)
{
    const tb_terminal_virtual_options options = {TB_TERMINAL_OPTIONS_INIT, 10, 3};
    tb_terminal *terminal = NULL;
    tb_screen *screen = NULL;
    size_t length = 0;
    tb_terminal_open_virtual(&options, &terminal);
    TB_TEST_REQUIRE_INT(tb_screen_open(terminal, NULL, &screen, NULL), ==, TB_TERMINAL_OK);
    const char *output = tb_terminal_output(terminal, &length);
    TB_TEST_REQUIRE_UINT(length, ==, 14);
    TB_TEST_EXPECT_BYTES(output, "\x1b[?1049h\x1b[?25l", 14);
    tb_terminal_clear_output(terminal);
    tb_screen_close(screen);
    output = tb_terminal_output(terminal, &length);
    TB_TEST_REQUIRE_UINT(length, ==, 18);
    TB_TEST_EXPECT_BYTES(output, "\x1b[0m\x1b[?25h\x1b[?1049l", 18);
    tb_screen_close(NULL);

    /* The main screen is drawn on in place. */
    const tb_screen_options main_screen = {NULL, TB_SCREEN_COLORS_16, true};
    tb_terminal_clear_output(terminal);
    TB_TEST_REQUIRE_INT(tb_screen_open(terminal, &main_screen, &screen, NULL), ==, TB_TERMINAL_OK);
    output = tb_terminal_output(terminal, &length);
    TB_TEST_EXPECT_UINT(length, ==, 6);
    TB_TEST_EXPECT_INT(tb_screen_colors_of(screen), ==, TB_SCREEN_COLORS_16);
    tb_terminal_clear_output(terminal);
    tb_screen_close(screen);
    output = tb_terminal_output(terminal, &length);
    TB_TEST_REQUIRE_UINT(length, ==, 10);
    TB_TEST_EXPECT_BYTES(output, "\x1b[0m\x1b[?25h", 10);
    tb_terminal_close(terminal);
}

/* Only the cells that changed are written, the cursor moved to each the
 * shortest way: a carriage return, forward, a line feed, or to the cell. */
TB_TEST(terminal_screen, only_what_changed_is_written)
{
    fixture made = open_fixture(10, 3, TB_SCREEN_COLORS_16);
    put(&made, 0, 0, "hi");
    TB_TEST_EXPECT(flushed(&made, "\x1b[0m\x1b[H\x1b[2Jhi"));
    TB_TEST_EXPECT(flushed(&made, ""));
    put(&made, 1, 0, "o");
    TB_TEST_EXPECT(flushed(&made, "\x1b[Do"));
    put(&made, 0, 0, "A");
    put(&made, 2, 0, "B");
    put(&made, 7, 0, "C");
    put(&made, 0, 1, "D");
    put(&made, 4, 2, "E");
    put(&made, 9, 2, "F");
    tb_screen_show_cursor(&made.whole, 0, 0);
    TB_TEST_EXPECT(flushed(&made, "\rA\x1b[CB\x1b[4CC\r\nD\x1b[3;5HE\x1b[4CF\x1b[H\x1b[?25h"));
    /* The cursor goes back, and is hidden. */
    put(&made, 6, 1, "G");
    tb_screen_show_cursor(&made.whole, 3, 1);
    TB_TEST_EXPECT(flushed(&made, "\x1b[2;7HG\x1b[4D"));
    tb_screen_show_cursor(&made.whole, 2, 1);
    TB_TEST_EXPECT(flushed(&made, "\x1b[D"));
    tb_screen_hide_cursor(made.screen);
    TB_TEST_EXPECT(flushed(&made, "\x1b[?25l"));
    /* A cell outside the window hides the cursor too. */
    tb_screen_show_cursor(&made.whole, 10, 0);
    TB_TEST_EXPECT(flushed(&made, ""));
    close_fixture(&made);
}

/* A style is written as one SGR sequence from the default, and the default
 * is back at the end of the flush. */
TB_TEST(terminal_screen, styles_and_attributes)
{
    fixture made = open_fixture(20, 1, TB_SCREEN_COLORS_16);
    tb_screen_style style = TB_SCREEN_STYLE_INIT;
    style.attributes = TB_SCREEN_BOLD;
    style.foreground = TB_SCREEN_INDEXED(1);
    style.background = TB_SCREEN_INDEXED(12);
    (void)tb_screen_put_text(&made.whole, 0, 0, &style, "ab", 2);
    put(&made, 2, 0, "c");
    style.attributes = TB_SCREEN_DIM | TB_SCREEN_ITALIC | TB_SCREEN_UNDERLINE | TB_SCREEN_REVERSE |
                       TB_SCREEN_STRIKETHROUGH;
    style.foreground = TB_LITERAL(tb_screen_color){0};
    style.background = TB_LITERAL(tb_screen_color){0};
    (void)tb_screen_put_text(&made.whole, 3, 0, &style, "d", 1);
    TB_TEST_EXPECT(flushed(&made, "\x1b[0m\x1b[H\x1b[2J\x1b[0;1;31;104mab\x1b[0mc"
                                  "\x1b[0;2;3;4;7;9md\x1b[0m"));
    close_fixture(&made);
}

static bool colored(tb_screen_colors colors, tb_screen_color foreground, tb_screen_color background,
                    const char *expected)
{
    fixture made = open_fixture(4, 1, colors);
    tb_screen_style style = TB_SCREEN_STYLE_INIT;
    style.foreground = foreground;
    style.background = background;
    (void)tb_screen_put_text(&made.whole, 0, 0, &style, "x", 1);
    char wanted[128] = {0};
    (void)tb_fmt_buffer(wanted, sizeof(wanted), "\x1b[0m\x1b[H\x1b[2J%sx\x1b[0m", expected);
    const bool same = flushed(&made, wanted);
    close_fixture(&made);
    return same;
}

/* Colors are written as the screen's depth allows: RGB as itself, as the
 * nearest of 256, or the nearest of 16; indexed colors past 16 as the
 * nearest of 16; none at all, where colors are off. */
TB_TEST(terminal_screen, colors_degrade_to_the_depth)
{
    const tb_screen_color orange = TB_SCREEN_RGB(255, 128, 0);
    const tb_screen_color gray = TB_SCREEN_RGB(128, 128, 128);
    const tb_screen_color red = TB_SCREEN_RGB(255, 0, 0);
    const tb_screen_color none = {0};
    TB_TEST_EXPECT(colored(TB_SCREEN_COLORS_TRUECOLOR, orange, gray,
                           "\x1b[0;38;2;255;128;0;48;2;128;128;128m"));
    TB_TEST_EXPECT(colored(TB_SCREEN_COLORS_256, orange, gray, "\x1b[0;38;5;208;48;5;244m"));
    TB_TEST_EXPECT(colored(TB_SCREEN_COLORS_256, TB_SCREEN_INDEXED(9), TB_SCREEN_INDEXED(100),
                           "\x1b[0;91;48;5;100m"));
    TB_TEST_EXPECT(colored(TB_SCREEN_COLORS_16, red, TB_SCREEN_INDEXED(232), "\x1b[0;91;40m"));
    TB_TEST_EXPECT(colored(TB_SCREEN_COLORS_16, TB_SCREEN_INDEXED(21), none, "\x1b[0;34m"));
    TB_TEST_EXPECT(colored(TB_SCREEN_COLORS_16, TB_SCREEN_INDEXED(255), none, "\x1b[0;37m"));
    TB_TEST_EXPECT(colored(TB_SCREEN_COLORS_NONE, red, gray, "\x1b[0m"));
}

/* A wide character takes two cells; drawing over either half leaves a
 * space in the other; one that would cross the edge is a space. */
TB_TEST(terminal_screen, wide_characters)
{
    fixture made = open_fixture(10, 1, TB_SCREEN_COLORS_16);
    char text[TB_SCREEN_CELL_BYTES] = {0};
    TB_TEST_EXPECT_UINT(tb_screen_put_text(&made.whole, 0, 0, NULL, "\xE6\x97\xA5\xE6\x9C\xAC", 6),
                        ==, 4);
    TB_TEST_EXPECT(flushed(&made, "\x1b[0m\x1b[H\x1b[2J\xE6\x97\xA5\xE6\x9C\xAC"));
    put(&made, 1, 0, "x");
    tb_screen_cell(made.screen, 0, 0, text, NULL);
    TB_TEST_EXPECT_STRING(text, ==, " ");
    put(&made, 2, 0, "y");
    tb_screen_cell(made.screen, 3, 0, text, NULL);
    TB_TEST_EXPECT_STRING(text, ==, " ");
    TB_TEST_EXPECT(flushed(&made, "\r xy "));
    /* At the edge of a window three cells wide. */
    const tb_screen_window narrow = tb_screen_window_sub(&made.whole, 5, 0, 3, 1);
    TB_TEST_EXPECT_UINT(tb_screen_put_text(&narrow, 0, 0, NULL, "ab\xE6\x97\xA5", 5), ==, 3);
    tb_screen_cell(made.screen, 7, 0, text, NULL);
    TB_TEST_EXPECT_STRING(text, ==, " ");
    TB_TEST_EXPECT_UINT(tb_screen_put_text(&narrow, 0, 0, NULL, "a\xE6\x97\xA5", 4), ==, 3);
    tb_screen_cell(made.screen, 7, 0, text, NULL);
    TB_TEST_EXPECT_STRING(text, ==, "");
    /* A wide character at the screen's last column is written, and the
     * cursor's place after it is not trusted. */
    put(&made, 8, 0, "\xE6\x9C\xAC");
    tb_screen_show_cursor(&made.whole, 0, 0);
    TB_TEST_EXPECT(flushed(&made, "\x1b[Ca\xE6\x97\xA5\xE6\x9C\xAC\x1b[H\x1b[?25h"));
    close_fixture(&made);
}

/* Graphemes keep their marks; what is not drawn is not; bytes that are not
 * UTF-8 are U+FFFD; a grapheme too long for a cell keeps its first
 * character. */
TB_TEST(terminal_screen, what_text_draws)
{
    fixture made = open_fixture(10, 1, TB_SCREEN_COLORS_16);
    char text[TB_SCREEN_CELL_BYTES] = {0};
    TB_TEST_EXPECT_UINT(tb_screen_put_text(&made.whole, 0, 0, NULL, "e\xCC\x81\x01\xCC\x81\xFF", 7),
                        ==, 2);
    tb_screen_cell(made.screen, 0, 0, text, NULL);
    TB_TEST_EXPECT_STRING(text, ==, "e\xCC\x81");
    tb_screen_cell(made.screen, 1, 0, text, NULL);
    TB_TEST_EXPECT_STRING(text, ==, "\xEF\xBF\xBD");
    /* A family of four, joined: 25 bytes. */
    static const char family[] = "\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9\xE2\x80\x8D"
                                 "\xF0\x9F\x91\xA7\xE2\x80\x8D\xF0\x9F\x91\xA6";
    TB_TEST_EXPECT_UINT(tb_screen_put_text(&made.whole, 2, 0, NULL, family, sizeof(family) - 1), ==,
                        2);
    tb_screen_cell(made.screen, 2, 0, text, NULL);
    TB_TEST_EXPECT_STRING(text, ==, "\xF0\x9F\x91\xA8");
    /* Outside the window, nothing. */
    TB_TEST_EXPECT_UINT(tb_screen_put_text(&made.whole, 0, 1, NULL, "x", 1), ==, 0);
    TB_TEST_EXPECT_UINT(tb_screen_put_text(&made.whole, 10, 0, NULL, "x", 1), ==, 0);
    close_fixture(&made);
}

/* Windows are rectangles of the screen, cut to fit their parent; drawing
 * stays inside them. */
TB_TEST(terminal_screen, windows)
{
    fixture made = open_fixture(10, 3, TB_SCREEN_COLORS_16);
    tb_screen_style style = TB_SCREEN_STYLE_INIT;
    style.attributes = TB_SCREEN_REVERSE;
    const tb_screen_window middle = tb_screen_window_sub(&made.whole, 2, 1, 5, 1);
    TB_TEST_EXPECT_UINT(middle.column, ==, 2);
    TB_TEST_EXPECT_UINT(middle.columns, ==, 5);
    TB_TEST_EXPECT_UINT(tb_screen_put_text(&middle, 0, 0, NULL, "abcdefgh", 8), ==, 5);
    const tb_screen_window clipped = tb_screen_window_sub(&made.whole, 8, 2, 5, 5);
    TB_TEST_EXPECT_UINT(clipped.columns, ==, 2);
    TB_TEST_EXPECT_UINT(clipped.rows, ==, 1);
    tb_screen_fill(&clipped, &style);
    tb_screen_fill(&made.whole, NULL);
    tb_screen_fill(&clipped, &style);
    const tb_screen_window outside = tb_screen_window_sub(&made.whole, 10, 0, 1, 1);
    TB_TEST_EXPECT_UINT(outside.columns, ==, 0);
    TB_TEST_EXPECT_UINT(tb_screen_put_text(&outside, 0, 0, NULL, "x", 1), ==, 0);
    tb_screen_style got = TB_SCREEN_STYLE_INIT;
    tb_screen_cell(made.screen, 9, 2, NULL, &got);
    TB_TEST_EXPECT_UINT(got.attributes, ==, TB_SCREEN_REVERSE);
    TB_TEST_EXPECT(flushed(&made, "\x1b[0m\x1b[H\x1b[2J\x1b[3;9H\x1b[0;7m  \x1b[0m"));
    close_fixture(&made);
}

/* After a resize, or when asked, the whole screen is drawn again. */
TB_TEST(terminal_screen, resizing_and_drawing_again)
{
    fixture made = open_fixture(10, 3, TB_SCREEN_COLORS_16);
    put(&made, 0, 0, "a");
    TB_TEST_EXPECT(flushed(&made, "\x1b[0m\x1b[H\x1b[2Ja"));
    tb_screen_invalidate(made.screen);
    TB_TEST_EXPECT(flushed(&made, "\x1b[0m\x1b[H\x1b[2Ja"));
    const tb_terminal_size size = {4, 2};
    tb_screen_resize(made.screen, &size);
    tb_terminal_size now = {0};
    tb_screen_size_of(made.screen, &now);
    TB_TEST_EXPECT_UINT(now.columns, ==, 4);
    TB_TEST_EXPECT_UINT(now.rows, ==, 2);
    made.whole = tb_screen_window_of(made.screen);
    put(&made, 3, 1, "z");
    TB_TEST_EXPECT(flushed(&made, "\x1b[0m\x1b[H\x1b[2J\x1b[2;4Hz"));
    close_fixture(&made);
}

/* Recorded keys, decoded by a terminal and drawn by a screen as a program
 * would: each key's character at the next cell, flushed after each. */
TB_TEST(terminal_screen, recorded_keys_drawn)
{
    fixture made = open_fixture(6, 2, TB_SCREEN_COLORS_256);
    tb_terminal_event event = TB_ZERO;
    uint32_t column = 0;
    size_t length = 0;
    tb_terminal_feed(made.terminal, "a\xC3\xA9\x1b[B\xE6\x97\xA5", 9);
    tb_terminal_clear_output(made.terminal);
    while (tb_terminal_read(made.terminal, 0, &event, NULL) == TB_TERMINAL_OK)
    {
        if (event.key == TB_TERMINAL_KEY_CHARACTER)
        {
            column += tb_screen_put_text(&made.whole, column, 0, NULL, event.text,
                                         tb_str_length(event.text));
        }
        tb_screen_show_cursor(&made.whole, column, 0);
        TB_TEST_REQUIRE_INT(tb_screen_flush(made.screen, NULL), ==, TB_TERMINAL_OK);
    }
    static const char expected[] = "\x1b[0m\x1b[H\x1b[2Ja\x1b[?25h"
                                   "\xC3\xA9"
                                   ""
                                   "\xE6\x97\xA5";
    const char *output = tb_terminal_output(made.terminal, &length);
    TB_TEST_REQUIRE_UINT(length, ==, sizeof(expected) - 1);
    TB_TEST_EXPECT_BYTES(output, expected, length);
    close_fixture(&made);
}

TB_TEST(terminal_screen, colors_from_the_environment)
{
    TB_TEST_EXPECT_INT(tb_screen_colors_from("1", "truecolor", "xterm", NULL), ==,
                       TB_SCREEN_COLORS_NONE);
    TB_TEST_EXPECT_INT(tb_screen_colors_from("", "truecolor", "xterm", NULL), ==,
                       TB_SCREEN_COLORS_TRUECOLOR);
    TB_TEST_EXPECT_INT(tb_screen_colors_from(NULL, "24bit", "xterm", NULL), ==,
                       TB_SCREEN_COLORS_TRUECOLOR);
    TB_TEST_EXPECT_INT(tb_screen_colors_from(NULL, NULL, "xterm", "some-guid"), ==,
                       TB_SCREEN_COLORS_TRUECOLOR);
    TB_TEST_EXPECT_INT(tb_screen_colors_from(NULL, NULL, NULL, NULL), ==,
                       TB_SCREEN_COLORS_TRUECOLOR);
    TB_TEST_EXPECT_INT(tb_screen_colors_from(NULL, "", "xterm-256color", NULL), ==,
                       TB_SCREEN_COLORS_256);
    TB_TEST_EXPECT_INT(tb_screen_colors_from(NULL, NULL, "linux", NULL), ==, TB_SCREEN_COLORS_16);
    const tb_screen_colors found = tb_screen_colors_from_environment();
    TB_TEST_EXPECT(found != TB_SCREEN_COLORS_AUTOMATIC);
}
