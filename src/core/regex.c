/* The public interface of regular expressions (badger/regex.h): compiling,
 * a compiled pattern's groups, and the productivity layer over
 * tb_regex_find(), which regex_vm.c holds with the matcher. */
#include "regex_internal.h"

#include "badger/assert.h"
#include "badger/utf8.h"

#include <string.h>

#define TB_REGEX_KNOWN_FLAGS                                                                       \
    ((uint32_t)TB_REGEX_IGNORE_CASE | (uint32_t)TB_REGEX_MULTILINE | (uint32_t)TB_REGEX_DOT_ALL |  \
     (uint32_t)TB_REGEX_UNICODE_CLASSES)

/* ---------------------------------------------------------------------------
 * Compiling.
 * ------------------------------------------------------------------------- */

static void tb_regex_free_array(const tb_allocator *allocator, void *memory, size_t count,
                                size_t size)
{
    if (memory != NULL)
    {
        tb_allocator_free(allocator, memory, count * size, TB_REGEX_ALIGNMENT);
    }
}

void tb_regex_destroy(tb_regex *regex)
{
    if (regex == NULL)
    {
        return;
    }
    const tb_allocator allocator = regex->allocator;

    tb_allocator_free(&allocator, regex->pattern, regex->pattern_length + 1, 1);
    tb_regex_free_array(&allocator, regex->program, regex->program_length,
                        sizeof(tb_regex_instruction));
    if (regex->classes != NULL)
    {
        tb_allocator_free(&allocator, regex->classes, regex->class_count * sizeof(tb_regex_class),
                          TB_ALIGN_OF(tb_regex_class));
    }
    tb_regex_free_array(&allocator, regex->ranges, regex->range_count, sizeof(tb_unicode_range));
    tb_regex_free_array(&allocator, regex->looks, regex->look_count, sizeof(tb_regex_look));
    tb_regex_free_array(&allocator, regex->prefix, regex->prefix_length, 1);
    tb_allocator_free(&allocator, regex->names, regex->group_count * sizeof(tb_regex_name_span),
                      TB_ALIGN_OF(tb_regex_name_span));
    tb_allocator_free(&allocator, regex, sizeof(tb_regex), TB_ALIGN_OF(tb_regex));
}

/* A new pattern with its own copy of the text and its groups' names. */
static tb_regex *tb_regex_new(const tb_allocator *allocator, tb_text pattern,
                              const tb_regex_parsed *parsed)
{
    tb_regex *const regex =
        (tb_regex *)tb_allocator_calloc(allocator, 1, sizeof(tb_regex), TB_ALIGN_OF(tb_regex));

    regex->allocator = *allocator;
    regex->pattern_length = pattern.length;
    regex->pattern = (char *)tb_allocator_alloc(allocator, pattern.length + 1, 1);
    if (pattern.length > 0)
    {
        memcpy(regex->pattern, pattern.bytes, pattern.length);
    }
    regex->pattern[pattern.length] = '\0';
    regex->group_count = parsed->group_count;
    regex->names = (tb_regex_name_span *)tb_allocator_calloc(
        allocator, regex->group_count, sizeof(tb_regex_name_span), TB_ALIGN_OF(tb_regex_name_span));
    if (parsed->names.length > 0)
    {
        memcpy(regex->names + 1, parsed->names.data,
               parsed->names.length * sizeof(tb_regex_name_span));
    }
    return regex;
}

