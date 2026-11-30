/* The line editor of badger/line_editor.h: a line of UTF-8 edited in place,
 * drawn after its prompt on one row of the terminal, scrolled sideways when
 * it is wider than the row, and redrawn whole, in one write, after every
 * key. */
#include "badger/line_editor.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/cells.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/str.h"
#include "badger/utf8.h"

#include <stdio.h>
#include <string.h>

/* The history's capacity when the options give none. */
#define TB_LINE_DEFAULT_HISTORY 1000u

/* Bytes read at a time by a plain read. */
#define TB_LINE_PLAIN_CHUNK 512u

/* The most a history file may hold. */
#define TB_LINE_HISTORY_FILE_LIMIT ((size_t)64 * 1024 * 1024)

/* The prompt of a history search, around what is searched for. */
#define TB_LINE_SEARCH_PROMPT "(reverse-i-search)`"
#define TB_LINE_FAILED_SEARCH_PROMPT "(failed reverse-i-search)`"
#define TB_LINE_SEARCH_PROMPT_END "': "

#define TB_LINE_ESCAPE 0x1Bu

struct tb_line_completions
{
    const tb_allocator *allocator;
    tb_array *candidates; /* char *, from the allocator */
    size_t start;
    size_t cursor;
};

struct tb_line_editor
{
    tb_allocator allocator;
    size_t history_capacity;
    tb_line_completion_function *complete;
    void *complete_context;
    tb_array *history; /* char *, the oldest first */
    tb_array *line;    /* char: the line, with no terminator while it is edited */
    tb_array *cut;     /* char: what was cut last */
    tb_array *saved;   /* char: the new line, while the history is recalled */
    tb_array *output;  /* char: what the next write writes */
    tb_array *query;   /* char: what a history search looks for */
    tb_array *plain;   /* char: bytes a plain read read past its line */
    bool plain_ended;
};

/* What a key did. */
typedef enum tb_line_outcome
{
    TB_LINE_OUTCOME_EDIT,
    TB_LINE_OUTCOME_ACCEPT,
    TB_LINE_OUTCOME_INTERRUPT,
    TB_LINE_OUTCOME_END
} tb_line_outcome;

/* One read of a line from a terminal. */
typedef struct tb_line_session
{
    tb_line_editor *editor;
    tb_terminal *terminal;
    const char *prompt;
    size_t prompt_length;
    size_t prompt_cells;
    tb_terminal_size size;
    size_t cursor;        /* A byte offset of the line, at a grapheme's start. */
    size_t scroll;        /* The byte offset of the first grapheme shown. */
    size_t history_index; /* The history's count while the new line is edited. */
    bool cutting;         /* The last key cut, so a cut now joins it. */
    bool tabbed;          /* The last key was a Tab that completed nothing. */
    /* A history search: the match's line and where the query is in it, and
     * the line and cursor from before the search. */
    bool searching;
    bool search_failed;
    size_t search_index;
    size_t search_offset;
    size_t original_cursor;
    tb_array *original; /* char */
} tb_line_session;

/* ---------------------------------------------------------------------------
 * The editor.
 * ------------------------------------------------------------------------- */

void tb_line_editor_create(const tb_line_editor_options *options, tb_line_editor **editor)
{
    const tb_line_editor_options defaults = {0};
    const tb_line_editor_options *chosen = options != NULL ? options : &defaults;
    const tb_allocator allocator = tb_allocator_resolve(chosen->allocator);

    TB_ASSERT(editor != NULL);
    tb_line_editor *made = TB_ALLOCATOR_NEW(&allocator, tb_line_editor);
    made->allocator = allocator;
    made->history_capacity =
        chosen->history_capacity > 0 ? chosen->history_capacity : TB_LINE_DEFAULT_HISTORY;
    made->complete = chosen->complete;
    made->complete_context = chosen->complete_context;
    made->history = TB_ARRAY_CREATE(&made->allocator, char *);
    made->line = TB_ARRAY_CREATE(&made->allocator, char);
    made->cut = TB_ARRAY_CREATE(&made->allocator, char);
    made->saved = TB_ARRAY_CREATE(&made->allocator, char);
    made->output = TB_ARRAY_CREATE(&made->allocator, char);
    made->query = TB_ARRAY_CREATE(&made->allocator, char);
    made->plain = TB_ARRAY_CREATE(&made->allocator, char);
    *editor = made;
}

void tb_line_editor_destroy(tb_line_editor *editor)
{
    if (editor == NULL)
    {
        return;
    }
    tb_line_editor_clear_history(editor);
    tb_array_destroy(editor->history);
    tb_array_destroy(editor->line);
    tb_array_destroy(editor->cut);
    tb_array_destroy(editor->saved);
    tb_array_destroy(editor->output);
    tb_array_destroy(editor->query);
    tb_array_destroy(editor->plain);
    const tb_allocator allocator = editor->allocator;
    TB_ALLOCATOR_DELETE(&allocator, tb_line_editor, editor);
}

/* Where an array of no storage points: an empty text, so that offsets from
 * it and copies of no bytes are made on a real address, never on NULL. */
static char tb_line_nothing[1];

static char *tb_line_bytes(const tb_array *text)
{
    char *data = TB_ARRAY_DATA(text, char);
    return data != NULL ? data : tb_line_nothing;
}

