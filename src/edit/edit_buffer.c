/* The edit buffer of badger/edit_buffer.h: UTF-8 in one block, terminated,
 * with the starts of its lines kept as it changes; every edit goes through
 * tb_edit_apply(), which records it for undo and widens the change a front
 * end asks for. */
#include "badger/edit_buffer.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/cells.h"
#include "badger/size.h"
#include "badger/utf8.h"

#include "../core/memory_internal.h"
#include "../core/unicode_data.h"

#include <string.h>

#define TB_EDIT_DEFAULT_UNDO_LIMIT 100u
#define TB_EDIT_DEFAULT_KILL_RING 16u
#define TB_EDIT_DEFAULT_MAX_LENGTH ((size_t)64 * 1024 * 1024)

/* What the last call that changed or moved did, which decides whether the
 * next joins it: typing to typing, a deletion to one the same way, a kill
 * to a kill, a yank-pop to a yank. */
typedef enum tb_edit_kind
{
    TB_EDIT_KIND_NONE,
    TB_EDIT_KIND_TYPED,
    TB_EDIT_KIND_DELETED_BACKWARD,
    TB_EDIT_KIND_DELETED_FORWARD,
    TB_EDIT_KIND_KILLED,
    TB_EDIT_KIND_YANKED
} tb_edit_kind;

/* One edit, as undo takes it back: at `at`, `removed` bytes became
 * `inserted` bytes. `bytes` holds the removed, then the inserted. */
typedef struct tb_edit_record
{
    size_t at;
    char *bytes;
    size_t removed;
    size_t inserted;
    size_t cursor_before;
    size_t cursor_after;
    bool starts_step;
} tb_edit_record;

/* A text of the kill ring. */
typedef struct tb_edit_kill
{
    char *bytes;
    size_t length;
} tb_edit_kill;

struct tb_edit_buffer
{
    tb_allocator allocator;
    size_t undo_limit;
    size_t kill_ring_size;
    size_t max_length;

    char *bytes; /* Terminated; `capacity` counts the terminator. */
    size_t length;
    size_t capacity;
    size_t cursor;
    tb_array *line_starts; /* size_t; the first is 0. */

    tb_array *kills; /* tb_edit_kill, the newest last. */
    tb_array *undo;  /* tb_edit_record, the oldest first. */
    tb_array *redo;  /* tb_edit_record, the next to make again last. */
    size_t undo_steps;
    size_t group_depth;
    bool group_recorded; /* The outermost group has made its step's first record. */

    tb_edit_kind last_kind;
    size_t yank_begin;
    size_t yank_end;
    size_t yank_index;
    bool goal_known;
    size_t goal_column;

    /* The change since it was last taken: what was then, and how much of
     * its start and its end every edit since has left alone. */
    size_t snapshot_length;
    size_t snapshot_cursor;
    size_t snapshot_lines;
    size_t prefix;
    size_t suffix;
    bool dirty;

    tb_edit_highlighter *highlighter;
    void *highlight_user;
};

/* ---------------------------------------------------------------------------
 * Memory.
 * ------------------------------------------------------------------------- */

static char *tb_edit_copy(const tb_allocator *allocator, const char *bytes, size_t length)
{
    if (length == 0)
    {
        return NULL;
    }
    char *copy = (char *)tb_allocator_alloc(allocator, length, 1);
    memcpy(copy, bytes, length);
    return copy;
}

static void tb_edit_free(const tb_allocator *allocator, char *bytes, size_t length)
{
    if (bytes != NULL)
    {
        tb_allocator_free(allocator, bytes, length, 1);
    }
}

static void tb_edit_free_record(tb_edit_buffer *buffer, tb_edit_record *record)
{
    tb_edit_free(&buffer->allocator, record->bytes, record->removed + record->inserted);
    record->bytes = NULL;
}

static void tb_edit_clear_records(tb_edit_buffer *buffer, tb_array *records)
{
    const size_t count = tb_array_length(records);
    for (size_t index = 0; index < count; index++)
    {
        tb_edit_free_record(buffer, TB_ARRAY_AT(records, tb_edit_record, index));
    }
    tb_array_clear(records);
}

/* Room for `length` bytes and a terminator. */
static void tb_edit_reserve(tb_edit_buffer *buffer, size_t length)
{
    size_t needed = 0;
    size_t grown = 0;
    if (!tb_size_add(length, 1, &needed))
    {
        tb_memory_fail(1, SIZE_MAX, 1);
    }
    if (needed <= buffer->capacity)
    {
        return;
    }
    if (!tb_size_grow(buffer->capacity, needed, 1, &grown))
    {
        tb_memory_fail(1, SIZE_MAX, 1);
    }
    buffer->bytes =
        (char *)tb_allocator_realloc(&buffer->allocator, buffer->bytes, buffer->capacity, grown, 1);
    buffer->capacity = grown;
}

/* ---------------------------------------------------------------------------
 * Making and destroying.
 * ------------------------------------------------------------------------- */

