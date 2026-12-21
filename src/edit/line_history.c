/* The line history of badger/line_history.h: copies of lines in a ring that
 * grows to its capacity, then lets the oldest go in constant time; and its
 * incremental search, whose steps are kept so that each is taken back
 * exactly. */
#include "badger/line_history.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/path.h"
#include "badger/size.h"
#include "badger/str.h"
#include "badger/utf8.h"

#include <string.h>

#define TB_LINE_HISTORY_DEFAULT_CAPACITY 1000u

/* The most a history file may hold. */
#define TB_LINE_HISTORY_FILE_LIMIT ((size_t)64 * 1024 * 1024)

typedef struct tb_line_history_slot
{
    char *bytes;
    size_t length;
    uint64_t time;
} tb_line_history_slot;

struct tb_line_history
{
    tb_allocator allocator;
    size_t capacity;
    bool keep_empty;
    bool keep_duplicates;
    tb_line_history_slot *slots; /* `allocated` of them; the oldest at `head`. */
    size_t allocated;
    size_t head;
    size_t count;
};

/* ---------------------------------------------------------------------------
 * The history.
 * ------------------------------------------------------------------------- */

void tb_line_history_create(const tb_line_history_options *options, tb_line_history **history)
{
    const tb_line_history_options defaults = {0};
    const tb_line_history_options *chosen = options != NULL ? options : &defaults;
    const tb_allocator allocator = tb_allocator_resolve(chosen->allocator);

    TB_ASSERT(history != NULL);
    tb_line_history *made = TB_ALLOCATOR_NEW(&allocator, tb_line_history);
    made->allocator = allocator;
    made->capacity = chosen->capacity > 0 ? chosen->capacity : TB_LINE_HISTORY_DEFAULT_CAPACITY;
    made->keep_empty = chosen->keep_empty;
    made->keep_duplicates = chosen->keep_duplicates;
    *history = made;
}

static tb_line_history_slot *tb_line_history_slot_at(const tb_line_history *history, size_t index)
{
    size_t position = history->head + index;
    if (position >= history->allocated)
    {
        position -= history->allocated;
    }
    return &history->slots[position];
}

static void tb_line_history_release(tb_line_history *history, tb_line_history_slot *slot)
{
    if (slot->bytes != NULL)
    {
        tb_allocator_free(&history->allocator, slot->bytes, slot->length, 1);
    }
    *slot = (tb_line_history_slot){0};
}

void tb_line_history_clear(tb_line_history *history)
{
    TB_ASSERT(history != NULL);
    for (size_t index = 0; index < history->count; index++)
    {
        tb_line_history_release(history, tb_line_history_slot_at(history, index));
    }
    history->head = 0;
    history->count = 0;
}

void tb_line_history_destroy(tb_line_history *history)
{
    if (history == NULL)
    {
        return;
    }
    tb_line_history_clear(history);
    if (history->slots != NULL)
    {
        tb_allocator_free_array(&history->allocator, history->slots, history->allocated,
                                sizeof(tb_line_history_slot), _Alignof(tb_line_history_slot));
    }
    const tb_allocator allocator = history->allocator;
    TB_ALLOCATOR_DELETE(&allocator, tb_line_history, history);
}

/* A slot for a new entry: grown into while the history is short of its
 * capacity, the oldest's once it is full. */
static tb_line_history_slot *tb_line_history_next_slot(tb_line_history *history)
{
    if (history->count == history->capacity)
    {
        tb_line_history_slot *oldest = &history->slots[history->head];
        tb_line_history_release(history, oldest);
        history->head = history->head + 1u == history->allocated ? 0 : history->head + 1u;
        history->count--;
        return tb_line_history_slot_at(history, history->count);
    }
    if (history->count == history->allocated)
    {
        /* The history is not full, so the ring has not wrapped: head is 0. */
        size_t grown = 0;
        if (!tb_size_grow(history->allocated, history->count + 1u, sizeof(tb_line_history_slot),
                          &grown))
        {
            grown = history->count + 1u;
        }
        grown = grown < history->capacity ? grown : history->capacity;
        const size_t slot_size = sizeof(tb_line_history_slot);
        history->slots = tb_allocator_realloc(&history->allocator, history->slots,
                                              history->allocated * slot_size, grown * slot_size,
                                              _Alignof(tb_line_history_slot));
        memset(history->slots + history->allocated, 0, (grown - history->allocated) * slot_size);
        history->allocated = grown;
    }
    return &history->slots[history->count];
}

