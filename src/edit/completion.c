/* The completion of badger/completion.h: candidates' bytes in one pool, as
 * offsets until the sources are done; then views of them, matched against
 * the word and sorted by rank, in O(n log n) for n candidates. */
#include "badger/completion.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/cells.h"
#include "badger/sort.h"
#include "badger/str.h"
#include "badger/text_builder.h"
#include "badger/utf8.h"

#include "../core/unicode_data.h"

#include <stdint.h>
#include <string.h>

/* The cells between columns of a list. */
#define TB_COMPLETION_COLUMN_GAP 2u

/* What a subsequence's characters earn: together, at a word's start, and
 * for each character skipped. */
#define TB_COMPLETION_TOGETHER_SCORE 2
#define TB_COMPLETION_WORD_START_SCORE 3

typedef struct tb_completion_range
{
    size_t offset;
    size_t length;
} tb_completion_range;

/* A candidate as a source added it: ranges of the pool. */
typedef struct tb_completion_stored
{
    tb_completion_range text;
    tb_completion_range display;
    tb_completion_range description;
    tb_completion_range tag;
    bool duplicate;
} tb_completion_stored;

/* A matching candidate, with what it is ranked by. */
typedef struct tb_completion_ranked
{
    size_t index;
    tb_text text;
    tb_completion_kind kind;
    int64_t score;
} tb_completion_ranked;

typedef struct tb_completion_entry
{
    tb_completion_source source; /* Its name and description are the entry's copies. */
    char *name;
    char *description;
} tb_completion_entry;

struct tb_completion
{
    tb_allocator allocator;
    tb_completion_matching matching;
    tb_completion_word_function *word_function;
    void *word_user;
    bool keep_order;

    tb_array *sources; /* tb_completion_entry */

    bool active;
    bool collecting;
    tb_text collected_text; /* The text a source is asked of, during begin. */
    size_t start;
    size_t end;
    tb_text_builder before; /* The text before the word, to know it again. */
    tb_text_builder word;
    tb_text_builder pool;
    tb_array *stored; /* tb_completion_stored */
    tb_array *views;  /* tb_completion_candidate, of the stored, once the sources are done */
    tb_array *ranked; /* tb_completion_ranked */
    size_t selected;
};

/* ---------------------------------------------------------------------------
 * Words.
 * ------------------------------------------------------------------------- */

static void tb_completion_require_cursor(tb_text text, size_t cursor)
{
    TB_ASSERT_MSG(cursor <= text.length && (cursor == text.length ||
                                            ((unsigned char)text.bytes[cursor] & 0xC0u) != 0x80u),
                  "a completion's cursor is at a code point's boundary of its text");
    (void)text;
    (void)cursor;
}

size_t tb_completion_word_spaced(tb_text text, size_t cursor, void *user)
{
    (void)user;
    tb_completion_require_cursor(text, cursor);
    size_t start = cursor;
    while (start > 0)
    {
        const char byte = text.bytes[start - 1u];
        if (byte == ' ' || byte == '\t' || byte == '\n')
        {
            break;
        }
        start--;
    }
    return start;
}

size_t tb_completion_word_identifier(tb_text text, size_t cursor, void *user)
{
    (void)user;
    tb_completion_require_cursor(text, cursor);
    size_t start = cursor;
    while (start > 0)
    {
        uint32_t scalar = 0;
        size_t previous = 0;
        if (!tb_utf8_previous(text.bytes, text.length, start, &scalar, &previous) ||
            !tb_unicode_is_word(scalar))
        {
            break;
        }
        start = previous;
    }
    return start;
}

/* ---------------------------------------------------------------------------
 * Making and destroying.
 * ------------------------------------------------------------------------- */

void tb_completion_create(const tb_completion_options *options, tb_completion **completion)
{
    const tb_completion_options defaults = {0};
    const tb_completion_options *chosen = options != NULL ? options : &defaults;
    const tb_allocator allocator = tb_allocator_resolve(chosen->allocator);

    TB_ASSERT(completion != NULL);
    tb_completion *made = TB_ALLOCATOR_NEW(&allocator, tb_completion);
    made->allocator = allocator;
    made->matching = chosen->matching;
    made->word_function = chosen->word != NULL ? chosen->word : tb_completion_word_spaced;
    made->word_user = chosen->word_user;
    made->keep_order = chosen->keep_order;
    made->sources = TB_ARRAY_CREATE(&made->allocator, tb_completion_entry);
    tb_text_builder_init(&made->before, &made->allocator);
    tb_text_builder_init(&made->word, &made->allocator);
    tb_text_builder_init(&made->pool, &made->allocator);
    made->stored = TB_ARRAY_CREATE(&made->allocator, tb_completion_stored);
    made->views = TB_ARRAY_CREATE(&made->allocator, tb_completion_candidate);
    made->ranked = TB_ARRAY_CREATE(&made->allocator, tb_completion_ranked);
    made->selected = TB_COMPLETION_NONE;
    *completion = made;
}

