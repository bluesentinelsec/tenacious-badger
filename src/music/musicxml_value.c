/* The values of MusicXML: what a text may be by its base, its words, its
 * pattern and its limits, as the schema's simple types say. */
#include "musicxml_internal.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/str.h"
#include "badger/utf8.h"

#include <string.h>

/* White space as XML has it. */
#define TB_MX_SPACES TB_TEXT(" \t\r\n")
#define TB_MX_HEXADECIMAL TB_TEXT("0123456789ABCDEF")
/* Past any limit of the schema. */
#define TB_MX_HUGE INT32_C(1000000000)

/* A decimal number as far as the limits need it, which are all whole. */
typedef struct tb_mx_number
{
    bool negative;
    int32_t whole; /* At most TB_MX_HUGE. */
    bool has_fraction;
} tb_mx_number;

/* -------------------------------------------------------------------------
 * Texts.
 * ------------------------------------------------------------------------- */

static bool tb_mx_is_space(char byte)
{
    return byte == ' ' || byte == '\t' || byte == '\n' || byte == '\r';
}

tb_text tb_mx_trim(tb_text text)
{
    /* As nearly every value is. */
    if (text.length == 0 ||
        (!tb_mx_is_space(text.bytes[0]) && !tb_mx_is_space(text.bytes[text.length - 1])))
    {
        return text;
    }
    return tb_text_trim(text, TB_MX_SPACES);
}

void tb_mx_copy(char *output, size_t size, tb_text text)
{
    size_t length = text.length;
    TB_ASSERT(output != NULL && size > 0);
    if (length >= size)
    {
        length = size - 1;
        (void)tb_utf8_boundary(text.bytes, text.length, length, &length);
    }
    if (length > 0)
    {
        memcpy(output, text.bytes, length);
    }
    output[length] = '\0';
}

bool tb_mx_add_name(char *output, size_t size, tb_text name)
{
    static const char more[] = ", ...";
    const size_t length = tb_str_length(output);
    const size_t separator = length > 0 ? 2 : 0;
    /* Room for the name in its quotes, and for `more` after it. */
    if (length + separator + name.length + 2 + sizeof(more) > size)
    {
        (void)tb_fmt_buffer(output + length, size - length, "%s", more);
        return false;
    }
    (void)tb_fmt_buffer(output + length, size - length, "%s`%.*s`", separator > 0 ? ", " : "",
                        (int)name.length, name.bytes);
    return true;
}

/* Whether a trimmed text is a word once each run of white space in it is one space. */
static bool tb_mx_is_word(tb_text text, tb_text word)
{
    size_t at = 0;
    for (size_t index = 0; index < word.length; index++)
    {
        if (at >= text.length)
        {
            return false;
        }
        if (word.bytes[index] == ' ')
        {
            const size_t count = tb_text_span(text, at, TB_TEXT_END, TB_MX_SPACES);
            if (count == 0)
            {
                return false;
            }
            at += count;
            continue;
        }
        if (text.bytes[at] != word.bytes[index])
        {
            return false;
        }
        at++;
    }
    return at == text.length;
}

/* -------------------------------------------------------------------------
 * Numbers and dates.
 * ------------------------------------------------------------------------- */

/* Read digits at a place. Returns how many there are; the number stops growing at TB_MX_HUGE. */
static size_t tb_mx_read_digits(tb_text text, size_t at, int32_t *number)
{
    const size_t count = tb_text_span(text, at, TB_TEXT_END, TB_TEXT_DIGITS);
    *number = 0;
    for (size_t index = 0; index < count; index++)
    {
        const int32_t digit = text.bytes[at + index] - '0';
        *number = *number < TB_MX_HUGE / 10 ? *number * 10 + digit : TB_MX_HUGE;
    }
    return count;
}

static bool tb_mx_read_number(tb_text text, bool whole_only, tb_mx_number *number)
{
    size_t at = 0;
    size_t digits = 0;
    size_t decimals = 0;
    memset(number, 0, sizeof(*number));
    if (text.length > 0 && (text.bytes[0] == '-' || text.bytes[0] == '+'))
    {
        number->negative = text.bytes[0] == '-';
        at = 1;
    }
    digits = tb_mx_read_digits(text, at, &number->whole);
    at += digits;
    if (!whole_only && at < text.length && text.bytes[at] == '.')
    {
        at++;
        decimals = tb_text_span(text, at, TB_TEXT_END, TB_TEXT_DIGITS);
        number->has_fraction = tb_text_span(text, at, TB_TEXT_END, TB_TEXT("0")) < decimals;
        at += decimals;
    }
    return at == text.length && digits + decimals > 0;
}

