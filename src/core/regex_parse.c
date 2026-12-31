/* Reading a pattern into a tree (regex_internal.h), and refusing, with the
 * place and the reason, whatever the engine does not support. docs/regex.md
 * is the syntax this reads. */
#include "regex_internal.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/size.h"
#include "badger/sort.h"
#include "badger/str.h"
#include "badger/utf8.h"

#include <stdarg.h>
#include <string.h>

/* ---------------------------------------------------------------------------
 * Vectors and errors.
 * ------------------------------------------------------------------------- */

void *tb_regex_vector_push(const tb_allocator *allocator, tb_regex_vector *vector)
{
    unsigned char *element = NULL;

    TB_ASSERT(vector != NULL && vector->element_size > 0);
    if (vector->length == vector->capacity)
    {
        size_t capacity = 0;
        size_t old_bytes = 0;
        size_t new_bytes = 0;

        if (!tb_size_grow(vector->capacity, vector->length + 1, vector->element_size, &capacity) ||
            !tb_size_multiply(vector->capacity, vector->element_size, &old_bytes) ||
            !tb_size_multiply(capacity, vector->element_size, &new_bytes))
        {
            /* A vector grows by one at a time, under the program limit, so its
             * size never comes near SIZE_MAX. */
            TB_ASSERT_MSG(false, "a pattern's vector outgrew memory");
        }
        vector->data =
            tb_allocator_realloc(allocator, vector->data, old_bytes, new_bytes, TB_REGEX_ALIGNMENT);
        vector->capacity = capacity;
    }
    element = (unsigned char *)vector->data + vector->length * vector->element_size;
    memset(element, 0, vector->element_size);
    vector->length++;
    return element;
}

void tb_regex_vector_release(const tb_allocator *allocator, tb_regex_vector *vector)
{
    TB_ASSERT(vector != NULL);
    if (vector->data != NULL)
    {
        tb_allocator_free(allocator, vector->data, vector->capacity * vector->element_size,
                          TB_REGEX_ALIGNMENT);
    }
    vector->data = NULL;
    vector->length = 0;
    vector->capacity = 0;
}

tb_regex_result tb_regex_fail(tb_regex_error *error, tb_regex_result result, size_t offset,
                              size_t length, const char *format, ...)
{
    va_list arguments;

    TB_ASSERT(result != TB_REGEX_OK);
    if (error != NULL)
    {
        error->result = result;
        error->offset = offset;
        error->length = length;
        va_start(arguments, format);
        (void)tb_fmt_vbuffer(error->message, sizeof(error->message), format, arguments);
        va_end(arguments);
    }
    return result;
}

/* ---------------------------------------------------------------------------
 * The parser.
 * ------------------------------------------------------------------------- */

typedef struct tb_regex_parser
{
    const tb_allocator *allocator;
    const char *pattern;
    size_t length;
    size_t position;
    uint32_t flags;
    size_t depth;
    bool in_look;
    tb_regex_parsed *parsed;
    tb_regex_error *error;
    tb_regex_vector stack;   /* uint32_t: nodes waiting to be a node's children */
    tb_regex_vector scratch; /* tb_unicode_range: a class being built */
} tb_regex_parser;

static tb_regex_result tb_regex_parse_alternation(tb_regex_parser *parser, uint32_t *node);

static bool tb_regex_at_end(const tb_regex_parser *parser)
{
    return parser->position >= parser->length;
}

/* The byte at the position plus `ahead`, or 0 past the end. */
static char tb_regex_peek(const tb_regex_parser *parser, size_t ahead)
{
    if (parser->length - parser->position <= ahead)
    {
        return 0;
    }
    return parser->pattern[parser->position + ahead];
}

static tb_regex_node *tb_regex_node_at(const tb_regex_parser *parser, uint32_t index)
{
    TB_ASSERT(index < parser->parsed->nodes.length);
    return (tb_regex_node *)parser->parsed->nodes.data + index;
}

static uint32_t tb_regex_new_node(tb_regex_parser *parser, tb_regex_node_kind kind, size_t offset,
                                  size_t length)
{
    tb_regex_node *const node =
        (tb_regex_node *)tb_regex_vector_push(parser->allocator, &parser->parsed->nodes);

    node->kind = kind;
    node->maximum = 1;
    node->minimum = 1;
    node->greedy = true;
    node->offset = offset;
    node->length = length;
    return (uint32_t)(parser->parsed->nodes.length - 1);
}

static void tb_regex_push_index(tb_regex_parser *parser, uint32_t index)
{
    uint32_t *const slot = (uint32_t *)tb_regex_vector_push(parser->allocator, &parser->stack);

    *slot = index;
}

/* Makes the nodes on the stack from `base` the children of a new node, and
 * takes them off the stack. */
static uint32_t tb_regex_new_parent(tb_regex_parser *parser, tb_regex_node_kind kind, size_t base,
                                    size_t offset)
{
    const uint32_t first_child = (uint32_t)parser->parsed->children.length;
    const size_t count = parser->stack.length - base;
    uint32_t node = 0;

    for (size_t index = 0; index < count; index++)
    {
        uint32_t *const child =
            (uint32_t *)tb_regex_vector_push(parser->allocator, &parser->parsed->children);

        *child = ((const uint32_t *)parser->stack.data)[base + index];
    }
    parser->stack.length = base;
    node = tb_regex_new_node(parser, kind, offset, parser->position - offset);
    tb_regex_node_at(parser, node)->first_child = first_child;
    tb_regex_node_at(parser, node)->child_count = (uint32_t)count;
    return node;
}

static uint32_t tb_regex_new_unary(tb_regex_parser *parser, tb_regex_node_kind kind, uint32_t child,
                                   size_t offset)
{
    const size_t base = parser->stack.length;

    tb_regex_push_index(parser, child);
    return tb_regex_new_parent(parser, kind, base, offset);
}

static tb_regex_result tb_regex_enter(tb_regex_parser *parser, size_t offset)
{
    if (parser->depth >= TB_REGEX_NESTING_LIMIT)
    {
        return tb_regex_fail(parser->error, TB_REGEX_TOO_LARGE, offset, 1,
                             "groups and classes nest more than %d deep", TB_REGEX_NESTING_LIMIT);
    }
    parser->depth++;
    return TB_REGEX_OK;
}

/* ---------------------------------------------------------------------------
 * Sets of code points, as ranges in the scratch vector from a base.
 * ------------------------------------------------------------------------- */

static void tb_regex_add_range(tb_regex_parser *parser, uint32_t first, uint32_t last)
{
    tb_unicode_range *const range =
        (tb_unicode_range *)tb_regex_vector_push(parser->allocator, &parser->scratch);

    TB_ASSERT(first <= last);
    range->first = first;
    range->last = last;
}

static int tb_regex_compare_ranges(const void *left, const void *right, void *context)
{
    const tb_unicode_range *const a = (const tb_unicode_range *)left;
    const tb_unicode_range *const b = (const tb_unicode_range *)right;

    (void)context;
    if (a->first != b->first)
    {
        return a->first < b->first ? -1 : 1;
    }
    if (a->last != b->last)
    {
        return a->last < b->last ? -1 : 1;
    }
    return 0;
}

static tb_unicode_range *tb_regex_scratch_at(const tb_regex_parser *parser, size_t index)
{
    TB_ASSERT(index < parser->scratch.length);
    return (tb_unicode_range *)parser->scratch.data + index;
}

