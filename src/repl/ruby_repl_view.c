/* The Ruby REPL in a GUI: a transcript over an input, entries run on a
 * thread of the view's own. See badger/ruby_repl_view.h.
 *
 * Two threads share a view. The GUI's thread owns the widgets, the keys and
 * the transcript; the view's thread runs entries. The REPL is the GUI's
 * thread's while no entry runs, and the view's thread's while one does:
 * `busy`, under the mutex, says which. What the view's thread writes, and
 * the lines it reads, cross between them under the mutex alone. */

#include "badger/ruby_repl_view.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/cells.h"
#include "badger/completion.h"
#include "badger/edit_actions.h"
#include "badger/edit_buffer.h"
#include "badger/font_catalog.h"
#include "badger/line_history.h"
#include "badger/memory.h"
#include "badger/platform.h"
#include "badger/runtime.h"
#include "badger/str.h"
#include "badger/thread.h"
#include "badger/window_keys.h"

#include <stdint.h>
#include <string.h>

/* The most styled ranges of the input's line, and of the transcript's
 * rows in view, drawn at once. */
#define TB_RUBY_REPL_VIEW_SPANS 256u
/* The most rows of candidates listed under the input. */
#define TB_RUBY_REPL_VIEW_LIST_ROWS 8u
/* The caret's width, in units. */
#define TB_RUBY_REPL_VIEW_CARET 2.0f
/* The font's size when the options give none, in units: a terminal's. */
#define TB_RUBY_REPL_VIEW_FONT_SIZE 14.0f
/* Units scrolled down that still count as at the transcript's end. */
#define TB_RUBY_REPL_VIEW_AT_END 2.0f
/* How far down to scroll to reach the end: the text box keeps it within. */
#define TB_RUBY_REPL_VIEW_FAR 1.0e9f
/* Nanoseconds in a second. */
#define TB_RUBY_REPL_VIEW_NANOSECONDS 1000000000.0

/* A run of what the view's thread wrote, waiting for the GUI's. */
typedef struct tb_ruby_repl_view_run
{
    size_t length;
    uint32_t style;
    tb_script_stream stream;
} tb_ruby_repl_view_run;

/* A range of the transcript in a style of its own. */
typedef struct tb_ruby_repl_view_span
{
    size_t begin;
    size_t end;
    uint32_t style;
} tb_ruby_repl_view_span;

/* A key, or a paste, typed while an entry ran. */
typedef struct tb_ruby_repl_view_typed
{
    tb_keystroke key;
    bool paste;
    size_t offset; /* of a paste, in the type-ahead's text */
    size_t length;
} tb_ruby_repl_view_typed;

/* What the root widget's data holds: its view, until the view goes. */
typedef struct tb_ruby_repl_view_link
{
    tb_ruby_repl_view *view;
} tb_ruby_repl_view_link;

struct tb_ruby_repl_view
{
    tb_ruby_repl *repl;
    tb_script *script;
    tb_script_console console;
    tb_gui *gui;
    tb_widget root;
    tb_widget transcript;
    tb_widget input;
    tb_gui_timer timer;
    bool own_palette;
    tb_vec4 palette[TB_RUBY_REPL_STYLE_COUNT];
    float font_size;
    size_t transcript_limit;
    size_t type_ahead_limit;

    /* The GUI's thread's. */
    tb_window_keys window_keys;
    tb_keymap_state keys;      /* the entry's */
    tb_keymap_state line_keys; /* a line read */
    tb_edit_buffer *line_buffer;
    tb_edit_context *line_context;
    tb_array *typed; /* tb_ruby_repl_view_typed */
    tb_text_builder typed_text;
    tb_array *spans;       /* tb_ruby_repl_view_span, in order */
    tb_text_builder added; /* the transcript's text, gathered for one put */
    bool listing;          /* the completion's candidates are shown */
    bool ended;
    int status;
    bool stopped; /* the view's thread is joined */

    /* Shared, under the mutex. */
    tb_mutex mutex;
    tb_condition wake;
    tb_thread thread;
    bool thread_started;
    tb_text_builder entry;
    bool has_entry;
    bool busy;
    bool quit;
    bool reading;
    bool line_ready;
    bool line_ended;
    tb_text_builder line;
    size_t line_taken;
    tb_text_builder pending;
    tb_array *pending_runs; /* tb_ruby_repl_view_run */
    bool repl_ended;
    int repl_status;
};

/* ---------------------------------------------------------------------------
 * The palette.
 * ------------------------------------------------------------------------- */

static tb_vec4 tb_ruby_repl_view_rgb(uint32_t rgb)
{
    const float red = (float)((rgb >> 16) & 0xffu) / 255.0f;
    const float green = (float)((rgb >> 8) & 0xffu) / 255.0f;
    const float blue = (float)(rgb & 0xffu) / 255.0f;
    return TB_LITERAL(tb_vec4){red, green, blue, 1.0f};
}

void tb_ruby_repl_view_default_palette(bool dark, tb_vec4 *palette)
{
    TB_ASSERT(palette != NULL);
    /* Solarized's accents, which read on its light ground and its dark one
     * alike; the dim ones are its content tones of each. */
    const uint32_t dim = dark ? 0x839496u : 0x93a1a1u;
    for (size_t index = 0; index < TB_RUBY_REPL_STYLE_COUNT; index++)
    {
        palette[index] = TB_LITERAL(tb_vec4){0.0f, 0.0f, 0.0f, 0.0f};
    }
    palette[TB_SCRIPT_TOKEN_KEYWORD] = tb_ruby_repl_view_rgb(0x859900u);
    palette[TB_SCRIPT_TOKEN_CONSTANT] = tb_ruby_repl_view_rgb(0xb58900u);
    palette[TB_SCRIPT_TOKEN_NUMBER] = tb_ruby_repl_view_rgb(0xd33682u);
    palette[TB_SCRIPT_TOKEN_STRING] = tb_ruby_repl_view_rgb(0x2aa198u);
    palette[TB_SCRIPT_TOKEN_SYMBOL] = tb_ruby_repl_view_rgb(0x6c71c4u);
    palette[TB_SCRIPT_TOKEN_REGEXP] = tb_ruby_repl_view_rgb(0xcb4b16u);
    palette[TB_SCRIPT_TOKEN_VARIABLE] = tb_ruby_repl_view_rgb(0x268bd2u);
    palette[TB_SCRIPT_TOKEN_COMMENT] = tb_ruby_repl_view_rgb(dim);
    palette[TB_RUBY_REPL_STYLE_PROMPT] = tb_ruby_repl_view_rgb(0x268bd2u);
    palette[TB_RUBY_REPL_STYLE_NOTE] = tb_ruby_repl_view_rgb(dim);
    palette[TB_RUBY_REPL_STYLE_ERROR] = tb_ruby_repl_view_rgb(0xdc322fu);
    palette[TB_RUBY_REPL_STYLE_BACKTRACE] = tb_ruby_repl_view_rgb(dim);
}

/* Whether a color is dark: text in it is on a light ground. */
static bool tb_ruby_repl_view_is_dark(tb_vec4 color)
{
    return 0.2126f * color.x + 0.7152f * color.y + 0.0722f * color.z < 0.5f;
}

/* The palette for the GUI's appearance now, unless the options gave one:
 * a theme changed while the view lives is followed. */
static void tb_ruby_repl_view_follow_theme(tb_ruby_repl_view *view)
{
    if (!view->own_palette)
    {
        return;
    }
    const tb_style *style = tb_style_of(view->transcript);
    if (style == NULL)
    {
        return;
    }
    /* Dark text is on a light ground. */
    tb_ruby_repl_view_default_palette(!tb_ruby_repl_view_is_dark(style->text_color), view->palette);
}

