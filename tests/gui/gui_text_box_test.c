/* What an editor makes of a text box: its rows in view and the lines they
 * are of, its scrolling, ranges of its text drawn in colors a highlighter
 * gives, text found and placed by line and column, a range replaced as one
 * step, Tab and Enter typed as an editor types them, edits kept as what
 * changed so that a long text keeps as many steps as a short one, and a
 * long text drawn and laid out for what is seen. */
#include "badger/test.h"
#include "gui_fixture.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static tb_widget box_of(gui_fixture *fixture, const char *text, tb_text_wrap wrap)
{
    const tb_widget box = tb_text_box(
        tb_gui_root(fixture->gui),
        TB_TEMPORARY(tb_text_box_desc, .text = text, .width = 30, .height = 5, .wrap = wrap));

    TB_TEST_REQUIRE(
        tb_grid(box, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_N | TB_STICKY_W)));
    gui_update(fixture);
    TB_TEST_REQUIRE(tb_widget_focus(box));
    gui_update(fixture);
    return box;
}

static size_t text_commands(const gui_fixture *fixture)
{
    size_t count = 0;
    size_t found = 0;
    const tb_ui_command *const commands = tb_gui_commands(fixture->gui, &count);

    for (size_t index = 0; index < count; index++)
    {
        found += commands[index].type == TB_UI_COMMAND_TEXT ? 1u : 0u;
    }
    return found;
}

/* A text of `lines` numbered lines, which the caller frees. */
static char *numbered(size_t lines)
{
    char *const text = (char *)tb_malloc(lines * 32 + 1);
    size_t length = 0;

    for (size_t line = 0; line < lines; line++)
    {
        length += tb_fmt_buffer(text + length, 32, "line %zu of the text\n", line + 1);
    }
    text[length] = '\0';
    return text;
}

/* ---------------------------------------------------------------------------
 * Finding, and lines and columns.
 * ------------------------------------------------------------------------- */

/* Text is found forward and backward, by the case or not, as a whole word
 * or not; what is not there is not found. */
TB_TEST(gui_text_box, text_is_found_forward_backward_and_by_the_word)
{
    const tb_text text = TB_TEXT("The cat sat on the Cathedral; a cat, concatenated.");

    TB_TEST_EXPECT_UINT(tb_gui_find_text(text, TB_TEXT("cat"), 0, 0), ==, 4);
    TB_TEST_EXPECT_UINT(tb_gui_find_text(text, TB_TEXT("cat"), 5, 0), ==, 32);
    TB_TEST_EXPECT_UINT(tb_gui_find_text(text, TB_TEXT("cat"), 5, TB_GUI_FIND_IGNORE_CASE), ==, 19);
    TB_TEST_EXPECT_UINT(tb_gui_find_text(text, TB_TEXT("CAT"), 0, 0), ==, SIZE_MAX);
    TB_TEST_EXPECT_UINT(tb_gui_find_text(text, TB_TEXT("CAT"), 0, TB_GUI_FIND_IGNORE_CASE), ==, 4);
    /* As a whole word, the Cathedral's and the concatenated's are passed. */
    TB_TEST_EXPECT_UINT(
        tb_gui_find_text(text, TB_TEXT("cat"), 5, TB_GUI_FIND_IGNORE_CASE | TB_GUI_FIND_WHOLE_WORD),
        ==, 32);
    TB_TEST_EXPECT_UINT(tb_gui_find_text(text, TB_TEXT("cat"), 33, TB_GUI_FIND_WHOLE_WORD), ==,
                        SIZE_MAX);
    /* Backward: the last that ends at or before the offset. */
    TB_TEST_EXPECT_UINT(tb_gui_find_text(text, TB_TEXT("cat"), text.length, TB_GUI_FIND_BACKWARD),
                        ==, 40);
    TB_TEST_EXPECT_UINT(tb_gui_find_text(text, TB_TEXT("cat"), 35, TB_GUI_FIND_BACKWARD), ==, 32);
    TB_TEST_EXPECT_UINT(tb_gui_find_text(text, TB_TEXT("cat"), 34, TB_GUI_FIND_BACKWARD), ==, 4);
    TB_TEST_EXPECT_UINT(tb_gui_find_text(text, TB_TEXT("cat"), 6, TB_GUI_FIND_BACKWARD), ==,
                        SIZE_MAX);
    TB_TEST_EXPECT_UINT(tb_gui_find_text(text, TB_TEXT("cat"), 2, TB_GUI_FIND_BACKWARD), ==,
                        SIZE_MAX);
    /* Nothing, and more than there is, are never found. */
    TB_TEST_EXPECT_UINT(tb_gui_find_text(text, TB_TEXT(""), 0, 0), ==, SIZE_MAX);
    TB_TEST_EXPECT_UINT(tb_gui_find_text(TB_TEXT("ab"), TB_TEXT("abc"), 0, 0), ==, SIZE_MAX);
    TB_TEST_EXPECT_UINT(tb_gui_find_text(text, TB_TEXT("dog"), 0, 0), ==, SIZE_MAX);
    TB_TEST_EXPECT_UINT(tb_gui_find_text(text, TB_TEXT("The"), text.length, 0), ==, SIZE_MAX);
    TB_TEST_EXPECT_UINT(tb_gui_find_text(text, TB_TEXT("concatenated."), 0, 0), ==, 37);
}