tb_line_history_result tb_line_history_add(tb_line_history *history, tb_text text, uint64_t time)
{
    size_t error = 0;
    TB_ASSERT(history != NULL);
    if (text.length == 0 && !history->keep_empty)
    {
        return TB_LINE_HISTORY_EMPTY;
    }
    if (text.length > 0 && !tb_utf8_validate(text.bytes, text.length, &error))
    {
        return TB_LINE_HISTORY_INVALID_UTF8;
    }
    if (history->count > 0 && !history->keep_duplicates)
    {
        const tb_line_history_slot *newest = tb_line_history_slot_at(history, history->count - 1u);
        if (tb_text_equal(tb_text_make(newest->bytes, newest->length), text))
        {
            return TB_LINE_HISTORY_DUPLICATE;
        }
    }
    tb_line_history_slot *slot = tb_line_history_next_slot(history);
    slot->bytes = NULL;
    if (text.length > 0)
    {
        slot->bytes = tb_allocator_alloc(&history->allocator, text.length, 1);
        memcpy(slot->bytes, text.bytes, text.length);
    }
    slot->length = text.length;
    slot->time = time;
    history->count++;
    return TB_LINE_HISTORY_ADDED;
}

size_t tb_line_history_count(const tb_line_history *history)
{
    TB_ASSERT(history != NULL);
    return history->count;
}

size_t tb_line_history_capacity(const tb_line_history *history)
{
    TB_ASSERT(history != NULL);
    return history->capacity;
}

tb_line_history_entry tb_line_history_at(const tb_line_history *history, size_t index)
{
    TB_ASSERT(history != NULL);
    TB_ASSERT_MSG(index < history->count, "a history's entry is one it holds");
    const tb_line_history_slot *slot = tb_line_history_slot_at(history, index);
    tb_line_history_entry entry = {{0}, 0};
    entry.text = tb_text_make(slot->bytes != NULL ? slot->bytes : "", slot->length);
    entry.time = slot->time;
    return entry;
}

/* Whether an entry matches a query, and where. */
static bool tb_line_history_matches(const tb_line_history *history, size_t index, tb_text query,
                                    tb_line_history_matching matching, size_t *offset)
{
    const tb_line_history_entry entry = tb_line_history_at(history, index);
    if (matching == TB_LINE_HISTORY_PREFIX)
    {
        *offset = 0;
        return tb_text_starts_with(entry.text, query);
    }
    const size_t found = tb_text_find(entry.text, 0, TB_TEXT_END, query);
    *offset = found;
    return found != TB_TEXT_NOT_FOUND;
}

size_t tb_line_history_find(const tb_line_history *history, tb_text query, size_t from,
                            tb_line_history_direction direction, tb_line_history_matching matching,
                            size_t *offset)
{
    size_t where = 0;
    TB_ASSERT(history != NULL && from <= history->count);
    if (direction == TB_LINE_HISTORY_OLDER)
    {
        for (size_t index = from; index > 0; index--)
        {
            if (tb_line_history_matches(history, index - 1u, query, matching, &where))
            {
                if (offset != NULL)
                {
                    *offset = where;
                }
                return index - 1u;
            }
        }
        return TB_LINE_HISTORY_NONE;
    }
    for (size_t index = from; index < history->count; index++)
    {
        if (tb_line_history_matches(history, index, query, matching, &where))
        {
            if (offset != NULL)
            {
                *offset = where;
            }
            return index;
        }
    }
    return TB_LINE_HISTORY_NONE;
}

/* ---------------------------------------------------------------------------
 * Persistence.
 * ------------------------------------------------------------------------- */

void tb_line_history_encode(const tb_line_history *history, tb_text_builder *output)
{
    TB_ASSERT(history != NULL && output != NULL);
    for (size_t index = 0; index < history->count; index++)
    {
        const tb_text text = tb_line_history_at(history, index).text;
        size_t start = 0;
        for (size_t offset = 0; offset < text.length; offset++)
        {
            const char byte = text.bytes[offset];
            const char *escape = NULL;
            if (byte == '\\')
            {
                escape = "\\\\";
            }
            else if (byte == '\n')
            {
                escape = "\\n";
            }
            else if (byte == '\r')
            {
                escape = "\\r";
            }
            if (escape != NULL)
            {
                tb_text_builder_append(output, tb_text_sub(text, start, offset));
                tb_text_builder_append(output, tb_text_make(escape, 2));
                start = offset + 1u;
            }
        }
        tb_text_builder_append(output, tb_text_sub(text, start, text.length));
        tb_text_builder_append_byte(output, '\n');
    }
}

