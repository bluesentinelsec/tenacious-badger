/* Four lanes on a processor with SSE2, which every x64 one has. See
 * soft_lanes.h for what each operation is. */
#ifndef TB_SOFT_LANES_KERNEL_H
#define TB_SOFT_LANES_KERNEL_H

#include "soft_inline.h"

#include <emmintrin.h>
#include <stdint.h>

#define TB_SOFT_LANES_KERNEL "sse2"

typedef __m128 tb_lanes;

static TB_SOFT_INLINE __m128i tb_lanes_as_integers(tb_lanes a)
{
    return _mm_castps_si128(a);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_from_integers(__m128i a)
{
    return _mm_castsi128_ps(a);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_load(const uint32_t from[4])
{
    return tb_lanes_from_integers(_mm_loadu_si128((const __m128i *)(const void *)from));
}

static TB_SOFT_INLINE void tb_lanes_store(uint32_t to[4], tb_lanes a)
{
    _mm_storeu_si128((__m128i *)(void *)to, tb_lanes_as_integers(a));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_bits(uint32_t bits)
{
    return tb_lanes_from_integers(_mm_set1_epi32((int)bits));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_and(tb_lanes a, tb_lanes b)
{
    return _mm_and_ps(a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_or(tb_lanes a, tb_lanes b)
{
    return _mm_or_ps(a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_xor(tb_lanes a, tb_lanes b)
{
    return _mm_xor_ps(a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_select(tb_lanes mask, tb_lanes a, tb_lanes b)
{
    return _mm_or_ps(_mm_and_ps(mask, a), _mm_andnot_ps(mask, b));
}

static TB_SOFT_INLINE uint32_t tb_lanes_set(tb_lanes mask)
{
    return (uint32_t)_mm_movemask_ps(mask);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_add_f(tb_lanes a, tb_lanes b)
{
    return _mm_add_ps(a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_sub_f(tb_lanes a, tb_lanes b)
{
    return _mm_sub_ps(a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_mul_f(tb_lanes a, tb_lanes b)
{
    return _mm_mul_ps(a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_div_f(tb_lanes a, tb_lanes b)
{
    return _mm_div_ps(a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_min_f(tb_lanes a, tb_lanes b)
{
    return _mm_min_ps(a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_max_f(tb_lanes a, tb_lanes b)
{
    return _mm_max_ps(a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_sqrt_f(tb_lanes a)
{
    return _mm_sqrt_ps(a);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_rsqrt_f(tb_lanes a)
{
    /* The processor's guess, good to 12 bits, made good to 22. */
    const __m128 guess = _mm_rsqrt_ps(a);
    const __m128 half = _mm_mul_ps(_mm_set1_ps(0.5f), a);
    const __m128 square = _mm_mul_ps(guess, guess);

    return _mm_mul_ps(guess, _mm_sub_ps(_mm_set1_ps(1.5f), _mm_mul_ps(half, square)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_eq_f(tb_lanes a, tb_lanes b)
{
    return _mm_cmpeq_ps(a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_lt_f(tb_lanes a, tb_lanes b)
{
    return _mm_cmplt_ps(a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_le_f(tb_lanes a, tb_lanes b)
{
    return _mm_cmple_ps(a, b);
}

static TB_SOFT_INLINE tb_lanes tb_lanes_add_i(tb_lanes a, tb_lanes b)
{
    return tb_lanes_from_integers(_mm_add_epi32(tb_lanes_as_integers(a), tb_lanes_as_integers(b)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_sub_i(tb_lanes a, tb_lanes b)
{
    return tb_lanes_from_integers(_mm_sub_epi32(tb_lanes_as_integers(a), tb_lanes_as_integers(b)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_mul_i(tb_lanes a, tb_lanes b)
{
    /* Two lanes at a time, each to 64 bits, of which the low halves are kept. */
    const __m128i left = tb_lanes_as_integers(a);
    const __m128i right = tb_lanes_as_integers(b);
    const __m128i even = _mm_mul_epu32(left, right);
    const __m128i odd = _mm_mul_epu32(_mm_srli_epi64(left, 32), _mm_srli_epi64(right, 32));

    return tb_lanes_from_integers(
        _mm_unpacklo_epi32(_mm_shuffle_epi32(even, _MM_SHUFFLE(0, 0, 2, 0)),
                           _mm_shuffle_epi32(odd, _MM_SHUFFLE(0, 0, 2, 0))));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_eq_i(tb_lanes a, tb_lanes b)
{
    return tb_lanes_from_integers(
        _mm_cmpeq_epi32(tb_lanes_as_integers(a), tb_lanes_as_integers(b)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_lt_i(tb_lanes a, tb_lanes b)
{
    return tb_lanes_from_integers(
        _mm_cmplt_epi32(tb_lanes_as_integers(a), tb_lanes_as_integers(b)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_left_by(tb_lanes a, uint32_t count)
{
    return tb_lanes_from_integers(
        _mm_sll_epi32(tb_lanes_as_integers(a), _mm_cvtsi32_si128((int)count)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_right_by(tb_lanes a, uint32_t count)
{
    return tb_lanes_from_integers(
        _mm_srl_epi32(tb_lanes_as_integers(a), _mm_cvtsi32_si128((int)count)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_f_to_i(tb_lanes a)
{
    return tb_lanes_from_integers(_mm_cvttps_epi32(a));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_nearest_i(tb_lanes a)
{
    return tb_lanes_from_integers(_mm_cvtps_epi32(a));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_i_to_f(tb_lanes a)
{
    return _mm_cvtepi32_ps(tb_lanes_as_integers(a));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_ddx_f(tb_lanes a)
{
    return _mm_sub_ps(_mm_shuffle_ps(a, a, _MM_SHUFFLE(3, 3, 1, 1)),
                      _mm_shuffle_ps(a, a, _MM_SHUFFLE(2, 2, 0, 0)));
}

static TB_SOFT_INLINE tb_lanes tb_lanes_ddy_f(tb_lanes a)
{
    return _mm_sub_ps(_mm_shuffle_ps(a, a, _MM_SHUFFLE(3, 2, 3, 2)),
                      _mm_shuffle_ps(a, a, _MM_SHUFFLE(1, 0, 1, 0)));
}

static TB_SOFT_INLINE void tb_lanes_transpose(tb_lanes rows[4])
{
    _MM_TRANSPOSE4_PS(rows[0], rows[1], rows[2], rows[3]);
}

#endif
