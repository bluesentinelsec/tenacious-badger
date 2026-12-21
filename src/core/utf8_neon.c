/* UTF-8 validation with NEON, which every 64-bit ARM processor has. See
 * utf8_kernels.h for what is checked.
 *
 * NEON looks bytes up in a table of 16 (vqtbl1q_u8), so this kernel finds
 * most errors from three lookups, as described by Keiser and Lemire in
 * "Validating UTF-8 in less than one instruction per byte" (2021): one by the
 * high half of the byte before, one by its low half, and one by the high half
 * of the byte itself. Each bit of an entry is one kind of error, and an error
 * is present where all three lookups agree on a bit. What the byte two or
 * three before needs is found by comparison, as the SSE2 kernel does. */
#include "utf8_kernels.h"

#include <arm_neon.h>
#include <stdbool.h>
#include <stdint.h>

const char tb_utf8_kernel_name[] = "neon";

#define TB_UTF8_NEON_BLOCK ((size_t)16)
#define TB_UTF8_NEON_GROUP ((size_t)64)

/* The kinds of error, a bit each, of a byte and the byte before it. */
enum
{
    /* A lead or an ASCII byte where a continuation was needed. */
    TOO_SHORT = 0x01u,
    /* A continuation after ASCII. */
    TOO_LONG = 0x02u,
    /* E0 then 80 to 9F: a three-byte form of a smaller value. */
    OVERLONG_3 = 0x04u,
    /* F4 then 90 to BF, or F5 to FF then anything: above U+10FFFF. */
    TOO_LARGE = 0x08u,
    /* ED then A0 to BF: a surrogate. */
    SURROGATE = 0x10u,
    /* C0 or C1 then a continuation: a two-byte form of ASCII. */
    OVERLONG_2 = 0x20u,
    /* F5 to FF then 80 to 8F, or F0 then 80 to 8F, share a bit: each is a
     * lead the low half places above F4 or a four-byte form of a smaller
     * value, and both are wrong before the same continuations. */
    TOO_LARGE_1000 = 0x40u,
    OVERLONG_4 = 0x40u,
    /* A continuation then a continuation: right only when a lead two or
     * three before needs it, which the comparisons decide. */
    TWO_CONTINUATIONS = 0x80u
};

/* Bits that depend on nothing in the low half of the byte before. */
#define CARRY (TOO_SHORT | TOO_LONG | TWO_CONTINUATIONS)

/* By the high half of the byte before. */
static const uint8_t tb_utf8_neon_before_high[16] = {
    /* 0 to 7: ASCII. */
    TOO_LONG, TOO_LONG, TOO_LONG, TOO_LONG, TOO_LONG, TOO_LONG, TOO_LONG, TOO_LONG,
    /* 8 to B: a continuation. */
    TWO_CONTINUATIONS, TWO_CONTINUATIONS, TWO_CONTINUATIONS, TWO_CONTINUATIONS,
    /* C: a lead of two, C0 and C1 among them. */
    TOO_SHORT | OVERLONG_2,
    /* D: a lead of two. */
    TOO_SHORT,
    /* E: a lead of three, E0 and ED among them. */
    TOO_SHORT | OVERLONG_3 | SURROGATE,
    /* F: a lead of four, F0 and F4 among them, and F5 to FF. */
    TOO_SHORT | TOO_LARGE | TOO_LARGE_1000 | OVERLONG_4};

/* By the low half of the byte before. */
static const uint8_t tb_utf8_neon_before_low[16] = {
    /* 0: C0, E0 and F0. */
    CARRY | OVERLONG_3 | OVERLONG_2 | OVERLONG_4,
    /* 1: C1. */
    CARRY | OVERLONG_2, CARRY, CARRY,
    /* 4: F4. */
    CARRY | TOO_LARGE,
    /* 5 to F: F5 to FF, and ED. */
    CARRY | TOO_LARGE | TOO_LARGE_1000, CARRY | TOO_LARGE | TOO_LARGE_1000,
    CARRY | TOO_LARGE | TOO_LARGE_1000, CARRY | TOO_LARGE | TOO_LARGE_1000,
    CARRY | TOO_LARGE | TOO_LARGE_1000, CARRY | TOO_LARGE | TOO_LARGE_1000,
    CARRY | TOO_LARGE | TOO_LARGE_1000, CARRY | TOO_LARGE | TOO_LARGE_1000,
    CARRY | TOO_LARGE | TOO_LARGE_1000 | SURROGATE, CARRY | TOO_LARGE | TOO_LARGE_1000,
    CARRY | TOO_LARGE | TOO_LARGE_1000};

/* By the high half of the byte itself. */
static const uint8_t tb_utf8_neon_byte_high[16] = {
    /* 0 to 7: ASCII. */
    TOO_SHORT, TOO_SHORT, TOO_SHORT, TOO_SHORT, TOO_SHORT, TOO_SHORT, TOO_SHORT, TOO_SHORT,
    /* 8: 80 to 8F. */
    TOO_LONG | OVERLONG_2 | TWO_CONTINUATIONS | OVERLONG_3 | TOO_LARGE_1000 | OVERLONG_4,
    /* 9: 90 to 9F. */
    TOO_LONG | OVERLONG_2 | TWO_CONTINUATIONS | OVERLONG_3 | TOO_LARGE,
    /* A and B: A0 to BF. */
    TOO_LONG | OVERLONG_2 | TWO_CONTINUATIONS | SURROGATE | TOO_LARGE,
    TOO_LONG | OVERLONG_2 | TWO_CONTINUATIONS | SURROGATE | TOO_LARGE,
    /* C to F: a lead. */
    TOO_SHORT, TOO_SHORT, TOO_SHORT, TOO_SHORT};

