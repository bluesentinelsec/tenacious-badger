/* SPDX license identifiers: the ones in common use, an expression of them
 * joined by OR and AND, LicenseRef- for any other, and the nearest to one
 * mistyped. */
#include "badger/license.h"

#include "badger/assert.h"
#include "badger/str.h"

#include <stdint.h>

/* The identifiers known, from the SPDX License List: those in common use.
 * Within a family the newest version comes first, which a suggestion keeps. */
static const char *const tb_license_identifiers[] = {
    "0BSD",
    "AFL-3.0",
    "AGPL-3.0-only",
    "AGPL-3.0-or-later",
    "Apache-2.0",
    "Apache-1.1",
    "Artistic-2.0",
    "BlueOak-1.0.0",
    "BSD-1-Clause",
    "BSD-2-Clause",
    "BSD-2-Clause-Patent",
    "BSD-3-Clause",
    "BSD-3-Clause-Clear",
    "BSD-4-Clause",
    "BSL-1.0",
    "bzip2-1.0.6",
    "CC-BY-4.0",
    "CC-BY-3.0",
    "CC-BY-NC-4.0",
    "CC-BY-NC-SA-4.0",
    "CC-BY-ND-4.0",
    "CC-BY-SA-4.0",
    "CC-BY-SA-3.0",
    "CC0-1.0",
    "CDDL-1.1",
    "CDDL-1.0",
    "CECILL-2.1",
    "curl",
    "ECL-2.0",
    "EPL-2.0",
    "EPL-1.0",
    "EUPL-1.2",
    "EUPL-1.1",
    "GPL-3.0-only",
    "GPL-3.0-or-later",
    "GPL-2.0-only",
    "GPL-2.0-or-later",
    "GPL-1.0-only",
    "GPL-1.0-or-later",
    "ICU",
    "ISC",
    "LGPL-3.0-only",
    "LGPL-3.0-or-later",
    "LGPL-2.1-only",
    "LGPL-2.1-or-later",
    "LGPL-2.0-only",
    "LGPL-2.0-or-later",
    "libpng-2.0",
    "LPPL-1.3c",
    "MIT",
    "MIT-0",
    "MPL-2.0",
    "MPL-2.0-no-copyleft-exception",
    "MPL-1.1",
    "MS-PL",
    "MS-RL",
    "MulanPSL-2.0",
    "NCSA",
    "ODbL-1.0",
    "OFL-1.1",
    "OpenSSL",
    "OSL-3.0",
    "PostgreSQL",
    "PSF-2.0",
    "Python-2.0",
    "Ruby",
    "Unicode-3.0",
    "Unicode-DFS-2016",
    "Unlicense",
    "UPL-1.0",
    "Vim",
    "W3C",
    "WTFPL",
    "X11",
    "Zlib",
    "zlib-acknowledgement",
};

#define TB_LICENSE_COUNT (sizeof(tb_license_identifiers) / sizeof(tb_license_identifiers[0]))

/* An identifier SPDX leaves to its user: LicenseRef- and a name. */
#define TB_LICENSE_REFERENCE "LicenseRef-"

/* Longer identifiers than this are not compared for a suggestion. */
#define TB_LICENSE_SUGGESTION_LENGTH 40

/* The most edits a suggestion by spelling may need. */
#define TB_LICENSE_SUGGESTION_EDITS 2

size_t tb_license_count(void)
{
    return TB_LICENSE_COUNT;
}

const char *tb_license_at(size_t index)
{
    TB_ASSERT(index < TB_LICENSE_COUNT);
    return tb_license_identifiers[index];
}

static char tb_license_lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

/* Whether `length` bytes at `text` are one identifier known, or a
 * LicenseRef-. */
static bool tb_license_is_known(const char *text, size_t length)
{
    const size_t reference = tb_str_length(TB_LICENSE_REFERENCE);

    if (length > reference && tb_str_matches_at(text, 0, TB_LICENSE_REFERENCE))
    {
        for (size_t index = reference; index < length; index++)
        {
            const char c = text[index];
            const bool allowed = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                                 (c >= '0' && c <= '9') || c == '.' || c == '-';
            if (!allowed)
            {
                return false;
            }
        }
        return true;
    }
    for (size_t index = 0; index < TB_LICENSE_COUNT; index++)
    {
        const char *const known = tb_license_identifiers[index];
        if (tb_str_length(known) == length && tb_str_matches_at(text, 0, known) &&
            (text[length] == '\0' || text[length] == ' '))
        {
            return true;
        }
    }
    return false;
}

tb_license_result tb_license_check(const char *license)
{
    size_t total = 0;
    size_t start = 0;
    bool expect_identifier = true;

    TB_ASSERT(license != NULL);
    total = tb_str_length(license);
    if (total == 0)
    {
        return TB_LICENSE_EMPTY;
    }
    if (tb_str_equal(license, TB_LICENSE_PROPRIETARY))
    {
        return TB_LICENSE_OK;
    }
    while (start < total)
    {
        const size_t space = tb_str_find_char(license, start, TB_STR_END, ' ');
        const size_t end = space == TB_STR_NOT_FOUND ? total : space;
        const size_t length = end - start;
        if (length == 0)
        {
            /* Two spaces together, or one at either end. */
            return TB_LICENSE_EXPRESSION;
        }
        if (expect_identifier)
        {
            if (!tb_license_is_known(license + start, length))
            {
                const bool is_operator = (length == 2 && tb_str_matches_at(license, start, "OR")) ||
                                         (length == 3 && tb_str_matches_at(license, start, "AND"));
                return is_operator ? TB_LICENSE_EXPRESSION : TB_LICENSE_UNKNOWN;
            }
        }
        else if (!((length == 2 && tb_str_matches_at(license, start, "OR")) ||
                   (length == 3 && tb_str_matches_at(license, start, "AND"))))
        {
            return TB_LICENSE_EXPRESSION;
        }
        expect_identifier = !expect_identifier;
        start = end == total ? total : end + 1u;
        if (end < total && start == total)
        {
            return TB_LICENSE_EXPRESSION;
        }
    }
    return expect_identifier ? TB_LICENSE_EXPRESSION : TB_LICENSE_OK;
}

