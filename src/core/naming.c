/* The names a project is known by: its binary and directory derived from
 * its display name with accented Latin letters folded, its identifier and
 * its module path, and the rules each is checked by. */
#include "badger/naming.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/str.h"
#include "badger/utf8.h"

#include <stdint.h>

/* The first and last code points the fold table covers: Latin-1's letters
 * and Latin Extended-A. */
#define TB_NAME_FOLD_FIRST 0xC0u
#define TB_NAME_FOLD_LAST 0x17Fu

/* What each code point from U+00C0 folds to, one entry each: a letter; a
 * digit naming a pair of letters in tb_name_fold_pairs; or '-' for none. */
static const char tb_name_fold_table[] =
    /* U+00C0 */ "AAAAAA0CEEEEIIII"
                 /* U+00D0 */ "DNOOOOO-OUUUUY12"
                 /* U+00E0 */ "aaaaaa3ceeeeiiii"
                 /* U+00F0 */ "dnooooo-ouuuuy4y"
                 /* U+0100 */ "AaAaAaCcCcCcCcDd"
                 /* U+0110 */ "DdEeEeEeEeEeGgGg"
                 /* U+0120 */ "GgGgHhHhIiIiIiIi"
                 /* U+0130 */ "Ii56JjKkkLlLlLlL"
                 /* U+0140 */ "lLlNnNnNnnNnOoOo"
                 /* U+0150 */ "Oo78RrRrRrSsSsSs"
                 /* U+0160 */ "SsTtTtTtUuUuUuUu"
                 /* U+0170 */ "UuUuWwYyYZzZzZzs";

/* The letters a digit of the fold table stands for. */
static const char *const tb_name_fold_pairs[] = {"AE", "TH", "ss", "ae", "th",
                                                 "IJ", "ij", "OE", "oe"};

/* The Windows device names, which no file may be named on Windows. */
static const char *const tb_name_windows_reserved[] = {
    "con",  "prn",  "aux",  "nul",  "com0", "com1", "com2", "com3", "com4", "com5", "com6", "com7",
    "com8", "com9", "lpt0", "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9"};

/* The names badger keeps for itself, as Go keeps test and example. */
static const char *const tb_name_badger_reserved[] = {"badger", "test", "example"};

/* What a display name gets after it to make a reserved one usable. */
#define TB_NAME_RESERVED_SUFFIX " Tool"

/* -------------------------------------------------------------------------
 * Characters.
 * ------------------------------------------------------------------------- */

static bool tb_name_is_upper(char c)
{
    return c >= 'A' && c <= 'Z';
}

static bool tb_name_is_lower(char c)
{
    return c >= 'a' && c <= 'z';
}

static bool tb_name_is_letter(char c)
{
    return tb_name_is_upper(c) || tb_name_is_lower(c);
}

static bool tb_name_is_digit(char c)
{
    return c >= '0' && c <= '9';
}

static char tb_name_lower(char c)
{
    return tb_name_is_upper(c) ? (char)(c - 'A' + 'a') : c;
}

static char tb_name_upper(char c)
{
    return tb_name_is_lower(c) ? (char)(c - 'a' + 'A') : c;
}

/* The ASCII a code point folds to: itself for a letter or digit, a letter or
 * two for an accented Latin letter; "" for anything else. */
static const char *tb_name_fold(uint32_t scalar, char *single)
{
    single[0] = '\0';
    single[1] = '\0';
    if (scalar < 0x80u)
    {
        const char c = (char)scalar;
        if (tb_name_is_letter(c) || tb_name_is_digit(c))
        {
            single[0] = c;
        }
        return single;
    }
    if (scalar < TB_NAME_FOLD_FIRST || scalar > TB_NAME_FOLD_LAST)
    {
        return single;
    }
    const char folded = tb_name_fold_table[scalar - TB_NAME_FOLD_FIRST];
    if (tb_name_is_digit(folded))
    {
        return tb_name_fold_pairs[folded - '0'];
    }
    if (folded != '-')
    {
        single[0] = folded;
    }
    return single;
}

