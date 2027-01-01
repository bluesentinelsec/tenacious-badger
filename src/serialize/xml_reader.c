/* The XML reader: a state machine over the text, with a stack of the open
 * elements' names as deep as the limit allows. It never recurses and never
 * copies the text, and checks every character it reports. */
#include "xml_internal.h"

#include "badger/assert.h"
#include "badger/utf8.h"

#include <string.h>

#define TB_XML_KNOWN_FLAGS ((unsigned)TB_XML_KEEP_SPACE | (unsigned)TB_XML_KEEP_COMMENTS)
#define TB_XML_FIRST_CAPACITY ((size_t)16)
#define TB_XML_LAST_SCALAR 0x10FFFFu

/* Where in a document the reader is. */
typedef enum tb_xml_place
{
    TB_XML_AT_START,  /* Before anything: the declaration may be here alone. */
    TB_XML_IN_PROLOG, /* Before the root element. */
    TB_XML_IN_ROOT,   /* An element is open. */
    TB_XML_IN_EPILOG  /* After the root element. */
} tb_xml_place;

struct tb_xml_reader
{
    tb_allocator allocator;
    tb_text text;
    size_t position;
    size_t max_depth;
    size_t max_attributes;
    tb_xml_place place;
    bool doctype_seen;
    bool external_subset; /* The DOCTYPE names one, which could declare entities. */
    bool closing;         /* `<name/>` began an element whose end is the next event. */
    size_t closing_offset;
    tb_text *open; /* Names of the open elements. */
    size_t depth;
    size_t open_capacity;
    tb_xml_attribute *attributes;
    size_t attribute_count;
    size_t attribute_capacity;
    tb_xml_error error;
};

/* -------------------------------------------------------------------------
 * Places and failure.
 * ------------------------------------------------------------------------- */

size_t tb_xml_mark_length(tb_text text)
{
    return tb_text_starts_with(text, TB_TEXT("\xEF\xBB\xBF")) ? 3 : 0;
}

void tb_xml_locate_in(tb_text text, size_t offset, size_t *line, size_t *column)
{
    size_t lines = 1;
    size_t line_start = tb_xml_mark_length(text);
    TB_ASSERT(line != NULL && column != NULL);
    if (offset > text.length)
    {
        offset = text.length;
    }
    for (size_t index = line_start; index < offset; index++)
    {
        const char byte = text.bytes[index];
        /* A carriage return before a line feed is one line end with it. */
        if (byte == '\n' ||
            (byte == '\r' && !(index + 1 < text.length && text.bytes[index + 1] == '\n')))
        {
            lines++;
            line_start = index + 1;
        }
    }
    *line = lines;
    *column = offset > line_start ? offset - line_start + 1 : 1;
}

void tb_xml_describe(tb_xml_error *error, tb_xml_result result, tb_text text, size_t offset,
                     const char *reason, tb_text name)
{
    size_t length = name.length;
    memset(error, 0, sizeof(*error));
    error->result = result;
    error->offset = offset < text.length ? offset : text.length;
    error->reason = reason;
    tb_xml_locate_in(text, offset, &error->line, &error->column);
    if (length >= sizeof(error->name))
    {
        length = sizeof(error->name) - 1;
        (void)tb_utf8_boundary(name.bytes, name.length, length, &length);
    }
    if (length > 0)
    {
        memcpy(error->name, name.bytes, length);
    }
}

static tb_xml_result tb_xml_fail(tb_xml_reader *reader, tb_xml_result result, size_t offset,
                                 const char *reason, tb_text name)
{
    tb_xml_describe(&reader->error, result, reader->text, offset, reason, name);
    return result;
}

/* What is wrong at a place: that the text ended there, when it did. */
static tb_xml_result tb_xml_malformed(tb_xml_reader *reader, size_t offset, const char *reason,
                                      tb_text name)
{
    const tb_xml_result result =
        offset >= reader->text.length ? TB_XML_TRUNCATED : TB_XML_MALFORMED;
    return tb_xml_fail(reader, result, offset, reason, name);
}

static tb_text tb_xml_nothing(void)
{
    const tb_text nothing = TB_ZERO;
    return nothing;
}

/* -------------------------------------------------------------------------
 * Characters.
 * ------------------------------------------------------------------------- */

/* A set of ASCII characters: a bit for each. Nearly every byte of a file is
 * one of these three, and is passed by looking at its bit alone. */
typedef struct tb_xml_ascii_set
{
    uint64_t bits[2];
} tb_xml_ascii_set;

/* Letters, digits and `_:-.`: what goes on with a name. */
static const tb_xml_ascii_set tb_xml_name_bytes = {{0x07FF600000000000ull, 0x07FFFFFE87FFFFFEull}};
/* Letters, `_` and `:`: what a name begins with. */
static const tb_xml_ascii_set tb_xml_first_bytes = {{0x0400000000000000ull, 0x07FFFFFE87FFFFFEull}};
/* What text may hold and nothing need be done for: not `<`, `&`, `]` or a carriage return. */
static const tb_xml_ascii_set tb_xml_text_bytes = {{0xEFFFFFBF00000600ull, 0xFFFFFFFFDFFFFFFFull}};
/* The same for a value: not `<`, `&`, a quote of either kind, or a tab or line end. */
static const tb_xml_ascii_set tb_xml_value_bytes = {{0xEFFFFF3B00000000ull, 0xFFFFFFFFFFFFFFFFull}};

static bool tb_xml_has(const tb_xml_ascii_set *set, char byte)
{
    const unsigned char code = (unsigned char)byte;
    return code < 0x80 && ((set->bits[code >> 6] >> (code & 63)) & 1) != 0;
}

/* Move past the characters of a set. */
static size_t tb_xml_pass(const tb_xml_ascii_set *set, tb_text text, size_t at)
{
    while (at < text.length && tb_xml_has(set, text.bytes[at]))
    {
        at++;
    }
    return at;
}

static bool tb_xml_is_space(char byte)
{
    return byte == ' ' || byte == '\t' || byte == '\n' || byte == '\r';
}