tb_regex_result tb_regex_compile(const tb_allocator *allocator, tb_text pattern,
                                 const tb_regex_options *options, tb_regex **regex,
                                 tb_regex_error *error)
{
    tb_regex_parsed parsed = TB_ZERO;
    tb_regex *compiled = NULL;
    uint32_t flags = 0;
    size_t limit = TB_REGEX_PROGRAM_LIMIT_DEFAULT;
    tb_regex_result result = TB_REGEX_OK;

    TB_ASSERT_MSG(regex != NULL, "compiling needs somewhere to put the pattern");
    TB_ASSERT_MSG(pattern.bytes != NULL || pattern.length == 0,
                  "a text with a length must have bytes");
    *regex = NULL;
    if (options != NULL)
    {
        flags = options->flags;
        if (options->program_limit != 0)
        {
            limit = options->program_limit;
        }
    }
    if ((flags & ~TB_REGEX_KNOWN_FLAGS) != 0)
    {
        return tb_regex_fail(error, TB_REGEX_INVALID_OPTIONS, 0, 0,
                             "unknown flags 0x%X: the flags are tb_regex_flag's",
                             (unsigned)(flags & ~TB_REGEX_KNOWN_FLAGS));
    }
    if (limit > TB_REGEX_PROGRAM_LIMIT_MAXIMUM)
    {
        return tb_regex_fail(error, TB_REGEX_INVALID_OPTIONS, 0, 0,
                             "a program limit of %zu is above the maximum, %zu", limit,
                             (size_t)TB_REGEX_PROGRAM_LIMIT_MAXIMUM);
    }
    const tb_allocator resolved = tb_allocator_resolve(allocator);
    result = tb_regex_parse(&resolved, pattern, flags, &parsed, error);
    if (result != TB_REGEX_OK)
    {
        goto cleanup;
    }
    compiled = tb_regex_new(&resolved, pattern, &parsed);
    result = tb_regex_compile_program(&parsed, limit, compiled, error);
    if (result != TB_REGEX_OK)
    {
        tb_regex_destroy(compiled);
        goto cleanup;
    }
    *regex = compiled;

cleanup:
    tb_regex_parsed_release(&resolved, &parsed);
    return result;
}

size_t tb_regex_group_count(const tb_regex *regex)
{
    TB_ASSERT(regex != NULL);
    return regex->group_count;
}

size_t tb_regex_group_index(const tb_regex *regex, tb_text name)
{
    TB_ASSERT(regex != NULL);
    for (size_t group = 1; group < regex->group_count; group++)
    {
        const tb_regex_name_span span = regex->names[group];
        const bool same = span.length > 0 && span.length == name.length &&
                          memcmp(regex->pattern + span.offset, name.bytes, name.length) == 0;

        if (same)
        {
            return group;
        }
    }
    return TB_REGEX_NO_GROUP;
}

tb_text tb_regex_group_name(const tb_regex *regex, size_t group)
{
    TB_ASSERT(regex != NULL);
    TB_ASSERT_MSG(group < regex->group_count, "the group is one of the pattern's");
    const tb_regex_name_span span = regex->names[group];
    if (span.length == 0)
    {
        return tb_text_make(regex->pattern, 0);
    }
    return tb_text_make(regex->pattern + span.offset, span.length);
}

tb_text tb_regex_pattern(const tb_regex *regex)
{
    TB_ASSERT(regex != NULL);
    return tb_text_make(regex->pattern, regex->pattern_length);
}

const char *tb_regex_result_name(tb_regex_result result)
{
    switch (result)
    {
    case TB_REGEX_OK:
        return "TB_REGEX_OK";
    case TB_REGEX_SYNTAX:
        return "TB_REGEX_SYNTAX";
    case TB_REGEX_UNSUPPORTED:
        return "TB_REGEX_UNSUPPORTED";
    case TB_REGEX_UNBOUNDED:
        return "TB_REGEX_UNBOUNDED";
    case TB_REGEX_UNKNOWN_PROPERTY:
        return "TB_REGEX_UNKNOWN_PROPERTY";
    case TB_REGEX_DUPLICATE_NAME:
        return "TB_REGEX_DUPLICATE_NAME";
    case TB_REGEX_UNKNOWN_GROUP:
        return "TB_REGEX_UNKNOWN_GROUP";
    case TB_REGEX_TOO_LARGE:
        return "TB_REGEX_TOO_LARGE";
    case TB_REGEX_INVALID_UTF8:
        return "TB_REGEX_INVALID_UTF8";
    case TB_REGEX_INVALID_OPTIONS:
        return "TB_REGEX_INVALID_OPTIONS";
    }
    return "TB_REGEX_UNKNOWN_RESULT";
}

/* ---------------------------------------------------------------------------
 * Spans.
 * ------------------------------------------------------------------------- */

bool tb_regex_span_found(tb_regex_span span)
{
    return span.begin != TB_REGEX_NO_MATCH && span.end != TB_REGEX_NO_MATCH;
}

tb_text tb_regex_span_text(tb_text input, tb_regex_span span)
{
    if (!tb_regex_span_found(span))
    {
        return tb_text_make(NULL, 0);
    }
    TB_ASSERT_MSG(span.begin <= span.end && span.end <= input.length,
                  "the span is of a match in this text");
    return tb_text_sub(input, span.begin, span.end);
}