/* Whether `name` equals one of `names`, without regard to case. */
static bool tb_name_is_one_of(const char *name, const char *const *names, size_t count)
{
    for (size_t index = 0; index < count; index++)
    {
        const char *const candidate = names[index];
        size_t at = 0;
        while (candidate[at] != '\0' && tb_name_lower(name[at]) == candidate[at])
        {
            at++;
        }
        if (candidate[at] == '\0' && name[at] == '\0')
        {
            return true;
        }
    }
    return false;
}

static bool tb_name_is_windows_device(const char *name)
{
    return tb_name_is_one_of(name, tb_name_windows_reserved,
                             sizeof(tb_name_windows_reserved) /
                                 sizeof(tb_name_windows_reserved[0]));
}

/* -------------------------------------------------------------------------
 * Binaries.
 * ------------------------------------------------------------------------- */

/* The rules of a binary that do not depend on its characters. */
static tb_name_result tb_name_check_reserved(const char *name)
{
    if (tb_name_is_windows_device(name))
    {
        return TB_NAME_RESERVED_BY_WINDOWS;
    }
    if (tb_name_is_one_of(name, tb_name_badger_reserved,
                          sizeof(tb_name_badger_reserved) / sizeof(tb_name_badger_reserved[0])))
    {
        return TB_NAME_RESERVED_BY_BADGER;
    }
    return TB_NAME_OK;
}

tb_name_result tb_name_check_binary(const char *name)
{
    size_t length = 0;

    TB_ASSERT(name != NULL);
    if (name[0] == '\0')
    {
        return TB_NAME_EMPTY;
    }
    for (length = 0; name[length] != '\0'; length++)
    {
        const char c = name[length];
        if (!tb_name_is_letter(c) && !tb_name_is_digit(c) && c != '-')
        {
            return TB_NAME_INVALID_CHARACTER;
        }
        if (c == '-' && name[length + 1] == '-')
        {
            return TB_NAME_DOUBLE_HYPHEN;
        }
    }
    if (!tb_name_is_letter(name[0]))
    {
        return TB_NAME_NOT_LETTER_FIRST;
    }
    if (name[length - 1] == '-')
    {
        return TB_NAME_HYPHEN_AT_END;
    }
    if (length > TB_NAME_BINARY_LIMIT)
    {
        return TB_NAME_TOO_LONG;
    }
    return tb_name_check_reserved(name);
}

/* Appends `text` to a name being made, with a hyphen first when one is
 * owed; false when it would pass the limit. */
static bool tb_name_append(char *name, size_t *length, const char *text, bool *hyphen)
{
    for (size_t index = 0; text[index] != '\0'; index++)
    {
        const size_t needed = *hyphen && *length > 0 ? 2u : 1u;
        if (*length + needed > TB_NAME_BINARY_LIMIT)
        {
            return false;
        }
        if (needed == 2u)
        {
            name[*length] = '-';
            (*length)++;
        }
        *hyphen = false;
        name[*length] = text[index];
        (*length)++;
    }
    return true;
}

tb_name_result tb_name_binary_from(const char *display, char *buffer, size_t capacity)
{
    char name[TB_NAME_BINARY_LIMIT + 1] = {0};
    const size_t total = tb_str_length(display);
    size_t length = 0;
    size_t offset = 0;
    bool hyphen = false;

    TB_ASSERT(display != NULL && buffer != NULL);
    while (offset < total)
    {
        uint32_t scalar = 0;
        size_t next = 0;
        char single[2] = {0};
        if (!tb_utf8_decode(display, total, offset, &scalar, &next))
        {
            /* A byte that is not UTF-8 separates, as any other character. */
            scalar = 0;
            next = offset + 1u;
        }
        offset = next;
        const char *const folded = tb_name_fold(scalar, single);
        if (folded[0] == '\0')
        {
            hyphen = true;
            continue;
        }
        if (!tb_name_append(name, &length, folded, &hyphen))
        {
            break;
        }
    }
    name[length] = '\0';
    if (length >= capacity)
    {
        return TB_NAME_NO_ROOM;
    }
    (void)tb_fmt_buffer(buffer, capacity, "%s", name);
    if (length == 0)
    {
        return TB_NAME_EMPTY;
    }
    if (!tb_name_is_letter(name[0]))
    {
        return TB_NAME_NOT_LETTER_FIRST;
    }
    return tb_name_check_reserved(name);
}

