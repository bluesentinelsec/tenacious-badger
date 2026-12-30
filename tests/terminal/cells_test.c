/* badger/cells.h: how many cells characters take in a terminal, and where
 * the characters a user sees as one begin and end. */
#include "badger/cells.h"

#include "badger/test.h"

TB_TEST(terminal_cells, characters_take_zero_one_or_two_cells)
{
    TB_TEST_EXPECT_UINT(tb_cells_of_scalar('a'), ==, 1);
    TB_TEST_EXPECT_UINT(tb_cells_of_scalar(0xE9), ==, 1);
    TB_TEST_EXPECT_UINT(tb_cells_of_scalar(0x65E5), ==, 2);   /* CJK */
    TB_TEST_EXPECT_UINT(tb_cells_of_scalar(0xAC00), ==, 2);   /* Hangul */
    TB_TEST_EXPECT_UINT(tb_cells_of_scalar(0xFF21), ==, 2);   /* fullwidth A */
    TB_TEST_EXPECT_UINT(tb_cells_of_scalar(0x1F600), ==, 2);  /* emoji */
    TB_TEST_EXPECT_UINT(tb_cells_of_scalar(0x3FFFD), ==, 2);  /* the last wide */
    TB_TEST_EXPECT_UINT(tb_cells_of_scalar(0x0301), ==, 0);   /* combining acute */
    TB_TEST_EXPECT_UINT(tb_cells_of_scalar(0x200D), ==, 0);   /* joiner */
    TB_TEST_EXPECT_UINT(tb_cells_of_scalar(0xFE0F), ==, 0);   /* variation selector */
    TB_TEST_EXPECT_UINT(tb_cells_of_scalar(0xE01EF), ==, 0);  /* the last zero */
    TB_TEST_EXPECT_UINT(tb_cells_of_scalar(0x1F1E6), ==, 1);  /* a regional indicator */
    TB_TEST_EXPECT_UINT(tb_cells_of_scalar(0x0007), ==, 0);   /* a control character */
    TB_TEST_EXPECT_UINT(tb_cells_of_scalar(0x0085), ==, 0);   /* a C1 control */
    TB_TEST_EXPECT_UINT(tb_cells_of_scalar(0xD800), ==, 0);   /* no scalar */
    TB_TEST_EXPECT_UINT(tb_cells_of_scalar(0x110000), ==, 0); /* no scalar */
    TB_TEST_EXPECT_UINT(tb_cells_of_scalar(0x10FFFF), ==, 1); /* between the ranges */
    TB_TEST_EXPECT_UINT(tb_cells_of_scalar(0x02FF), ==, 1);   /* before the first zero */
}

/* A grapheme is a character with the marks after it, emoji joined into one,
 * an emoji with its skin tone, or two regional indicators: a flag. */
TB_TEST(terminal_cells, graphemes_hold_what_is_seen_as_one)
{
    static const struct
    {
        const char *text;
        size_t length;
        size_t next;
        unsigned cells;
    } rows[] = {
        {"ab", 2, 1, 1},
        {"e\xCC\x81x", 4, 3, 1},
        {"\xE6\x97\xA5x", 4, 3, 2},
        {"\xF0\x9F\x87\xAB\xF0\x9F\x87\xB7x", 9, 8, 2},
        {"\xF0\x9F\x87\xABx", 5, 4, 1},
        {"\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBDx", 9, 8, 2},
        {"\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9x", 12, 11, 2},
        {"\xE2\x9D\xA4\xEF\xB8\x8Fx", 7, 6, 1},
        {"\x80x", 2, 1, 1},
        {"\x01\xCC\x81", 3, 1, 0},
        {"\x7F\xCC\x81", 3, 1, 0},
    };
    for (size_t index = 0; index < TB_TEST_COUNT_OF(rows); index++)
    {
        size_t next = 0;
        TB_TEST_CONTEXT("row %zu", index);
        TB_TEST_EXPECT_UINT(tb_cells_next_grapheme(rows[index].text, rows[index].length, 0, &next),
                            ==, rows[index].cells);
        TB_TEST_EXPECT_UINT(next, ==, rows[index].next);
        TB_TEST_EXPECT_UINT(
            tb_cells_previous_grapheme(rows[index].text, rows[index].length, rows[index].next), ==,
            0);
    }
}

TB_TEST(terminal_cells, the_end_and_the_start)
{
    size_t next = 7;
    TB_TEST_EXPECT_UINT(tb_cells_next_grapheme("ab", 2, 2, &next), ==, 0);
    TB_TEST_EXPECT_UINT(next, ==, 2);
    TB_TEST_EXPECT_UINT(tb_cells_next_grapheme(NULL, 0, 0, &next), ==, 0);
    TB_TEST_EXPECT_UINT(tb_cells_previous_grapheme("ab", 2, 0), ==, 0);
    TB_TEST_EXPECT_UINT(tb_cells_previous_grapheme("ae\xCC\x81", 4, 4), ==, 1);
    TB_TEST_EXPECT_UINT(tb_cells_previous_grapheme("ae\xCC\x81", 4, 2), ==, 1);
}

TB_TEST(terminal_cells, a_text_takes_its_graphemes_cells)
{
    TB_TEST_EXPECT_UINT(tb_cells_of_text("\xE6\x97\xA5\xE6\x9C\xAC"
                                         "a",
                                         7),
                        ==, 5);
    TB_TEST_EXPECT_UINT(tb_cells_of_text("e\xCC\x81", 3), ==, 1);
    TB_TEST_EXPECT_UINT(tb_cells_of_text(NULL, 0), ==, 0);
}
