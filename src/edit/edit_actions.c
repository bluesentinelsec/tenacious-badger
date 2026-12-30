/* The standard actions of badger/edit_actions.h: each a few calls to the
 * edit buffer, the line history or the completion, on the context it is
 * invoked with; and tb_edit_context_key(), which routes a key to a search,
 * an action, or the text. */
#include "badger/edit_actions.h"

#include "badger/assert.h"
#include "badger/str.h"
#include "badger/text_builder.h"
#include "badger/utf8.h"

struct tb_edit_context
{
    tb_allocator allocator;
    tb_edit_buffer *buffer;
    tb_line_history *history;
    tb_completion *completion;
    bool multiline;
    tb_edit_complete_function *is_complete;
    void *is_complete_user;

    size_t history_index;
    tb_text_builder draft; /* The entry typed before the history was recalled. */
    size_t draft_cursor;
    tb_line_search *search;
    bool searching;
    bool overwriting;

    tb_edit_signal signal;
    /* The action of this key keeps the completion going; the last key was
     * a Tab that completed nothing; the last put a menu's candidate in. */
    bool completing;
    bool tab_rang;
    bool next_tab_rang;
    bool menu_active;
    size_t menu_end;
};

static void tb_edit_take_match(tb_edit_context *context);

/* ---------------------------------------------------------------------------
 * The context.
 * ------------------------------------------------------------------------- */

void tb_edit_context_create(const tb_edit_context_options *options, tb_edit_context **context)
{
    TB_ASSERT(options != NULL && context != NULL);
    TB_ASSERT_MSG(options->buffer != NULL, "an edit context edits a buffer");
    const tb_allocator allocator = tb_allocator_resolve(options->allocator);
    tb_edit_context *made = TB_ALLOCATOR_NEW(&allocator, tb_edit_context);
    made->allocator = allocator;
    made->buffer = options->buffer;
    made->history = options->history;
    made->completion = options->completion;
    made->multiline = options->multiline;
    made->is_complete = options->is_complete;
    made->is_complete_user = options->is_complete_user;
    tb_text_builder_init(&made->draft, &made->allocator);
    tb_line_search_create(&made->allocator, &made->search);
    made->history_index = made->history != NULL ? tb_line_history_count(made->history) : 0;
    *context = made;
}

void tb_edit_context_destroy(tb_edit_context *context)
{
    if (context == NULL)
    {
        return;
    }
    tb_text_builder_release(&context->draft);
    tb_line_search_destroy(context->search);
    const tb_allocator allocator = context->allocator;
    TB_ALLOCATOR_DELETE(&allocator, tb_edit_context, context);
}

static void tb_edit_end_completion(tb_edit_context *context)
{
    if (context->completion != NULL && tb_completion_is_active(context->completion))
    {
        tb_completion_cancel(context->completion);
    }
    context->menu_active = false;
}

void tb_edit_context_reset(tb_edit_context *context)
{
    TB_ASSERT(context != NULL);
    tb_edit_buffer_clear(context->buffer);
    context->history_index = context->history != NULL ? tb_line_history_count(context->history) : 0;
    tb_text_builder_truncate(&context->draft, 0);
    context->draft_cursor = 0;
    context->searching = false;
    context->signal = TB_EDIT_SIGNAL_NONE;
    context->tab_rang = false;
    context->next_tab_rang = false;
    tb_edit_end_completion(context);
}

void tb_edit_context_signal(tb_edit_context *context, tb_edit_signal signal)
{
    TB_ASSERT(context != NULL);
    context->signal = signal;
}

tb_edit_buffer *tb_edit_context_buffer(const tb_edit_context *context)
{
    TB_ASSERT(context != NULL);
    return context->buffer;
}

void tb_edit_context_shown(const tb_edit_context *context, tb_text *text, size_t *cursor)
{
    TB_ASSERT(context != NULL && text != NULL && cursor != NULL);
    const size_t index = tb_line_search_index(context->search);
    if (context->searching && index != TB_LINE_HISTORY_NONE)
    {
        *text = tb_line_history_at(context->history, index).text;
        *cursor = tb_line_search_offset(context->search);
        return;
    }
    *text = tb_edit_buffer_text(context->buffer);
    *cursor = tb_edit_buffer_cursor(context->buffer);
}

