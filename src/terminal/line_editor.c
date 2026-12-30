/* The line editor of badger/line_editor.h: an edit context's buffer, drawn
 * after its prompt a row for each of its lines, the cursor's row scrolled
 * sideways when it is wider than the terminal, and drawn again whole, in
 * one write, after every key. What a key does is the edit context's. */
#include "badger/line_editor.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/cells.h"
#include "badger/process.h"
#include "badger/str.h"
#include "badger/text_builder.h"
#include "badger/vt.h"

#include <string.h>

/* The history's capacity when the options give none. */
#define TB_LINE_DEFAULT_HISTORY 1000u

/* Bytes read at a time by a plain read. */
#define TB_LINE_PLAIN_CHUNK 512u

/* Style ranges asked of the highlighter at a time. */
#define TB_LINE_SPANS 64u

/* No style: the terminal's default. */
#define TB_LINE_NO_STYLE UINT32_MAX

#define TB_LINE_ESCAPE 0x1Bu

struct tb_line_editor
{
    tb_allocator allocator;
    tb_edit_buffer *buffer;
    tb_line_history *history;
    tb_line_history *own_history; /* NULL when the options gave one. */
    tb_completion *completion;
    tb_completion *own_completion;
    const tb_keymap *keymap;
    tb_keymap *own_keymap;
    tb_edit_context *context;
    bool manual_history;
    char *continuation; /* From the allocator; NULL for none. */
    size_t continuation_length;
    size_t continuation_cells;
    const tb_screen_style *styles;
    size_t style_count;
    tb_screen_colors colors;
    tb_text_builder output;        /* What the next write writes. */
    tb_text_builder search_prompt; /* The prompt of a search, around its query. */
    tb_array *plain;               /* char: bytes a plain read read past its line */
    tb_array *plain_line;          /* char: the line a plain read gave */
    bool plain_ended;
};

/* One read of an entry from a terminal. */
typedef struct tb_line_session
{
    tb_line_editor *editor;
    tb_terminal *terminal;
    const char *prompt;
    size_t prompt_length;
    size_t prompt_cells;
    tb_terminal_size size;
    tb_keymap_state state;
    size_t scroll;     /* The offset of the first grapheme shown of the cursor's row. */
    size_t cursor_row; /* The cursor's row in the last drawing, from its first. */
    size_t rows;       /* The rows of the last drawing; 0 before the first. */
} tb_line_session;

/* ---------------------------------------------------------------------------
 * Plain text, for a plain read.
 * ------------------------------------------------------------------------- */

/* Where an array of no storage points: an empty text, so that offsets from
 * it and copies of no bytes are made on a real address, never on NULL. */
static char tb_line_nothing[1];

static char *tb_line_bytes(const tb_array *text)
{
    char *data = TB_ARRAY_DATA(text, char);
    return data != NULL ? data : tb_line_nothing;
}

static void tb_line_put(tb_array *output, const char *bytes, size_t length)
{
    if (length > 0)
    {
        tb_array_append(output, bytes, length);
    }
}

static void tb_line_set(tb_array *text, const char *bytes, size_t length)
{
    tb_array_clear(text);
    tb_line_put(text, bytes, length);
}

static void tb_line_remove(tb_array *text, size_t start, size_t end)
{
    const size_t length = tb_array_length(text);
    TB_ASSERT(start <= end && end <= length);
    char *data = tb_line_bytes(text);
    memmove(data + start, data + end, length - end);
    tb_array_resize(text, length - (end - start));
}

/* The text, terminated, for a caller that reads it as a string: the
 * terminator is past its length. */
static const char *tb_line_terminated(tb_array *text)
{
    const size_t length = tb_array_length(text);
    TB_ARRAY_PUSH(text, char, '\0');
    tb_array_resize(text, length);
    return tb_line_bytes(text);
}