/* A byte of a text is a line and a column, counted in characters, and
 * back; past a line's end is its end, and past the last line the text's. */
TB_TEST(gui_text_box, a_byte_is_a_line_and_a_column_and_back)
{
    const tb_text text = TB_TEXT("one\nna\xC3\xAFve\n\nlast");
    size_t line = 0;
    size_t column = 0;

    tb_gui_text_position(text, 0, &line, &column);
    TB_TEST_EXPECT_UINT(line, ==, 1);
    TB_TEST_EXPECT_UINT(column, ==, 1);
    tb_gui_text_position(text, 3, &line, &column);
    TB_TEST_EXPECT_UINT(line, ==, 1);
    TB_TEST_EXPECT_UINT(column, ==, 4);
    /* After the two bytes of the i with its dots: the fourth character. */
    tb_gui_text_position(text, 8, &line, &column);
    TB_TEST_EXPECT_UINT(line, ==, 2);
    TB_TEST_EXPECT_UINT(column, ==, 4);
    tb_gui_text_position(text, 11, &line, &column);
    TB_TEST_EXPECT_UINT(line, ==, 3);
    TB_TEST_EXPECT_UINT(column, ==, 1);
    tb_gui_text_position(text, 999, &line, &column);
    TB_TEST_EXPECT_UINT(line, ==, 4);
    TB_TEST_EXPECT_UINT(column, ==, 5);

    TB_TEST_EXPECT_UINT(tb_gui_text_offset(text, 1, 1), ==, 0);
    TB_TEST_EXPECT_UINT(tb_gui_text_offset(text, 1, 4), ==, 3);
    TB_TEST_EXPECT_UINT(tb_gui_text_offset(text, 2, 4), ==, 8);
    TB_TEST_EXPECT_UINT(tb_gui_text_offset(text, 2, 99), ==, 10);
    TB_TEST_EXPECT_UINT(tb_gui_text_offset(text, 3, 1), ==, 11);
    TB_TEST_EXPECT_UINT(tb_gui_text_offset(text, 3, 5), ==, 11);
    TB_TEST_EXPECT_UINT(tb_gui_text_offset(text, 4, 3), ==, 14);
    TB_TEST_EXPECT_UINT(tb_gui_text_offset(text, 9, 1), ==, text.length);
    TB_TEST_EXPECT_UINT(tb_gui_text_offset(text, 0, 0), ==, 0);
}

/* ---------------------------------------------------------------------------
 * Rows, and scrolling.
 * ------------------------------------------------------------------------- */

/* The rows in view say which lines they are of, wrapped rows included, and
 * follow the text as it scrolls; a scroll is kept within the text. */