/* A line of an encoded history, its escapes undone. */
static void tb_line_history_unescape(tb_text line, tb_text_builder *entry)
{
    tb_text_builder_truncate(entry, 0);
    size_t offset = 0;
    while (offset < line.length)
    {
        const char byte = line.bytes[offset];
        if (byte != '\\' || offset + 1u == line.length)
        {
            tb_text_builder_append_byte(entry, byte);
            offset++;
            continue;
        }
        const char escaped = line.bytes[offset + 1u];
        if (escaped == '\\')
        {
            tb_text_builder_append_byte(entry, '\\');
        }
        else if (escaped == 'n')
        {
            tb_text_builder_append_byte(entry, '\n');
        }
        else if (escaped == 'r')
        {
            tb_text_builder_append_byte(entry, '\r');
        }
        else
        {
            tb_text_builder_append(entry, tb_text_make(line.bytes + offset, 2));
        }
        offset += 2u;
    }
}

size_t tb_line_history_decode(tb_line_history *history, tb_text text, size_t *refused)
{
    tb_text_builder entry = TB_TEXT_BUILDER_INIT;
    size_t added = 0;
    size_t invalid = 0;

    TB_ASSERT(history != NULL);
    tb_text_builder_init(&entry, &history->allocator);
    size_t start = 0;
    while (start < text.length)
    {
        size_t end = tb_text_find_char(text, start, TB_TEXT_END, '\n');
        const size_t next = end == TB_TEXT_NOT_FOUND ? text.length : end + 1u;
        end = end == TB_TEXT_NOT_FOUND ? text.length : end;
        if (end > start && text.bytes[end - 1u] == '\r')
        {
            end--;
        }
        tb_line_history_unescape(tb_text_sub(text, start, end), &entry);
        const tb_line_history_result result =
            tb_line_history_add(history, tb_text_builder_text(&entry), 0);
        if (result == TB_LINE_HISTORY_ADDED)
        {
            added++;
        }
        else if (result == TB_LINE_HISTORY_INVALID_UTF8)
        {
            invalid++;
        }
        start = next;
    }
    tb_text_builder_release(&entry);
    if (refused != NULL)
    {
        *refused = invalid;
    }
    return added;
}

tb_fs_result tb_line_history_load_file(tb_line_history *history, const char *path, size_t *refused)
{
    tb_fs_buffer file = {0};

    TB_ASSERT(history != NULL && path != NULL);
    if (refused != NULL)
    {
        *refused = 0;
    }
    const tb_path_view view = {path, tb_str_length(path)};
    const tb_fs_result result =
        tb_fs_read_file(view, &history->allocator, TB_LINE_HISTORY_FILE_LIMIT, &file);
    if (result != TB_FS_OK)
    {
        return result;
    }
    (void)tb_line_history_decode(history, tb_text_make((const char *)file.data, file.length),
                                 refused);
    tb_fs_buffer_free(&file);
    return TB_FS_OK;
}

tb_fs_result tb_line_history_save_file(const tb_line_history *history, const char *path)
{
    tb_text_builder text = TB_TEXT_BUILDER_INIT;

    TB_ASSERT(history != NULL && path != NULL);
    tb_text_builder_init(&text, &history->allocator);
    tb_line_history_encode(history, &text);
    const tb_text bytes = tb_text_builder_text(&text);
    const tb_path_view view = {path, tb_str_length(path)};
    const tb_fs_result result = tb_fs_replace_file(view, bytes.bytes, bytes.length);
    tb_text_builder_release(&text);
    return result;
}

const char *tb_line_history_result_name(tb_line_history_result result)
{
    switch (result)
    {
    case TB_LINE_HISTORY_ADDED:
        return "added";
    case TB_LINE_HISTORY_EMPTY:
        return "empty";
    case TB_LINE_HISTORY_DUPLICATE:
        return "duplicate";
    case TB_LINE_HISTORY_INVALID_UTF8:
        return "invalid UTF-8";
    }
    return "unknown result";
}

/* ---------------------------------------------------------------------------
 * Incremental search.
 * ------------------------------------------------------------------------- */

/* The state a step started from, for tb_line_search_erase(). */
typedef struct tb_line_search_step
{
    size_t query_length;
    size_t index;
    size_t offset;
    bool failed;
    tb_line_history_direction direction;
} tb_line_search_step;

struct tb_line_search
{
    tb_allocator allocator;
    tb_text_builder query;
    tb_array *steps; /* tb_line_search_step */
    size_t index;
    size_t offset;
    bool failed;
    tb_line_history_direction direction;
    const tb_line_history *history;
};

void tb_line_search_create(const tb_allocator *allocator, tb_line_search **search)
{
    const tb_allocator chosen = tb_allocator_resolve(allocator);

    TB_ASSERT(search != NULL);
    tb_line_search *made = TB_ALLOCATOR_NEW(&chosen, tb_line_search);
    made->allocator = chosen;
    tb_text_builder_init(&made->query, &made->allocator);
    made->steps = TB_ARRAY_CREATE(&made->allocator, tb_line_search_step);
    made->index = TB_LINE_HISTORY_NONE;
    *search = made;
}