void tb_edit_buffer_create(const tb_edit_buffer_options *options, tb_edit_buffer **buffer)
{
    const tb_edit_buffer_options defaults = {0};
    const tb_edit_buffer_options *chosen = options != NULL ? options : &defaults;
    const tb_allocator allocator = tb_allocator_resolve(chosen->allocator);

    TB_ASSERT(buffer != NULL);
    tb_edit_buffer *made = TB_ALLOCATOR_NEW(&allocator, tb_edit_buffer);
    made->allocator = allocator;
    made->undo_limit = chosen->undo_limit > 0 ? chosen->undo_limit : TB_EDIT_DEFAULT_UNDO_LIMIT;
    made->kill_ring_size =
        chosen->kill_ring_size > 0 ? chosen->kill_ring_size : TB_EDIT_DEFAULT_KILL_RING;
    made->max_length = chosen->max_length > 0 ? chosen->max_length : TB_EDIT_DEFAULT_MAX_LENGTH;
    tb_edit_reserve(made, 0);
    made->bytes[0] = '\0';
    made->line_starts = TB_ARRAY_CREATE(&made->allocator, size_t);
    TB_ARRAY_PUSH(made->line_starts, size_t, 0);
    made->kills = TB_ARRAY_CREATE(&made->allocator, tb_edit_kill);
    made->undo = TB_ARRAY_CREATE(&made->allocator, tb_edit_record);
    made->redo = TB_ARRAY_CREATE(&made->allocator, tb_edit_record);
    made->snapshot_lines = 1;
    made->prefix = SIZE_MAX;
    made->suffix = SIZE_MAX;
    *buffer = made;
}

void tb_edit_buffer_destroy(tb_edit_buffer *buffer)
{
    if (buffer == NULL)
    {
        return;
    }
    tb_edit_clear_records(buffer, buffer->undo);
    tb_edit_clear_records(buffer, buffer->redo);
    for (size_t index = 0; index < tb_array_length(buffer->kills); index++)
    {
        tb_edit_kill *kill = TB_ARRAY_AT(buffer->kills, tb_edit_kill, index);
        tb_edit_free(&buffer->allocator, kill->bytes, kill->length);
    }
    tb_array_destroy(buffer->kills);
    tb_array_destroy(buffer->undo);
    tb_array_destroy(buffer->redo);
    tb_array_destroy(buffer->line_starts);
    tb_allocator_free(&buffer->allocator, buffer->bytes, buffer->capacity, 1);
    const tb_allocator allocator = buffer->allocator;
    TB_ALLOCATOR_DELETE(&allocator, tb_edit_buffer, buffer);
}

/* ---------------------------------------------------------------------------
 * Reading.
 * ------------------------------------------------------------------------- */

tb_text tb_edit_buffer_text(const tb_edit_buffer *buffer)
{
    TB_ASSERT(buffer != NULL);
    return tb_text_make(buffer->bytes, buffer->length);
}

size_t tb_edit_buffer_length(const tb_edit_buffer *buffer)
{
    TB_ASSERT(buffer != NULL);
    return buffer->length;
}

size_t tb_edit_buffer_cursor(const tb_edit_buffer *buffer)
{
    TB_ASSERT(buffer != NULL);
    return buffer->cursor;
}

bool tb_edit_buffer_is_boundary(const tb_edit_buffer *buffer, size_t offset)
{
    TB_ASSERT(buffer != NULL);
    if (offset > buffer->length)
    {
        return false;
    }
    return offset == buffer->length || ((unsigned char)buffer->bytes[offset] & 0xC0u) != 0x80u;
}

static void tb_edit_require_boundary(const tb_edit_buffer *buffer, size_t offset)
{
    TB_ASSERT_MSG(tb_edit_buffer_is_boundary(buffer, offset),
                  "an edit buffer's position is at a code point's boundary, at most its length");
    (void)buffer;
    (void)offset;
}

static void tb_edit_require_range(const tb_edit_buffer *buffer, size_t begin, size_t end)
{
    TB_ASSERT_MSG(begin <= end, "a range of an edit buffer begins at or before its end");
    tb_edit_require_boundary(buffer, begin);
    tb_edit_require_boundary(buffer, end);
}

/* ---------------------------------------------------------------------------
 * Lines.
 * ------------------------------------------------------------------------- */

/* Keep the starts of the lines as `removed` bytes at `at` become `inserted`
 * bytes, which are in the text already. */
static void tb_edit_update_lines(tb_edit_buffer *buffer, size_t at, size_t removed, size_t inserted)
{
    tb_array *starts = buffer->line_starts;
    size_t count = tb_array_length(starts);
    size_t *data = TB_ARRAY_DATA(starts, size_t);

    /* The lines that start after `at` and up to the end of what was
     * removed started at a line feed that is gone. The first line starts at
     * 0, so the line `at` is on is found by a binary search. */
    size_t first = tb_edit_buffer_line_of(buffer, at) + 1u;
    size_t past = first;
    while (past < count && data[past] <= at + removed)
    {
        past++;
    }
    if (past > first)
    {
        memmove(data + first, data + past, (count - past) * sizeof(size_t));
        count -= past - first;
        tb_array_resize(starts, count);
        data = TB_ARRAY_DATA(starts, size_t);
    }
    for (size_t index = first; index < count; index++)
    {
        data[index] = data[index] - removed + inserted;
    }
    /* A line starts after each line feed inserted. */
    size_t insert_at = first;
    for (size_t offset = at; offset < at + inserted; offset++)
    {
        if (buffer->bytes[offset] == '\n')
        {
            const size_t start = offset + 1u;
            (void)tb_array_insert(starts, insert_at, &start);
            insert_at++;
        }
    }
}

size_t tb_edit_buffer_line_count(const tb_edit_buffer *buffer)
{
    TB_ASSERT(buffer != NULL);
    return tb_array_length(buffer->line_starts);
}

