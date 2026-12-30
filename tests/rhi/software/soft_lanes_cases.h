/* What each operation on four lanes gives, for whichever kernel the file that
 * includes this was built with, each a function that file's case of the name calls. */
#include "soft_lanes.h"

#include "badger/test.h"

#include <math.h>

#define WORDS 12

/* Words that conversions, comparisons and shifts are hard on. */
static const uint32_t hard_words[WORDS] = {0u,          1u,          2u,          31u,
                                           32u,         0x7fffffffu, 0x80000000u, 0xffffffffu,
                                           0xfffffff9u, 0x12345678u, 7u,          0xffffu};
static const float hard_numbers[WORDS] = {0.0f,         0.5f,    1.5f,       2.5f,
                                          -0.5f,        -1.5f,   -2.5f,      1.0e9f,
                                          -16777217.0f, 3.0e-5f, 8388607.5f, 100.75f};

typedef tb_lanes (*lanes_of_one)(tb_lanes);
typedef tb_lanes (*lanes_of_two)(tb_lanes, tb_lanes);
typedef uint32_t (*words_of_two)(uint32_t, uint32_t);
typedef double (*number_of_one)(double);

static uint32_t bits_of(float number)
{
    uint32_t bits = 0;

    memcpy(&bits, &number, sizeof(bits));
    return bits;
}

static float number_of(uint32_t bits)
{
    float number = 0.0f;

    memcpy(&number, &bits, sizeof(number));
    return number;
}

static uint32_t yes(bool is)
{
    return is ? UINT32_MAX : 0u;
}

static uint32_t word_add(uint32_t a, uint32_t b)
{
    return a + b;
}
static uint32_t word_sub(uint32_t a, uint32_t b)
{
    return a - b;
}
static uint32_t word_mul(uint32_t a, uint32_t b)
{
    return a * b;
}
static uint32_t word_and(uint32_t a, uint32_t b)
{
    return a & b;
}
static uint32_t word_or(uint32_t a, uint32_t b)
{
    return a | b;
}
static uint32_t word_xor(uint32_t a, uint32_t b)
{
    return a ^ b;
}
static uint32_t word_eq(uint32_t a, uint32_t b)
{
    return yes(a == b);
}
static uint32_t word_ne(uint32_t a, uint32_t b)
{
    return yes(a != b);
}
static uint32_t word_lt_i(uint32_t a, uint32_t b)
{
    return yes((int32_t)a < (int32_t)b);
}
static uint32_t word_lt_u(uint32_t a, uint32_t b)
{
    return yes(a < b);
}
static uint32_t word_min_i(uint32_t a, uint32_t b)
{
    return (int32_t)a < (int32_t)b ? a : b;
}
static uint32_t word_max_i(uint32_t a, uint32_t b)
{
    return (int32_t)a > (int32_t)b ? a : b;
}
static uint32_t word_min_u(uint32_t a, uint32_t b)
{
    return a < b ? a : b;
}
static uint32_t word_max_u(uint32_t a, uint32_t b)
{
    return a > b ? a : b;
}
static uint32_t word_div_u(uint32_t a, uint32_t b)
{
    return b == 0 ? UINT32_MAX : a / b;
}
static uint32_t word_rem_u(uint32_t a, uint32_t b)
{
    return b == 0 ? UINT32_MAX : a % b;
}
static uint32_t word_div_i(uint32_t a, uint32_t b)
{
    return b == 0 ? UINT32_MAX : (uint32_t)((int64_t)(int32_t)a / (int32_t)b);
}
static uint32_t word_rem_i(uint32_t a, uint32_t b)
{
    return b == 0 ? UINT32_MAX : (uint32_t)((int64_t)(int32_t)a % (int32_t)b);
}
static uint32_t word_left(uint32_t a, uint32_t b)
{
    return a << (b & 31u);
}
static uint32_t word_right_u(uint32_t a, uint32_t b)
{
    return a >> (b & 31u);
}
static uint32_t word_right_i(uint32_t a, uint32_t b)
{
    const uint64_t wide = (uint64_t)(int64_t)(int32_t)a;

    return (uint32_t)(wide >> (b & 31u));
}