void tb_line_search_destroy(tb_line_search *search)
{
    if (search == NULL)
    {
        return;
    }
    tb_text_builder_release(&search->query);
    tb_array_destroy(search->steps);
    const tb_allocator allocator = search->allocator;
    TB_ALLOCATOR_DELETE(&allocator, tb_line_search, search);
}

void tb_line_search_start(tb_line_search *search, const tb_line_history *history,
                          tb_line_history_direction direction)
{
    TB_ASSERT(search != NULL && history != NULL);
    tb_text_builder_truncate(&search->query, 0);
    tb_array_clear(search->steps);
    search->index = TB_LINE_HISTORY_NONE;
    search->offset = 0;
    search->failed = false;
    search->direction = direction;
    search->history = history;
}

static void tb_line_search_remember(tb_line_search *search)
{
    tb_line_search_step step = {0};
    step.query_length = tb_text_builder_text(&search->query).length;
    step.index = search->index;
    step.offset = search->offset;
    step.failed = search->failed;
    step.direction = search->direction;
    TB_ARRAY_PUSH(search->steps, tb_line_search_step, step);
}

/* Find the query from an entry, that one included or not, the search's
 * way; keep the match, or say the search failed. */
static bool tb_line_search_from(tb_line_search *search, const tb_line_history *history,
                                bool including_current)
{
    const tb_text query = tb_text_builder_text(&search->query);
    const size_t count = tb_line_history_count(history);
    size_t offset = 0;
    size_t from = 0;

    if (search->index != TB_LINE_HISTORY_NONE && search->index < count && including_current)
    {
        const size_t found =
            tb_text_find(tb_line_history_at(history, search->index).text, 0, TB_TEXT_END, query);
        if (found != TB_TEXT_NOT_FOUND)
        {
            search->offset = found;
            search->failed = false;
            return true;
        }
    }
    if (search->direction == TB_LINE_HISTORY_OLDER)
    {
        from = search->index == TB_LINE_HISTORY_NONE ? count : search->index;
    }
    else
    {
        from = search->index == TB_LINE_HISTORY_NONE ? 0 : search->index + 1u;
    }
    from = from < count ? from : count;
    const size_t found = tb_line_history_find(history, query, from, search->direction,
                                              TB_LINE_HISTORY_SUBSTRING, &offset);
    if (found == TB_LINE_HISTORY_NONE)
    {
        search->failed = true;
        return false;
    }
    search->index = found;
    search->offset = offset;
    search->failed = false;
    return true;
}

bool tb_line_search_type(tb_line_search *search, const tb_line_history *history, tb_text text)
{
    TB_ASSERT(search != NULL && history != NULL);
    TB_ASSERT_MSG(history == search->history, "a search searches the history it started with");
    tb_line_search_remember(search);
    tb_text_builder_append(&search->query, text);
    return tb_line_search_from(search, history, true);
}

bool tb_line_search_again(tb_line_search *search, const tb_line_history *history,
                          tb_line_history_direction direction)
{
    TB_ASSERT(search != NULL && history != NULL);
    TB_ASSERT_MSG(history == search->history, "a search searches the history it started with");
    if (tb_text_builder_text(&search->query).length == 0)
    {
        return false;
    }
    tb_line_search_remember(search);
    search->direction = direction;
    return tb_line_search_from(search, history, false);
}

bool tb_line_search_erase(tb_line_search *search)
{
    tb_line_search_step step = {0};
    TB_ASSERT(search != NULL);
    if (tb_array_length(search->steps) == 0)
    {
        return false;
    }
    tb_array_pop(search->steps, &step);
    tb_text_builder_truncate(&search->query, step.query_length);
    search->index = step.index;
    search->offset = step.offset;
    search->failed = step.failed;
    search->direction = step.direction;
    return true;
}

tb_text tb_line_search_query(const tb_line_search *search)
{
    TB_ASSERT(search != NULL);
    return tb_text_builder_text(&search->query);
}

size_t tb_line_search_index(const tb_line_search *search)
{
    TB_ASSERT(search != NULL);
    return search->index;
}

size_t tb_line_search_offset(const tb_line_search *search)
{
    TB_ASSERT(search != NULL);
    return search->index == TB_LINE_HISTORY_NONE ? 0 : search->offset;
}

bool tb_line_search_failed(const tb_line_search *search)
{
    TB_ASSERT(search != NULL);
    return search->failed && tb_text_builder_text(&search->query).length > 0;
}

tb_line_history_direction tb_line_search_direction(const tb_line_search *search)
{
    TB_ASSERT(search != NULL);
    return search->direction;
}