const tb_line_search *tb_edit_context_search(const tb_edit_context *context)
{
    TB_ASSERT(context != NULL);
    return context->searching ? context->search : NULL;
}

size_t tb_edit_context_history_index(const tb_edit_context *context)
{
    TB_ASSERT(context != NULL);
    return context->history_index;
}

bool tb_edit_context_is_overwriting(const tb_edit_context *context)
{
    TB_ASSERT(context != NULL);
    return context->overwriting;
}

/* ---------------------------------------------------------------------------
 * Typing.
 * ------------------------------------------------------------------------- */

static void tb_edit_type(tb_edit_context *context, uint32_t scalar)
{
    char bytes[TB_UTF8_MAX_BYTES] = {0};
    const size_t length = tb_utf8_encode(scalar, bytes, sizeof(bytes));
    const tb_text text = tb_text_make(bytes, length);
    const tb_edit_result result = context->overwriting
                                      ? tb_edit_buffer_overwrite(context->buffer, text)
                                      : tb_edit_buffer_insert(context->buffer, text);
    if (length == 0 || result != TB_EDIT_OK)
    {
        context->signal = TB_EDIT_SIGNAL_BELL;
    }
}

/* Whether a keystroke types its character when nothing is bound to it. */
static bool tb_edit_types(const tb_keystroke *key)
{
    const uint32_t commands = TB_KEYSTROKE_CONTROL | TB_KEYSTROKE_ALT | TB_KEYSTROKE_SUPER;
    return key->key == TB_KEYSTROKE_CHARACTER && (key->modifiers & commands) == 0 &&
           key->scalar >= 0x20u && key->scalar != 0x7Fu;
}

tb_edit_signal tb_edit_context_paste(tb_edit_context *context, tb_text text)
{
    tb_text_builder clean = TB_TEXT_BUILDER_INIT;

    TB_ASSERT(context != NULL);
    tb_text_builder_init(&clean, &context->allocator);
    size_t offset = 0;
    while (offset < text.length)
    {
        uint32_t scalar = 0;
        size_t next = 0;
        if (!tb_utf8_decode(text.bytes, text.length, offset, &scalar, &next))
        {
            scalar = 0xFFFDu;
            next = offset + 1u;
        }
        const bool crlf = scalar == '\r' && next < text.length && text.bytes[next] == '\n';
        if (crlf)
        {
            offset = next;
            continue;
        }
        if (scalar == '\r' || scalar == '\n')
        {
            scalar = context->multiline ? '\n' : ' ';
        }
        else if (scalar < 0x20u || scalar == 0x7Fu)
        {
            scalar = ' ';
        }
        (void)tb_text_builder_append_scalar(&clean, scalar);
        offset = next;
    }
    context->signal = TB_EDIT_SIGNAL_NONE;
    if (context->searching)
    {
        tb_edit_take_match(context);
    }
    tb_edit_end_completion(context);
    tb_edit_buffer_seal(context->buffer);
    const tb_edit_result result =
        tb_edit_buffer_insert(context->buffer, tb_text_builder_text(&clean));
    tb_edit_buffer_seal(context->buffer);
    tb_text_builder_release(&clean);
    return result == TB_EDIT_OK ? TB_EDIT_SIGNAL_NONE : TB_EDIT_SIGNAL_BELL;
}

/* ---------------------------------------------------------------------------
 * The actions.
 * ------------------------------------------------------------------------- */

#define TB_EDIT_ACTION(name)                                                                       \
    static void name(void *target, const tb_keystroke *keys, size_t count, void *user)

static tb_edit_context *tb_edit_target(void *target, const tb_keystroke *keys, size_t count,
                                       void *user)
{
    (void)keys;
    (void)count;
    (void)user;
    TB_ASSERT_MSG(target != NULL, "a standard action is invoked on an edit context");
    return (tb_edit_context *)target;
}

static void tb_edit_move(void *target, const tb_keystroke *keys, size_t count, void *user,
                         tb_edit_unit unit, tb_edit_direction direction)
{
    tb_edit_context *context = tb_edit_target(target, keys, count, user);
    (void)tb_edit_buffer_move(context->buffer, unit, direction);
}

static void tb_edit_delete(void *target, const tb_keystroke *keys, size_t count, void *user,
                           tb_edit_unit unit, tb_edit_direction direction, bool kill)
{
    tb_edit_context *context = tb_edit_target(target, keys, count, user);
    if (kill)
    {
        (void)tb_edit_buffer_kill(context->buffer, unit, direction);
        return;
    }
    (void)tb_edit_buffer_delete(context->buffer, unit, direction);
}