/* Every pair of the hard words, four at a time. */
static void check_words(const char *name, lanes_of_two does, words_of_two expected)
{
    for (size_t first = 0; first < WORDS; first++)
    {
        for (size_t second = 0; second < WORDS; second += 4)
        {
            uint32_t made[4] = {0};
            tb_lanes_store(
                made, does(tb_lanes_bits(hard_words[first]), tb_lanes_load(&hard_words[second])));
            for (size_t lane = 0; lane < 4; lane++)
            {
                const uint32_t with = hard_words[second + lane];
                TB_TEST_CONTEXT("%s of %u and %u", name, hard_words[first], with);
                TB_TEST_EXPECT_UINT(made[lane], ==, expected(hard_words[first], with));
            }
        }
    }
}

static void check_integers_are_those_of_words(void)
{
    check_words("add", tb_lanes_add_i, word_add);
    check_words("sub", tb_lanes_sub_i, word_sub);
    check_words("mul", tb_lanes_mul_i, word_mul);
    check_words("and", tb_lanes_and, word_and);
    check_words("or", tb_lanes_or, word_or);
    check_words("xor", tb_lanes_xor, word_xor);
    check_words("eq", tb_lanes_eq_i, word_eq);
    check_words("ne", tb_lanes_ne_i, word_ne);
    check_words("lt_i", tb_lanes_lt_i, word_lt_i);
    check_words("lt_u", tb_lanes_lt_u, word_lt_u);
    check_words("min_i", tb_lanes_min_i, word_min_i);
    check_words("max_i", tb_lanes_max_i, word_max_i);
    check_words("min_u", tb_lanes_min_u, word_min_u);
    check_words("max_u", tb_lanes_max_u, word_max_u);
    check_words("div_i", tb_lanes_div_i, word_div_i);
    check_words("div_u", tb_lanes_div_u, word_div_u);
    check_words("rem_i", tb_lanes_rem_i, word_rem_i);
    check_words("rem_u", tb_lanes_rem_u, word_rem_u);
    check_words("shift_left", tb_lanes_shift_left, word_left);
    check_words("shift_right_u", tb_lanes_shift_right_u, word_right_u);
    check_words("shift_right_i", tb_lanes_shift_right_i, word_right_i);
}

static void check_bits_are_found_and_counted(void)
{
    static const uint32_t words[4] = {0u, 1u, 0x80000000u, 0x00f0u};
    uint32_t first[4] = {0};
    uint32_t count[4] = {0};
    uint32_t size[4] = {0};

    tb_lanes_store(first, tb_lanes_first_bit(tb_lanes_load(words)));
    tb_lanes_store(count, tb_lanes_count_bits(tb_lanes_load(words)));
    tb_lanes_store(size, tb_lanes_abs_i(tb_lanes_bits(0xfffffff9u)));
    TB_TEST_EXPECT_UINT(first[0], ==, UINT32_MAX);
    TB_TEST_EXPECT_UINT(first[1], ==, 0u);
    TB_TEST_EXPECT_UINT(first[2], ==, 31u);
    TB_TEST_EXPECT_UINT(first[3], ==, 4u);
    TB_TEST_EXPECT_UINT(count[0], ==, 0u);
    TB_TEST_EXPECT_UINT(count[2], ==, 1u);
    TB_TEST_EXPECT_UINT(count[3], ==, 4u);
    TB_TEST_EXPECT_UINT(size[0], ==, 7u);
    tb_lanes_store(size, tb_lanes_abs_u(tb_lanes_bits(0xfffffff9u)));
    TB_TEST_EXPECT_UINT(size[0], ==, 0xfffffff9u);
}

static uint32_t float_add(uint32_t a, uint32_t b)
{
    return bits_of(number_of(a) + number_of(b));
}
static uint32_t float_sub(uint32_t a, uint32_t b)
{
    return bits_of(number_of(a) - number_of(b));
}
static uint32_t float_mul(uint32_t a, uint32_t b)
{
    return bits_of(number_of(a) * number_of(b));
}
static uint32_t float_min(uint32_t a, uint32_t b)
{
    return number_of(a) < number_of(b) ? a : b;
}
static uint32_t float_max(uint32_t a, uint32_t b)
{
    return number_of(a) > number_of(b) ? a : b;
}
static uint32_t float_eq(uint32_t a, uint32_t b)
{
    return yes(number_of(a) == number_of(b));
}
static uint32_t float_ne(uint32_t a, uint32_t b)
{
    return yes(number_of(a) != number_of(b));
}
static uint32_t float_lt(uint32_t a, uint32_t b)
{
    return yes(number_of(a) < number_of(b));
}
static uint32_t float_le(uint32_t a, uint32_t b)
{
    return yes(number_of(a) <= number_of(b));
}

