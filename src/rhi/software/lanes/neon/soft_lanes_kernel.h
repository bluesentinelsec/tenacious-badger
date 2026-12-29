/* Four lanes on a 64-bit ARM processor, all of which have NEON. See
 * soft_lanes.h for what each operation is. */
#ifndef TB_SOFT_LANES_KERNEL_H
#define TB_SOFT_LANES_KERNEL_H

#include "soft_inline.h"

#include <arm_neon.h>
#include <stdint.h>

#define TB_SOFT_LANES_KERNEL "neon"

typedef float32x4_t tb_lanes;

static TB_SOFT_INLINE uint32x4_t tb_lanes_as_integers(tb_lanes a)
{
    return vreinterpretq_u32_f32(a);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_from_integers(uint32x4_t a)
{
    return vreinterpretq_f32_u32(a);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_load(const uint32_t from[4])
{
    return tb_lanes_from_integers(vld1q_u32(from));
}

static TB_SOFT_INLINE void tb_lanes_store(uint32_t to[4], tb_lanes a)
{
    vst1q_u32(to, tb_lanes_as_integers(a));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_bits(uint32_t bits)
{
    return tb_lanes_from_integers(vdupq_n_u32(bits));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_and(tb_lanes a, tb_lanes b)
{
    return tb_lanes_from_integers(vandq_u32(tb_lanes_as_integers(a), tb_lanes_as_integers(b)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_or(tb_lanes a, tb_lanes b)
{
    return tb_lanes_from_integers(vorrq_u32(tb_lanes_as_integers(a), tb_lanes_as_integers(b)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_xor(tb_lanes a, tb_lanes b)
{
    return tb_lanes_from_integers(veorq_u32(tb_lanes_as_integers(a), tb_lanes_as_integers(b)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_select(tb_lanes mask, tb_lanes a, tb_lanes b)
{
    return vbslq_f32(tb_lanes_as_integers(mask), a, b);
}

static TB_SOFT_INLINE uint32_t tb_lanes_set(tb_lanes mask)
{
    static const int32_t places[4] = {0, 1, 2, 3};
    const uint32x4_t tops = vshrq_n_u32(tb_lanes_as_integers(mask), 31);

    return vaddvq_u32(vshlq_u32(tops, vld1q_s32(places)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_add_f(tb_lanes a, tb_lanes b)
{
    return vaddq_f32(a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_sub_f(tb_lanes a, tb_lanes b)
{
    return vsubq_f32(a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_mul_f(tb_lanes a, tb_lanes b)
{
    return vmulq_f32(a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_div_f(tb_lanes a, tb_lanes b)
{
    return vdivq_f32(a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_min_f(tb_lanes a, tb_lanes b)
{
    return vbslq_f32(vcltq_f32(a, b), a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_max_f(tb_lanes a, tb_lanes b)
{
    return vbslq_f32(vcgtq_f32(a, b), a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_sqrt_f(tb_lanes a)
{
    return vsqrtq_f32(a);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_rsqrt_f(tb_lanes a)
{
    /* The processor's guess, good to 8 bits, made better twice. */
    float32x4_t guess = vrsqrteq_f32(a);

    guess = vmulq_f32(guess, vrsqrtsq_f32(vmulq_f32(a, guess), guess));
    return vmulq_f32(guess, vrsqrtsq_f32(vmulq_f32(a, guess), guess));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_eq_f(tb_lanes a, tb_lanes b)
{
    return tb_lanes_from_integers(vceqq_f32(a, b));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_lt_f(tb_lanes a, tb_lanes b)
{
    return tb_lanes_from_integers(vcltq_f32(a, b));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_le_f(tb_lanes a, tb_lanes b)
{
    return tb_lanes_from_integers(vcleq_f32(a, b));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_add_i(tb_lanes a, tb_lanes b)
{
    return tb_lanes_from_integers(vaddq_u32(tb_lanes_as_integers(a), tb_lanes_as_integers(b)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_sub_i(tb_lanes a, tb_lanes b)
{
    return tb_lanes_from_integers(vsubq_u32(tb_lanes_as_integers(a), tb_lanes_as_integers(b)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_mul_i(tb_lanes a, tb_lanes b)
{
    return tb_lanes_from_integers(vmulq_u32(tb_lanes_as_integers(a), tb_lanes_as_integers(b)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_eq_i(tb_lanes a, tb_lanes b)
{
    return tb_lanes_from_integers(vceqq_u32(tb_lanes_as_integers(a), tb_lanes_as_integers(b)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_lt_i(tb_lanes a, tb_lanes b)
{
    return tb_lanes_from_integers(vcltq_s32(vreinterpretq_s32_f32(a), vreinterpretq_s32_f32(b)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_left_by(tb_lanes a, uint32_t count)
{
    return tb_lanes_from_integers(vshlq_u32(tb_lanes_as_integers(a), vdupq_n_s32((int32_t)count)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_right_by(tb_lanes a, uint32_t count)
{
    return tb_lanes_from_integers(vshlq_u32(tb_lanes_as_integers(a), vdupq_n_s32(-(int32_t)count)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_f_to_i(tb_lanes a)
{
    return vreinterpretq_f32_s32(vcvtq_s32_f32(a));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_nearest_i(tb_lanes a)
{
    return vreinterpretq_f32_s32(vcvtnq_s32_f32(a));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_i_to_f(tb_lanes a)
{
    return vcvtq_f32_s32(vreinterpretq_s32_f32(a));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_ddx_f(tb_lanes a)
{
    return vsubq_f32(vtrn2q_f32(a, a), vtrn1q_f32(a, a));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_ddy_f(tb_lanes a)
{
    return vsubq_f32(vcombine_f32(vget_high_f32(a), vget_high_f32(a)),
                     vcombine_f32(vget_low_f32(a), vget_low_f32(a)));
}

static TB_SOFT_INLINE void tb_lanes_transpose(tb_lanes rows[4])
{
    const float32x4x2_t first = vzipq_f32(rows[0], rows[2]);
    const float32x4x2_t second = vzipq_f32(rows[1], rows[3]);
    const float32x4x2_t low = vzipq_f32(first.val[0], second.val[0]);
    const float32x4x2_t high = vzipq_f32(first.val[1], second.val[1]);

    rows[0] = low.val[0];
    rows[1] = low.val[1];
    rows[2] = high.val[0];
    rows[3] = high.val[1];
}

#endif
