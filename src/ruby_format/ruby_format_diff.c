/* A unified diff of two texts (badger/ruby_format.h, tb_ruby_format_diff()):
 * the lines that differ, found by Myers' algorithm, in hunks with three
 * lines of context, as diff -u and gofmt -d print them. */
#include "badger/ruby_format.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Lines of context around each change. */
#define TB_RF_DIFF_CONTEXT 3
/* The most differences Myers' search keeps a trace of; past it, the lines
 * between the common start and end are written as one change, which is a
 * correct diff, if not the shortest. The trace grows as its square. */
#define TB_RF_DIFF_MAX_EDITS 1024

typedef struct tb_rf_line_span
{
    size_t begin;
    size_t length;   /* without its newline */
    bool terminated; /* it ends in a newline */
} tb_rf_line_span;

typedef enum tb_rf_diff_kind
{
    TB_RF_DIFF_SAME,
    TB_RF_DIFF_REMOVED,
    TB_RF_DIFF_ADDED,
} tb_rf_diff_kind;

/* One line of the diff: its kind, and its index in the text it is from. */
typedef struct tb_rf_diff_line
{
    tb_rf_diff_kind kind;
    size_t line;
} tb_rf_diff_line;

typedef struct tb_rf_texts
{
    const char *before;
    const char *after;
    const tb_rf_line_span *old_lines;
    const tb_rf_line_span *new_lines;
    size_t old_count;
    size_t new_count;
} tb_rf_texts;

static tb_array *tb_rf_split_lines(const char *text, size_t length)
{
    tb_array *lines = TB_ARRAY_CREATE(NULL, tb_rf_line_span);
    size_t begin = 0;
    for (size_t at = 0; at < length; at++)
    {
        if (text[at] == '\n')
        {
            tb_rf_line_span line = {begin, at - begin, true};
            tb_array_push(lines, &line);
            begin = at + 1;
        }
    }
    if (begin < length)
    {
        tb_rf_line_span line = {begin, length - begin, false};
        tb_array_push(lines, &line);
    }
    return lines;
}

static bool tb_rf_lines_equal(const tb_rf_texts *texts, size_t old_line, size_t new_line)
{
    const tb_rf_line_span *first = &texts->old_lines[old_line];
    const tb_rf_line_span *second = &texts->new_lines[new_line];
    return first->length == second->length && first->terminated == second->terminated &&
           memcmp(texts->before + first->begin, texts->after + second->begin, first->length) == 0;
}

static void tb_rf_push_diff_line(tb_array *script, tb_rf_diff_kind kind, size_t line)
{
    tb_rf_diff_line entry = {kind, line};
    tb_array_push(script, &entry);
}

/* The edit script that turns old lines [0, n) into new lines [0, m), from
 * Myers' greedy search: script (tb_rf_diff_line) in order. Returns false,
 * leaving script empty, when it needs more than TB_RF_DIFF_MAX_EDITS. */