TB_EDIT_ACTION(tb_edit_forward_char)
{
    tb_edit_move(target, keys, count, user, TB_EDIT_CHARACTER, TB_EDIT_FORWARD);
}

TB_EDIT_ACTION(tb_edit_backward_char)
{
    tb_edit_move(target, keys, count, user, TB_EDIT_CHARACTER, TB_EDIT_BACKWARD);
}

TB_EDIT_ACTION(tb_edit_forward_word)
{
    tb_edit_move(target, keys, count, user, TB_EDIT_WORD, TB_EDIT_FORWARD);
}

TB_EDIT_ACTION(tb_edit_backward_word)
{
    tb_edit_move(target, keys, count, user, TB_EDIT_WORD, TB_EDIT_BACKWARD);
}

TB_EDIT_ACTION(tb_edit_beginning_of_line)
{
    tb_edit_move(target, keys, count, user, TB_EDIT_LINE, TB_EDIT_BACKWARD);
}

TB_EDIT_ACTION(tb_edit_end_of_line)
{
    tb_edit_move(target, keys, count, user, TB_EDIT_LINE, TB_EDIT_FORWARD);
}

TB_EDIT_ACTION(tb_edit_beginning_of_buffer)
{
    tb_edit_move(target, keys, count, user, TB_EDIT_BUFFER, TB_EDIT_BACKWARD);
}

TB_EDIT_ACTION(tb_edit_end_of_buffer)
{
    tb_edit_move(target, keys, count, user, TB_EDIT_BUFFER, TB_EDIT_FORWARD);
}

/* Recall the entry one older or newer, keeping the entry typed before the
 * first recall to give back past the newest. */
static void tb_edit_recall(tb_edit_context *context, bool older)
{
    if (context->history == NULL)
    {
        context->signal = TB_EDIT_SIGNAL_BELL;
        return;
    }
    const size_t count = tb_line_history_count(context->history);
    size_t index = context->history_index < count ? context->history_index : count;
    if ((older && index == 0) || (!older && index == count))
    {
        context->signal = TB_EDIT_SIGNAL_BELL;
        return;
    }
    if (older && index == count)
    {
        tb_text_builder_truncate(&context->draft, 0);
        tb_text_builder_append(&context->draft, tb_edit_buffer_text(context->buffer));
        context->draft_cursor = tb_edit_buffer_cursor(context->buffer);
    }
    index = older ? index - 1u : index + 1u;
    context->history_index = index;
    if (index == count)
    {
        (void)tb_edit_buffer_set_text(context->buffer, tb_text_builder_text(&context->draft));
        tb_edit_buffer_set_cursor(context->buffer, context->draft_cursor);
        return;
    }
    (void)tb_edit_buffer_set_text(context->buffer,
                                  tb_line_history_at(context->history, index).text);
}

TB_EDIT_ACTION(tb_edit_previous_history)
{
    tb_edit_recall(tb_edit_target(target, keys, count, user), true);
}

TB_EDIT_ACTION(tb_edit_next_history)
{
    tb_edit_recall(tb_edit_target(target, keys, count, user), false);
}

TB_EDIT_ACTION(tb_edit_previous_line)
{
    tb_edit_context *context = tb_edit_target(target, keys, count, user);
    if (context->multiline && tb_edit_buffer_move_line(context->buffer, TB_EDIT_BACKWARD))
    {
        return;
    }
    tb_edit_recall(context, true);
}

TB_EDIT_ACTION(tb_edit_next_line)
{
    tb_edit_context *context = tb_edit_target(target, keys, count, user);
    if (context->multiline && tb_edit_buffer_move_line(context->buffer, TB_EDIT_FORWARD))
    {
        return;
    }
    tb_edit_recall(context, false);
}

TB_EDIT_ACTION(tb_edit_delete_char)
{
    tb_edit_delete(target, keys, count, user, TB_EDIT_CHARACTER, TB_EDIT_FORWARD, false);
}

TB_EDIT_ACTION(tb_edit_backward_delete_char)
{
    tb_edit_delete(target, keys, count, user, TB_EDIT_CHARACTER, TB_EDIT_BACKWARD, false);
}