static tb_vec4 tb_ruby_repl_view_color(const tb_ruby_repl_view *view, uint32_t style, tb_vec4 text)
{
    if (style < TB_RUBY_REPL_STYLE_COUNT && view->palette[style].w > 0.0f)
    {
        return view->palette[style];
    }
    return text;
}

/* ---------------------------------------------------------------------------
 * The view's thread: entries, and what they write and read.
 * ------------------------------------------------------------------------- */

/* Keeps a run for the GUI's thread; the mutex is held. */
static void tb_ruby_repl_view_keep(tb_ruby_repl_view *view, tb_script_stream stream, uint32_t style,
                                   tb_text text)
{
    if (text.length == 0)
    {
        return;
    }
    const size_t count = tb_array_length(view->pending_runs);
    tb_ruby_repl_view_run *runs = TB_ARRAY_DATA(view->pending_runs, tb_ruby_repl_view_run);
    tb_text_builder_append(&view->pending, text);
    if (count > 0 && runs[count - 1].style == style && runs[count - 1].stream == stream)
    {
        runs[count - 1].length += text.length;
        return;
    }
    const tb_ruby_repl_view_run run = {text.length, style, stream};
    tb_array_push(view->pending_runs, &run);
}

static bool tb_ruby_repl_view_write_stream(void *context, tb_script_stream stream,
                                           const char *bytes, size_t length)
{
    tb_ruby_repl_view *view = (tb_ruby_repl_view *)context;
    tb_mutex_lock(&view->mutex);
    tb_ruby_repl_view_keep(view, stream, TB_RUBY_REPL_STYLE_TEXT, tb_text_make(bytes, length));
    tb_mutex_unlock(&view->mutex);
    return true;
}

static void tb_ruby_repl_view_output(tb_script_stream stream, uint32_t style, tb_text text,
                                     void *user)
{
    tb_ruby_repl_view *view = (tb_ruby_repl_view *)user;
    tb_mutex_lock(&view->mutex);
    tb_ruby_repl_view_keep(view, stream, style, text);
    tb_mutex_unlock(&view->mutex);
}

/* Reads input as a terminal's program does: a line the user types, given
 * a part at a time when it is longer than asked for. Ctrl+D, an interrupt,
 * or the view going is the end of the input. */
static bool tb_ruby_repl_view_read_input(void *context, char *bytes, size_t capacity,
                                         size_t *length)
{
    tb_ruby_repl_view *view = (tb_ruby_repl_view *)context;
    *length = 0;
    tb_mutex_lock(&view->mutex);
    if (view->line_taken >= view->line.length)
    {
        tb_text_builder_truncate(&view->line, 0);
        view->line_taken = 0;
        view->line_ready = false;
        view->line_ended = false;
        view->reading = true;
        tb_condition_wake_all(&view->wake);
        while (!view->line_ready && !view->line_ended && !view->quit)
        {
            tb_condition_wait(&view->wake, &view->mutex);
        }
        view->reading = false;
    }
    const size_t left = view->line.length - view->line_taken;
    const size_t given = left < capacity ? left : capacity;
    if (given > 0)
    {
        memcpy(bytes, view->line.bytes + view->line_taken, given);
        view->line_taken += given;
    }
    *length = given;
    tb_mutex_unlock(&view->mutex);
    return true;
}

static bool tb_ruby_repl_view_flush(void *context)
{
    (void)context;
    return true;
}

static void tb_ruby_repl_view_main(void *argument)
{
    tb_ruby_repl_view *view = (tb_ruby_repl_view *)argument;
    tb_text_builder entry = TB_TEXT_BUILDER_INIT;
    tb_mutex_lock(&view->mutex);
    for (;;)
    {
        while (!view->has_entry && !view->quit)
        {
            tb_condition_wait(&view->wake, &view->mutex);
        }
        if (view->quit)
        {
            break;
        }
        tb_text_builder_truncate(&entry, 0);
        tb_text_builder_append(&entry, tb_text_builder_text(&view->entry));
        view->has_entry = false;
        tb_mutex_unlock(&view->mutex);

        const bool goes_on = tb_ruby_repl_submit(view->repl, tb_text_builder_text(&entry));
        const int status = tb_ruby_repl_exit_status(view->repl);

        tb_mutex_lock(&view->mutex);
        if (!goes_on)
        {
            view->repl_ended = true;
            view->repl_status = status;
        }
        view->busy = false;
        tb_condition_wake_all(&view->wake);
    }
    tb_mutex_unlock(&view->mutex);
    tb_text_builder_release(&entry);
}

/* Stops the view's thread: what it runs is interrupted, a line it reads
 * ends, and it is joined. */
static void tb_ruby_repl_view_stop(tb_ruby_repl_view *view)
{
    if (view->stopped)
    {
        return;
    }
    view->stopped = true;
    tb_mutex_lock(&view->mutex);
    view->quit = true;
    tb_condition_wake_all(&view->wake);
    tb_mutex_unlock(&view->mutex);
    tb_script_interrupt(view->script);
    if (view->thread_started)
    {
        tb_thread_join(&view->thread);
        view->thread_started = false;
    }
}

/* ---------------------------------------------------------------------------
 * The transcript.
 * ------------------------------------------------------------------------- */

/* The transcript's text, borrowed until it changes. */
static tb_text tb_ruby_repl_view_transcript_text(const tb_ruby_repl_view *view)
{
    tb_gui_value value = TB_ZERO;
    if (!tb_widget_get(view->transcript, "text", &value) || value.type != TB_GUI_TYPE_TEXT)
    {
        return TB_TEXT("");
    }
    return value.text;
}

/* Gathers a run for the transcript, its style kept as a span; written by
 * tb_ruby_repl_view_flush_added(). Text on the error stream is drawn as an
 * error. */
static void tb_ruby_repl_view_add(tb_ruby_repl_view *view, tb_script_stream stream, uint32_t style,
                                  tb_text text)
{
    if (text.length == 0)
    {
        return;
    }
    const size_t begin = tb_ruby_repl_view_transcript_text(view).length + view->added.length;
    tb_text_builder_append(&view->added, text);
    uint32_t shown = style;
    if (stream == TB_SCRIPT_ERROR && style == TB_RUBY_REPL_STYLE_TEXT)
    {
        shown = TB_RUBY_REPL_STYLE_ERROR;
    }
    if (shown == TB_RUBY_REPL_STYLE_TEXT)
    {
        return;
    }
    const size_t count = tb_array_length(view->spans);
    tb_ruby_repl_view_span *spans = TB_ARRAY_DATA(view->spans, tb_ruby_repl_view_span);
    if (count > 0 && spans[count - 1].end == begin && spans[count - 1].style == shown)
    {
        spans[count - 1].end = begin + text.length;
        return;
    }
    const tb_ruby_repl_view_span span = {begin, begin + text.length, shown};
    tb_array_push(view->spans, &span);
}

/* Drops the oldest lines of the transcript, and their spans, once it holds
 * more than its limit: down to three quarters of it, so that it is cut
 * seldom. */