static bool tb_rf_myers(const tb_rf_texts *texts, size_t old_begin, size_t n, size_t new_begin,
                        size_t m, tb_array *script)
{
    size_t limit = n + m;
    if (limit > TB_RF_DIFF_MAX_EDITS)
    {
        limit = TB_RF_DIFF_MAX_EDITS;
    }
    /* v[offset + k]: the furthest x on diagonal k; a slot more on each side
     * for the diagonals a step reads beside the ones it reaches. */
    size_t width = 2 * limit + 3;
    ptrdiff_t *v = (ptrdiff_t *)tb_calloc(width, sizeof(ptrdiff_t));
    tb_array *trace = TB_ARRAY_CREATE(NULL, ptrdiff_t);
    ptrdiff_t offset = (ptrdiff_t)limit + 1;
    ptrdiff_t old_size = (ptrdiff_t)n;
    ptrdiff_t new_size = (ptrdiff_t)m;
    bool found = false;
    size_t edits = 0;
    for (size_t d = 0; d <= limit && !found; d++)
    {
        ptrdiff_t depth = (ptrdiff_t)d;
        for (ptrdiff_t k = -depth; k <= depth; k += 2)
        {
            ptrdiff_t x = 0;
            bool down = k == -depth || (k != depth && v[offset + k - 1] < v[offset + k + 1]);
            x = down ? v[offset + k + 1] : v[offset + k - 1] + 1;
            ptrdiff_t y = x - k;
            while (x < old_size && y < new_size &&
                   tb_rf_lines_equal(texts, old_begin + (size_t)x, new_begin + (size_t)y))
            {
                x++;
                y++;
            }
            v[offset + k] = x;
            if (x >= old_size && y >= new_size)
            {
                found = true;
                edits = d;
                break;
            }
        }
        tb_array_append(trace, v, width);
    }
    tb_free(v);
    if (!found)
    {
        tb_array_destroy(trace);
        return false;
    }
    /* Walks the trace back from the end, writing the script in reverse. */
    tb_array *reversed = TB_ARRAY_CREATE(NULL, tb_rf_diff_line);
    ptrdiff_t x = old_size;
    ptrdiff_t y = new_size;
    for (size_t d = edits; d > 0; d--)
    {
        const ptrdiff_t *previous = TB_ARRAY_AT(trace, ptrdiff_t, (d - 1) * width);
        ptrdiff_t depth = (ptrdiff_t)d;
        ptrdiff_t k = x - y;
        bool down =
            k == -depth || (k != depth && previous[offset + k - 1] < previous[offset + k + 1]);
        ptrdiff_t previous_k = down ? k + 1 : k - 1;
        ptrdiff_t previous_x = previous[offset + previous_k];
        ptrdiff_t previous_y = previous_x - previous_k;
        while (x > previous_x && y > previous_y)
        {
            x--;
            y--;
            tb_rf_push_diff_line(reversed, TB_RF_DIFF_SAME, old_begin + (size_t)x);
        }
        if (down)
        {
            y--;
            tb_rf_push_diff_line(reversed, TB_RF_DIFF_ADDED, new_begin + (size_t)y);
        }
        else
        {
            x--;
            tb_rf_push_diff_line(reversed, TB_RF_DIFF_REMOVED, old_begin + (size_t)x);
        }
    }
    while (x > 0 && y > 0)
    {
        x--;
        y--;
        tb_rf_push_diff_line(reversed, TB_RF_DIFF_SAME, old_begin + (size_t)x);
    }
    size_t count = tb_array_length(reversed);
    for (size_t index = count; index > 0; index--)
    {
        tb_array_push(script, TB_ARRAY_AT(reversed, tb_rf_diff_line, index - 1));
    }
    tb_array_destroy(reversed);
    tb_array_destroy(trace);
    return true;
}

/* The script of the whole texts: their common start and end are the same
 * lines, and between them Myers' script, or, past its limit, one change. */
static void tb_rf_edit_script(const tb_rf_texts *texts, tb_array *script)
{
    size_t prefix = 0;
    while (prefix < texts->old_count && prefix < texts->new_count &&
           tb_rf_lines_equal(texts, prefix, prefix))
    {
        prefix++;
    }
    size_t suffix = 0;
    while (suffix < texts->old_count - prefix && suffix < texts->new_count - prefix &&
           tb_rf_lines_equal(texts, texts->old_count - 1 - suffix, texts->new_count - 1 - suffix))
    {
        suffix++;
    }
    for (size_t line = 0; line < prefix; line++)
    {
        tb_rf_push_diff_line(script, TB_RF_DIFF_SAME, line);
    }
    size_t old_middle = texts->old_count - prefix - suffix;
    size_t new_middle = texts->new_count - prefix - suffix;
    if (!tb_rf_myers(texts, prefix, old_middle, prefix, new_middle, script))
    {
        for (size_t line = 0; line < old_middle; line++)
        {
            tb_rf_push_diff_line(script, TB_RF_DIFF_REMOVED, prefix + line);
        }
        for (size_t line = 0; line < new_middle; line++)
        {
            tb_rf_push_diff_line(script, TB_RF_DIFF_ADDED, prefix + line);
        }
    }
    for (size_t line = 0; line < suffix; line++)
    {
        tb_rf_push_diff_line(script, TB_RF_DIFF_SAME, texts->old_count - suffix + line);
    }
}

static void tb_rf_put_text(tb_array *out, const char *text)
{
    tb_array_append(out, text, tb_str_length(text));
}

static void tb_rf_put_diff_line(tb_array *out, const tb_rf_texts *texts,
                                const tb_rf_diff_line *line)
{
    static const char markers[] = {' ', '-', '+'};
    bool from_new = line->kind == TB_RF_DIFF_ADDED;
    const tb_rf_line_span *span =
        from_new ? &texts->new_lines[line->line] : &texts->old_lines[line->line];
    const char *text = from_new ? texts->after : texts->before;
    tb_array_push(out, &markers[line->kind]);
    if (span->length > 0)
    {
        tb_array_append(out, text + span->begin, span->length);
    }
    tb_rf_put_text(out, "\n");
    if (!span->terminated)
    {
        tb_rf_put_text(out, "\\ No newline at end of file\n");
    }
}

/* A hunk's range: its first line from 1, and its count; an empty range
 * names the line before it, as diff -u does. */
static void tb_rf_put_range(tb_array *out, size_t first, size_t count)
{
    char range[64] = {0};
    size_t start = count == 0 ? first : first + 1;
    if (count == 1)
    {
        tb_fmt_buffer(range, sizeof(range), "%zu", start);
    }
    else
    {
        tb_fmt_buffer(range, sizeof(range), "%zu,%zu", start, count);
    }
    tb_rf_put_text(out, range);
}