TB_EDIT_ACTION(tb_edit_delete_char_or_end)
{
    tb_edit_context *context = tb_edit_target(target, keys, count, user);
    if (tb_edit_buffer_length(context->buffer) == 0)
    {
        context->signal = TB_EDIT_SIGNAL_END;
        return;
    }
    (void)tb_edit_buffer_delete(context->buffer, TB_EDIT_CHARACTER, TB_EDIT_FORWARD);
}

TB_EDIT_ACTION(tb_edit_kill_line)
{
    tb_edit_delete(target, keys, count, user, TB_EDIT_LINE, TB_EDIT_FORWARD, true);
}

TB_EDIT_ACTION(tb_edit_backward_kill_line)
{
    tb_edit_delete(target, keys, count, user, TB_EDIT_LINE, TB_EDIT_BACKWARD, true);
}

TB_EDIT_ACTION(tb_edit_kill_word)
{
    tb_edit_delete(target, keys, count, user, TB_EDIT_WORD, TB_EDIT_FORWARD, true);
}

TB_EDIT_ACTION(tb_edit_backward_kill_word)
{
    tb_edit_delete(target, keys, count, user, TB_EDIT_WORD, TB_EDIT_BACKWARD, true);
}

TB_EDIT_ACTION(tb_edit_unix_word_rubout)
{
    tb_edit_delete(target, keys, count, user, TB_EDIT_SPACED_WORD, TB_EDIT_BACKWARD, true);
}

TB_EDIT_ACTION(tb_edit_yank)
{
    tb_edit_context *context = tb_edit_target(target, keys, count, user);
    if (!tb_edit_buffer_yank(context->buffer))
    {
        context->signal = TB_EDIT_SIGNAL_BELL;
    }
}

TB_EDIT_ACTION(tb_edit_yank_pop)
{
    tb_edit_context *context = tb_edit_target(target, keys, count, user);
    if (!tb_edit_buffer_yank_pop(context->buffer))
    {
        context->signal = TB_EDIT_SIGNAL_BELL;
    }
}

/* Swap the characters before and under the cursor, and move past them; at
 * a line's end, swap the two before it. */
TB_EDIT_ACTION(tb_edit_transpose_chars)
{
    tb_edit_context *context = tb_edit_target(target, keys, count, user);
    tb_edit_buffer *buffer = context->buffer;
    const tb_text text = tb_edit_buffer_text(buffer);
    size_t middle = tb_edit_buffer_cursor(buffer);
    if (middle == text.length || text.bytes[middle] == '\n')
    {
        middle = tb_edit_buffer_boundary(buffer, middle, TB_EDIT_CHARACTER, TB_EDIT_BACKWARD);
    }
    const size_t start =
        tb_edit_buffer_boundary(buffer, middle, TB_EDIT_CHARACTER, TB_EDIT_BACKWARD);
    const size_t end = tb_edit_buffer_boundary(buffer, middle, TB_EDIT_CHARACTER, TB_EDIT_FORWARD);
    if (start == middle || end == middle || text.bytes[start] == '\n' || text.bytes[middle] == '\n')
    {
        context->signal = TB_EDIT_SIGNAL_BELL;
        return;
    }
    tb_text_builder swapped = TB_TEXT_BUILDER_INIT;
    tb_text_builder_init(&swapped, &context->allocator);
    tb_text_builder_append(&swapped, tb_text_sub(text, middle, end));
    tb_text_builder_append(&swapped, tb_text_sub(text, start, middle));
    (void)tb_edit_buffer_replace(buffer, start, end, tb_text_builder_text(&swapped));
    tb_edit_buffer_set_cursor(buffer, end);
    tb_text_builder_release(&swapped);
}

TB_EDIT_ACTION(tb_edit_undo)
{
    tb_edit_context *context = tb_edit_target(target, keys, count, user);
    if (!tb_edit_buffer_undo(context->buffer))
    {
        context->signal = TB_EDIT_SIGNAL_BELL;
    }
}

TB_EDIT_ACTION(tb_edit_redo)
{
    tb_edit_context *context = tb_edit_target(target, keys, count, user);
    if (!tb_edit_buffer_redo(context->buffer))
    {
        context->signal = TB_EDIT_SIGNAL_BELL;
    }
}

