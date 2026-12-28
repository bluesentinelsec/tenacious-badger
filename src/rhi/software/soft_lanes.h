/* Four lanes of 32 bits, which the software renderer's shaders compute with: a
 * quad of two by two pixels, the first two above the last two, or four vertices.
 *
 * A lane is a float, an integer or a bool, and which one is the operation's to
 * say: `_f`, `_i` and `_u` end the names of those that differ. A bool is all
 * ones or all zeros, so that it selects. The build chooses the kernel, the
 * basic operations of one kind of processor (lanes/), and what is here is
 * written with those, so it is the same on each.
 *
 * What HLSL leaves undefined is not undefined here: an integer divided by zero
 * is all ones, a shift is by the low 5 bits, and an array is read and written
 * within its length. */
#ifndef TB_SOFT_LANES_H
#define TB_SOFT_LANES_H

#include "soft_lanes_kernel.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/* Four values of each lane: a color, or what a load of four words gives. */
typedef struct tb_lanes4
{
    tb_lanes part[4];
} tb_lanes4;

/* A number, the same in each lane. */
static TB_SOFT_INLINE tb_lanes tb_lanes_number(float number)
{
    uint32_t bits = 0;

    memcpy(&bits, &number, sizeof(bits));
    return tb_lanes_bits(bits);
}

/* ---------------------------------------------------------------------------
 * Bools and comparisons.
 * ------------------------------------------------------------------------- */

static TB_SOFT_INLINE tb_lanes tb_lanes_not(tb_lanes a)
{
    return tb_lanes_xor(a, tb_lanes_bits(UINT32_MAX));
}