static void tb_ruby_repl_view_trim(tb_ruby_repl_view *view, tb_text text)
{
    if (text.length <= view->transcript_limit)
    {
        return;
    }
    size_t cut = text.length - view->transcript_limit / 4u * 3u;
    const size_t newline = tb_text_find(text, cut, text.length, TB_TEXT("\n"));
    cut = newline == TB_TEXT_NOT_FOUND ? text.length : newline + 1;
    (void)tb_widget_put_text(view->transcript, 0, cut, TB_TEXT(""));
    tb_ruby_repl_view_span *spans = TB_ARRAY_DATA(view->spans, tb_ruby_repl_view_span);
    const size_t count = tb_array_length(view->spans);
    size_t kept = 0;
    for (size_t index = 0; index < count; index++)
    {
        if (spans[index].end <= cut)
        {
            continue;
        }
        tb_ruby_repl_view_span span = spans[index];
        span.begin = span.begin > cut ? span.begin - cut : 0;
        span.end -= cut;
        spans[kept] = span;
        kept++;
    }
    tb_array_resize(view->spans, kept);
}

/* Writes what was gathered at the transcript's end in one put, keeping the
 * transcript at its end when it was there. */
static void tb_ruby_repl_view_flush_added(tb_ruby_repl_view *view)
{
    if (view->added.length == 0)
    {
        return;
    }
    tb_vec2 offset = {0};
    tb_vec2 content = {0};
    tb_vec2 seen = {0};
    const bool scrolled = tb_text_box_scroll(view->transcript, &offset, &content, &seen);
    const bool at_end = !scrolled || offset.y + seen.y >= content.y - TB_RUBY_REPL_VIEW_AT_END;
    const size_t length = tb_ruby_repl_view_transcript_text(view).length;
    (void)tb_widget_put_text(view->transcript, length, length, tb_text_builder_text(&view->added));
    tb_text_builder_truncate(&view->added, 0);
    tb_ruby_repl_view_trim(view, tb_ruby_repl_view_transcript_text(view));
    if (at_end)
    {
        (void)tb_text_box_scroll_to(view->transcript,
                                    TB_LITERAL(tb_vec2){0.0f, TB_RUBY_REPL_VIEW_FAR});
    }
}

/* Writes a run of the GUI's thread's own, at once. */
static void tb_ruby_repl_view_say(tb_ruby_repl_view *view, uint32_t style, tb_text text)
{
    tb_ruby_repl_view_add(view, TB_SCRIPT_OUTPUT, style, text);
    tb_ruby_repl_view_flush_added(view);
}

static size_t tb_ruby_repl_view_highlight(tb_widget widget, tb_text text, size_t begin, size_t end,
                                          tb_text_box_span *spans, size_t capacity, void *user)
{
    const tb_ruby_repl_view *view = (const tb_ruby_repl_view *)user;
    (void)text;
    const tb_style *style = tb_style_of(widget);
    const tb_vec4 plain =
        style != NULL ? style->text_color : TB_LITERAL(tb_vec4){1.0f, 1.0f, 1.0f, 1.0f};
    const tb_ruby_repl_view_span *kept = TB_ARRAY_DATA(view->spans, tb_ruby_repl_view_span);
    const size_t count = tb_array_length(view->spans);
    /* The first span that ends after `begin`: spans are in order. */
    size_t low = 0;
    size_t high = count;
    while (low < high)
    {
        const size_t middle = low + (high - low) / 2u;
        if (kept[middle].end <= begin)
        {
            low = middle + 1;
        }
        else
        {
            high = middle;
        }
    }
    size_t written = 0;
    for (size_t index = low; index < count && written < capacity; index++)
    {
        if (kept[index].begin >= end)
        {
            break;
        }
        spans[written].begin = kept[index].begin;
        spans[written].end = kept[index].end;
        spans[written].color = tb_ruby_repl_view_color(view, kept[index].style, plain);
        written++;
    }
    return written;
}

/* Takes what the view's thread wrote. */
static void tb_ruby_repl_view_take_output(tb_ruby_repl_view *view)
{
    tb_mutex_lock(&view->mutex);
    const tb_ruby_repl_view_run *runs = TB_ARRAY_DATA(view->pending_runs, tb_ruby_repl_view_run);
    const size_t count = tb_array_length(view->pending_runs);
    size_t at = 0;
    for (size_t index = 0; index < count; index++)
    {
        const tb_text text = tb_text_make(view->pending.bytes + at, runs[index].length);
        tb_ruby_repl_view_add(view, runs[index].stream, runs[index].style, text);
        at += runs[index].length;
    }
    tb_text_builder_truncate(&view->pending, 0);
    tb_array_clear(view->pending_runs);
    tb_mutex_unlock(&view->mutex);
    tb_ruby_repl_view_flush_added(view);
}

/* ---------------------------------------------------------------------------
 * Keys.
 * ------------------------------------------------------------------------- */

static bool tb_ruby_repl_view_is_busy(tb_ruby_repl_view *view)
{
    tb_mutex_lock(&view->mutex);
    const bool busy = view->busy;
    tb_mutex_unlock(&view->mutex);
    return busy;
}

/* Hands an entry to the view's thread. */
static void tb_ruby_repl_view_run_entry(tb_ruby_repl_view *view, tb_text entry)
{
    /* An interrupt left from the entry before stops none; one asked for
     * from now on, before the entry has begun, stops it as it begins. */
    tb_script_interrupt_clear(view->script);
    tb_mutex_lock(&view->mutex);
    tb_text_builder_truncate(&view->entry, 0);
    tb_text_builder_append(&view->entry, entry);
    view->has_entry = true;
    view->busy = true;
    tb_condition_wake_all(&view->wake);
    tb_mutex_unlock(&view->mutex);
}

/* What a signal of the entry's context asks of the view. */
static tb_edit_signal tb_ruby_repl_view_signal(tb_ruby_repl_view *view, tb_edit_signal signal)
{
    tb_edit_context *context = tb_ruby_repl_context(view->repl);
    const tb_completion *completion = tb_ruby_repl_completion(view->repl);
    view->listing = signal == TB_EDIT_SIGNAL_LIST_COMPLETIONS ||
                    (view->listing && tb_completion_is_active(completion));
    if (signal == TB_EDIT_SIGNAL_ACCEPT)
    {
        tb_text entry = tb_text_copy(NULL, tb_edit_buffer_text(tb_ruby_repl_buffer(view->repl)));
        tb_edit_context_reset(context);
        view->listing = false;
        if (tb_text_trim(entry, TB_TEXT(" \t\r\n")).length > 0)
        {
            tb_ruby_repl_view_run_entry(view, entry);
        }
        tb_text_free(NULL, entry);
    }
    else if (signal == TB_EDIT_SIGNAL_INTERRUPT)
    {
        tb_edit_context_reset(context);
        view->listing = false;
    }
    else if (signal == TB_EDIT_SIGNAL_END)
    {
        tb_ruby_repl_end(view->repl, 0);
        view->ended = true;
        view->status = 0;
        tb_ruby_repl_view_say(view, TB_RUBY_REPL_STYLE_NOTE, TB_TEXT("The REPL has ended.\n"));
    }
    else if (signal == TB_EDIT_SIGNAL_CLEAR_SCREEN)
    {
        tb_widget_set_text(view->transcript, "");
        tb_array_clear(view->spans);
    }
    (void)tb_widget_request_layout(view->input);
    return signal;
}

static bool tb_ruby_repl_view_is_control_c(const tb_keystroke *key)
{
    return key->key == TB_KEYSTROKE_CHARACTER && key->scalar == 'c' &&
           key->modifiers == TB_KEYSTROKE_CONTROL;
}

/* A key for a line an entry reads: Enter gives it, Ctrl+D on an empty one
 * ends the input. */