TB_EDIT_ACTION(tb_edit_overwrite_mode)
{
    tb_edit_context *context = tb_edit_target(target, keys, count, user);
    context->overwriting = !context->overwriting;
}

/* Tab: the only candidate typed; or as far as they all agree; or, when
 * they agree no further, the bell, and on the next Tab, the list. */
TB_EDIT_ACTION(tb_edit_complete)
{
    tb_edit_context *context = tb_edit_target(target, keys, count, user);
    tb_completion *completion = context->completion;
    context->completing = true;
    if (completion == NULL)
    {
        context->signal = TB_EDIT_SIGNAL_BELL;
        return;
    }
    if (context->tab_rang && tb_completion_count(completion) > 1u)
    {
        context->signal = TB_EDIT_SIGNAL_LIST_COMPLETIONS;
        return;
    }
    const tb_text text = tb_edit_buffer_text(context->buffer);
    const size_t matched =
        tb_completion_begin(completion, text, tb_edit_buffer_cursor(context->buffer));
    if (matched == 1u && tb_completion_accept(completion, context->buffer))
    {
        return;
    }
    if (matched > 1u && tb_completion_insert_common(completion, context->buffer))
    {
        return;
    }
    context->next_tab_rang = matched > 1u;
    context->signal = TB_EDIT_SIGNAL_BELL;
}

TB_EDIT_ACTION(tb_edit_possible_completions)
{
    tb_edit_context *context = tb_edit_target(target, keys, count, user);
    context->completing = true;
    if (context->completion == NULL ||
        tb_completion_begin(context->completion, tb_edit_buffer_text(context->buffer),
                            tb_edit_buffer_cursor(context->buffer)) == 0)
    {
        context->signal = TB_EDIT_SIGNAL_BELL;
        return;
    }
    context->signal = TB_EDIT_SIGNAL_LIST_COMPLETIONS;
}

/* Put each candidate in turn in place of the word, the one put in last
 * taken out again. */
static void tb_edit_menu(tb_edit_context *context, bool forward)
{
    tb_completion *completion = context->completion;
    context->completing = true;
    if (completion == NULL)
    {
        context->signal = TB_EDIT_SIGNAL_BELL;
        return;
    }
    if (!context->menu_active || !tb_completion_is_active(completion))
    {
        const size_t matched = tb_completion_begin(completion, tb_edit_buffer_text(context->buffer),
                                                   tb_edit_buffer_cursor(context->buffer));
        if (matched == 0)
        {
            context->signal = TB_EDIT_SIGNAL_BELL;
            return;
        }
        context->menu_active = true;
        context->menu_end = tb_edit_buffer_cursor(context->buffer);
    }
    const size_t index =
        forward ? tb_completion_select_next(completion) : tb_completion_select_previous(completion);
    const tb_text text = tb_completion_at(completion, index)->text;
    const size_t start = tb_completion_start(completion);
    if (tb_edit_buffer_replace(context->buffer, start, context->menu_end, text) != TB_EDIT_OK)
    {
        context->signal = TB_EDIT_SIGNAL_BELL;
        return;
    }
    context->menu_end = start + text.length;
    tb_edit_buffer_set_cursor(context->buffer, context->menu_end);
}

TB_EDIT_ACTION(tb_edit_menu_complete)
{
    tb_edit_menu(tb_edit_target(target, keys, count, user), true);
}

TB_EDIT_ACTION(tb_edit_menu_complete_backward)
{
    tb_edit_menu(tb_edit_target(target, keys, count, user), false);
}

static void tb_edit_start_search(tb_edit_context *context, tb_line_history_direction direction)
{
    if (context->history == NULL)
    {
        context->signal = TB_EDIT_SIGNAL_BELL;
        return;
    }
    tb_line_search_start(context->search, context->history, direction);
    context->searching = true;
}

TB_EDIT_ACTION(tb_edit_reverse_search_history)
{
    tb_edit_start_search(tb_edit_target(target, keys, count, user), TB_LINE_HISTORY_OLDER);
}

TB_EDIT_ACTION(tb_edit_forward_search_history)
{
    tb_edit_start_search(tb_edit_target(target, keys, count, user), TB_LINE_HISTORY_NEWER);
}