static void tb_completion_free_entry(tb_completion *completion, tb_completion_entry *entry)
{
    tb_str_free(&completion->allocator, entry->name);
    tb_str_free(&completion->allocator, entry->description);
}

void tb_completion_destroy(tb_completion *completion)
{
    if (completion == NULL)
    {
        return;
    }
    for (size_t index = 0; index < tb_array_length(completion->sources); index++)
    {
        tb_completion_free_entry(completion,
                                 TB_ARRAY_AT(completion->sources, tb_completion_entry, index));
    }
    tb_array_destroy(completion->sources);
    tb_text_builder_release(&completion->before);
    tb_text_builder_release(&completion->word);
    tb_text_builder_release(&completion->pool);
    tb_array_destroy(completion->stored);
    tb_array_destroy(completion->views);
    tb_array_destroy(completion->ranked);
    const tb_allocator allocator = completion->allocator;
    TB_ALLOCATOR_DELETE(&allocator, tb_completion, completion);
}

/* ---------------------------------------------------------------------------
 * Sources.
 * ------------------------------------------------------------------------- */

static bool tb_completion_name_is_valid(const char *name)
{
    if (name == NULL || name[0] == '\0')
    {
        return false;
    }
    for (const char *byte = name; *byte != '\0'; byte++)
    {
        const bool valid =
            (*byte >= 'a' && *byte <= 'z') || (*byte >= '0' && *byte <= '9') || *byte == '-';
        if (!valid)
        {
            return false;
        }
    }
    return true;
}

static size_t tb_completion_source_named(const tb_completion *completion, const char *name)
{
    for (size_t index = 0; index < tb_array_length(completion->sources); index++)
    {
        if (tb_str_equal(TB_ARRAY_AT(completion->sources, tb_completion_entry, index)->name, name))
        {
            return index;
        }
    }
    return TB_COMPLETION_NONE;
}

tb_completion_result tb_completion_add_source(tb_completion *completion,
                                              const tb_completion_source *source)
{
    TB_ASSERT(completion != NULL && source != NULL);
    TB_ASSERT_MSG(source->function != NULL, "a completion's source has a function");
    TB_ASSERT_MSG(!completion->collecting, "sources are not changed while they are asked");
    if (!tb_completion_name_is_valid(source->name))
    {
        return TB_COMPLETION_INVALID_NAME;
    }
    tb_completion_entry entry = TB_ZERO;
    entry.name = tb_str_dup(&completion->allocator, source->name);
    entry.description =
        tb_str_dup(&completion->allocator, source->description != NULL ? source->description : "");
    entry.source.name = entry.name;
    entry.source.description = entry.description;
    entry.source.function = source->function;
    entry.source.user = source->user;
    const size_t existing = tb_completion_source_named(completion, source->name);
    if (existing != TB_COMPLETION_NONE)
    {
        tb_completion_entry *old = TB_ARRAY_AT(completion->sources, tb_completion_entry, existing);
        tb_completion_free_entry(completion, old);
        *old = entry;
        return TB_COMPLETION_OK;
    }
    TB_ARRAY_PUSH(completion->sources, tb_completion_entry, entry);
    return TB_COMPLETION_OK;
}

bool tb_completion_remove_source(tb_completion *completion, const char *name)
{
    TB_ASSERT(completion != NULL && name != NULL);
    TB_ASSERT_MSG(!completion->collecting, "sources are not changed while they are asked");
    const size_t index = tb_completion_source_named(completion, name);
    if (index == TB_COMPLETION_NONE)
    {
        return false;
    }
    tb_completion_free_entry(completion,
                             TB_ARRAY_AT(completion->sources, tb_completion_entry, index));
    tb_array_remove(completion->sources, index, NULL);
    return true;
}