/* Whether any lane is true. */
static TB_SOFT_INLINE bool tb_lanes_any(tb_lanes mask)
{
    return tb_lanes_set(mask) != 0;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_ne_f(tb_lanes a, tb_lanes b)
{
    return tb_lanes_not(tb_lanes_eq_f(a, b));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_ne_i(tb_lanes a, tb_lanes b)
{
    return tb_lanes_not(tb_lanes_eq_i(a, b));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_lt_u(tb_lanes a, tb_lanes b)
{
    const tb_lanes top = tb_lanes_bits(0x80000000u);

    return tb_lanes_lt_i(tb_lanes_xor(a, top), tb_lanes_xor(b, top));
}

/* ---------------------------------------------------------------------------
 * Integers.
 * ------------------------------------------------------------------------- */

static TB_SOFT_INLINE tb_lanes tb_lanes_min_i(tb_lanes a, tb_lanes b)
{
    return tb_lanes_select(tb_lanes_lt_i(a, b), a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_max_i(tb_lanes a, tb_lanes b)
{
    return tb_lanes_select(tb_lanes_lt_i(b, a), a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_min_u(tb_lanes a, tb_lanes b)
{
    return tb_lanes_select(tb_lanes_lt_u(a, b), a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_max_u(tb_lanes a, tb_lanes b)
{
    return tb_lanes_select(tb_lanes_lt_u(b, a), a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_abs_i(tb_lanes a)
{
    return tb_lanes_max_i(a, tb_lanes_sub_i(tb_lanes_bits(0u), a));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_abs_u(tb_lanes a)
{
    return a;
}

/* What an operation on two words gives, lane by lane. */
static TB_SOFT_INLINE tb_lanes tb_lanes_each(uint32_t (*does)(uint32_t, uint32_t), tb_lanes a,
                                             tb_lanes b)
{
    uint32_t left[4] = {0};
    uint32_t right[4] = {0};

    tb_lanes_store(left, a);
    tb_lanes_store(right, b);
    for (int index = 0; index < 4; index++)
    {
        left[index] = does(left[index], right[index]);
    }
    return tb_lanes_load(left);
}

static TB_SOFT_INLINE uint32_t tb_lane_div_u(uint32_t a, uint32_t b)
{
    return b == 0 ? UINT32_MAX : a / b;
}

static TB_SOFT_INLINE uint32_t tb_lane_rem_u(uint32_t a, uint32_t b)
{
    return b == 0 ? UINT32_MAX : a % b;
}

/* How far from zero a signed word is, without overflow. */
static TB_SOFT_INLINE uint32_t tb_lane_size(uint32_t a)
{
    return (a >> 31) != 0 ? 0u - a : a;
}

static TB_SOFT_INLINE uint32_t tb_lane_div_i(uint32_t a, uint32_t b)
{
    const uint32_t size = tb_lane_div_u(tb_lane_size(a), tb_lane_size(b));

    return b != 0 && ((a ^ b) >> 31) != 0 ? 0u - size : size;
}

static TB_SOFT_INLINE uint32_t tb_lane_rem_i(uint32_t a, uint32_t b)
{
    const uint32_t size = tb_lane_rem_u(tb_lane_size(a), tb_lane_size(b));

    return b != 0 && (a >> 31) != 0 ? 0u - size : size;
}

static TB_SOFT_INLINE uint32_t tb_lane_shift_left(uint32_t a, uint32_t b)
{
    return a << (b & 31u);
}

static TB_SOFT_INLINE uint32_t tb_lane_shift_right_u(uint32_t a, uint32_t b)
{
    return a >> (b & 31u);
}

static TB_SOFT_INLINE uint32_t tb_lane_shift_right_i(uint32_t a, uint32_t b)
{
    const uint32_t sign = 0u - (a >> 31);

    return ((a ^ sign) >> (b & 31u)) ^ sign;
}

static TB_SOFT_INLINE uint32_t tb_lane_first_bit(uint32_t a, uint32_t b)
{
    uint32_t at = 0;

    (void)b;
    if (a == 0)
    {
        return UINT32_MAX;
    }
    while (((a >> at) & 1u) == 0)
    {
        at++;
    }
    return at;
}

static TB_SOFT_INLINE uint32_t tb_lane_count_bits(uint32_t a, uint32_t b)
{
    uint32_t count = 0;

    (void)b;
    for (; a != 0; a &= a - 1u)
    {
        count++;
    }
    return count;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_div_u(tb_lanes a, tb_lanes b)
{
    return tb_lanes_each(tb_lane_div_u, a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_rem_u(tb_lanes a, tb_lanes b)
{
    return tb_lanes_each(tb_lane_rem_u, a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_div_i(tb_lanes a, tb_lanes b)
{
    return tb_lanes_each(tb_lane_div_i, a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_rem_i(tb_lanes a, tb_lanes b)
{
    return tb_lanes_each(tb_lane_rem_i, a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_shift_left(tb_lanes a, tb_lanes b)
{
    return tb_lanes_each(tb_lane_shift_left, a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_shift_right_u(tb_lanes a, tb_lanes b)
{
    return tb_lanes_each(tb_lane_shift_right_u, a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_shift_right_i(tb_lanes a, tb_lanes b)
{
    return tb_lanes_each(tb_lane_shift_right_i, a, b);
}

/* The lowest bit set, from 0; all ones where none is. */
static TB_SOFT_INLINE tb_lanes tb_lanes_first_bit(tb_lanes a)
{
    return tb_lanes_each(tb_lane_first_bit, a, a);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_count_bits(tb_lanes a)
{
    return tb_lanes_each(tb_lane_count_bits, a, a);
}

/* ---------------------------------------------------------------------------
 * Floats.
 * ------------------------------------------------------------------------- */

static TB_SOFT_INLINE tb_lanes tb_lanes_neg_f(tb_lanes a)
{
    return tb_lanes_xor(a, tb_lanes_bits(0x80000000u));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_abs_f(tb_lanes a)
{
    return tb_lanes_and(a, tb_lanes_bits(0x7fffffffu));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_rcp_f(tb_lanes a)
{
    return tb_lanes_div_f(tb_lanes_number(1.0f), a);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_u_to_f(tb_lanes a)
{
    /* In halves, which signed conversions hold. */
    const tb_lanes high = tb_lanes_i_to_f(tb_lanes_right_by(a, 16));
    const tb_lanes low = tb_lanes_i_to_f(tb_lanes_and(a, tb_lanes_bits(0xffffu)));

    return tb_lanes_add_f(tb_lanes_mul_f(high, tb_lanes_number(65536.0f)), low);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_f_to_u(tb_lanes a)
{
    /* What a signed integer does not hold is converted less 2^31. */
    const tb_lanes half = tb_lanes_number(2147483648.0f);
    const tb_lanes large = tb_lanes_le_f(half, a);
    const tb_lanes less = tb_lanes_sub_f(a, tb_lanes_and(large, half));

    return tb_lanes_xor(tb_lanes_f_to_i(less), tb_lanes_and(large, tb_lanes_bits(0x80000000u)));
}

/* `whole` where a may have a fraction, else a, which is whole already. */
static TB_SOFT_INLINE tb_lanes tb_lanes_if_fraction(tb_lanes a, tb_lanes whole)
{
    const tb_lanes may = tb_lanes_lt_f(tb_lanes_abs_f(a), tb_lanes_number(8388608.0f));

    return tb_lanes_select(may, whole, a);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_trunc_f(tb_lanes a)
{
    return tb_lanes_if_fraction(a, tb_lanes_i_to_f(tb_lanes_f_to_i(a)));
}

/* To the nearest whole number, and to the even one of two as near. */
static TB_SOFT_INLINE tb_lanes tb_lanes_round_f(tb_lanes a)
{
    return tb_lanes_if_fraction(a, tb_lanes_i_to_f(tb_lanes_nearest_i(a)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_floor_f(tb_lanes a)
{
    const tb_lanes whole = tb_lanes_i_to_f(tb_lanes_f_to_i(a));
    const tb_lanes above = tb_lanes_and(tb_lanes_lt_f(a, whole), tb_lanes_number(1.0f));

    return tb_lanes_if_fraction(a, tb_lanes_sub_f(whole, above));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_ceil_f(tb_lanes a)
{
    return tb_lanes_neg_f(tb_lanes_floor_f(tb_lanes_neg_f(a)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_frac_f(tb_lanes a)
{
    return tb_lanes_sub_f(a, tb_lanes_floor_f(a));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_rem_f(tb_lanes a, tb_lanes b)
{
    return tb_lanes_sub_f(a, tb_lanes_mul_f(tb_lanes_trunc_f(tb_lanes_div_f(a, b)), b));
}

/* `a * b + c`: a step of a polynomial. */
static TB_SOFT_INLINE tb_lanes tb_lanes_step(tb_lanes a, tb_lanes b, float c)
{
    return tb_lanes_add_f(tb_lanes_mul_f(a, b), tb_lanes_number(c));
}

/* ---------------------------------------------------------------------------
 * Powers and angles, by polynomials good to 5 digits or more.
 * ------------------------------------------------------------------------- */

static TB_SOFT_INLINE tb_lanes tb_lanes_exp2_f(tb_lanes a)
{
    const tb_lanes least = tb_lanes_number(-126.0f);
    const tb_lanes kept = tb_lanes_min_f(tb_lanes_max_f(a, least), tb_lanes_number(127.49999f));
    const tb_lanes nearest = tb_lanes_nearest_i(kept);
    const tb_lanes rest = tb_lanes_sub_f(kept, tb_lanes_i_to_f(nearest));
    /* 2 to the power `rest`, by the series of e^(rest ln 2). */
    tb_lanes power = tb_lanes_number(1.5403530e-4f);
    power = tb_lanes_step(power, rest, 1.3333558e-3f);
    power = tb_lanes_step(power, rest, 9.6181291e-3f);
    power = tb_lanes_step(power, rest, 5.5504109e-2f);
    power = tb_lanes_step(power, rest, 2.4022651e-1f);
    power = tb_lanes_step(power, rest, 6.9314718e-1f);
    power = tb_lanes_step(power, rest, 1.0f);
    const tb_lanes exponent = tb_lanes_left_by(tb_lanes_add_i(nearest, tb_lanes_bits(127u)), 23);

    return tb_lanes_and(tb_lanes_le_f(least, a), tb_lanes_mul_f(power, exponent));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_log2_f(tb_lanes a)
{
    /* The number as m * 2^e, m from the root of a half to the root of two. */
    const tb_lanes from_root = tb_lanes_sub_i(a, tb_lanes_bits(0x3f3504f3u));
    const tb_lanes biased = tb_lanes_add_i(from_root, tb_lanes_bits(127u << 23));
    const tb_lanes exponent = tb_lanes_sub_i(tb_lanes_right_by(biased, 23), tb_lanes_bits(127u));
    const tb_lanes part = tb_lanes_sub_i(a, tb_lanes_left_by(exponent, 23));
    const tb_lanes one = tb_lanes_number(1.0f);
    const tb_lanes s = tb_lanes_div_f(tb_lanes_sub_f(part, one), tb_lanes_add_f(part, one));
    const tb_lanes square = tb_lanes_mul_f(s, s);
    /* 2 / ln 2 times the series of the inverse hyperbolic tangent. */
    tb_lanes sum = tb_lanes_number(0.41219858f);
    sum = tb_lanes_step(sum, square, 0.57707802f);
    sum = tb_lanes_step(sum, square, 0.96179669f);
    sum = tb_lanes_step(sum, square, 2.8853901f);
    const tb_lanes found = tb_lanes_add_f(tb_lanes_mul_f(sum, s), tb_lanes_i_to_f(exponent));
    const tb_lanes above = tb_lanes_lt_f(tb_lanes_bits(0u), a);
    const tb_lanes none = tb_lanes_eq_f(a, tb_lanes_bits(0u));
    const tb_lanes otherwise =
        tb_lanes_select(none, tb_lanes_bits(0xff800000u), tb_lanes_bits(0x7fc00000u));

    return tb_lanes_select(above, found, otherwise);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_exp_f(tb_lanes a)
{
    return tb_lanes_exp2_f(tb_lanes_mul_f(a, tb_lanes_number(1.4426950f)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_log_f(tb_lanes a)
{
    return tb_lanes_mul_f(tb_lanes_log2_f(a), tb_lanes_number(0.69314718f));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_pow_f(tb_lanes a, tb_lanes b)
{
    return tb_lanes_exp2_f(tb_lanes_mul_f(b, tb_lanes_log2_f(a)));
}

/* The sine of a, less the half turns nearest to `halves`. */
static TB_SOFT_INLINE tb_lanes tb_lanes_sine_less(tb_lanes a, tb_lanes halves)
{
    const tb_lanes turned = tb_lanes_nearest_i(halves);
    const tb_lanes whole = tb_lanes_i_to_f(turned);
    /* Pi in two parts, so that what is left keeps its digits. */
    const tb_lanes near_zero =
        tb_lanes_add_f(a, tb_lanes_mul_f(whole, tb_lanes_number(-3.140625f)));
    const tb_lanes rest =
        tb_lanes_add_f(near_zero, tb_lanes_mul_f(whole, tb_lanes_number(-9.6765358979e-4f)));
    const tb_lanes square = tb_lanes_mul_f(rest, rest);
    tb_lanes sum = tb_lanes_number(-2.3889859e-8f);
    sum = tb_lanes_step(sum, square, 2.7525562e-6f);
    sum = tb_lanes_step(sum, square, -1.9840874e-4f);
    sum = tb_lanes_step(sum, square, 8.3333310e-3f);
    sum = tb_lanes_step(sum, square, -1.6666667e-1f);
    sum = tb_lanes_step(sum, square, 1.0f);

    return tb_lanes_xor(tb_lanes_mul_f(sum, rest), tb_lanes_left_by(turned, 31));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_sin_f(tb_lanes a)
{
    return tb_lanes_sine_less(a, tb_lanes_mul_f(a, tb_lanes_number(0.31830989f)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_cos_f(tb_lanes a)
{
    const tb_lanes turned = tb_lanes_add_f(tb_lanes_abs_f(a), tb_lanes_number(1.57079633f));

    return tb_lanes_sine_less(turned, tb_lanes_mul_f(turned, tb_lanes_number(0.31830989f)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_tan_f(tb_lanes a)
{
    return tb_lanes_div_f(tb_lanes_sin_f(a), tb_lanes_cos_f(a));
}

/* The arctangent of a number from 0 to 1. */
static TB_SOFT_INLINE tb_lanes tb_lanes_small_atan(tb_lanes a)
{
    const tb_lanes one = tb_lanes_number(1.0f);
    const tb_lanes steep = tb_lanes_lt_f(tb_lanes_number(0.41421356f), a);
    const tb_lanes turned = tb_lanes_div_f(tb_lanes_sub_f(a, one), tb_lanes_add_f(a, one));
    const tb_lanes rest = tb_lanes_select(steep, turned, a);
    const tb_lanes square = tb_lanes_mul_f(rest, rest);
    tb_lanes sum = tb_lanes_number(8.0537445e-2f);
    sum = tb_lanes_step(sum, square, -1.3877686e-1f);
    sum = tb_lanes_step(sum, square, 1.9977711e-1f);
    sum = tb_lanes_step(sum, square, -3.3332949e-1f);
    sum = tb_lanes_step(sum, square, 1.0f);
    const tb_lanes start = tb_lanes_and(steep, tb_lanes_number(0.78539816f));

    return tb_lanes_add_f(start, tb_lanes_mul_f(sum, rest));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_atan2_f(tb_lanes y, tb_lanes x)
{
    const tb_lanes up = tb_lanes_abs_f(y);
    const tb_lanes along = tb_lanes_abs_f(x);
    const tb_lanes steep = tb_lanes_lt_f(along, up);
    const tb_lanes most = tb_lanes_max_f(up, along);
    const tb_lanes ratio = tb_lanes_div_f(tb_lanes_min_f(up, along), most);
    const tb_lanes somewhere = tb_lanes_ne_f(most, tb_lanes_bits(0u));
    const tb_lanes angle = tb_lanes_small_atan(tb_lanes_and(somewhere, ratio));
    const tb_lanes ahead =
        tb_lanes_select(steep, tb_lanes_sub_f(tb_lanes_number(1.57079633f), angle), angle);
    const tb_lanes behind = tb_lanes_lt_f(x, tb_lanes_bits(0u));
    const tb_lanes turned =
        tb_lanes_select(behind, tb_lanes_sub_f(tb_lanes_number(3.14159265f), ahead), ahead);

    /* Below, the angle is y's sign times that above. */
    return tb_lanes_xor(turned, tb_lanes_and(y, tb_lanes_bits(0x80000000u)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_atan_f(tb_lanes a)
{
    return tb_lanes_atan2_f(a, tb_lanes_number(1.0f));
}

/* The other short side of a triangle whose long side is 1. */
static TB_SOFT_INLINE tb_lanes tb_lanes_other_side(tb_lanes a)
{
    const tb_lanes one = tb_lanes_number(1.0f);

    return tb_lanes_sqrt_f(tb_lanes_mul_f(tb_lanes_sub_f(one, a), tb_lanes_add_f(one, a)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_asin_f(tb_lanes a)
{
    return tb_lanes_atan2_f(a, tb_lanes_other_side(a));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_acos_f(tb_lanes a)
{
    return tb_lanes_atan2_f(tb_lanes_other_side(a), a);
}

/* ---------------------------------------------------------------------------
 * Arrays, each lane at an index of its own.
 * ------------------------------------------------------------------------- */

static TB_SOFT_INLINE uint32_t tb_lane_within(uint32_t index, uint32_t count)
{
    return index < count ? index : count - 1u;
}

/* Each lane of the element, of `count`, that its index names. */
static TB_SOFT_INLINE tb_lanes tb_lanes_pick(const tb_lanes *from, uint32_t count, tb_lanes index)
{
    uint32_t at[4] = {0};
    uint32_t picked[4] = {0};

    tb_lanes_store(at, index);
    for (int lane = 0; lane < 4; lane++)
    {
        uint32_t whole[4] = {0};
        tb_lanes_store(whole, from[tb_lane_within(at[lane], count)]);
        picked[lane] = whole[lane];
    }
    return tb_lanes_load(picked);
}

/* Set each lane of `mask` in the element that its index names. */
static TB_SOFT_INLINE void tb_lanes_put(tb_lanes *to, uint32_t count, tb_lanes index, tb_lanes mask,
                                        tb_lanes value)
{
    const uint32_t set = tb_lanes_set(mask);
    uint32_t at[4] = {0};
    uint32_t given[4] = {0};

    tb_lanes_store(at, index);
    tb_lanes_store(given, value);
    for (uint32_t lane = 0; lane < 4; lane++)
    {
        uint32_t whole[4] = {0};
        tb_lanes *const element = &to[tb_lane_within(at[lane], count)];
        if (((set >> lane) & 1u) == 0)
        {
            continue;
        }
        tb_lanes_store(whole, *element);
        whole[lane] = given[lane];
        *element = tb_lanes_load(whole);
    }
}

#endif