/* ---------------------------------------------------------------------------
 * The editor.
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

void tb_line_editor_create(const tb_line_editor_options *options, tb_line_editor **editor)
{
    const tb_line_editor_options defaults = {0};
    const tb_line_editor_options *chosen = options != NULL ? options : &defaults;
    const tb_allocator allocator = tb_allocator_resolve(chosen->allocator);

    TB_ASSERT(editor != NULL);
    TB_ASSERT_MSG(chosen->styles != NULL || chosen->style_count == 0,
                  "a count of styles comes with its table");
    tb_line_editor *made = TB_ALLOCATOR_NEW(&allocator, tb_line_editor);
    made->allocator = allocator;
    tb_edit_buffer_create(TB_TEMPORARY(tb_edit_buffer_options, .allocator = &made->allocator),
                          &made->buffer);
    made->history = chosen->history;
    if (made->history == NULL)
    {
        const size_t capacity =
            chosen->history_capacity > 0 ? chosen->history_capacity : TB_LINE_DEFAULT_HISTORY;
        tb_line_history_create(TB_TEMPORARY(tb_line_history_options, .allocator = &made->allocator,
                                            .capacity = capacity),
                               &made->own_history);
        made->history = made->own_history;
    }
    made->completion = chosen->completion;
    if (made->completion == NULL)
    {
        tb_completion_create(TB_TEMPORARY(tb_completion_options, .allocator = &made->allocator),
                             &made->own_completion);
        made->completion = made->own_completion;
    }
    made->keymap = chosen->keymap;
    if (made->keymap == NULL)
    {
        tb_keymap_create(TB_TEMPORARY(tb_keymap_options, .allocator = &made->allocator),
                         &made->own_keymap);
        tb_edit_actions_bind_emacs(made->own_keymap);
        made->keymap = made->own_keymap;
    }
    tb_edit_context_options context = {0};
    context.allocator = &made->allocator;
    context.buffer = made->buffer;
    context.history = made->history;
    context.completion = made->completion;
    context.multiline = chosen->multiline;
    context.is_complete = chosen->is_complete;
    context.is_complete_user = chosen->is_complete_user;
    tb_edit_context_create(&context, &made->context);
    made->manual_history = chosen->manual_history;
    if (chosen->continuation_prompt != NULL)
    {
        made->continuation = tb_str_dup(&made->allocator, chosen->continuation_prompt);
        made->continuation_length = tb_str_length(made->continuation);
        made->continuation_cells =
            tb_line_prompt_cells(made->continuation, made->continuation_length);
    }
    made->styles = chosen->styles;
    made->style_count = chosen->style_count;
    made->colors = chosen->colors;
    if (made->styles != NULL && made->colors == TB_SCREEN_COLORS_AUTOMATIC)
    {
        made->colors = tb_screen_colors_from_environment();
    }
    tb_text_builder_init(&made->output, &made->allocator);
    tb_text_builder_init(&made->search_prompt, &made->allocator);
    made->plain = TB_ARRAY_CREATE(&made->allocator, char);
    made->plain_line = TB_ARRAY_CREATE(&made->allocator, char);
    *editor = made;
}

void tb_line_editor_destroy(tb_line_editor *editor)
{
    if (editor == NULL)
    {
        return;
    }
    tb_edit_context_destroy(editor->context);
    tb_keymap_destroy(editor->own_keymap);
    tb_completion_destroy(editor->own_completion);
    tb_line_history_destroy(editor->own_history);
    tb_edit_buffer_destroy(editor->buffer);
    if (editor->continuation != NULL)
    {
        tb_str_free(&editor->allocator, editor->continuation);
    }
    tb_text_builder_release(&editor->output);
    tb_text_builder_release(&editor->search_prompt);
    tb_array_destroy(editor->plain);
    tb_array_destroy(editor->plain_line);
    const tb_allocator allocator = editor->allocator;
    TB_ALLOCATOR_DELETE(&allocator, tb_line_editor, editor);
}

tb_edit_buffer *tb_line_editor_buffer(const tb_line_editor *editor)
{
    TB_ASSERT(editor != NULL);
    return editor->buffer;
}

tb_line_history *tb_line_editor_history(const tb_line_editor *editor)
{
    TB_ASSERT(editor != NULL);
    return editor->history;
}

tb_completion *tb_line_editor_completion(const tb_line_editor *editor)
{
    TB_ASSERT(editor != NULL);
    return editor->completion;
}

tb_keymap *tb_line_editor_keymap(const tb_line_editor *editor)
{
    TB_ASSERT(editor != NULL);
    return editor->own_keymap;
}

tb_edit_context *tb_line_editor_context(const tb_line_editor *editor)
{
    TB_ASSERT(editor != NULL);
    return editor->context;
}

/* The keys of a terminal, in the order of tb_terminal_key. */
static const tb_keystroke_key tb_line_keys[] = {
    TB_KEYSTROKE_CHARACTER, TB_KEYSTROKE_ENTER,  TB_KEYSTROKE_TAB,    TB_KEYSTROKE_BACKSPACE,
    TB_KEYSTROKE_ESCAPE,    TB_KEYSTROKE_UP,     TB_KEYSTROKE_DOWN,   TB_KEYSTROKE_LEFT,
    TB_KEYSTROKE_RIGHT,     TB_KEYSTROKE_HOME,   TB_KEYSTROKE_END,    TB_KEYSTROKE_PAGE_UP,
    TB_KEYSTROKE_PAGE_DOWN, TB_KEYSTROKE_INSERT, TB_KEYSTROKE_DELETE, TB_KEYSTROKE_F1,
    TB_KEYSTROKE_F2,        TB_KEYSTROKE_F3,     TB_KEYSTROKE_F4,     TB_KEYSTROKE_F5,
    TB_KEYSTROKE_F6,        TB_KEYSTROKE_F7,     TB_KEYSTROKE_F8,     TB_KEYSTROKE_F9,
    TB_KEYSTROKE_F10,       TB_KEYSTROKE_F11,    TB_KEYSTROKE_F12,
};

