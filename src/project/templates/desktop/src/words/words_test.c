/* A file named _test.c holds tests: it is found, and never ships. */
#include "words/words.h"

#include "badger/test.h"

TB_TEST(words, are_parted_by_spaces_and_lines)
{
    static const char text[] = "  one two\n\nthree ";

    TB_TEST_EXPECT_UINT(words_count(text, sizeof(text) - 1), ==, 3);
}

TB_TEST(words, are_none_in_an_empty_text)
{
    TB_TEST_EXPECT_UINT(words_count("", 0), ==, 0);
    TB_TEST_EXPECT_UINT(words_count(" \n", 2), ==, 0);
}