/* Below zero, zero or above, as a number is below a limit, at it or above. */
static int tb_mx_compare_number(const tb_mx_number *number, int32_t limit)
{
    const int32_t whole = number->negative ? -number->whole : number->whole;
    if (whole != limit)
    {
        return whole < limit ? -1 : 1;
    }
    if (!number->has_fraction)
    {
        return 0;
    }
    return number->negative ? -1 : 1;
}

static bool tb_mx_is_number(tb_text text, const tb_mx_value *value)
{
    tb_mx_number number = TB_ZERO;
    if (!tb_mx_read_number(text, value->base != TB_MX_DECIMAL, &number))
    {
        return false;
    }
    if ((value->base == TB_MX_NON_NEGATIVE && tb_mx_compare_number(&number, 0) < 0) ||
        (value->base == TB_MX_POSITIVE && tb_mx_compare_number(&number, 1) < 0))
    {
        return false;
    }
    if (((value->limits & TB_MX_AT_LEAST) != 0 &&
         tb_mx_compare_number(&number, value->least) < 0) ||
        ((value->limits & TB_MX_MORE_THAN) != 0 &&
         tb_mx_compare_number(&number, value->least) <= 0))
    {
        return false;
    }
    return (value->limits & TB_MX_AT_MOST) == 0 || tb_mx_compare_number(&number, value->most) <= 0;
}