/* Sorts the ranges from `base` and merges those that touch or overlap. */
static void tb_regex_normalize(tb_regex_parser *parser, size_t base)
{
    const size_t count = parser->scratch.length - base;
    size_t kept = 0;

    if (count == 0)
    {
        return;
    }
    tb_sort(tb_regex_scratch_at(parser, base), count, sizeof(tb_unicode_range),
            tb_regex_compare_ranges, NULL);
    for (size_t index = 1; index < count; index++)
    {
        tb_unicode_range *const last_kept = tb_regex_scratch_at(parser, base + kept);
        const tb_unicode_range next = *tb_regex_scratch_at(parser, base + index);

        if (last_kept->last == TB_REGEX_MAX_CODE_POINT || next.first <= last_kept->last + 1)
        {
            if (next.last > last_kept->last)
            {
                last_kept->last = next.last;
            }
        }
        else
        {
            kept++;
            *tb_regex_scratch_at(parser, base + kept) = next;
        }
    }
    parser->scratch.length = base + kept + 1;
}

/* Replaces the normalized ranges from `base` with every code point they
 * leave out. */
static void tb_regex_negate(tb_regex_parser *parser, size_t base)
{
    const size_t count = parser->scratch.length - base;
    uint32_t next = 0;

    /* The complement goes after the ranges, then takes their place. */
    for (size_t index = 0; index < count; index++)
    {
        const tb_unicode_range range = *tb_regex_scratch_at(parser, base + index);

        if (range.first > next)
        {
            tb_regex_add_range(parser, next, range.first - 1);
        }
        if (range.last == TB_REGEX_MAX_CODE_POINT)
        {
            next = TB_REGEX_NO_CODE_POINT;
            break;
        }
        next = range.last + 1;
    }
    if (next != TB_REGEX_NO_CODE_POINT)
    {
        tb_regex_add_range(parser, next, TB_REGEX_MAX_CODE_POINT);
    }
    const size_t complement = parser->scratch.length - base - count;
    if (complement > 0 && count > 0)
    {
        memmove(tb_regex_scratch_at(parser, base), tb_regex_scratch_at(parser, base + count),
                complement * sizeof(tb_unicode_range));
    }
    parser->scratch.length = base + complement;
}

/* Adds to the normalized ranges from `base` every code point of the same
 * simple case fold as one of theirs. */
static void tb_regex_close_over_case(tb_regex_parser *parser, size_t base)
{
    const size_t count = parser->scratch.length - base;

    for (size_t index = 0; index < count; index++)
    {
        const tb_unicode_range range = *tb_regex_scratch_at(parser, base + index);
        size_t fold_count = 0;
        const size_t first_fold = tb_unicode_folds_between(range.first, range.last, &fold_count);

        for (size_t fold = first_fold; fold < first_fold + fold_count; fold++)
        {
            for (uint32_t other = 0; other < tb_unicode_folds[fold].count; other++)
            {
                const uint32_t code_point = tb_unicode_folds[fold].others[other];

                tb_regex_add_range(parser, code_point, code_point);
            }
        }
    }
    tb_regex_normalize(parser, base);
}

/* Adds the ranges of a Unicode property. */
static void tb_regex_add_property(tb_regex_parser *parser, const tb_unicode_property *property)
{
    for (size_t index = 0; index < property->range_count; index++)
    {
        const tb_unicode_range range = tb_unicode_ranges[property->first_range + index];

        tb_regex_add_range(parser, range.first, range.last);
    }
}

static void tb_regex_add_named_property(tb_regex_parser *parser, const char *name)
{
    const tb_unicode_property *const property = tb_unicode_property_find(name, tb_str_length(name));

    TB_ASSERT(property != NULL);
    tb_regex_add_property(parser, property);
}

/* Turns the ranges from `base` into a class of the tree, and takes them off
 * the scratch vector. */
static uint32_t tb_regex_new_class(tb_regex_parser *parser, size_t base)
{
    tb_regex_class_ranges *const class_ranges =
        (tb_regex_class_ranges *)tb_regex_vector_push(parser->allocator, &parser->parsed->classes);

    class_ranges->first_range = (uint32_t)parser->parsed->ranges.length;
    class_ranges->range_count = (uint32_t)(parser->scratch.length - base);
    for (size_t index = base; index < parser->scratch.length; index++)
    {
        tb_unicode_range *const range =
            (tb_unicode_range *)tb_regex_vector_push(parser->allocator, &parser->parsed->ranges);

        *range = *tb_regex_scratch_at(parser, index);
    }
    parser->scratch.length = base;
    return (uint32_t)(parser->parsed->classes.length - 1);
}

/* A node for the ranges from `base`: a character when they hold one code
 * point, otherwise a class. */
static uint32_t tb_regex_new_set_node(tb_regex_parser *parser, size_t base, size_t offset)
{
    const bool one_code_point =
        parser->scratch.length - base == 1 &&
        tb_regex_scratch_at(parser, base)->first == tb_regex_scratch_at(parser, base)->last;
    uint32_t node = 0;

    if (one_code_point)
    {
        const uint32_t code_point = tb_regex_scratch_at(parser, base)->first;

        parser->scratch.length = base;
        node = tb_regex_new_node(parser, TB_REGEX_NODE_CHAR, offset, parser->position - offset);
        tb_regex_node_at(parser, node)->value = code_point;
        return node;
    }
    const uint32_t class_index = tb_regex_new_class(parser, base);
    node = tb_regex_new_node(parser, TB_REGEX_NODE_CLASS, offset, parser->position - offset);
    tb_regex_node_at(parser, node)->value = class_index;
    return node;
}

/* A node for one literal code point, which under (?i) is the class of its
 * case fold. */
static uint32_t tb_regex_new_literal(tb_regex_parser *parser, uint32_t code_point, size_t offset)
{
    const size_t base = parser->scratch.length;

    tb_regex_add_range(parser, code_point, code_point);
    if ((parser->flags & TB_REGEX_IGNORE_CASE) != 0)
    {
        tb_regex_close_over_case(parser, base);
    }
    return tb_regex_new_set_node(parser, base, offset);
}

/* ---------------------------------------------------------------------------
 * Escapes.
 * ------------------------------------------------------------------------- */

/* The UTF-8 sequence at the position, decoded; the pattern was validated. */
static uint32_t tb_regex_take_code_point(tb_regex_parser *parser)
{
    uint32_t code_point = 0;
    size_t next = 0;
    const bool decoded =
        tb_utf8_decode(parser->pattern, parser->length, parser->position, &code_point, &next);

    TB_ASSERT_MSG(decoded, "the pattern was validated");
    (void)decoded;
    parser->position = next;
    return code_point;
}

static bool tb_regex_is_hex(char byte)
{
    return (byte >= '0' && byte <= '9') || (byte >= 'a' && byte <= 'f') ||
           (byte >= 'A' && byte <= 'F');
}

static uint32_t tb_regex_hex_value(char byte)
{
    if (byte >= '0' && byte <= '9')
    {
        return (uint32_t)(byte - '0');
    }
    if (byte >= 'a' && byte <= 'f')
    {
        return (uint32_t)(byte - 'a' + 10);
    }
    return (uint32_t)(byte - 'A' + 10);
}