/* -------------------------------------------------------------------------
 * Suggestions and display names.
 * ------------------------------------------------------------------------- */

/* The display name with its words that begin with no letter moved to the
 * end: "3D Viewer" becomes "Viewer 3D". */
static bool tb_name_move_leading_words(const char *display, char *buffer, size_t capacity)
{
    const size_t total = tb_str_length(display);
    size_t start = 0;
    char binary[TB_NAME_CAPACITY] = {0};

    /* Skip words until one whose first folded character is a letter. */
    for (;;)
    {
        while (start < total && display[start] == ' ')
        {
            start++;
        }
        if (start >= total)
        {
            return false;
        }
        const size_t end = tb_str_find_char(display, start, TB_STR_END, ' ');
        char word[TB_NAME_CAPACITY] = {0};
        const size_t word_end = end == TB_STR_NOT_FOUND ? total : end;
        if (word_end - start >= sizeof(word))
        {
            return false;
        }
        (void)tb_fmt_buffer(word, sizeof(word), "%.*s", (int)(word_end - start), display + start);
        if (tb_name_binary_from(word, binary, sizeof(binary)) == TB_NAME_OK ||
            tb_name_binary_from(word, binary, sizeof(binary)) == TB_NAME_RESERVED_BY_WINDOWS ||
            tb_name_binary_from(word, binary, sizeof(binary)) == TB_NAME_RESERVED_BY_BADGER)
        {
            break;
        }
        start = word_end;
    }
    size_t lead_end = start;
    while (lead_end > 0 && display[lead_end - 1] == ' ')
    {
        lead_end--;
    }
    size_t lead_start = 0;
    while (lead_start < lead_end && display[lead_start] == ' ')
    {
        lead_start++;
    }
    size_t rest_end = total;
    while (rest_end > start && display[rest_end - 1] == ' ')
    {
        rest_end--;
    }
    const size_t written =
        tb_fmt_buffer(buffer, capacity, "%.*s %.*s", (int)(rest_end - start), display + start,
                      (int)(lead_end - lead_start), display + lead_start);
    return written < capacity;
}

bool tb_name_suggest(const char *display, char *buffer, size_t capacity)
{
    char binary[TB_NAME_CAPACITY] = {0};
    char suggestion[TB_NAME_CAPACITY] = {0};

    TB_ASSERT(display != NULL && buffer != NULL);
    tb_name_result result = tb_name_binary_from(display, binary, sizeof(binary));
    if (result == TB_NAME_NOT_LETTER_FIRST)
    {
        if (!tb_name_move_leading_words(display, suggestion, sizeof(suggestion)))
        {
            return false;
        }
        result = tb_name_binary_from(suggestion, binary, sizeof(binary));
    }
    else if (result == TB_NAME_RESERVED_BY_WINDOWS || result == TB_NAME_RESERVED_BY_BADGER)
    {
        const size_t written =
            tb_fmt_buffer(suggestion, sizeof(suggestion), "%c%s" TB_NAME_RESERVED_SUFFIX,
                          tb_name_upper(binary[0]), binary + 1);
        if (written >= sizeof(suggestion))
        {
            return false;
        }
        result = tb_name_binary_from(suggestion, binary, sizeof(binary));
    }
    else
    {
        return false;
    }
    if (result != TB_NAME_OK || tb_str_length(suggestion) >= capacity)
    {
        return false;
    }
    (void)tb_fmt_buffer(buffer, capacity, "%s", suggestion);
    return true;
}

bool tb_name_display_from_directory(const char *directory, char *buffer, size_t capacity)
{
    size_t length = 0;
    bool word_start = true;

    TB_ASSERT(directory != NULL && buffer != NULL);
    for (size_t index = 0; directory[index] != '\0'; index++)
    {
        char c = directory[index];
        if (c == '-' || c == '_' || c == ' ' || c == '.')
        {
            word_start = true;
            continue;
        }
        if (word_start && length > 0)
        {
            if (length + 1u >= capacity)
            {
                return false;
            }
            buffer[length] = ' ';
            length++;
        }
        if (word_start)
        {
            c = tb_name_upper(c);
        }
        word_start = false;
        if (length + 1u >= capacity)
        {
            return false;
        }
        buffer[length] = c;
        length++;
    }
    if (length == 0 || capacity == 0)
    {
        return false;
    }
    buffer[length] = '\0';
    return true;
}

