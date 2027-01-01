/** @file fraction.h
 * @brief Exact fractions: thirds and sevenths that add up without drift.
 *
 * Floating point cannot hold a third, so lengths that are added again and
 * again wander. A fraction holds it exactly. Musical time is made of them.
 *
 * @code
 * tb_fraction beat = TB_FRACTION_ZERO;
 * tb_fraction third = TB_FRACTION_ZERO;
 *
 * if (tb_fraction_make(1, 3, &third) && tb_fraction_add(beat, third, &beat))
 * {
 *     // after three of these, beat is exactly 1
 * }
 * @endcode
 *
 * **Always in lowest terms**, with a denominator above zero: two fractions are
 * equal exactly when their members are. Make one with these functions, and
 * not by hand. A zeroed structure is no fraction; begin with #TB_FRACTION_ZERO.
 *
 * **Overflow is an answer, never a wrong number.** An operation that 64 bits
 * cannot hold returns false and leaves its output as it was. So may a sum whose
 * result would fit, when a step on the way to it does not.
 *
 * @par Threading
 * Every function here is thread-safe: fractions are values.
 */
#ifndef TB_FRACTION_H
#define TB_FRACTION_H

#include "badger/api.h"
#include "badger/text.h"

#include <stdbool.h>
#include <stdint.h>

/** @brief A fraction in lowest terms. */
typedef struct tb_fraction
{
    int64_t numerator;   /**< Above the line, with the sign; never `INT64_MIN`. */
    int64_t denominator; /**< Below the line; above zero, and 1 for a whole number. */
} tb_fraction;

/** @brief Zero, to begin a fraction with. */
#define TB_FRACTION_ZERO {0, 1}

/**
 * @brief Make a fraction of two numbers, in lowest terms.
 * @param numerator Any number.
 * @param denominator Any number; a negative one turns the sign.
 * @param[out] result Required; the fraction, unchanged on failure.
 * @return false when the denominator is 0, or the fraction cannot be held.
 */
TB_API bool tb_fraction_make(int64_t numerator, int64_t denominator, tb_fraction *result);

/**
 * @brief Read a decimal number, as `1.5` or `-3`, exactly.
 * @param text A sign or none, digits, and perhaps a point with digits on either side of it.
 * @param[out] result Required; the fraction, unchanged on failure.
 * @return false when the text is no such number, or it cannot be held.
 */
TB_API bool tb_fraction_from_text(tb_text text, tb_fraction *result);

/** @brief Add two fractions.
 * @param left A fraction. @param right Another.
 * @param[out] result Required; the sum, unchanged on failure. It may be where either came from.
 * @return false on overflow. */
TB_API bool tb_fraction_add(tb_fraction left, tb_fraction right, tb_fraction *result);

/** @brief Take one fraction from another.
 * @param left A fraction. @param right What is taken from it.
 * @param[out] result Required; the difference, unchanged on failure. It may be where either came
 * from.
 * @return false on overflow. */
TB_API bool tb_fraction_subtract(tb_fraction left, tb_fraction right, tb_fraction *result);

/** @brief Multiply two fractions.
 * @param left A fraction. @param right Another.
 * @param[out] result Required; the product, unchanged on failure. It may be where either came from.
 * @return false on overflow, which the product itself does and no step before it. */
TB_API bool tb_fraction_multiply(tb_fraction left, tb_fraction right, tb_fraction *result);

/** @brief Divide one fraction by another.
 * @param left A fraction. @param right What it is divided by.
 * @param[out] result Required; the quotient, unchanged on failure. It may be where either came
 * from.
 * @return false when `right` is zero, and on overflow. */
TB_API bool tb_fraction_divide(tb_fraction left, tb_fraction right, tb_fraction *result);

/** @brief Compare two fractions, exactly and whatever their size.
 * @param left A fraction. @param right Another.
 * @return Below zero, zero or above, as `left` is below, equal to or above `right`. */
TB_API int tb_fraction_compare(tb_fraction left, tb_fraction right);

/** @brief The nearest floating-point number, for what need not be exact, as seconds of playback.
 * @param fraction A fraction. @return The number, which may be off by rounding. */
TB_API double tb_fraction_to_double(tb_fraction fraction);

#endif
