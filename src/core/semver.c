/* Semantic versions, read by hand to the grammar of Semantic Versioning
 * 2.0.0, so that each way a version can be wrong has its own reason and
 * place. */
#include "badger/semver.h"

#include "badger/assert.h"
#include "badger/str.h"

#include <stdbool.h>

/* A reader of one version's text. */
typedef struct tb_semver_reader
{
    const char *text;
    size_t at;
} tb_semver_reader;

static bool tb_semver_is_digit(char c)
{
    return c >= '0' && c <= '9';
}

static bool tb_semver_is_identifier_character(char c)
{
    return tb_semver_is_digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-';
}

/* A number: 0, or a digit 1 to 9 followed by digits, no more than
 * UINT64_MAX. */
static tb_semver_result tb_semver_number(tb_semver_reader *reader, uint64_t *value)
{
    const size_t start = reader->at;
    uint64_t total = 0;

    if (!tb_semver_is_digit(reader->text[reader->at]))
    {
        return TB_SEMVER_EXPECTED_NUMBER;
    }
    while (tb_semver_is_digit(reader->text[reader->at]))
    {
        const uint64_t digit = (uint64_t)(reader->text[reader->at] - '0');
        if (total > (UINT64_MAX - digit) / 10u)
        {
            reader->at = start;
            return TB_SEMVER_TOO_LARGE;
        }
        total = total * 10u + digit;
        reader->at++;
    }
    if (reader->text[start] == '0' && reader->at - start > 1)
    {
        reader->at = start;
        return TB_SEMVER_LEADING_ZERO;
    }
    *value = total;
    return TB_SEMVER_OK;
}

/* Dot-separated identifiers, up to the end of the text or `stop`. A
 * pre-release's numeric identifiers may not have a leading zero. */
static tb_semver_result tb_semver_identifiers(tb_semver_reader *reader, char stop,
                                              bool numbers_strict)
{
    for (;;)
    {
        const size_t start = reader->at;
        bool all_digits = true;
        while (tb_semver_is_identifier_character(reader->text[reader->at]))
        {
            all_digits = all_digits && tb_semver_is_digit(reader->text[reader->at]);
            reader->at++;
        }
        const size_t length = reader->at - start;
        const char next = reader->text[reader->at];
        if (length == 0 && (next == '.' || next == '\0' || next == stop))
        {
            return TB_SEMVER_EMPTY_IDENTIFIER;
        }
        if (length == 0 || (next != '.' && next != '\0' && next != stop))
        {
            return TB_SEMVER_INVALID_CHARACTER;
        }
        if (numbers_strict && all_digits && length > 1 && reader->text[start] == '0')
        {
            reader->at = start;
            return TB_SEMVER_LEADING_ZERO;
        }
        if (next != '.')
        {
            return TB_SEMVER_OK;
        }
        reader->at++;
    }
}

/* MAJOR.MINOR.PATCH, at the start of the text. */
static tb_semver_result tb_semver_core(tb_semver_reader *reader, tb_semver *version)
{
    uint64_t *const parts[] = {&version->major, &version->minor, &version->patch};

    for (size_t index = 0; index < 3; index++)
    {
        if (index > 0)
        {
            if (reader->text[reader->at] != '.')
            {
                return TB_SEMVER_EXPECTED_DOT;
            }
            reader->at++;
        }
        const tb_semver_result result = tb_semver_number(reader, parts[index]);
        if (result != TB_SEMVER_OK)
        {
            return result;
        }
    }
    return TB_SEMVER_OK;
}

static tb_semver_result tb_semver_read(tb_semver_reader *reader, tb_semver *version)
{
    tb_semver_result result = TB_SEMVER_OK;
    const char first = reader->text[0];

    if (first == '\0')
    {
        return TB_SEMVER_EMPTY;
    }
    if (first == 'v' || first == 'V')
    {
        return TB_SEMVER_PREFIX;
    }
    result = tb_semver_core(reader, version);
    if (result != TB_SEMVER_OK)
    {
        return result;
    }
    if (reader->text[reader->at] == '-')
    {
        reader->at++;
        const size_t start = reader->at;
        result = tb_semver_identifiers(reader, '+', true);
        if (result != TB_SEMVER_OK)
        {
            return result;
        }
        version->prerelease = reader->text + start;
        version->prerelease_length = reader->at - start;
    }
    if (reader->text[reader->at] == '+')
    {
        reader->at++;
        const size_t start = reader->at;
        result = tb_semver_identifiers(reader, '\0', false);
        if (result != TB_SEMVER_OK)
        {
            return result;
        }
        version->build = reader->text + start;
        version->build_length = reader->at - start;
    }
    if (reader->text[reader->at] != '\0')
    {
        return TB_SEMVER_TRAILING_CHARACTERS;
    }
    return TB_SEMVER_OK;
}