/* `\xHH` or `\x{H...}`, after the `x`. */
static tb_regex_result tb_regex_parse_hex(tb_regex_parser *parser, size_t start,
                                          uint32_t *code_point)
{
    uint32_t value = 0;
    size_t digits = 0;

    if (tb_regex_peek(parser, 0) == '{')
    {
        parser->position++;
        while (tb_regex_is_hex(tb_regex_peek(parser, 0)))
        {
            if (value > TB_REGEX_MAX_CODE_POINT)
            {
                break;
            }
            value = value * 16 + tb_regex_hex_value(tb_regex_peek(parser, 0));
            parser->position++;
            digits++;
        }
        if (digits == 0 || tb_regex_peek(parser, 0) != '}')
        {
            return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, start, parser->position - start,
                                 "\\x{...} takes hexadecimal digits and a '}': \\x{1F9A1}");
        }
        parser->position++;
    }
    else
    {
        while (digits < 2 && tb_regex_is_hex(tb_regex_peek(parser, 0)))
        {
            value = value * 16 + tb_regex_hex_value(tb_regex_peek(parser, 0));
            parser->position++;
            digits++;
        }
        if (digits != 2)
        {
            return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, start, parser->position - start,
                                 "\\x takes two hexadecimal digits, or more in braces: \\x41, "
                                 "\\x{1F9A1}");
        }
    }
    if (value > TB_REGEX_MAX_CODE_POINT || (value >= 0xD800 && value <= 0xDFFF))
    {
        return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, start, parser->position - start,
                             "\\x names no Unicode scalar value: it must be at most 10FFFF, "
                             "and not a surrogate");
    }
    *code_point = value;
    return TB_REGEX_OK;
}

/* Adds an ASCII class by its POSIX name, as in `[[:alpha:]]`. */
static bool tb_regex_add_posix_class(tb_regex_parser *parser, const char *name, size_t length)
{
    static const struct
    {
        const char *name;
        const char *ranges; /* Pairs of bytes, each a range. */
    } classes[] = {
        {"alnum", "09AZaz"},
        {"alpha", "AZaz"},
        {"ascii", "\x01\x7F"},
        {"blank", "\t\t  "},
        {"cntrl", "\x01\x1F\x7F\x7F"},
        {"digit", "09"},
        {"graph", "!~"},
        {"lower", "az"},
        {"print", " ~"},
        {"punct", "!/:@[`{~"},
        {"space", "\t\r  "},
        {"upper", "AZ"},
        {"word", "09AZ__az"},
        {"xdigit", "09AFaf"},
    };

    for (size_t index = 0; index < sizeof(classes) / sizeof(classes[0]); index++)
    {
        const char *const ranges = classes[index].ranges;

        if (tb_str_length(classes[index].name) != length ||
            memcmp(classes[index].name, name, length) != 0)
        {
            continue;
        }
        for (size_t pair = 0; ranges[pair] != '\0'; pair += 2)
        {
            tb_regex_add_range(parser, (unsigned char)ranges[pair],
                               (unsigned char)ranges[pair + 1]);
        }
        /* NUL cannot be written in the strings above. */
        if (tb_str_equal(classes[index].name, "ascii") ||
            tb_str_equal(classes[index].name, "cntrl"))
        {
            tb_regex_add_range(parser, 0, 0);
        }
        return true;
    }
    return false;
}

/* Adds the ranges of `\d`, `\w` or `\s`, ASCII's or Unicode's. */
static void tb_regex_add_perl_class(tb_regex_parser *parser, char letter)
{
    const bool unicode = (parser->flags & TB_REGEX_UNICODE_CLASSES) != 0;

    if (letter == 'd')
    {
        if (unicode)
        {
            tb_regex_add_named_property(parser, "Nd");
            return;
        }
        tb_regex_add_range(parser, '0', '9');
        return;
    }
    if (letter == 'w')
    {
        if (unicode)
        {
            tb_regex_add_named_property(parser, "L");
            tb_regex_add_named_property(parser, "M");
            tb_regex_add_named_property(parser, "Nd");
            tb_regex_add_named_property(parser, "Pc");
            return;
        }
        tb_regex_add_range(parser, '0', '9');
        tb_regex_add_range(parser, 'A', 'Z');
        tb_regex_add_range(parser, '_', '_');
        tb_regex_add_range(parser, 'a', 'z');
        return;
    }
    TB_ASSERT(letter == 's');
    if (unicode)
    {
        tb_regex_add_named_property(parser, "White_Space");
        return;
    }
    tb_regex_add_range(parser, '\t', '\r');
    tb_regex_add_range(parser, ' ', ' ');
}

/* `\p{...}`, `\P{...}` or `\pL`, after the `p`. A `^` first in the braces,
 * as in `\p{^L}`, negates the property, and `negated` says so. */
static tb_regex_result tb_regex_parse_property(tb_regex_parser *parser, size_t start, bool *negated)
{
    const char *name = NULL;
    size_t length = 0;

    *negated = false;
    if (tb_regex_peek(parser, 0) == '{')
    {
        parser->position++;
        if (tb_regex_peek(parser, 0) == '^')
        {
            *negated = true;
            parser->position++;
        }
        name = parser->pattern + parser->position;
        while (!tb_regex_at_end(parser) && tb_regex_peek(parser, 0) != '}')
        {
            parser->position++;
            length++;
        }
        if (tb_regex_at_end(parser))
        {
            return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, start, parser->position - start,
                                 "\\p{ is never closed: \\p{L}, \\p{Greek}");
        }
        parser->position++;
    }
    else
    {
        const char letter = tb_regex_peek(parser, 0);

        if (!((letter >= 'A' && letter <= 'Z') || (letter >= 'a' && letter <= 'z')))
        {
            return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, start, parser->position - start,
                                 "\\p takes a letter or a name in braces: \\pL, \\p{Greek}");
        }
        name = parser->pattern + parser->position;
        length = 1;
        parser->position++;
    }
    /* "Script=Greek", "sc=Greek", "gc=L", "General_Category=Letter". */
    const char *const equals = (const char *)memchr(name, '=', length);
    if (equals != NULL)
    {
        const size_t prefix = (size_t)(equals - name);
        const bool known = (prefix == 6 && memcmp(name, "Script", 6) == 0) ||
                           (prefix == 2 && memcmp(name, "sc", 2) == 0) ||
                           (prefix == 2 && memcmp(name, "gc", 2) == 0) ||
                           (prefix == 16 && memcmp(name, "General_Category", 16) == 0);
        if (!known)
        {
            return tb_regex_fail(parser->error, TB_REGEX_UNKNOWN_PROPERTY, start,
                                 parser->position - start,
                                 "only Script= and General_Category= (sc=, gc=) may name a "
                                 "property's kind");
        }
        length -= prefix + 1;
        name = equals + 1;
    }
    if (length == 3 && memcmp(name, "Any", 3) == 0)
    {
        tb_regex_add_range(parser, 0, TB_REGEX_MAX_CODE_POINT);
        return TB_REGEX_OK;
    }
    if (length == 5 && memcmp(name, "ASCII", 5) == 0)
    {
        tb_regex_add_range(parser, 0, 0x7F);
        return TB_REGEX_OK;
    }
    const tb_unicode_property *const property = tb_unicode_property_find(name, length);
    if (property == NULL)
    {
        return tb_regex_fail(parser->error, TB_REGEX_UNKNOWN_PROPERTY, start,
                             parser->position - start,
                             "unknown property '%.*s': docs/regex.md lists the categories and "
                             "scripts",
                             (int)length, name);
    }
    tb_regex_add_property(parser, property);
    return TB_REGEX_OK;
}

