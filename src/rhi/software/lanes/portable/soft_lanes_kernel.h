/* Four lanes in portable C, for a processor with no form of its own, and what
 * the others' are tested against. See soft_lanes.h for what each operation is. */
#ifndef TB_SOFT_LANES_KERNEL_H
#define TB_SOFT_LANES_KERNEL_H

#include "soft_inline.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

#define TB_SOFT_LANES_KERNEL "portable"

typedef struct tb_lanes
{
    uint32_t lane[4];
} tb_lanes;

static TB_SOFT_INLINE float tb_lanes_float(uint32_t bits)
{
    float number = 0.0f;

    memcpy(&number, &bits, sizeof(number));
    return number;
}

static TB_SOFT_INLINE uint32_t tb_lanes_float_bits(float number)
{
    uint32_t bits = 0;

    memcpy(&bits, &number, sizeof(bits));
    return bits;
}

/* As a processor converts it: the least integer for one out of range. */
static TB_SOFT_INLINE uint32_t tb_lanes_integer(float number)
{
    if (!(number >= -2147483648.0f && number < 2147483648.0f))
    {
        return 0x80000000u;
    }
    return (uint32_t)(int32_t)number;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_load(const uint32_t from[4])
{
    tb_lanes made = {{0}};

    memcpy(made.lane, from, sizeof(made.lane));
    return made;
}

static TB_SOFT_INLINE void tb_lanes_store(uint32_t to[4], tb_lanes a)
{
    memcpy(to, a.lane, sizeof(a.lane));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_bits(uint32_t bits)
{
    const tb_lanes made = {{bits, bits, bits, bits}};

    return made;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_select(tb_lanes mask, tb_lanes a, tb_lanes b)
{
    for (int index = 0; index < 4; index++)
    {
        a.lane[index] = (a.lane[index] & mask.lane[index]) | (b.lane[index] & ~mask.lane[index]);
    }
    return a;
}

static TB_SOFT_INLINE uint32_t tb_lanes_set(tb_lanes mask)
{
    uint32_t set = 0;

    for (int index = 0; index < 4; index++)
    {
        set |= (mask.lane[index] >> 31) << index;
    }
    return set;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_and(tb_lanes a, tb_lanes b)
{
    for (int index = 0; index < 4; index++)
    {
        a.lane[index] = a.lane[index] & b.lane[index];
    }
    return a;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_or(tb_lanes a, tb_lanes b)
{
    for (int index = 0; index < 4; index++)
    {
        a.lane[index] = a.lane[index] | b.lane[index];
    }
    return a;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_xor(tb_lanes a, tb_lanes b)
{
    for (int index = 0; index < 4; index++)
    {
        a.lane[index] = a.lane[index] ^ b.lane[index];
    }
    return a;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_add_f(tb_lanes a, tb_lanes b)
{
    for (int index = 0; index < 4; index++)
    {
        const float x = tb_lanes_float(a.lane[index]);
        const float y = tb_lanes_float(b.lane[index]);
        a.lane[index] = tb_lanes_float_bits(x + y);
    }
    return a;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_sub_f(tb_lanes a, tb_lanes b)
{
    for (int index = 0; index < 4; index++)
    {
        const float x = tb_lanes_float(a.lane[index]);
        const float y = tb_lanes_float(b.lane[index]);
        a.lane[index] = tb_lanes_float_bits(x - y);
    }
    return a;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_mul_f(tb_lanes a, tb_lanes b)
{
    for (int index = 0; index < 4; index++)
    {
        const float x = tb_lanes_float(a.lane[index]);
        const float y = tb_lanes_float(b.lane[index]);
        a.lane[index] = tb_lanes_float_bits(x * y);
    }
    return a;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_div_f(tb_lanes a, tb_lanes b)
{
    for (int index = 0; index < 4; index++)
    {
        const float x = tb_lanes_float(a.lane[index]);
        const float y = tb_lanes_float(b.lane[index]);
        a.lane[index] = tb_lanes_float_bits(x / y);
    }
    return a;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_min_f(tb_lanes a, tb_lanes b)
{
    for (int index = 0; index < 4; index++)
    {
        const float x = tb_lanes_float(a.lane[index]);
        const float y = tb_lanes_float(b.lane[index]);
        a.lane[index] = tb_lanes_float_bits(x < y ? x : y);
    }
    return a;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_max_f(tb_lanes a, tb_lanes b)
{
    for (int index = 0; index < 4; index++)
    {
        const float x = tb_lanes_float(a.lane[index]);
        const float y = tb_lanes_float(b.lane[index]);
        a.lane[index] = tb_lanes_float_bits(x > y ? x : y);
    }
    return a;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_eq_f(tb_lanes a, tb_lanes b)
{
    for (int index = 0; index < 4; index++)
    {
        const float x = tb_lanes_float(a.lane[index]);
        const float y = tb_lanes_float(b.lane[index]);
        a.lane[index] = x == y ? UINT32_MAX : 0u;
    }
    return a;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_lt_f(tb_lanes a, tb_lanes b)
{
    for (int index = 0; index < 4; index++)
    {
        const float x = tb_lanes_float(a.lane[index]);
        const float y = tb_lanes_float(b.lane[index]);
        a.lane[index] = x < y ? UINT32_MAX : 0u;
    }
    return a;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_le_f(tb_lanes a, tb_lanes b)
{
    for (int index = 0; index < 4; index++)
    {
        const float x = tb_lanes_float(a.lane[index]);
        const float y = tb_lanes_float(b.lane[index]);
        a.lane[index] = x <= y ? UINT32_MAX : 0u;
    }
    return a;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_add_i(tb_lanes a, tb_lanes b)
{
    for (int index = 0; index < 4; index++)
    {
        a.lane[index] = a.lane[index] + b.lane[index];
    }
    return a;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_sub_i(tb_lanes a, tb_lanes b)
{
    for (int index = 0; index < 4; index++)
    {
        a.lane[index] = a.lane[index] - b.lane[index];
    }
    return a;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_mul_i(tb_lanes a, tb_lanes b)
{
    for (int index = 0; index < 4; index++)
    {
        a.lane[index] = a.lane[index] * b.lane[index];
    }
    return a;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_eq_i(tb_lanes a, tb_lanes b)
{
    for (int index = 0; index < 4; index++)
    {
        a.lane[index] = a.lane[index] == b.lane[index] ? UINT32_MAX : 0u;
    }
    return a;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_lt_i(tb_lanes a, tb_lanes b)
{
    for (int index = 0; index < 4; index++)
    {
        a.lane[index] = (int32_t)a.lane[index] < (int32_t)b.lane[index] ? UINT32_MAX : 0u;
    }
    return a;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_sqrt_f(tb_lanes a)
{
    for (int index = 0; index < 4; index++)
    {
        a.lane[index] = tb_lanes_float_bits(sqrtf(tb_lanes_float(a.lane[index])));
    }
    return a;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_rsqrt_f(tb_lanes a)
{
    for (int index = 0; index < 4; index++)
    {
        a.lane[index] = tb_lanes_float_bits(1.0f / sqrtf(tb_lanes_float(a.lane[index])));
    }
    return a;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_left_by(tb_lanes a, uint32_t count)
{
    for (int index = 0; index < 4; index++)
    {
        a.lane[index] = a.lane[index] << count;
    }
    return a;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_right_by(tb_lanes a, uint32_t count)
{
    for (int index = 0; index < 4; index++)
    {
        a.lane[index] = a.lane[index] >> count;
    }
    return a;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_f_to_i(tb_lanes a)
{
    for (int index = 0; index < 4; index++)
    {
        a.lane[index] = tb_lanes_integer(tb_lanes_float(a.lane[index]));
    }
    return a;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_nearest_i(tb_lanes a)
{
    for (int index = 0; index < 4; index++)
    {
        a.lane[index] = tb_lanes_integer(nearbyintf(tb_lanes_float(a.lane[index])));
    }
    return a;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_i_to_f(tb_lanes a)
{
    for (int index = 0; index < 4; index++)
    {
        a.lane[index] = tb_lanes_float_bits((float)(int32_t)a.lane[index]);
    }
    return a;
}

/* How much more one lane is than another. */
static TB_SOFT_INLINE uint32_t tb_lanes_apart(tb_lanes a, int more, int less)
{
    return tb_lanes_float_bits(tb_lanes_float(a.lane[more]) - tb_lanes_float(a.lane[less]));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_ddx_f(tb_lanes a)
{
    const uint32_t top = tb_lanes_apart(a, 1, 0);
    const uint32_t bottom = tb_lanes_apart(a, 3, 2);
    const tb_lanes made = {{top, top, bottom, bottom}};

    return made;
}

static TB_SOFT_INLINE tb_lanes tb_lanes_ddy_f(tb_lanes a)
{
    const uint32_t left = tb_lanes_apart(a, 2, 0);
    const uint32_t right = tb_lanes_apart(a, 3, 1);
    const tb_lanes made = {{left, right, left, right}};

    return made;
}

static TB_SOFT_INLINE void tb_lanes_transpose(tb_lanes rows[4])
{
    for (int row = 0; row < 4; row++)
    {
        for (int column = row + 1; column < 4; column++)
        {
            const uint32_t kept = rows[row].lane[column];
            rows[row].lane[column] = rows[column].lane[row];
            rows[column].lane[row] = kept;
        }
    }
}

#endif