size_t tb_completion_source_count(const tb_completion *completion)
{
    TB_ASSERT(completion != NULL);
    return tb_array_length(completion->sources);
}

const tb_completion_source *tb_completion_source_at(const tb_completion *completion, size_t index)
{
    TB_ASSERT(completion != NULL && index < tb_array_length(completion->sources));
    return &TB_ARRAY_AT(completion->sources, tb_completion_entry, index)->source;
}

/* ---------------------------------------------------------------------------
 * Candidates.
 * ------------------------------------------------------------------------- */

static bool tb_completion_is_utf8(tb_text text)
{
    size_t error = 0;
    return text.length == 0 || tb_utf8_validate(text.bytes, text.length, &error);
}

static tb_completion_range tb_completion_keep(tb_completion *completion, tb_text text)
{
    tb_completion_range range = {0};
    range.offset = tb_text_builder_text(&completion->pool).length;
    range.length = text.length;
    tb_text_builder_append(&completion->pool, text);
    return range;
}

bool tb_completion_add(tb_completion *completion, const tb_completion_candidate *candidate)
{
    TB_ASSERT(completion != NULL && candidate != NULL);
    TB_ASSERT_MSG(completion->collecting, "a candidate is added by a source, while it is asked");
    if (candidate->text.length == 0 || !tb_completion_is_utf8(candidate->text) ||
        !tb_completion_is_utf8(candidate->display) ||
        !tb_completion_is_utf8(candidate->description) || !tb_completion_is_utf8(candidate->tag))
    {
        return false;
    }
    tb_completion_stored stored = TB_ZERO;
    stored.text = tb_completion_keep(completion, candidate->text);
    stored.display = tb_completion_keep(
        completion, candidate->display.length > 0 ? candidate->display : candidate->text);
    stored.description = tb_completion_keep(completion, candidate->description);
    stored.tag = tb_completion_keep(completion, candidate->tag);
    TB_ARRAY_PUSH(completion->stored, tb_completion_stored, stored);
    return true;
}

void tb_completion_set_start(tb_completion *completion, size_t start)
{
    TB_ASSERT(completion != NULL);
    TB_ASSERT_MSG(completion->collecting, "a source sets the start while it is asked");
    TB_ASSERT_MSG(start <= completion->start, "a source widens what is replaced, never narrows it");
    tb_completion_require_cursor(completion->collected_text, start);
    completion->start = start;
}

static tb_text tb_completion_view(const tb_completion *completion, tb_completion_range range)
{
    const tb_text pool = tb_text_builder_text(&completion->pool);
    return tb_text_make(pool.bytes + range.offset, range.length);
}

/* Order by text, then by the order added: duplicates next to each other,
 * the first added first. */
static int tb_completion_compare_texts(const void *left, const void *right, void *context)
{
    const tb_completion_ranked *first = (const tb_completion_ranked *)left;
    const tb_completion_ranked *second = (const tb_completion_ranked *)right;
    (void)context;
    const int order = tb_text_compare(first->text, second->text);
    if (order != 0)
    {
        return order;
    }
    return first->index < second->index ? -1 : (first->index > second->index ? 1 : 0);
}

/* Make the views of the stored candidates, and mark each one whose text an
 * earlier one has. */
static void tb_completion_settle(tb_completion *completion)
{
    const size_t count = tb_array_length(completion->stored);
    tb_array_resize(completion->views, count);
    tb_array_resize(completion->ranked, count);
    tb_completion_ranked *order = TB_ARRAY_DATA(completion->ranked, tb_completion_ranked);
    for (size_t index = 0; index < count; index++)
    {
        const tb_completion_stored *stored =
            TB_ARRAY_AT(completion->stored, tb_completion_stored, index);
        tb_completion_candidate *view =
            TB_ARRAY_AT(completion->views, tb_completion_candidate, index);
        view->text = tb_completion_view(completion, stored->text);
        view->display = tb_completion_view(completion, stored->display);
        view->description = tb_completion_view(completion, stored->description);
        view->tag = tb_completion_view(completion, stored->tag);
        order[index] = TB_LITERAL(tb_completion_ranked){index, view->text, TB_COMPLETION_EXACT, 0};
    }
    tb_sort(order, count, sizeof(tb_completion_ranked), tb_completion_compare_texts, NULL);
    for (size_t index = 1; index < count; index++)
    {
        if (tb_text_equal(order[index].text, order[index - 1u].text))
        {
            TB_ARRAY_AT(completion->stored, tb_completion_stored, order[index].index)->duplicate =
                true;
        }
    }
    tb_array_clear(completion->ranked);
}

