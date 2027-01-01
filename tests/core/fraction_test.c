/* Exact fractions: lowest terms, arithmetic without drift, decimals read
 * exactly, order at the edges of 64 bits, and overflow that is always told. */
#include "badger/fraction.h"
#include "badger/test.h"

#include <stdint.h>

static tb_fraction make(int64_t numerator, int64_t denominator)
{
    tb_fraction fraction = TB_FRACTION_ZERO;
    TB_TEST_REQUIRE(tb_fraction_make(numerator, denominator, &fraction));
    return fraction;
}

static void expect_fraction(tb_fraction actual, int64_t numerator, int64_t denominator)
{
    TB_TEST_EXPECT_INT(actual.numerator, ==, numerator);
    TB_TEST_EXPECT_INT(actual.denominator, ==, denominator);
}

TB_TEST(core_fraction, is_in_lowest_terms)
{
    tb_fraction kept = TB_FRACTION_ZERO;
    expect_fraction(make(6, 8), 3, 4);
    expect_fraction(make(6, -8), -3, 4);
    expect_fraction(make(-6, -8), 3, 4);
    expect_fraction(make(0, -5), 0, 1);
    expect_fraction(make(INT64_MIN, 2), INT64_MIN / 2, 1);
    expect_fraction(make(INT64_MIN, INT64_MIN), 1, 1);
    expect_fraction(make(INT64_MAX, INT64_MAX), 1, 1);
    TB_TEST_EXPECT(!tb_fraction_make(1, 0, &kept));
    TB_TEST_EXPECT(!tb_fraction_make(INT64_MIN, 1, &kept));
    TB_TEST_EXPECT(!tb_fraction_make(1, INT64_MIN, &kept));
    expect_fraction(kept, 0, 1);
}

TB_TEST(core_fraction, adds_subtracts_multiplies_and_divides)
{
    tb_fraction result = TB_FRACTION_ZERO;
    TB_TEST_EXPECT(tb_fraction_add(make(1, 6), make(1, 10), &result));
    expect_fraction(result, 4, 15);
    TB_TEST_EXPECT(tb_fraction_add(make(1, 2), make(-1, 2), &result));
    expect_fraction(result, 0, 1);
    TB_TEST_EXPECT(tb_fraction_subtract(make(1, 3), make(1, 2), &result));
    expect_fraction(result, -1, 6);
    TB_TEST_EXPECT(tb_fraction_multiply(make(2, 3), make(-9, 4), &result));
    expect_fraction(result, -3, 2);
    TB_TEST_EXPECT(tb_fraction_multiply(make(0, 1), make(-9, 4), &result));
    expect_fraction(result, 0, 1);
    TB_TEST_EXPECT(tb_fraction_divide(make(2, 3), make(-4, 9), &result));
    expect_fraction(result, -3, 2);
    TB_TEST_EXPECT(!tb_fraction_divide(make(2, 3), make(0, 1), &result));
    expect_fraction(result, -3, 2);
    /* The output may be an input. */
    TB_TEST_EXPECT(tb_fraction_add(result, result, &result));
    expect_fraction(result, -3, 1);
}

/* A million septuplet notes are a whole number of beats, which floating point would miss. */
TB_TEST(core_fraction, never_drifts)
{
    const tb_fraction note = make(4, 7);
    tb_fraction at = TB_FRACTION_ZERO;
    for (size_t index = 0; index < 1000000; index++)
    {
        TB_TEST_REQUIRE(tb_fraction_add(at, note, &at));
    }
    expect_fraction(at, 4000000, 7);
    TB_TEST_EXPECT(tb_fraction_subtract(at, make(4000000, 7), &at));
    expect_fraction(at, 0, 1);
}

TB_TEST(core_fraction, reads_decimals_exactly)
{
    typedef struct decimal_case
    {
        const char *text;
        int64_t numerator;
        int64_t denominator;
    } decimal_case;
    static const decimal_case right[] = {
        {"0", 0, 1},
        {"-0", 0, 1},
        {"12", 12, 1},
        {"+1.5", 3, 2},
        {"-.25", -1, 4},
        {"5.", 5, 1},
        {"0.1", 1, 10},
        {"007", 7, 1},
        {"1.0000000000000000000000000000", 1, 1},
        {"1.05", 21, 20},
        {"10.0100", 1001, 100},
        {"9223372036854775807", INT64_MAX, 1},
        {"-9223372036854775807", -INT64_MAX, 1},
        {"0.000000000000000001", 1, INT64_C(1000000000000000000)},
    };
    static const char *const wrong[] = {"",
                                        "+",
                                        "-",
                                        ".",
                                        "-.",
                                        "1.2.3",
                                        "1e3",
                                        " 1",
                                        "1 ",
                                        "--1",
                                        "0x1",
                                        "1,5",
                                        "9223372036854775808",
                                        "0.0000000000000000001",
                                        "99999999999999999999"};
    tb_fraction kept = TB_FRACTION_ZERO;
    for (size_t index = 0; index < TB_TEST_COUNT_OF(right); index++)
    {
        tb_fraction read = TB_FRACTION_ZERO;
        TB_TEST_CONTEXT("\"%s\"", right[index].text);
        TB_TEST_EXPECT(tb_fraction_from_text(tb_text_from_cstr(right[index].text), &read));
        expect_fraction(read, right[index].numerator, right[index].denominator);
    }
    for (size_t index = 0; index < TB_TEST_COUNT_OF(wrong); index++)
    {
        TB_TEST_CONTEXT("\"%s\"", wrong[index]);
        TB_TEST_EXPECT(!tb_fraction_from_text(tb_text_from_cstr(wrong[index]), &kept));
    }
    expect_fraction(kept, 0, 1);
}