TB_TEST(gui_text_box, the_rows_in_view_say_their_lines_and_follow_the_scroll)
{
    gui_fixture fixture = {0};
    tb_text_box_line lines[16] = TB_ZERO;
    tb_vec2 offset = {0};
    tb_vec2 content = {0};
    tb_vec2 view = {0};
    char *const text = numbered(40);

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget box = box_of(&fixture, text, TB_TEXT_WRAP_NONE);
    size_t count = tb_text_box_lines(box, lines, 16);
    TB_TEST_REQUIRE_UINT(count, >=, 5);
    TB_TEST_EXPECT_UINT(lines[0].number, ==, 1);
    TB_TEST_EXPECT(lines[0].begins);
    TB_TEST_EXPECT_UINT(lines[0].begin, ==, 0);
    TB_TEST_EXPECT_UINT(lines[1].number, ==, 2);
    TB_TEST_EXPECT_UINT(lines[4].number, ==, 5);
    TB_TEST_EXPECT_FLOAT(lines[0].height, >, 0.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(lines[1].top, lines[0].top + lines[0].height, 1e-3);
    TB_TEST_EXPECT_FLOAT(lines[0].top, >=, tb_widget_rect(box).y);

    TB_TEST_REQUIRE(tb_text_box_scroll(box, &offset, &content, &view));
    TB_TEST_EXPECT_FLOAT(offset.y, ==, 0.0f);
    /* Forty lines and the empty one after the last break. */
    TB_TEST_EXPECT_FLOAT_NEAR(content.y, 41.0f * lines[0].height, 1e-2);
    TB_TEST_EXPECT_FLOAT_NEAR(view.y, 5.0f * lines[0].height, 1.0);

    /* Ten rows down: the first in view is the eleventh line. */
    TB_TEST_REQUIRE(tb_text_box_scroll_to(box, TB_LITERAL(tb_vec2){0.0f, 10.0f * lines[0].height}));
    gui_update(&fixture);
    count = tb_text_box_lines(box, lines, 16);
    TB_TEST_REQUIRE_UINT(count, >=, 5);
    TB_TEST_EXPECT_UINT(lines[0].number, ==, 11);
    TB_TEST_EXPECT(tb_text_equal(tb_text_make(text + lines[0].begin, lines[0].end - lines[0].begin),
                                 TB_TEXT("line 11 of the text")));
    /* Past its end, it stops at its end; before its start, at its start. */
    TB_TEST_REQUIRE(tb_text_box_scroll_to(box, TB_LITERAL(tb_vec2){0.0f, 99999.0f}));
    TB_TEST_REQUIRE(tb_text_box_scroll(box, &offset, NULL, NULL));
    TB_TEST_EXPECT_FLOAT_NEAR(offset.y, content.y - view.y, 1e-2);
    TB_TEST_REQUIRE(tb_text_box_scroll_to(box, TB_LITERAL(tb_vec2){-5.0f, -5.0f}));
    TB_TEST_REQUIRE(tb_text_box_scroll(box, &offset, NULL, NULL));
    TB_TEST_EXPECT_FLOAT(offset.y, ==, 0.0f);
    /* The caret at the text's end, shown again. */
    TB_TEST_REQUIRE(tb_widget_select(box, tb_str_length(text), tb_str_length(text)));
    TB_TEST_REQUIRE(tb_widget_see_caret(box));
    TB_TEST_REQUIRE(tb_text_box_scroll(box, &offset, NULL, NULL));
    TB_TEST_EXPECT_FLOAT(offset.y, >, 30.0f * lines[0].height);

    /* Another kind has no rows. */
    TB_TEST_EXPECT_UINT(tb_text_box_lines(tb_gui_root(fixture.gui), lines, 16), ==, 0);
    TB_TEST_EXPECT(!tb_text_box_scroll(tb_gui_root(fixture.gui), &offset, NULL, NULL));
    TB_TEST_EXPECT(!tb_text_box_scroll_to(tb_gui_root(fixture.gui), offset));
    TB_TEST_EXPECT(!tb_widget_see_caret(tb_gui_root(fixture.gui)));
    /* An entry is another kind to these, though its text follows its caret
     * as a spin box's does (#722). */
    const tb_widget entry = tb_entry(tb_gui_root(fixture.gui), NULL);
    const tb_widget spin = tb_spinbox(tb_gui_root(fixture.gui), NULL);
    TB_TEST_EXPECT_UINT(tb_text_box_lines(entry, lines, 16), ==, 0);
    TB_TEST_EXPECT(!tb_text_box_scroll(entry, &offset, NULL, NULL));
    TB_TEST_EXPECT(!tb_text_box_scroll_to(entry, offset));
    TB_TEST_EXPECT(tb_widget_see_caret(entry));
    TB_TEST_EXPECT(tb_widget_see_caret(spin));
    gui_fixture_close(&fixture);
    tb_free(text);
}

/* A line too long for the box wraps into rows that share its number, and
 * only the first of them begins it. */
TB_TEST(gui_text_box, a_wrapped_lines_rows_share_its_number)
{
    gui_fixture fixture = {0};
    tb_text_box_line lines[8] = TB_ZERO;

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget box =
        box_of(&fixture,
               "short\nthis line is a good deal longer than the box is wide and so it wraps\nlast",
               TB_TEXT_WRAP_WORD);
    const size_t count = tb_text_box_lines(box, lines, 8);
    TB_TEST_REQUIRE_UINT(count, >=, 4);
    TB_TEST_EXPECT_UINT(lines[0].number, ==, 1);
    TB_TEST_EXPECT_UINT(lines[1].number, ==, 2);
    TB_TEST_EXPECT(lines[1].begins);
    TB_TEST_EXPECT_UINT(lines[2].number, ==, 2);
    TB_TEST_EXPECT(!lines[2].begins);
    size_t last = 0;
    for (size_t index = 0; index < count; index++)
    {
        last = lines[index].number > last ? lines[index].number : last;
    }
    TB_TEST_EXPECT_UINT(last, ==, 3);
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * Colors.
 * ------------------------------------------------------------------------- */

typedef struct coloring
{
    size_t asked_begin;
    size_t asked_end;
    int32_t calls;
    bool overlapping; /* give ranges out of order, to be put right */
} coloring;

static const tb_vec4 red = {1.0f, 0.0f, 0.0f, 1.0f};
static const tb_vec4 green = {0.0f, 1.0f, 0.0f, 1.0f};

/* Color every "int" red and every digit green, in what is asked for. */
static size_t color_words(tb_widget widget, tb_text text, size_t begin, size_t end,
                          tb_text_box_span *spans, size_t capacity, void *user)
{
    coloring *const how = (coloring *)user;
    size_t count = 0;

    (void)widget;
    how->asked_begin = begin;
    how->asked_end = end;
    how->calls++;
    for (size_t at = begin; at < end && count < capacity; at++)
    {
        if (at + 3 <= end && memcmp(text.bytes + at, "int", 3) == 0)
        {
            spans[count] = TB_LITERAL(tb_text_box_span){at, at + 3, red};
            count++;
            at += 2;
        }
        else if (text.bytes[at] >= '0' && text.bytes[at] <= '9')
        {
            spans[count] = TB_LITERAL(tb_text_box_span){at, at + 1, green};
            count++;
        }
    }
    if (how->overlapping && count < capacity)
    {
        /* One that starts before the last ended, and one past what was
         * asked: the first is cut to what is left, the second dropped. */
        spans[count] = TB_LITERAL(tb_text_box_span){begin, end + 50, green};
        count++;
    }
    return count;
}

static size_t commands_of_color(const gui_fixture *fixture, tb_vec4 color, tb_text *first)
{
    size_t count = 0;
    size_t found = 0;
    const tb_ui_command *const commands = tb_gui_commands(fixture->gui, &count);

    for (size_t index = 0; index < count; index++)
    {
        if (commands[index].type == TB_UI_COMMAND_TEXT && commands[index].color.x == color.x &&
            commands[index].color.y == color.y && commands[index].color.z == color.z)
        {
            if (found == 0 && first != NULL)
            {
                *first = commands[index].text;
            }
            found++;
        }
    }
    return found;
}

/* A highlighter's ranges are drawn in their colors and the rest in the
 * style's, each run where the text has it; it is asked for the rows in
 * view alone; and without one the text is one color. */
TB_TEST(gui_text_box, a_highlighters_ranges_are_drawn_in_their_colors)
{
    gui_fixture fixture = {0};
    coloring how = {0};
    tb_text first = {0};
    char *const text = numbered(60);

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget box = box_of(&fixture, "int a = 7;\nint b = 42;", TB_TEXT_WRAP_NONE);
    const size_t plain = text_commands(&fixture);
    TB_TEST_EXPECT_UINT(plain, ==, 2);
    TB_TEST_REQUIRE(tb_text_box_set_highlighter(box, color_words, &how));
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(commands_of_color(&fixture, red, &first), ==, 2);
    TB_TEST_EXPECT(tb_text_equal(first, TB_TEXT("int")));
    TB_TEST_EXPECT_UINT(commands_of_color(&fixture, green, &first), ==, 3);
    TB_TEST_EXPECT(tb_text_equal(first, TB_TEXT("7")));
    /* "int", " a = ", "7", ";" and "int", " b = ", "4", "2", ";". */
    TB_TEST_EXPECT_UINT(text_commands(&fixture), ==, 9);
    TB_TEST_EXPECT_UINT(how.asked_begin, ==, 0);
    TB_TEST_EXPECT_UINT(how.asked_end, ==, 22);

    /* A colored run starts where the text before it ends. */
    size_t count = 0;
    const tb_ui_command *const commands = tb_gui_commands(fixture.gui, &count);
    float int_right = 0.0f;
    float rest_left = 0.0f;
    for (size_t index = 0; index + 1 < count; index++)
    {
        if (commands[index].type == TB_UI_COMMAND_TEXT && int_right == 0.0f &&
            tb_text_equal(commands[index].text, TB_TEXT("int")))
        {
            int_right = commands[index].rect.x + commands[index].rect.width;
            rest_left = commands[index + 1].rect.x;
        }
    }
    TB_TEST_EXPECT_FLOAT_NEAR(rest_left, int_right, 1.0);

    /* Ranges out of order or outside what was asked are put right. */
    how.overlapping = true;
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(commands_of_color(&fixture, red, NULL), ==, 2);
    how.overlapping = false;

    /* Of a long text, it is asked for what is in view, wherever that is. */
    TB_TEST_REQUIRE(tb_widget_set_text(box, text));
    TB_TEST_REQUIRE(tb_text_box_scroll_to(box, TB_LITERAL(tb_vec2){0.0f, 100000.0f}));
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(how.asked_end, ==, tb_str_length(text));
    TB_TEST_EXPECT_UINT(how.asked_begin, >, tb_str_length(text) - 200);
    TB_TEST_EXPECT_UINT(text_commands(&fixture), <, 40);

    /* Without one, one color again; and only a text box takes one. */
    TB_TEST_REQUIRE(tb_text_box_set_highlighter(box, NULL, NULL));
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(commands_of_color(&fixture, green, NULL), ==, 0);
    TB_TEST_EXPECT(!tb_text_box_set_highlighter(tb_gui_root(fixture.gui), color_words, &how));
    gui_fixture_close(&fixture);
    tb_free(text);
}

/* ---------------------------------------------------------------------------
 * Editing as an editor does.
 * ------------------------------------------------------------------------- */

/* A range replaced is one edit of the user's: its change is sent, it is
 * taken back in one step, and the caret is after it. */
TB_TEST(gui_text_box, a_range_replaced_is_one_step)
{
    gui_fixture fixture = {0};
    gui_log log = TB_ZERO;
    size_t caret = 0;
    size_t anchor = 0;

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget box = box_of(&fixture, "one two three", TB_TEXT_WRAP_NONE);
    gui_record_all(box, &log);
    TB_TEST_EXPECT(tb_widget_edit_text(box, 4, 7, TB_TEXT("2 and a half")));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(box), TB_TEXT("one 2 and a half three")));
    TB_TEST_REQUIRE(tb_widget_selection(box, &caret, &anchor));
    TB_TEST_EXPECT_UINT(caret, ==, 16);
    TB_TEST_EXPECT_UINT(anchor, ==, 16);
    TB_TEST_EXPECT_UINT(gui_log_count(&log, TB_GUI_EVENT_CHANGED, box), ==, 1);
    TB_TEST_EXPECT_UINT(tb_widget_undo_count(box), ==, 1);
    /* Inserted, and erased. */
    TB_TEST_EXPECT(tb_widget_edit_text(box, 0, 0, TB_TEXT(">> ")));
    TB_TEST_EXPECT(tb_widget_edit_text(box, 3, 7, TB_TEXT("")));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(box), TB_TEXT(">> 2 and a half three")));
    /* The same text in its place is no edit. */
    TB_TEST_EXPECT(tb_widget_edit_text(box, 0, 2, TB_TEXT(">>")));
    TB_TEST_EXPECT_UINT(tb_widget_undo_count(box), ==, 3);
    TB_TEST_EXPECT(tb_widget_undo(box));
    TB_TEST_EXPECT(tb_widget_undo(box));
    TB_TEST_EXPECT(tb_widget_undo(box));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(box), TB_TEXT("one two three")));
    TB_TEST_EXPECT(tb_widget_redo(box));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(box), TB_TEXT("one 2 and a half three")));
    /* A range outside the text, a field read only, and another kind. */
    TB_TEST_EXPECT(!tb_widget_edit_text(box, 5, 999, TB_TEXT("x")));
    TB_TEST_EXPECT(!tb_widget_edit_text(box, 6, 5, TB_TEXT("x")));
    const tb_gui_value read_only = tb_gui_bool(true);
    TB_TEST_REQUIRE(tb_widget_set(box, "read_only", &read_only));
    TB_TEST_EXPECT(!tb_widget_edit_text(box, 0, 1, TB_TEXT("x")));
    TB_TEST_EXPECT(!tb_widget_edit_text(tb_gui_root(fixture.gui), 0, 0, TB_TEXT("x")));
    gui_fixture_close(&fixture);
}