/* What an escape stands for: a code point, or a set of them added to the
 * scratch vector. */
typedef struct tb_regex_escape
{
    bool is_set;
    uint32_t code_point;
} tb_regex_escape;

/* An escape that stands for characters, inside a class or out: `start` is
 * the '\', and the position is after the letter. */
static tb_regex_result tb_regex_parse_character_escape(tb_regex_parser *parser, size_t start,
                                                       char letter, tb_regex_escape *escape)
{
    static const char controls[] = "t\tn\nr\rf\fv\va\ae\x1B";

    for (size_t index = 0; controls[index] != '\0'; index += 2)
    {
        if (letter == controls[index])
        {
            escape->code_point = (unsigned char)controls[index + 1];
            return TB_REGEX_OK;
        }
    }
    switch (letter)
    {
    case 'd':
    case 'w':
    case 's':
        escape->is_set = true;
        tb_regex_add_perl_class(parser, letter);
        return TB_REGEX_OK;
    case 'D':
    case 'W':
    case 'S': {
        const size_t base = parser->scratch.length;

        escape->is_set = true;
        tb_regex_add_perl_class(parser, (char)(letter - 'A' + 'a'));
        tb_regex_normalize(parser, base);
        tb_regex_negate(parser, base);
        return TB_REGEX_OK;
    }
    case 'p':
    case 'P': {
        const size_t base = parser->scratch.length;
        bool negated = false;
        const tb_regex_result result = tb_regex_parse_property(parser, start, &negated);

        escape->is_set = true;
        if (result == TB_REGEX_OK && (letter == 'P') != negated)
        {
            tb_regex_normalize(parser, base);
            tb_regex_negate(parser, base);
        }
        return result;
    }
    case 'x':
        return tb_regex_parse_hex(parser, start, &escape->code_point);
    case '0':
        if (tb_regex_peek(parser, 0) >= '0' && tb_regex_peek(parser, 0) <= '9')
        {
            return tb_regex_fail(parser->error, TB_REGEX_UNSUPPORTED, start, 3,
                                 "octal escapes are not supported: write \\x{...}");
        }
        escape->code_point = 0;
        return TB_REGEX_OK;
    default:
        break;
    }
    if (letter >= '1' && letter <= '9')
    {
        size_t length = 2;

        while (tb_regex_peek(parser, 0) >= '0' && tb_regex_peek(parser, 0) <= '9')
        {
            parser->position++;
            length++;
        }
        return tb_regex_fail(parser->error, TB_REGEX_UNSUPPORTED, start, length,
                             "backreferences are not supported: they need a backtracking "
                             "matcher, whose time can grow exponentially with the text");
    }
    if (letter == 'k' || letter == 'g')
    {
        return tb_regex_fail(parser->error, TB_REGEX_UNSUPPORTED, start, 2,
                             "backreferences and subroutine calls (\\%c) are not supported: "
                             "they need a backtracking matcher",
                             letter);
    }
    if (letter == 'C')
    {
        return tb_regex_fail(parser->error, TB_REGEX_UNSUPPORTED, start, 2,
                             "\\C is not supported: it would match part of a character");
    }
    const bool is_letter_or_digit = (letter >= 'a' && letter <= 'z') ||
                                    (letter >= 'A' && letter <= 'Z') ||
                                    (letter >= '0' && letter <= '9');
    if (is_letter_or_digit)
    {
        return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, start, 2,
                             "unknown escape \\%c: docs/regex.md lists the escapes", letter);
    }
    /* Any other character escaped is itself: \. \* \\ \- \é. */
    parser->position--;
    escape->code_point = tb_regex_take_code_point(parser);
    return TB_REGEX_OK;
}

/* An escape outside a class: an assertion, or characters. */
static tb_regex_result tb_regex_parse_escape(tb_regex_parser *parser, uint32_t *node)
{
    const size_t start = parser->position;
    const bool unicode = (parser->flags & TB_REGEX_UNICODE_CLASSES) != 0;
    tb_regex_escape escape = {0};
    tb_regex_assertion assertion = TB_REGEX_ASSERT_TEXT_START;
    tb_regex_result result = TB_REGEX_OK;

    parser->position++;
    if (tb_regex_at_end(parser))
    {
        return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, start, 1,
                             "the pattern ends with a lone '\\': write \\\\ for a backslash");
    }
    const char letter = tb_regex_peek(parser, 0);
    parser->position++;
    switch (letter)
    {
    case 'A':
        assertion = TB_REGEX_ASSERT_TEXT_START;
        break;
    case 'z':
        assertion = TB_REGEX_ASSERT_TEXT_END;
        break;
    case 'b':
        assertion = unicode ? TB_REGEX_ASSERT_UNICODE_WORD_BOUNDARY : TB_REGEX_ASSERT_WORD_BOUNDARY;
        break;
    case 'B':
        assertion =
            unicode ? TB_REGEX_ASSERT_NOT_UNICODE_WORD_BOUNDARY : TB_REGEX_ASSERT_NOT_WORD_BOUNDARY;
        break;
    case 'Z':
        return tb_regex_fail(parser->error, TB_REGEX_UNSUPPORTED, start, 2,
                             "\\Z is not supported: write \\z for the end of the text, or "
                             "\\n?\\z to allow a last newline");
    case 'G':
        return tb_regex_fail(parser->error, TB_REGEX_UNSUPPORTED, start, 2,
                             "\\G is not supported: search from an offset with tb_regex_find()");
    default: {
        const size_t base = parser->scratch.length;

        result = tb_regex_parse_character_escape(parser, start, letter, &escape);
        if (result != TB_REGEX_OK)
        {
            return result;
        }
        if (!escape.is_set)
        {
            *node = tb_regex_new_literal(parser, escape.code_point, start);
            return TB_REGEX_OK;
        }
        tb_regex_normalize(parser, base);
        if ((parser->flags & TB_REGEX_IGNORE_CASE) != 0)
        {
            tb_regex_close_over_case(parser, base);
        }
        *node = tb_regex_new_set_node(parser, base, start);
        return TB_REGEX_OK;
    }
    }
    *node = tb_regex_new_node(parser, TB_REGEX_NODE_ASSERT, start, 2);
    tb_regex_node_at(parser, *node)->value = (uint32_t)assertion;
    if (assertion == TB_REGEX_ASSERT_UNICODE_WORD_BOUNDARY ||
        assertion == TB_REGEX_ASSERT_NOT_UNICODE_WORD_BOUNDARY)
    {
        if (parser->parsed->word_class == UINT32_MAX)
        {
            const size_t base = parser->scratch.length;

            tb_regex_add_perl_class(parser, 'w');
            tb_regex_normalize(parser, base);
            parser->parsed->word_class = tb_regex_new_class(parser, base);
        }
    }
    return TB_REGEX_OK;
}

/* ---------------------------------------------------------------------------
 * Classes.
 * ------------------------------------------------------------------------- */

/* `[:name:]` or `[:^name:]` at the position, if there is one: adds its
 * ranges and returns true. */