static tb_edit_signal tb_ruby_repl_view_line_key(tb_ruby_repl_view *view, const tb_keystroke *key)
{
    const tb_edit_signal signal = tb_edit_context_key(
        view->line_context, tb_ruby_repl_keymap(view->repl), &view->line_keys, key);
    if (signal == TB_EDIT_SIGNAL_ACCEPT || signal == TB_EDIT_SIGNAL_END)
    {
        const tb_text line = tb_edit_buffer_text(view->line_buffer);
        if (signal == TB_EDIT_SIGNAL_ACCEPT)
        {
            /* What was typed stays in the transcript, as at a terminal. */
            tb_ruby_repl_view_add(view, TB_SCRIPT_OUTPUT, TB_RUBY_REPL_STYLE_TEXT, line);
            tb_ruby_repl_view_say(view, TB_RUBY_REPL_STYLE_TEXT, TB_TEXT("\n"));
        }
        tb_mutex_lock(&view->mutex);
        tb_text_builder_truncate(&view->line, 0);
        if (signal == TB_EDIT_SIGNAL_ACCEPT)
        {
            tb_text_builder_append(&view->line, line);
            tb_text_builder_append_byte(&view->line, '\n');
            view->line_ready = true;
        }
        else
        {
            view->line_ended = true;
        }
        view->line_taken = 0;
        /* No longer read from the moment it is given, so that a wait for the
         * entry does not end on the read just answered. */
        view->reading = false;
        tb_condition_wake_all(&view->wake);
        tb_mutex_unlock(&view->mutex);
        tb_edit_context_reset(view->line_context);
    }
    return signal;
}

/* Keeps a key, or a paste, to type once the entry running ends. */
static tb_edit_signal tb_ruby_repl_view_keep_typed(tb_ruby_repl_view *view, const tb_keystroke *key,
                                                   tb_text paste)
{
    if (tb_array_length(view->typed) >= view->type_ahead_limit)
    {
        return TB_EDIT_SIGNAL_BELL;
    }
    tb_ruby_repl_view_typed typed = TB_ZERO;
    if (key != NULL)
    {
        typed.key = *key;
    }
    else
    {
        typed.paste = true;
        typed.offset = view->typed_text.length;
        typed.length = paste.length;
        tb_text_builder_append(&view->typed_text, paste);
    }
    tb_array_push(view->typed, &typed);
    return TB_EDIT_SIGNAL_NONE;
}

/* Whether what is typed now waits: an entry runs, or keys typed before it are
 * still kept, which go first even when the entry has just ended. */
static bool tb_ruby_repl_view_keeps_typed(const tb_ruby_repl_view *view, bool busy)
{
    return busy || tb_array_length(view->typed) > 0;
}

/* Types a key into the entry; none runs. */
static tb_edit_signal tb_ruby_repl_view_entry_key(tb_ruby_repl_view *view, const tb_keystroke *key)
{
    const tb_edit_signal signal = tb_edit_context_key(
        tb_ruby_repl_context(view->repl), tb_ruby_repl_keymap(view->repl), &view->keys, key);
    return tb_ruby_repl_view_signal(view, signal);
}

/* Pastes into the entry; none runs. */
static void tb_ruby_repl_view_entry_paste(tb_ruby_repl_view *view, tb_text text)
{
    const tb_edit_signal signal = tb_edit_context_paste(tb_ruby_repl_context(view->repl), text);
    (void)tb_ruby_repl_view_signal(view, signal);
}

tb_edit_signal tb_ruby_repl_view_key(tb_ruby_repl_view *view, const tb_keystroke *key)
{
    TB_ASSERT(view != NULL && key != NULL);
    if (view->ended)
    {
        return TB_EDIT_SIGNAL_END;
    }
    tb_mutex_lock(&view->mutex);
    const bool busy = view->busy;
    const bool reading = view->reading;
    tb_mutex_unlock(&view->mutex);
    if (busy && tb_ruby_repl_view_is_control_c(key))
    {
        tb_ruby_repl_view_interrupt(view);
        return TB_EDIT_SIGNAL_INTERRUPT;
    }
    if (reading)
    {
        return tb_ruby_repl_view_line_key(view, key);
    }
    if (tb_ruby_repl_view_keeps_typed(view, busy))
    {
        return tb_ruby_repl_view_keep_typed(view, key, TB_TEXT(""));
    }
    return tb_ruby_repl_view_entry_key(view, key);
}

void tb_ruby_repl_view_paste(tb_ruby_repl_view *view, tb_text text)
{
    TB_ASSERT(view != NULL);
    if (view->ended || text.length == 0)
    {
        return;
    }
    tb_mutex_lock(&view->mutex);
    const bool busy = view->busy;
    const bool reading = view->reading;
    tb_mutex_unlock(&view->mutex);
    if (reading)
    {
        (void)tb_edit_context_paste(view->line_context, text);
        return;
    }
    if (tb_ruby_repl_view_keeps_typed(view, busy))
    {
        (void)tb_ruby_repl_view_keep_typed(view, NULL, text);
        return;
    }
    tb_ruby_repl_view_entry_paste(view, text);
}

/* Types the keys kept while an entry ran, until one runs another. */
static void tb_ruby_repl_view_type_ahead(tb_ruby_repl_view *view)
{
    const size_t count = tb_array_length(view->typed);
    size_t index = 0;
    while (index < count && !view->ended && !tb_ruby_repl_view_is_busy(view))
    {
        const tb_ruby_repl_view_typed typed =
            TB_ARRAY_DATA(view->typed, tb_ruby_repl_view_typed)[index];
        index++;
        if (typed.paste)
        {
            tb_ruby_repl_view_entry_paste(
                view, tb_text_make(view->typed_text.bytes + typed.offset, typed.length));
        }
        else
        {
            (void)tb_ruby_repl_view_entry_key(view, &typed.key);
        }
    }
    if (index == 0)
    {
        return;
    }
    /* What is left waits for the entry the keys ran. */
    tb_array *left = view->typed;
    const size_t remaining = count - index;
    tb_ruby_repl_view_typed *kept = TB_ARRAY_DATA(left, tb_ruby_repl_view_typed);
    for (size_t at = 0; at < remaining; at++)
    {
        kept[at] = kept[index + at];
    }
    tb_array_resize(left, remaining);
    if (remaining == 0)
    {
        tb_text_builder_truncate(&view->typed_text, 0);
    }
}

void tb_ruby_repl_view_interrupt(tb_ruby_repl_view *view)
{
    TB_ASSERT(view != NULL);
    tb_mutex_lock(&view->mutex);
    const bool busy = view->busy;
    if (busy && view->reading)
    {
        view->line_ended = true;
        view->reading = false;
        tb_condition_wake_all(&view->wake);
    }
    tb_mutex_unlock(&view->mutex);
    if (busy)
    {
        tb_script_interrupt(view->script);
    }
}

void tb_ruby_repl_view_poll(tb_ruby_repl_view *view)
{
    TB_ASSERT(view != NULL);
    if (view->stopped)
    {
        return;
    }
    tb_ruby_repl_view_follow_theme(view);
    tb_ruby_repl_view_take_output(view);
    tb_mutex_lock(&view->mutex);
    const bool busy = view->busy;
    const bool ended = view->repl_ended;
    const int status = view->repl_status;
    tb_mutex_unlock(&view->mutex);
    if (busy)
    {
        return;
    }
    if (ended && !view->ended)
    {
        view->ended = true;
        view->status = status;
        tb_text_builder note = TB_TEXT_BUILDER_INIT;
        (void)tb_text_builder_append_format(&note, "The REPL has ended with status %d.\n", status);
        tb_ruby_repl_view_say(view, TB_RUBY_REPL_STYLE_NOTE, tb_text_builder_text(&note));
        tb_text_builder_release(&note);
        tb_array_clear(view->typed);
        (void)tb_widget_request_layout(view->input);
        return;
    }
    if (tb_array_length(view->typed) > 0)
    {
        tb_ruby_repl_view_type_ahead(view);
        tb_ruby_repl_view_take_output(view);
    }
}