bool tb_keystroke_from_terminal(const tb_terminal_event *event, tb_keystroke *key)
{
    TB_ASSERT(event != NULL && key != NULL);
    *key = TB_LITERAL(tb_keystroke) TB_ZERO;
    if (event->type != TB_TERMINAL_EVENT_KEY)
    {
        return false;
    }
    TB_ASSERT((size_t)event->key < sizeof(tb_line_keys) / sizeof(tb_line_keys[0]));
    key->key = tb_line_keys[event->key];
    if ((event->modifiers & TB_TERMINAL_MODIFIER_SHIFT) != 0)
    {
        key->modifiers |= TB_KEYSTROKE_SHIFT;
    }
    if ((event->modifiers & TB_TERMINAL_MODIFIER_ALT) != 0)
    {
        key->modifiers |= TB_KEYSTROKE_ALT;
    }
    if ((event->modifiers & TB_TERMINAL_MODIFIER_CONTROL) != 0)
    {
        key->modifiers |= TB_KEYSTROKE_CONTROL;
    }
    if (key->key == TB_KEYSTROKE_CHARACTER)
    {
        key->scalar = event->scalar;
        key->modifiers &= ~(uint32_t)TB_KEYSTROKE_SHIFT;
    }
    return true;
}

/* ---------------------------------------------------------------------------
 * Drawing.
 * ------------------------------------------------------------------------- */

/* The styles of a row, asked of the buffer's highlighter a few ranges at a
 * time as the row is drawn. */
typedef struct tb_line_styler
{
    const tb_line_editor *editor;
    tb_edit_span spans[TB_LINE_SPANS];
    size_t count;
    size_t index;
    size_t end;       /* The row's end. */
    uint32_t current; /* The style the terminal draws in now. */
} tb_line_styler;