TB_EDIT_ACTION(tb_edit_accept_line)
{
    tb_edit_context *context = tb_edit_target(target, keys, count, user);
    const tb_text text = tb_edit_buffer_text(context->buffer);
    if (context->multiline && context->is_complete != NULL &&
        !context->is_complete(text, context->is_complete_user))
    {
        if (tb_edit_buffer_insert(context->buffer, TB_TEXT("\n")) != TB_EDIT_OK)
        {
            context->signal = TB_EDIT_SIGNAL_BELL;
        }
        return;
    }
    context->signal = TB_EDIT_SIGNAL_ACCEPT;
}

TB_EDIT_ACTION(tb_edit_newline)
{
    tb_edit_context *context = tb_edit_target(target, keys, count, user);
    if (!context->multiline || tb_edit_buffer_insert(context->buffer, TB_TEXT("\n")) != TB_EDIT_OK)
    {
        context->signal = TB_EDIT_SIGNAL_BELL;
    }
}

TB_EDIT_ACTION(tb_edit_abort)
{
    tb_edit_context *context = tb_edit_target(target, keys, count, user);
    context->searching = false;
    tb_edit_end_completion(context);
    context->signal = TB_EDIT_SIGNAL_BELL;
}

TB_EDIT_ACTION(tb_edit_clear_screen)
{
    tb_edit_target(target, keys, count, user)->signal = TB_EDIT_SIGNAL_CLEAR_SCREEN;
}

TB_EDIT_ACTION(tb_edit_interrupt)
{
    tb_edit_target(target, keys, count, user)->signal = TB_EDIT_SIGNAL_INTERRUPT;
}

/* The standard actions, and Emacs's keys for each. */
static const struct
{
    const char *name;
    const char *description;
    tb_keymap_function *function;
    const char *keys[3];
} tb_edit_actions[] = {
    {"forward-char", "Move forward a character.", tb_edit_forward_char, {"C-f", "Right", NULL}},
    {"backward-char", "Move back a character.", tb_edit_backward_char, {"C-b", "Left", NULL}},
    {"forward-word",
     "Move to the end of the next word.",
     tb_edit_forward_word,
     {"M-f", "C-Right", NULL}},
    {"backward-word",
     "Move to the start of this word or the one before.",
     tb_edit_backward_word,
     {"M-b", "C-Left", NULL}},
    {"beginning-of-line",
     "Move to the start of the line.",
     tb_edit_beginning_of_line,
     {"C-a", "Home", NULL}},
    {"end-of-line", "Move to the end of the line.", tb_edit_end_of_line, {"C-e", "End", NULL}},
    {"beginning-of-buffer",
     "Move to the start of the text.",
     tb_edit_beginning_of_buffer,
     {"M-<", "C-Home", NULL}},
    {"end-of-buffer",
     "Move to the end of the text.",
     tb_edit_end_of_buffer,
     {"M->", "C-End", NULL}},
    {"previous-line",
     "Move up a line; from the first, recall the older entry.",
     tb_edit_previous_line,
     {"C-p", "Up", NULL}},
    {"next-line",
     "Move down a line; from the last, recall the newer entry.",
     tb_edit_next_line,
     {"C-n", "Down", NULL}},
    {"previous-history", "Recall the older entry.", tb_edit_previous_history, {"M-p", NULL, NULL}},
    {"next-history", "Recall the newer entry.", tb_edit_next_history, {"M-n", NULL, NULL}},
    {"delete-char",
     "Delete the character under the cursor.",
     tb_edit_delete_char,
     {"Delete", NULL, NULL}},
    {"backward-delete-char",
     "Delete the character before the cursor.",
     tb_edit_backward_delete_char,
     {"Backspace", "C-h", NULL}},
    {"delete-char-or-end",
     "Delete the character under the cursor; with no text, end the input.",
     tb_edit_delete_char_or_end,
     {"C-d", NULL, NULL}},
    {"kill-line", "Kill to the end of the line.", tb_edit_kill_line, {"C-k", NULL, NULL}},
    {"backward-kill-line",
     "Kill to the start of the line.",
     tb_edit_backward_kill_line,
     {"C-u", NULL, NULL}},
    {"kill-word", "Kill to the end of the next word.", tb_edit_kill_word, {"M-d", NULL, NULL}},
    {"backward-kill-word",
     "Kill to the start of this word or the one before.",
     tb_edit_backward_kill_word,
     {"M-Backspace", NULL, NULL}},
    {"unix-word-rubout", "Kill back to a space.", tb_edit_unix_word_rubout, {"C-w", NULL, NULL}},
    {"yank", "Paste the newest kill.", tb_edit_yank, {"C-y", NULL, NULL}},
    {"yank-pop",
     "Replace what was pasted with the kill before it.",
     tb_edit_yank_pop,
     {"M-y", NULL, NULL}},
    {"transpose-chars",
     "Swap the characters before and under the cursor.",
     tb_edit_transpose_chars,
     {"C-t", NULL, NULL}},
    {"undo", "Take the last edit back.", tb_edit_undo, {"C-_", "C-x C-u", NULL}},
    {"redo", "Make the last edit taken back again.", tb_edit_redo, {"M-_", NULL, NULL}},
    {"overwrite-mode",
     "Type over the text, or into it.",
     tb_edit_overwrite_mode,
     {"Insert", NULL, NULL}},
    {"complete",
     "Complete the word; again, list what it could be.",
     tb_edit_complete,
     {"Tab", NULL, NULL}},
    {"possible-completions",
     "List what the word could be.",
     tb_edit_possible_completions,
     {"M-?", NULL, NULL}},
    {"menu-complete",
     "Put the next candidate in place of the word.",
     tb_edit_menu_complete,
     {NULL, NULL, NULL}},
    {"menu-complete-backward",
     "Put the candidate before in place of the word.",
     tb_edit_menu_complete_backward,
     {NULL, NULL, NULL}},
    {"reverse-search-history",
     "Search the history, newest first, as the query is typed.",
     tb_edit_reverse_search_history,
     {"C-r", NULL, NULL}},
    {"forward-search-history",
     "Search the history, oldest first, as the query is typed.",
     tb_edit_forward_search_history,
     {"C-s", NULL, NULL}},
    {"accept-line",
     "Take the entry, or with an unfinished one, begin a new line.",
     tb_edit_accept_line,
     {"Enter", NULL, NULL}},
    {"newline", "Begin a new line of the entry.", tb_edit_newline, {"M-Enter", NULL, NULL}},
    {"abort", "End a completion or a search.", tb_edit_abort, {"C-g", NULL, NULL}},
    {"clear-screen", "Clear the screen.", tb_edit_clear_screen, {"C-l", NULL, NULL}},
    {"interrupt", "Abandon the entry.", tb_edit_interrupt, {"C-c", NULL, NULL}},
};