static void tb_line_set(tb_array *text, const char *bytes, size_t length)
{
    tb_array_clear(text);
    if (length > 0)
    {
        tb_array_append(text, bytes, length);
    }
}

static void tb_line_insert(tb_array *text, size_t at, const char *bytes, size_t length)
{
    const size_t old_length = tb_array_length(text);
    TB_ASSERT(at <= old_length);
    if (length == 0)
    {
        return;
    }
    tb_array_resize(text, old_length + length);
    char *data = tb_line_bytes(text);
    memmove(data + at + length, data + at, old_length - at);
    memcpy(data + at, bytes, length);
}

static void tb_line_remove(tb_array *text, size_t start, size_t end)
{
    const size_t length = tb_array_length(text);
    TB_ASSERT(start <= end && end <= length);
    char *data = tb_line_bytes(text);
    memmove(data + start, data + end, length - end);
    tb_array_resize(text, length - (end - start));
}

/* The line, terminated, for a caller that reads it as a string: the
 * terminator is past its length. */
static const char *tb_line_terminated(tb_array *text)
{
    const size_t length = tb_array_length(text);
    TB_ARRAY_PUSH(text, char, '\0');
    tb_array_resize(text, length);
    return tb_line_bytes(text);
}

static void tb_line_put(tb_array *output, const char *bytes, size_t length)
{
    if (length > 0)
    {
        tb_array_append(output, bytes, length);
    }
}

static void tb_line_put_string(tb_array *output, const char *text)
{
    tb_line_put(output, text, tb_str_length(text));
}

/* ---------------------------------------------------------------------------
 * The history.
 * ------------------------------------------------------------------------- */

void tb_line_editor_add_history(tb_line_editor *editor, const char *line)
{
    TB_ASSERT(editor != NULL && line != NULL);
    const size_t length = tb_str_find_any(line, 0, TB_STR_END, "\r\n");
    const size_t kept = length == TB_STR_NOT_FOUND ? tb_str_length(line) : length;
    const size_t count = tb_array_length(editor->history);
    if (kept == 0)
    {
        return;
    }
    if (count > 0)
    {
        const char *last = *TB_ARRAY_AT(editor->history, char *, count - 1u);
        if (tb_str_length(last) == kept && memcmp(last, line, kept) == 0)
        {
            return;
        }
    }
    if (count == editor->history_capacity)
    {
        char *oldest = NULL;
        tb_array_remove(editor->history, 0, &oldest);
        tb_str_free(&editor->allocator, oldest);
    }
    char *copy = tb_str_sub(&editor->allocator, line, 0, kept);
    TB_ARRAY_PUSH(editor->history, char *, copy);
}

size_t tb_line_editor_history_count(const tb_line_editor *editor)
{
    TB_ASSERT(editor != NULL);
    return tb_array_length(editor->history);
}

const char *tb_line_editor_history_line(const tb_line_editor *editor, size_t index)
{
    TB_ASSERT(editor != NULL && index < tb_array_length(editor->history));
    return *TB_ARRAY_AT(editor->history, char *, index);
}

void tb_line_editor_clear_history(tb_line_editor *editor)
{
    TB_ASSERT(editor != NULL);
    for (size_t index = 0; index < tb_array_length(editor->history); index++)
    {
        tb_str_free(&editor->allocator, *TB_ARRAY_AT(editor->history, char *, index));
    }
    tb_array_clear(editor->history);
}

tb_fs_result tb_line_editor_load_history(tb_line_editor *editor, const char *path)
{
    tb_fs_buffer file = {0};

    TB_ASSERT(editor != NULL && path != NULL);
    const tb_path_view view = {path, tb_str_length(path)};
    const tb_fs_result result =
        tb_fs_read_file(view, &editor->allocator, TB_LINE_HISTORY_FILE_LIMIT, &file);
    if (result != TB_FS_OK)
    {
        return result;
    }
    /* The buffer is terminated, and each line ends at its line feed. */
    const char *text = (const char *)file.data;
    size_t start = 0;
    while (start < file.length)
    {
        tb_line_editor_add_history(editor, text + start);
        const size_t end = tb_str_find_char(text, start, file.length, '\n');
        if (end == TB_STR_NOT_FOUND)
        {
            break;
        }
        start = end + 1u;
    }
    tb_fs_buffer_free(&file);
    return TB_FS_OK;
}

tb_fs_result tb_line_editor_save_history(const tb_line_editor *editor, const char *path)
{
    TB_ASSERT(editor != NULL && path != NULL);
    tb_array *text = TB_ARRAY_CREATE(&editor->allocator, char);
    for (size_t index = 0; index < tb_array_length(editor->history); index++)
    {
        tb_line_put_string(text, *TB_ARRAY_AT(editor->history, char *, index));
        TB_ARRAY_PUSH(text, char, '\n');
    }
    const tb_path_view view = {path, tb_str_length(path)};
    const tb_fs_result result =
        tb_fs_replace_file(view, tb_line_bytes(text), tb_array_length(text));
    tb_array_destroy(text);
    return result;
}

/* ---------------------------------------------------------------------------
 * Drawing.
 * ------------------------------------------------------------------------- */

/* The cells of a prompt: its graphemes', with its CSI sequences, such as
 * SGR's colors, taking none. */