/* ---------------------------------------------------------------------------
 * Matching.
 * ------------------------------------------------------------------------- */

/* The next scalar of a text, folded; false at its end. */
static bool tb_completion_next_folded(tb_text text, size_t *offset, uint32_t *folded,
                                      uint32_t *scalar)
{
    size_t next = 0;
    if (*offset >= text.length || !tb_utf8_decode(text.bytes, text.length, *offset, scalar, &next))
    {
        return false;
    }
    *folded = tb_unicode_fold_key(*scalar);
    *offset = next;
    return true;
}

static bool tb_completion_starts_folded(tb_text text, tb_text word)
{
    size_t text_offset = 0;
    size_t word_offset = 0;
    uint32_t word_folded = 0;
    uint32_t word_scalar = 0;
    while (tb_completion_next_folded(word, &word_offset, &word_folded, &word_scalar))
    {
        uint32_t text_folded = 0;
        uint32_t text_scalar = 0;
        if (!tb_completion_next_folded(text, &text_offset, &text_folded, &text_scalar) ||
            text_folded != word_folded)
        {
            return false;
        }
    }
    return true;
}

static bool tb_completion_is_upper_ascii(uint32_t scalar)
{
    return scalar >= 'A' && scalar <= 'Z';
}

static bool tb_completion_is_lower_ascii(uint32_t scalar)
{
    return scalar >= 'a' && scalar <= 'z';
}

/* Whether the word's characters are in the text in order, each the first
 * after the last, and how well: a character next to the last, or at the
 * start of a word, earns; one skipped costs. */
static bool tb_completion_scattered(tb_text text, tb_text word, int64_t *score)
{
    size_t text_offset = 0;
    size_t word_offset = 0;
    size_t position = 0; /* Of the text's next scalar, in scalars. */
    size_t last_matched = SIZE_MAX;
    uint32_t previous_scalar = 0;
    uint32_t word_folded = 0;
    uint32_t word_scalar = 0;
    int64_t total = 0;

    while (tb_completion_next_folded(word, &word_offset, &word_folded, &word_scalar))
    {
        bool found = false;
        uint32_t text_folded = 0;
        uint32_t text_scalar = 0;
        while (tb_completion_next_folded(text, &text_offset, &text_folded, &text_scalar))
        {
            const size_t here = position;
            const uint32_t before = previous_scalar;
            position++;
            previous_scalar = text_scalar;
            if (text_folded != word_folded)
            {
                continue;
            }
            const bool starts_word =
                here == 0 || !tb_unicode_is_word(before) ||
                (tb_completion_is_lower_ascii(before) && tb_completion_is_upper_ascii(text_scalar));
            if (last_matched != SIZE_MAX && here == last_matched + 1u)
            {
                total += TB_COMPLETION_TOGETHER_SCORE;
            }
            if (starts_word)
            {
                total += TB_COMPLETION_WORD_START_SCORE;
            }
            const size_t skipped = last_matched == SIZE_MAX ? here : here - last_matched - 1u;
            total -= (int64_t)skipped;
            last_matched = here;
            found = true;
            break;
        }
        if (!found)
        {
            return false;
        }
    }
    *score = total;
    return true;
}

/* How a candidate's text matches the word, if it does. */
static bool tb_completion_match(const tb_completion *completion, tb_text text, tb_text word,
                                tb_completion_kind *kind, int64_t *score)
{
    *score = 0;
    if (tb_text_equal(text, word))
    {
        *kind = TB_COMPLETION_EXACT;
        return true;
    }
    if (tb_text_starts_with(text, word))
    {
        *kind = TB_COMPLETION_STARTS;
        return true;
    }
    if (completion->matching == TB_COMPLETION_PREFIX)
    {
        return false;
    }
    if (tb_completion_starts_folded(text, word))
    {
        *kind = TB_COMPLETION_STARTS_IGNORING_CASE;
        return true;
    }
    if (completion->matching == TB_COMPLETION_PREFIX_IGNORING_CASE)
    {
        return false;
    }
    if (tb_completion_scattered(text, word, score))
    {
        *kind = TB_COMPLETION_SCATTERED;
        return true;
    }
    return false;
}