tb_semver_result tb_semver_parse(const char *text, tb_semver *version, size_t *error_at)
{
    tb_semver_reader reader = {text, 0};
    tb_semver found = TB_SEMVER_INIT;
    const tb_semver none = TB_SEMVER_INIT;

    TB_ASSERT(text != NULL && version != NULL);
    const tb_semver_result result = tb_semver_read(&reader, &found);
    *version = result == TB_SEMVER_OK ? found : none;
    if (error_at != NULL)
    {
        *error_at = result == TB_SEMVER_OK ? 0 : reader.at;
    }
    return result;
}

bool tb_semver_is_valid(const char *text)
{
    tb_semver version = TB_SEMVER_INIT;
    return tb_semver_parse(text, &version, NULL) == TB_SEMVER_OK;
}

static int tb_semver_order(uint64_t left, uint64_t right)
{
    if (left == right)
    {
        return 0;
    }
    return left < right ? -1 : 1;
}

/* An identifier of a pre-release. */
typedef struct tb_semver_identifier
{
    const char *text;
    size_t length;
    bool numeric;
} tb_semver_identifier;

static tb_semver_identifier tb_semver_next_identifier(const char *text, size_t length, size_t *at)
{
    tb_semver_identifier identifier = {text + *at, 0, true};

    while (*at < length && text[*at] != '.')
    {
        identifier.numeric = identifier.numeric && tb_semver_is_digit(text[*at]);
        identifier.length++;
        (*at)++;
    }
    if (*at < length)
    {
        (*at)++;
    }
    return identifier;
}

static int tb_semver_compare_identifiers(const tb_semver_identifier *left,
                                         const tb_semver_identifier *right)
{
    if (left->numeric && right->numeric)
    {
        /* Numbers without leading zeros: the longer is the larger. */
        if (left->length != right->length)
        {
            return left->length < right->length ? -1 : 1;
        }
        for (size_t index = 0; index < left->length; index++)
        {
            if (left->text[index] != right->text[index])
            {
                return left->text[index] < right->text[index] ? -1 : 1;
            }
        }
        return 0;
    }
    if (left->numeric != right->numeric)
    {
        return left->numeric ? -1 : 1;
    }
    const size_t shorter = left->length < right->length ? left->length : right->length;
    for (size_t index = 0; index < shorter; index++)
    {
        if (left->text[index] != right->text[index])
        {
            return (unsigned char)left->text[index] < (unsigned char)right->text[index] ? -1 : 1;
        }
    }
    return tb_semver_order(left->length, right->length);
}

int tb_semver_compare(const tb_semver *left, const tb_semver *right)
{
    size_t left_at = 0;
    size_t right_at = 0;
    int order = 0;

    TB_ASSERT(left != NULL && right != NULL);
    order = tb_semver_order(left->major, right->major);
    if (order == 0)
    {
        order = tb_semver_order(left->minor, right->minor);
    }
    if (order == 0)
    {
        order = tb_semver_order(left->patch, right->patch);
    }
    if (order != 0)
    {
        return order;
    }
    if (left->prerelease_length == 0 || right->prerelease_length == 0)
    {
        /* A pre-release precedes the release it leads to. */
        return tb_semver_order(right->prerelease_length, left->prerelease_length);
    }
    while (left_at < left->prerelease_length && right_at < right->prerelease_length)
    {
        const tb_semver_identifier a =
            tb_semver_next_identifier(left->prerelease, left->prerelease_length, &left_at);
        const tb_semver_identifier b =
            tb_semver_next_identifier(right->prerelease, right->prerelease_length, &right_at);
        order = tb_semver_compare_identifiers(&a, &b);
        if (order != 0)
        {
            return order;
        }
    }
    return tb_semver_order(left->prerelease_length - left_at, right->prerelease_length - right_at);
}

const char *tb_semver_result_name(tb_semver_result result)
{
    switch (result)
    {
    case TB_SEMVER_OK:
        return "a semantic version";
    case TB_SEMVER_EMPTY:
        return "no version given; expected MAJOR.MINOR.PATCH, such as 0.1.0";
    case TB_SEMVER_PREFIX:
        return "a version has no 'v' before it; expected MAJOR.MINOR.PATCH, such as 0.1.0";
    case TB_SEMVER_EXPECTED_NUMBER:
        return "expected a number; a version is MAJOR.MINOR.PATCH, such as 0.1.0";
    case TB_SEMVER_EXPECTED_DOT:
        return "expected a dot; a version is MAJOR.MINOR.PATCH, such as 0.1.0";
    case TB_SEMVER_LEADING_ZERO:
        return "a number has a leading zero";
    case TB_SEMVER_TOO_LARGE:
        return "a number is too large";
    case TB_SEMVER_EMPTY_IDENTIFIER:
        return "an empty identifier after '-', '+' or '.'";
    case TB_SEMVER_INVALID_CHARACTER:
        return "a pre-release or build holds a character other than ASCII letters, digits, "
               "hyphens and dots";
    case TB_SEMVER_TRAILING_CHARACTERS:
        return "unexpected text after the version; a pre-release follows '-', a build '+'";
    }
    return "unknown result";
}