/* Whether `known` begins with `typed` and a hyphen, without regard to case. */
static bool tb_license_extends(const char *known, const char *typed, size_t typed_length)
{
    for (size_t index = 0; index < typed_length; index++)
    {
        if (tb_license_lower(known[index]) != tb_license_lower(typed[index]))
        {
            return false;
        }
    }
    return known[typed_length] == '-';
}

/* The version a family member names after `typed` and its hyphen: "3.0" of
 * "GPL-3.0-only" after "GPL". */
static size_t tb_license_version_length(const char *known, size_t typed_length)
{
    const size_t start = typed_length + 1u;
    const size_t dash = tb_str_find_char(known, start, TB_STR_END, '-');
    return (dash == TB_STR_NOT_FOUND ? tb_str_length(known) : dash) - start;
}

/* Whether two texts are the same but for case. */
static bool tb_license_same_but_case(const char *left, const char *right)
{
    size_t index = 0;
    while (left[index] != '\0' && tb_license_lower(left[index]) == tb_license_lower(right[index]))
    {
        index++;
    }
    return left[index] == '\0' && right[index] == '\0';
}

/* Every identifier `typed` begins whose version is the first such one's:
 * the newest, as the list orders a family. */
static size_t tb_license_suggest_family(const char *typed, const char **suggestions,
                                        size_t capacity)
{
    const size_t typed_length = tb_str_length(typed);
    const size_t version_start = typed_length + 1u;
    const char *newest = NULL;
    size_t newest_length = 0;
    size_t count = 0;

    for (size_t index = 0; index < TB_LICENSE_COUNT && count < capacity; index++)
    {
        const char *const known = tb_license_identifiers[index];
        if (!tb_license_extends(known, typed, typed_length))
        {
            continue;
        }
        const size_t version = tb_license_version_length(known, typed_length);
        if (newest == NULL)
        {
            newest = known;
            newest_length = version;
        }
        bool same_version = version == newest_length;
        for (size_t at = 0; same_version && at < version; at++)
        {
            same_version = known[version_start + at] == newest[version_start + at];
        }
        if (same_version)
        {
            suggestions[count] = known;
            count++;
        }
    }
    return count;
}

/* The edits between two short texts, without regard to case. */
static size_t tb_license_distance(const char *left, size_t left_length, const char *right,
                                  size_t right_length)
{
    size_t previous[TB_LICENSE_SUGGESTION_LENGTH + 1] = {0};
    size_t current[TB_LICENSE_SUGGESTION_LENGTH + 1] = {0};

    for (size_t column = 0; column <= right_length; column++)
    {
        previous[column] = column;
    }
    for (size_t row = 1; row <= left_length; row++)
    {
        current[0] = row;
        for (size_t column = 1; column <= right_length; column++)
        {
            const size_t substitution =
                previous[column - 1] +
                (tb_license_lower(left[row - 1]) == tb_license_lower(right[column - 1]) ? 0u : 1u);
            const size_t deletion = previous[column] + 1u;
            const size_t insertion = current[column - 1] + 1u;
            size_t best = substitution < deletion ? substitution : deletion;
            best = insertion < best ? insertion : best;
            current[column] = best;
        }
        for (size_t column = 0; column <= right_length; column++)
        {
            previous[column] = current[column];
        }
    }
    return previous[right_length];
}

size_t tb_license_suggest(const char *license, const char **suggestions, size_t capacity)
{
    const size_t typed_length = tb_str_length(license);
    const char *best = NULL;
    size_t best_distance = SIZE_MAX;

    TB_ASSERT(license != NULL && (suggestions != NULL || capacity == 0));
    if (capacity == 0 || typed_length == 0)
    {
        return 0;
    }
    for (size_t index = 0; index < TB_LICENSE_COUNT; index++)
    {
        if (tb_license_same_but_case(license, tb_license_identifiers[index]))
        {
            suggestions[0] = tb_license_identifiers[index];
            return 1;
        }
    }
    const size_t family = tb_license_suggest_family(license, suggestions, capacity);
    if (family > 0)
    {
        return family;
    }
    if (typed_length > TB_LICENSE_SUGGESTION_LENGTH)
    {
        return 0;
    }
    for (size_t index = 0; index < TB_LICENSE_COUNT; index++)
    {
        const char *const known = tb_license_identifiers[index];
        const size_t known_length = tb_str_length(known);
        if (known_length > TB_LICENSE_SUGGESTION_LENGTH)
        {
            continue;
        }
        const size_t distance = tb_license_distance(license, typed_length, known, known_length);
        if (distance < best_distance && distance < known_length)
        {
            best = known;
            best_distance = distance;
        }
    }
    if (best == NULL || best_distance > TB_LICENSE_SUGGESTION_EDITS)
    {
        return 0;
    }
    suggestions[0] = best;
    return 1;
}

const char *tb_license_result_name(tb_license_result result)
{
    switch (result)
    {
    case TB_LICENSE_OK:
        return "a license";
    case TB_LICENSE_EMPTY:
        return "no license given";
    case TB_LICENSE_UNKNOWN:
        return "is not an SPDX license identifier";
    case TB_LICENSE_EXPRESSION:
        return "is not an SPDX expression: identifiers joined by OR or AND";
    }
    return "unknown result";
}