/* ---------------------------------------------------------------------------
 * Every match.
 * ------------------------------------------------------------------------- */

tb_regex_iterator tb_regex_iterate(tb_regex_matcher *matcher, tb_text input)
{
    tb_regex_iterator iterator = {0};

    TB_ASSERT_MSG(matcher != NULL, "an iteration needs a matcher");
    iterator.matcher = matcher;
    iterator.input = input;
    iterator.previous_end = TB_REGEX_NO_MATCH;
    return iterator;
}

/* The offset after the character at `position`, before the end. */
static size_t tb_regex_after_character(tb_text input, size_t position)
{
    size_t width = 0;

    (void)tb_regex_decode((const unsigned char *)input.bytes, input.length, position, &width);
    return position + width;
}

bool tb_regex_next(tb_regex_iterator *iterator, tb_regex_span *groups, size_t group_count)
{
    tb_regex_span whole[1] = {{0, 0}};

    TB_ASSERT(iterator != NULL);
    TB_ASSERT_MSG(groups != NULL || group_count == 0, "groups are required when counted");
    /* The iteration needs the whole match, even from a caller who does not. */
    tb_regex_span *const spans = group_count > 0 ? groups : whole;
    const size_t count = group_count > 0 ? group_count : 1;

    while (!iterator->finished)
    {
        if (!tb_regex_find(iterator->matcher, iterator->input, iterator->position, spans, count))
        {
            iterator->finished = true;
            return false;
        }
        const tb_regex_span match = spans[0];
        const bool empty = match.begin == match.end;
        if (empty && match.begin == iterator->previous_end)
        {
            /* An empty match where the last one ended is passed over. */
            if (match.begin >= iterator->input.length)
            {
                iterator->finished = true;
                return false;
            }
            iterator->position = tb_regex_after_character(iterator->input, match.begin);
            continue;
        }
        iterator->previous_end = match.end;
        iterator->position = match.end;
        if (empty)
        {
            if (match.end >= iterator->input.length)
            {
                iterator->finished = true;
            }
            else
            {
                iterator->position = tb_regex_after_character(iterator->input, match.end);
            }
        }
        return true;
    }
    return false;
}

/* ---------------------------------------------------------------------------
 * Replacing.
 * ------------------------------------------------------------------------- */

/* A part of a replacement: text to copy, or a group to put in. */
typedef struct tb_regex_piece
{
    tb_text text;
    size_t group; /* TB_REGEX_NO_GROUP for text. */
} tb_regex_piece;

/* The part of a replacement at `*position`, which moves past it. */
static tb_regex_result tb_regex_next_piece(const tb_regex *regex, tb_text replacement,
                                           size_t *position, tb_regex_piece *piece,
                                           tb_regex_error *error)
{
    const size_t start = *position;
    const char *const bytes = replacement.bytes;
    const size_t length = replacement.length;

    piece->group = TB_REGEX_NO_GROUP;
    if (bytes[start] != '$')
    {
        size_t end = start;

        while (end < length && bytes[end] != '$')
        {
            end++;
        }
        piece->text = tb_text_sub(replacement, start, end);
        *position = end;
        return TB_REGEX_OK;
    }
    const char next = start + 1 < length ? bytes[start + 1] : '\0';
    if (next == '$')
    {
        piece->text = tb_text_sub(replacement, start, start + 1);
        *position = start + 2;
        return TB_REGEX_OK;
    }
    if (next >= '0' && next <= '9')
    {
        piece->group = (size_t)(next - '0');
        *position = start + 2;
    }
    else if (next == '{')
    {
        size_t end = start + 2;

        while (end < length && bytes[end] != '}')
        {
            end++;
        }
        if (end == length || end == start + 2)
        {
            return tb_regex_fail(error, TB_REGEX_SYNTAX, start, end - start,
                                 "'${' begins a group's number or name, and ends with '}': "
                                 "${12}, ${name}");
        }
        const tb_text inside = tb_text_sub(replacement, start + 2, end);
        *position = end + 1;
        size_t number = 0;
        bool digits = true;
        for (size_t index = 0; index < inside.length; index++)
        {
            const char byte = inside.bytes[index];

            if (byte < '0' || byte > '9' || number > TB_REGEX_GROUP_LIMIT)
            {
                digits = false;
                break;
            }
            number = number * 10 + (size_t)(byte - '0');
        }
        piece->group = digits ? number : tb_regex_group_index(regex, inside);
        if (piece->group == TB_REGEX_NO_GROUP)
        {
            return tb_regex_fail(error, TB_REGEX_UNKNOWN_GROUP, start, *position - start,
                                 "the pattern has no group named '%.*s'", (int)inside.length,
                                 inside.bytes);
        }
    }
    else
    {
        return tb_regex_fail(error, TB_REGEX_SYNTAX, start, 1,
                             "a '$' begins a group: $1, ${12} or ${name}; write $$ for '$'");
    }
    if (piece->group >= regex->group_count)
    {
        return tb_regex_fail(error, TB_REGEX_UNKNOWN_GROUP, start, *position - start,
                             "the pattern has no group %zu: it has %zu", piece->group,
                             regex->group_count - 1);
    }
    return TB_REGEX_OK;
}