static void tb_ruby_repl_view_tick(tb_gui *gui, double seconds, void *user)
{
    (void)gui;
    (void)seconds;
    tb_ruby_repl_view_poll((tb_ruby_repl_view *)user);
}

/* ---------------------------------------------------------------------------
 * The input's kind.
 * ------------------------------------------------------------------------- */

typedef struct tb_ruby_repl_input
{
    tb_ruby_repl_view *view;
} tb_ruby_repl_input;

static const tb_style_element tb_ruby_repl_input_elements[] = {
    {"selection", TB_STYLE_COLOR},
    {"placeholder_color", TB_STYLE_COLOR},
    {"caret_color", TB_STYLE_COLOR},
};

/* The input is drawn as an entry is, by any theme. */
static const tb_widget_style_desc tb_ruby_repl_input_style = {
    .name = "Entry",
    .states = TB_WIDGET_HOVERED | TB_WIDGET_FOCUSED | TB_WIDGET_DISABLED | TB_WIDGET_FOCUS_VISIBLE,
    .elements = tb_ruby_repl_input_elements,
    .element_count = sizeof(tb_ruby_repl_input_elements) / sizeof(tb_ruby_repl_input_elements[0])};

static tb_font_spec tb_ruby_repl_view_font(const tb_ruby_repl_view *view)
{
    tb_font_spec font = TB_ZERO;
    font.role = TB_FONT_ROLE_MONOSPACE;
    font.weight = TB_FONT_WEIGHT_REGULAR;
    font.size = view->font_size;
    return font;
}

/* A cell of the monospace font, in units: its width and a line's height. */
static tb_vec2 tb_ruby_repl_view_cell(const tb_ruby_repl_view *view, tb_widget widget)
{
    tb_gui_text_block block = TB_ZERO;
    block.text = TB_TEXT("MMMMMMMMMM");
    block.font = tb_ruby_repl_view_font(view);
    const tb_vec2 size = tb_widget_measure_text(widget, &block);
    const float height = size.y > 0.0f ? size.y : view->font_size * 1.25f;
    const float width = size.x > 0.0f ? size.x / 10.0f : view->font_size * 0.6f;
    return TB_LITERAL(tb_vec2){width, height};
}

/* How the input is now: what it shows, a row for each line of the entry
 * and of the candidates. */
typedef struct tb_ruby_repl_view_shown
{
    tb_text text;
    size_t cursor;
    bool searching;
    bool reading;
    bool running;
    size_t lines;
    size_t list_rows;
} tb_ruby_repl_view_shown;

static size_t tb_ruby_repl_view_count_lines(tb_text text)
{
    size_t lines = 1;
    for (size_t index = 0; index < text.length; index++)
    {
        if (text.bytes[index] == '\n')
        {
            lines++;
        }
    }
    return lines;
}

static tb_ruby_repl_view_shown tb_ruby_repl_view_now(tb_ruby_repl_view *view, size_t width_cells,
                                                     tb_completion_layout *layout)
{
    tb_ruby_repl_view_shown shown = TB_ZERO;
    tb_mutex_lock(&view->mutex);
    shown.running = view->busy;
    shown.reading = view->reading;
    tb_mutex_unlock(&view->mutex);
    shown.lines = 1;
    if (view->ended)
    {
        return shown;
    }
    if (shown.reading)
    {
        tb_edit_context_shown(view->line_context, &shown.text, &shown.cursor);
        shown.lines = tb_ruby_repl_view_count_lines(shown.text);
        return shown;
    }
    if (shown.running)
    {
        return shown;
    }
    const tb_edit_context *context = tb_ruby_repl_context(view->repl);
    tb_edit_context_shown(context, &shown.text, &shown.cursor);
    shown.searching = tb_edit_context_search(context) != NULL;
    shown.lines = tb_ruby_repl_view_count_lines(shown.text);
    const tb_completion *completion = tb_ruby_repl_completion(view->repl);
    if (view->listing && tb_completion_is_active(completion) && tb_completion_count(completion) > 0)
    {
        tb_completion_layout_of(completion, width_cells > 0 ? width_cells : 1,
                                TB_RUBY_REPL_VIEW_LIST_ROWS, 0, false, layout);
        shown.list_rows = layout->rows + (layout->pages > 1 ? 1u : 0u);
    }
    return shown;
}

static tb_vec2 tb_ruby_repl_input_measure(tb_widget widget, const void *data)
{
    const tb_ruby_repl_input *input = (const tb_ruby_repl_input *)data;
    tb_ruby_repl_view *view = input->view;
    if (view == NULL)
    {
        return TB_LITERAL(tb_vec2){0.0f, 0.0f};
    }
    const tb_vec2 cell = tb_ruby_repl_view_cell(view, widget);
    const tb_canvas_rect rect = tb_widget_rect(widget);
    const size_t width_cells = cell.x > 0.0f ? (size_t)(rect.width / cell.x) : 80u;
    tb_completion_layout layout = {0};
    const tb_ruby_repl_view_shown shown = tb_ruby_repl_view_now(view, width_cells, &layout);
    const size_t rows = shown.lines + shown.list_rows;
    return TB_LITERAL(tb_vec2){cell.x * 20.0f, cell.y * (float)rows};
}

static tb_gui_edges tb_ruby_repl_input_insets(tb_widget widget, const void *data)
{
    (void)data;
    const tb_style *style = tb_style_of(widget);
    if (style == NULL)
    {
        return TB_LITERAL(tb_gui_edges){0};
    }
    const float border = style->border_width;
    return TB_LITERAL(tb_gui_edges){style->padding.left + border, style->padding.top + border,
                                    style->padding.right + border, style->padding.bottom + border};
}

/* Draws text at a cell of a row, in a color. */
static void tb_ruby_repl_view_text_at(const tb_ruby_repl_view *view, tb_gui_paint *paint,
                                      tb_canvas_rect inner, tb_vec2 cell, size_t row, size_t column,
                                      tb_text text, tb_vec4 color)
{
    if (text.length == 0)
    {
        return;
    }
    tb_gui_text_block block = TB_ZERO;
    block.text = text;
    block.font = tb_ruby_repl_view_font(view);
    block.anchor = TB_GUI_ANCHOR_NW;
    const float x = inner.x + (float)column * cell.x;
    const float y = inner.y + (float)row * cell.y;
    const tb_canvas_rect rect = {x, y, inner.x + inner.width - x, cell.y};
    if (rect.width <= 0.0f)
    {
        return;
    }
    tb_gui_paint_text(paint, &block, rect, color);
}

/* Draws a line of the entry: its prompt, then its text in its tokens'
 * styles; returns the cells its prompt takes. */
