/* badger/edit_buffer.h: every edit on empty, single-line, multi-line, ASCII
 * and multi-byte text; undo and redo that restore the text and the cursor;
 * the kill ring; the change a front end draws from; the highlighter's
 * ranges checked; and thousands of random edits on the counting allocator,
 * each change replayed onto a copy of the old text as a front end would. */
#include "badger/edit_buffer.h"
#include "badger/text_builder.h"
#include "badger/utf8.h"

#include "badger/test.h"
#include "test_allocator.h"

#include <string.h>

#define E_ACUTE "e\xCC\x81"  /* e and a combining acute: one character, two code points */
#define NICHI "\xE6\x97\xA5" /* a wide character */
#define FLAG "\xF0\x9F\x87\xAF\xF0\x9F\x87\xB5" /* a flag: two regional indicators */

static tb_edit_buffer *make(void)
{
    tb_edit_buffer *buffer = NULL;
    tb_edit_buffer_create(NULL, &buffer);
    return buffer;
}

static bool holds(const tb_edit_buffer *buffer, const char *expected)
{
    return tb_text_equal(tb_edit_buffer_text(buffer), tb_text_from_cstr(expected));
}

static void type(tb_edit_buffer *buffer, const char *text)
{
    TB_TEST_REQUIRE_INT(tb_edit_buffer_insert(buffer, tb_text_from_cstr(text)), ==, TB_EDIT_OK);
}

/* A buffer made with this text, typed as one step, and the cursor at its
 * end. */
static tb_edit_buffer *holding(const char *text)
{
    tb_edit_buffer *buffer = make();
    type(buffer, text);
    return buffer;
}

/* ---------------------------------------------------------------------------
 * Empty and small buffers.
 * ------------------------------------------------------------------------- */

/* An empty buffer has one empty line, and every move, deletion, kill, undo
 * and yank on it does nothing and says so. */
TB_TEST(edit_buffer, an_empty_buffer)
{
    tb_edit_buffer *buffer = make();
    const tb_text text = tb_edit_buffer_text(buffer);
    TB_TEST_EXPECT_UINT(text.length, ==, 0);
    TB_TEST_REQUIRE_POINTER(text.bytes, !=, NULL);
    TB_TEST_EXPECT_UINT((unsigned char)text.bytes[0], ==, 0);
    TB_TEST_EXPECT_UINT(tb_edit_buffer_length(buffer), ==, 0);
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 0);
    TB_TEST_EXPECT_UINT(tb_edit_buffer_line_count(buffer), ==, 1);
    TB_TEST_EXPECT_UINT(tb_edit_buffer_line_end(buffer, 0), ==, 0);
    static const tb_edit_unit units[] = {TB_EDIT_CHARACTER,   TB_EDIT_CODE_POINT, TB_EDIT_WORD,
                                         TB_EDIT_SPACED_WORD, TB_EDIT_LINE,       TB_EDIT_BUFFER};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(units); index++)
    {
        TB_TEST_EXPECT(!tb_edit_buffer_move(buffer, units[index], TB_EDIT_FORWARD));
        TB_TEST_EXPECT(!tb_edit_buffer_move(buffer, units[index], TB_EDIT_BACKWARD));
        TB_TEST_EXPECT(!tb_edit_buffer_delete(buffer, units[index], TB_EDIT_BACKWARD));
        TB_TEST_EXPECT(!tb_edit_buffer_kill(buffer, units[index], TB_EDIT_FORWARD));
    }
    TB_TEST_EXPECT(!tb_edit_buffer_move_line(buffer, TB_EDIT_FORWARD));
    TB_TEST_EXPECT(!tb_edit_buffer_undo(buffer));
    TB_TEST_EXPECT(!tb_edit_buffer_redo(buffer));
    TB_TEST_EXPECT(!tb_edit_buffer_yank(buffer));
    TB_TEST_EXPECT(!tb_edit_buffer_yank_pop(buffer));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_kill_count(buffer), ==, 0);
    tb_edit_change change = {0};
    tb_edit_buffer_take_change(buffer, &change);
    TB_TEST_EXPECT(!change.changed);
    TB_TEST_EXPECT(!change.cursor_moved);
    tb_edit_buffer_destroy(buffer);
    tb_edit_buffer_destroy(NULL);
}

TB_TEST(edit_buffer, inserting_and_moving_by_characters)
{
    tb_edit_buffer *buffer = make();
    type(buffer, "hello");
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 5);
    TB_TEST_EXPECT(tb_edit_buffer_move(buffer, TB_EDIT_CHARACTER, TB_EDIT_BACKWARD));
    TB_TEST_EXPECT(tb_edit_buffer_move(buffer, TB_EDIT_CHARACTER, TB_EDIT_BACKWARD));
    type(buffer, "X");
    TB_TEST_EXPECT(holds(buffer, "helXlo"));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 4);
    TB_TEST_EXPECT(tb_edit_buffer_move(buffer, TB_EDIT_BUFFER, TB_EDIT_BACKWARD));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 0);
    TB_TEST_EXPECT(!tb_edit_buffer_move(buffer, TB_EDIT_CHARACTER, TB_EDIT_BACKWARD));
    TB_TEST_EXPECT(tb_edit_buffer_move(buffer, TB_EDIT_BUFFER, TB_EDIT_FORWARD));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 6);
    TB_TEST_EXPECT(!tb_edit_buffer_move(buffer, TB_EDIT_CHARACTER, TB_EDIT_FORWARD));
    tb_edit_buffer_set_cursor(buffer, 2);
    TB_TEST_EXPECT(tb_edit_buffer_delete(buffer, TB_EDIT_CHARACTER, TB_EDIT_FORWARD));
    TB_TEST_EXPECT(tb_edit_buffer_delete(buffer, TB_EDIT_CHARACTER, TB_EDIT_BACKWARD));
    TB_TEST_EXPECT(holds(buffer, "hXlo"));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 1);
    tb_edit_buffer_destroy(buffer);
}