/* -------------------------------------------------------------------------
 * Handles, identifiers and module paths.
 * ------------------------------------------------------------------------- */

tb_name_result tb_name_handle_from(const char *publisher, char *buffer, size_t capacity)
{
    const size_t total = tb_str_length(publisher);
    size_t length = 0;
    size_t offset = 0;

    TB_ASSERT(publisher != NULL && buffer != NULL);
    while (offset < total)
    {
        uint32_t scalar = 0;
        size_t next = 0;
        char single[2] = {0};
        if (!tb_utf8_decode(publisher, total, offset, &scalar, &next))
        {
            scalar = 0;
            next = offset + 1u;
        }
        offset = next;
        const char *folded = tb_name_fold(scalar, single);
        if (scalar == '-' && length > 0 && buffer[length - 1] != '-')
        {
            folded = "-";
        }
        for (size_t index = 0; folded[index] != '\0'; index++)
        {
            if (length + 1u >= capacity)
            {
                return TB_NAME_NO_ROOM;
            }
            buffer[length] = tb_name_lower(folded[index]);
            length++;
        }
    }
    while (length > 0 && buffer[length - 1] == '-')
    {
        length--;
    }
    if (capacity == 0)
    {
        return TB_NAME_NO_ROOM;
    }
    buffer[length] = '\0';
    return length == 0 ? TB_NAME_EMPTY : TB_NAME_OK;
}

/* Writes `format` with the handle and the binary lowercased. */
static tb_name_result tb_name_compose(const char *format, const char *handle, const char *binary,
                                      char *buffer, size_t capacity)
{
    char lower[TB_NAME_CAPACITY] = {0};
    size_t length = 0;

    for (length = 0; binary[length] != '\0'; length++)
    {
        if (length + 1u >= sizeof(lower))
        {
            return TB_NAME_NO_ROOM;
        }
        lower[length] = tb_name_lower(binary[length]);
    }
    const size_t written = tb_fmt_buffer(buffer, capacity, format, handle, lower);
    return written < capacity ? TB_NAME_OK : TB_NAME_NO_ROOM;
}

tb_name_result tb_name_identifier(const char *handle, const char *binary, char *buffer,
                                  size_t capacity)
{
    TB_ASSERT(handle != NULL && binary != NULL && buffer != NULL);
    const tb_name_result result =
        tb_name_compose("io.github.%s.%s", handle, binary, buffer, capacity);
    return result == TB_NAME_OK ? tb_name_check_identifier(buffer) : result;
}

tb_name_result tb_name_module(const char *handle, const char *binary, char *buffer, size_t capacity)
{
    TB_ASSERT(handle != NULL && binary != NULL && buffer != NULL);
    const tb_name_result result =
        tb_name_compose("github.com/%s/%s", handle, binary, buffer, capacity);
    return result == TB_NAME_OK ? tb_name_check_module(buffer) : result;
}

tb_name_result tb_name_namespace(const char *binary, char *buffer, size_t capacity)
{
    size_t length = 0;
    bool part_start = true;

    TB_ASSERT(binary != NULL && buffer != NULL);
    const tb_name_result checked = tb_name_check_binary(binary);
    if (checked != TB_NAME_OK)
    {
        return checked;
    }
    for (size_t index = 0; binary[index] != '\0'; index++)
    {
        const char c = binary[index];
        if (c == '-')
        {
            part_start = true;
            continue;
        }
        if (length + 1u >= capacity)
        {
            return TB_NAME_NO_ROOM;
        }
        buffer[length] = part_start ? tb_name_upper(c) : c;
        length++;
        part_start = false;
    }
    buffer[length] = '\0';
    return TB_NAME_OK;
}