/* The three tables, loaded once. */
typedef struct tb_utf8_neon_tables
{
    uint8x16_t before_high;
    uint8x16_t before_low;
    uint8x16_t byte_high;
} tb_utf8_neon_tables;

/* Each byte of a block that breaks a rule, as a byte that is not zero.
 * `prior` is the block before it, or zeros at the start of the text. */
static uint8x16_t tb_utf8_neon_errors(const tb_utf8_neon_tables *tables, uint8x16_t block,
                                      uint8x16_t prior)
{
    /* The bytes one, two and three before each byte of the block. */
    const uint8x16_t before_1 = vextq_u8(prior, block, 15);
    const uint8x16_t before_2 = vextq_u8(prior, block, 14);
    const uint8x16_t before_3 = vextq_u8(prior, block, 13);
    const uint8x16_t by_before_high = vqtbl1q_u8(tables->before_high, vshrq_n_u8(before_1, 4));
    const uint8x16_t by_before_low =
        vqtbl1q_u8(tables->before_low, vandq_u8(before_1, vdupq_n_u8(0x0F)));
    const uint8x16_t by_byte_high = vqtbl1q_u8(tables->byte_high, vshrq_n_u8(block, 4));
    const uint8x16_t special = vandq_u8(vandq_u8(by_before_high, by_before_low), by_byte_high);
    /* The high bit is set where a lead of three two before, or of four three
     * before, needs this byte to be a continuation: a saturating subtraction
     * leaves 0x80 or more only from E0 or F0 up. */
    const uint8x16_t needs_continuation =
        vandq_u8(vorrq_u8(vqsubq_u8(before_2, vdupq_n_u8(0xE0 - 0x80)),
                          vqsubq_u8(before_3, vdupq_n_u8(0xF0 - 0x80))),
                 vdupq_n_u8(0x80));

    /* Two continuations in a row are right exactly where one is needed, so
     * that bit cancels; any other bit is an error. */
    return veorq_u8(needs_continuation, special);
}

size_t tb_utf8_kernel_valid_prefix(const char *bytes, size_t length)
{
    const unsigned char *const units = (const unsigned char *)bytes;
    const tb_utf8_neon_tables tables = {.before_high = vld1q_u8(tb_utf8_neon_before_high),
                                        .before_low = vld1q_u8(tb_utf8_neon_before_low),
                                        .byte_high = vld1q_u8(tb_utf8_neon_byte_high)};
    uint8x16_t prior = vdupq_n_u8(0);
    bool prior_is_ascii = true;
    size_t position = 0;

    /* Four blocks at a time, so that the test for ASCII and the test for an
     * error each reduce a register once for 64 bytes. */
    while (length - position >= TB_UTF8_NEON_GROUP)
    {
        const uint8x16_t first = vld1q_u8(units + position);
        const uint8x16_t second = vld1q_u8(units + position + TB_UTF8_NEON_BLOCK);
        const uint8x16_t third = vld1q_u8(units + position + 2 * TB_UTF8_NEON_BLOCK);
        const uint8x16_t fourth = vld1q_u8(units + position + 3 * TB_UTF8_NEON_BLOCK);
        const uint8x16_t any = vorrq_u8(vorrq_u8(first, second), vorrq_u8(third, fourth));

        /* ASCII after ASCII breaks no rule and needs no check. */
        if (vmaxvq_u8(any) < 0x80u && prior_is_ascii)
        {
            prior = fourth;
            position += TB_UTF8_NEON_GROUP;
            continue;
        }
        const uint8x16_t errors = vorrq_u8(vorrq_u8(tb_utf8_neon_errors(&tables, first, prior),
                                                    tb_utf8_neon_errors(&tables, second, first)),
                                           vorrq_u8(tb_utf8_neon_errors(&tables, third, second),
                                                    tb_utf8_neon_errors(&tables, fourth, third)));
        if (vmaxvq_u8(errors) != 0)
        {
            return tb_utf8_character_start(units, position);
        }
        prior = fourth;
        prior_is_ascii = vmaxvq_u8(fourth) < 0x80u;
        position += TB_UTF8_NEON_GROUP;
    }
    while (length - position >= TB_UTF8_NEON_BLOCK)
    {
        const uint8x16_t block = vld1q_u8(units + position);
        const bool is_ascii = vmaxvq_u8(block) < 0x80u;

        if (!(is_ascii && prior_is_ascii) &&
            vmaxvq_u8(tb_utf8_neon_errors(&tables, block, prior)) != 0)
        {
            return tb_utf8_character_start(units, position);
        }
        prior = block;
        prior_is_ascii = is_ascii;
        position += TB_UTF8_NEON_BLOCK;
    }
    return tb_utf8_character_start(units, position);
}