/* A text box that keeps tabs types spaces to the next stop where Tab would
 * move the focus, and Shift with Tab still moves it; and one that keeps a
 * line's indent begins the next line as far in. */
TB_TEST(gui_text_box, tab_and_enter_are_typed_as_an_editor_types_them)
{
    gui_fixture fixture = {0};
    tb_gui_stats stats = {0};
    tb_gui_value value = TB_ZERO;

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget box = box_of(&fixture, "", TB_TEXT_WRAP_NONE);
    const tb_widget other =
        tb_button(tb_gui_root(fixture.gui), TB_TEMPORARY(tb_button_desc, .text = "OK"));
    TB_TEST_REQUIRE(tb_grid(other, TB_TEMPORARY(tb_grid_options, .row = 1)));
    gui_update(&fixture);

    /* Left alone, Tab goes to the next widget. */
    gui_key(&fixture, TB_KEY_TAB, 0);
    tb_gui_stats_of(fixture.gui, &stats);
    TB_TEST_EXPECT(tb_widget_equal(stats.focus, other));
    TB_TEST_REQUIRE(tb_widget_focus(box));

    value = tb_gui_int(4);
    TB_TEST_REQUIRE(tb_widget_set(box, "tab_spaces", &value));
    value = tb_gui_bool(true);
    TB_TEST_REQUIRE(tb_widget_set(box, "auto_indent", &value));
    gui_key(&fixture, TB_KEY_TAB, 0);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(box), TB_TEXT("    ")));
    gui_type(&fixture, "a");
    gui_type(&fixture, "b");
    /* From the sixth column, two spaces reach the next stop. */
    gui_key(&fixture, TB_KEY_TAB, 0);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(box), TB_TEXT("    ab  ")));
    gui_type(&fixture, "c");
    /* Enter keeps the line's four spaces. */
    gui_key(&fixture, TB_KEY_ENTER, 0);
    gui_type(&fixture, "d");
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(box), TB_TEXT("    ab  c\n    d")));
    tb_gui_stats_of(fixture.gui, &stats);
    TB_TEST_EXPECT(tb_widget_equal(stats.focus, box));
    /* Shift with Tab leaves the box, so the keyboard is never held in it. */
    gui_key(&fixture, TB_KEY_TAB, TB_MODIFIER_SHIFT);
    tb_gui_stats_of(fixture.gui, &stats);
    TB_TEST_EXPECT(!tb_widget_equal(stats.focus, box));

    /* More spaces than a Tab types are refused. */
    value = tb_gui_int(99);
    TB_TEST_EXPECT(!tb_widget_set(box, "tab_spaces", &value));
    value = tb_gui_int(-1);
    TB_TEST_EXPECT(!tb_widget_set(box, "tab_spaces", &value));
    TB_TEST_REQUIRE(tb_widget_get(box, "tab_spaces", &value));
    TB_TEST_EXPECT_INT(value.integer, ==, 4);
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * A long text.
 * ------------------------------------------------------------------------- */