size_t tb_edit_buffer_line_of(const tb_edit_buffer *buffer, size_t offset)
{
    TB_ASSERT(buffer != NULL && offset <= buffer->length);
    const size_t *starts = TB_ARRAY_DATA(buffer->line_starts, size_t);
    size_t low = 0;
    size_t high = tb_array_length(buffer->line_starts);
    /* The last line whose start is at or before the offset. */
    while (high - low > 1u)
    {
        const size_t middle = low + (high - low) / 2u;
        if (starts[middle] <= offset)
        {
            low = middle;
        }
        else
        {
            high = middle;
        }
    }
    return low;
}

size_t tb_edit_buffer_line_start(const tb_edit_buffer *buffer, size_t line)
{
    TB_ASSERT(buffer != NULL && line < tb_array_length(buffer->line_starts));
    return *TB_ARRAY_AT(buffer->line_starts, size_t, line);
}

size_t tb_edit_buffer_line_end(const tb_edit_buffer *buffer, size_t line)
{
    TB_ASSERT(buffer != NULL && line < tb_array_length(buffer->line_starts));
    if (line + 1u < tb_array_length(buffer->line_starts))
    {
        return *TB_ARRAY_AT(buffer->line_starts, size_t, line + 1u) - 1u;
    }
    return buffer->length;
}

size_t tb_edit_buffer_column(const tb_edit_buffer *buffer, size_t offset)
{
    TB_ASSERT(buffer != NULL);
    tb_edit_require_boundary(buffer, offset);
    const size_t start = tb_edit_buffer_line_start(buffer, tb_edit_buffer_line_of(buffer, offset));
    return tb_cells_of_text(buffer->bytes + start, offset - start);
}

/* ---------------------------------------------------------------------------
 * Applying an edit.
 * ------------------------------------------------------------------------- */

/* Replace `removed` bytes at `at` with `inserted`, with nothing recorded. */
static void tb_edit_splice(tb_edit_buffer *buffer, size_t at, size_t removed, const char *inserted,
                           size_t inserted_length)
{
    const size_t tail = buffer->length - at - removed;
    const size_t length = buffer->length - removed + inserted_length;
    tb_edit_reserve(buffer, length);
    memmove(buffer->bytes + at + inserted_length, buffer->bytes + at + removed, tail);
    if (inserted_length > 0)
    {
        memcpy(buffer->bytes + at, inserted, inserted_length);
    }
    buffer->length = length;
    buffer->bytes[length] = '\0';
    tb_edit_update_lines(buffer, at, removed, inserted_length);

    const size_t unchanged_tail = length - at - inserted_length;
    buffer->prefix = at < buffer->prefix ? at : buffer->prefix;
    buffer->suffix = unchanged_tail < buffer->suffix ? unchanged_tail : buffer->suffix;
    buffer->dirty = true;
}

/* Whether a record of typing ends a run that later typing may join: it
 * does not end in a space or a line feed. */
static bool tb_edit_typing_continues(const tb_edit_record *record)
{
    if (record->inserted == 0)
    {
        return false;
    }
    const char last = record->bytes[record->removed + record->inserted - 1u];
    return last != ' ' && last != '\t' && last != '\n';
}

/* Join an edit to the last record when it continues it: typing after
 * typing, or a deletion after one the same way. */
static bool tb_edit_join(tb_edit_buffer *buffer, tb_edit_kind kind, size_t at,
                         const char *removed_bytes, size_t removed, const char *inserted,
                         size_t inserted_length, size_t cursor_before, size_t cursor_after)
{
    const size_t count = tb_array_length(buffer->undo);
    if (count == 0 || buffer->last_kind != kind)
    {
        return false;
    }
    tb_edit_record *last = TB_ARRAY_AT(buffer->undo, tb_edit_record, count - 1u);
    if (last->cursor_after != cursor_before)
    {
        return false;
    }
    const size_t old_size = last->removed + last->inserted;
    if (kind == TB_EDIT_KIND_TYPED && removed == 0 && last->removed == 0 &&
        at == last->at + last->inserted && tb_edit_typing_continues(last))
    {
        last->bytes = (char *)tb_allocator_realloc(&buffer->allocator, last->bytes, old_size,
                                                   old_size + inserted_length, 1);
        memcpy(last->bytes + old_size, inserted, inserted_length);
        last->inserted += inserted_length;
        last->cursor_after = cursor_after;
        return true;
    }
    if (kind == TB_EDIT_KIND_DELETED_BACKWARD && inserted_length == 0 && last->inserted == 0 &&
        at + removed == last->at)
    {
        last->bytes = (char *)tb_allocator_realloc(&buffer->allocator, last->bytes, old_size,
                                                   old_size + removed, 1);
        memmove(last->bytes + removed, last->bytes, old_size);
        memcpy(last->bytes, removed_bytes, removed);
        last->removed += removed;
        last->at = at;
        last->cursor_after = cursor_after;
        return true;
    }
    if (kind == TB_EDIT_KIND_DELETED_FORWARD && inserted_length == 0 && last->inserted == 0 &&
        at == last->at)
    {
        last->bytes = (char *)tb_allocator_realloc(&buffer->allocator, last->bytes, old_size,
                                                   old_size + removed, 1);
        memcpy(last->bytes + old_size, removed_bytes, removed);
        last->removed += removed;
        last->cursor_after = cursor_after;
        return true;
    }
    return false;
}