static void tb_line_styler_start(tb_line_styler *styler, const tb_line_editor *editor, size_t begin,
                                 size_t end)
{
    styler->editor = editor;
    styler->end = end;
    styler->index = 0;
    styler->current = TB_LINE_NO_STYLE;
    styler->count = tb_edit_buffer_styles(editor->buffer, begin, end, styler->spans, TB_LINE_SPANS);
}

/* The style of the grapheme at an offset, the offsets asked in order. */
static uint32_t tb_line_styler_at(tb_line_styler *styler, size_t offset)
{
    while (styler->index < styler->count && styler->spans[styler->index].end <= offset)
    {
        styler->index++;
    }
    if (styler->index == styler->count && styler->count == TB_LINE_SPANS)
    {
        /* Every range asked for is behind: ask for the next. */
        styler->index = 0;
        styler->count = tb_edit_buffer_styles(styler->editor->buffer, offset, styler->end,
                                              styler->spans, TB_LINE_SPANS);
    }
    if (styler->index < styler->count && styler->spans[styler->index].begin <= offset)
    {
        return styler->spans[styler->index].style;
    }
    return TB_LINE_NO_STYLE;
}

static void tb_line_styler_put(tb_line_styler *styler, tb_text_builder *output, uint32_t style)
{
    const tb_line_editor *editor = styler->editor;
    if (style == styler->current)
    {
        return;
    }
    styler->current = style;
    if (style < editor->style_count)
    {
        tb_vt_style(output, &editor->styles[style], editor->colors);
        return;
    }
    tb_vt_reset_style(output);
}

/* Draw a row of text from `first` to `end`, as much as `room` cells hold,
 * in the buffer's styles when `styled`. */
static void tb_line_draw_row(tb_line_session *session, tb_text text, size_t first, size_t end,
                             size_t room, bool styled)
{
    tb_line_editor *editor = session->editor;
    tb_text_builder *output = &editor->output;
    tb_line_styler styler = {0};
    if (styled)
    {
        tb_line_styler_start(&styler, editor, first, end);
    }
    size_t used = 0;
    size_t offset = first;
    while (offset < end)
    {
        size_t next = 0;
        const unsigned cells = tb_cells_next_grapheme(text.bytes, end, offset, &next);
        if (used + cells > room)
        {
            break;
        }
        if (styled)
        {
            tb_line_styler_put(&styler, output, tb_line_styler_at(&styler, offset));
        }
        tb_text_builder_append(output, tb_text_sub(text, offset, next));
        used += cells;
        offset = next;
    }
    if (styled)
    {
        tb_line_styler_put(&styler, output, TB_LINE_NO_STYLE);
    }
}

/* Keep the cursor's row scrolled so that the cursor is in sight, the last
 * column left empty, so that a full row does not wrap. */
static size_t tb_line_scroll(tb_line_session *session, tb_text text, bool on_buffer,
                             size_t line_start, size_t line_end, size_t cursor, size_t room)
{
    size_t scroll = session->scroll;
    /* A scroll of another row, of a text no longer shown, or left inside a
     * character by an edit before it, starts again at the row's start. */
    const bool elsewhere = scroll < line_start || scroll > line_end;
    if (elsewhere || !on_buffer || !tb_edit_buffer_is_boundary(session->editor->buffer, scroll))
    {
        scroll = line_start;
    }
    if (cursor < scroll)
    {
        scroll = cursor;
    }
    while (tb_cells_of_text(text.bytes + scroll, cursor - scroll) > room)
    {
        size_t next = 0;
        (void)tb_cells_next_grapheme(text.bytes, text.length, scroll, &next);
        scroll = next;
    }
    session->scroll = scroll;
    return scroll;
}