TB_TEST(core_fraction, compares_whatever_the_size)
{
    TB_TEST_EXPECT_INT(tb_fraction_compare(make(1, 3), make(1, 2)), <, 0);
    TB_TEST_EXPECT_INT(tb_fraction_compare(make(-1, 3), make(-1, 2)), >, 0);
    TB_TEST_EXPECT_INT(tb_fraction_compare(make(-1, 3), make(1, 2)), <, 0);
    TB_TEST_EXPECT_INT(tb_fraction_compare(make(0, 1), make(-1, 9)), >, 0);
    TB_TEST_EXPECT_INT(tb_fraction_compare(make(5, 7), make(5, 7)), ==, 0);
    TB_TEST_EXPECT_INT(tb_fraction_compare(make(3, 1), make(7, 2)), <, 0);
    /* Cross products of these would need 126 bits, and floating point calls them equal. */
    TB_TEST_EXPECT_INT(
        tb_fraction_compare(make(INT64_MAX, INT64_MAX - 1), make(INT64_MAX - 1, INT64_MAX - 2)), <,
        0);
    TB_TEST_EXPECT_INT(
        tb_fraction_compare(make(-INT64_MAX, INT64_MAX - 1), make(1 - INT64_MAX, INT64_MAX - 2)), >,
        0);
}

/* On numbers small enough to check, each operation is what whole numbers say it is. */
TB_TEST(core_fraction, agrees_with_whole_numbers)
{
    for (size_t round = 0; round < 20000; round++)
    {
        const int64_t a = tb_test_random_between(-1000, 1000);
        const int64_t b = tb_test_random_between(1, 1000);
        const int64_t c = tb_test_random_between(-1000, 1000);
        const int64_t d = tb_test_random_between(1, 1000);
        const tb_fraction left = make(a, b);
        const tb_fraction right = make(c, d);
        const tb_fraction sum = make(a * d + c * b, b * d);
        const tb_fraction difference = make(a * d - c * b, b * d);
        const tb_fraction product = make(a * c, b * d);
        const int64_t order = a * d - c * b;
        const int compared = tb_fraction_compare(left, right);
        tb_fraction result = TB_FRACTION_ZERO;
        TB_TEST_CONTEXT("%lld/%lld and %lld/%lld", (long long)a, (long long)b, (long long)c,
                        (long long)d);
        TB_TEST_EXPECT(tb_fraction_add(left, right, &result));
        expect_fraction(result, sum.numerator, sum.denominator);
        TB_TEST_EXPECT(tb_fraction_subtract(left, right, &result));
        expect_fraction(result, difference.numerator, difference.denominator);
        TB_TEST_EXPECT(tb_fraction_multiply(left, right, &result));
        expect_fraction(result, product.numerator, product.denominator);
        TB_TEST_EXPECT((compared < 0) == (order < 0) && (compared > 0) == (order > 0));
    }
}

TB_TEST(core_fraction, tells_of_overflow_and_changes_nothing)
{
    const tb_fraction most = make(INT64_MAX, 1);
    const tb_fraction least = make(1, INT64_MAX);
    tb_fraction result = make(1, 7);
    TB_TEST_EXPECT(!tb_fraction_add(most, make(1, 1), &result));
    TB_TEST_EXPECT(!tb_fraction_add(most, make(1, 2), &result));
    TB_TEST_EXPECT(!tb_fraction_subtract(make(-INT64_MAX, 1), make(1, 1), &result));
    TB_TEST_EXPECT(!tb_fraction_add(least, make(1, INT64_MAX - 1), &result));
    TB_TEST_EXPECT(!tb_fraction_multiply(most, make(2, 1), &result));
    TB_TEST_EXPECT(!tb_fraction_multiply(least, make(1, 2), &result));
    TB_TEST_EXPECT(!tb_fraction_divide(most, make(1, 2), &result));
    expect_fraction(result, 1, 7);
    /* What fits is found, though the factors are large. */
    TB_TEST_EXPECT(tb_fraction_multiply(most, least, &result));
    expect_fraction(result, 1, 1);
    TB_TEST_EXPECT(tb_fraction_add(most, make(-INT64_MAX, 1), &result));
    expect_fraction(result, 0, 1);
}

TB_TEST(core_fraction, becomes_a_floating_point_number)
{
    TB_TEST_EXPECT(tb_fraction_to_double(make(-3, 4)) == -0.75);
    TB_TEST_EXPECT(tb_fraction_to_double(make(0, 1)) == 0.0);
}