/* Let go of the oldest steps beyond the limit. */
static void tb_edit_trim_undo(tb_edit_buffer *buffer)
{
    while (buffer->undo_steps > buffer->undo_limit)
    {
        const size_t count = tb_array_length(buffer->undo);
        size_t end = 1;
        while (end < count && !TB_ARRAY_AT(buffer->undo, tb_edit_record, end)->starts_step)
        {
            end++;
        }
        for (size_t index = 0; index < end; index++)
        {
            tb_edit_free_record(buffer, TB_ARRAY_AT(buffer->undo, tb_edit_record, index));
        }
        tb_edit_record *data = TB_ARRAY_DATA(buffer->undo, tb_edit_record);
        memmove(data, data + end, (count - end) * sizeof(tb_edit_record));
        tb_array_resize(buffer->undo, count - end);
        buffer->undo_steps--;
    }
}

/* Make an edit, record it for undo, and put the cursor where it goes. */
static void tb_edit_apply(tb_edit_buffer *buffer, tb_edit_kind kind, size_t at, size_t removed,
                          const char *inserted, size_t inserted_length, size_t cursor_after)
{
    const size_t cursor_before = buffer->cursor;
    char *removed_bytes = tb_edit_copy(&buffer->allocator, buffer->bytes + at, removed);

    tb_edit_splice(buffer, at, removed, inserted, inserted_length);
    buffer->cursor = cursor_after;
    buffer->goal_known = false;
    tb_edit_clear_records(buffer, buffer->redo);

    if (tb_edit_join(buffer, kind, at, removed_bytes, removed, inserted, inserted_length,
                     cursor_before, cursor_after))
    {
        tb_edit_free(&buffer->allocator, removed_bytes, removed);
        buffer->last_kind = kind;
        return;
    }
    tb_edit_record record = {0};
    record.at = at;
    record.removed = removed;
    record.inserted = inserted_length;
    record.cursor_before = cursor_before;
    record.cursor_after = cursor_after;
    record.bytes = NULL;
    if (removed + inserted_length > 0)
    {
        record.bytes = (char *)tb_allocator_alloc(&buffer->allocator, removed + inserted_length, 1);
        if (removed > 0)
        {
            memcpy(record.bytes, removed_bytes, removed);
        }
        if (inserted_length > 0)
        {
            memcpy(record.bytes + removed, inserted, inserted_length);
        }
    }
    tb_edit_free(&buffer->allocator, removed_bytes, removed);
    record.starts_step = buffer->group_depth == 0 || !buffer->group_recorded;
    if (buffer->group_depth > 0)
    {
        buffer->group_recorded = true;
    }
    TB_ARRAY_PUSH(buffer->undo, tb_edit_record, record);
    if (record.starts_step)
    {
        buffer->undo_steps++;
        tb_edit_trim_undo(buffer);
    }
    buffer->last_kind = kind;
}

/* A move, or any call that ends a run: nothing joins what came before. */
static void tb_edit_moved(tb_edit_buffer *buffer)
{
    buffer->last_kind = TB_EDIT_KIND_NONE;
    buffer->goal_known = false;
}

/* Whether a text may go into the buffer in place of `removed` bytes. */
static tb_edit_result tb_edit_check(const tb_edit_buffer *buffer, tb_text text, size_t removed)
{
    size_t error = 0;
    if (text.length > 0 && !tb_utf8_validate(text.bytes, text.length, &error))
    {
        return TB_EDIT_INVALID_UTF8;
    }
    const size_t kept = buffer->length - removed;
    if (text.length > buffer->max_length || kept > buffer->max_length - text.length)
    {
        return TB_EDIT_TOO_LONG;
    }
    return TB_EDIT_OK;
}

/* Where the cursor goes when a range is replaced: before it, it stays;
 * after it, it moves with the text; in it, it goes to the new text's end. */
static size_t tb_edit_cursor_after(size_t cursor, size_t begin, size_t end, size_t inserted)
{
    if (cursor < begin)
    {
        return cursor;
    }
    if (cursor > end)
    {
        return cursor - (end - begin) + inserted;
    }
    return begin + inserted;
}

/* ---------------------------------------------------------------------------
 * Boundaries.
 * ------------------------------------------------------------------------- */

static size_t tb_edit_next_character(const tb_edit_buffer *buffer, size_t offset)
{
    size_t next = offset;
    (void)tb_cells_next_grapheme(buffer->bytes, buffer->length, offset, &next);
    return next;
}

/* Graphemes are found by scanning forward from a boundary, and a line's
 * start is one, since a line feed always ends a grapheme: the scan starts at
 * the line of the character before, so that a step back costs that line and
 * not the whole text. */
static size_t tb_edit_previous_character(const tb_edit_buffer *buffer, size_t offset)
{
    if (offset == 0)
    {
        return 0;
    }
    const size_t start =
        tb_edit_buffer_line_start(buffer, tb_edit_buffer_line_of(buffer, offset - 1u));
    return start + tb_cells_previous_grapheme(buffer->bytes + start, buffer->length - start,
                                              offset - start);
}

static uint32_t tb_edit_scalar_at(const tb_edit_buffer *buffer, size_t offset)
{
    uint32_t scalar = 0;
    size_t next = 0;
    if (!tb_utf8_decode(buffer->bytes, buffer->length, offset, &scalar, &next))
    {
        return 0xFFFDu;
    }
    return scalar;
}

