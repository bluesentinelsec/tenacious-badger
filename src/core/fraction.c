/* Exact fractions of 64-bit numbers. Each operation divides by what its parts
 * have in common before it multiplies, so that numbers stay small. */
#include "badger/fraction.h"

#include "badger/assert.h"

/* Every numerator and its negative can be held. */
#define TB_FRACTION_LIMIT INT64_MAX

static void tb_fraction_check(tb_fraction fraction)
{
    TB_ASSERT_MSG(fraction.denominator > 0, "not a fraction; begin with TB_FRACTION_ZERO");
    TB_ASSERT(fraction.numerator != INT64_MIN);
    (void)fraction;
}

static uint64_t tb_fraction_size(int64_t number)
{
    return number < 0 ? UINT64_C(0) - (uint64_t)number : (uint64_t)number;
}

static uint64_t tb_fraction_common(uint64_t left, uint64_t right)
{
    /* Mostly both are in one unit, or one of them is whole, and a division is slow. */
    if (left == right || right == 1)
    {
        return right;
    }
    while (right != 0)
    {
        const uint64_t rest = left % right;
        left = right;
        right = rest;
    }
    return left;
}

/* The greatest divisor of two numbers, the second of them above zero. */
static int64_t tb_fraction_divisor(int64_t number, int64_t positive)
{
    return (int64_t)tb_fraction_common(tb_fraction_size(number), (uint64_t)positive);
}

/* Multiply numbers that are not INT64_MIN; false when the product is beyond the limit. */
static bool tb_fraction_times(int64_t left, int64_t right, int64_t *product)
{
    const uint64_t one = tb_fraction_size(left);
    const uint64_t other = tb_fraction_size(right);
    if (right == 1)
    {
        *product = left;
        return true;
    }
    if (other != 0 && one > (uint64_t)TB_FRACTION_LIMIT / other)
    {
        return false;
    }
    *product = left * right;
    return true;
}

static bool tb_fraction_plus(int64_t left, int64_t right, int64_t *sum)
{
    if ((right > 0 && left > TB_FRACTION_LIMIT - right) ||
        (right < 0 && left < -TB_FRACTION_LIMIT - right))
    {
        return false;
    }
    *sum = left + right;
    return true;
}

bool tb_fraction_make(int64_t numerator, int64_t denominator, tb_fraction *result)
{
    const bool negative = (numerator < 0) != (denominator < 0);
    uint64_t above = tb_fraction_size(numerator);
    uint64_t below = tb_fraction_size(denominator);
    uint64_t common = 0;
    TB_ASSERT(result != NULL);
    if (below == 0)
    {
        return false;
    }
    common = tb_fraction_common(above, below);
    above /= common;
    below /= common;
    if (above > (uint64_t)TB_FRACTION_LIMIT || below > (uint64_t)TB_FRACTION_LIMIT)
    {
        return false;
    }
    result->numerator = negative ? -(int64_t)above : (int64_t)above;
    result->denominator = (int64_t)below;
    return true;
}

bool tb_fraction_from_text(tb_text text, tb_fraction *result)
{
    const bool negative = tb_text_starts_with(text, TB_TEXT("-"));
    int64_t numerator = 0;
    int64_t denominator = 1;
    size_t digits = 0;
    size_t zeros = 0; /* At the end of the decimals so far, which change nothing. */
    bool is_decimal = false;
    TB_ASSERT(result != NULL);
    for (size_t at = negative || tb_text_starts_with(text, TB_TEXT("+")) ? 1 : 0; at < text.length;
         at++)
    {
        const char byte = text.bytes[at];
        if (byte == '.' && !is_decimal)
        {
            is_decimal = true;
            continue;
        }
        if (byte < '0' || byte > '9')
        {
            return false;
        }
        digits++;
        if (is_decimal && byte == '0')
        {
            zeros++;
            continue;
        }
        for (size_t count = is_decimal ? zeros + 1 : 0; count > 0; count--)
        {
            if (!tb_fraction_times(denominator, 10, &denominator) ||
                !tb_fraction_times(numerator, count > 1 ? 10 : 1, &numerator))
            {
                return false;
            }
        }
        zeros = 0;
        if (!tb_fraction_times(numerator, 10, &numerator) ||
            !tb_fraction_plus(numerator, byte - '0', &numerator))
        {
            return false;
        }
    }
    return digits > 0 && tb_fraction_make(negative ? -numerator : numerator, denominator, result);
}