/* A text of thousands of lines draws the rows in view, keeps as many steps
 * to take back as a short one, and at rest allocates nothing and is not
 * laid out again. */
TB_TEST(gui_text_box, a_long_text_costs_what_is_seen)
{
    gui_fixture fixture = {0};
    char *const text = numbered(5000);
    const size_t length = tb_str_length(text);

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget box = box_of(&fixture, text, TB_TEXT_WRAP_NONE);
    TB_TEST_EXPECT_UINT(text_commands(&fixture), <, 12);
    TB_TEST_REQUIRE(tb_text_box_scroll_to(box, TB_LITERAL(tb_vec2){0.0f, 30000.0f}));
    gui_update(&fixture);
    TB_TEST_EXPECT_UINT(text_commands(&fixture), <, 12);
    TB_TEST_EXPECT_UINT(text_commands(&fixture), >=, 5);

    /* At rest: nothing allocated, frame after frame. */
    gui_update(&fixture);
    const size_t made = tb_memory_allocations_made();
    for (int32_t frame = 0; frame < 10; frame++)
    {
        gui_update(&fixture);
    }
    TB_TEST_EXPECT_UINT(tb_memory_allocations_made() - made, ==, 0);

    /* Two hundred words typed at its end are two hundred steps' worth of
     * edits, of which the newest hundred and twenty-eight are kept: a step
     * holds what changed, not the text. */
    TB_TEST_REQUIRE(tb_widget_select(box, length, length));
    tb_gui_set_clipboard(fixture.gui, TB_TEXT("word "));
    for (int32_t index = 0; index < 200; index++)
    {
        gui_key(&fixture, TB_KEY_V, TB_MODIFIER_CONTROL);
    }
    TB_TEST_EXPECT_UINT(tb_widget_undo_count(box), ==, 128);
    TB_TEST_EXPECT_UINT(tb_widget_text(box).length, ==, length + 1000);
    for (int32_t index = 0; index < 128; index++)
    {
        TB_TEST_REQUIRE(tb_widget_undo(box));
    }
    TB_TEST_EXPECT_UINT(tb_widget_text(box).length, ==, length + 72 * 5);
    TB_TEST_EXPECT(!tb_widget_undo(box));
    /* And all made again. */
    for (int32_t index = 0; index < 128; index++)
    {
        TB_TEST_REQUIRE(tb_widget_redo(box));
    }
    TB_TEST_EXPECT_UINT(tb_widget_text(box).length, ==, length + 1000);
    gui_fixture_close(&fixture);
    tb_free(text);
}