static bool tb_edit_is_word(const tb_edit_buffer *buffer, size_t offset, tb_edit_unit unit)
{
    const uint32_t scalar = tb_edit_scalar_at(buffer, offset);
    if (unit == TB_EDIT_SPACED_WORD)
    {
        return scalar != ' ' && scalar != '\t' && scalar != '\n' && scalar != '\r';
    }
    return tb_unicode_is_word(scalar);
}

static size_t tb_edit_word_backward(const tb_edit_buffer *buffer, size_t offset, tb_edit_unit unit)
{
    while (offset > 0)
    {
        const size_t previous = tb_edit_previous_character(buffer, offset);
        if (tb_edit_is_word(buffer, previous, unit))
        {
            break;
        }
        offset = previous;
    }
    while (offset > 0)
    {
        const size_t previous = tb_edit_previous_character(buffer, offset);
        if (!tb_edit_is_word(buffer, previous, unit))
        {
            break;
        }
        offset = previous;
    }
    return offset;
}

static size_t tb_edit_word_forward(const tb_edit_buffer *buffer, size_t offset, tb_edit_unit unit)
{
    while (offset < buffer->length && !tb_edit_is_word(buffer, offset, unit))
    {
        offset = tb_edit_next_character(buffer, offset);
    }
    while (offset < buffer->length && tb_edit_is_word(buffer, offset, unit))
    {
        offset = tb_edit_next_character(buffer, offset);
    }
    return offset;
}

size_t tb_edit_buffer_boundary(const tb_edit_buffer *buffer, size_t offset, tb_edit_unit unit,
                               tb_edit_direction direction)
{
    TB_ASSERT(buffer != NULL);
    tb_edit_require_boundary(buffer, offset);
    const bool forward = direction == TB_EDIT_FORWARD;
    switch (unit)
    {
    case TB_EDIT_CHARACTER:
        return forward ? tb_edit_next_character(buffer, offset)
                       : tb_edit_previous_character(buffer, offset);
    case TB_EDIT_CODE_POINT: {
        uint32_t scalar = 0;
        size_t other = offset;
        if (forward)
        {
            (void)tb_utf8_decode(buffer->bytes, buffer->length, offset, &scalar, &other);
        }
        else if (offset > 0)
        {
            (void)tb_utf8_previous(buffer->bytes, buffer->length, offset, &scalar, &other);
        }
        return other;
    }
    case TB_EDIT_WORD:
    case TB_EDIT_SPACED_WORD:
        return forward ? tb_edit_word_forward(buffer, offset, unit)
                       : tb_edit_word_backward(buffer, offset, unit);
    case TB_EDIT_LINE: {
        const size_t line = tb_edit_buffer_line_of(buffer, offset);
        return forward ? tb_edit_buffer_line_end(buffer, line)
                       : tb_edit_buffer_line_start(buffer, line);
    }
    case TB_EDIT_BUFFER:
        return forward ? buffer->length : 0;
    }
    return offset;
}

/* ---------------------------------------------------------------------------
 * Moving.
 * ------------------------------------------------------------------------- */

void tb_edit_buffer_set_cursor(tb_edit_buffer *buffer, size_t offset)
{
    TB_ASSERT(buffer != NULL);
    tb_edit_require_boundary(buffer, offset);
    buffer->cursor = offset;
    tb_edit_moved(buffer);
}

bool tb_edit_buffer_move(tb_edit_buffer *buffer, tb_edit_unit unit, tb_edit_direction direction)
{
    TB_ASSERT(buffer != NULL);
    const size_t target = tb_edit_buffer_boundary(buffer, buffer->cursor, unit, direction);
    const bool moved = target != buffer->cursor;
    buffer->cursor = target;
    tb_edit_moved(buffer);
    return moved;
}

bool tb_edit_buffer_move_line(tb_edit_buffer *buffer, tb_edit_direction direction)
{
    TB_ASSERT(buffer != NULL);
    const size_t line = tb_edit_buffer_line_of(buffer, buffer->cursor);
    const size_t count = tb_edit_buffer_line_count(buffer);
    const bool forward = direction == TB_EDIT_FORWARD;
    if ((forward && line + 1u >= count) || (!forward && line == 0))
    {
        /* Nothing moved: the column a run of these keeps is kept too. */
        return false;
    }
    const size_t goal =
        buffer->goal_known ? buffer->goal_column : tb_edit_buffer_column(buffer, buffer->cursor);
    const size_t target = forward ? line + 1u : line - 1u;
    const size_t end = tb_edit_buffer_line_end(buffer, target);
    size_t offset = tb_edit_buffer_line_start(buffer, target);
    size_t column = 0;
    while (offset < end)
    {
        size_t next = offset;
        const unsigned cells = tb_cells_next_grapheme(buffer->bytes, end, offset, &next);
        if (column + cells > goal)
        {
            break;
        }
        column += cells;
        offset = next;
    }
    buffer->cursor = offset;
    buffer->last_kind = TB_EDIT_KIND_NONE;
    buffer->goal_known = true;
    buffer->goal_column = goal;
    return true;
}

/* ---------------------------------------------------------------------------
 * Editing.
 * ------------------------------------------------------------------------- */

tb_edit_result tb_edit_buffer_insert(tb_edit_buffer *buffer, tb_text text)
{
    TB_ASSERT(buffer != NULL);
    const tb_edit_result checked = tb_edit_check(buffer, text, 0);
    if (checked != TB_EDIT_OK)
    {
        return checked;
    }
    if (text.length == 0)
    {
        return TB_EDIT_OK;
    }
    const size_t at = buffer->cursor;
    tb_edit_apply(buffer, TB_EDIT_KIND_TYPED, at, 0, text.bytes, text.length, at + text.length);
    return TB_EDIT_OK;
}