/* A character is a grapheme: a letter and its mark, a wide character and a
 * flag each move and delete as one; a code point is one scalar. */
TB_TEST(edit_buffer, multi_byte_characters)
{
    tb_edit_buffer *buffer = holding("a" E_ACUTE NICHI FLAG);
    const size_t length = tb_edit_buffer_length(buffer);
    TB_TEST_EXPECT_UINT(length, ==, 1 + 3 + 3 + 8);
    TB_TEST_EXPECT_UINT(
        tb_edit_buffer_boundary(buffer, length, TB_EDIT_CHARACTER, TB_EDIT_BACKWARD), ==, 7);
    TB_TEST_EXPECT_UINT(tb_edit_buffer_boundary(buffer, 7, TB_EDIT_CHARACTER, TB_EDIT_BACKWARD), ==,
                        4);
    TB_TEST_EXPECT_UINT(tb_edit_buffer_boundary(buffer, 4, TB_EDIT_CHARACTER, TB_EDIT_BACKWARD), ==,
                        1);
    TB_TEST_EXPECT_UINT(tb_edit_buffer_boundary(buffer, 1, TB_EDIT_CHARACTER, TB_EDIT_FORWARD), ==,
                        4);
    TB_TEST_EXPECT_UINT(tb_edit_buffer_boundary(buffer, 1, TB_EDIT_CODE_POINT, TB_EDIT_FORWARD), ==,
                        2);
    TB_TEST_EXPECT_UINT(
        tb_edit_buffer_boundary(buffer, length, TB_EDIT_CODE_POINT, TB_EDIT_BACKWARD), ==, 11);
    TB_TEST_EXPECT(tb_edit_buffer_is_boundary(buffer, 2));
    TB_TEST_EXPECT(!tb_edit_buffer_is_boundary(buffer, 5));
    TB_TEST_EXPECT(!tb_edit_buffer_is_boundary(buffer, length + 1));
    /* The column counts cells: the wide character takes two. */
    TB_TEST_EXPECT_UINT(tb_edit_buffer_column(buffer, 7), ==, 4);
    TB_TEST_EXPECT(tb_edit_buffer_delete(buffer, TB_EDIT_CHARACTER, TB_EDIT_BACKWARD));
    TB_TEST_EXPECT(holds(buffer, "a" E_ACUTE NICHI));
    TB_TEST_EXPECT(tb_edit_buffer_delete(buffer, TB_EDIT_CHARACTER, TB_EDIT_BACKWARD));
    TB_TEST_EXPECT(tb_edit_buffer_delete(buffer, TB_EDIT_CODE_POINT, TB_EDIT_BACKWARD));
    TB_TEST_EXPECT(holds(buffer, "ae"));
    tb_edit_buffer_destroy(buffer);
}

/* Text that is not UTF-8 is refused whole, and the buffer is as it was. */
TB_TEST(edit_buffer, refusing_what_is_not_utf8)
{
    tb_edit_buffer *buffer = holding("ok");
    static const char *const broken[] = {"\xC3", "a\xFF", "\xED\xA0\x80", "\xC0\xAF"};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(broken); index++)
    {
        const tb_text text = tb_text_from_cstr(broken[index]);
        TB_TEST_EXPECT_INT(tb_edit_buffer_insert(buffer, text), ==, TB_EDIT_INVALID_UTF8);
        TB_TEST_EXPECT_INT(tb_edit_buffer_overwrite(buffer, text), ==, TB_EDIT_INVALID_UTF8);
        TB_TEST_EXPECT_INT(tb_edit_buffer_set_text(buffer, text), ==, TB_EDIT_INVALID_UTF8);
        TB_TEST_EXPECT_INT(tb_edit_buffer_replace(buffer, 0, 1, text), ==, TB_EDIT_INVALID_UTF8);
    }
    TB_TEST_EXPECT(holds(buffer, "ok"));
    /* Nothing refused was recorded: one undo takes back the typing. */
    TB_TEST_EXPECT(tb_edit_buffer_undo(buffer));
    TB_TEST_EXPECT(holds(buffer, ""));
    TB_TEST_EXPECT(!tb_edit_buffer_undo(buffer));
    tb_edit_buffer_destroy(buffer);
}

TB_TEST(edit_buffer, a_length_limit)
{
    tb_edit_buffer_options options = {0};
    options.max_length = 4;
    tb_edit_buffer *buffer = NULL;
    tb_edit_buffer_create(&options, &buffer);
    type(buffer, "abc");
    TB_TEST_EXPECT_INT(tb_edit_buffer_insert(buffer, TB_TEXT("de")), ==, TB_EDIT_TOO_LONG);
    TB_TEST_EXPECT_INT(tb_edit_buffer_set_text(buffer, TB_TEXT("vwxyz")), ==, TB_EDIT_TOO_LONG);
    type(buffer, "d");
    TB_TEST_EXPECT(holds(buffer, "abcd"));
    /* Replacing as much as it adds fits. */
    TB_TEST_EXPECT_INT(tb_edit_buffer_replace(buffer, 0, 2, TB_TEXT("xy")), ==, TB_EDIT_OK);
    TB_TEST_EXPECT(holds(buffer, "xycd"));
    tb_edit_buffer_destroy(buffer);
}