/* A year of four digits or more, a month and a day that it has. */
static bool tb_mx_is_date(tb_text text)
{
    static const int32_t lengths[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const size_t start = tb_text_starts_with(text, TB_TEXT("-")) ? 1 : 0;
    int32_t year = 0;
    int32_t month = 0;
    int32_t day = 0;
    const size_t digits = tb_mx_read_digits(text, start, &year);
    const size_t at = start + digits;
    /* Any number of years divided by 400 leaves what its last four digits do. */
    const int32_t cycle =
        digits < 4 ? 0
                   : (text.bytes[at - 4] - '0') * 1000 + (text.bytes[at - 3] - '0') * 100 +
                         (text.bytes[at - 2] - '0') * 10 + text.bytes[at - 1] - '0';
    const bool leap = cycle % 4 == 0 && (cycle % 100 != 0 || cycle % 400 == 0);
    if (digits < 4 || year == 0 || (digits > 4 && text.bytes[start] == '0') ||
        text.length != at + 6 || text.bytes[at] != '-' || text.bytes[at + 3] != '-')
    {
        return false;
    }
    if (tb_mx_read_digits(text, at + 1, &month) != 2 || tb_mx_read_digits(text, at + 4, &day) != 2)
    {
        return false;
    }
    return month >= 1 && month <= 12 && day >= 1 &&
           day <= lengths[month - 1] + (month == 2 && leap ? 1 : 0);
}

/* -------------------------------------------------------------------------
 * Patterns.
 * ------------------------------------------------------------------------- */

static bool tb_mx_is_color(tb_text text)
{
    return (text.length == 7 || text.length == 9) && text.bytes[0] == '#' &&
           tb_text_span(text, 1, TB_TEXT_END, TB_MX_HEXADECIMAL) == text.length - 1;
}

/* Parts that are not empty, with a comma between them. */
static bool tb_mx_is_list(tb_text text)
{
    return text.length > 0 && !tb_text_starts_with(text, TB_TEXT(",")) &&
           !tb_text_ends_with(text, TB_TEXT(",")) &&
           tb_text_find(text, 0, TB_TEXT_END, TB_TEXT(",,")) == TB_TEXT_NOT_FOUND;
}

/* Whole numbers from 1 that do not begin with a zero, a comma and perhaps white space between. */
static bool tb_mx_is_number_list(tb_text text)
{
    size_t at = 0;
    for (;;)
    {
        const size_t digits = tb_text_span(text, at, TB_TEXT_END, TB_TEXT_DIGITS);
        if (digits == 0 || text.bytes[at] == '0')
        {
            return false;
        }
        at += digits;
        if (at == text.length)
        {
            return true;
        }
        if (text.bytes[at] != ',')
        {
            return false;
        }
        at++;
        at += tb_text_span(text, at, TB_TEXT_END, TB_MX_SPACES);
    }
}

/* Whether a text begins with a prefix and goes on. */
static bool tb_mx_extends(tb_text text, tb_text prefix)
{
    return text.length > prefix.length && tb_text_starts_with(text, prefix);
}

static bool tb_mx_is_accidental_glyph(tb_text text)
{
    static const tb_text prefixes[] = {TB_TEXT_INIT("acc"), TB_TEXT_INIT("medRenFla"),
                                       TB_TEXT_INIT("medRenNatura"), TB_TEXT_INIT("medRenShar"),
                                       TB_TEXT_INIT("kievanAccidental")};
    for (size_t index = 0; index < sizeof(prefixes) / sizeof(prefixes[0]); index++)
    {
        if (tb_mx_extends(text, prefixes[index]))
        {
            return true;
        }
    }
    return false;
}

static bool tb_mx_is_wavy_line_glyph(tb_text text)
{
    const tb_text first = TB_TEXT("guitar");
    const tb_text last = TB_TEXT("VibratoStroke");
    return tb_mx_extends(text, TB_TEXT("wiggle")) ||
           (text.length >= first.length + last.length && tb_text_starts_with(text, first) &&
            tb_text_ends_with(text, last));
}

static bool tb_mx_fits_pattern(tb_text text, tb_mx_pattern pattern)
{
    switch (pattern)
    {
    case TB_MX_PATTERN_NONE:
        return true;
    case TB_MX_PATTERN_COLOR:
        return tb_mx_is_color(text);
    case TB_MX_PATTERN_COMMA_SEPARATED:
        return tb_mx_is_list(text);
    case TB_MX_PATTERN_ACCIDENTAL_GLYPH:
        return tb_mx_is_accidental_glyph(text);
    case TB_MX_PATTERN_CODA_GLYPH:
        return tb_text_starts_with(text, TB_TEXT("coda"));
    case TB_MX_PATTERN_LYRICS_GLYPH:
        return tb_mx_extends(text, TB_TEXT("lyrics"));
    case TB_MX_PATTERN_PICTOGRAM_GLYPH:
        return tb_mx_extends(text, TB_TEXT("pict"));
    case TB_MX_PATTERN_SEGNO_GLYPH:
        return tb_text_starts_with(text, TB_TEXT("segno"));
    case TB_MX_PATTERN_WAVY_LINE_GLYPH:
        return tb_mx_is_wavy_line_glyph(text);
    case TB_MX_PATTERN_TIME_ONLY:
        return tb_mx_is_number_list(text);
    case TB_MX_PATTERN_ENDING_NUMBER:
        return text.length == 0 || tb_mx_is_number_list(text);
    case TB_MX_PATTERN_NO_TIME_ZONE:
        return tb_text_find_any(text, 0, TB_TEXT_END, TB_TEXT(":Z")) == TB_TEXT_NOT_FOUND;
    }
    return false;
}

/* -------------------------------------------------------------------------
 * Values.
 * ------------------------------------------------------------------------- */

/* Letters, then groups of letters and digits, each of 1 to 8 with a hyphen between. */
static bool tb_mx_is_language(tb_text text)
{
    tb_text_splitter splitter = tb_text_split(text, TB_TEXT("-"));
    tb_text part = TB_ZERO;
    bool first = true;
    while (tb_text_split_next(&splitter, &part))
    {
        size_t count = 0;
        for (size_t index = 0; index < part.length; index++)
        {
            const char byte = part.bytes[index];
            const bool letter = (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z');
            count += letter || (!first && byte >= '0' && byte <= '9') ? 1 : 0;
        }
        if (count == 0 || count > 8 || count != part.length)
        {
            return false;
        }
        first = false;
    }
    return !first;
}

/* A name that could be an ID: one with no colon. */
static bool tb_mx_is_id(tb_text text)
{
    return tb_xml_is_name(text) &&
           tb_text_find_char(text, 0, TB_TEXT_END, ':') == TB_TEXT_NOT_FOUND;
}

static bool tb_mx_fits_base(tb_text text, const tb_mx_value *value)
{
    switch (value->base)
    {
    case TB_MX_STRING:
    case TB_MX_TOKEN:
    case TB_MX_URI:
        return true;
    case TB_MX_NMTOKEN:
        return tb_xml_is_name_token(text);
    case TB_MX_DECIMAL:
    case TB_MX_INTEGER:
    case TB_MX_NON_NEGATIVE:
    case TB_MX_POSITIVE:
        return tb_mx_is_number(text, value);
    case TB_MX_DATE:
        return tb_mx_is_date(text);
    case TB_MX_ID:
    case TB_MX_IDREF:
        return tb_mx_is_id(text);
    case TB_MX_LANGUAGE:
        return tb_mx_is_language(text);
    case TB_MX_UNION:
        break;
    }
    return false;
}

/* Whether a text is a value of a kind that is no union. */
static bool tb_mx_is_plain_value(tb_text text, const tb_mx_value *value)
{
    const tb_text trimmed = value->base == TB_MX_STRING ? text : tb_mx_trim(text);
    if (value->word_count > 0)
    {
        for (size_t index = 0; index < value->word_count; index++)
        {
            const tb_text word = tb_mx_words[value->first_word + index];
            if (value->base == TB_MX_STRING ? tb_text_equal(text, word)
                                            : tb_mx_is_word(trimmed, word))
            {
                return true;
            }
        }
        return false;
    }
    if ((value->limits & TB_MX_LENGTH) != 0 && trimmed.length < (size_t)value->least)
    {
        return false;
    }
    return tb_mx_fits_base(trimmed, value) && tb_mx_fits_pattern(trimmed, value->pattern);
}

bool tb_mx_is_value(tb_text text, size_t kind)
{
    const tb_mx_value *const value = &tb_mx_values[kind];
    if (value->base == TB_MX_UNION)
    {
        return tb_mx_is_plain_value(text, &tb_mx_values[value->members[0]]) ||
               tb_mx_is_plain_value(text, &tb_mx_values[value->members[1]]);
    }
    return tb_mx_is_plain_value(text, value);
}

/* What a kind of value is in words, before its limits. */
static const char *tb_mx_phrase(const tb_mx_value *value)
{
    static const char *const patterns[] = {
        "",
        "a color, as `#40800080` or `#800080`",
        "parts with a comma between them",
        "a SMuFL name of an accidental, as `accidentalSharp`",
        "a SMuFL name that begins with `coda`",
        "a SMuFL name that begins with `lyrics`",
        "a SMuFL name that begins with `pict`",
        "a SMuFL name that begins with `segno`",
        "a SMuFL name of a wavy line, as `wiggleTrill`",
        "whole numbers from 1 with a comma between them",
        "whole numbers from 1 with a comma between them, or nothing",
        "a date, as `2027-01-31`"};
    static const char *const bases[] = {"a text",
                                        "a text",
                                        "a word",
                                        "a number",
                                        "a whole number",
                                        "a whole number from 0",
                                        "a whole number from 1",
                                        "a date, as `2027-01-31`",
                                        "a name for the element",
                                        "the name of another element",
                                        "an address",
                                        "a language, as `en` or `de-CH`",
                                        "one of two kinds of value"};
    return value->pattern != TB_MX_PATTERN_NONE ? patterns[value->pattern] : bases[value->base];
}

/* Add what a kind of value that is no union may be. */
static void tb_mx_add_description(const tb_mx_value *value, char *output, size_t size)
{
    const size_t length = tb_str_length(output);
    const char *phrase = tb_mx_phrase(value);
    const char *before = "";
    if (value->word_count > 0)
    {
        for (size_t index = 0; index < value->word_count; index++)
        {
            const tb_text word = tb_mx_words[value->first_word + index];
            if (!tb_mx_add_name(output, size, word))
            {
                break;
            }
        }
        return;
    }
    if (length > 0)
    {
        before = ", or ";
    }
    /* The limits say more than the base does of where its numbers begin. */
    if ((value->limits & (TB_MX_AT_LEAST | TB_MX_MORE_THAN)) != 0)
    {
        phrase = value->base == TB_MX_DECIMAL ? "a number" : "a whole number";
    }
    output += length;
    size -= length;
    if ((value->limits & TB_MX_LENGTH) != 0)
    {
        (void)tb_fmt_buffer(output, size, "%sa text that is not empty", before);
    }
    else if ((value->limits & TB_MX_MORE_THAN) != 0)
    {
        (void)tb_fmt_buffer(output, size, "%s%s above %d", before, phrase, (int)value->least);
    }
    else if ((value->limits & TB_MX_AT_MOST) != 0)
    {
        (void)tb_fmt_buffer(output, size, "%s%s from %d to %d", before, phrase, (int)value->least,
                            (int)value->most);
    }
    else if ((value->limits & TB_MX_AT_LEAST) != 0)
    {
        (void)tb_fmt_buffer(output, size, "%s%s from %d", before, phrase, (int)value->least);
    }
    else
    {
        (void)tb_fmt_buffer(output, size, "%s%s", before, phrase);
    }
}

void tb_mx_describe_value(size_t kind, char *output, size_t size)
{
    const tb_mx_value *const value = &tb_mx_values[kind];
    output[0] = '\0';
    if (value->base != TB_MX_UNION)
    {
        tb_mx_add_description(value, output, size);
        return;
    }
    tb_mx_add_description(&tb_mx_values[value->members[0]], output, size);
    tb_mx_add_description(&tb_mx_values[value->members[1]], output, size);
}