tb_edit_result tb_edit_buffer_overwrite(tb_edit_buffer *buffer, tb_text text)
{
    TB_ASSERT(buffer != NULL);
    size_t error = 0;
    if (text.length > 0 && !tb_utf8_validate(text.bytes, text.length, &error))
    {
        return TB_EDIT_INVALID_UTF8;
    }
    /* A character of the text for each one replaced, up to the line's end. */
    const size_t at = buffer->cursor;
    size_t end = at;
    size_t offset = 0;
    while (offset < text.length)
    {
        size_t next = offset;
        (void)tb_cells_next_grapheme(text.bytes, text.length, offset, &next);
        offset = next;
        if (end < buffer->length && buffer->bytes[end] != '\n')
        {
            end = tb_edit_next_character(buffer, end);
        }
    }
    const tb_edit_result checked = tb_edit_check(buffer, text, end - at);
    if (checked != TB_EDIT_OK)
    {
        return checked;
    }
    if (text.length == 0)
    {
        return TB_EDIT_OK;
    }
    tb_edit_apply(buffer, TB_EDIT_KIND_NONE, at, end - at, text.bytes, text.length,
                  at + text.length);
    return TB_EDIT_OK;
}

tb_edit_result tb_edit_buffer_replace(tb_edit_buffer *buffer, size_t begin, size_t end,
                                      tb_text text)
{
    TB_ASSERT(buffer != NULL);
    tb_edit_require_range(buffer, begin, end);
    const tb_edit_result checked = tb_edit_check(buffer, text, end - begin);
    if (checked != TB_EDIT_OK)
    {
        return checked;
    }
    if (begin == end && text.length == 0)
    {
        tb_edit_moved(buffer);
        return TB_EDIT_OK;
    }
    const size_t cursor = tb_edit_cursor_after(buffer->cursor, begin, end, text.length);
    tb_edit_apply(buffer, TB_EDIT_KIND_NONE, begin, end - begin, text.bytes, text.length, cursor);
    return TB_EDIT_OK;
}

tb_edit_result tb_edit_buffer_set_text(tb_edit_buffer *buffer, tb_text text)
{
    TB_ASSERT(buffer != NULL);
    const tb_edit_result checked = tb_edit_check(buffer, text, buffer->length);
    if (checked != TB_EDIT_OK)
    {
        return checked;
    }
    if (buffer->length == 0 && text.length == 0)
    {
        tb_edit_moved(buffer);
        return TB_EDIT_OK;
    }
    tb_edit_apply(buffer, TB_EDIT_KIND_NONE, 0, buffer->length, text.bytes, text.length,
                  text.length);
    return TB_EDIT_OK;
}

void tb_edit_buffer_clear(tb_edit_buffer *buffer)
{
    TB_ASSERT(buffer != NULL);
    if (buffer->length > 0)
    {
        tb_edit_splice(buffer, 0, buffer->length, NULL, 0);
    }
    buffer->cursor = 0;
    tb_edit_clear_records(buffer, buffer->undo);
    tb_edit_clear_records(buffer, buffer->redo);
    buffer->undo_steps = 0;
    buffer->group_recorded = false;
    tb_edit_moved(buffer);
}

bool tb_edit_buffer_delete(tb_edit_buffer *buffer, tb_edit_unit unit, tb_edit_direction direction)
{
    TB_ASSERT(buffer != NULL);
    const size_t cursor = buffer->cursor;
    const size_t target = tb_edit_buffer_boundary(buffer, cursor, unit, direction);
    if (target == cursor)
    {
        tb_edit_moved(buffer);
        return false;
    }
    const bool forward = direction == TB_EDIT_FORWARD;
    const size_t begin = forward ? cursor : target;
    const size_t end = forward ? target : cursor;
    tb_edit_apply(buffer, forward ? TB_EDIT_KIND_DELETED_FORWARD : TB_EDIT_KIND_DELETED_BACKWARD,
                  begin, end - begin, NULL, 0, begin);
    return true;
}

/* ---------------------------------------------------------------------------
 * The kill ring.
 * ------------------------------------------------------------------------- */

static tb_edit_kill *tb_edit_newest_kill(const tb_edit_buffer *buffer)
{
    return TB_ARRAY_AT(buffer->kills, tb_edit_kill, tb_array_length(buffer->kills) - 1u);
}

/* Keep a text as the newest kill, or, `joined`, join it to the newest:
 * before it when `before`. */
static void tb_edit_keep(tb_edit_buffer *buffer, const char *bytes, size_t length, bool joined,
                         bool before)
{
    if (joined && tb_array_length(buffer->kills) > 0)
    {
        tb_edit_kill *kill = tb_edit_newest_kill(buffer);
        char *grown = (char *)tb_allocator_alloc(&buffer->allocator, kill->length + length, 1);
        if (before)
        {
            memcpy(grown, bytes, length);
            memcpy(grown + length, kill->bytes, kill->length);
        }
        else
        {
            memcpy(grown, kill->bytes, kill->length);
            memcpy(grown + kill->length, bytes, length);
        }
        tb_edit_free(&buffer->allocator, kill->bytes, kill->length);
        kill->bytes = grown;
        kill->length += length;
        return;
    }
    tb_edit_kill kill = {0};
    kill.bytes = tb_edit_copy(&buffer->allocator, bytes, length);
    kill.length = length;
    TB_ARRAY_PUSH(buffer->kills, tb_edit_kill, kill);
    if (tb_array_length(buffer->kills) > buffer->kill_ring_size)
    {
        tb_edit_kill oldest = {0};
        tb_array_remove(buffer->kills, 0, &oldest);
        tb_edit_free(&buffer->allocator, oldest.bytes, oldest.length);
    }
}