/* The prompt of the search under way: "(reverse-i-search)`query': ". */
static void tb_line_search_prompt(tb_line_editor *editor, const tb_line_search *search)
{
    tb_text_builder *prompt = &editor->search_prompt;
    tb_text_builder_truncate(prompt, 0);
    tb_text_builder_append(prompt, TB_TEXT("("));
    if (tb_line_search_failed(search))
    {
        tb_text_builder_append(prompt, TB_TEXT("failed "));
    }
    if (tb_line_search_direction(search) == TB_LINE_HISTORY_OLDER)
    {
        tb_text_builder_append(prompt, TB_TEXT("reverse-"));
    }
    tb_text_builder_append(prompt, TB_TEXT("i-search)`"));
    tb_text_builder_append(prompt, tb_line_search_query(search));
    tb_text_builder_append(prompt, TB_TEXT("': "));
}

/* Add to the output the entry, or a search's match, a row for each of its
 * lines after the prompt, from the first row of the last drawing; and put
 * the cursor where it is in it. */
static void tb_line_draw(tb_line_session *session)
{
    tb_line_editor *editor = session->editor;
    tb_text_builder *output = &editor->output;
    tb_text text = {0};
    size_t cursor = 0;
    tb_edit_context_shown(editor->context, &text, &cursor);
    const tb_line_search *search = tb_edit_context_search(editor->context);
    const bool on_buffer = search == NULL || tb_line_search_index(search) == TB_LINE_HISTORY_NONE;
    const bool styled = on_buffer && editor->styles != NULL;
    tb_text first_prompt = tb_text_make(session->prompt, session->prompt_length);
    size_t first_cells = session->prompt_cells;
    if (search != NULL)
    {
        tb_line_search_prompt(editor, search);
        first_prompt = tb_text_builder_text(&editor->search_prompt);
        first_cells = tb_line_prompt_cells(first_prompt.bytes, first_prompt.length);
    }
    const size_t columns = session->size.columns;

    tb_vt_cursor_up(output, session->cursor_row);
    tb_text_builder_append_byte(output, '\r');
    size_t row = 0;
    size_t cursor_row = 0;
    size_t cursor_column = 0;
    size_t line_start = 0;
    for (;;)
    {
        size_t line_end = line_start;
        while (line_end < text.length && text.bytes[line_end] != '\n')
        {
            line_end++;
        }
        const tb_text prompt =
            row == 0 ? first_prompt
                     : tb_text_make(editor->continuation, editor->continuation_length);
        const size_t prompt_cells = row == 0 ? first_cells : editor->continuation_cells;
        const size_t room = columns > prompt_cells + 1u ? columns - prompt_cells - 1u : 1u;
        size_t first = line_start;
        if (cursor >= line_start && cursor <= line_end)
        {
            first = tb_line_scroll(session, text, on_buffer, line_start, line_end, cursor, room);
            cursor_row = row;
            cursor_column = prompt_cells + tb_cells_of_text(text.bytes + first, cursor - first);
        }
        tb_text_builder_append(output, prompt);
        tb_line_draw_row(session, text, first, line_end, room, styled);
        tb_vt_erase_line(output, TB_VT_ERASE_TO_END);
        if (line_end == text.length)
        {
            break;
        }
        tb_text_builder_append(output, TB_TEXT("\r\n"));
        row++;
        line_start = line_end + 1u;
    }
    const size_t rows = row + 1u;
    if (session->rows > rows)
    {
        tb_vt_erase_screen(output, TB_VT_ERASE_TO_END);
    }
    tb_vt_cursor_up(output, rows - 1u - cursor_row);
    tb_text_builder_append_byte(output, '\r');
    tb_vt_cursor_forward(output, cursor_column);
    session->rows = rows;
    session->cursor_row = cursor_row;
}