static size_t tb_line_prompt_cells(const char *prompt, size_t length)
{
    size_t cells = 0;
    size_t offset = 0;
    while (offset < length)
    {
        if ((unsigned char)prompt[offset] == TB_LINE_ESCAPE && offset + 1u < length &&
            prompt[offset + 1u] == '[')
        {
            offset += 2u;
            while (offset < length &&
                   ((unsigned char)prompt[offset] < 0x40u || (unsigned char)prompt[offset] > 0x7Eu))
            {
                offset++;
            }
            offset++;
            continue;
        }
        size_t next = 0;
        cells += tb_cells_next_grapheme(prompt, length, offset, &next);
        offset = next;
    }
    return cells;
}

/* The cells between two offsets of the line. */
static size_t tb_line_cells_between(const tb_array *line, size_t start, size_t end)
{
    return tb_cells_of_text(tb_line_bytes(line) + start, end - start);
}

/* Draw the prompt and the part of the line around the cursor, on the row
 * the cursor is on, and put the cursor where it is in the line. */
static tb_terminal_result tb_line_refresh(tb_line_session *session, tb_terminal_error *error)
{
    tb_line_editor *editor = session->editor;
    const tb_array *line = editor->line;
    const char *bytes = tb_line_bytes(line);
    const size_t length = tb_array_length(line);
    tb_array *output = editor->output;
    char prompt[256] = {0};
    const char *shown_prompt = session->prompt;
    size_t shown_length = session->prompt_length;
    size_t prompt_cells = session->prompt_cells;

    if (session->searching)
    {
        shown_length = tb_fmt_buffer(prompt, sizeof(prompt), "%s%.*s%s",
                                     session->search_failed ? TB_LINE_FAILED_SEARCH_PROMPT
                                                            : TB_LINE_SEARCH_PROMPT,
                                     (int)tb_array_length(editor->query),
                                     tb_line_bytes(editor->query), TB_LINE_SEARCH_PROMPT_END);
        shown_length = shown_length < sizeof(prompt) ? shown_length : sizeof(prompt) - 1u;
        shown_prompt = prompt;
        prompt_cells = tb_line_prompt_cells(prompt, shown_length);
    }
    /* The last column is left empty, so that a full row does not wrap. */
    const size_t columns = session->size.columns;
    const size_t room = columns > prompt_cells + 1u ? columns - prompt_cells - 1u : 1u;
    if (session->cursor < session->scroll)
    {
        session->scroll = session->cursor;
    }
    while (tb_line_cells_between(line, session->scroll, session->cursor) > room)
    {
        size_t next = 0;
        (void)tb_cells_next_grapheme(bytes, length, session->scroll, &next);
        session->scroll = next;
    }

    tb_array_clear(output);
    tb_line_put_string(output, "\r");
    tb_line_put(output, shown_prompt, shown_length);
    size_t used = 0;
    size_t offset = session->scroll;
    while (offset < length)
    {
        size_t next = 0;
        const unsigned cells = tb_cells_next_grapheme(bytes, length, offset, &next);
        if (used + cells > room)
        {
            break;
        }
        tb_line_put(output, bytes + offset, next - offset);
        used += cells;
        offset = next;
    }
    tb_line_put_string(output, "\x1b[K\r");
    const size_t column =
        prompt_cells + tb_line_cells_between(line, session->scroll, session->cursor);
    if (column > 0)
    {
        char move[32] = {0};
        const size_t move_length = tb_fmt_buffer(move, sizeof(move), "\x1b[%zuC", column);
        tb_line_put(output, move, move_length);
    }
    return tb_terminal_write(session->terminal, tb_line_bytes(output), tb_array_length(output),
                             error);
}

static tb_terminal_result tb_line_write(tb_line_session *session, const char *text,
                                        tb_terminal_error *error)
{
    return tb_terminal_write(session->terminal, text, tb_str_length(text), error);
}

/* ---------------------------------------------------------------------------
 * Moving and cutting.
 * ------------------------------------------------------------------------- */

static size_t tb_line_next(const tb_line_session *session, size_t offset)
{
    const tb_array *line = session->editor->line;
    size_t next = offset;
    (void)tb_cells_next_grapheme(tb_line_bytes(line), tb_array_length(line), offset, &next);
    return next;
}

static size_t tb_line_previous(const tb_line_session *session, size_t offset)
{
    const tb_array *line = session->editor->line;
    return tb_cells_previous_grapheme(tb_line_bytes(line), tb_array_length(line), offset);
}

/* Whether the grapheme at an offset is of a word: a letter, a digit, or any
 * character beyond ASCII. With `spaces_only`, anything but a space is. */
static bool tb_line_is_word(const tb_line_session *session, size_t offset, bool spaces_only)
{
    const unsigned char byte = (unsigned char)tb_line_bytes(session->editor->line)[offset];
    if (spaces_only)
    {
        return byte != ' ' && byte != '\t';
    }
    return byte >= 0x80u || (byte >= '0' && byte <= '9') || (byte >= 'a' && byte <= 'z') ||
           (byte >= 'A' && byte <= 'Z') || byte == '_';
}

static size_t tb_line_word_start(const tb_line_session *session, size_t offset, bool spaces_only)
{
    while (offset > 0)
    {
        const size_t previous = tb_line_previous(session, offset);
        if (tb_line_is_word(session, previous, spaces_only))
        {
            break;
        }
        offset = previous;
    }
    while (offset > 0)
    {
        const size_t previous = tb_line_previous(session, offset);
        if (!tb_line_is_word(session, previous, spaces_only))
        {
            break;
        }
        offset = previous;
    }
    return offset;
}