bool tb_edit_buffer_kill_range(tb_edit_buffer *buffer, size_t begin, size_t end)
{
    TB_ASSERT(buffer != NULL);
    tb_edit_require_range(buffer, begin, end);
    const bool joined = buffer->last_kind == TB_EDIT_KIND_KILLED;
    if (begin == end)
    {
        /* Killing nothing still keeps a run of kills going. */
        buffer->goal_known = false;
        buffer->last_kind = joined ? TB_EDIT_KIND_KILLED : TB_EDIT_KIND_NONE;
        return false;
    }
    const bool before = end == buffer->cursor;
    tb_edit_keep(buffer, buffer->bytes + begin, end - begin, joined, before);
    const size_t cursor = tb_edit_cursor_after(buffer->cursor, begin, end, 0);
    tb_edit_apply(buffer, TB_EDIT_KIND_KILLED, begin, end - begin, NULL, 0, cursor);
    return true;
}

bool tb_edit_buffer_kill(tb_edit_buffer *buffer, tb_edit_unit unit, tb_edit_direction direction)
{
    TB_ASSERT(buffer != NULL);
    const size_t cursor = buffer->cursor;
    size_t target = tb_edit_buffer_boundary(buffer, cursor, unit, direction);
    /* At a line's end, killing to the end of the line takes the line feed,
     * as Emacs's does, so that killing again joins the lines. */
    if (unit == TB_EDIT_LINE && direction == TB_EDIT_FORWARD && target == cursor &&
        cursor < buffer->length)
    {
        target = cursor + 1u;
    }
    if (direction == TB_EDIT_FORWARD)
    {
        return tb_edit_buffer_kill_range(buffer, cursor, target);
    }
    return tb_edit_buffer_kill_range(buffer, target, cursor);
}

bool tb_edit_buffer_copy(tb_edit_buffer *buffer, size_t begin, size_t end)
{
    TB_ASSERT(buffer != NULL);
    tb_edit_require_range(buffer, begin, end);
    tb_edit_moved(buffer);
    if (begin == end)
    {
        return false;
    }
    tb_edit_keep(buffer, buffer->bytes + begin, end - begin, false, false);
    return true;
}

size_t tb_edit_buffer_kill_count(const tb_edit_buffer *buffer)
{
    TB_ASSERT(buffer != NULL);
    return tb_array_length(buffer->kills);
}

tb_text tb_edit_buffer_kill_at(const tb_edit_buffer *buffer, size_t index)
{
    TB_ASSERT(buffer != NULL && index < tb_array_length(buffer->kills));
    const tb_edit_kill *kill =
        TB_ARRAY_AT(buffer->kills, tb_edit_kill, tb_array_length(buffer->kills) - 1u - index);
    return tb_text_make(kill->bytes, kill->length);
}

bool tb_edit_buffer_yank(tb_edit_buffer *buffer)
{
    TB_ASSERT(buffer != NULL);
    if (tb_array_length(buffer->kills) == 0)
    {
        tb_edit_moved(buffer);
        return false;
    }
    const tb_text kill = tb_edit_buffer_kill_at(buffer, 0);
    const size_t at = buffer->cursor;
    tb_edit_apply(buffer, TB_EDIT_KIND_YANKED, at, 0, kill.bytes, kill.length, at + kill.length);
    buffer->yank_begin = at;
    buffer->yank_end = at + kill.length;
    buffer->yank_index = 0;
    return true;
}

bool tb_edit_buffer_yank_pop(tb_edit_buffer *buffer)
{
    TB_ASSERT(buffer != NULL);
    const size_t count = tb_array_length(buffer->kills);
    if (buffer->last_kind != TB_EDIT_KIND_YANKED || count < 2u)
    {
        return false;
    }
    buffer->yank_index = (buffer->yank_index + 1u) % count;
    const tb_text kill = tb_edit_buffer_kill_at(buffer, buffer->yank_index);
    const size_t begin = buffer->yank_begin;
    /* The kill is the ring's, which the edit does not touch. */
    tb_edit_apply(buffer, TB_EDIT_KIND_YANKED, begin, buffer->yank_end - begin, kill.bytes,
                  kill.length, begin + kill.length);
    buffer->yank_end = begin + kill.length;
    return true;
}

/* ---------------------------------------------------------------------------
 * Undo and redo.
 * ------------------------------------------------------------------------- */

void tb_edit_buffer_seal(tb_edit_buffer *buffer)
{
    TB_ASSERT(buffer != NULL);
    buffer->last_kind = TB_EDIT_KIND_NONE;
}

void tb_edit_buffer_begin_group(tb_edit_buffer *buffer)
{
    TB_ASSERT(buffer != NULL);
    if (buffer->group_depth == 0)
    {
        buffer->group_recorded = false;
    }
    buffer->group_depth++;
    buffer->last_kind = TB_EDIT_KIND_NONE;
}

