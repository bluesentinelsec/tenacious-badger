/* UTF-8 validation with SSE2, which every x64 processor has. See
 * utf8_kernels.h for what is checked. SSE2 compares bytes as signed
 * numbers; an unsigned comparison is made of an unsigned minimum or maximum
 * and an equality. */
#include "utf8_kernels.h"

#include <emmintrin.h>
#include <stdbool.h>
#include <stdint.h>

const char tb_utf8_kernel_name[] = "sse2";

#define TB_UTF8_SSE2_BLOCK ((size_t)16)
#define TB_UTF8_SSE2_GROUP ((size_t)64)

/* Every byte of a register with one value. */
static __m128i tb_utf8_sse2_bytes(unsigned char value)
{
    return _mm_set1_epi8((char)value);
}

/* Each byte at least `minimum`, as all ones. */
static __m128i tb_utf8_sse2_at_least(__m128i values, unsigned char minimum)
{
    return _mm_cmpeq_epi8(_mm_max_epu8(values, tb_utf8_sse2_bytes(minimum)), values);
}

/* Each byte at most `maximum`, as all ones. */
static __m128i tb_utf8_sse2_at_most(__m128i values, unsigned char maximum)
{
    return _mm_cmpeq_epi8(_mm_min_epu8(values, tb_utf8_sse2_bytes(maximum)), values);
}

/* Each byte equal to `value`, as all ones. */
static __m128i tb_utf8_sse2_equal(__m128i values, unsigned char value)
{
    return _mm_cmpeq_epi8(values, tb_utf8_sse2_bytes(value));
}

/* Each byte of a block that breaks a rule, as a byte of all ones. `prior`
 * is the block before it, or zeros at the start of the text. */
static __m128i tb_utf8_sse2_errors(__m128i block, __m128i prior)
{
    /* The bytes one, two and three before each byte of the block. */
    const __m128i before_1 = _mm_or_si128(_mm_slli_si128(block, 1), _mm_srli_si128(prior, 15));
    const __m128i before_2 = _mm_or_si128(_mm_slli_si128(block, 2), _mm_srli_si128(prior, 14));
    const __m128i before_3 = _mm_or_si128(_mm_slli_si128(block, 3), _mm_srli_si128(prior, 13));
    /* 0x80 to 0xBF are the signed bytes below 0xC0's -64. */
    const __m128i is_continuation = _mm_cmplt_epi8(block, tb_utf8_sse2_bytes(0xC0));
    const __m128i needs_continuation = _mm_or_si128(
        _mm_or_si128(tb_utf8_sse2_at_least(before_1, 0xC0), tb_utf8_sse2_at_least(before_2, 0xE0)),
        tb_utf8_sse2_at_least(before_3, 0xF0));
    const __m128i never =
        _mm_or_si128(tb_utf8_sse2_at_least(block, 0xF5),
                     tb_utf8_sse2_equal(_mm_and_si128(block, tb_utf8_sse2_bytes(0xFE)), 0xC0));
    const __m128i after_e0 =
        _mm_and_si128(tb_utf8_sse2_equal(before_1, 0xE0), tb_utf8_sse2_at_most(block, 0x9F));
    const __m128i after_ed =
        _mm_and_si128(tb_utf8_sse2_equal(before_1, 0xED), tb_utf8_sse2_at_least(block, 0xA0));
    const __m128i after_f0 =
        _mm_and_si128(tb_utf8_sse2_equal(before_1, 0xF0), tb_utf8_sse2_at_most(block, 0x8F));
    const __m128i after_f4 =
        _mm_and_si128(tb_utf8_sse2_equal(before_1, 0xF4), tb_utf8_sse2_at_least(block, 0x90));
    const __m128i second_bytes =
        _mm_or_si128(_mm_or_si128(after_e0, after_ed), _mm_or_si128(after_f0, after_f4));

    return _mm_or_si128(_mm_or_si128(_mm_xor_si128(is_continuation, needs_continuation), never),
                        second_bytes);
}

/* Loads the block at `offset` bytes. */
static __m128i tb_utf8_sse2_load(const unsigned char *units, size_t offset)
{
    return _mm_loadu_si128((const __m128i *)(const void *)(units + offset));
}

size_t tb_utf8_kernel_valid_prefix(const char *bytes, size_t length)
{
    const unsigned char *const units = (const unsigned char *)bytes;
    __m128i prior = _mm_setzero_si128();
    bool prior_is_ascii = true;
    size_t position = 0;

    /* Four blocks at a time, so that the test for ASCII and the test for an
     * error each take one mask for 64 bytes. */
    while (length - position >= TB_UTF8_SSE2_GROUP)
    {
        const __m128i first = tb_utf8_sse2_load(units, position);
        const __m128i second = tb_utf8_sse2_load(units, position + TB_UTF8_SSE2_BLOCK);
        const __m128i third = tb_utf8_sse2_load(units, position + 2 * TB_UTF8_SSE2_BLOCK);
        const __m128i fourth = tb_utf8_sse2_load(units, position + 3 * TB_UTF8_SSE2_BLOCK);
        const __m128i any = _mm_or_si128(_mm_or_si128(first, second), _mm_or_si128(third, fourth));

        /* ASCII after ASCII breaks no rule and needs no check. */
        if (_mm_movemask_epi8(any) == 0 && prior_is_ascii)
        {
            prior = fourth;
            position += TB_UTF8_SSE2_GROUP;
            continue;
        }
        const __m128i errors = _mm_or_si128(
            _mm_or_si128(tb_utf8_sse2_errors(first, prior), tb_utf8_sse2_errors(second, first)),
            _mm_or_si128(tb_utf8_sse2_errors(third, second), tb_utf8_sse2_errors(fourth, third)));
        if (_mm_movemask_epi8(errors) != 0)
        {
            return tb_utf8_character_start(units, position);
        }
        prior = fourth;
        prior_is_ascii = _mm_movemask_epi8(fourth) == 0;
        position += TB_UTF8_SSE2_GROUP;
    }
    while (length - position >= TB_UTF8_SSE2_BLOCK)
    {
        const __m128i block = tb_utf8_sse2_load(units, position);
        const bool is_ascii = _mm_movemask_epi8(block) == 0;

        if (!(is_ascii && prior_is_ascii) &&
            _mm_movemask_epi8(tb_utf8_sse2_errors(block, prior)) != 0)
        {
            return tb_utf8_character_start(units, position);
        }
        prior = block;
        prior_is_ascii = is_ascii;
        position += TB_UTF8_SSE2_BLOCK;
    }
    return tb_utf8_character_start(units, position);
}