/* An edit in the middle of a text is taken back and made again in place,
 * with the caret and the selection it had. */
TB_TEST(gui_text_box, an_edit_in_the_middle_is_taken_back_in_place)
{
    gui_fixture fixture = {0};
    size_t caret = 0;
    size_t anchor = 0;

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget box = box_of(&fixture, "alpha beta gamma", TB_TEXT_WRAP_NONE);
    /* "beta" chosen, and typed over. */
    TB_TEST_REQUIRE(tb_widget_select(box, 10, 6));
    gui_type(&fixture, "B");
    gui_type(&fixture, "!");
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(box), TB_TEXT("alpha B! gamma")));
    gui_key(&fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    gui_key(&fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(box), TB_TEXT("alpha beta gamma")));
    TB_TEST_REQUIRE(tb_widget_selection(box, &caret, &anchor));
    TB_TEST_EXPECT_UINT(caret, ==, 10);
    TB_TEST_EXPECT_UINT(anchor, ==, 6);
    gui_key(&fixture, TB_KEY_Y, TB_MODIFIER_CONTROL);
    gui_key(&fixture, TB_KEY_Y, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(box), TB_TEXT("alpha B! gamma")));
    TB_TEST_REQUIRE(tb_widget_selection(box, &caret, &anchor));
    TB_TEST_EXPECT_UINT(caret, ==, 8);
    /* Characters erased one after another, backward, are one step. */
    gui_key(&fixture, TB_KEY_BACKSPACE, 0);
    gui_key(&fixture, TB_KEY_BACKSPACE, 0);
    gui_key(&fixture, TB_KEY_BACKSPACE, 0);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(box), TB_TEXT("alpha gamma")));
    gui_key(&fixture, TB_KEY_Z, TB_MODIFIER_CONTROL);
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(box), TB_TEXT("alpha B! gamma")));
    gui_fixture_close(&fixture);
}

/* ---------------------------------------------------------------------------
 * Rows kept, and mended by each edit.
 * ------------------------------------------------------------------------- */

/* A number that follows from the one before: the same edits every run. */
static uint32_t next_number(uint32_t *state)
{
    *state = *state * 1664525u + 1013904223u;
    return *state >> 8;
}

/* Every row of two text boxes, top to bottom, is the same row. */
static void expect_same_rows(gui_fixture *fixture, tb_widget edited, tb_widget fresh)
{
    tb_text_box_line left[16] = TB_ZERO;
    tb_text_box_line right[16] = TB_ZERO;
    tb_vec2 left_content = {0};
    tb_vec2 right_content = {0};
    tb_vec2 view = {0};

    TB_TEST_REQUIRE(tb_text_box_scroll(edited, NULL, &left_content, &view));
    TB_TEST_REQUIRE(tb_text_box_scroll(fresh, NULL, &right_content, NULL));
    TB_TEST_EXPECT_FLOAT_NEAR(left_content.x, right_content.x, 1e-3);
    TB_TEST_REQUIRE_FLOAT_NEAR(left_content.y, right_content.y, 1e-3);
    for (float down = 0.0f; down < left_content.y; down += view.y)
    {
        TB_TEST_REQUIRE(tb_text_box_scroll_to(edited, TB_LITERAL(tb_vec2){0.0f, down}));
        TB_TEST_REQUIRE(tb_text_box_scroll_to(fresh, TB_LITERAL(tb_vec2){0.0f, down}));
        gui_update(fixture);
        const size_t count = tb_text_box_lines(edited, left, 16);
        TB_TEST_REQUIRE_UINT(tb_text_box_lines(fresh, right, 16), ==, count);
        for (size_t index = 0; index < count; index++)
        {
            TB_TEST_REQUIRE_UINT(left[index].begin, ==, right[index].begin);
            TB_TEST_REQUIRE_UINT(left[index].end, ==, right[index].end);
            TB_TEST_REQUIRE_UINT(left[index].number, ==, right[index].number);
            TB_TEST_REQUIRE(left[index].begins == right[index].begins);
        }
    }
}