/* ---------------------------------------------------------------------------
 * Words.
 * ------------------------------------------------------------------------- */

/* Backward goes to a word's start, forward to a word's end, as Emacs does;
 * a word is Unicode's \w, so '_' and accented letters are in it and '-' is
 * not; a spaced word is anything but white space. */
TB_TEST(edit_buffer, words)
{
    tb_edit_buffer *buffer = holding("foo_bar caf\xC3\xA9-na\xC3\xAFve  x");
    const size_t length = tb_edit_buffer_length(buffer);
    size_t at = tb_edit_buffer_boundary(buffer, length, TB_EDIT_WORD, TB_EDIT_BACKWARD);
    TB_TEST_EXPECT_UINT(at, ==, length - 1);
    at = tb_edit_buffer_boundary(buffer, at, TB_EDIT_WORD, TB_EDIT_BACKWARD);
    TB_TEST_EXPECT_UINT(at, ==, 14); /* "naïve" */
    at = tb_edit_buffer_boundary(buffer, at, TB_EDIT_WORD, TB_EDIT_BACKWARD);
    TB_TEST_EXPECT_UINT(at, ==, 8); /* "café" */
    at = tb_edit_buffer_boundary(buffer, at, TB_EDIT_WORD, TB_EDIT_BACKWARD);
    TB_TEST_EXPECT_UINT(at, ==, 0); /* "foo_bar" is one word */
    at = tb_edit_buffer_boundary(buffer, 0, TB_EDIT_WORD, TB_EDIT_FORWARD);
    TB_TEST_EXPECT_UINT(at, ==, 7);
    at = tb_edit_buffer_boundary(buffer, at, TB_EDIT_WORD, TB_EDIT_FORWARD);
    TB_TEST_EXPECT_UINT(at, ==, 13);
    /* A spaced word takes the hyphen with it. */
    TB_TEST_EXPECT_UINT(tb_edit_buffer_boundary(buffer, 20, TB_EDIT_SPACED_WORD, TB_EDIT_BACKWARD),
                        ==, 8);
    TB_TEST_EXPECT_UINT(tb_edit_buffer_boundary(buffer, 8, TB_EDIT_SPACED_WORD, TB_EDIT_FORWARD),
                        ==, 20);
    tb_edit_buffer_destroy(buffer);
}

/* ---------------------------------------------------------------------------
 * Lines.
 * ------------------------------------------------------------------------- */

TB_TEST(edit_buffer, lines)
{
    tb_edit_buffer *buffer = holding("one\ntwo\n\nfour");
    TB_TEST_EXPECT_UINT(tb_edit_buffer_line_count(buffer), ==, 4);
    TB_TEST_EXPECT_UINT(tb_edit_buffer_line_of(buffer, 3), ==, 0);
    TB_TEST_EXPECT_UINT(tb_edit_buffer_line_of(buffer, 4), ==, 1);
    TB_TEST_EXPECT_UINT(tb_edit_buffer_line_of(buffer, 8), ==, 2);
    TB_TEST_EXPECT_UINT(tb_edit_buffer_line_of(buffer, 13), ==, 3);
    TB_TEST_EXPECT_UINT(tb_edit_buffer_line_start(buffer, 2), ==, 8);
    TB_TEST_EXPECT_UINT(tb_edit_buffer_line_end(buffer, 2), ==, 8);
    TB_TEST_EXPECT_UINT(tb_edit_buffer_line_start(buffer, 3), ==, 9);
    TB_TEST_EXPECT_UINT(tb_edit_buffer_line_end(buffer, 3), ==, 13);
    tb_edit_buffer_set_cursor(buffer, 6);
    TB_TEST_EXPECT(tb_edit_buffer_move(buffer, TB_EDIT_LINE, TB_EDIT_BACKWARD));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 4);
    TB_TEST_EXPECT(!tb_edit_buffer_move(buffer, TB_EDIT_LINE, TB_EDIT_BACKWARD));
    TB_TEST_EXPECT(tb_edit_buffer_move(buffer, TB_EDIT_LINE, TB_EDIT_FORWARD));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 7);
    /* A line feed is a character to move and delete over. */
    TB_TEST_EXPECT(tb_edit_buffer_move(buffer, TB_EDIT_CHARACTER, TB_EDIT_FORWARD));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_line_of(buffer, tb_edit_buffer_cursor(buffer)), ==, 2);
    TB_TEST_EXPECT(tb_edit_buffer_delete(buffer, TB_EDIT_CHARACTER, TB_EDIT_BACKWARD));
    TB_TEST_EXPECT(holds(buffer, "one\ntwo\nfour"));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_line_count(buffer), ==, 3);
    tb_edit_buffer_destroy(buffer);
}

/* Up and down keep the column the first move started from, through a line
 * too short for it, measured in cells. */
TB_TEST(edit_buffer, moving_between_lines_by_column)
{
    tb_edit_buffer *buffer = holding("abcdef\nxy\n" NICHI NICHI NICHI "z");
    tb_edit_buffer_set_cursor(buffer, 5);
    TB_TEST_EXPECT(tb_edit_buffer_move_line(buffer, TB_EDIT_FORWARD));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 9); /* the end of "xy" */
    TB_TEST_EXPECT(tb_edit_buffer_move_line(buffer, TB_EDIT_FORWARD));
    /* Column 5 is inside the third wide character: before it. */
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 10 + 6);
    TB_TEST_EXPECT(!tb_edit_buffer_move_line(buffer, TB_EDIT_FORWARD));
    TB_TEST_EXPECT(tb_edit_buffer_move_line(buffer, TB_EDIT_BACKWARD));
    TB_TEST_EXPECT(tb_edit_buffer_move_line(buffer, TB_EDIT_BACKWARD));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 5);
    TB_TEST_EXPECT(!tb_edit_buffer_move_line(buffer, TB_EDIT_BACKWARD));
    /* Another move forgets the column. */
    tb_edit_buffer_set_cursor(buffer, 1);
    TB_TEST_EXPECT(tb_edit_buffer_move_line(buffer, TB_EDIT_FORWARD));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 8);
    tb_edit_buffer_destroy(buffer);
}