static void check_numbers(const char *name, lanes_of_two does, words_of_two expected)
{
    for (size_t first = 0; first < WORDS; first++)
    {
        for (size_t second = 0; second < WORDS; second += 4)
        {
            uint32_t with[4] = {0};
            uint32_t made[4] = {0};
            memcpy(with, &hard_numbers[second], sizeof(with));
            tb_lanes_store(made, does(tb_lanes_number(hard_numbers[first]), tb_lanes_load(with)));
            for (size_t lane = 0; lane < 4; lane++)
            {
                TB_TEST_CONTEXT("%s of %g and %g", name, (double)hard_numbers[first],
                                (double)hard_numbers[second + lane]);
                TB_TEST_EXPECT_UINT(made[lane], ==,
                                    expected(bits_of(hard_numbers[first]), with[lane]));
            }
        }
    }
}

static void check_floats_are_exact_where_the_standard_says(void)
{
    check_numbers("add", tb_lanes_add_f, float_add);
    check_numbers("sub", tb_lanes_sub_f, float_sub);
    check_numbers("mul", tb_lanes_mul_f, float_mul);
    check_numbers("min", tb_lanes_min_f, float_min);
    check_numbers("max", tb_lanes_max_f, float_max);
    check_numbers("eq", tb_lanes_eq_f, float_eq);
    check_numbers("ne", tb_lanes_ne_f, float_ne);
    check_numbers("lt", tb_lanes_lt_f, float_lt);
    check_numbers("le", tb_lanes_le_f, float_le);
}

/* A function of one number against the C library's, from `first`, in steps. */
static void check_close(const char *name, lanes_of_one does, number_of_one expected, float first,
                        float step, double most_apart, double most_share)
{
    for (int index = 0; index < 256; index++)
    {
        const float at = first + step * (float)index;
        const double wanted = expected((double)at);
        uint32_t made[4] = {0};
        tb_lanes_store(made, does(tb_lanes_number(at)));
        TB_TEST_CONTEXT("%s of %g", name, (double)at);
        TB_TEST_EXPECT_FLOAT_NEAR((double)number_of(made[0]), wanted,
                                  most_apart + most_share * fabs(wanted));
        TB_TEST_EXPECT_UINT(made[0], ==, made[3]);
    }
}

static double one_over(double a)
{
    return 1.0 / a;
}
static double one_over_root(double a)
{
    return 1.0 / sqrt(a);
}
static double less_floor(double a)
{
    return a - floor(a);
}
static double negative(double a)
{
    return -a;
}

static void check_functions_are_close_to_the_c_library(void)
{
    check_close("sqrt", tb_lanes_sqrt_f, sqrt, 0.0f, 3.7f, 0.0, 2.0e-7);
    check_close("rsqrt", tb_lanes_rsqrt_f, one_over_root, 0.01f, 3.7f, 0.0, 1.0e-5);
    check_close("rcp", tb_lanes_rcp_f, one_over, 0.01f, 3.7f, 0.0, 2.0e-7);
    check_close("exp2", tb_lanes_exp2_f, exp2, -20.0f, 0.21f, 0.0, 4.0e-6);
    check_close("exp", tb_lanes_exp_f, exp, -10.0f, 0.13f, 0.0, 1.0e-5);
    check_close("log2", tb_lanes_log2_f, log2, 0.0001f, 1.37f, 2.0e-6, 1.0e-6);
    check_close("log", tb_lanes_log_f, log, 0.0001f, 1.37f, 2.0e-6, 1.0e-6);
    check_close("sin", tb_lanes_sin_f, sin, -20.0f, 0.171f, 4.0e-6, 0.0);
    check_close("cos", tb_lanes_cos_f, cos, -20.0f, 0.171f, 4.0e-6, 0.0);
    check_close("tan", tb_lanes_tan_f, tan, -1.4f, 0.0109f, 1.0e-5, 1.0e-4);
    check_close("atan", tb_lanes_atan_f, atan, -12.0f, 0.093f, 2.0e-6, 0.0);
    check_close("asin", tb_lanes_asin_f, asin, -1.0f, 0.0078125f, 1.0e-5, 0.0);
    check_close("acos", tb_lanes_acos_f, acos, -1.0f, 0.0078125f, 1.0e-5, 0.0);
    check_close("abs", tb_lanes_abs_f, fabs, -12.0f, 0.093f, 0.0, 0.0);
    check_close("neg", tb_lanes_neg_f, negative, -12.0f, 0.093f, 0.0, 0.0);
    check_close("frac", tb_lanes_frac_f, less_floor, -12.0f, 0.093f, 1.0e-6, 0.0);
    check_close("floor", tb_lanes_floor_f, floor, -12.0f, 0.25f, 0.0, 0.0);
    check_close("ceil", tb_lanes_ceil_f, ceil, -12.0f, 0.25f, 0.0, 0.0);
    check_close("trunc", tb_lanes_trunc_f, trunc, -12.0f, 0.25f, 0.0, 0.0);
    check_close("round", tb_lanes_round_f, nearbyint, -12.0f, 0.25f, 0.0, 0.0);
    /* Past the numbers that have fractions, all are the number. */
    check_close("floor", tb_lanes_floor_f, floor, 8388600.0f, 1.0e7f, 0.0, 0.0);
}