static size_t tb_line_word_end(const tb_line_session *session, size_t offset)
{
    const size_t length = tb_array_length(session->editor->line);
    while (offset < length && !tb_line_is_word(session, offset, false))
    {
        offset = tb_line_next(session, offset);
    }
    while (offset < length && tb_line_is_word(session, offset, false))
    {
        offset = tb_line_next(session, offset);
    }
    return offset;
}

/* Cut the bytes from `start` to `end`, joining them to the last cut when
 * the key before cut too: before it when they were before the cursor. */
static void tb_line_cut(tb_line_session *session, size_t start, size_t end)
{
    tb_line_editor *editor = session->editor;
    const char *bytes = tb_line_bytes(editor->line) + start;
    const bool backward = end <= session->cursor;
    if (start == end)
    {
        session->cutting = true;
        return;
    }
    if (!session->cutting)
    {
        tb_array_clear(editor->cut);
    }
    if (backward)
    {
        tb_line_insert(editor->cut, 0, bytes, end - start);
    }
    else
    {
        tb_line_put(editor->cut, bytes, end - start);
    }
    tb_line_remove(editor->line, start, end);
    session->cursor = start;
    session->cutting = true;
}

static void tb_line_delete(tb_line_session *session, size_t start, size_t end)
{
    tb_line_remove(session->editor->line, start, end);
    session->cursor = start;
}

static void tb_line_insert_text(tb_line_session *session, const char *bytes, size_t length)
{
    tb_line_insert(session->editor->line, session->cursor, bytes, length);
    session->cursor += length;
}

/* Swap the characters before and under the cursor, and move past them; at
 * the end, swap the two before it. */
static void tb_line_transpose(tb_line_session *session)
{
    const size_t length = tb_array_length(session->editor->line);
    size_t middle = session->cursor;
    if (middle == length)
    {
        middle = tb_line_previous(session, middle);
    }
    if (middle == 0)
    {
        return;
    }
    const size_t start = tb_line_previous(session, middle);
    const size_t end = tb_line_next(session, middle);
    char swapped[64] = {0};
    if (end - start > sizeof(swapped))
    {
        return;
    }
    const char *bytes = tb_line_bytes(session->editor->line);
    memcpy(swapped, bytes + middle, end - middle);
    memcpy(swapped + (end - middle), bytes + start, middle - start);
    memcpy(tb_line_bytes(session->editor->line) + start, swapped, end - start);
    session->cursor = end;
}

/* ---------------------------------------------------------------------------
 * The history, recalled.
 * ------------------------------------------------------------------------- */

static void tb_line_recall(tb_line_session *session, size_t index)
{
    tb_line_editor *editor = session->editor;
    const size_t count = tb_array_length(editor->history);
    if (session->history_index == count)
    {
        tb_line_set(editor->saved, tb_line_bytes(editor->line), tb_array_length(editor->line));
    }
    session->history_index = index;
    if (index == count)
    {
        tb_line_set(editor->line, tb_line_bytes(editor->saved), tb_array_length(editor->saved));
    }
    else
    {
        const char *entry = *TB_ARRAY_AT(editor->history, char *, index);
        tb_line_set(editor->line, entry, tb_str_length(entry));
    }
    session->cursor = tb_array_length(editor->line);
    session->scroll = 0;
}

/* Search the history for the query, from `from` toward the oldest. */
static void tb_line_search_from(tb_line_session *session, size_t from)
{
    tb_line_editor *editor = session->editor;
    const char *query = tb_line_terminated(editor->query);
    session->search_failed = true;
    for (size_t index = from; index > 0; index--)
    {
        const char *entry = *TB_ARRAY_AT(editor->history, char *, index - 1u);
        const size_t found = tb_str_find(entry, 0, TB_STR_END, query);
        if (found != TB_STR_NOT_FOUND)
        {
            session->search_failed = false;
            session->search_index = index - 1u;
            session->search_offset = found;
            tb_line_set(editor->line, entry, tb_str_length(entry));
            session->cursor = found;
            return;
        }
    }
}

static void tb_line_search_start(tb_line_session *session)
{
    tb_line_editor *editor = session->editor;
    session->searching = true;
    session->search_failed = false;
    session->search_index = tb_array_length(editor->history);
    session->original_cursor = session->cursor;
    tb_line_set(session->original, tb_line_bytes(editor->line), tb_array_length(editor->line));
    tb_array_clear(editor->query);
}

static void tb_line_search_cancel(tb_line_session *session)
{
    tb_line_editor *editor = session->editor;
    tb_line_set(editor->line, tb_line_bytes(session->original), tb_array_length(session->original));
    session->cursor = session->original_cursor;
    session->searching = false;
}

/* Handle a key of a history search; false when the key ends the search and
 * is to be handled as any other key. */