static tb_regex_result tb_regex_parse_posix(tb_regex_parser *parser, bool *found)
{
    const size_t start = parser->position;
    size_t end = start + 2;
    bool negated = false;

    *found = false;
    while (end + 1 < parser->length &&
           !(parser->pattern[end] == ':' && parser->pattern[end + 1] == ']'))
    {
        if (parser->pattern[end] == ']')
        {
            return TB_REGEX_OK;
        }
        end++;
    }
    if (end + 1 >= parser->length)
    {
        return TB_REGEX_OK;
    }
    *found = true;
    size_t name = start + 2;
    if (parser->pattern[name] == '^')
    {
        negated = true;
        name++;
    }
    const size_t base = parser->scratch.length;
    if (!tb_regex_add_posix_class(parser, parser->pattern + name, end - name))
    {
        return tb_regex_fail(parser->error, TB_REGEX_UNKNOWN_PROPERTY, start, end + 2 - start,
                             "unknown class [:%.*s:]: the classes are alnum, alpha, ascii, "
                             "blank, cntrl, digit, graph, lower, print, punct, space, upper, "
                             "word and xdigit",
                             (int)(end - name), parser->pattern + name);
    }
    if (negated)
    {
        tb_regex_normalize(parser, base);
        tb_regex_negate(parser, base);
    }
    parser->position = end + 2;
    return TB_REGEX_OK;
}

/* One item of a class: a code point, or a set added to the scratch vector. */
static tb_regex_result tb_regex_parse_class_item(tb_regex_parser *parser, tb_regex_escape *item)
{
    const size_t start = parser->position;

    *item = TB_LITERAL(tb_regex_escape){0};
    if (tb_regex_peek(parser, 0) != '\\')
    {
        item->code_point = tb_regex_take_code_point(parser);
        return TB_REGEX_OK;
    }
    parser->position++;
    if (tb_regex_at_end(parser))
    {
        return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, start, 1,
                             "the pattern ends with a lone '\\': write \\\\ for a backslash");
    }
    const char letter = tb_regex_peek(parser, 0);
    parser->position++;
    if (letter == 'b')
    {
        return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, start, 2,
                             "\\b is a word boundary, which a class cannot hold: write \\x08 "
                             "for a backspace");
    }
    if (letter == 'A' || letter == 'z' || letter == 'Z' || letter == 'B' || letter == 'G')
    {
        return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, start, 2,
                             "\\%c is an assertion, which a class cannot hold", letter);
    }
    return tb_regex_parse_character_escape(parser, start, letter, item);
}

static tb_regex_result tb_regex_parse_class(tb_regex_parser *parser, uint32_t *node)
{
    const size_t open = parser->position;
    const size_t base = parser->scratch.length;
    bool negated = false;
    bool first = true;
    tb_regex_result result = tb_regex_enter(parser, open);

    if (result != TB_REGEX_OK)
    {
        return result;
    }
    parser->position++;
    if (tb_regex_peek(parser, 0) == '^')
    {
        negated = true;
        parser->position++;
    }
    for (;;)
    {
        tb_regex_escape low = {0};
        tb_regex_escape high = {0};
        const size_t item_start = parser->position;

        if (tb_regex_at_end(parser))
        {
            return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, open, 1,
                                 "this class is never closed: add ']', or write \\[ for the "
                                 "character");
        }
        if (tb_regex_peek(parser, 0) == ']' && !first)
        {
            parser->position++;
            break;
        }
        first = false;
        if (tb_regex_peek(parser, 0) == '[' && tb_regex_peek(parser, 1) == ':')
        {
            bool found = false;

            result = tb_regex_parse_posix(parser, &found);
            if (result != TB_REGEX_OK)
            {
                return result;
            }
            if (found)
            {
                continue;
            }
        }
        result = tb_regex_parse_class_item(parser, &low);
        if (result != TB_REGEX_OK)
        {
            return result;
        }
        const bool is_range = tb_regex_peek(parser, 0) == '-' && tb_regex_peek(parser, 1) != ']' &&
                              parser->length - parser->position > 1;
        if (!is_range)
        {
            if (!low.is_set)
            {
                tb_regex_add_range(parser, low.code_point, low.code_point);
            }
            continue;
        }
        if (low.is_set)
        {
            return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, item_start,
                                 parser->position + 1 - item_start,
                                 "a range cannot begin with a class such as \\d: write \\- for "
                                 "the character");
        }
        parser->position++;
        result = tb_regex_parse_class_item(parser, &high);
        if (result != TB_REGEX_OK)
        {
            return result;
        }
        if (high.is_set)
        {
            return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, item_start,
                                 parser->position - item_start,
                                 "a range cannot end with a class such as \\d");
        }
        if (low.code_point > high.code_point)
        {
            return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, item_start,
                                 parser->position - item_start,
                                 "this range is out of order: its first character comes after "
                                 "its last");
        }
        tb_regex_add_range(parser, low.code_point, high.code_point);
    }
    tb_regex_normalize(parser, base);
    if ((parser->flags & TB_REGEX_IGNORE_CASE) != 0)
    {
        tb_regex_close_over_case(parser, base);
    }
    if (negated)
    {
        tb_regex_negate(parser, base);
    }
    parser->depth--;
    if (parser->scratch.length == base)
    {
        /* A class of nothing, such as [^\x{0}-\x{10FFFF}], matches nothing. */
        const uint32_t class_index = tb_regex_new_class(parser, base);

        *node = tb_regex_new_node(parser, TB_REGEX_NODE_CLASS, open, parser->position - open);
        tb_regex_node_at(parser, *node)->value = class_index;
        return TB_REGEX_OK;
    }
    *node = tb_regex_new_set_node(parser, base, open);
    return TB_REGEX_OK;
}

/* ---------------------------------------------------------------------------
 * Groups.
 * ------------------------------------------------------------------------- */

/* The most characters a node can match, at most TB_REGEX_LOOKAHEAD_LIMIT + 1,
 * which stands for more, or unbounded. */
static uint32_t tb_regex_longest(const tb_regex_parser *parser, uint32_t index)
{
    const uint32_t beyond = TB_REGEX_LOOKAHEAD_LIMIT + 1;
    const tb_regex_node node = *tb_regex_node_at(parser, index);
    const uint32_t *const children = (const uint32_t *)parser->parsed->children.data;
    uint32_t longest = 0;

    switch (node.kind)
    {
    case TB_REGEX_NODE_CHAR:
    case TB_REGEX_NODE_CLASS:
    case TB_REGEX_NODE_ANY:
    case TB_REGEX_NODE_ANY_BUT_NEWLINE:
        return 1;
    case TB_REGEX_NODE_CONCAT:
        for (uint32_t child = 0; child < node.child_count; child++)
        {
            longest += tb_regex_longest(parser, children[node.first_child + child]);
            if (longest >= beyond)
            {
                return beyond;
            }
        }
        return longest;
    case TB_REGEX_NODE_ALTERNATE:
        for (uint32_t child = 0; child < node.child_count; child++)
        {
            const uint32_t length = tb_regex_longest(parser, children[node.first_child + child]);

            if (length > longest)
            {
                longest = length;
            }
        }
        return longest;
    case TB_REGEX_NODE_REPEAT: {
        const uint32_t once = tb_regex_longest(parser, children[node.first_child]);

        if (once == 0)
        {
            return 0;
        }
        if (node.maximum == TB_REGEX_UNBOUNDED_COUNT || node.maximum >= beyond)
        {
            return beyond;
        }
        const uint64_t all = (uint64_t)once * node.maximum;
        return all >= beyond ? beyond : (uint32_t)all;
    }
    case TB_REGEX_NODE_CAPTURE:
        return tb_regex_longest(parser, children[node.first_child]);
    case TB_REGEX_NODE_EMPTY:
    case TB_REGEX_NODE_ASSERT:
    case TB_REGEX_NODE_LOOK:
        return 0;
    }
    return beyond;
}