static float lane_of(tb_lanes a, int lane)
{
    uint32_t words[4] = {0};

    tb_lanes_store(words, a);
    return number_of(words[lane]);
}

static void check_the_ends_of_functions_are_what_hlsl_gives(void)
{
    const tb_lanes zero = tb_lanes_bits(0u);
    const tb_lanes one = tb_lanes_number(1.0f);

    TB_TEST_EXPECT(isinf(lane_of(tb_lanes_log2_f(zero), 0)));
    TB_TEST_EXPECT(isnan(lane_of(tb_lanes_log2_f(tb_lanes_number(-1.0f)), 0)));
    TB_TEST_EXPECT_FLOAT((double)lane_of(tb_lanes_exp2_f(tb_lanes_number(-1000.0f)), 0), ==, 0.0);
    TB_TEST_EXPECT_FLOAT((double)lane_of(tb_lanes_pow_f(zero, tb_lanes_number(2.0f)), 0), ==, 0.0);
    TB_TEST_EXPECT_FLOAT_NEAR(
        (double)lane_of(tb_lanes_pow_f(tb_lanes_number(3.0f), tb_lanes_number(2.5f)), 0),
        pow(3.0, 2.5), 1.0e-4);
    TB_TEST_EXPECT_FLOAT((double)lane_of(tb_lanes_atan2_f(zero, zero), 0), ==, 0.0);
    TB_TEST_EXPECT_FLOAT_NEAR((double)lane_of(tb_lanes_atan2_f(one, tb_lanes_neg_f(one)), 0),
                              atan2(1.0, -1.0), 1.0e-6);
    TB_TEST_EXPECT_FLOAT_NEAR(
        (double)lane_of(tb_lanes_atan2_f(tb_lanes_neg_f(one), tb_lanes_number(-3.0f)), 0),
        atan2(-1.0, -3.0), 1.0e-6);
    TB_TEST_EXPECT_FLOAT_NEAR(
        (double)lane_of(tb_lanes_rem_f(tb_lanes_number(-7.5f), tb_lanes_number(2.0f)), 0), -1.5,
        1.0e-6);
}

static void check_numbers_become_integers_and_back(void)
{
    static const float numbers[4] = {-2.75f, 2.5f, 3.5f, 1.0e6f};
    static const uint32_t large[4] = {0u, 0x80000001u, 0xffffff00u, 5u};
    uint32_t bits[4] = {0};
    uint32_t made[4] = {0};

    memcpy(bits, numbers, sizeof(bits));
    tb_lanes_store(made, tb_lanes_f_to_i(tb_lanes_load(bits)));
    TB_TEST_EXPECT_UINT(made[0], ==, 0xfffffffeu);
    TB_TEST_EXPECT_UINT(made[1], ==, 2u);
    TB_TEST_EXPECT_UINT(made[3], ==, 1000000u);
    tb_lanes_store(made, tb_lanes_nearest_i(tb_lanes_load(bits)));
    TB_TEST_EXPECT_UINT(made[0], ==, 0xfffffffdu);
    TB_TEST_EXPECT_UINT(made[1], ==, 2u);
    TB_TEST_EXPECT_UINT(made[2], ==, 4u);
    const tb_lanes as_floats = tb_lanes_u_to_f(tb_lanes_load(large));
    TB_TEST_EXPECT_FLOAT((double)lane_of(as_floats, 0), ==, 0.0);
    TB_TEST_EXPECT_FLOAT((double)lane_of(as_floats, 1), ==, 2147483648.0);
    TB_TEST_EXPECT_FLOAT((double)lane_of(as_floats, 2), ==, 4294967040.0);
    tb_lanes_store(made, tb_lanes_f_to_u(as_floats));
    TB_TEST_EXPECT_UINT(made[1], ==, 0x80000000u);
    TB_TEST_EXPECT_UINT(made[2], ==, 0xffffff00u);
    TB_TEST_EXPECT_UINT(made[3], ==, 5u);
    TB_TEST_EXPECT_FLOAT((double)lane_of(tb_lanes_i_to_f(tb_lanes_bits(0xfffffff9u)), 2), ==, -7.0);
}