static bool tb_line_search_key(tb_line_session *session, const tb_terminal_event *event)
{
    tb_line_editor *editor = session->editor;
    const bool plain =
        (event->modifiers & (TB_TERMINAL_MODIFIER_CONTROL | TB_TERMINAL_MODIFIER_ALT)) == 0;
    const bool character = event->key == TB_TERMINAL_KEY_CHARACTER;
    if (character && event->modifiers == TB_TERMINAL_MODIFIER_CONTROL && event->scalar == 'r')
    {
        const size_t from = session->search_failed ? 0 : session->search_index;
        if (from > 0 && tb_array_length(editor->query) > 0)
        {
            tb_line_search_from(session, from);
        }
        return true;
    }
    if (event->key == TB_TERMINAL_KEY_ESCAPE ||
        (character && event->modifiers == TB_TERMINAL_MODIFIER_CONTROL && event->scalar == 'g'))
    {
        tb_line_search_cancel(session);
        return true;
    }
    if (event->key == TB_TERMINAL_KEY_BACKSPACE && plain)
    {
        const size_t length = tb_array_length(editor->query);
        const size_t start =
            tb_cells_previous_grapheme(tb_line_bytes(editor->query), length, length);
        tb_array_resize(editor->query, start);
        tb_line_search_from(session, tb_array_length(editor->history));
        return true;
    }
    if (character && plain && event->scalar >= 0x20u)
    {
        tb_line_put_string(editor->query, event->text);
        tb_line_search_from(session, tb_array_length(editor->history));
        return true;
    }
    /* Any other key takes the match where it is, and does what it does. */
    session->searching = false;
    return false;
}

/* ---------------------------------------------------------------------------
 * Completion.
 * ------------------------------------------------------------------------- */

void tb_line_completions_add(tb_line_completions *completions, const char *candidate)
{
    TB_ASSERT(completions != NULL && candidate != NULL);
    char *copy = tb_str_dup(completions->allocator, candidate);
    TB_ARRAY_PUSH(completions->candidates, char *, copy);
}

void tb_line_completions_replace_from(tb_line_completions *completions, size_t start)
{
    TB_ASSERT(completions != NULL && start <= completions->cursor);
    completions->start = start;
}

/* The bytes every candidate begins with, cut back to a character's start. */
static size_t tb_line_common_prefix(const tb_line_completions *completions)
{
    const char *first = *TB_ARRAY_AT(completions->candidates, char *, 0);
    size_t common = tb_str_length(first);
    for (size_t index = 1; index < tb_array_length(completions->candidates); index++)
    {
        const char *other = *TB_ARRAY_AT(completions->candidates, char *, index);
        size_t same = 0;
        while (same < common && other[same] != '\0' && other[same] == first[same])
        {
            same++;
        }
        common = same;
    }
    while (common > 0 && ((unsigned char)first[common] & 0xC0u) == 0x80u)
    {
        common--;
    }
    return common;
}

/* List the candidates under the line, in columns, then draw the line again
 * below them. */
static tb_terminal_result tb_line_list(tb_line_session *session,
                                       const tb_line_completions *completions,
                                       tb_terminal_error *error)
{
    tb_array *output = session->editor->output;
    const size_t count = tb_array_length(completions->candidates);
    size_t widest = 0;
    for (size_t index = 0; index < count; index++)
    {
        const char *candidate = *TB_ARRAY_AT(completions->candidates, char *, index);
        const size_t cells = tb_cells_of_text(candidate, tb_str_length(candidate));
        widest = cells > widest ? cells : widest;
    }
    const size_t column_width = widest + 2u;
    const size_t per_row =
        session->size.columns > column_width ? session->size.columns / column_width : 1u;
    tb_array_clear(output);
    tb_line_put_string(output, "\r\n");
    for (size_t index = 0; index < count; index++)
    {
        const char *candidate = *TB_ARRAY_AT(completions->candidates, char *, index);
        const size_t length = tb_str_length(candidate);
        tb_line_put(output, candidate, length);
        const bool row_ends = (index + 1u) % per_row == 0 || index + 1u == count;
        if (row_ends)
        {
            tb_line_put_string(output, "\r\n");
            continue;
        }
        for (size_t pad = tb_cells_of_text(candidate, length); pad < column_width; pad++)
        {
            TB_ARRAY_PUSH(output, char, ' ');
        }
    }
    const tb_terminal_result result =
        tb_terminal_write(session->terminal, tb_line_bytes(output), tb_array_length(output), error);
    if (result != TB_TERMINAL_OK)
    {
        return result;
    }
    return tb_line_refresh(session, error);
}

static void tb_line_replace(tb_line_session *session, size_t start, const char *text, size_t length)
{
    tb_line_remove(session->editor->line, start, session->cursor);
    session->cursor = start;
    tb_line_insert_text(session, text, length);
}