static int tb_completion_compare_ranks(const void *left, const void *right, void *context)
{
    const tb_completion_ranked *first = (const tb_completion_ranked *)left;
    const tb_completion_ranked *second = (const tb_completion_ranked *)right;
    const tb_completion *completion = (const tb_completion *)context;
    if (first->kind != second->kind)
    {
        return first->kind < second->kind ? -1 : 1;
    }
    if (first->score != second->score)
    {
        return first->score > second->score ? -1 : 1;
    }
    if (!completion->keep_order)
    {
        const int order = tb_text_compare(first->text, second->text);
        if (order != 0)
        {
            return order;
        }
    }
    return first->index < second->index ? -1 : (first->index > second->index ? 1 : 0);
}

/* Match every candidate against the word, and rank those that match. */
static size_t tb_completion_filter(tb_completion *completion)
{
    const tb_text word = tb_text_builder_text(&completion->word);
    const size_t count = tb_array_length(completion->stored);
    tb_array_clear(completion->ranked);
    for (size_t index = 0; index < count; index++)
    {
        if (TB_ARRAY_AT(completion->stored, tb_completion_stored, index)->duplicate)
        {
            continue;
        }
        const tb_text text = TB_ARRAY_AT(completion->views, tb_completion_candidate, index)->text;
        tb_completion_ranked ranked = {index, text, TB_COMPLETION_EXACT, 0};
        if (tb_completion_match(completion, text, word, &ranked.kind, &ranked.score))
        {
            TB_ARRAY_PUSH(completion->ranked, tb_completion_ranked, ranked);
        }
    }
    tb_sort(TB_ARRAY_DATA(completion->ranked, tb_completion_ranked),
            tb_array_length(completion->ranked), sizeof(tb_completion_ranked),
            tb_completion_compare_ranks, completion);
    completion->selected = TB_COMPLETION_NONE;
    return tb_array_length(completion->ranked);
}

/* ---------------------------------------------------------------------------
 * Completing.
 * ------------------------------------------------------------------------- */

void tb_completion_cancel(tb_completion *completion)
{
    TB_ASSERT(completion != NULL);
    TB_ASSERT_MSG(!completion->collecting, "a completion is not ended while its sources are asked");
    completion->active = false;
    completion->start = 0;
    completion->end = 0;
    tb_text_builder_truncate(&completion->before, 0);
    tb_text_builder_truncate(&completion->word, 0);
    tb_text_builder_truncate(&completion->pool, 0);
    tb_array_clear(completion->stored);
    tb_array_clear(completion->views);
    tb_array_clear(completion->ranked);
    completion->selected = TB_COMPLETION_NONE;
}

size_t tb_completion_begin(tb_completion *completion, tb_text text, size_t cursor)
{
    TB_ASSERT(completion != NULL);
    tb_completion_require_cursor(text, cursor);
    tb_completion_cancel(completion);
    const size_t start = completion->word_function(text, cursor, completion->word_user);
    TB_ASSERT_MSG(start <= cursor, "a word function finds a start at or before the cursor");
    tb_completion_require_cursor(text, start);

    completion->start = start;
    completion->end = cursor;
    completion->collected_text = text;
    completion->collecting = true;
    for (size_t index = 0; index < tb_array_length(completion->sources); index++)
    {
        const tb_completion_entry *entry =
            TB_ARRAY_AT(completion->sources, tb_completion_entry, index);
        tb_completion_request request = {{0}, 0, 0, {0}};
        request.text = text;
        request.cursor = cursor;
        request.start = completion->start;
        request.word = tb_text_sub(text, completion->start, cursor);
        entry->source.function(completion, &request, entry->source.user);
    }
    completion->collecting = false;
    completion->collected_text = TB_LITERAL(tb_text){0};

    tb_text_builder_append(&completion->before, tb_text_sub(text, 0, completion->start));
    tb_text_builder_append(&completion->word, tb_text_sub(text, completion->start, cursor));
    tb_completion_settle(completion);
    completion->active = true;
    return tb_completion_filter(completion);
}