tb_name_result tb_name_check_identifier(const char *identifier)
{
    size_t labels = 0;
    size_t label_length = 0;

    TB_ASSERT(identifier != NULL);
    if (identifier[0] == '\0')
    {
        return TB_NAME_EMPTY;
    }
    for (size_t index = 0;; index++)
    {
        const char c = identifier[index];
        if (c == '.' || c == '\0')
        {
            if (label_length == 0)
            {
                return TB_NAME_NOT_REVERSE_DNS;
            }
            labels++;
            label_length = 0;
            if (c == '\0')
            {
                break;
            }
            continue;
        }
        if (tb_name_is_upper(c))
        {
            return TB_NAME_NOT_LOWERCASE;
        }
        if (!tb_name_is_lower(c) && !tb_name_is_digit(c) && c != '-')
        {
            return TB_NAME_INVALID_CHARACTER;
        }
        label_length++;
    }
    return labels >= 2 ? TB_NAME_OK : TB_NAME_NOT_REVERSE_DNS;
}

/* One element of a module path, from `start` to `end`. */
static tb_name_result tb_name_check_element(const char *module, size_t start, size_t end,
                                            bool first)
{
    char element[TB_NAME_CAPACITY] = {0};
    bool dotted = false;

    if (end == start || module[start] == '.' || module[end - 1] == '.')
    {
        return TB_NAME_BAD_ELEMENT;
    }
    for (size_t index = start; index < end; index++)
    {
        const char c = module[index];
        if (tb_name_is_upper(c))
        {
            return TB_NAME_NOT_LOWERCASE;
        }
        if (!tb_name_is_lower(c) && !tb_name_is_digit(c) && c != '-' && c != '.' && c != '_' &&
            c != '~')
        {
            return TB_NAME_INVALID_CHARACTER;
        }
        dotted = dotted || c == '.';
    }
    if (first && !dotted)
    {
        return TB_NAME_NOT_FETCHABLE;
    }
    /* A device name is reserved with any extension: "con.txt" too. */
    const size_t dot = tb_str_find_char(module, start, end, '.');
    const size_t stem_end = dot == TB_STR_NOT_FOUND ? end : dot;
    if (stem_end - start < sizeof(element))
    {
        (void)tb_fmt_buffer(element, sizeof(element), "%.*s", (int)(stem_end - start),
                            module + start);
        if (tb_name_is_windows_device(element))
        {
            return TB_NAME_RESERVED_BY_WINDOWS;
        }
    }
    return TB_NAME_OK;
}

tb_name_result tb_name_check_module(const char *module)
{
    size_t total = 0;
    size_t start = 0;
    bool first = true;

    TB_ASSERT(module != NULL);
    total = tb_str_length(module);
    if (total == 0)
    {
        return TB_NAME_EMPTY;
    }
    while (start <= total)
    {
        const size_t slash = tb_str_find_char(module, start, TB_STR_END, '/');
        const size_t end = slash == TB_STR_NOT_FOUND ? total : slash;
        const tb_name_result result = tb_name_check_element(module, start, end, first);
        if (result != TB_NAME_OK)
        {
            return result;
        }
        first = false;
        start = end + 1u;
    }
    return TB_NAME_OK;
}

const char *tb_name_result_name(tb_name_result result)
{
    switch (result)
    {
    case TB_NAME_OK:
        return "a good name";
    case TB_NAME_EMPTY:
        return "has no letters or digits";
    case TB_NAME_INVALID_CHARACTER:
        return "may hold only letters, digits and hyphens";
    case TB_NAME_NOT_LETTER_FIRST:
        return "must start with a letter";
    case TB_NAME_HYPHEN_AT_END:
        return "must not end with a hyphen";
    case TB_NAME_DOUBLE_HYPHEN:
        return "may hold only single hyphens";
    case TB_NAME_TOO_LONG:
        return "is longer than 64 characters";
    case TB_NAME_RESERVED_BY_WINDOWS:
        return "is reserved by Windows";
    case TB_NAME_RESERVED_BY_BADGER:
        return "is reserved by badger";
    case TB_NAME_NOT_REVERSE_DNS:
        return "is not reverse DNS, such as io.github.name.tool";
    case TB_NAME_NOT_FETCHABLE:
        return "must begin with a host, such as github.com";
    case TB_NAME_BAD_ELEMENT:
        return "has an empty part, or one that begins or ends with a dot";
    case TB_NAME_NOT_LOWERCASE:
        return "must be all lowercase";
    case TB_NAME_NO_ROOM:
        return "is too long to hold";
    }
    return "unknown result";
}