static tb_terminal_result tb_line_complete(tb_line_session *session, tb_terminal_error *error)
{
    tb_line_editor *editor = session->editor;
    tb_line_completions completions = {0};
    tb_terminal_result result = TB_TERMINAL_OK;

    if (editor->complete == NULL)
    {
        return tb_line_write(session, "\a", error);
    }
    completions.allocator = &editor->allocator;
    completions.candidates = TB_ARRAY_CREATE(&editor->allocator, char *);
    completions.cursor = session->cursor;
    const char *bytes = tb_line_bytes(editor->line);
    size_t start = session->cursor;
    while (start > 0 && bytes[start - 1u] != ' ' && bytes[start - 1u] != '\t')
    {
        start--;
    }
    completions.start = start;
    editor->complete(editor->complete_context, tb_line_terminated(editor->line),
                     tb_array_length(editor->line), session->cursor, &completions);

    const size_t count = tb_array_length(completions.candidates);
    const size_t typed = session->cursor - completions.start;
    bool tabbed = false;
    if (count == 1)
    {
        const char *only = *TB_ARRAY_AT(completions.candidates, char *, 0);
        tb_line_replace(session, completions.start, only, tb_str_length(only));
        result = tb_line_refresh(session, error);
    }
    else if (count > 1 && tb_line_common_prefix(&completions) > typed)
    {
        const char *first = *TB_ARRAY_AT(completions.candidates, char *, 0);
        tb_line_replace(session, completions.start, first, tb_line_common_prefix(&completions));
        result = tb_line_refresh(session, error);
    }
    else if (count > 1 && session->tabbed)
    {
        result = tb_line_list(session, &completions, error);
    }
    else
    {
        tabbed = count > 1;
        result = tb_line_write(session, "\a", error);
    }
    session->tabbed = tabbed;
    for (size_t index = 0; index < count; index++)
    {
        tb_str_free(&editor->allocator, *TB_ARRAY_AT(completions.candidates, char *, index));
    }
    tb_array_destroy(completions.candidates);
    return result;
}

/* ---------------------------------------------------------------------------
 * Keys.
 * ------------------------------------------------------------------------- */

static bool tb_line_is_control(const tb_terminal_event *event, char letter)
{
    return event->key == TB_TERMINAL_KEY_CHARACTER &&
           event->modifiers == TB_TERMINAL_MODIFIER_CONTROL && event->scalar == (uint32_t)letter;
}

static bool tb_line_is_alt(const tb_terminal_event *event, char letter)
{
    return event->key == TB_TERMINAL_KEY_CHARACTER &&
           event->modifiers == TB_TERMINAL_MODIFIER_ALT && event->scalar == (uint32_t)letter;
}

static bool tb_line_is_key(const tb_terminal_event *event, tb_terminal_key key, uint32_t modifiers)
{
    return event->key == key && event->modifiers == modifiers;
}

/* A key that moves the cursor; false for a key that does not. */
static bool tb_line_move_key(tb_line_session *session, const tb_terminal_event *event)
{
    const size_t length = tb_array_length(session->editor->line);
    if (tb_line_is_key(event, TB_TERMINAL_KEY_LEFT, 0) || tb_line_is_control(event, 'b'))
    {
        session->cursor = tb_line_previous(session, session->cursor);
    }
    else if (tb_line_is_key(event, TB_TERMINAL_KEY_RIGHT, 0) || tb_line_is_control(event, 'f'))
    {
        session->cursor = tb_line_next(session, session->cursor);
    }
    else if (tb_line_is_key(event, TB_TERMINAL_KEY_LEFT, TB_TERMINAL_MODIFIER_CONTROL) ||
             tb_line_is_alt(event, 'b'))
    {
        session->cursor = tb_line_word_start(session, session->cursor, false);
    }
    else if (tb_line_is_key(event, TB_TERMINAL_KEY_RIGHT, TB_TERMINAL_MODIFIER_CONTROL) ||
             tb_line_is_alt(event, 'f'))
    {
        session->cursor = tb_line_word_end(session, session->cursor);
    }
    else if (tb_line_is_key(event, TB_TERMINAL_KEY_HOME, 0) || tb_line_is_control(event, 'a'))
    {
        session->cursor = 0;
    }
    else if (tb_line_is_key(event, TB_TERMINAL_KEY_END, 0) || tb_line_is_control(event, 'e'))
    {
        session->cursor = length;
    }
    else
    {
        return false;
    }
    return true;
}

/* A key that deletes or cuts; false for a key that does not. */
static bool tb_line_cut_key(tb_line_session *session, const tb_terminal_event *event)
{
    const size_t length = tb_array_length(session->editor->line);
    const size_t cursor = session->cursor;
    if (tb_line_is_key(event, TB_TERMINAL_KEY_BACKSPACE, 0))
    {
        tb_line_delete(session, tb_line_previous(session, cursor), cursor);
    }
    else if (tb_line_is_key(event, TB_TERMINAL_KEY_DELETE, 0) || tb_line_is_control(event, 'd'))
    {
        tb_line_delete(session, cursor, tb_line_next(session, cursor));
    }
    else if (tb_line_is_control(event, 'k'))
    {
        tb_line_cut(session, cursor, length);
        return true;
    }
    else if (tb_line_is_control(event, 'u'))
    {
        tb_line_cut(session, 0, cursor);
        return true;
    }
    else if (tb_line_is_control(event, 'w'))
    {
        tb_line_cut(session, tb_line_word_start(session, cursor, true), cursor);
        return true;
    }
    else if (tb_line_is_key(event, TB_TERMINAL_KEY_BACKSPACE, TB_TERMINAL_MODIFIER_ALT))
    {
        tb_line_cut(session, tb_line_word_start(session, cursor, false), cursor);
        return true;
    }
    else if (tb_line_is_alt(event, 'd'))
    {
        tb_line_cut(session, cursor, tb_line_word_end(session, cursor));
        return true;
    }
    else
    {
        return false;
    }
    session->cutting = false;
    return true;
}

/* Text from a key or a paste: control characters, line endings among them,
 * are typed as spaces. */