/* ---------------------------------------------------------------------------
 * Overwriting and replacing.
 * ------------------------------------------------------------------------- */

TB_TEST(edit_buffer, overwriting)
{
    tb_edit_buffer *buffer = holding("abc");
    tb_edit_buffer_set_cursor(buffer, 0);
    TB_TEST_EXPECT_INT(tb_edit_buffer_overwrite(buffer, TB_TEXT("XY")), ==, TB_EDIT_OK);
    TB_TEST_EXPECT(holds(buffer, "XYc"));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 2);
    /* Never past the end of the line: the rest is inserted. */
    TB_TEST_EXPECT_INT(tb_edit_buffer_set_text(buffer, TB_TEXT("ab\ncd")), ==, TB_EDIT_OK);
    tb_edit_buffer_set_cursor(buffer, 1);
    TB_TEST_EXPECT_INT(tb_edit_buffer_overwrite(buffer, TB_TEXT("XYZ")), ==, TB_EDIT_OK);
    TB_TEST_EXPECT(holds(buffer, "aXYZ\ncd"));
    /* A character over a character, whatever their bytes. */
    tb_edit_buffer_set_cursor(buffer, 0);
    TB_TEST_EXPECT_INT(tb_edit_buffer_overwrite(buffer, TB_TEXT(NICHI)), ==, TB_EDIT_OK);
    TB_TEST_EXPECT(holds(buffer, NICHI "XYZ\ncd"));
    TB_TEST_EXPECT(tb_edit_buffer_undo(buffer));
    TB_TEST_EXPECT(holds(buffer, "aXYZ\ncd"));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 0);
    tb_edit_buffer_destroy(buffer);
}

/* A cursor after the range moves with what follows; in it, to the end of
 * the new text; before it, it stays. */
TB_TEST(edit_buffer, replacing_a_range)
{
    tb_edit_buffer *buffer = holding("hello world");
    tb_edit_buffer_set_cursor(buffer, 11);
    TB_TEST_EXPECT_INT(tb_edit_buffer_replace(buffer, 0, 5, TB_TEXT("bye")), ==, TB_EDIT_OK);
    TB_TEST_EXPECT(holds(buffer, "bye world"));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 9);
    tb_edit_buffer_set_cursor(buffer, 5);
    TB_TEST_EXPECT_INT(tb_edit_buffer_replace(buffer, 4, 9, TB_TEXT("you")), ==, TB_EDIT_OK);
    TB_TEST_EXPECT(holds(buffer, "bye you"));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 7);
    tb_edit_buffer_set_cursor(buffer, 1);
    TB_TEST_EXPECT_INT(tb_edit_buffer_replace(buffer, 4, 7, TB_TEXT("all")), ==, TB_EDIT_OK);
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 1);
    TB_TEST_EXPECT(tb_edit_buffer_undo(buffer));
    TB_TEST_EXPECT(holds(buffer, "bye you"));
    tb_edit_buffer_destroy(buffer);
}

/* ---------------------------------------------------------------------------
 * The kill ring.
 * ------------------------------------------------------------------------- */

/* Kills in a row are one: forward ones added at the end, backward ones at
 * the start. Anything between starts another. */
TB_TEST(edit_buffer, kills_in_a_row_join)
{
    tb_edit_buffer *buffer = holding("one two three");
    TB_TEST_EXPECT(tb_edit_buffer_kill(buffer, TB_EDIT_WORD, TB_EDIT_BACKWARD));
    TB_TEST_EXPECT(tb_edit_buffer_kill(buffer, TB_EDIT_WORD, TB_EDIT_BACKWARD));
    TB_TEST_EXPECT(holds(buffer, "one "));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_kill_count(buffer), ==, 1);
    TB_TEST_EXPECT(tb_text_equal(tb_edit_buffer_kill_at(buffer, 0), TB_TEXT("two three")));
    tb_edit_buffer_set_cursor(buffer, 0);
    TB_TEST_EXPECT(tb_edit_buffer_kill(buffer, TB_EDIT_WORD, TB_EDIT_FORWARD));
    TB_TEST_EXPECT(tb_edit_buffer_kill(buffer, TB_EDIT_CHARACTER, TB_EDIT_FORWARD));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_kill_count(buffer), ==, 2);
    TB_TEST_EXPECT(tb_text_equal(tb_edit_buffer_kill_at(buffer, 0), TB_TEXT("one ")));
    TB_TEST_EXPECT(tb_text_equal(tb_edit_buffer_kill_at(buffer, 1), TB_TEXT("two three")));
    tb_edit_buffer_destroy(buffer);
}