size_t tb_xml_pass_spaces(tb_text text, size_t at)
{
    static const uint64_t spaces = 0x2020202020202020ull;
    uint64_t word = spaces;
    while (text.length - at >= sizeof(word))
    {
        memcpy(&word, text.bytes + at, sizeof(word));
        if (word != spaces)
        {
            break;
        }
        at += sizeof(word);
    }
    while (at < text.length && text.bytes[at] == ' ')
    {
        at++;
    }
    return at;
}

bool tb_xml_is_blank(tb_text text)
{
    size_t at = 0;
    while (at < text.length && tb_xml_is_space(text.bytes[at]))
    {
        at = tb_xml_pass_spaces(text, at + 1);
    }
    return at == text.length;
}

/* Production 2, Char. */
static bool tb_xml_is_character(uint32_t scalar)
{
    return scalar == 0x9 || scalar == 0xA || scalar == 0xD || (scalar >= 0x20 && scalar < 0xD800) ||
           (scalar >= 0xE000 && scalar < 0xFFFE) ||
           (scalar >= 0x10000 && scalar <= TB_XML_LAST_SCALAR);
}

/* Production 4, NameStartChar. */
static bool tb_xml_begins_name(uint32_t scalar)
{
    static const uint32_t ranges[][2] = {
        {'A', 'Z'},       {'a', 'z'},       {'_', '_'},       {':', ':'},
        {0xC0, 0xD6},     {0xD8, 0xF6},     {0xF8, 0x2FF},    {0x370, 0x37D},
        {0x37F, 0x1FFF},  {0x200C, 0x200D}, {0x2070, 0x218F}, {0x2C00, 0x2FEF},
        {0x3001, 0xD7FF}, {0xF900, 0xFDCF}, {0xFDF0, 0xFFFD}, {0x10000, 0xEFFFF}};
    for (size_t index = 0; index < sizeof(ranges) / sizeof(ranges[0]); index++)
    {
        if (scalar >= ranges[index][0] && scalar <= ranges[index][1])
        {
            return true;
        }
    }
    return false;
}

/* Production 4a, NameChar. */
static bool tb_xml_continues_name(uint32_t scalar)
{
    return tb_xml_begins_name(scalar) || (scalar >= '0' && scalar <= '9') || scalar == '-' ||
           scalar == '.' || scalar == 0xB7 || (scalar >= 0x300 && scalar <= 0x36F) ||
           (scalar >= 0x203F && scalar <= 0x2040);
}

bool tb_xml_is_name_token(tb_text text)
{
    size_t at = 0;
    while (at < text.length)
    {
        uint32_t scalar = 0;
        if (!tb_utf8_decode(text.bytes, text.length, at, &scalar, &at) ||
            !tb_xml_continues_name(scalar))
        {
            return false;
        }
    }
    return text.length > 0;
}

bool tb_xml_is_name(tb_text text)
{
    uint32_t scalar = 0;
    size_t next = 0;
    return tb_xml_is_name_token(text) &&
           tb_utf8_decode(text.bytes, text.length, 0, &scalar, &next) && tb_xml_begins_name(scalar);
}

/* Whether the character at a place of valid UTF-8 is one XML refuses. */
static bool tb_xml_is_forbidden_at(tb_text text, size_t at)
{
    const unsigned char byte = (unsigned char)text.bytes[at];
    if (byte < 0x20)
    {
        return !tb_xml_is_space((char)byte);
    }
    /* U+FFFE and U+FFFF. */
    return byte == 0xEF && (unsigned char)text.bytes[at + 1] == 0xBF &&
           (unsigned char)text.bytes[at + 2] >= 0xBE;
}

static size_t tb_xml_skip_space(const tb_xml_reader *reader, size_t at)
{
    while (at < reader->text.length && tb_xml_is_space(reader->text.bytes[at]))
    {
        at++;
    }
    return at;
}

/* The name at a place; empty when none begins there. */
static tb_text tb_xml_scan_name(const tb_xml_reader *reader, size_t at)
{
    size_t end = at;
    if (at < reader->text.length && tb_xml_has(&tb_xml_first_bytes, reader->text.bytes[at]))
    {
        end = tb_xml_pass(&tb_xml_name_bytes, reader->text, at + 1);
        if (end < reader->text.length && (unsigned char)reader->text.bytes[end] < 0x80)
        {
            return tb_text_sub(reader->text, at, end);
        }
    }
    while (end < reader->text.length)
    {
        const unsigned char byte = (unsigned char)reader->text.bytes[end];
        uint32_t scalar = byte;
        size_t next = end + 1;
        if (byte >= 0x80)
        {
            (void)tb_utf8_decode(reader->text.bytes, reader->text.length, end, &scalar, &next);
        }
        if (end == at ? !tb_xml_begins_name(scalar) : !tb_xml_continues_name(scalar))
        {
            break;
        }
        end = tb_xml_pass(&tb_xml_name_bytes, reader->text, next);
    }
    return tb_text_sub(reader->text, at, end);
}

/* How many bytes of a literal are at a place, up to the first that differs. */
static size_t tb_xml_match(const tb_xml_reader *reader, size_t at, tb_text literal)
{
    size_t count = 0;
    while (count < literal.length && at + count < reader->text.length &&
           reader->text.bytes[at + count] == literal.bytes[count])
    {
        count++;
    }
    return count;
}

/* -------------------------------------------------------------------------
 * References.
 * ------------------------------------------------------------------------- */

typedef struct tb_xml_entity
{
    tb_text name;
    char character;
} tb_xml_entity;

static const tb_xml_entity tb_xml_entities[] = {{TB_TEXT_INIT("amp"), '&'},
                                                {TB_TEXT_INIT("lt"), '<'},
                                                {TB_TEXT_INIT("gt"), '>'},
                                                {TB_TEXT_INIT("quot"), '"'},
                                                {TB_TEXT_INIT("apos"), '\''}};