/* Move the cursor below the last row drawn, at the start of a new row. */
static void tb_line_below(tb_line_session *session)
{
    tb_text_builder *output = &session->editor->output;
    if (session->rows > 0)
    {
        tb_vt_cursor_down(output, session->rows - 1u - session->cursor_row);
    }
    tb_text_builder_append(output, TB_TEXT("\r\n"));
    session->rows = 0;
    session->cursor_row = 0;
}

/* List the candidates below the entry, in columns, as many rows as they
 * take. */
static void tb_line_list(tb_line_session *session)
{
    tb_line_editor *editor = session->editor;
    tb_text_builder *output = &editor->output;
    tb_completion_layout layout = {0};
    const size_t width = session->size.columns > 0 ? session->size.columns : 1u;
    tb_completion_layout_of(editor->completion, width, 0, 0, false, &layout);
    tb_line_below(session);
    for (size_t row = 0; row < layout.rows; row++)
    {
        for (size_t column = 0; column < layout.columns; column++)
        {
            const size_t index = tb_completion_layout_item(&layout, row, column);
            if (index == TB_COMPLETION_NONE)
            {
                break;
            }
            const tb_text display = tb_completion_at(editor->completion, index)->display;
            tb_text_builder_append(output, display);
            const bool last =
                column + 1u == layout.columns ||
                tb_completion_layout_item(&layout, row, column + 1u) == TB_COMPLETION_NONE;
            if (last)
            {
                break;
            }
            for (size_t pad = tb_cells_of_text(display.bytes, display.length);
                 pad < layout.column_width; pad++)
            {
                tb_text_builder_append_byte(output, ' ');
            }
        }
        tb_text_builder_append(output, TB_TEXT("\r\n"));
    }
}

static tb_terminal_result tb_line_flush(tb_line_session *session, tb_terminal_error *error)
{
    tb_text_builder *output = &session->editor->output;
    const tb_text bytes = tb_text_builder_text(output);
    const tb_terminal_result result =
        tb_terminal_write(session->terminal, bytes.bytes, bytes.length, error);
    tb_text_builder_truncate(output, 0);
    return result;
}

/* ---------------------------------------------------------------------------
 * Reading.
 * ------------------------------------------------------------------------- */

/* Act on what an event asked, adding what to write to the output: true
 * once the entry is done, with how in `result`. */
static bool tb_line_signal(tb_line_session *session, tb_edit_signal signal, bool was_searching,
                           tb_line_result *result)
{
    tb_text_builder *output = &session->editor->output;
    switch (signal)
    {
    case TB_EDIT_SIGNAL_NONE:
        tb_line_draw(session);
        return false;
    case TB_EDIT_SIGNAL_PENDING:
        return false;
    case TB_EDIT_SIGNAL_BELL:
        tb_text_builder_append_byte(output, '\a');
        tb_line_draw(session);
        return false;
    case TB_EDIT_SIGNAL_CLEAR_SCREEN:
        tb_vt_cursor_to(output, 0, 0);
        tb_vt_erase_screen(output, TB_VT_ERASE_ALL);
        session->rows = 0;
        session->cursor_row = 0;
        tb_line_draw(session);
        return false;
    case TB_EDIT_SIGNAL_LIST_COMPLETIONS:
        tb_line_list(session);
        tb_line_draw(session);
        return false;
    case TB_EDIT_SIGNAL_ACCEPT:
    case TB_EDIT_SIGNAL_INTERRUPT:
    case TB_EDIT_SIGNAL_END:
        break;
    }
    if (was_searching)
    {
        /* The search's prompt goes, and the entry taken stays in sight. */
        tb_line_draw(session);
    }
    if (signal == TB_EDIT_SIGNAL_INTERRUPT)
    {
        tb_text_builder_append(output, TB_TEXT("^C"));
    }
    tb_line_below(session);
    *result = TB_LINE_END;
    if (signal == TB_EDIT_SIGNAL_ACCEPT)
    {
        *result = TB_LINE_OK;
    }
    if (signal == TB_EDIT_SIGNAL_INTERRUPT)
    {
        *result = TB_LINE_INTERRUPTED;
    }
    return true;
}