#define TB_EDIT_ACTION_COUNT (sizeof(tb_edit_actions) / sizeof(tb_edit_actions[0]))

void tb_edit_actions_define(tb_keymap *keymap)
{
    TB_ASSERT(keymap != NULL);
    for (size_t index = 0; index < TB_EDIT_ACTION_COUNT; index++)
    {
        tb_keymap_action action = {0};
        action.name = tb_edit_actions[index].name;
        action.description = tb_edit_actions[index].description;
        action.function = tb_edit_actions[index].function;
        const tb_keymap_result defined = tb_keymap_define(keymap, &action);
        TB_ASSERT(defined == TB_KEYMAP_OK);
        (void)defined;
    }
}

void tb_edit_actions_bind_emacs(tb_keymap *keymap)
{
    TB_ASSERT(keymap != NULL);
    tb_edit_actions_define(keymap);
    for (size_t index = 0; index < TB_EDIT_ACTION_COUNT; index++)
    {
        for (size_t key = 0; key < 3u && tb_edit_actions[index].keys[key] != NULL; key++)
        {
            const tb_keymap_result bound = tb_keymap_bind_text(
                keymap, tb_edit_actions[index].keys[key], tb_edit_actions[index].name, NULL);
            TB_ASSERT_MSG(bound == TB_KEYMAP_OK,
                          "Emacs's keys bind in a keymap with nothing in their way");
            (void)bound;
        }
    }
}

/* ---------------------------------------------------------------------------
 * Keys.
 * ------------------------------------------------------------------------- */

static bool tb_edit_is_action(const tb_keymap_match *match, const char *name)
{
    return match->outcome == TB_KEYMAP_BOUND && tb_str_equal(match->action->name, name);
}

/* Run what a key resolved to: its action, or its character. */
static void tb_edit_dispatch(tb_edit_context *context, const tb_keymap_match *match)
{
    if (match->outcome == TB_KEYMAP_BOUND)
    {
        tb_keymap_invoke(match, context);
        return;
    }
    if (match->count == 1u && tb_edit_types(&match->keys[0]))
    {
        tb_edit_type(context, match->keys[0].scalar);
        return;
    }
    context->signal = TB_EDIT_SIGNAL_BELL;
}

