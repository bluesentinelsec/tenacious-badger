// A file named _test.cpp holds tests: it is found, and never ships.
#include "words/words.h"

#include "badger/test.h"

TB_TEST(words, are_parted_by_spaces_and_lines)
{
    TB_TEST_EXPECT_UINT(count_words("  one two\n\nthree "), ==, 3);
}

TB_TEST(words, are_none_in_an_empty_text)
{
    TB_TEST_EXPECT_UINT(count_words(""), ==, 0);
    TB_TEST_EXPECT_UINT(count_words(" \n"), ==, 0);
}