static size_t tb_ruby_repl_view_draw_line(const tb_ruby_repl_view *view, tb_gui_paint *paint,
                                          tb_canvas_rect inner, tb_vec2 cell, size_t row,
                                          tb_text prompt, tb_text text, size_t line_begin,
                                          bool styled, tb_vec4 plain)
{
    const size_t prompt_cells = tb_cells_of_text(prompt.bytes, prompt.length);
    tb_ruby_repl_view_text_at(view, paint, inner, cell, row, 0, prompt,
                              tb_ruby_repl_view_color(view, TB_RUBY_REPL_STYLE_PROMPT, plain));
    tb_edit_span spans[TB_RUBY_REPL_VIEW_SPANS] = TB_ZERO;
    size_t count = 0;
    if (styled)
    {
        count = tb_edit_buffer_styles(tb_ruby_repl_buffer(view->repl), line_begin,
                                      line_begin + text.length, spans, TB_RUBY_REPL_VIEW_SPANS);
    }
    size_t at = 0;
    size_t column = prompt_cells;
    for (size_t index = 0; index <= count; index++)
    {
        const size_t span_begin = index < count ? spans[index].begin - line_begin : text.length;
        const tb_text before = tb_text_sub(text, at, span_begin);
        tb_ruby_repl_view_text_at(view, paint, inner, cell, row, column, before, plain);
        column += tb_cells_of_text(before.bytes, before.length);
        if (index == count)
        {
            break;
        }
        const size_t span_end = spans[index].end - line_begin;
        const tb_text styled_text = tb_text_sub(text, span_begin, span_end);
        tb_ruby_repl_view_text_at(view, paint, inner, cell, row, column, styled_text,
                                  tb_ruby_repl_view_color(view, spans[index].style, plain));
        column += tb_cells_of_text(styled_text.bytes, styled_text.length);
        at = span_end;
    }
    return prompt_cells;
}