/* Take the search's match into the buffer, and end the search. */
static void tb_edit_take_match(tb_edit_context *context)
{
    const size_t index = tb_line_search_index(context->search);
    context->searching = false;
    if (index == TB_LINE_HISTORY_NONE)
    {
        return;
    }
    (void)tb_edit_buffer_set_text(context->buffer,
                                  tb_line_history_at(context->history, index).text);
    tb_edit_buffer_set_cursor(context->buffer, tb_line_search_offset(context->search));
    context->history_index = index;
}

/* A key while a search is on: true when the search took it. */
static bool tb_edit_search_key(tb_edit_context *context, const tb_keymap_match *match)
{
    if (match->outcome == TB_KEYMAP_UNBOUND && match->count == 1u &&
        match->keys[0].key == TB_KEYSTROKE_ESCAPE && match->keys[0].modifiers == 0)
    {
        context->searching = false;
        return true;
    }
    if (match->outcome == TB_KEYMAP_UNBOUND && match->count == 1u && tb_edit_types(&match->keys[0]))
    {
        char bytes[TB_UTF8_MAX_BYTES] = {0};
        const size_t length = tb_utf8_encode(match->keys[0].scalar, bytes, sizeof(bytes));
        (void)tb_line_search_type(context->search, context->history, tb_text_make(bytes, length));
        return true;
    }
    if (tb_edit_is_action(match, "reverse-search-history"))
    {
        (void)tb_line_search_again(context->search, context->history, TB_LINE_HISTORY_OLDER);
        return true;
    }
    if (tb_edit_is_action(match, "forward-search-history"))
    {
        (void)tb_line_search_again(context->search, context->history, TB_LINE_HISTORY_NEWER);
        return true;
    }
    if (tb_edit_is_action(match, "backward-delete-char"))
    {
        (void)tb_line_search_erase(context->search);
        return true;
    }
    if (tb_edit_is_action(match, "abort"))
    {
        context->searching = false;
        return true;
    }
    tb_edit_take_match(context);
    return false;
}

tb_edit_signal tb_edit_context_key(tb_edit_context *context, const tb_keymap *keymap,
                                   tb_keymap_state *state, const tb_keystroke *key)
{
    tb_keymap_match match = TB_ZERO;

    TB_ASSERT(context != NULL && keymap != NULL && state != NULL && key != NULL);
    context->signal = TB_EDIT_SIGNAL_NONE;
    /* A character typed into a search is the query's, whatever it is bound to. */
    const bool searching_types = context->searching && state->count == 0 && tb_edit_types(key);
    const tb_keymap_outcome outcome =
        searching_types ? TB_KEYMAP_UNBOUND : tb_keymap_feed(keymap, state, key, &match);
    if (searching_types)
    {
        match.outcome = TB_KEYMAP_UNBOUND;
        match.keys[0] = *key;
        match.count = 1;
    }
    if (outcome == TB_KEYMAP_PENDING)
    {
        return TB_EDIT_SIGNAL_PENDING;
    }
    if (context->searching && tb_edit_search_key(context, &match))
    {
        return context->signal;
    }
    context->completing = false;
    context->next_tab_rang = false;
    tb_edit_dispatch(context, &match);
    context->tab_rang = context->next_tab_rang;
    if (!context->completing)
    {
        tb_edit_end_completion(context);
    }
    return context->signal;
}

const char *tb_edit_signal_name(tb_edit_signal signal)
{
    switch (signal)
    {
    case TB_EDIT_SIGNAL_NONE:
        return "none";
    case TB_EDIT_SIGNAL_PENDING:
        return "pending";
    case TB_EDIT_SIGNAL_ACCEPT:
        return "accept";
    case TB_EDIT_SIGNAL_INTERRUPT:
        return "interrupt";
    case TB_EDIT_SIGNAL_END:
        return "end";
    case TB_EDIT_SIGNAL_BELL:
        return "bell";
    case TB_EDIT_SIGNAL_CLEAR_SCREEN:
        return "clear screen";
    case TB_EDIT_SIGNAL_LIST_COMPLETIONS:
        return "list completions";
    }
    return "unknown signal";
}