size_t tb_completion_update(tb_completion *completion, tb_text text, size_t cursor)
{
    TB_ASSERT(completion != NULL);
    tb_completion_require_cursor(text, cursor);
    if (!completion->active)
    {
        return 0;
    }
    const tb_text before = tb_text_builder_text(&completion->before);
    if (cursor < completion->start ||
        !tb_text_equal(tb_text_sub(text, 0, completion->start), before))
    {
        tb_array_clear(completion->ranked);
        completion->selected = TB_COMPLETION_NONE;
        return 0;
    }
    completion->end = cursor;
    tb_text_builder_truncate(&completion->word, 0);
    tb_text_builder_append(&completion->word, tb_text_sub(text, completion->start, cursor));
    return tb_completion_filter(completion);
}

bool tb_completion_is_active(const tb_completion *completion)
{
    TB_ASSERT(completion != NULL);
    return completion->active;
}

size_t tb_completion_count(const tb_completion *completion)
{
    TB_ASSERT(completion != NULL);
    return tb_array_length(completion->ranked);
}

size_t tb_completion_total(const tb_completion *completion)
{
    TB_ASSERT(completion != NULL);
    size_t total = 0;
    for (size_t index = 0; index < tb_array_length(completion->stored); index++)
    {
        if (!TB_ARRAY_AT(completion->stored, tb_completion_stored, index)->duplicate)
        {
            total++;
        }
    }
    return total;
}

const tb_completion_candidate *tb_completion_at(const tb_completion *completion, size_t index)
{
    TB_ASSERT(completion != NULL && index < tb_array_length(completion->ranked));
    const size_t stored = TB_ARRAY_AT(completion->ranked, tb_completion_ranked, index)->index;
    return TB_ARRAY_AT(completion->views, tb_completion_candidate, stored);
}

tb_completion_kind tb_completion_kind_at(const tb_completion *completion, size_t index)
{
    TB_ASSERT(completion != NULL && index < tb_array_length(completion->ranked));
    return TB_ARRAY_AT(completion->ranked, tb_completion_ranked, index)->kind;
}

size_t tb_completion_start(const tb_completion *completion)
{
    TB_ASSERT(completion != NULL);
    return completion->start;
}

tb_text tb_completion_word(const tb_completion *completion)
{
    TB_ASSERT(completion != NULL);
    return tb_text_builder_text(&completion->word);
}

tb_text tb_completion_common(const tb_completion *completion)
{
    TB_ASSERT(completion != NULL);
    const size_t count = tb_array_length(completion->ranked);
    if (count == 0)
    {
        return tb_text_make("", 0);
    }
    const tb_text first = TB_ARRAY_AT(completion->ranked, tb_completion_ranked, 0)->text;
    size_t common = first.length;
    for (size_t index = 1; index < count && common > 0; index++)
    {
        const tb_text other = TB_ARRAY_AT(completion->ranked, tb_completion_ranked, index)->text;
        size_t same = 0;
        while (same < common && same < other.length && other.bytes[same] == first.bytes[same])
        {
            same++;
        }
        common = same;
    }
    while (common > 0 && common < first.length &&
           ((unsigned char)first.bytes[common] & 0xC0u) == 0x80u)
    {
        common--;
    }
    return tb_text_sub(first, 0, common);
}

size_t tb_completion_selected(const tb_completion *completion)
{
    TB_ASSERT(completion != NULL);
    return completion->selected;
}

void tb_completion_select(tb_completion *completion, size_t index)
{
    TB_ASSERT(completion != NULL);
    TB_ASSERT_MSG(index == TB_COMPLETION_NONE || index < tb_array_length(completion->ranked),
                  "a completion selects a candidate that matches, or none");
    completion->selected = index;
}

size_t tb_completion_select_next(tb_completion *completion)
{
    TB_ASSERT(completion != NULL);
    const size_t count = tb_array_length(completion->ranked);
    if (count == 0)
    {
        completion->selected = TB_COMPLETION_NONE;
    }
    else if (completion->selected == TB_COMPLETION_NONE || completion->selected + 1u >= count)
    {
        completion->selected = 0;
    }
    else
    {
        completion->selected++;
    }
    return completion->selected;
}

size_t tb_completion_select_previous(tb_completion *completion)
{
    TB_ASSERT(completion != NULL);
    const size_t count = tb_array_length(completion->ranked);
    if (count == 0)
    {
        completion->selected = TB_COMPLETION_NONE;
    }
    else if (completion->selected == TB_COMPLETION_NONE || completion->selected == 0)
    {
        completion->selected = count - 1u;
    }
    else
    {
        completion->selected--;
    }
    return completion->selected;
}