static void tb_line_type(tb_line_session *session, const char *text, size_t length)
{
    size_t start = 0;
    for (size_t index = 0; index < length; index++)
    {
        const unsigned char byte = (unsigned char)text[index];
        if (byte < 0x20u || byte == 0x7Fu)
        {
            tb_line_insert_text(session, text + start, index - start);
            tb_line_insert_text(session, " ", 1);
            start = index + 1u;
        }
    }
    tb_line_insert_text(session, text + start, length - start);
}

/* What a key does to the line; `redraw` is set when it changed what is
 * shown. */
static tb_line_outcome tb_line_key(tb_line_session *session, const tb_terminal_event *event,
                                   tb_terminal_error *error, tb_terminal_result *result)
{
    tb_line_editor *editor = session->editor;
    const bool was_cutting = session->cutting;
    const bool was_tabbed = session->tabbed;
    session->cutting = false;
    session->tabbed = false;

    if (session->searching && tb_line_search_key(session, event))
    {
        *result = tb_line_refresh(session, error);
        return TB_LINE_OUTCOME_EDIT;
    }
    if (event->key == TB_TERMINAL_KEY_ENTER)
    {
        return TB_LINE_OUTCOME_ACCEPT;
    }
    if (tb_line_is_control(event, 'c'))
    {
        return TB_LINE_OUTCOME_INTERRUPT;
    }
    if (tb_line_is_control(event, 'd') && tb_array_length(editor->line) == 0)
    {
        return TB_LINE_OUTCOME_END;
    }
    if (tb_line_is_key(event, TB_TERMINAL_KEY_TAB, 0))
    {
        session->tabbed = was_tabbed;
        *result = tb_line_complete(session, error);
        return TB_LINE_OUTCOME_EDIT;
    }
    session->cutting = was_cutting;
    if (tb_line_cut_key(session, event))
    {
        *result = tb_line_refresh(session, error);
        return TB_LINE_OUTCOME_EDIT;
    }
    session->cutting = false;
    if (tb_line_move_key(session, event))
    {
        *result = tb_line_refresh(session, error);
        return TB_LINE_OUTCOME_EDIT;
    }
    const size_t count = tb_array_length(editor->history);
    if ((tb_line_is_key(event, TB_TERMINAL_KEY_UP, 0) || tb_line_is_control(event, 'p')) &&
        session->history_index > 0)
    {
        tb_line_recall(session, session->history_index - 1u);
    }
    else if ((tb_line_is_key(event, TB_TERMINAL_KEY_DOWN, 0) || tb_line_is_control(event, 'n')) &&
             session->history_index < count)
    {
        tb_line_recall(session, session->history_index + 1u);
    }
    else if (tb_line_is_control(event, 'y'))
    {
        tb_line_insert_text(session, tb_line_bytes(editor->cut), tb_array_length(editor->cut));
    }
    else if (tb_line_is_control(event, 't'))
    {
        tb_line_transpose(session);
    }
    else if (tb_line_is_control(event, 'r'))
    {
        tb_line_search_start(session);
    }
    else if (tb_line_is_control(event, 'l'))
    {
        *result = tb_line_write(session, "\x1b[H\x1b[2J", error);
    }
    else if (event->key == TB_TERMINAL_KEY_CHARACTER &&
             (event->modifiers & (TB_TERMINAL_MODIFIER_CONTROL | TB_TERMINAL_MODIFIER_ALT)) == 0 &&
             event->scalar >= 0x20u)
    {
        tb_line_type(session, event->text, tb_str_length(event->text));
    }
    else
    {
        return TB_LINE_OUTCOME_EDIT;
    }
    if (*result == TB_TERMINAL_OK)
    {
        *result = tb_line_refresh(session, error);
    }
    return TB_LINE_OUTCOME_EDIT;
}

static tb_line_outcome tb_line_event(tb_line_session *session, const tb_terminal_event *event,
                                     tb_terminal_error *error, tb_terminal_result *result)
{
    switch (event->type)
    {
    case TB_TERMINAL_EVENT_KEY:
        return tb_line_key(session, event, error, result);
    case TB_TERMINAL_EVENT_PASTE:
        session->searching = false;
        tb_line_type(session, event->paste, event->paste_length);
        *result = tb_line_refresh(session, error);
        break;
    case TB_TERMINAL_EVENT_RESIZE:
        session->size = event->size;
        *result = tb_line_refresh(session, error);
        break;
    case TB_TERMINAL_EVENT_MOUSE:
    case TB_TERMINAL_EVENT_FOCUS:
        break;
    }
    return TB_LINE_OUTCOME_EDIT;
}

/* ---------------------------------------------------------------------------
 * Reading.
 * ------------------------------------------------------------------------- */

static tb_line_result tb_line_failed(tb_terminal_error *error, const tb_terminal_error *cause)
{
    if (error != NULL)
    {
        *error = *cause;
    }
    return TB_LINE_SYSTEM_ERROR;
}

