#include "system_text.h"

#include <stdbool.h>

/* ---------------------------------------------------------------------------
 * Names.
 * ------------------------------------------------------------------------- */

/* What stands for a byte that is not text. */
#define TB_NATIVE_SYSTEM_REPLACEMENT '?'

#define TB_NATIVE_SYSTEM_ASCII_END 0x80u
#define TB_NATIVE_SYSTEM_CONTROL_END 0x20u
#define TB_NATIVE_SYSTEM_DELETE 0x7Fu

static bool tb_native_system_is_between(unsigned char byte, unsigned char first, unsigned char last)
{
    return byte >= first && byte <= last;
}

static bool tb_native_system_is_continuation(unsigned char byte)
{
    return tb_native_system_is_between(byte, 0x80u, 0xBFu);
}

/* The length of the well-formed UTF-8 character that `bytes` begins with,
 * of which `available` are there: 1 to 4, or 0 when it begins with none.
 * The ranges are those of the Unicode Standard's table of well-formed byte
 * sequences, which leave out overlong forms, surrogates, and code points
 * past U+10FFFF. */
static size_t tb_native_system_character_length(const unsigned char *bytes, size_t available)
{
    const unsigned char lead = bytes[0];
    unsigned char second_first = 0x80u;
    unsigned char second_last = 0xBFu;
    size_t length = 0;

    if (lead < TB_NATIVE_SYSTEM_ASCII_END)
    {
        return 1;
    }
    if (tb_native_system_is_between(lead, 0xC2u, 0xDFu))
    {
        length = 2;
    }
    else if (tb_native_system_is_between(lead, 0xE0u, 0xEFu))
    {
        length = 3;
        if (lead == 0xE0u)
        {
            second_first = 0xA0u;
        }
        if (lead == 0xEDu)
        {
            second_last = 0x9Fu;
        }
    }
    else if (tb_native_system_is_between(lead, 0xF0u, 0xF4u))
    {
        length = 4;
        if (lead == 0xF0u)
        {
            second_first = 0x90u;
        }
        if (lead == 0xF4u)
        {
            second_last = 0x8Fu;
        }
    }
    if (length == 0 || length > available)
    {
        return 0;
    }
    if (!tb_native_system_is_between(bytes[1], second_first, second_last))
    {
        return 0;
    }
    for (size_t index = 2; index < length; index++)
    {
        if (!tb_native_system_is_continuation(bytes[index]))
        {
            return 0;
        }
    }
    return length;
}

static bool tb_native_system_is_control(unsigned char byte)
{
    return byte < TB_NATIVE_SYSTEM_CONTROL_END || byte == TB_NATIVE_SYSTEM_DELETE;
}

size_t tb_native_system_copy_text(char *destination, size_t capacity, const char *bytes,
                                  size_t length)
{
    const unsigned char *const source = (const unsigned char *)bytes;
    size_t read = 0;
    size_t written = 0;

    while (read < length && source[read] != 0)
    {
        size_t character = tb_native_system_character_length(source + read, length - read);
        bool is_text = character != 0;

        if (character == 1 && tb_native_system_is_control(source[read]))
        {
            is_text = false;
        }
        if (!is_text)
        {
            character = 1;
        }
        /* One byte is kept for the terminator. */
        if (written + character + 1 > capacity)
        {
            break;
        }
        if (!is_text)
        {
            destination[written] = TB_NATIVE_SYSTEM_REPLACEMENT;
            written++;
            read++;
            continue;
        }
        for (size_t index = 0; index < character; index++)
        {
            destination[written + index] = (char)source[read + index];
        }
        written += character;
        read += character;
    }
    destination[written] = '\0';
    return written;
}

/* ---------------------------------------------------------------------------
 * Units.
 * ------------------------------------------------------------------------- */

uint64_t tb_native_system_scale(uint64_t value, uint64_t numerator, uint64_t denominator)
{
    /* The whole units and what is left over are scaled apart, so that only
     * an answer that is itself too large overflows. */
    const uint64_t whole = value / denominator;
    const uint64_t rest = value % denominator;
    const uint64_t rest_scaled = rest * numerator / denominator;

    if (numerator != 0 && whole > (UINT64_MAX - rest_scaled) / numerator)
    {
        return UINT64_MAX;
    }
    return whole * numerator + rest_scaled;
}

/* ---------------------------------------------------------------------------
 * Versions.
 * ------------------------------------------------------------------------- */

#define TB_NATIVE_SYSTEM_DECIMAL_BASE 10u

/* Decimal digits of the largest 64-bit number. */
#define TB_NATIVE_SYSTEM_DIGITS_MAX ((size_t)20)

static bool tb_native_system_is_digit(char character)
{
    return character >= '0' && character <= '9';
}

void tb_native_system_parse_version(const char *text,
                                    uint32_t numbers[TB_NATIVE_SYSTEM_VERSION_NUMBERS])
{
    const char *at = text;

    for (size_t index = 0; index < TB_NATIVE_SYSTEM_VERSION_NUMBERS; index++)
    {
        numbers[index] = 0;
    }
    for (size_t index = 0; index < TB_NATIVE_SYSTEM_VERSION_NUMBERS; index++)
    {
        uint64_t value = 0;

        if (!tb_native_system_is_digit(*at))
        {
            return;
        }
        while (tb_native_system_is_digit(*at))
        {
            /* Kept at 32 bits' most, so the next digit cannot overflow. */
            value = value * TB_NATIVE_SYSTEM_DECIMAL_BASE + (uint64_t)(*at - '0');
            if (value > UINT32_MAX)
            {
                value = UINT32_MAX;
            }
            at++;
        }
        numbers[index] = (uint32_t)value;
        if (*at != '.')
        {
            return;
        }
        at++;
    }
}

size_t tb_native_system_format_numbers(char *destination, size_t capacity, const uint64_t *numbers,
                                       size_t count)
{
    size_t written = 0;

    for (size_t index = 0; index < count; index++)
    {
        char digits[TB_NATIVE_SYSTEM_DIGITS_MAX] = {0};
        uint64_t value = numbers[index];
        size_t digit_count = 0;
        size_t needed = 0;

        /* The digits come out last first. */
        do
        {
            digits[digit_count] = (char)('0' + (char)(value % TB_NATIVE_SYSTEM_DECIMAL_BASE));
            digit_count++;
            value /= TB_NATIVE_SYSTEM_DECIMAL_BASE;
        } while (value != 0);
        needed = digit_count;
        if (index > 0)
        {
            needed++;
        }
        /* One byte is kept for the terminator. */
        if (written + needed + 1 > capacity)
        {
            break;
        }
        if (index > 0)
        {
            destination[written] = '.';
            written++;
        }
        for (size_t digit = 0; digit < digit_count; digit++)
        {
            destination[written] = digits[digit_count - 1 - digit];
            written++;
        }
    }
    destination[written] = '\0';
    return written;
}