/* The character of an entity XML predefines, or 0. */
static uint32_t tb_xml_entity_character(tb_text name)
{
    for (size_t index = 0; index < sizeof(tb_xml_entities) / sizeof(tb_xml_entities[0]); index++)
    {
        if (tb_text_equal(name, tb_xml_entities[index].name))
        {
            return (uint32_t)(unsigned char)tb_xml_entities[index].character;
        }
    }
    return 0;
}

static uint32_t tb_xml_digit(char byte, uint32_t base)
{
    if (byte >= '0' && byte <= '9')
    {
        return (uint32_t)(byte - '0');
    }
    if (base == 16 && byte >= 'a' && byte <= 'f')
    {
        return (uint32_t)(byte - 'a') + 10;
    }
    if (base == 16 && byte >= 'A' && byte <= 'F')
    {
        return (uint32_t)(byte - 'A') + 10;
    }
    return base;
}

/* Read the number of a character reference from its first digit. `end` is the
 * first byte that is no digit. A number past Unicode stays past it. */
static uint32_t tb_xml_scan_number(tb_text text, size_t at, uint32_t base, size_t *end)
{
    uint32_t scalar = 0;
    while (at < text.length)
    {
        const uint32_t digit = tb_xml_digit(text.bytes[at], base);
        if (digit >= base)
        {
            break;
        }
        if (scalar <= TB_XML_LAST_SCALAR)
        {
            scalar = scalar * base + digit;
        }
        at++;
    }
    *end = at;
    return scalar;
}

/* Check the reference whose `&` is at `*at`, and move past it. */
static tb_xml_result tb_xml_check_reference(tb_xml_reader *reader, size_t *at)
{
    const size_t start = *at;
    size_t end = start + 1;
    if (end < reader->text.length && reader->text.bytes[end] == '#')
    {
        const bool hexadecimal =
            end + 1 < reader->text.length && reader->text.bytes[end + 1] == 'x';
        const size_t first = end + (hexadecimal ? 2 : 1);
        const uint32_t scalar =
            tb_xml_scan_number(reader->text, first, hexadecimal ? 16 : 10, &end);
        if (end == first)
        {
            return tb_xml_malformed(reader, end, "a character reference without a number",
                                    tb_xml_nothing());
        }
        if (end >= reader->text.length || reader->text.bytes[end] != ';')
        {
            return tb_xml_malformed(reader, end, "a reference must end with ;", tb_xml_nothing());
        }
        if (!tb_xml_is_character(scalar))
        {
            return tb_xml_fail(reader, TB_XML_MALFORMED, start,
                               "a reference to a character xml does not allow",
                               tb_text_sub(reader->text, start, end + 1));
        }
    }
    else
    {
        const tb_text name = tb_xml_scan_name(reader, end);
        end += name.length;
        if (name.length == 0)
        {
            return tb_xml_malformed(reader, end, "& must begin a reference; write &amp;",
                                    tb_xml_nothing());
        }
        if (end >= reader->text.length || reader->text.bytes[end] != ';')
        {
            return tb_xml_malformed(reader, end, "a reference must end with ;", name);
        }
        if (tb_xml_entity_character(name) == 0)
        {
            if (reader->external_subset)
            {
                return tb_xml_fail(reader, TB_XML_UNSUPPORTED, start,
                                   "an entity of the external subset, which is not read", name);
            }
            return tb_xml_fail(reader, TB_XML_MALFORMED, start, "an entity nothing declares", name);
        }
    }
    *at = end + 1;
    return TB_XML_OK;
}

size_t tb_xml_unescape(tb_text text, tb_xml_text_kind kind, char *output)
{
    size_t written = 0;
    size_t at = 0;
    TB_ASSERT(output != NULL || text.length == 0);
    while (at < text.length)
    {
        const char byte = text.bytes[at];
        if (byte == '&' && kind != TB_XML_LITERAL)
        {
            uint32_t scalar = 0;
            size_t end = at + 1;
            if (end < text.length && text.bytes[end] == '#')
            {
                const bool hexadecimal = end + 1 < text.length && text.bytes[end + 1] == 'x';
                scalar = tb_xml_scan_number(text, end + (hexadecimal ? 2 : 1),
                                            hexadecimal ? 16 : 10, &end);
            }
            else
            {
                end = tb_text_find_char(text, end, TB_TEXT_END, ';');
                TB_ASSERT(end != TB_TEXT_NOT_FOUND);
                scalar = tb_xml_entity_character(tb_text_sub(text, at + 1, end));
            }
            TB_ASSERT(end < text.length && text.bytes[end] == ';');
            written += tb_utf8_encode(scalar, output + written, text.length - written);
            at = end + 1;
            continue;
        }
        at++;
        if (byte == '\r')
        {
            if (at < text.length && text.bytes[at] == '\n')
            {
                at++;
            }
            output[written++] = kind == TB_XML_ATTRIBUTE_VALUE ? ' ' : '\n';
            continue;
        }
        output[written++] =
            kind == TB_XML_ATTRIBUTE_VALUE && (byte == '\n' || byte == '\t') ? ' ' : byte;
    }
    return written;
}

/* -------------------------------------------------------------------------
 * Attributes.
 * ------------------------------------------------------------------------- */

/* Make room for one more element of an array that doubles, or say there is no memory. */
static bool tb_xml_grow(const tb_allocator *allocator, void **items, size_t count, size_t *capacity,
                        size_t size, size_t alignment)
{
    const size_t grown = *capacity == 0 ? TB_XML_FIRST_CAPACITY : *capacity * 2;
    void *larger = NULL;
    if (count < *capacity)
    {
        return true;
    }
    if (grown > SIZE_MAX / size)
    {
        return false;
    }
    larger = tb_allocator_try_realloc(allocator, *items, *capacity * size, grown * size, alignment);
    if (larger == NULL)
    {
        return false;
    }
    *items = larger;
    *capacity = grown;
    return true;
}