static bool tb_line_event(tb_line_session *session, const tb_terminal_event *event,
                          tb_line_result *result)
{
    tb_line_editor *editor = session->editor;
    const bool was_searching = tb_edit_context_search(editor->context) != NULL;
    tb_keystroke key = TB_ZERO;
    switch (event->type)
    {
    case TB_TERMINAL_EVENT_KEY:
        (void)tb_keystroke_from_terminal(event, &key);
        return tb_line_signal(
            session, tb_edit_context_key(editor->context, editor->keymap, &session->state, &key),
            was_searching, result);
    case TB_TERMINAL_EVENT_PASTE:
        return tb_line_signal(
            session,
            tb_edit_context_paste(editor->context, tb_text_make(event->paste, event->paste_length)),
            was_searching, result);
    case TB_TERMINAL_EVENT_RESIZE:
        session->size = event->size;
        tb_line_draw(session);
        return false;
    case TB_TERMINAL_EVENT_MOUSE:
    case TB_TERMINAL_EVENT_FOCUS:
        break;
    }
    return false;
}

static tb_line_result tb_line_failed(tb_terminal_error *error, const tb_terminal_error *cause)
{
    if (error != NULL)
    {
        *error = *cause;
    }
    return TB_LINE_SYSTEM_ERROR;
}

/* Read keys until the entry is taken, abandoned or ended. */
static tb_line_result tb_line_run(tb_line_session *session, tb_terminal_error *failure)
{
    tb_line_draw(session);
    if (tb_line_flush(session, failure) != TB_TERMINAL_OK)
    {
        return TB_LINE_SYSTEM_ERROR;
    }
    for (;;)
    {
        tb_terminal_event event = TB_ZERO;
        const tb_terminal_result read =
            tb_terminal_read(session->terminal, TB_TERMINAL_WAIT_FOREVER, &event, failure);
        if (read == TB_TERMINAL_CLOSED || read == TB_TERMINAL_TIMEOUT)
        {
            /* A virtual terminal with nothing more fed has ended too. */
            tb_line_below(session);
            (void)tb_line_flush(session, NULL);
            return TB_LINE_END;
        }
        if (read != TB_TERMINAL_OK)
        {
            return TB_LINE_SYSTEM_ERROR;
        }
        tb_line_result result = TB_LINE_OK;
        const bool done = tb_line_event(session, &event, &result);
        if (tb_line_flush(session, failure) != TB_TERMINAL_OK)
        {
            return TB_LINE_SYSTEM_ERROR;
        }
        if (done)
        {
            return result;
        }
    }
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
    session.state = TB_LITERAL(tb_keymap_state) TB_KEYMAP_STATE_INIT;
    tb_terminal_size_of(terminal, &session.size);
    tb_edit_context_reset(editor->context);
    tb_text_builder_truncate(&editor->output, 0);

    const tb_line_result result = tb_line_run(&session, &failure);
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
        *error = TB_LITERAL(tb_terminal_error) TB_TERMINAL_ERROR_INIT;
    }
    if (result == TB_LINE_OK)
    {
        const tb_text entry = tb_edit_buffer_text(editor->buffer);
        if (!editor->manual_history)
        {
            (void)tb_line_history_add(editor->history, entry, 0);
        }
        *line = entry.bytes;
        *length = entry.length;
    }
    return result;
}

/* The process's standard input, through process.h: what is read when no
 * reader is given. A Windows console's input comes as UTF-8 too. */
static bool tb_line_read_standard_input(void *context, char *bytes, size_t capacity, size_t *length)
{
    (void)context;
    return tb_process_read_input(bytes, capacity, length);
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
            tb_line_set(editor->plain_line, pending, kept);
            tb_line_remove(editor->plain, 0, consumed);
            *line = tb_line_terminated(editor->plain_line);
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