static bool tb_regex_is_name_start(char byte)
{
    return byte == '_' || (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z');
}

static bool tb_regex_is_name_byte(char byte)
{
    return tb_regex_is_name_start(byte) || (byte >= '0' && byte <= '9');
}

/* A group's name, up to `close`, which is taken too. */
static tb_regex_result tb_regex_parse_name(tb_regex_parser *parser, size_t open, char close,
                                           tb_regex_name_span *name)
{
    const size_t start = parser->position;

    while (tb_regex_is_name_byte(tb_regex_peek(parser, 0)))
    {
        parser->position++;
    }
    const size_t length = parser->position - start;
    if (length == 0 || !tb_regex_is_name_start(parser->pattern[start]) ||
        tb_regex_peek(parser, 0) != close)
    {
        return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, open, parser->position + 1 - open,
                             "a group's name is a letter or '_', then letters, digits and '_', "
                             "and ends with '%c'",
                             close);
    }
    parser->position++;
    const tb_regex_name_span *const names = (const tb_regex_name_span *)parser->parsed->names.data;
    for (size_t index = 0; index < parser->parsed->names.length; index++)
    {
        const bool same =
            names[index].length == length &&
            memcmp(parser->pattern + names[index].offset, parser->pattern + start, length) == 0;
        if (same)
        {
            return tb_regex_fail(parser->error, TB_REGEX_DUPLICATE_NAME, start, length,
                                 "two groups are named '%.*s': give each its own name", (int)length,
                                 parser->pattern + start);
        }
    }
    name->offset = start;
    name->length = length;
    return TB_REGEX_OK;
}

/* Flags after "(?", up to ')' or ':'. */
static tb_regex_result tb_regex_parse_flags(tb_regex_parser *parser, size_t open, uint32_t *flags,
                                            bool *scoped)
{
    bool clearing = false;
    uint32_t result = *flags;

    for (;;)
    {
        const char letter = tb_regex_peek(parser, 0);
        uint32_t flag = 0;

        if (letter == ')' || letter == ':')
        {
            *scoped = letter == ':';
            parser->position++;
            *flags = result;
            return TB_REGEX_OK;
        }
        switch (letter)
        {
        case 'i':
            flag = TB_REGEX_IGNORE_CASE;
            break;
        case 'm':
            flag = TB_REGEX_MULTILINE;
            break;
        case 's':
            flag = TB_REGEX_DOT_ALL;
            break;
        case 'u':
            flag = TB_REGEX_UNICODE_CLASSES;
            break;
        case '-':
            if (clearing)
            {
                return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, open,
                                     parser->position + 1 - open,
                                     "flags take one '-', before the flags it clears: (?i-s)");
            }
            clearing = true;
            parser->position++;
            continue;
        case 0:
            return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, open, 1,
                                 "this group is never closed");
        default:
            return tb_regex_fail(parser->error, TB_REGEX_UNSUPPORTED, parser->position, 1,
                                 "the flag '%c' is not supported: the flags are i, m, s and u",
                                 letter);
        }
        if (clearing)
        {
            result &= ~flag;
        }
        else
        {
            result |= flag;
        }
        parser->position++;
    }
}

/* What a group is, after "(?". */
typedef enum tb_regex_group_kind
{
    TB_REGEX_GROUP_CAPTURE,
    TB_REGEX_GROUP_PLAIN,
    TB_REGEX_GROUP_LOOK,
    TB_REGEX_GROUP_NEGATIVE_LOOK,
    TB_REGEX_GROUP_FLAGS_ONLY
} tb_regex_group_kind;

static tb_regex_result tb_regex_refuse_group(tb_regex_parser *parser, size_t open, size_t length,
                                             const char *what)
{
    return tb_regex_fail(parser->error, TB_REGEX_UNSUPPORTED, open, length,
                         "%s are not supported: they need a backtracking matcher, whose time "
                         "can grow exponentially with the text",
                         what);
}

/* Reads what follows "(?" and says what the group is. */
static tb_regex_result tb_regex_parse_group_head(tb_regex_parser *parser, size_t open,
                                                 tb_regex_group_kind *kind,
                                                 tb_regex_name_span *name, uint32_t *flags)
{
    const char first = tb_regex_peek(parser, 0);
    const char second = tb_regex_peek(parser, 1);
    bool scoped = false;
    tb_regex_result result = TB_REGEX_OK;

    switch (first)
    {
    case ':':
        parser->position++;
        *kind = TB_REGEX_GROUP_PLAIN;
        return TB_REGEX_OK;
    case '=':
        parser->position++;
        *kind = TB_REGEX_GROUP_LOOK;
        return TB_REGEX_OK;
    case '!':
        parser->position++;
        *kind = TB_REGEX_GROUP_NEGATIVE_LOOK;
        return TB_REGEX_OK;
    case '<':
        if (second == '=' || second == '!')
        {
            return tb_regex_fail(parser->error, TB_REGEX_UNSUPPORTED, open, 4,
                                 "lookbehind is not supported: match what comes before, and "
                                 "take the group after it");
        }
        parser->position++;
        *kind = TB_REGEX_GROUP_CAPTURE;
        return tb_regex_parse_name(parser, open, '>', name);
    case '\'':
        parser->position++;
        *kind = TB_REGEX_GROUP_CAPTURE;
        return tb_regex_parse_name(parser, open, '\'', name);
    case 'P':
        if (second == '<')
        {
            parser->position += 2;
            *kind = TB_REGEX_GROUP_CAPTURE;
            return tb_regex_parse_name(parser, open, '>', name);
        }
        if (second == '=')
        {
            return tb_regex_refuse_group(parser, open, 4, "backreferences");
        }
        if (second == '>')
        {
            return tb_regex_refuse_group(parser, open, 4, "subroutine calls");
        }
        return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, open, 3,
                             "(?P must be followed by <name>: (?P<name>...)");
    case '>':
        return tb_regex_refuse_group(parser, open, 3, "atomic groups");
    case '|':
        return tb_regex_refuse_group(parser, open, 3, "branch resets");
    case '(':
        return tb_regex_refuse_group(parser, open, 3, "conditionals");
    case 'R':
    case '&':
    case '+':
        return tb_regex_refuse_group(parser, open, 3, "recursion and subroutine calls");
    case '#':
        return tb_regex_fail(parser->error, TB_REGEX_UNSUPPORTED, open, 3,
                             "comments in a pattern are not supported");
    default:
        break;
    }
    if ((first >= '0' && first <= '9') || (first == '-' && second >= '0' && second <= '9'))
    {
        return tb_regex_refuse_group(parser, open, 3, "recursion and subroutine calls");
    }
    result = tb_regex_parse_flags(parser, open, flags, &scoped);
    if (result != TB_REGEX_OK)
    {
        return result;
    }
    *kind = scoped ? TB_REGEX_GROUP_PLAIN : TB_REGEX_GROUP_FLAGS_ONLY;
    return TB_REGEX_OK;
}