static void check_lanes_are_chosen_moved_and_compared_apart(void)
{
    static const uint32_t mask_words[4] = {UINT32_MAX, 0u, UINT32_MAX, 0u};
    static const uint32_t index_words[4] = {0u, 2u, 1u, 99u};
    static const uint32_t rows_words[4][4] = {
        {0u, 1u, 2u, 3u}, {4u, 5u, 6u, 7u}, {8u, 9u, 10u, 11u}, {12u, 13u, 14u, 15u}};
    static const float quad[4] = {1.0f, 2.0f, 5.0f, 9.0f};
    const tb_lanes mask = tb_lanes_load(mask_words);
    tb_lanes rows[4] = {tb_lanes_load(rows_words[0]), tb_lanes_load(rows_words[1]),
                        tb_lanes_load(rows_words[2]), tb_lanes_load(rows_words[3])};
    uint32_t bits[4] = {0};
    uint32_t made[4] = {0};

    TB_TEST_EXPECT_UINT(tb_lanes_set(mask), ==, 5u);
    TB_TEST_EXPECT(tb_lanes_any(mask));
    TB_TEST_EXPECT(!tb_lanes_any(tb_lanes_bits(0u)));
    TB_TEST_EXPECT_UINT(tb_lanes_set(tb_lanes_not(mask)), ==, 10u);
    tb_lanes_store(made, tb_lanes_select(mask, rows[0], rows[1]));
    TB_TEST_EXPECT_UINT(made[0], ==, 0u);
    TB_TEST_EXPECT_UINT(made[1], ==, 5u);
    TB_TEST_EXPECT_UINT(made[2], ==, 2u);
    TB_TEST_EXPECT_UINT(made[3], ==, 7u);
    /* An index past the end is the last. */
    tb_lanes_store(made, tb_lanes_pick(rows, 3, tb_lanes_load(index_words)));
    TB_TEST_EXPECT_UINT(made[0], ==, 0u);
    TB_TEST_EXPECT_UINT(made[1], ==, 9u);
    TB_TEST_EXPECT_UINT(made[2], ==, 6u);
    TB_TEST_EXPECT_UINT(made[3], ==, 11u);
    tb_lanes_store(made, tb_lanes_left_by(rows[1], 4));
    TB_TEST_EXPECT_UINT(made[3], ==, 7u << 4);
    tb_lanes_store(made, tb_lanes_right_by(tb_lanes_bits(0x80000000u), 31));
    TB_TEST_EXPECT_UINT(made[3], ==, 1u);
    tb_lanes_transpose(rows);
    tb_lanes_store(made, rows[1]);
    TB_TEST_EXPECT_UINT(made[0], ==, 1u);
    TB_TEST_EXPECT_UINT(made[3], ==, 13u);
    tb_lanes_put(rows, 4, tb_lanes_load(index_words), mask, tb_lanes_bits(77u));
    tb_lanes_store(made, rows[0]);
    TB_TEST_EXPECT_UINT(made[0], ==, 77u);
    TB_TEST_EXPECT_UINT(made[1], ==, 4u);
    tb_lanes_store(made, rows[1]);
    TB_TEST_EXPECT_UINT(made[2], ==, 77u);
    memcpy(bits, quad, sizeof(bits));
    const tb_lanes across = tb_lanes_ddx_f(tb_lanes_load(bits));
    const tb_lanes down = tb_lanes_ddy_f(tb_lanes_load(bits));
    TB_TEST_EXPECT_FLOAT((double)lane_of(across, 1), ==, 1.0);
    TB_TEST_EXPECT_FLOAT((double)lane_of(across, 2), ==, 4.0);
    TB_TEST_EXPECT_FLOAT((double)lane_of(down, 0), ==, 4.0);
    TB_TEST_EXPECT_FLOAT((double)lane_of(down, 3), ==, 7.0);
}