void tb_edit_buffer_end_group(tb_edit_buffer *buffer)
{
    TB_ASSERT(buffer != NULL);
    TB_ASSERT_MSG(buffer->group_depth > 0, "an edit buffer's group ends after it begins");
    buffer->group_depth--;
    buffer->last_kind = TB_EDIT_KIND_NONE;
}

/* Move a step's records from one list to the other, applying each the way
 * the move goes: undo takes the last step's records back, the newest
 * first; redo makes them again, the oldest first. */
bool tb_edit_buffer_undo(tb_edit_buffer *buffer)
{
    TB_ASSERT(buffer != NULL);
    if (tb_array_length(buffer->undo) == 0)
    {
        tb_edit_moved(buffer);
        return false;
    }
    bool step_started = false;
    while (!step_started)
    {
        tb_edit_record record = {0};
        tb_array_pop(buffer->undo, &record);
        tb_edit_splice(buffer, record.at, record.inserted, record.bytes, record.removed);
        buffer->cursor = record.cursor_before;
        step_started = record.starts_step;
        TB_ARRAY_PUSH(buffer->redo, tb_edit_record, record);
    }
    buffer->undo_steps--;
    tb_edit_moved(buffer);
    return true;
}

bool tb_edit_buffer_redo(tb_edit_buffer *buffer)
{
    TB_ASSERT(buffer != NULL);
    if (tb_array_length(buffer->redo) == 0)
    {
        tb_edit_moved(buffer);
        return false;
    }
    for (;;)
    {
        tb_edit_record record = {0};
        tb_array_pop(buffer->redo, &record);
        tb_edit_splice(buffer, record.at, record.removed, record.bytes + record.removed,
                       record.inserted);
        buffer->cursor = record.cursor_after;
        TB_ARRAY_PUSH(buffer->undo, tb_edit_record, record);
        const size_t left = tb_array_length(buffer->redo);
        if (left == 0 || TB_ARRAY_AT(buffer->redo, tb_edit_record, left - 1u)->starts_step)
        {
            break;
        }
    }
    buffer->undo_steps++;
    tb_edit_moved(buffer);
    return true;
}

/* ---------------------------------------------------------------------------
 * Drawing.
 * ------------------------------------------------------------------------- */

void tb_edit_buffer_take_change(tb_edit_buffer *buffer, tb_edit_change *change)
{
    TB_ASSERT(buffer != NULL && change != NULL);
    const size_t length = buffer->length;
    const size_t old_length = buffer->snapshot_length;
    const size_t shorter = length < old_length ? length : old_length;
    size_t prefix = buffer->dirty ? buffer->prefix : shorter;
    prefix = prefix < shorter ? prefix : shorter;
    size_t suffix = buffer->dirty ? buffer->suffix : 0;
    suffix = suffix < shorter - prefix ? suffix : shorter - prefix;

    *change = TB_LITERAL(tb_edit_change){0};
    change->begin = prefix;
    change->old_end = old_length - suffix;
    change->new_end = length - suffix;
    change->changed = change->old_end != prefix || change->new_end != prefix;
    if (!change->changed)
    {
        change->begin = length;
        change->old_end = length;
        change->new_end = length;
    }
    change->first_line = tb_edit_buffer_line_of(buffer, change->begin);
    change->cursor_moved = buffer->cursor != buffer->snapshot_cursor;
    change->lines_changed = tb_edit_buffer_line_count(buffer) != buffer->snapshot_lines;

    buffer->snapshot_length = length;
    buffer->snapshot_cursor = buffer->cursor;
    buffer->snapshot_lines = tb_edit_buffer_line_count(buffer);
    buffer->prefix = SIZE_MAX;
    buffer->suffix = SIZE_MAX;
    buffer->dirty = false;
}

void tb_edit_buffer_set_highlighter(tb_edit_buffer *buffer, tb_edit_highlighter *highlighter,
                                    void *user)
{
    TB_ASSERT(buffer != NULL);
    buffer->highlighter = highlighter;
    buffer->highlight_user = user;
}

size_t tb_edit_buffer_styles(const tb_edit_buffer *buffer, size_t begin, size_t end,
                             tb_edit_span *spans, size_t capacity)
{
    TB_ASSERT(buffer != NULL && (spans != NULL || capacity == 0));
    tb_edit_require_range(buffer, begin, end);
    if (buffer->highlighter == NULL || capacity == 0)
    {
        return 0;
    }
    size_t written = buffer->highlighter(tb_edit_buffer_text(buffer), begin, end, spans, capacity,
                                         buffer->highlight_user);
    written = written < capacity ? written : capacity;
    size_t kept = 0;
    size_t last_end = begin;
    for (size_t index = 0; index < written; index++)
    {
        const tb_edit_span span = spans[index];
        const size_t first = span.begin > begin ? span.begin : begin;
        const size_t past = span.end < end ? span.end : end;
        if (first >= past || first < last_end || !tb_edit_buffer_is_boundary(buffer, first) ||
            !tb_edit_buffer_is_boundary(buffer, past))
        {
            continue;
        }
        spans[kept].begin = first;
        spans[kept].end = past;
        spans[kept].style = span.style;
        kept++;
        last_end = past;
    }
    return kept;
}

const char *tb_edit_result_name(tb_edit_result result)
{
    switch (result)
    {
    case TB_EDIT_OK:
        return "ok";
    case TB_EDIT_INVALID_UTF8:
        return "invalid UTF-8";
    case TB_EDIT_TOO_LONG:
        return "too long";
    }
    return "unknown result";
}
