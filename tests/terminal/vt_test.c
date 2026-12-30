/* badger/vt.h: each sequence byte for byte, as a VT terminal reads it; the
 * styles of the screen and of vt.h the same; and a line editor redrawn
 * after the terminal is resized. */
#include "badger/line_editor.h"
#include "badger/str.h"
#include "badger/vt.h"

#include "badger/test.h"

static bool wrote(const tb_text_builder *output, const char *expected)
{
    return tb_text_equal(tb_text_builder_text(output), tb_text_from_cstr(expected));
}

TB_TEST(terminal_vt, cursor_sequences)
{
    tb_text_builder output = TB_TEXT_BUILDER_INIT;
    tb_vt_cursor_to(&output, 0, 0);
    tb_vt_cursor_to(&output, 4, 79);
    TB_TEST_EXPECT(wrote(&output, "\x1b[1;1H\x1b[5;80H"));
    tb_text_builder_truncate(&output, 0);
    /* A move of none writes nothing, since a terminal moves one for 0. */
    tb_vt_cursor_up(&output, 0);
    tb_vt_cursor_down(&output, 0);
    tb_vt_cursor_forward(&output, 0);
    tb_vt_cursor_back(&output, 0);
    TB_TEST_EXPECT_UINT(output.length, ==, 0);
    tb_vt_cursor_up(&output, 2);
    tb_vt_cursor_down(&output, 1);
    tb_vt_cursor_forward(&output, 12);
    tb_vt_cursor_back(&output, 3);
    TB_TEST_EXPECT(wrote(&output, "\x1b[2A\x1b[1B\x1b[12C\x1b[3D"));
    tb_text_builder_truncate(&output, 0);
    tb_vt_cursor_column(&output, 0);
    tb_vt_cursor_column(&output, 9);
    tb_vt_show_cursor(&output, false);
    tb_vt_show_cursor(&output, true);
    TB_TEST_EXPECT(wrote(&output, "\r\x1b[10G\x1b[?25l\x1b[?25h"));
    tb_text_builder_release(&output);
}

TB_TEST(terminal_vt, erasing)
{
    tb_text_builder output = TB_TEXT_BUILDER_INIT;
    tb_vt_erase_line(&output, TB_VT_ERASE_TO_END);
    tb_vt_erase_line(&output, TB_VT_ERASE_TO_START);
    tb_vt_erase_line(&output, TB_VT_ERASE_ALL);
    tb_vt_erase_screen(&output, TB_VT_ERASE_TO_END);
    tb_vt_erase_screen(&output, TB_VT_ERASE_TO_START);
    tb_vt_erase_screen(&output, TB_VT_ERASE_ALL);
    TB_TEST_EXPECT(wrote(&output, "\x1b[K\x1b[1K\x1b[2K\x1b[J\x1b[1J\x1b[2J"));
    tb_text_builder_release(&output);
}

/* A style from the default: its attributes, then its colors as near as the
 * terminal shows them. */
TB_TEST(terminal_vt, styles)
{
    tb_text_builder output = TB_TEXT_BUILDER_INIT;
    tb_screen_style style = TB_ZERO;
    style.attributes = TB_SCREEN_BOLD | TB_SCREEN_UNDERLINE;
    style.foreground = TB_SCREEN_INDEXED(9);
    style.background = TB_SCREEN_RGB(255, 128, 0);
    tb_vt_style(&output, &style, TB_SCREEN_COLORS_TRUECOLOR);
    TB_TEST_EXPECT(wrote(&output, "\x1b[0;1;4;91;48;2;255;128;0m"));
    tb_text_builder_truncate(&output, 0);
    tb_vt_style(&output, &style, TB_SCREEN_COLORS_256);
    /* 128 is nearest the cube's level 135: color 208, (255, 135, 0). */
    TB_TEST_EXPECT(wrote(&output, "\x1b[0;1;4;91;48;5;208m"));
    tb_text_builder_truncate(&output, 0);
    tb_vt_style(&output, &style, TB_SCREEN_COLORS_16);
    /* Of the 16, nearest is 3, (205, 205, 0). */
    TB_TEST_EXPECT(wrote(&output, "\x1b[0;1;4;91;43m"));
    tb_text_builder_truncate(&output, 0);
    tb_vt_style(&output, &style, TB_SCREEN_COLORS_NONE);
    TB_TEST_EXPECT(wrote(&output, "\x1b[0;1;4m"));
    tb_text_builder_truncate(&output, 0);
    style = TB_LITERAL(tb_screen_style) TB_ZERO;
    style.attributes =
        TB_SCREEN_DIM | TB_SCREEN_ITALIC | TB_SCREEN_REVERSE | TB_SCREEN_STRIKETHROUGH;
    style.foreground = TB_SCREEN_INDEXED(2);
    style.background = TB_SCREEN_INDEXED(200);
    tb_vt_style(&output, &style, TB_SCREEN_COLORS_256);
    tb_vt_reset_style(&output);
    TB_TEST_EXPECT(wrote(&output, "\x1b[0;2;3;7;9;32;48;5;200m\x1b[0m"));
    tb_text_builder_release(&output);
}

/* The line editor redraws on a resize, and lays the line out at the new
 * width: scrolled, the cursor still in sight, the last column empty. A
 * virtual terminal gives its resize before the keys fed with it. */
TB_TEST(terminal_vt, a_resize_redraws_the_line)
{
    tb_terminal_virtual_options options = {TB_TERMINAL_OPTIONS_INIT, 40, 10};
    tb_terminal *terminal = NULL;
    tb_terminal_open_virtual(&options, &terminal);
    tb_line_editor *editor = NULL;
    tb_line_editor_create(NULL, &editor);
    const char *keys = "abcdefghijklmnop\r";
    tb_terminal_feed(terminal, keys, tb_str_length(keys));
    const tb_terminal_size narrow = {10, 10};
    tb_terminal_resize_virtual(terminal, &narrow);
    const char *line = NULL;
    size_t length = 0;
    TB_TEST_REQUIRE_INT(tb_line_editor_read(editor, terminal, "> ", &line, &length, NULL), ==,
                        TB_LINE_OK);
    size_t output_length = 0;
    const char *output = tb_terminal_output(terminal, &output_length);
    const tb_text written = tb_text_make(output, output_length);
    static const char empty[] = "\r> \x1b[K\r\x1b[2C";
    const size_t first = tb_text_find(written, 0, written.length, TB_TEXT(empty));
    TB_TEST_REQUIRE_UINT(first, ==, 0);
    TB_TEST_EXPECT_UINT(tb_text_find(written, 1, written.length, TB_TEXT(empty)), ==,
                        sizeof(empty) - 1);
    TB_TEST_EXPECT_UINT(
        tb_text_find(written, 0, written.length, TB_TEXT("\r> jklmnop\x1b[K\r\x1b[9C\r\n")), !=,
        SIZE_MAX);
    tb_line_editor_destroy(editor);
    tb_terminal_close(terminal);
}