static tb_regex_result tb_regex_parse_group(tb_regex_parser *parser, uint32_t *node, bool *added)
{
    const size_t open = parser->position;
    const uint32_t saved_flags = parser->flags;
    tb_regex_group_kind kind = TB_REGEX_GROUP_CAPTURE;
    tb_regex_name_span name = {0};
    uint32_t flags = parser->flags;
    uint32_t child = 0;
    size_t group = 0;
    tb_regex_result result = tb_regex_enter(parser, open);

    if (result != TB_REGEX_OK)
    {
        return result;
    }
    parser->position++;
    if (tb_regex_peek(parser, 0) == '?')
    {
        parser->position++;
        result = tb_regex_parse_group_head(parser, open, &kind, &name, &flags);
        if (result != TB_REGEX_OK)
        {
            return result;
        }
    }
    if (kind == TB_REGEX_GROUP_FLAGS_ONLY)
    {
        /* (?i) sets the flags for the rest of the group it is in. */
        parser->flags = flags;
        parser->depth--;
        *added = false;
        return TB_REGEX_OK;
    }
    if (kind == TB_REGEX_GROUP_CAPTURE)
    {
        if (parser->in_look)
        {
            return tb_regex_fail(parser->error, TB_REGEX_UNSUPPORTED, open, 1,
                                 "a group in a lookahead cannot capture: write (?:...)");
        }
        if (parser->parsed->group_count > TB_REGEX_GROUP_LIMIT)
        {
            return tb_regex_fail(parser->error, TB_REGEX_TOO_LARGE, open, 1,
                                 "a pattern may have at most %d groups", TB_REGEX_GROUP_LIMIT);
        }
        group = parser->parsed->group_count;
        parser->parsed->group_count++;
        *(tb_regex_name_span *)tb_regex_vector_push(parser->allocator, &parser->parsed->names) =
            name;
    }
    const bool is_look = kind == TB_REGEX_GROUP_LOOK || kind == TB_REGEX_GROUP_NEGATIVE_LOOK;
    if (is_look)
    {
        if (parser->in_look)
        {
            return tb_regex_fail(parser->error, TB_REGEX_UNSUPPORTED, open, 3,
                                 "a lookahead cannot hold another lookahead");
        }
        parser->in_look = true;
    }
    parser->flags = flags;
    result = tb_regex_parse_alternation(parser, &child);
    if (result != TB_REGEX_OK)
    {
        return result;
    }
    if (tb_regex_peek(parser, 0) != ')')
    {
        return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, open, 1,
                             "this group is never closed: add ')', or write \\( for the "
                             "character");
    }
    parser->position++;
    parser->flags = saved_flags;
    parser->depth--;
    *added = true;
    if (kind == TB_REGEX_GROUP_PLAIN)
    {
        *node = child;
        return TB_REGEX_OK;
    }
    if (kind == TB_REGEX_GROUP_CAPTURE)
    {
        *node = tb_regex_new_unary(parser, TB_REGEX_NODE_CAPTURE, child, open);
        tb_regex_node_at(parser, *node)->value = (uint32_t)group;
        return TB_REGEX_OK;
    }
    parser->in_look = false;
    if (tb_regex_longest(parser, child) > TB_REGEX_LOOKAHEAD_LIMIT)
    {
        return tb_regex_fail(parser->error, TB_REGEX_UNBOUNDED, open, parser->position - open,
                             "a lookahead must match at most %d characters: bound its "
                             "repetitions, as a{0,20} for a*",
                             TB_REGEX_LOOKAHEAD_LIMIT);
    }
    *node = tb_regex_new_unary(parser, TB_REGEX_NODE_LOOK, child, open);
    tb_regex_node_at(parser, *node)->value = kind == TB_REGEX_GROUP_NEGATIVE_LOOK ? 1u : 0u;
    parser->parsed->look_count++;
    return TB_REGEX_OK;
}

/* ---------------------------------------------------------------------------
 * Atoms, repetition, sequences and alternatives.
 * ------------------------------------------------------------------------- */

static tb_regex_result tb_regex_parse_atom(tb_regex_parser *parser, uint32_t *node, bool *added)
{
    const size_t start = parser->position;
    const char byte = tb_regex_peek(parser, 0);
    const bool multiline = (parser->flags & TB_REGEX_MULTILINE) != 0;

    *added = true;
    switch (byte)
    {
    case '(':
        return tb_regex_parse_group(parser, node, added);
    case '[':
        return tb_regex_parse_class(parser, node);
    case '\\':
        return tb_regex_parse_escape(parser, node);
    case '.':
        parser->position++;
        if ((parser->flags & TB_REGEX_DOT_ALL) != 0)
        {
            *node = tb_regex_new_node(parser, TB_REGEX_NODE_ANY, start, 1);
            return TB_REGEX_OK;
        }
        *node = tb_regex_new_node(parser, TB_REGEX_NODE_ANY_BUT_NEWLINE, start, 1);
        return TB_REGEX_OK;
    case '^':
    case '$':
        parser->position++;
        *node = tb_regex_new_node(parser, TB_REGEX_NODE_ASSERT, start, 1);
        if (byte == '^')
        {
            tb_regex_node_at(parser, *node)->value =
                multiline ? TB_REGEX_ASSERT_LINE_START : TB_REGEX_ASSERT_TEXT_START;
        }
        else
        {
            tb_regex_node_at(parser, *node)->value =
                multiline ? TB_REGEX_ASSERT_LINE_END : TB_REGEX_ASSERT_TEXT_END;
        }
        return TB_REGEX_OK;
    case '*':
    case '+':
    case '?':
    case '{':
        return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, start, 1,
                             "'%c' repeats what is before it, and there is nothing: write \\%c "
                             "for the character",
                             byte, byte);
    default:
        *node = tb_regex_new_literal(parser, tb_regex_take_code_point(parser), start);
        return TB_REGEX_OK;
    }
}

/* Decimal digits at the position, as a count; more than the repetition
 * limit stands for too many. */
static bool tb_regex_parse_count(tb_regex_parser *parser, uint32_t *count)
{
    uint32_t value = 0;
    bool any = false;

    while (tb_regex_peek(parser, 0) >= '0' && tb_regex_peek(parser, 0) <= '9')
    {
        if (value <= TB_REGEX_REPEAT_LIMIT)
        {
            value = value * 10 + (uint32_t)(tb_regex_peek(parser, 0) - '0');
        }
        parser->position++;
        any = true;
    }
    *count = value;
    return any;
}

/* `{n}`, `{n,}` or `{n,m}`. */
static tb_regex_result tb_regex_parse_counted(tb_regex_parser *parser, uint32_t *minimum,
                                              uint32_t *maximum)
{
    const size_t open = parser->position;

    parser->position++;
    if (!tb_regex_parse_count(parser, minimum))
    {
        return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, open, 1,
                             "'{' begins a repetition, which needs its least count: {2}, {2,} "
                             "or {2,5}; write \\{ for the character");
    }
    *maximum = *minimum;
    if (tb_regex_peek(parser, 0) == ',')
    {
        parser->position++;
        *maximum = TB_REGEX_UNBOUNDED_COUNT;
        if (tb_regex_peek(parser, 0) != '}' && !tb_regex_parse_count(parser, maximum))
        {
            return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, open, parser->position - open,
                                 "a repetition is {2}, {2,} or {2,5}");
        }
    }
    if (tb_regex_peek(parser, 0) != '}')
    {
        return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, open, parser->position - open,
                             "this repetition is never closed: {2}, {2,} or {2,5}");
    }
    parser->position++;
    const bool too_many =
        *minimum > TB_REGEX_REPEAT_LIMIT ||
        (*maximum != TB_REGEX_UNBOUNDED_COUNT && *maximum > TB_REGEX_REPEAT_LIMIT);
    if (too_many)
    {
        return tb_regex_fail(parser->error, TB_REGEX_TOO_LARGE, open, parser->position - open,
                             "a repetition counts at most %d", TB_REGEX_REPEAT_LIMIT);
    }
    if (*minimum > *maximum)
    {
        return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, open, parser->position - open,
                             "this repetition's least count is more than its greatest");
    }
    return TB_REGEX_OK;
}