/* The prompt of a search of the history: "(reverse-i-search)`query': ". */
static void tb_ruby_repl_view_search_prompt(const tb_ruby_repl_view *view, tb_text_builder *prompt)
{
    const tb_line_search *search = tb_edit_context_search(tb_ruby_repl_context(view->repl));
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

static void tb_ruby_repl_view_draw_list(const tb_ruby_repl_view *view, tb_gui_paint *paint,
                                        tb_canvas_rect inner, tb_vec2 cell, size_t first_row,
                                        const tb_completion_layout *layout, const tb_style *style)
{
    const tb_completion *completion = tb_ruby_repl_completion(view->repl);
    const size_t selected = tb_completion_selected(completion);
    const tb_vec4 dim = tb_ruby_repl_view_color(view, TB_RUBY_REPL_STYLE_NOTE, style->text_color);
    const tb_vec4 selection = tb_style_color(style, 0);
    for (size_t row = 0; row < layout->rows; row++)
    {
        for (size_t column = 0; column < layout->columns; column++)
        {
            const size_t index = tb_completion_layout_item(layout, row, column);
            if (index == TB_COMPLETION_NONE)
            {
                continue;
            }
            const tb_completion_candidate *candidate = tb_completion_at(completion, index);
            const tb_text display =
                candidate->display.length > 0 ? candidate->display : candidate->text;
            const size_t at = column * layout->column_width;
            if (index == selected && selection.w > 0.0f)
            {
                const tb_canvas_rect band = {
                    inner.x + (float)at * cell.x, inner.y + (float)(first_row + row) * cell.y,
                    (float)tb_cells_of_text(display.bytes, display.length) * cell.x, cell.y};
                tb_gui_paint_fill(paint, band, 0.0f, selection);
            }
            tb_ruby_repl_view_text_at(view, paint, inner, cell, first_row + row, at, display,
                                      style->text_color);
        }
    }
    if (layout->pages > 1)
    {
        tb_text_builder more = TB_TEXT_BUILDER_INIT;
        (void)tb_text_builder_append_format(&more, "and %zu more; Tab again goes through them",
                                            tb_completion_count(completion) - layout->count);
        tb_ruby_repl_view_text_at(view, paint, inner, cell, first_row + layout->rows, 0,
                                  tb_text_builder_text(&more), dim);
        tb_text_builder_release(&more);
    }
}

static void tb_ruby_repl_input_draw(tb_widget widget, const void *data, tb_gui_paint *paint)
{
    const tb_ruby_repl_input *input = (const tb_ruby_repl_input *)data;
    tb_ruby_repl_view *view = input->view;
    const tb_style *style = tb_style_of(widget);
    const tb_canvas_rect rect = tb_gui_paint_rect(paint);
    tb_gui_paint_box(paint, rect, style);
    if (view == NULL || style == NULL)
    {
        return;
    }
    const tb_gui_edges insets = tb_ruby_repl_input_insets(widget, data);
    const tb_canvas_rect inner = {rect.x + insets.left, rect.y + insets.top,
                                  rect.width - insets.left - insets.right,
                                  rect.height - insets.top - insets.bottom};
    const tb_vec2 cell = tb_ruby_repl_view_cell(view, widget);
    const size_t width_cells = cell.x > 0.0f ? (size_t)(inner.width / cell.x) : 80u;
    tb_completion_layout layout = {0};
    const tb_ruby_repl_view_shown shown = tb_ruby_repl_view_now(view, width_cells, &layout);
    const tb_vec4 plain = style->text_color;
    const tb_vec4 dim = tb_ruby_repl_view_color(view, TB_RUBY_REPL_STYLE_NOTE, plain);
    if (view->ended)
    {
        tb_ruby_repl_view_text_at(view, paint, inner, cell, 0, 0, TB_TEXT("The REPL has ended."),
                                  dim);
        return;
    }
    if (shown.running && !shown.reading)
    {
        tb_ruby_repl_view_text_at(view, paint, inner, cell, 0, 0,
                                  TB_TEXT("Running... Ctrl+C interrupts it."), dim);
        return;
    }
    tb_text_builder search_prompt = TB_TEXT_BUILDER_INIT;
    if (shown.searching)
    {
        tb_ruby_repl_view_search_prompt(view, &search_prompt);
    }
    const bool focused = (tb_widget_state(widget) & TB_WIDGET_FOCUSED) != 0;
    const tb_vec4 caret_color = tb_style_color(style, 2);
    tb_text_splitter lines = tb_text_split(shown.text, TB_TEXT("\n"));
    tb_text line = {0};
    size_t row = 0;
    size_t line_begin = 0;
    while (tb_text_split_next(&lines, &line))
    {
        tb_text prompt = {0};
        if (shown.searching)
        {
            prompt = row == 0 ? tb_text_builder_text(&search_prompt) : TB_TEXT("");
        }
        else if (!shown.reading)
        {
            prompt = tb_text_from_cstr(tb_ruby_repl_prompt(view->repl, row));
        }
        const bool styled = !shown.reading && !shown.searching;
        const size_t prompt_cells = tb_ruby_repl_view_draw_line(
            view, paint, inner, cell, row, prompt, line, line_begin, styled, plain);
        const size_t line_end = line_begin + line.length;
        if (focused && shown.cursor >= line_begin && shown.cursor <= line_end)
        {
            const tb_text before = tb_text_sub(line, 0, shown.cursor - line_begin);
            const size_t column = prompt_cells + tb_cells_of_text(before.bytes, before.length);
            const tb_canvas_rect caret = {inner.x + (float)column * cell.x,
                                          inner.y + (float)row * cell.y, TB_RUBY_REPL_VIEW_CARET,
                                          cell.y};
            tb_gui_paint_fill(paint, caret, 0.0f, caret_color.w > 0.0f ? caret_color : plain);
        }
        line_begin = line_end + 1;
        row++;
    }
    tb_text_builder_release(&search_prompt);
    if (shown.list_rows > 0)
    {
        tb_ruby_repl_view_draw_list(view, paint, inner, cell, row, &layout, style);
    }
}

/* Whether a keystroke pastes, by the keys of each system. */
static bool tb_ruby_repl_view_is_paste(const tb_keystroke *key)
{
    const bool v = key->key == TB_KEYSTROKE_CHARACTER && key->scalar == 'v';
    if (v && (key->modifiers == TB_KEYSTROKE_SUPER || key->modifiers == TB_KEYSTROKE_CONTROL))
    {
        return true;
    }
    if (key->key == TB_KEYSTROKE_CHARACTER && key->scalar == 'V' &&
        key->modifiers == TB_KEYSTROKE_CONTROL)
    {
        return true;
    }
    return key->key == TB_KEYSTROKE_INSERT && key->modifiers == TB_KEYSTROKE_SHIFT;
}

static void tb_ruby_repl_view_type_key(tb_ruby_repl_view *view, const tb_keystroke *key)
{
    if (tb_ruby_repl_view_is_paste(key))
    {
        tb_ruby_repl_view_paste(view, tb_gui_clipboard(view->gui));
        return;
    }
    (void)tb_ruby_repl_view_key(view, key);
}

static bool tb_ruby_repl_input_event(tb_widget widget, void *data, const tb_gui_event *event)
{
    tb_ruby_repl_input *input = (tb_ruby_repl_input *)data;
    tb_ruby_repl_view *view = input->view;
    if (view == NULL || view->stopped)
    {
        return false;
    }
    if (event->kind == TB_GUI_EVENT_FOCUS_OUT)
    {
        view->window_keys = TB_LITERAL(tb_window_keys) TB_WINDOW_KEYS_INIT;
        return false;
    }
    if (event->kind == TB_GUI_EVENT_PRESS)
    {
        (void)tb_widget_focus(widget);
        return true;
    }
    if (event->kind == TB_GUI_EVENT_KEY)
    {
        if (event->key == TB_KEY_ESCAPE)
        {
            if (!tb_ruby_repl_view_wants_escape(view))
            {
                return false;
            }
            /* Escape ends what it can, as Ctrl+G does. */
            const tb_keystroke end_it = TB_KEYSTROKE_CHAR('g', TB_KEYSTROKE_CONTROL);
            (void)tb_ruby_repl_view_key(view, &end_it);
            return true;
        }
        tb_keystroke key = TB_ZERO;
        if (!tb_window_keys_down(&view->window_keys, event->key, event->modifiers, &key))
        {
            /* Its text comes; a key no keystroke names is not the input's. */
            return true;
        }
        if (view->ended)
        {
            return false;
        }
        tb_ruby_repl_view_type_key(view, &key);
        (void)tb_widget_request_layout(widget);
        return true;
    }
    if (event->kind == TB_GUI_EVENT_TEXT && event->text != NULL)
    {
        tb_keystroke keys[TB_WINDOW_KEYS_MOST] = TB_ZERO;
        const size_t count = tb_window_keys_text(&view->window_keys, tb_text_from_cstr(event->text),
                                                 keys, TB_WINDOW_KEYS_MOST);
        for (size_t index = 0; index < count; index++)
        {
            tb_ruby_repl_view_type_key(view, &keys[index]);
        }
        (void)tb_widget_request_layout(widget);
        return true;
    }
    return false;
}

static const tb_widget_class tb_ruby_repl_input_kind = {
    .name = "ruby_repl_input",
    .data_size = sizeof(tb_ruby_repl_input),
    .flags = TB_WIDGET_CLASS_FOCUSABLE | TB_WIDGET_CLASS_FOCUS_ON_CLICK | TB_WIDGET_CLASS_TAKES_TAB,
    .mouse_filter = TB_GUI_MOUSE_STOP,
    .role = TB_GUI_ROLE_TEXT_FIELD,
    .measure = tb_ruby_repl_input_measure,
    .insets = tb_ruby_repl_input_insets,
    .draw = tb_ruby_repl_input_draw,
    .event = tb_ruby_repl_input_event,
    .style = &tb_ruby_repl_input_style};

/* ---------------------------------------------------------------------------
 * The view's own kind: a grid of the transcript over the input.
 * ------------------------------------------------------------------------- */

/* The view's widget destroyed with its GUI, before the view: its thread is
 * stopped, and nothing more is drawn. */
static void tb_ruby_repl_view_widget_destroyed(tb_widget widget, void *data)
{
    tb_ruby_repl_view_link *link = (tb_ruby_repl_view_link *)data;
    (void)widget;
    if (link->view == NULL)
    {
        return;
    }
    tb_ruby_repl_view_stop(link->view);
    link->view->root = TB_WIDGET_NONE;
    link->view->transcript = TB_WIDGET_NONE;
    link->view->input = TB_WIDGET_NONE;
    link->view->timer = TB_GUI_TIMER_NONE;
    link->view->gui = NULL;
    link->view = NULL;
}

static const tb_widget_class tb_ruby_repl_view_kind = {.name = "ruby_repl_view",
                                                       .data_size = sizeof(tb_ruby_repl_view_link),
                                                       .mouse_filter = TB_GUI_MOUSE_PASS,
                                                       .destroy =
                                                           tb_ruby_repl_view_widget_destroyed};

/* ---------------------------------------------------------------------------
 * Making and destroying.
 * ------------------------------------------------------------------------- */

static void tb_ruby_repl_view_banner(tb_ruby_repl_view *view, const char *banner)
{
    if (banner == NULL)
    {
        tb_text_builder text = TB_TEXT_BUILDER_INIT;
        (void)tb_text_builder_append_format(
            &text,
            "Tenacious Badger %s, Ruby by mruby. .help for help; Ctrl+C interrupts; exit "
            "leaves.\n",
            tb_runtime_version_string());
        tb_ruby_repl_view_say(view, TB_RUBY_REPL_STYLE_NOTE, tb_text_builder_text(&text));
        tb_text_builder_release(&text);
        return;
    }
    if (banner[0] != '\0')
    {
        tb_ruby_repl_view_say(view, TB_RUBY_REPL_STYLE_TEXT, tb_text_from_cstr(banner));
        tb_ruby_repl_view_say(view, TB_RUBY_REPL_STYLE_TEXT, TB_TEXT("\n"));
    }
}

static float tb_ruby_repl_view_font_size(const tb_ruby_repl_view_options *options)
{
    return options->font_size > 0.0f ? options->font_size : TB_RUBY_REPL_VIEW_FONT_SIZE;
}

/* Makes the widgets: the transcript, stretched, over the input. */
static void tb_ruby_repl_view_make_widgets(tb_ruby_repl_view *view, tb_widget parent)
{
    view->root = tb_widget_create(parent, &tb_ruby_repl_view_kind);
    tb_ruby_repl_view_link *link = (tb_ruby_repl_view_link *)tb_widget_data(view->root);
    link->view = view;
    (void)tb_grid_row_configure(view->root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_column_configure(view->root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));

    tb_text_box_desc desc = {0};
    desc.read_only = true;
    desc.wrap = TB_TEXT_WRAP_WORD;
    desc.width = 80;
    desc.height = 20;
    view->transcript = tb_text_box(view->root, &desc);
    tb_style_value font = TB_ZERO;
    font.type = TB_STYLE_FONT;
    font.font = tb_ruby_repl_view_font(view);
    (void)tb_widget_override_style(view->transcript, "font", 0, &font);
    (void)tb_text_box_set_highlighter(view->transcript, tb_ruby_repl_view_highlight, view);
    (void)tb_grid(view->transcript, TB_TEMPORARY(tb_grid_options, .row = 0,
                                                 .sticky = TB_STICKY_NSEW, .pady = {0.0f, 4.0f}));

    view->input = tb_widget_create(view->root, &tb_ruby_repl_input_kind);
    tb_ruby_repl_input *input = (tb_ruby_repl_input *)tb_widget_data(view->input);
    input->view = view;
    (void)tb_grid(view->input, TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_EW));
}