/* A kill to a line's end at its end takes the line feed, as Emacs's C-k. */
TB_TEST(edit_buffer, killing_lines)
{
    tb_edit_buffer *buffer = holding("ab\ncd\nef");
    tb_edit_buffer_set_cursor(buffer, 1);
    TB_TEST_EXPECT(tb_edit_buffer_kill(buffer, TB_EDIT_LINE, TB_EDIT_FORWARD));
    TB_TEST_EXPECT(holds(buffer, "a\ncd\nef"));
    TB_TEST_EXPECT(tb_edit_buffer_kill(buffer, TB_EDIT_LINE, TB_EDIT_FORWARD));
    TB_TEST_EXPECT(holds(buffer, "acd\nef"));
    TB_TEST_EXPECT(tb_text_equal(tb_edit_buffer_kill_at(buffer, 0), TB_TEXT("b\n")));
    tb_edit_buffer_set_cursor(buffer, 5);
    TB_TEST_EXPECT(tb_edit_buffer_kill(buffer, TB_EDIT_LINE, TB_EDIT_BACKWARD));
    TB_TEST_EXPECT(holds(buffer, "acd\nf"));
    tb_edit_buffer_set_cursor(buffer, 5);
    TB_TEST_EXPECT(!tb_edit_buffer_kill(buffer, TB_EDIT_LINE, TB_EDIT_FORWARD));
    tb_edit_buffer_destroy(buffer);
}

/* A yank inserts the newest kill; a yank-pop right after replaces it with
 * the next older, round the ring; after anything else it does nothing. */
TB_TEST(edit_buffer, yanking)
{
    tb_edit_buffer *buffer = holding("a b c");
    for (size_t index = 0; index < 3; index++)
    {
        TB_TEST_EXPECT(tb_edit_buffer_kill(buffer, TB_EDIT_WORD, TB_EDIT_BACKWARD));
        TB_TEST_EXPECT(tb_edit_buffer_delete(buffer, TB_EDIT_CHARACTER, TB_EDIT_BACKWARD) ||
                       index == 2);
    }
    TB_TEST_EXPECT(holds(buffer, ""));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_kill_count(buffer), ==, 3);
    TB_TEST_EXPECT(!tb_edit_buffer_yank_pop(buffer));
    TB_TEST_EXPECT(tb_edit_buffer_yank(buffer));
    TB_TEST_EXPECT(holds(buffer, "a"));
    TB_TEST_EXPECT(tb_edit_buffer_yank_pop(buffer));
    TB_TEST_EXPECT(holds(buffer, "b"));
    TB_TEST_EXPECT(tb_edit_buffer_yank_pop(buffer));
    TB_TEST_EXPECT(holds(buffer, "c"));
    TB_TEST_EXPECT(tb_edit_buffer_yank_pop(buffer));
    TB_TEST_EXPECT(holds(buffer, "a"));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 1);
    TB_TEST_EXPECT(tb_edit_buffer_move(buffer, TB_EDIT_CHARACTER, TB_EDIT_BACKWARD));
    TB_TEST_EXPECT(!tb_edit_buffer_yank_pop(buffer));
    /* A yank and its pops are one step of undo, each. */
    TB_TEST_EXPECT(tb_edit_buffer_yank(buffer));
    TB_TEST_EXPECT(tb_edit_buffer_yank_pop(buffer));
    TB_TEST_EXPECT(holds(buffer, "ba"));
    TB_TEST_EXPECT(tb_edit_buffer_undo(buffer));
    TB_TEST_EXPECT(holds(buffer, "aa"));
    tb_edit_buffer_destroy(buffer);
}

/* The ring keeps its size, the oldest let go; a copy keeps without deleting;
 * a range killed joins the kill before it. */
TB_TEST(edit_buffer, the_rings_size_copies_and_ranges)
{
    tb_edit_buffer_options options = {0};
    options.kill_ring_size = 2;
    tb_edit_buffer *buffer = NULL;
    tb_edit_buffer_create(&options, &buffer);
    type(buffer, "abcdef");
    TB_TEST_EXPECT(tb_edit_buffer_copy(buffer, 0, 1));
    TB_TEST_EXPECT(tb_edit_buffer_copy(buffer, 1, 2));
    TB_TEST_EXPECT(tb_edit_buffer_copy(buffer, 2, 3));
    TB_TEST_EXPECT(!tb_edit_buffer_copy(buffer, 3, 3));
    TB_TEST_EXPECT(holds(buffer, "abcdef"));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_kill_count(buffer), ==, 2);
    TB_TEST_EXPECT(tb_text_equal(tb_edit_buffer_kill_at(buffer, 0), TB_TEXT("c")));
    TB_TEST_EXPECT(tb_text_equal(tb_edit_buffer_kill_at(buffer, 1), TB_TEXT("b")));
    TB_TEST_EXPECT(tb_edit_buffer_kill_range(buffer, 4, 6));
    TB_TEST_EXPECT(tb_edit_buffer_kill_range(buffer, 2, 4));
    TB_TEST_EXPECT(holds(buffer, "ab"));
    TB_TEST_EXPECT(tb_text_equal(tb_edit_buffer_kill_at(buffer, 0), TB_TEXT("cdef")));
    tb_edit_buffer_destroy(buffer);
}

/* ---------------------------------------------------------------------------
 * Undo and redo.
 * ------------------------------------------------------------------------- */

/* Typing is one step until a space ends it; each undo gives back the text
 * and the cursor exactly; redo makes them again; a new edit forgets redo. */