bool tb_fraction_add(tb_fraction left, tb_fraction right, tb_fraction *result)
{
    int64_t common = 0;
    int64_t one = 0;
    int64_t other = 0;
    int64_t sum = 0;
    int64_t below = 0;
    int64_t again = 0;
    tb_fraction_check(left);
    tb_fraction_check(right);
    TB_ASSERT(result != NULL);
    common = tb_fraction_divisor(left.denominator, right.denominator);
    if (!tb_fraction_times(left.numerator, right.denominator / common, &one) ||
        !tb_fraction_times(right.numerator, left.denominator / common, &other) ||
        !tb_fraction_plus(one, other, &sum))
    {
        return false;
    }
    /* Only a divisor of `common` can be left in both. */
    again = tb_fraction_divisor(sum, common);
    if (!tb_fraction_times(left.denominator / common, right.denominator / again, &below))
    {
        return false;
    }
    result->numerator = sum / again;
    result->denominator = below;
    return true;
}

bool tb_fraction_subtract(tb_fraction left, tb_fraction right, tb_fraction *result)
{
    tb_fraction_check(right);
    right.numerator = -right.numerator;
    return tb_fraction_add(left, right, result);
}

bool tb_fraction_multiply(tb_fraction left, tb_fraction right, tb_fraction *result)
{
    int64_t across = 0;
    int64_t back = 0;
    int64_t above = 0;
    int64_t below = 0;
    tb_fraction_check(left);
    tb_fraction_check(right);
    TB_ASSERT(result != NULL);
    across = tb_fraction_divisor(left.numerator, right.denominator);
    back = tb_fraction_divisor(right.numerator, left.denominator);
    if (!tb_fraction_times(left.numerator / across, right.numerator / back, &above) ||
        !tb_fraction_times(left.denominator / back, right.denominator / across, &below))
    {
        return false;
    }
    result->numerator = above;
    result->denominator = below;
    return true;
}

bool tb_fraction_divide(tb_fraction left, tb_fraction right, tb_fraction *result)
{
    tb_fraction turned = TB_FRACTION_ZERO;
    tb_fraction_check(right);
    /* What is in lowest terms stays so upside down. */
    return tb_fraction_make(right.denominator, right.numerator, &turned) &&
           tb_fraction_multiply(left, turned, result);
}

/* Compare two that are zero or above by their whole parts, and while those are equal by what is
 * left of them turned upside down, which reverses the order. */
static int tb_fraction_compare_sizes(uint64_t above, uint64_t below, uint64_t other_above,
                                     uint64_t other_below)
{
    int order = 1;
    for (;;)
    {
        const uint64_t whole = above / below;
        const uint64_t other_whole = other_above / other_below;
        const uint64_t rest = above % below;
        const uint64_t other_rest = other_above % other_below;
        if (whole != other_whole)
        {
            return whole < other_whole ? -order : order;
        }
        if (rest == 0 || other_rest == 0)
        {
            return rest == other_rest ? 0 : (rest == 0 ? -order : order);
        }
        above = below;
        below = rest;
        other_above = other_below;
        other_below = other_rest;
        order = -order;
    }
}

int tb_fraction_compare(tb_fraction left, tb_fraction right)
{
    const bool negative = left.numerator < 0;
    int order = 0;
    tb_fraction_check(left);
    tb_fraction_check(right);
    if (negative != (right.numerator < 0))
    {
        return negative ? -1 : 1;
    }
    order =
        tb_fraction_compare_sizes(tb_fraction_size(left.numerator), (uint64_t)left.denominator,
                                  tb_fraction_size(right.numerator), (uint64_t)right.denominator);
    return negative ? -order : order;
}

double tb_fraction_to_double(tb_fraction fraction)
{
    tb_fraction_check(fraction);
    return (double)fraction.numerator / (double)fraction.denominator;
}