static tb_xml_result tb_xml_add_attribute(tb_xml_reader *reader, tb_text name, tb_text value,
                                          bool escaped, size_t offset)
{
    void *items = reader->attributes;
    tb_xml_attribute *attribute = NULL;
    for (size_t index = 0; index < reader->attribute_count; index++)
    {
        if (tb_text_equal(reader->attributes[index].name, name))
        {
            return tb_xml_fail(reader, TB_XML_MALFORMED, offset, "an attribute given twice", name);
        }
    }
    if (reader->attribute_count >= reader->max_attributes)
    {
        return tb_xml_fail(reader, TB_XML_TOO_MANY_ATTRIBUTES, offset,
                           "more attributes than the limit", name);
    }
    if (!tb_xml_grow(&reader->allocator, &items, reader->attribute_count,
                     &reader->attribute_capacity, sizeof(*reader->attributes),
                     TB_ALIGN_OF(tb_xml_attribute)))
    {
        return tb_xml_fail(reader, TB_XML_NO_MEMORY, offset, "out of memory", tb_xml_nothing());
    }
    reader->attributes = (tb_xml_attribute *)items;
    attribute = &reader->attributes[reader->attribute_count++];
    attribute->name = name;
    attribute->value = value;
    attribute->escaped = escaped;
    return TB_XML_OK;
}

/* Read the quoted value whose quote is at `*at`, and move past it. */
static tb_xml_result tb_xml_scan_value(tb_xml_reader *reader, size_t *at, tb_text name,
                                       tb_text *value, bool *escaped)
{
    const tb_text text = reader->text;
    const size_t start = *at;
    size_t end = start + 1;
    char quote = '\0';
    if (start >= text.length || (text.bytes[start] != '"' && text.bytes[start] != '\''))
    {
        return tb_xml_malformed(reader, start, "a value must be in quotes", name);
    }
    quote = text.bytes[start];
    *escaped = false;
    for (;;)
    {
        char byte = '\0';
        end = tb_xml_pass(&tb_xml_value_bytes, text, end);
        if (end >= text.length || text.bytes[end] == quote)
        {
            break;
        }
        byte = text.bytes[end];
        if (byte == '<')
        {
            return tb_xml_fail(reader, TB_XML_MALFORMED, end, "< in a value; write &lt;", name);
        }
        if (byte == '&')
        {
            const tb_xml_result result = tb_xml_check_reference(reader, &end);
            if (result != TB_XML_OK)
            {
                return result;
            }
            *escaped = true;
            continue;
        }
        if (tb_xml_is_forbidden_at(text, end))
        {
            return tb_xml_fail(reader, TB_XML_MALFORMED, end, "a character xml does not allow",
                               name);
        }
        *escaped = *escaped || byte == '\t' || byte == '\n' || byte == '\r';
        end++;
    }
    if (end >= text.length)
    {
        return tb_xml_fail(reader, TB_XML_TRUNCATED, start, "a value that never ends", name);
    }
    *value = tb_text_sub(text, start + 1, end);
    *at = end + 1;
    return TB_XML_OK;
}

/* Read the attributes from `*at` up to the first thing that is none, which is
 * where `*at` is left. `owner` is the element they are of. */
static tb_xml_result tb_xml_scan_attributes(tb_xml_reader *reader, size_t *at, tb_text owner)
{
    reader->attribute_count = 0;
    for (;;)
    {
        const size_t start = tb_xml_skip_space(reader, *at);
        tb_text name = TB_ZERO;
        tb_text value = TB_ZERO;
        bool escaped = false;
        size_t next = start;
        tb_xml_result result = TB_XML_OK;
        if (start < reader->text.length && reader->text.bytes[start] != '>')
        {
            name = tb_xml_scan_name(reader, start);
            next += name.length;
        }
        if (name.length == 0)
        {
            *at = start;
            return TB_XML_OK;
        }
        if (start == *at)
        {
            return tb_xml_fail(reader, TB_XML_MALFORMED, start,
                               "white space must come before an attribute", owner);
        }
        next = tb_xml_skip_space(reader, next);
        if (next >= reader->text.length || reader->text.bytes[next] != '=')
        {
            return tb_xml_malformed(reader, next, "an attribute without = and a value", name);
        }
        next = tb_xml_skip_space(reader, next + 1);
        result = tb_xml_scan_value(reader, &next, name, &value, &escaped);
        if (result == TB_XML_OK)
        {
            result = tb_xml_add_attribute(reader, name, value, escaped, start);
        }
        if (result != TB_XML_OK)
        {
            return result;
        }
        *at = next;
    }
}

/* -------------------------------------------------------------------------
 * Before and beside the root element.
 * ------------------------------------------------------------------------- */

static tb_xml_result tb_xml_check_version(tb_xml_reader *reader, tb_text value)
{
    if (tb_text_equal(value, TB_TEXT("1.0")))
    {
        return TB_XML_OK;
    }
    return tb_xml_fail(reader, TB_XML_UNSUPPORTED, (size_t)(value.bytes - reader->text.bytes),
                       "a version of xml other than 1.0", value);
}

static tb_xml_result tb_xml_check_encoding(tb_xml_reader *reader, tb_text value)
{
    const size_t offset = (size_t)(value.bytes - reader->text.bytes);
    if (value.length == 0)
    {
        return tb_xml_fail(reader, TB_XML_MALFORMED, offset, "an encoding without a name",
                           tb_xml_nothing());
    }
    if (tb_text_equal_ascii_case(value, TB_TEXT("UTF-8")) ||
        tb_text_equal_ascii_case(value, TB_TEXT("UTF-16")))
    {
        return TB_XML_OK;
    }
    return tb_xml_fail(reader, TB_XML_UNSUPPORTED, offset,
                       "an encoding other than utf-8 and utf-16", value);
}

static tb_xml_result tb_xml_check_standalone(tb_xml_reader *reader, tb_text value)
{
    if (tb_text_equal(value, TB_TEXT("yes")) || tb_text_equal(value, TB_TEXT("no")))
    {
        return TB_XML_OK;
    }
    return tb_xml_fail(reader, TB_XML_MALFORMED, (size_t)(value.bytes - reader->text.bytes),
                       "standalone must be yes or no", value);
}