TB_TEST(edit_buffer, undo_and_redo_restore_the_cursor)
{
    tb_edit_buffer *buffer = make();
    static const char *const keys[] = {"o", "n", "e", " ", "t", "w", "o"};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(keys); index++)
    {
        type(buffer, keys[index]);
    }
    tb_edit_buffer_set_cursor(buffer, 2);
    TB_TEST_EXPECT(tb_edit_buffer_delete(buffer, TB_EDIT_CHARACTER, TB_EDIT_BACKWARD));
    TB_TEST_EXPECT(tb_edit_buffer_delete(buffer, TB_EDIT_CHARACTER, TB_EDIT_BACKWARD));
    TB_TEST_EXPECT(holds(buffer, "e two"));
    TB_TEST_EXPECT(tb_edit_buffer_undo(buffer));
    TB_TEST_EXPECT(holds(buffer, "one two"));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 2);
    TB_TEST_EXPECT(tb_edit_buffer_undo(buffer));
    TB_TEST_EXPECT(holds(buffer, "one "));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 4);
    TB_TEST_EXPECT(tb_edit_buffer_undo(buffer));
    TB_TEST_EXPECT(holds(buffer, ""));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 0);
    TB_TEST_EXPECT(!tb_edit_buffer_undo(buffer));
    TB_TEST_EXPECT(tb_edit_buffer_redo(buffer));
    TB_TEST_EXPECT(tb_edit_buffer_redo(buffer));
    TB_TEST_EXPECT(holds(buffer, "one two"));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 7);
    TB_TEST_EXPECT(tb_edit_buffer_redo(buffer));
    TB_TEST_EXPECT(holds(buffer, "e two"));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, 0);
    TB_TEST_EXPECT(!tb_edit_buffer_redo(buffer));
    TB_TEST_EXPECT(tb_edit_buffer_undo(buffer));
    type(buffer, "!");
    TB_TEST_EXPECT(!tb_edit_buffer_redo(buffer));
    tb_edit_buffer_destroy(buffer);
}

/* A seal, or a group, decides the steps; the limit lets the oldest go. */
TB_TEST(edit_buffer, steps_groups_and_the_limit)
{
    tb_edit_buffer_options options = {0};
    options.undo_limit = 2;
    tb_edit_buffer *buffer = NULL;
    tb_edit_buffer_create(&options, &buffer);
    type(buffer, "a");
    tb_edit_buffer_seal(buffer);
    type(buffer, "b");
    tb_edit_buffer_begin_group(buffer);
    tb_edit_buffer_begin_group(buffer);
    type(buffer, "c");
    TB_TEST_EXPECT(tb_edit_buffer_kill(buffer, TB_EDIT_CHARACTER, TB_EDIT_BACKWARD));
    tb_edit_buffer_end_group(buffer);
    type(buffer, "d");
    tb_edit_buffer_end_group(buffer);
    TB_TEST_EXPECT(holds(buffer, "abd"));
    TB_TEST_EXPECT(tb_edit_buffer_undo(buffer));
    TB_TEST_EXPECT(holds(buffer, "ab"));
    TB_TEST_EXPECT(tb_edit_buffer_undo(buffer));
    TB_TEST_EXPECT(holds(buffer, "a"));
    /* The step that typed "a" was let go. */
    TB_TEST_EXPECT(!tb_edit_buffer_undo(buffer));
    tb_edit_buffer_destroy(buffer);
}

/* Clearing empties the text and forgets undo, and keeps the kill ring. */
TB_TEST(edit_buffer, clearing)
{
    tb_edit_buffer *buffer = holding("keep me");
    TB_TEST_EXPECT(tb_edit_buffer_kill(buffer, TB_EDIT_WORD, TB_EDIT_BACKWARD));
    tb_edit_buffer_clear(buffer);
    TB_TEST_EXPECT(holds(buffer, ""));
    TB_TEST_EXPECT(!tb_edit_buffer_undo(buffer));
    TB_TEST_EXPECT(tb_edit_buffer_yank(buffer));
    TB_TEST_EXPECT(holds(buffer, "me"));
    tb_edit_buffer_destroy(buffer);
}

/* ---------------------------------------------------------------------------
 * The change a front end draws from.
 * ------------------------------------------------------------------------- */

/* One edit's change is exactly what it changed; a move is a cursor that
 * moved and no text; several edits are the range that holds them all. */
TB_TEST(edit_buffer, the_change_since_drawing)
{
    tb_edit_buffer *buffer = holding("one\ntwo\nthree");
    tb_edit_change change = {0};
    tb_edit_buffer_take_change(buffer, &change);
    tb_edit_buffer_set_cursor(buffer, 5);
    type(buffer, "XY");
    tb_edit_buffer_take_change(buffer, &change);
    TB_TEST_EXPECT(change.changed);
    TB_TEST_EXPECT(change.cursor_moved);
    TB_TEST_EXPECT_UINT(change.begin, ==, 5);
    TB_TEST_EXPECT_UINT(change.old_end, ==, 5);
    TB_TEST_EXPECT_UINT(change.new_end, ==, 7);
    TB_TEST_EXPECT_UINT(change.first_line, ==, 1);
    TB_TEST_EXPECT(!change.lines_changed);

    TB_TEST_EXPECT(tb_edit_buffer_move(buffer, TB_EDIT_LINE, TB_EDIT_FORWARD));
    tb_edit_buffer_take_change(buffer, &change);
    TB_TEST_EXPECT(!change.changed);
    TB_TEST_EXPECT(change.cursor_moved);
    tb_edit_buffer_take_change(buffer, &change);
    TB_TEST_EXPECT(!change.cursor_moved);

    /* Two edits apart: the range holds both. */
    tb_edit_buffer_set_cursor(buffer, 1);
    TB_TEST_EXPECT(tb_edit_buffer_delete(buffer, TB_EDIT_CHARACTER, TB_EDIT_FORWARD));
    tb_edit_buffer_set_cursor(buffer, 11);
    type(buffer, "\n");
    tb_edit_buffer_take_change(buffer, &change);
    TB_TEST_EXPECT_UINT(change.begin, ==, 1);
    TB_TEST_EXPECT_UINT(change.old_end, ==, 12);
    TB_TEST_EXPECT_UINT(change.new_end, ==, 12);
    TB_TEST_EXPECT_UINT(change.first_line, ==, 0);
    TB_TEST_EXPECT(change.lines_changed);
    TB_TEST_EXPECT(holds(buffer, "oe\ntXYwo\nth\nree"));

    /* An edit taken back is no change. */
    type(buffer, "z");
    TB_TEST_EXPECT(tb_edit_buffer_undo(buffer));
    tb_edit_buffer_set_cursor(buffer, 12);
    tb_edit_buffer_take_change(buffer, &change);
    TB_TEST_EXPECT(!change.changed);
    TB_TEST_EXPECT(!change.cursor_moved);
    tb_edit_buffer_destroy(buffer);
}