tb_script_result tb_ruby_repl_view_create(tb_widget parent,
                                          const tb_ruby_repl_view_options *options,
                                          tb_ruby_repl_view **view)
{
    TB_ASSERT(view != NULL);
    *view = NULL;
    TB_ASSERT_MSG(tb_widget_alive(parent), "a REPL view made in a widget that is gone");
    const tb_ruby_repl_view_options none = TB_ZERO;
    if (options == NULL)
    {
        options = &none;
    }
    tb_ruby_repl_view *made = (tb_ruby_repl_view *)tb_calloc(1, sizeof(*made));
    made->console.write_stream = tb_ruby_repl_view_write_stream;
    made->console.read_input = tb_ruby_repl_view_read_input;
    made->console.flush = tb_ruby_repl_view_flush;
    made->console.context = made;

    tb_ruby_repl_options repl_options = options->repl;
    repl_options.console = &made->console;
    repl_options.output = tb_ruby_repl_view_output;
    repl_options.output_user = made;
    repl_options.color = false;
    repl_options.echo = true;
    repl_options.styles = NULL;
    repl_options.style_count = 0;
    const tb_script_result result = tb_ruby_repl_create(&repl_options, &made->repl);
    if (result != TB_SCRIPT_OK)
    {
        tb_free(made);
        return result;
    }
    made->script = tb_script_session_script(tb_ruby_repl_session(made->repl));
    made->gui = parent.gui;
    made->transcript_limit = options->transcript_limit > 0 ? options->transcript_limit
                                                           : TB_RUBY_REPL_VIEW_TRANSCRIPT_LIMIT;
    made->type_ahead_limit =
        options->type_ahead > 0 ? options->type_ahead : TB_RUBY_REPL_VIEW_TYPE_AHEAD;
    made->font_size = tb_ruby_repl_view_font_size(options);
    made->own_palette = options->palette == NULL;
    if (options->palette != NULL)
    {
        for (size_t index = 0; index < TB_RUBY_REPL_STYLE_COUNT; index++)
        {
            made->palette[index] = options->palette[index];
        }
    }
    made->window_keys = TB_LITERAL(tb_window_keys) TB_WINDOW_KEYS_INIT;
    made->keys = TB_LITERAL(tb_keymap_state) TB_KEYMAP_STATE_INIT;
    made->line_keys = TB_LITERAL(tb_keymap_state) TB_KEYMAP_STATE_INIT;
    tb_edit_buffer_create(NULL, &made->line_buffer);
    tb_edit_context_options line = {0};
    line.buffer = made->line_buffer;
    tb_edit_context_create(&line, &made->line_context);
    made->typed = TB_ARRAY_CREATE(NULL, tb_ruby_repl_view_typed);
    made->spans = TB_ARRAY_CREATE(NULL, tb_ruby_repl_view_span);
    made->pending_runs = TB_ARRAY_CREATE(NULL, tb_ruby_repl_view_run);
    tb_text_builder_init(&made->typed_text, NULL);
    tb_text_builder_init(&made->added, NULL);
    tb_text_builder_init(&made->entry, NULL);
    tb_text_builder_init(&made->line, NULL);
    tb_text_builder_init(&made->pending, NULL);

    tb_ruby_repl_view_make_widgets(made, parent);
    tb_ruby_repl_view_follow_theme(made);
    tb_ruby_repl_view_banner(made, options->repl.banner);
    made->timer = tb_gui_every(made->gui, 0.0, tb_ruby_repl_view_tick, made);

    tb_thread_options thread = {0};
    thread.name = "ruby repl";
    tb_thread_create_with_options(&made->thread, &thread, tb_ruby_repl_view_main, made);
    made->thread_started = true;
    *view = made;
    return TB_SCRIPT_OK;
}

void tb_ruby_repl_view_destroy(tb_ruby_repl_view *view)
{
    if (view == NULL)
    {
        return;
    }
    tb_ruby_repl_view_stop(view);
    if (view->gui != NULL)
    {
        (void)tb_gui_timer_cancel(view->timer);
        if (tb_widget_alive(view->root))
        {
            tb_ruby_repl_view_link *link = (tb_ruby_repl_view_link *)tb_widget_data(view->root);
            link->view = NULL;
            tb_ruby_repl_input *input = (tb_ruby_repl_input *)tb_widget_data(view->input);
            if (input != NULL)
            {
                input->view = NULL;
            }
            (void)tb_text_box_set_highlighter(view->transcript, NULL, NULL);
            tb_widget_destroy(view->root);
        }
    }
    tb_ruby_repl_destroy(view->repl);
    tb_edit_context_destroy(view->line_context);
    tb_edit_buffer_destroy(view->line_buffer);
    tb_array_destroy(view->typed);
    tb_array_destroy(view->spans);
    tb_array_destroy(view->pending_runs);
    tb_text_builder_release(&view->typed_text);
    tb_text_builder_release(&view->added);
    tb_text_builder_release(&view->entry);
    tb_text_builder_release(&view->line);
    tb_text_builder_release(&view->pending);
    tb_free(view);
}

/* ---------------------------------------------------------------------------
 * Reading the view.
 * ------------------------------------------------------------------------- */

tb_widget tb_ruby_repl_view_widget(const tb_ruby_repl_view *view)
{
    TB_ASSERT(view != NULL);
    return view->root;
}

tb_widget tb_ruby_repl_view_input(const tb_ruby_repl_view *view)
{
    TB_ASSERT(view != NULL);
    return view->input;
}

tb_widget tb_ruby_repl_view_transcript(const tb_ruby_repl_view *view)
{
    TB_ASSERT(view != NULL);
    return view->transcript;
}

tb_ruby_repl *tb_ruby_repl_view_repl(const tb_ruby_repl_view *view)
{
    TB_ASSERT(view != NULL);
    return view->repl;
}

bool tb_ruby_repl_view_running(tb_ruby_repl_view *view)
{
    TB_ASSERT(view != NULL);
    return tb_ruby_repl_view_is_busy(view);
}

bool tb_ruby_repl_view_reading(tb_ruby_repl_view *view)
{
    TB_ASSERT(view != NULL);
    tb_mutex_lock(&view->mutex);
    const bool reading = view->reading;
    tb_mutex_unlock(&view->mutex);
    return reading;
}

bool tb_ruby_repl_view_wait(tb_ruby_repl_view *view, double seconds)
{
    TB_ASSERT(view != NULL);
    const uint64_t start = tb_platform_clock_nanoseconds();
    const uint64_t limit =
        seconds > 0.0 ? (uint64_t)(seconds * TB_RUBY_REPL_VIEW_NANOSECONDS) : UINT64_MAX;
    bool settled = false;
    tb_mutex_lock(&view->mutex);
    for (;;)
    {
        settled = !view->busy || view->reading || view->quit;
        if (settled)
        {
            break;
        }
        const uint64_t spent = tb_platform_clock_nanoseconds() - start;
        if (spent >= limit)
        {
            break;
        }
        (void)tb_condition_wait_for(&view->wake, &view->mutex, limit - spent);
    }
    tb_mutex_unlock(&view->mutex);
    tb_ruby_repl_view_poll(view);
    return settled;
}

bool tb_ruby_repl_view_ended(const tb_ruby_repl_view *view, int *status)
{
    TB_ASSERT(view != NULL);
    if (view->ended && status != NULL)
    {
        *status = view->status;
    }
    return view->ended;
}

bool tb_ruby_repl_view_wants_escape(tb_ruby_repl_view *view)
{
    TB_ASSERT(view != NULL);
    if (view->ended || tb_ruby_repl_view_is_busy(view))
    {
        return false;
    }
    if (tb_edit_context_search(tb_ruby_repl_context(view->repl)) != NULL)
    {
        return true;
    }
    return view->listing && tb_completion_is_active(tb_ruby_repl_completion(view->repl));
}