/* What a declaration says, in the one order XML allows. */
static tb_xml_result tb_xml_check_declaration(tb_xml_reader *reader)
{
    static const struct
    {
        tb_text name;
        tb_xml_result (*check)(tb_xml_reader *reader, tb_text value);
    } parts[] = {{TB_TEXT_INIT("version"), tb_xml_check_version},
                 {TB_TEXT_INIT("encoding"), tb_xml_check_encoding},
                 {TB_TEXT_INIT("standalone"), tb_xml_check_standalone}};
    const size_t part_count = sizeof(parts) / sizeof(parts[0]);
    size_t part = 0;
    if (reader->attribute_count == 0 || !tb_text_equal(reader->attributes[0].name, parts[0].name))
    {
        return tb_xml_fail(reader, TB_XML_MALFORMED, reader->position,
                           "the xml declaration must begin with a version", tb_xml_nothing());
    }
    for (size_t index = 0; index < reader->attribute_count; index++)
    {
        const tb_xml_attribute *const attribute = &reader->attributes[index];
        tb_xml_result result = TB_XML_OK;
        while (part < part_count && !tb_text_equal(attribute->name, parts[part].name))
        {
            part++;
        }
        if (part == part_count)
        {
            return tb_xml_fail(reader, TB_XML_MALFORMED,
                               (size_t)(attribute->name.bytes - reader->text.bytes),
                               "the xml declaration has version, encoding and standalone, in order",
                               attribute->name);
        }
        result = parts[part++].check(reader, attribute->value);
        if (result != TB_XML_OK)
        {
            return result;
        }
    }
    return TB_XML_OK;
}

static tb_xml_result tb_xml_read_declaration(tb_xml_reader *reader, tb_xml_token *token)
{
    size_t at = reader->position + 5;
    size_t matched = 0;
    tb_xml_result result = tb_xml_scan_attributes(reader, &at, TB_TEXT("xml"));
    if (result != TB_XML_OK)
    {
        return result;
    }
    matched = tb_xml_match(reader, at, TB_TEXT("?>"));
    if (matched < 2)
    {
        return tb_xml_malformed(reader, at + matched, "the xml declaration must end with ?>",
                                tb_xml_nothing());
    }
    result = tb_xml_check_declaration(reader);
    if (result != TB_XML_OK)
    {
        return result;
    }
    token->event = TB_XML_EVENT_DECLARATION;
    token->attributes = reader->attributes;
    token->attribute_count = reader->attribute_count;
    reader->position = at + 2;
    return TB_XML_OK;
}