/* ---------------------------------------------------------------------------
 * The highlighter.
 * ------------------------------------------------------------------------- */

/* Gives the ranges it was set up with, whatever is asked. */
typedef struct canned
{
    tb_edit_span spans[8];
    size_t count;
    size_t calls;
} canned;

static size_t give_canned(tb_text text, size_t begin, size_t end, tb_edit_span *spans,
                          size_t capacity, void *user)
{
    canned *source = (canned *)user;
    (void)text;
    (void)begin;
    (void)end;
    source->calls++;
    const size_t count = source->count < capacity ? source->count : capacity;
    memcpy(spans, source->spans, count * sizeof(spans[0]));
    return count;
}

/* The buffer checks what a highlighter says: ranges are cut to the part
 * asked for; one empty once cut, out of order, or inside a code point is
 * dropped. */
TB_TEST(edit_buffer, a_highlighters_ranges_are_checked)
{
    tb_edit_buffer *buffer = holding("ab" NICHI "cd");
    canned source = TB_ZERO;
    tb_edit_span out[8] = TB_ZERO;
    TB_TEST_EXPECT_UINT(tb_edit_buffer_styles(buffer, 0, 7, out, 8), ==, 0);
    source.spans[0] = TB_LITERAL(tb_edit_span){0, 2, 1};
    source.spans[1] = TB_LITERAL(tb_edit_span){1, 3, 2}; /* overlaps the one before */
    source.spans[2] = TB_LITERAL(tb_edit_span){2, 4, 3}; /* ends inside the wide character */
    source.spans[3] = TB_LITERAL(tb_edit_span){2, 5, 4};
    source.spans[4] = TB_LITERAL(tb_edit_span){5, 9, 5}; /* past the end: cut */
    source.spans[5] = TB_LITERAL(tb_edit_span){6, 7, 6}; /* inside the one before, once cut */
    source.count = 6;
    tb_edit_buffer_set_highlighter(buffer, give_canned, &source);
    const size_t count = tb_edit_buffer_styles(buffer, 1, 7, out, 8);
    TB_TEST_REQUIRE_UINT(count, ==, 3);
    TB_TEST_EXPECT_UINT(out[0].begin, ==, 1);
    TB_TEST_EXPECT_UINT(out[0].end, ==, 2);
    TB_TEST_EXPECT_UINT(out[0].style, ==, 1);
    TB_TEST_EXPECT_UINT(out[1].style, ==, 4);
    TB_TEST_EXPECT_UINT(out[2].begin, ==, 5);
    TB_TEST_EXPECT_UINT(out[2].end, ==, 7);
    TB_TEST_EXPECT_UINT(out[2].style, ==, 5);
    TB_TEST_EXPECT_UINT(source.calls, ==, 1);
    tb_edit_buffer_set_highlighter(buffer, NULL, NULL);
    TB_TEST_EXPECT_UINT(tb_edit_buffer_styles(buffer, 0, 7, out, 8), ==, 0);
    tb_edit_buffer_destroy(buffer);
}

TB_TEST(edit_buffer, names)
{
    TB_TEST_EXPECT_STRING(tb_edit_result_name(TB_EDIT_OK), ==, "ok");
    TB_TEST_EXPECT_STRING(tb_edit_result_name(TB_EDIT_INVALID_UTF8), ==, "invalid UTF-8");
    TB_TEST_EXPECT_STRING(tb_edit_result_name(TB_EDIT_TOO_LONG), ==, "too long");
    TB_TEST_EXPECT_STRING(tb_edit_result_name((tb_edit_result)42), ==, "unknown result");
}

/* ---------------------------------------------------------------------------
 * Random edits.
 * ------------------------------------------------------------------------- */

static const char *const pieces[] = {"a",        "Z",   " ",     "\n", "_",     "-",
                                     "\xC3\xA9", NICHI, E_ACUTE, FLAG, "word ", "\t"};

static tb_edit_unit random_unit(void)
{
    static const tb_edit_unit units[] = {TB_EDIT_CHARACTER,   TB_EDIT_CODE_POINT, TB_EDIT_WORD,
                                         TB_EDIT_SPACED_WORD, TB_EDIT_LINE,       TB_EDIT_BUFFER};
    return units[tb_test_random_below(TB_TEST_COUNT_OF(units))];
}

static tb_edit_direction random_direction(void)
{
    return tb_test_random_below(2) == 0 ? TB_EDIT_BACKWARD : TB_EDIT_FORWARD;
}

/* A random position at a code point's boundary. */
static size_t random_position(const tb_edit_buffer *buffer)
{
    size_t at = (size_t)tb_test_random_below(tb_edit_buffer_length(buffer) + 1u);
    while (!tb_edit_buffer_is_boundary(buffer, at))
    {
        at--;
    }
    return at;
}