/* Spans for every group, on the stack for a pattern of few. */
#define TB_REGEX_LOCAL_GROUPS 16

tb_regex_result tb_regex_replace(tb_text_builder *output, tb_regex_matcher *matcher, tb_text input,
                                 tb_text replacement, size_t limit, size_t *count,
                                 tb_regex_error *error)
{
    tb_regex_span local[TB_REGEX_LOCAL_GROUPS] = {{0, 0}};
    tb_regex_span *groups = local;
    size_t replaced = 0;
    size_t copied = 0;
    size_t position = 0;
    size_t invalid = 0;
    tb_regex_piece piece = TB_ZERO;
    tb_regex_result result = TB_REGEX_OK;

    TB_ASSERT_MSG(output != NULL && matcher != NULL, "replacing needs a builder and a matcher");
    TB_ASSERT_MSG(replacement.bytes != NULL || replacement.length == 0,
                  "a text with a length must have bytes");
    const tb_regex *const regex = tb_regex_matcher_regex(matcher);
    if (!tb_utf8_validate(replacement.bytes, replacement.length, &invalid))
    {
        return tb_regex_fail(error, TB_REGEX_INVALID_UTF8, invalid, 1,
                             "the replacement is not UTF-8 at byte %zu", invalid);
    }
    /* The whole replacement is checked before anything is appended. */
    while (position < replacement.length)
    {
        result = tb_regex_next_piece(regex, replacement, &position, &piece, error);
        if (result != TB_REGEX_OK)
        {
            return result;
        }
    }
    const size_t group_count = regex->group_count;
    if (group_count > TB_REGEX_LOCAL_GROUPS)
    {
        groups = (tb_regex_span *)tb_allocator_alloc(NULL, group_count * sizeof(tb_regex_span),
                                                     TB_ALIGN_OF(tb_regex_span));
    }
    tb_regex_iterator iterator = tb_regex_iterate(matcher, input);
    while (replaced < limit && tb_regex_next(&iterator, groups, group_count))
    {
        tb_text_builder_append(output, tb_text_sub(input, copied, groups[0].begin));
        position = 0;
        while (position < replacement.length)
        {
            (void)tb_regex_next_piece(regex, replacement, &position, &piece, NULL);
            if (piece.group == TB_REGEX_NO_GROUP)
            {
                tb_text_builder_append(output, piece.text);
            }
            else
            {
                tb_text_builder_append(output, tb_regex_span_text(input, groups[piece.group]));
            }
        }
        copied = groups[0].end;
        replaced++;
    }
    tb_text_builder_append(output, tb_text_sub(input, copied, input.length));
    if (groups != local)
    {
        tb_allocator_free(NULL, groups, group_count * sizeof(tb_regex_span),
                          TB_ALIGN_OF(tb_regex_span));
    }
    if (count != NULL)
    {
        *count = replaced;
    }
    return TB_REGEX_OK;
}

bool tb_regex_search(const tb_regex *regex, tb_text input, tb_regex_span *groups,
                     size_t group_count)
{
    TB_ASSERT_MSG(regex != NULL, "a search needs a compiled pattern");
    tb_regex_matcher *const matcher = tb_regex_matcher_create(NULL, regex);
    const bool found = tb_regex_find(matcher, input, 0, groups, group_count);

    tb_regex_matcher_destroy(matcher);
    return found;
}