/* Production 13, PubidChar. */
static bool tb_xml_is_public_character(char byte)
{
    return (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') ||
           (byte >= '0' && byte <= '9') ||
           tb_text_find_char(TB_TEXT(" \r\n-'()+,./:=?;!*#@$_%"), 0, TB_TEXT_END, byte) !=
               TB_TEXT_NOT_FOUND;
}

/* Read an identifier of a DOCTYPE at `*at`, white space first, and keep it as an attribute. */
static tb_xml_result tb_xml_read_identifier(tb_xml_reader *reader, size_t *at, tb_text name)
{
    const tb_text text = reader->text;
    const size_t start = tb_xml_skip_space(reader, *at);
    size_t end = start + 1;
    if (start >= text.length || start == *at ||
        (text.bytes[start] != '"' && text.bytes[start] != '\''))
    {
        return tb_xml_malformed(reader, start, "a doctype's identifier must be in quotes", name);
    }
    while (end < text.length && text.bytes[end] != text.bytes[start])
    {
        if (tb_xml_is_forbidden_at(text, end) || (tb_text_equal(name, TB_TEXT("public")) &&
                                                  !tb_xml_is_public_character(text.bytes[end])))
        {
            return tb_xml_fail(reader, TB_XML_MALFORMED, end,
                               "a character an identifier does not allow", name);
        }
        end++;
    }
    if (end >= text.length)
    {
        return tb_xml_fail(reader, TB_XML_TRUNCATED, start, "an identifier that never ends", name);
    }
    *at = end + 1;
    return tb_xml_add_attribute(reader, name, tb_text_sub(text, start + 1, end), false, start);
}

static tb_xml_result tb_xml_read_doctype(tb_xml_reader *reader, tb_xml_token *token)
{
    const size_t start = reader->position;
    size_t at = start + TB_TEXT("<!DOCTYPE").length;
    const size_t name_start = tb_xml_skip_space(reader, at);
    const tb_text name = tb_xml_scan_name(reader, name_start);
    tb_text keyword = TB_ZERO;
    size_t keyword_start = 0;
    tb_xml_result result = TB_XML_OK;
    if (reader->doctype_seen || reader->place == TB_XML_IN_EPILOG)
    {
        return tb_xml_fail(reader, TB_XML_MALFORMED, start,
                           "a doctype comes once, before the root element", name);
    }
    if (name.length == 0 || name_start == at)
    {
        return tb_xml_malformed(reader, name_start, "a doctype must name the root element",
                                tb_xml_nothing());
    }
    reader->attribute_count = 0;
    at = name_start + name.length;
    keyword_start = tb_xml_skip_space(reader, at);
    keyword = tb_xml_scan_name(reader, keyword_start);
    if (keyword.length > 0)
    {
        const bool is_public = tb_text_equal(keyword, TB_TEXT("PUBLIC"));
        if (!is_public && !tb_text_equal(keyword, TB_TEXT("SYSTEM")))
        {
            /* A text that ends within the word is cut short, not wrong. */
            at = keyword_start + keyword.length;
            return tb_xml_malformed(reader, at >= reader->text.length ? at : keyword_start,
                                    "a doctype has PUBLIC or SYSTEM", keyword);
        }
        at = keyword_start + keyword.length;
        if (is_public)
        {
            result = tb_xml_read_identifier(reader, &at, TB_TEXT("public"));
        }
        if (result == TB_XML_OK)
        {
            result = tb_xml_read_identifier(reader, &at, TB_TEXT("system"));
        }
        if (result != TB_XML_OK)
        {
            return result;
        }
        reader->external_subset = true;
    }
    at = tb_xml_skip_space(reader, at);
    if (at < reader->text.length && reader->text.bytes[at] == '[')
    {
        return tb_xml_fail(reader, TB_XML_UNSUPPORTED, at, "a doctype with declarations of its own",
                           name);
    }
    if (at >= reader->text.length || reader->text.bytes[at] != '>')
    {
        return tb_xml_malformed(reader, at, "a doctype must end with >", name);
    }
    reader->doctype_seen = true;
    token->event = TB_XML_EVENT_DOCTYPE;
    token->name = name;
    token->attributes = reader->attributes;
    token->attribute_count = reader->attribute_count;
    reader->position = at + 1;
    return TB_XML_OK;
}

/* -------------------------------------------------------------------------
 * What may be anywhere.
 * ------------------------------------------------------------------------- */

/* Read a text from `start` up to a terminator, and move past it. */
static tb_xml_result tb_xml_read_until(tb_xml_reader *reader, size_t start, tb_text terminator,
                                       const char *never_ends, tb_xml_token *token)
{
    const tb_text text = reader->text;
    size_t at = start;
    token->escaped = false;
    while (at < text.length && !tb_text_matches_at(text, at, terminator))
    {
        if (tb_xml_is_forbidden_at(text, at))
        {
            return tb_xml_fail(reader, TB_XML_MALFORMED, at, "a character xml does not allow",
                               token->name);
        }
        token->escaped = token->escaped || text.bytes[at] == '\r';
        at++;
    }
    if (at >= text.length)
    {
        return tb_xml_fail(reader, TB_XML_TRUNCATED, reader->position, never_ends, token->name);
    }
    token->text = tb_text_sub(text, start, at);
    reader->position = at + terminator.length;
    return TB_XML_OK;
}

static tb_xml_result tb_xml_read_comment(tb_xml_reader *reader, tb_xml_token *token)
{
    /* Two hyphens end a comment, so a third, or anything but `>`, is refused. */
    const tb_xml_result result = tb_xml_read_until(reader, reader->position + 4, TB_TEXT("--"),
                                                   "a comment that never ends", token);
    if (result != TB_XML_OK)
    {
        return result;
    }
    if (reader->position >= reader->text.length || reader->text.bytes[reader->position] != '>')
    {
        return tb_xml_malformed(reader, reader->position, "-- inside a comment", tb_xml_nothing());
    }
    reader->position++;
    token->event = TB_XML_EVENT_COMMENT;
    return TB_XML_OK;
}

static tb_xml_result tb_xml_read_instruction(tb_xml_reader *reader, tb_xml_token *token)
{
    const size_t start = reader->position + 2;
    size_t at = 0;
    token->name = tb_xml_scan_name(reader, start);
    token->event = TB_XML_EVENT_INSTRUCTION;
    if (token->name.length == 0)
    {
        return tb_xml_malformed(reader, start, "an instruction without a name", tb_xml_nothing());
    }
    at = start + token->name.length;
    /* A text that ends within the name may have been about to begin a longer one. */
    if (at < reader->text.length && tb_text_equal_ascii_case(token->name, TB_TEXT("xml")))
    {
        return tb_xml_malformed(reader, reader->position,
                                "the xml declaration must be the first thing in the file",
                                token->name);
    }
    if (tb_xml_match(reader, at, TB_TEXT("?>")) < 2)
    {
        const size_t text_start = tb_xml_skip_space(reader, at);
        if (text_start == at)
        {
            return tb_xml_malformed(reader, at, "white space must come after an instruction's name",
                                    token->name);
        }
        at = text_start;
    }
    return tb_xml_read_until(reader, at, TB_TEXT("?>"), "an instruction that never ends", token);
}

/* -------------------------------------------------------------------------
 * Elements and text.
 * ------------------------------------------------------------------------- */

static tb_xml_result tb_xml_open_element(tb_xml_reader *reader, tb_text name)
{
    void *items = reader->open;
    if (reader->depth >= reader->max_depth)
    {
        return tb_xml_fail(reader, TB_XML_TOO_DEEP, reader->position,
                           "elements nest deeper than the limit", name);
    }
    if (!tb_xml_grow(&reader->allocator, &items, reader->depth, &reader->open_capacity,
                     sizeof(*reader->open), TB_ALIGN_OF(tb_text)))
    {
        return tb_xml_fail(reader, TB_XML_NO_MEMORY, reader->position, "out of memory",
                           tb_xml_nothing());
    }
    reader->open = (tb_text *)items;
    reader->open[reader->depth++] = name;
    reader->place = TB_XML_IN_ROOT;
    return TB_XML_OK;
}

static void tb_xml_close_element(tb_xml_reader *reader, tb_xml_token *token)
{
    reader->depth--;
    token->event = TB_XML_EVENT_END_ELEMENT;
    token->name = reader->open[reader->depth];
    if (reader->depth == 0)
    {
        reader->place = TB_XML_IN_EPILOG;
    }
}

static tb_xml_result tb_xml_read_start(tb_xml_reader *reader, tb_xml_token *token)
{
    const size_t start = reader->position;
    size_t at = start + 1;
    size_t matched = 0;
    tb_xml_result result = TB_XML_OK;
    token->event = TB_XML_EVENT_START_ELEMENT;
    token->name = tb_xml_scan_name(reader, at);
    if (token->name.length == 0)
    {
        return tb_xml_malformed(reader, at, "< must begin a tag; write &lt;", tb_xml_nothing());
    }
    if (reader->place == TB_XML_IN_EPILOG)
    {
        return tb_xml_fail(reader, TB_XML_MALFORMED, start, "a second root element", token->name);
    }
    at += token->name.length;
    result = tb_xml_scan_attributes(reader, &at, token->name);
    if (result != TB_XML_OK)
    {
        return result;
    }
    token->attributes = reader->attributes;
    token->attribute_count = reader->attribute_count;
    matched = tb_xml_match(reader, at, TB_TEXT("/>"));
    if (matched < 2 && (matched == 1 || at >= reader->text.length || reader->text.bytes[at] != '>'))
    {
        return tb_xml_malformed(reader, at + matched, "a tag must end with >", token->name);
    }
    result = tb_xml_open_element(reader, token->name);
    if (result != TB_XML_OK)
    {
        return result;
    }
    reader->closing = matched == 2;
    reader->closing_offset = start;
    reader->position = at + (matched == 2 ? 2 : 1);
    return TB_XML_OK;
}

static tb_xml_result tb_xml_read_end(tb_xml_reader *reader, tb_xml_token *token)
{
    const size_t start = reader->position + 2;
    const tb_text text = reader->text;
    tb_text name = TB_ZERO;
    size_t at = start;
    if (reader->depth > 0)
    {
        /* Nearly always it is the name of the element open, and a `>`. */
        const tb_text open = reader->open[reader->depth - 1];
        if (text.length - start > open.length && text.bytes[start + open.length] == '>' &&
            memcmp(text.bytes + start, open.bytes, open.length) == 0)
        {
            tb_xml_close_element(reader, token);
            reader->position = start + open.length + 1;
            return TB_XML_OK;
        }
    }
    name = tb_xml_scan_name(reader, start);
    at += name.length;
    if (reader->depth == 0)
    {
        return tb_xml_malformed(reader, reader->position, "an end tag without its start", name);
    }
    /* A text that ends within the name is cut short, not wrong. */
    if (at < reader->text.length && !tb_text_equal(name, reader->open[reader->depth - 1]))
    {
        return tb_xml_fail(reader, TB_XML_MALFORMED, reader->position,
                           "an end tag that is not of the element open here",
                           reader->open[reader->depth - 1]);
    }
    at = tb_xml_skip_space(reader, at);
    if (at >= reader->text.length || reader->text.bytes[at] != '>')
    {
        return tb_xml_malformed(reader, at, "an end tag must end with >", name);
    }
    tb_xml_close_element(reader, token);
    reader->position = at + 1;
    return TB_XML_OK;
}

static tb_xml_result tb_xml_read_text(tb_xml_reader *reader, tb_xml_token *token)
{
    const tb_text text = reader->text;
    const size_t start = reader->position;
    size_t at = start;
    if (text.bytes[at] == '\n')
    {
        at = tb_xml_pass_spaces(text, at + 1);
    }
    for (;;)
    {
        char byte = '\0';
        at = tb_xml_pass(&tb_xml_text_bytes, text, at);
        if (at >= text.length || text.bytes[at] == '<')
        {
            break;
        }
        byte = text.bytes[at];
        if (byte == '&')
        {
            const tb_xml_result result = tb_xml_check_reference(reader, &at);
            if (result != TB_XML_OK)
            {
                return result;
            }
            token->escaped = true;
            continue;
        }
        if (byte == ']' && tb_text_matches_at(text, at, TB_TEXT("]]>")))
        {
            return tb_xml_fail(reader, TB_XML_MALFORMED, at, "]]> in text; write ]]&gt;",
                               reader->open[reader->depth - 1]);
        }
        if (tb_xml_is_forbidden_at(text, at))
        {
            return tb_xml_fail(reader, TB_XML_MALFORMED, at, "a character xml does not allow",
                               reader->open[reader->depth - 1]);
        }
        token->escaped = token->escaped || byte == '\r';
        at++;
    }
    token->event = TB_XML_EVENT_TEXT;
    token->text = tb_text_sub(text, start, at);
    reader->position = at;
    return TB_XML_OK;
}

/* Read what `<!` begins. */
static tb_xml_result tb_xml_read_marked(tb_xml_reader *reader, tb_xml_token *token)
{
    const size_t start = reader->position;
    const size_t comment = tb_xml_match(reader, start, TB_TEXT("<!--"));
    const size_t section = tb_xml_match(reader, start, TB_TEXT("<![CDATA["));
    const size_t doctype = tb_xml_match(reader, start, TB_TEXT("<!DOCTYPE"));
    size_t furthest = comment > section ? comment : section;
    if (comment == TB_TEXT("<!--").length)
    {
        return tb_xml_read_comment(reader, token);
    }
    if (reader->place == TB_XML_IN_ROOT && section == TB_TEXT("<![CDATA[").length)
    {
        token->event = TB_XML_EVENT_CDATA;
        return tb_xml_read_until(reader, start + section, TB_TEXT("]]>"),
                                 "a cdata section that never ends", token);
    }
    if (reader->place != TB_XML_IN_ROOT && doctype == TB_TEXT("<!DOCTYPE").length)
    {
        return tb_xml_read_doctype(reader, token);
    }
    furthest = furthest > doctype ? furthest : doctype;
    /* Where the text ends within one of them, that is what is wrong. */
    return tb_xml_malformed(reader,
                            start + furthest >= reader->text.length ? start + furthest : start,
                            "markup that may not be here", tb_xml_nothing());
}

static tb_xml_result tb_xml_read_markup(tb_xml_reader *reader, tb_xml_token *token)
{
    const size_t next = reader->position + 1;
    const char byte = next < reader->text.length ? reader->text.bytes[next] : '\0';
    switch (byte)
    {
    case '!':
        return tb_xml_read_marked(reader, token);
    case '?':
        return tb_xml_read_instruction(reader, token);
    case '/':
        return tb_xml_read_end(reader, token);
    default:
        return tb_xml_read_start(reader, token);
    }
}

/* -------------------------------------------------------------------------
 * The reader.
 * ------------------------------------------------------------------------- */

static void tb_xml_check_input(tb_xml_reader *reader, const tb_xml_options *options)
{
    const size_t max_length =
        options->max_length == 0 ? TB_XML_DEFAULT_MAX_LENGTH : options->max_length;
    size_t wrong = 0;
    if ((options->flags & ~TB_XML_KNOWN_FLAGS) != 0 || max_length >= UINT32_MAX)
    {
        (void)tb_xml_fail(reader, TB_XML_INVALID, 0, "options that are not known or too large",
                          tb_xml_nothing());
        return;
    }
    if (reader->text.length > max_length)
    {
        (void)tb_xml_fail(reader, TB_XML_TOO_LARGE, 0, "the text is longer than the limit",
                          tb_xml_nothing());
        return;
    }
    if (!tb_utf8_validate(reader->text.bytes, reader->text.length, &wrong))
    {
        (void)tb_xml_fail(reader, TB_XML_BAD_ENCODING, wrong, "bytes that are not utf-8",
                          tb_xml_nothing());
    }
}

tb_xml_result tb_xml_reader_create(tb_text text, const tb_xml_options *options,
                                   const tb_allocator *allocator, tb_xml_reader **reader)
{
    const tb_allocator memory = tb_allocator_resolve(allocator);
    tb_xml_options limits = TB_ZERO;
    tb_xml_reader *created = NULL;
    TB_ASSERT(reader != NULL && (text.bytes != NULL || text.length == 0));
    *reader = NULL;
    if (options != NULL)
    {
        limits = *options;
    }
    created = (tb_xml_reader *)tb_allocator_try_calloc(&memory, 1, sizeof(*created),
                                                       TB_ALIGN_OF(tb_xml_reader));
    if (created == NULL)
    {
        return TB_XML_NO_MEMORY;
    }
    created->allocator = memory;
    created->text = text;
    created->position = tb_xml_mark_length(text);
    created->max_depth = limits.max_depth == 0 ? TB_XML_DEFAULT_MAX_DEPTH : limits.max_depth;
    created->max_attributes =
        limits.max_attributes == 0 ? TB_XML_DEFAULT_MAX_ATTRIBUTES : limits.max_attributes;
    created->place = TB_XML_AT_START;
    created->error.reason = "";
    tb_xml_check_input(created, &limits);
    *reader = created;
    return TB_XML_OK;
}

void tb_xml_reader_destroy(tb_xml_reader *reader)
{
    if (reader != NULL)
    {
        const tb_allocator memory = reader->allocator;
        tb_allocator_free(&memory, reader->open, reader->open_capacity * sizeof(*reader->open),
                          TB_ALIGN_OF(tb_text));
        tb_allocator_free(&memory, reader->attributes,
                          reader->attribute_capacity * sizeof(*reader->attributes),
                          TB_ALIGN_OF(tb_xml_attribute));
        tb_allocator_free(&memory, reader, sizeof(*reader), TB_ALIGN_OF(tb_xml_reader));
    }
}

/* Read the next event beside the root element. */
static tb_xml_result tb_xml_next_beside(tb_xml_reader *reader, tb_xml_token *token)
{
    const tb_text text = reader->text;
    if (reader->place == TB_XML_AT_START)
    {
        reader->place = TB_XML_IN_PROLOG;
        if (tb_xml_match(reader, reader->position, TB_TEXT("<?xml")) == 5 &&
            reader->position + 5 < text.length && tb_xml_is_space(text.bytes[reader->position + 5]))
        {
            return tb_xml_read_declaration(reader, token);
        }
    }
    reader->position = tb_xml_skip_space(reader, reader->position);
    token->offset = reader->position;
    if (reader->position >= text.length)
    {
        if (reader->place == TB_XML_IN_EPILOG)
        {
            token->event = TB_XML_EVENT_END;
            return TB_XML_OK;
        }
        return tb_xml_malformed(reader, reader->position, "no root element", tb_xml_nothing());
    }
    if (text.bytes[reader->position] != '<')
    {
        return tb_xml_malformed(reader, reader->position, "text outside the root element",
                                tb_xml_nothing());
    }
    return tb_xml_read_markup(reader, token);
}

/* Read the next event in the root element. */
static tb_xml_result tb_xml_next_inside(tb_xml_reader *reader, tb_xml_token *token)
{
    if (reader->closing)
    {
        reader->closing = false;
        token->offset = reader->closing_offset;
        tb_xml_close_element(reader, token);
        return TB_XML_OK;
    }
    if (reader->position >= reader->text.length)
    {
        return tb_xml_malformed(reader, reader->position, "an element that is never closed",
                                reader->open[reader->depth - 1]);
    }
    if (reader->text.bytes[reader->position] == '<')
    {
        return tb_xml_read_markup(reader, token);
    }
    return tb_xml_read_text(reader, token);
}

tb_xml_result tb_xml_read_event(tb_xml_reader *reader, tb_xml_token *token)
{
    if (reader->error.result != TB_XML_OK)
    {
        return reader->error.result;
    }
    memset(token, 0, sizeof(*token));
    token->offset = reader->position;
    return reader->place == TB_XML_IN_ROOT ? tb_xml_next_inside(reader, token)
                                           : tb_xml_next_beside(reader, token);
}

tb_xml_result tb_xml_reader_next(tb_xml_reader *reader, tb_xml_token *token)
{
    tb_xml_token next = TB_ZERO;
    tb_xml_result result = TB_XML_OK;
    TB_ASSERT(reader != NULL && token != NULL);
    result = tb_xml_read_event(reader, &next);
    if (result == TB_XML_OK)
    {
        *token = next;
    }
    return result;
}

void tb_xml_reader_error(const tb_xml_reader *reader, tb_xml_error *error)
{
    TB_ASSERT(reader != NULL && error != NULL);
    *error = reader->error;
}

const char *tb_xml_result_name(tb_xml_result result)
{
    switch (result)
    {
    case TB_XML_OK:
        return "ok";
    case TB_XML_INVALID:
        return "invalid argument";
    case TB_XML_NO_MEMORY:
        return "out of memory";
    case TB_XML_TOO_LARGE:
        return "too large";
    case TB_XML_TOO_DEEP:
        return "too deep";
    case TB_XML_TOO_MANY_ATTRIBUTES:
        return "too many attributes";
    case TB_XML_BAD_ENCODING:
        return "bad encoding";
    case TB_XML_TRUNCATED:
        return "truncated data";
    case TB_XML_MALFORMED:
        return "malformed data";
    case TB_XML_UNSUPPORTED:
        return "unsupported";
    default:
        return "unknown result";
    }
}
