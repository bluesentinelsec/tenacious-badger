/* The SIMD kernel of UTF-8 validation (core/utf8_kernels.h) may stop short
 * of the end of a text, but must never take an ill-formed byte for a valid
 * one, and must stop at the start of a character, since the scalar walk goes
 * on from there. utf8_test.c holds the public functions to a byte-at-a-time
 * decode; this file holds the kernel the build chose to its own contract,
 * directly, so that a kernel that stops too early everywhere, which the
 * public functions would hide, is caught too. */
#include "badger/str.h"
#include "badger/utf8.h"
#include "core/utf8_kernels.h"

#include "badger/test.h"

#include <stdint.h>
#include <string.h>

enum
{
    TEXT_LIMIT = 300,
    ROUND_COUNT = 20000,
    /* How far before the end of a valid text a kernel may stop: the last
     * block of 16 it could not take whole, and the character that began in
     * the block before it. */
    TAIL_ALLOWANCE = 16 + 3
};

/* Where a text stops being well-formed, by tb_utf8_validate(). */
static size_t first_error(const char *bytes, size_t length)
{
    size_t error = 0;

    (void)tb_utf8_validate(bytes, length, &error);
    return error;
}

/* Fills `bytes` with whole characters of one to four bytes, from a fixed list
 * that covers each limit of table 3-7, and returns how many it wrote. */
static size_t fill_with_characters(char *bytes, size_t capacity)
{
    static const char *const pieces[] = {"a",
                                         "~",
                                         "\x7F",
                                         "\xC2\x80",
                                         "\xDF\xBF",
                                         "\xE0\xA0\x80",
                                         "\xE6\xBC\xA2",
                                         "\xED\x9F\xBF",
                                         "\xEE\x80\x80",
                                         "\xEF\xBF\xBF",
                                         "\xF0\x90\x80\x80",
                                         "\xF3\xBF\xBF\xBF",
                                         "\xF4\x8F\xBF\xBF"};
    const size_t target = (size_t)tb_test_random_below(capacity + 1);
    size_t length = 0;

    while (length < target)
    {
        const char *const piece = pieces[tb_test_random_below(sizeof(pieces) / sizeof(pieces[0]))];
        const size_t piece_length = tb_str_length(piece);

        if (length + piece_length > capacity)
        {
            break;
        }
        memcpy(bytes + length, piece, piece_length);
        length += piece_length;
    }
    return length;
}

TB_TEST(core_utf8_kernels, the_build_names_the_kernel_it_chose)
{
    TB_TEST_EXPECT(tb_str_equal(tb_utf8_kernel_name, "sse2") ||
                   tb_str_equal(tb_utf8_kernel_name, "neon") ||
                   tb_str_equal(tb_utf8_kernel_name, "portable"));
}

TB_TEST(core_utf8_kernels, nothing_is_checked_in_an_empty_text)
{
    TB_TEST_EXPECT_UINT(tb_utf8_kernel_valid_prefix(NULL, 0), ==, 0);
}

TB_TEST(core_utf8_kernels, the_prefix_is_valid_ends_at_a_character_and_reaches_near_the_end)
{
    for (size_t round = 0; round < ROUND_COUNT; round++)
    {
        char bytes[TEXT_LIMIT] = {0};
        size_t length = fill_with_characters(bytes, sizeof(bytes));
        const bool mutated = round % 2 == 1 && length > 0;
        size_t prefix = 0;
        size_t error = 0;
        size_t boundary = SIZE_MAX;

        if (mutated)
        {
            bytes[tb_test_random_below(length)] = (char)tb_test_random_below(256);
        }
        prefix = tb_utf8_kernel_valid_prefix(bytes, length);
        error = first_error(bytes, length);
        TB_TEST_CONTEXT("round %zu, %zu bytes, prefix %zu, error %zu", round, length, prefix,
                        error);
        /* Never past the first error, and never inside a character. */
        TB_TEST_REQUIRE_UINT(prefix, <=, error);
        TB_TEST_REQUIRE(tb_utf8_boundary(bytes, length, prefix, &boundary));
        TB_TEST_REQUIRE_UINT(boundary, ==, prefix);
        /* A kernel other than the portable one does its share: of a valid
         * text, all but its tail. */
        if (!tb_str_equal(tb_utf8_kernel_name, "portable") && error == length &&
            length > TAIL_ALLOWANCE)
        {
            TB_TEST_REQUIRE_UINT(prefix, >=, length - TAIL_ALLOWANCE);
        }
    }
}