/* A text box keeps its rows and mends them at each edit: after edits of
 * every sort, anywhere, its rows are those of the same text laid out
 * fresh, wrapped and not. */
TB_TEST(gui_text_box, rows_mended_by_edits_are_the_rows_of_the_text)
{
    static const char *const pieces[] = {
        "x",
        " ",
        "\n",
        "word ",
        "\n\n",
        "a line of some length\n",
        "tail",
        "\t",
        "supercalifragilistic",
        " and so on and on and on and on, past the edge ",
    };
    const tb_text_wrap wraps[] = {TB_TEXT_WRAP_WORD, TB_TEXT_WRAP_NONE};

    for (size_t pass = 0; pass < 2; pass++)
    {
        gui_fixture fixture = {0};
        uint32_t state = 12345u + (uint32_t)pass;
        char *const text = numbered(30);

        gui_fixture_open(&fixture, 1.0f);
        const tb_widget edited = box_of(&fixture, text, wraps[pass]);
        const tb_widget fresh =
            tb_text_box(tb_gui_root(fixture.gui), TB_TEMPORARY(tb_text_box_desc, .width = 30,
                                                               .height = 5, .wrap = wraps[pass]));
        TB_TEST_REQUIRE(
            tb_grid(fresh, TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_W)));
        gui_update(&fixture);
        for (int32_t edit = 0; edit < 120; edit++)
        {
            const size_t length = tb_widget_text(edited).length;
            const size_t begin = length > 0 ? next_number(&state) % (length + 1) : 0;
            const size_t most = length - begin < 40 ? length - begin : 40;
            /* Two in three put text in; one in three takes a range out too. */
            const size_t gone = next_number(&state) % 3 == 0 ? next_number(&state) % (most + 1) : 0;
            const char *const piece =
                pieces[next_number(&state) % (sizeof(pieces) / sizeof(pieces[0]))];
            TB_TEST_REQUIRE(
                tb_widget_edit_text(edited, begin, begin + gone, tb_text_from_cstr(piece)));
            /* One edit in five is followed by another before the box is
             * drawn, and one in seven is taken back. */
            if (edit % 5 == 4)
            {
                TB_TEST_REQUIRE(tb_widget_edit_text(edited, 0, 0, TB_TEXT("//")));
            }
            if (edit % 7 == 6)
            {
                TB_TEST_REQUIRE(tb_widget_undo(edited));
            }
            gui_update(&fixture);
            if (edit % 10 == 9)
            {
                char *const now = (char *)tb_malloc(tb_widget_text(edited).length + 1);
                memcpy(now, tb_widget_text(edited).bytes, tb_widget_text(edited).length);
                now[tb_widget_text(edited).length] = '\0';
                TB_TEST_REQUIRE(tb_widget_set_text(fresh, now));
                tb_free(now);
                gui_update(&fixture);
                expect_same_rows(&fixture, edited, fresh);
            }
        }
        gui_fixture_close(&fixture);
        tb_free(text);
    }
}

/* Text the program puts in place of a range is no edit of the user's: it
 * is put in a box read only too, sends no change, leaves nothing to take
 * back, and moves the caret and the selection with the text after it. A
 * log's lines added at its end are laid out as a box made with them is. */