static bool tb_regex_is_quantifier(char byte)
{
    return byte == '*' || byte == '+' || byte == '?' || byte == '{';
}

static tb_regex_result tb_regex_parse_repeat(tb_regex_parser *parser, uint32_t *node, bool *added)
{
    const size_t start = parser->position;
    uint32_t minimum = 0;
    uint32_t maximum = 0;
    tb_regex_result result = tb_regex_parse_atom(parser, node, added);

    if (result != TB_REGEX_OK || !*added || !tb_regex_is_quantifier(tb_regex_peek(parser, 0)))
    {
        return result;
    }
    const size_t quantifier = parser->position;
    const tb_regex_node_kind kind = tb_regex_node_at(parser, *node)->kind;
    if (kind == TB_REGEX_NODE_ASSERT || kind == TB_REGEX_NODE_LOOK)
    {
        return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, quantifier, 1,
                             "an assertion matches no characters, and cannot be repeated");
    }
    switch (tb_regex_peek(parser, 0))
    {
    case '*':
        maximum = TB_REGEX_UNBOUNDED_COUNT;
        parser->position++;
        break;
    case '+':
        minimum = 1;
        maximum = TB_REGEX_UNBOUNDED_COUNT;
        parser->position++;
        break;
    case '?':
        maximum = 1;
        parser->position++;
        break;
    default:
        result = tb_regex_parse_counted(parser, &minimum, &maximum);
        if (result != TB_REGEX_OK)
        {
            return result;
        }
        break;
    }
    bool greedy = true;
    if (tb_regex_peek(parser, 0) == '?')
    {
        greedy = false;
        parser->position++;
    }
    else if (tb_regex_peek(parser, 0) == '+')
    {
        return tb_regex_fail(parser->error, TB_REGEX_UNSUPPORTED, quantifier,
                             parser->position + 1 - quantifier,
                             "possessive repetition is not supported: write the greedy form");
    }
    if (tb_regex_is_quantifier(tb_regex_peek(parser, 0)))
    {
        return tb_regex_fail(parser->error, TB_REGEX_SYNTAX, parser->position, 1,
                             "a repetition cannot be repeated: group it first, as (?:a*)*");
    }
    *node = tb_regex_new_unary(parser, TB_REGEX_NODE_REPEAT, *node, start);
    tb_regex_node *const repeat = tb_regex_node_at(parser, *node);
    repeat->minimum = minimum;
    repeat->maximum = maximum;
    repeat->greedy = greedy;
    return TB_REGEX_OK;
}

static tb_regex_result tb_regex_parse_concat(tb_regex_parser *parser, uint32_t *node)
{
    const size_t start = parser->position;
    const size_t base = parser->stack.length;

    while (!tb_regex_at_end(parser) && tb_regex_peek(parser, 0) != '|' &&
           tb_regex_peek(parser, 0) != ')')
    {
        uint32_t item = 0;
        bool added = false;
        const tb_regex_result result = tb_regex_parse_repeat(parser, &item, &added);

        if (result != TB_REGEX_OK)
        {
            return result;
        }
        if (added)
        {
            tb_regex_push_index(parser, item);
        }
    }
    const size_t count = parser->stack.length - base;
    if (count == 0)
    {
        *node = tb_regex_new_node(parser, TB_REGEX_NODE_EMPTY, start, 0);
        return TB_REGEX_OK;
    }
    if (count == 1)
    {
        *node = ((const uint32_t *)parser->stack.data)[base];
        parser->stack.length = base;
        return TB_REGEX_OK;
    }
    *node = tb_regex_new_parent(parser, TB_REGEX_NODE_CONCAT, base, start);
    return TB_REGEX_OK;
}

static tb_regex_result tb_regex_parse_alternation(tb_regex_parser *parser, uint32_t *node)
{
    const size_t start = parser->position;
    const size_t base = parser->stack.length;
    uint32_t branch = 0;
    tb_regex_result result = tb_regex_parse_concat(parser, &branch);

    if (result != TB_REGEX_OK)
    {
        return result;
    }
    if (tb_regex_peek(parser, 0) != '|')
    {
        *node = branch;
        return TB_REGEX_OK;
    }
    tb_regex_push_index(parser, branch);
    while (tb_regex_peek(parser, 0) == '|')
    {
        parser->position++;
        result = tb_regex_parse_concat(parser, &branch);
        if (result != TB_REGEX_OK)
        {
            return result;
        }
        tb_regex_push_index(parser, branch);
    }
    *node = tb_regex_new_parent(parser, TB_REGEX_NODE_ALTERNATE, base, start);
    return TB_REGEX_OK;
}

tb_regex_result tb_regex_parse(const tb_allocator *allocator, tb_text pattern, uint32_t flags,
                               tb_regex_parsed *parsed, tb_regex_error *error)
{
    tb_regex_parser parser = {0};
    size_t invalid = 0;
    tb_regex_result result = TB_REGEX_OK;

    TB_ASSERT(parsed != NULL);
    parsed->nodes.element_size = sizeof(tb_regex_node);
    parsed->children.element_size = sizeof(uint32_t);
    parsed->ranges.element_size = sizeof(tb_unicode_range);
    parsed->classes.element_size = sizeof(tb_regex_class_ranges);
    parsed->names.element_size = sizeof(tb_regex_name_span);
    parsed->group_count = 1;
    parsed->word_class = UINT32_MAX;
    if (!tb_utf8_validate(pattern.bytes, pattern.length, &invalid))
    {
        return tb_regex_fail(error, TB_REGEX_INVALID_UTF8, invalid, 1,
                             "the pattern is not UTF-8 at byte %zu", invalid);
    }
    parser.allocator = allocator;
    parser.pattern = pattern.bytes;
    parser.length = pattern.length;
    parser.flags = flags;
    parser.parsed = parsed;
    parser.error = error;
    parser.stack.element_size = sizeof(uint32_t);
    parser.scratch.element_size = sizeof(tb_unicode_range);
    result = tb_regex_parse_alternation(&parser, &parsed->root);
    if (result == TB_REGEX_OK && !tb_regex_at_end(&parser))
    {
        result = tb_regex_fail(error, TB_REGEX_SYNTAX, parser.position, 1,
                               "this ')' closes no group: write \\) for the character");
    }
    tb_regex_vector_release(allocator, &parser.stack);
    tb_regex_vector_release(allocator, &parser.scratch);
    return result;
}

void tb_regex_parsed_release(const tb_allocator *allocator, tb_regex_parsed *parsed)
{
    TB_ASSERT(parsed != NULL);
    tb_regex_vector_release(allocator, &parsed->nodes);
    tb_regex_vector_release(allocator, &parsed->children);
    tb_regex_vector_release(allocator, &parsed->ranges);
    tb_regex_vector_release(allocator, &parsed->classes);
    tb_regex_vector_release(allocator, &parsed->names);
}