/* Read keys until the line is taken, abandoned or ended. */
static tb_line_result tb_line_run(tb_line_session *session, tb_terminal_error *failure)
{
    tb_terminal_result written = tb_line_refresh(session, failure);
    while (written == TB_TERMINAL_OK)
    {
        tb_terminal_event event = {0};
        const tb_terminal_result read =
            tb_terminal_read(session->terminal, TB_TERMINAL_WAIT_FOREVER, &event, failure);
        if (read == TB_TERMINAL_CLOSED || read == TB_TERMINAL_TIMEOUT)
        {
            /* A virtual terminal with nothing more fed has ended too. */
            (void)tb_line_write(session, "\r\n", NULL);
            return TB_LINE_END;
        }
        if (read != TB_TERMINAL_OK)
        {
            return TB_LINE_SYSTEM_ERROR;
        }
        const tb_line_outcome outcome = tb_line_event(session, &event, failure, &written);
        if (outcome == TB_LINE_OUTCOME_ACCEPT)
        {
            written = tb_line_write(session, "\r\n", failure);
            return written == TB_TERMINAL_OK ? TB_LINE_OK : TB_LINE_SYSTEM_ERROR;
        }
        if (outcome == TB_LINE_OUTCOME_INTERRUPT)
        {
            written = tb_line_write(session, "^C\r\n", failure);
            return written == TB_TERMINAL_OK ? TB_LINE_INTERRUPTED : TB_LINE_SYSTEM_ERROR;
        }
        if (outcome == TB_LINE_OUTCOME_END)
        {
            written = tb_line_write(session, "\r\n", failure);
            return written == TB_TERMINAL_OK ? TB_LINE_END : TB_LINE_SYSTEM_ERROR;
        }
    }
    return TB_LINE_SYSTEM_ERROR;
}

tb_line_result tb_line_editor_read(tb_line_editor *editor, tb_terminal *terminal,
                                   const char *prompt, const char **line, size_t *length,
                                   tb_terminal_error *error)
{
    tb_terminal_error failure = TB_TERMINAL_ERROR_INIT;
    tb_line_session session = {0};

    TB_ASSERT(editor != NULL && terminal != NULL && line != NULL && length != NULL);
    *line = NULL;
    *length = 0;
    const bool was_raw = tb_terminal_is_raw(terminal);
    if (!was_raw && tb_terminal_enter_raw(terminal, &failure) != TB_TERMINAL_OK)
    {
        return tb_line_failed(error, &failure);
    }
    session.editor = editor;
    session.terminal = terminal;
    session.prompt = prompt != NULL ? prompt : "";
    session.prompt_length = tb_str_length(session.prompt);
    session.prompt_cells = tb_line_prompt_cells(session.prompt, session.prompt_length);
    session.history_index = tb_array_length(editor->history);
    session.original = TB_ARRAY_CREATE(&editor->allocator, char);
    tb_terminal_size_of(terminal, &session.size);
    tb_array_clear(editor->line);
    tb_array_clear(editor->saved);

    const tb_line_result result = tb_line_run(&session, &failure);
    tb_array_destroy(session.original);
    if (!was_raw)
    {
        tb_terminal_leave_raw(terminal);
    }
    if (result == TB_LINE_SYSTEM_ERROR)
    {
        return tb_line_failed(error, &failure);
    }
    if (error != NULL)
    {
        *error = (tb_terminal_error)TB_TERMINAL_ERROR_INIT;
    }
    if (result == TB_LINE_OK)
    {
        *line = tb_line_terminated(editor->line);
        *length = tb_array_length(editor->line);
    }
    return result;
}

/* The process's standard input, through the C library: what is read when
 * no reader is given. */
static bool tb_line_read_standard_input(void *context, char *bytes, size_t capacity, size_t *length)
{
    (void)context;
    const int room = capacity > (size_t)INT32_MAX ? INT32_MAX : (int)capacity;
    *length = 0;
    if (fgets(bytes, room, stdin) == NULL)
    {
        return ferror(stdin) == 0;
    }
    *length = tb_str_length(bytes);
    return true;
}

tb_line_result tb_line_editor_read_plain(tb_line_editor *editor, tb_line_reader *reader,
                                         void *context, const char **line, size_t *length)
{
    char chunk[TB_LINE_PLAIN_CHUNK] = {0};

    TB_ASSERT(editor != NULL && line != NULL && length != NULL);
    *line = NULL;
    *length = 0;
    if (reader == NULL)
    {
        reader = tb_line_read_standard_input;
    }
    for (;;)
    {
        const char *pending = tb_line_bytes(editor->plain);
        const size_t pending_length = tb_array_length(editor->plain);
        size_t end = pending_length;
        for (size_t index = 0; index < pending_length; index++)
        {
            if (pending[index] == '\n')
            {
                end = index;
                break;
            }
        }
        if (end < pending_length || (editor->plain_ended && pending_length > 0))
        {
            const size_t consumed = end < pending_length ? end + 1u : end;
            const size_t kept = end > 0 && pending[end - 1u] == '\r' ? end - 1u : end;
            tb_line_set(editor->line, pending, kept);
            tb_line_remove(editor->plain, 0, consumed);
            *line = tb_line_terminated(editor->line);
            *length = kept;
            return TB_LINE_OK;
        }
        if (editor->plain_ended)
        {
            return TB_LINE_END;
        }
        size_t got = 0;
        if (!reader(context, chunk, sizeof(chunk), &got))
        {
            return TB_LINE_SYSTEM_ERROR;
        }
        if (got == 0)
        {
            editor->plain_ended = true;
        }
        tb_line_put(editor->plain, chunk, got);
    }
}

const char *tb_line_result_name(tb_line_result result)
{
    switch (result)
    {
    case TB_LINE_OK:
        return "ok";
    case TB_LINE_INTERRUPTED:
        return "interrupted";
    case TB_LINE_END:
        return "end";
    case TB_LINE_SYSTEM_ERROR:
        return "system error";
    }
    return "unknown result";
}