TB_TEST(gui_text_box, text_the_program_puts_is_no_edit_of_the_users)
{
    gui_fixture fixture = {0};
    gui_log log = TB_ZERO;
    size_t caret = 0;
    size_t anchor = 0;

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget box = box_of(&fixture, "one two three", TB_TEXT_WRAP_WORD);
    TB_TEST_REQUIRE(tb_widget_edit_text(box, 0, 0, TB_TEXT("> ")));
    TB_TEST_EXPECT_UINT(tb_widget_undo_count(box), ==, 1);
    const tb_gui_value read_only = tb_gui_bool(true);
    TB_TEST_REQUIRE(tb_widget_set(box, "read_only", &read_only));
    TB_TEST_REQUIRE(tb_widget_select(box, 9, 6));
    gui_record_all(box, &log);

    TB_TEST_EXPECT(tb_widget_put_text(box, 0, 2, TB_TEXT("")));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(box), TB_TEXT("one two three")));
    TB_TEST_REQUIRE(tb_widget_selection(box, &caret, &anchor));
    TB_TEST_EXPECT_UINT(caret, ==, 7);
    TB_TEST_EXPECT_UINT(anchor, ==, 4);
    TB_TEST_EXPECT(tb_widget_put_text(box, 13, 13, TB_TEXT("\nfour")));
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(box), TB_TEXT("one two three\nfour")));
    TB_TEST_EXPECT_UINT(gui_log_count(&log, TB_GUI_EVENT_CHANGED, box), ==, 0);
    TB_TEST_EXPECT_UINT(tb_widget_undo_count(box), ==, 0);
    /* A range outside the text, and a kind with no text. */
    TB_TEST_EXPECT(!tb_widget_put_text(box, 5, 999, TB_TEXT("x")));
    TB_TEST_EXPECT(!tb_widget_put_text(box, 6, 5, TB_TEXT("x")));
    TB_TEST_EXPECT(!tb_widget_put_text(tb_gui_root(fixture.gui), 0, 0, TB_TEXT("x")));

    const tb_widget fresh =
        tb_text_box(tb_gui_root(fixture.gui), TB_TEMPORARY(tb_text_box_desc, .width = 30,
                                                           .height = 5, .wrap = TB_TEXT_WRAP_WORD));
    TB_TEST_REQUIRE(tb_grid(fresh, TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_W)));
    gui_update(&fixture);
    for (size_t line = 0; line < 40; line++)
    {
        const size_t end = tb_widget_text(box).length;
        TB_TEST_REQUIRE(
            tb_widget_put_text(box, end, end, TB_TEXT("\na line of a log, long enough to wrap")));
        gui_update(&fixture);
    }
    char *const now = (char *)tb_malloc(tb_widget_text(box).length + 1);
    memcpy(now, tb_widget_text(box).bytes, tb_widget_text(box).length);
    now[tb_widget_text(box).length] = '\0';
    TB_TEST_REQUIRE(tb_widget_set_text(fresh, now));
    tb_free(now);
    gui_update(&fixture);
    expect_same_rows(&fixture, box, fresh);
    gui_fixture_close(&fixture);
}

/* A text box that keeps its selection draws it while another widget has
 * the focus; one that does not, draws it only with the focus. */
TB_TEST(gui_text_box, a_selection_kept_is_drawn_without_the_focus)
{
    gui_fixture fixture = {0};
    const tb_gui_value keep = tb_gui_bool(true);

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget box = box_of(&fixture, "find me here", TB_TEXT_WRAP_NONE);
    const tb_widget other = tb_entry(tb_gui_root(fixture.gui), NULL);
    TB_TEST_REQUIRE(tb_grid(other, TB_TEMPORARY(tb_grid_options, .row = 1)));
    TB_TEST_REQUIRE(tb_widget_select(box, 7, 5));
    gui_update(&fixture);
    size_t count = 0;
    (void)tb_gui_commands(fixture.gui, &count);
    const size_t focused = count;
    TB_TEST_REQUIRE(tb_widget_focus(other));
    gui_update(&fixture);
    (void)tb_gui_commands(fixture.gui, &count);
    /* Without the focus: no selection, and no caret, in the box. */
    const size_t unfocused = count;
    TB_TEST_REQUIRE(tb_widget_set(box, "keep_selection", &keep));
    gui_update(&fixture);
    (void)tb_gui_commands(fixture.gui, &count);
    TB_TEST_EXPECT_UINT(count, ==, unfocused + 1);
    TB_TEST_EXPECT_UINT(focused, >, 0);
    gui_fixture_close(&fixture);
}

/* The space bar types a space and nothing else: its key, which stands for
 * Accept where no widget types, does not break the line in a text box, nor
 * reach a dialog's button from an entry. */
TB_TEST(gui_text_box, the_space_bar_types_a_space_and_no_more)
{
    gui_fixture fixture = {0};
    gui_log log = TB_ZERO;

    gui_fixture_open(&fixture, 1.0f);
    const tb_widget box = box_of(&fixture, "", TB_TEXT_WRAP_NONE);
    const tb_widget entry = tb_entry(tb_gui_root(fixture.gui), NULL);
    TB_TEST_REQUIRE(tb_grid(entry, TB_TEMPORARY(tb_grid_options, .row = 1)));
    TB_TEST_REQUIRE(tb_bind(tb_gui_root(fixture.gui), TB_GUI_EVENT_KEY, gui_record, &log));
    gui_update(&fixture);
    /* As a keyboard sends it: the key, then its text. */
    gui_type(&fixture, "a");
    gui_key(&fixture, TB_KEY_SPACE, 0);
    gui_type(&fixture, " ");
    gui_type(&fixture, "b");
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(box), TB_TEXT("a b")));
    /* In an entry, the key goes no further than the entry. */
    TB_TEST_REQUIRE(tb_widget_focus(entry));
    gui_key(&fixture, TB_KEY_SPACE, TB_MODIFIER_SHIFT);
    gui_type(&fixture, " ");
    TB_TEST_EXPECT(tb_text_equal(tb_widget_text(entry), TB_TEXT(" ")));
    TB_TEST_EXPECT_UINT(log.count, ==, 0);
    /* Enter does: an entry leaves it to its ancestors. */
    gui_key(&fixture, TB_KEY_ENTER, 0);
    TB_TEST_EXPECT_UINT(log.count, ==, 1);
    gui_fixture_close(&fixture);
}