/* Whether a buffer still holds the word where completing began. */
static bool tb_completion_word_is_there(const tb_completion *completion,
                                        const tb_edit_buffer *buffer)
{
    const tb_text text = tb_edit_buffer_text(buffer);
    if (completion->end > text.length || !tb_edit_buffer_is_boundary(buffer, completion->start) ||
        !tb_edit_buffer_is_boundary(buffer, completion->end))
    {
        return false;
    }
    return tb_text_equal(tb_text_sub(text, completion->start, completion->end),
                         tb_text_builder_text(&completion->word));
}

bool tb_completion_accept(tb_completion *completion, tb_edit_buffer *buffer)
{
    TB_ASSERT(completion != NULL && buffer != NULL);
    size_t index = completion->selected;
    if (index == TB_COMPLETION_NONE && tb_array_length(completion->ranked) == 1u)
    {
        index = 0;
    }
    if (!completion->active || index == TB_COMPLETION_NONE ||
        !tb_completion_word_is_there(completion, buffer))
    {
        return false;
    }
    const tb_text text = tb_completion_at(completion, index)->text;
    if (tb_edit_buffer_replace(buffer, completion->start, completion->end, text) != TB_EDIT_OK)
    {
        return false;
    }
    tb_edit_buffer_set_cursor(buffer, completion->start + text.length);
    tb_completion_cancel(completion);
    return true;
}

bool tb_completion_insert_common(tb_completion *completion, tb_edit_buffer *buffer)
{
    TB_ASSERT(completion != NULL && buffer != NULL);
    const tb_text common = tb_completion_common(completion);
    const tb_text word = tb_text_builder_text(&completion->word);
    if (!completion->active || common.length <= word.length ||
        !tb_completion_word_is_there(completion, buffer))
    {
        return false;
    }
    if (tb_edit_buffer_replace(buffer, completion->start, completion->end, common) != TB_EDIT_OK)
    {
        return false;
    }
    const size_t end = completion->start + common.length;
    tb_edit_buffer_set_cursor(buffer, end);
    (void)tb_completion_update(completion, tb_edit_buffer_text(buffer), end);
    return true;
}

/* ---------------------------------------------------------------------------
 * Layout.
 * ------------------------------------------------------------------------- */

static size_t tb_completion_ceiling(size_t count, size_t per)
{
    return count / per + (count % per != 0 ? 1u : 0u);
}

void tb_completion_layout_of(const tb_completion *completion, size_t width, size_t max_rows,
                             size_t page, bool descriptions, tb_completion_layout *layout)
{
    TB_ASSERT(completion != NULL && layout != NULL && width > 0);
    const size_t count = tb_array_length(completion->ranked);
    size_t widest = 0;
    for (size_t index = 0; index < count; index++)
    {
        const tb_text display = tb_completion_at(completion, index)->display;
        const size_t cells = tb_cells_of_text(display.bytes, display.length);
        widest = cells > widest ? cells : widest;
    }
    *layout = TB_LITERAL(tb_completion_layout){0};
    layout->column_width = widest + TB_COMPLETION_COLUMN_GAP;
    layout->columns = 1;
    if (!descriptions && width > layout->column_width)
    {
        layout->columns = width / layout->column_width;
    }
    layout->per_page = count > 0 ? count : 1u;
    if (max_rows > 0)
    {
        layout->per_page = layout->columns * max_rows;
    }
    layout->pages = count > 0 ? tb_completion_ceiling(count, layout->per_page) : 1u;
    layout->page = page < layout->pages ? page : layout->pages - 1u;
    layout->first = layout->page * layout->per_page;
    const size_t left = count > layout->first ? count - layout->first : 0;
    layout->count = left < layout->per_page ? left : layout->per_page;
    layout->rows = tb_completion_ceiling(layout->count, layout->columns);
}

size_t tb_completion_layout_item(const tb_completion_layout *layout, size_t row, size_t column)
{
    TB_ASSERT(layout != NULL && row < layout->rows && column < layout->columns);
    const size_t place = column * layout->rows + row;
    if (place >= layout->count)
    {
        return TB_COMPLETION_NONE;
    }
    return layout->first + place;
}

const char *tb_completion_result_name(tb_completion_result result)
{
    switch (result)
    {
    case TB_COMPLETION_OK:
        return "ok";
    case TB_COMPLETION_INVALID_NAME:
        return "invalid name";
    }
    return "unknown result";
}