/* Writes the hunk of script entries [first, end). */
static void tb_rf_put_hunk(tb_array *out, const tb_rf_texts *texts, const tb_rf_diff_line *script,
                           size_t first, size_t end)
{
    size_t old_first = SIZE_MAX;
    size_t new_first = SIZE_MAX;
    size_t old_count = 0;
    size_t new_count = 0;
    /* Where each side stands at the hunk's start, for an empty side. */
    size_t old_at = 0;
    size_t new_at = 0;
    for (size_t index = 0; index < first; index++)
    {
        old_at += script[index].kind != TB_RF_DIFF_ADDED ? 1u : 0u;
        new_at += script[index].kind != TB_RF_DIFF_REMOVED ? 1u : 0u;
    }
    for (size_t index = first; index < end; index++)
    {
        if (script[index].kind != TB_RF_DIFF_ADDED)
        {
            old_first = old_first == SIZE_MAX ? old_at + old_count : old_first;
            old_count++;
        }
        if (script[index].kind != TB_RF_DIFF_REMOVED)
        {
            new_first = new_first == SIZE_MAX ? new_at + new_count : new_first;
            new_count++;
        }
    }
    tb_rf_put_text(out, "@@ -");
    tb_rf_put_range(out, old_first == SIZE_MAX ? old_at : old_first, old_count);
    tb_rf_put_text(out, " +");
    tb_rf_put_range(out, new_first == SIZE_MAX ? new_at : new_first, new_count);
    tb_rf_put_text(out, " @@\n");
    for (size_t index = first; index < end; index++)
    {
        tb_rf_put_diff_line(out, texts, &script[index]);
    }
}

char *tb_ruby_format_diff(const char *path, const char *before, size_t before_length,
                          const char *after, size_t after_length, size_t *length)
{
    TB_ASSERT(path != NULL);
    TB_ASSERT(before != NULL || before_length == 0);
    TB_ASSERT(after != NULL || after_length == 0);
    TB_ASSERT(length != NULL);
    tb_array *out = TB_ARRAY_CREATE(NULL, char);
    tb_array *old_lines = tb_rf_split_lines(before, before_length);
    tb_array *new_lines = tb_rf_split_lines(after, after_length);
    tb_array *script = TB_ARRAY_CREATE(NULL, tb_rf_diff_line);
    tb_rf_texts texts = {0};
    texts.before = before;
    texts.after = after;
    texts.old_lines = TB_ARRAY_DATA(old_lines, tb_rf_line_span);
    texts.new_lines = TB_ARRAY_DATA(new_lines, tb_rf_line_span);
    texts.old_count = tb_array_length(old_lines);
    texts.new_count = tb_array_length(new_lines);
    tb_rf_edit_script(&texts, script);
    const tb_rf_diff_line *lines = TB_ARRAY_DATA(script, tb_rf_diff_line);
    size_t count = tb_array_length(script);
    bool headed = false;
    size_t index = 0;
    while (index < count)
    {
        if (lines[index].kind == TB_RF_DIFF_SAME)
        {
            index++;
            continue;
        }
        /* A hunk: its changes, with the context around them, joined to the
         * next change when their contexts meet. */
        size_t first = index > TB_RF_DIFF_CONTEXT ? index - TB_RF_DIFF_CONTEXT : 0;
        size_t end = index;
        while (end < count)
        {
            if (lines[end].kind != TB_RF_DIFF_SAME)
            {
                end++;
                continue;
            }
            size_t same = end;
            while (same < count && lines[same].kind == TB_RF_DIFF_SAME)
            {
                same++;
            }
            if (same < count && same - end <= 2 * TB_RF_DIFF_CONTEXT)
            {
                end = same;
                continue;
            }
            end = end + TB_RF_DIFF_CONTEXT < same ? end + TB_RF_DIFF_CONTEXT : same;
            break;
        }
        if (!headed)
        {
            char *header = tb_fmt_string(NULL, "--- a/%s\n+++ b/%s\n", path, path);
            tb_rf_put_text(out, header);
            tb_str_free(NULL, header);
            headed = true;
        }
        tb_rf_put_hunk(out, &texts, lines, first, end);
        index = end;
    }
    *length = tb_array_length(out);
    char *text = (char *)tb_malloc(*length + 1);
    if (*length > 0)
    {
        memcpy(text, tb_array_data(out), *length);
    }
    text[*length] = '\0';
    tb_array_destroy(script);
    tb_array_destroy(new_lines);
    tb_array_destroy(old_lines);
    tb_array_destroy(out);
    return text;
}