static void random_edit(tb_edit_buffer *buffer)
{
    const tb_text piece = tb_text_from_cstr(pieces[tb_test_random_below(TB_TEST_COUNT_OF(pieces))]);
    switch (tb_test_random_below(14))
    {
    case 0:
    case 1:
    case 2:
        (void)tb_edit_buffer_insert(buffer, piece);
        break;
    case 3:
        (void)tb_edit_buffer_overwrite(buffer, piece);
        break;
    case 4:
        (void)tb_edit_buffer_move(buffer, random_unit(), random_direction());
        break;
    case 5:
        (void)tb_edit_buffer_move_line(buffer, random_direction());
        break;
    case 6:
        (void)tb_edit_buffer_delete(buffer, random_unit(), random_direction());
        break;
    case 7:
        (void)tb_edit_buffer_kill(buffer, random_unit(), random_direction());
        break;
    case 8:
        (void)tb_edit_buffer_yank(buffer);
        break;
    case 9:
        (void)tb_edit_buffer_yank_pop(buffer);
        break;
    case 10:
        (void)tb_edit_buffer_undo(buffer);
        break;
    case 11:
        (void)tb_edit_buffer_redo(buffer);
        break;
    case 12: {
        size_t begin = random_position(buffer);
        size_t end = random_position(buffer);
        if (begin > end)
        {
            const size_t swap = begin;
            begin = end;
            end = swap;
        }
        (void)tb_edit_buffer_replace(buffer, begin, end, piece);
        break;
    }
    default:
        tb_edit_buffer_set_cursor(buffer, random_position(buffer));
        break;
    }
}

/* What every buffer is: UTF-8, its cursor on a boundary, its lines its
 * line feeds. */
static void expect_sound(const tb_edit_buffer *buffer)
{
    const tb_text text = tb_edit_buffer_text(buffer);
    size_t error = 0;
    TB_TEST_REQUIRE(tb_utf8_validate(text.bytes, text.length, &error));
    TB_TEST_REQUIRE(tb_edit_buffer_is_boundary(buffer, tb_edit_buffer_cursor(buffer)));
    size_t feeds = 0;
    for (size_t index = 0; index < text.length; index++)
    {
        feeds += text.bytes[index] == '\n' ? 1u : 0u;
    }
    TB_TEST_REQUIRE_UINT(tb_edit_buffer_line_count(buffer), ==, feeds + 1u);
    const size_t last = tb_edit_buffer_line_count(buffer) - 1u;
    TB_TEST_REQUIRE_UINT(tb_edit_buffer_line_end(buffer, last), ==, text.length);
}

/* Thousands of random edits: after each the buffer is sound, and the change
 * replayed onto a copy of what was drawn gives the text. Then undoing and
 * redoing every step kept comes back to the same text and cursor, and every
 * block goes back to the allocator. */
TB_TEST(edit_buffer, thousands_of_random_edits)
{
    tb_test_allocator tracker = TB_ZERO;
    const tb_allocator allocator = tb_test_allocator_start(&tracker);
    tb_edit_buffer_options options = {0};
    options.allocator = &allocator;
    options.undo_limit = 64;
    tb_edit_buffer *buffer = NULL;
    tb_edit_buffer_create(&options, &buffer);
    tb_text_builder drawn = TB_TEXT_BUILDER_INIT;
    tb_text_builder replayed = TB_TEXT_BUILDER_INIT;

    for (size_t step = 0; step < 5000; step++)
    {
        random_edit(buffer);
        expect_sound(buffer);
        tb_edit_change change = {0};
        tb_edit_buffer_take_change(buffer, &change);
        const tb_text text = tb_edit_buffer_text(buffer);
        const tb_text old = tb_text_builder_text(&drawn);
        TB_TEST_REQUIRE(change.begin <= change.old_end && change.old_end <= old.length);
        TB_TEST_REQUIRE(change.begin <= change.new_end && change.new_end <= text.length);
        tb_text_builder_truncate(&replayed, 0);
        tb_text_builder_append(&replayed, tb_text_sub(old, 0, change.begin));
        tb_text_builder_append(&replayed, tb_text_sub(text, change.begin, change.new_end));
        tb_text_builder_append(&replayed, tb_text_sub(old, change.old_end, old.length));
        TB_TEST_REQUIRE(tb_text_equal(tb_text_builder_text(&replayed), text));
        if (!change.changed)
        {
            TB_TEST_REQUIRE(tb_text_equal(old, text));
        }
        tb_text_builder_truncate(&drawn, 0);
        tb_text_builder_append(&drawn, text);
    }

    /* Undo restores the cursor of each edit, and a move is no edit: end on
     * an edit, so that redoing every step comes back to this cursor. */
    type(buffer, "x");
    tb_text_builder_truncate(&replayed, 0);
    tb_text_builder_append(&replayed, tb_edit_buffer_text(buffer));
    const size_t cursor = tb_edit_buffer_cursor(buffer);
    size_t undone = 0;
    while (tb_edit_buffer_undo(buffer))
    {
        expect_sound(buffer);
        undone++;
    }
    TB_TEST_EXPECT_UINT(undone, <=, 64);
    for (size_t step = 0; step < undone; step++)
    {
        TB_TEST_REQUIRE(tb_edit_buffer_redo(buffer));
    }
    TB_TEST_EXPECT(tb_text_equal(tb_edit_buffer_text(buffer), tb_text_builder_text(&replayed)));
    TB_TEST_EXPECT_UINT(tb_edit_buffer_cursor(buffer), ==, cursor);

    tb_text_builder_release(&drawn);
    tb_text_builder_release(&replayed);
    tb_edit_buffer_destroy(buffer);
    TB_TEST_EXPECT_STRING(tracker.first_violation, ==, "none");
    TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
}
