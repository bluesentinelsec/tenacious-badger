/* The front of badger/terminal.h, the same on every platform: the decoder
 * between a driver's bytes and the program's events, the queue of events,
 * the sequences that turn reports on and off, and the virtual terminal. */
#include "../platform/shared/terminal_driver.h"
#include "terminal_decode.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/platform.h"

#include <stdarg.h>
#include <string.h>

/* What a terminal says its size is when the system does not say. */
#define TB_TERMINAL_FALLBACK_COLUMNS 80u
#define TB_TERMINAL_FALLBACK_ROWS 24u

/* The sequences of the reports options ask for: xterm's mouse tracking of
 * buttons and of motion while one is held, in SGR's form; bracketed paste;
 * and focus. Each is turned off in the reverse order. */
#define TB_TERMINAL_MOUSE_ON "\x1b[?1000h\x1b[?1002h\x1b[?1006h"
#define TB_TERMINAL_MOUSE_OFF "\x1b[?1006l\x1b[?1002l\x1b[?1000l"
#define TB_TERMINAL_PASTE_ON "\x1b[?2004h"
#define TB_TERMINAL_PASTE_OFF "\x1b[?2004l"
#define TB_TERMINAL_FOCUS_ON "\x1b[?1004h"
#define TB_TERMINAL_FOCUS_OFF "\x1b[?1004l"

/* Room for every report's sequences at once. */
#define TB_TERMINAL_REPORTS_CAPACITY 64

/* An event in the queue. A paste's text is in the terminal's paste storage,
 * at `paste_offset`, until the queue is next emptied. */
typedef struct tb_terminal_queued
{
    tb_terminal_event event;
    size_t paste_offset;
} tb_terminal_queued;

/* The state of a virtual terminal: its driver's native. */
typedef struct tb_terminal_virtual
{
    tb_allocator allocator;
    tb_array *input;  /* char, fed and not yet read */
    tb_array *output; /* char, written */
    tb_terminal_size size;
    bool ended;
} tb_terminal_virtual;

struct tb_terminal
{
    tb_allocator allocator;
    const tb_terminal_driver *driver;
    void *native;
    tb_terminal_options options;
    tb_terminal_decoder decoder;
    tb_array *events; /* tb_terminal_queued, a queue from `next_event` */
    size_t next_event;
    tb_array *pastes; /* char: the text of the queue's pastes */
    bool raw;
    bool closed; /* The driver said the input ended. */
};

tb_terminal_result tb_terminal_fail(tb_terminal_error *error, tb_terminal_result result,
                                    const char *format, ...)
{
    va_list arguments;

    if (error == NULL)
    {
        return result;
    }
    error->result = result;
    va_start(arguments, format);
    (void)tb_fmt_vbuffer(error->message, sizeof(error->message), format, arguments);
    va_end(arguments);
    return result;
}

static tb_terminal_result tb_terminal_succeed(tb_terminal_error *error)
{
    if (error != NULL)
    {
        *error = TB_LITERAL(tb_terminal_error) TB_TERMINAL_ERROR_INIT;
    }
    return TB_TERMINAL_OK;
}

tb_terminal *tb_terminal_create(const tb_terminal_driver *driver, void *native,
                                const tb_terminal_options *options)
{
    const tb_terminal_options defaults = TB_TERMINAL_OPTIONS_INIT;
    const tb_terminal_options *chosen = options != NULL ? options : &defaults;
    const tb_allocator allocator = tb_allocator_resolve(chosen->allocator);
    tb_terminal *terminal = TB_ALLOCATOR_NEW(&allocator, tb_terminal);

    TB_ASSERT(driver != NULL);
    terminal->allocator = allocator;
    terminal->driver = driver;
    terminal->native = native;
    terminal->options = *chosen;
    terminal->options.allocator = NULL;
    tb_terminal_decoder_init(&terminal->decoder, &terminal->allocator);
    terminal->events = TB_ARRAY_CREATE(&terminal->allocator, tb_terminal_queued);
    terminal->pastes = TB_ARRAY_CREATE(&terminal->allocator, char);
    return terminal;
}

void tb_terminal_close(tb_terminal *terminal)
{
    if (terminal == NULL)
    {
        return;
    }
    tb_terminal_leave_raw(terminal);
    terminal->driver->release(terminal->native);
    tb_terminal_decoder_release(&terminal->decoder);
    tb_array_destroy(terminal->events);
    tb_array_destroy(terminal->pastes);
    const tb_allocator allocator = terminal->allocator;
    TB_ALLOCATOR_DELETE(&allocator, tb_terminal, terminal);
}

/* ---------------------------------------------------------------------------
 * Raw mode and the reports.
 * ------------------------------------------------------------------------- */

/* The sequences that turn the options' reports on, or off; returns their
 * length. */
static size_t tb_terminal_reports(const tb_terminal_options *options, bool on, char *bytes,
                                  size_t capacity)
{
    size_t length = 0;
    if (on)
    {
        length =
            tb_fmt_buffer(bytes, capacity, "%s%s%s", options->mouse ? TB_TERMINAL_MOUSE_ON : "",
                          options->bracketed_paste ? TB_TERMINAL_PASTE_ON : "",
                          options->focus ? TB_TERMINAL_FOCUS_ON : "");
    }
    else
    {
        length =
            tb_fmt_buffer(bytes, capacity, "%s%s%s", options->focus ? TB_TERMINAL_FOCUS_OFF : "",
                          options->bracketed_paste ? TB_TERMINAL_PASTE_OFF : "",
                          options->mouse ? TB_TERMINAL_MOUSE_OFF : "");
    }
    TB_ASSERT(length < capacity);
    return length;
}

tb_terminal_result tb_terminal_enter_raw(tb_terminal *terminal, tb_terminal_error *error)
{
    char on[TB_TERMINAL_REPORTS_CAPACITY] = {0};
    char off[TB_TERMINAL_REPORTS_CAPACITY] = {0};

    TB_ASSERT(terminal != NULL);
    if (terminal->raw)
    {
        return tb_terminal_succeed(error);
    }
    const size_t off_length = tb_terminal_reports(&terminal->options, false, off, sizeof(off));
    tb_terminal_result result =
        terminal->driver->enter_raw(terminal->native, off, off_length, error);
    if (result != TB_TERMINAL_OK)
    {
        return result;
    }
    const size_t on_length = tb_terminal_reports(&terminal->options, true, on, sizeof(on));
    result = terminal->driver->send(terminal->native, on, on_length, error);
    if (result != TB_TERMINAL_OK)
    {
        terminal->driver->leave_raw(terminal->native);
        return result;
    }
    terminal->raw = true;
    return tb_terminal_succeed(error);
}

void tb_terminal_leave_raw(tb_terminal *terminal)
{
    char off[TB_TERMINAL_REPORTS_CAPACITY] = {0};

    TB_ASSERT(terminal != NULL);
    if (!terminal->raw)
    {
        return;
    }
    const size_t length = tb_terminal_reports(&terminal->options, false, off, sizeof(off));
    /* Leaving goes on whether or not the terminal takes the bytes: it may
     * be gone. */
    (void)terminal->driver->send(terminal->native, off, length, NULL);
    terminal->driver->leave_raw(terminal->native);
    terminal->raw = false;
}

bool tb_terminal_is_raw(const tb_terminal *terminal)
{
    TB_ASSERT(terminal != NULL);
    return terminal->raw;
}

void tb_terminal_size_of(tb_terminal *terminal, tb_terminal_size *size)
{
    TB_ASSERT(terminal != NULL && size != NULL);
    if (!terminal->driver->size(terminal->native, size) || size->columns == 0 || size->rows == 0)
    {
        size->columns = TB_TERMINAL_FALLBACK_COLUMNS;
        size->rows = TB_TERMINAL_FALLBACK_ROWS;
    }
}

/* ---------------------------------------------------------------------------
 * Reading.
 * ------------------------------------------------------------------------- */

static void tb_terminal_queue(void *context, const tb_terminal_event *event)
{
    tb_terminal *terminal = (tb_terminal *)context;
    tb_terminal_queued queued = TB_ZERO;

    queued.event = *event;
    if (event->type == TB_TERMINAL_EVENT_PASTE)
    {
        queued.paste_offset = tb_array_length(terminal->pastes);
        if (event->paste_length > 0)
        {
            tb_array_append(terminal->pastes, event->paste, event->paste_length);
        }
        queued.event.paste = NULL;
    }
    (void)tb_array_push(terminal->events, &queued);
}

static void tb_terminal_take_bytes(void *context, const char *bytes, size_t length)
{
    tb_terminal *terminal = (tb_terminal *)context;
    tb_terminal_decoder_feed(&terminal->decoder, bytes, length, tb_terminal_queue, terminal);
}

/* The next queued event, if there is one. */
static bool tb_terminal_dequeue(tb_terminal *terminal, tb_terminal_event *event)
{
    if (terminal->next_event == tb_array_length(terminal->events))
    {
        return false;
    }
    const tb_terminal_queued *queued =
        TB_ARRAY_AT(terminal->events, tb_terminal_queued, terminal->next_event);
    *event = queued->event;
    if (event->type == TB_TERMINAL_EVENT_PASTE && event->paste_length > 0)
    {
        event->paste = TB_ARRAY_DATA(terminal->pastes, char) + queued->paste_offset;
    }
    terminal->next_event++;
    return true;
}

/* How long a read may wait now: until the deadline, and no longer than the
 * escape delay while bytes of a sequence wait. */
static uint64_t tb_terminal_wait(const tb_terminal *terminal, uint64_t deadline, bool forever)
{
    uint64_t wait = TB_TERMINAL_WAIT_FOREVER;
    if (!forever)
    {
        const uint64_t now = tb_platform_clock_nanoseconds();
        wait = deadline > now ? deadline - now : 0;
    }
    if (tb_terminal_decoder_waiting(&terminal->decoder) &&
        wait > TB_TERMINAL_ESCAPE_DELAY_NANOSECONDS)
    {
        wait = TB_TERMINAL_ESCAPE_DELAY_NANOSECONDS;
    }
    return wait;
}

tb_terminal_result tb_terminal_read(tb_terminal *terminal, uint64_t nanoseconds,
                                    tb_terminal_event *event, tb_terminal_error *error)
{
    const tb_terminal_input input = {tb_terminal_take_bytes, tb_terminal_queue, terminal};
    const bool forever = nanoseconds == TB_TERMINAL_WAIT_FOREVER;
    uint64_t deadline = 0;

    TB_ASSERT(terminal != NULL && event != NULL);
    *event = TB_LITERAL(tb_terminal_event) TB_ZERO;
    /* The last event read has been given, its paste with it: an empty queue
     * starts again. */
    if (terminal->next_event == tb_array_length(terminal->events))
    {
        tb_array_clear(terminal->events);
        tb_array_clear(terminal->pastes);
        terminal->next_event = 0;
    }
    if (!forever)
    {
        const uint64_t now = tb_platform_clock_nanoseconds();
        deadline = nanoseconds < UINT64_MAX - now ? now + nanoseconds : UINT64_MAX;
    }
    for (;;)
    {
        if (tb_terminal_dequeue(terminal, event))
        {
            return tb_terminal_succeed(error);
        }
        if (terminal->closed)
        {
            return tb_terminal_fail(error, TB_TERMINAL_CLOSED, "the terminal's input has ended");
        }
        const bool waiting = tb_terminal_decoder_waiting(&terminal->decoder);
        const uint64_t wait = tb_terminal_wait(terminal, deadline, forever);
        const tb_terminal_result result =
            terminal->driver->receive(terminal->native, wait, &input, error);
        if (result == TB_TERMINAL_CLOSED)
        {
            tb_terminal_decoder_finish(&terminal->decoder, tb_terminal_queue, terminal);
            terminal->closed = true;
            continue;
        }
        if (result == TB_TERMINAL_SYSTEM_ERROR)
        {
            return result;
        }
        if (result == TB_TERMINAL_TIMEOUT && waiting)
        {
            /* The rest of the sequence did not come: what came is keys. */
            tb_terminal_decoder_flush(&terminal->decoder, tb_terminal_queue, terminal);
            continue;
        }
        /* A virtual terminal times out at once, whatever the wait: nothing
         * more comes until its caller feeds it. */
        if (result == TB_TERMINAL_TIMEOUT && (forever || tb_terminal_is_virtual(terminal) ||
                                              tb_platform_clock_nanoseconds() >= deadline))
        {
            return tb_terminal_fail(error, TB_TERMINAL_TIMEOUT, "nothing came in time");
        }
    }
}

tb_terminal_result tb_terminal_write(tb_terminal *terminal, const void *bytes, size_t length,
                                     tb_terminal_error *error)
{
    TB_ASSERT(terminal != NULL);
    TB_ASSERT(bytes != NULL || length == 0);
    if (length == 0)
    {
        return tb_terminal_succeed(error);
    }
    return terminal->driver->send(terminal->native, (const char *)bytes, length, error);
}

/* ---------------------------------------------------------------------------
 * The virtual terminal: a driver of its own, over two arrays.
 * ------------------------------------------------------------------------- */

static void tb_virtual_close(void *native)
{
    tb_terminal_virtual *state = (tb_terminal_virtual *)native;
    tb_array_destroy(state->input);
    tb_array_destroy(state->output);
    const tb_allocator allocator = state->allocator;
    TB_ALLOCATOR_DELETE(&allocator, tb_terminal_virtual, state);
}

static tb_terminal_result tb_virtual_enter_raw(void *native, const char *leave, size_t leave_length,
                                               tb_terminal_error *error)
{
    (void)native;
    (void)leave;
    (void)leave_length;
    return tb_terminal_succeed(error);
}

static void tb_virtual_leave_raw(void *native)
{
    (void)native;
}

static bool tb_virtual_size(void *native, tb_terminal_size *size)
{
    const tb_terminal_virtual *state = (const tb_terminal_virtual *)native;
    *size = state->size;
    return true;
}

/* A virtual terminal never waits: what was fed has come, and nothing else
 * will until the caller feeds more. */
static tb_terminal_result tb_virtual_read(void *native, uint64_t nanoseconds,
                                          const tb_terminal_input *input, tb_terminal_error *error)
{
    tb_terminal_virtual *state = (tb_terminal_virtual *)native;
    const size_t length = tb_array_length(state->input);

    (void)nanoseconds;
    if (length == 0)
    {
        if (state->ended)
        {
            return TB_TERMINAL_CLOSED;
        }
        return tb_terminal_fail(error, TB_TERMINAL_TIMEOUT, "nothing came in time");
    }
    /* The input is handed over first and forgotten after, so that the
     * decoder's events are queued in the order they were fed. */
    tb_array *taken = state->input;
    state->input = TB_ARRAY_CREATE(&state->allocator, char);
    input->bytes(input->context, TB_ARRAY_DATA(taken, char), length);
    tb_array_destroy(taken);
    return TB_TERMINAL_OK;
}

static tb_terminal_result tb_virtual_write(void *native, const char *bytes, size_t length,
                                           tb_terminal_error *error)
{
    tb_terminal_virtual *state = (tb_terminal_virtual *)native;
    tb_array_append(state->output, bytes, length);
    return tb_terminal_succeed(error);
}

static const tb_terminal_driver tb_virtual_driver = {
    tb_virtual_close, tb_virtual_enter_raw, tb_virtual_leave_raw,
    tb_virtual_size,  tb_virtual_read,      tb_virtual_write,
};

void tb_terminal_open_virtual(const tb_terminal_virtual_options *options, tb_terminal **terminal)
{
    TB_ASSERT(options != NULL && terminal != NULL);
    TB_ASSERT(options->columns > 0 && options->rows > 0);
    const tb_allocator allocator = tb_allocator_resolve(options->terminal.allocator);
    tb_terminal_virtual *state = TB_ALLOCATOR_NEW(&allocator, tb_terminal_virtual);
    state->allocator = allocator;
    state->input = TB_ARRAY_CREATE(&state->allocator, char);
    state->output = TB_ARRAY_CREATE(&state->allocator, char);
    state->size.columns = options->columns;
    state->size.rows = options->rows;
    *terminal = tb_terminal_create(&tb_virtual_driver, state, &options->terminal);
}

bool tb_terminal_is_virtual(const tb_terminal *terminal)
{
    TB_ASSERT(terminal != NULL);
    return terminal->driver == &tb_virtual_driver;
}

static tb_terminal_virtual *tb_terminal_virtual_of(const tb_terminal *terminal)
{
    TB_ASSERT(terminal != NULL);
    TB_ASSERT_MSG(tb_terminal_is_virtual(terminal), "the terminal is not virtual");
    return (tb_terminal_virtual *)terminal->native;
}

void tb_terminal_feed(tb_terminal *terminal, const void *bytes, size_t length)
{
    tb_terminal_virtual *state = tb_terminal_virtual_of(terminal);
    TB_ASSERT(bytes != NULL || length == 0);
    TB_ASSERT_MSG(!state->ended, "the virtual terminal's input has ended");
    tb_array_append(state->input, bytes, length);
}

void tb_terminal_end_input(tb_terminal *terminal)
{
    tb_terminal_virtual_of(terminal)->ended = true;
}

void tb_terminal_resize_virtual(tb_terminal *terminal, const tb_terminal_size *size)
{
    tb_terminal_virtual *state = tb_terminal_virtual_of(terminal);
    TB_ASSERT(size != NULL && size->columns > 0 && size->rows > 0);
    if (state->size.columns == size->columns && state->size.rows == size->rows)
    {
        return;
    }
    state->size = *size;
    tb_terminal_event event = TB_ZERO;
    event.type = TB_TERMINAL_EVENT_RESIZE;
    event.size = *size;
    tb_terminal_queue(terminal, &event);
}

const char *tb_terminal_output(const tb_terminal *terminal, size_t *length)
{
    const tb_terminal_virtual *state = tb_terminal_virtual_of(terminal);
    TB_ASSERT(length != NULL);
    *length = tb_array_length(state->output);
    return *length > 0 ? TB_ARRAY_DATA(state->output, char) : NULL;
}

void tb_terminal_clear_output(tb_terminal *terminal)
{
    tb_array_clear(tb_terminal_virtual_of(terminal)->output);
}

/* ---------------------------------------------------------------------------
 * Names.
 * ------------------------------------------------------------------------- */

const char *tb_terminal_result_name(tb_terminal_result result)
{
    switch (result)
    {
    case TB_TERMINAL_OK:
        return "ok";
    case TB_TERMINAL_UNAVAILABLE:
        return "unavailable";
    case TB_TERMINAL_TIMEOUT:
        return "timeout";
    case TB_TERMINAL_CLOSED:
        return "closed";
    case TB_TERMINAL_SYSTEM_ERROR:
        return "system error";
    }
    return "unknown result";
}

const char *tb_terminal_key_name(tb_terminal_key key)
{
    static const char *const names[] = {
        "character", "enter", "tab",     "backspace", "escape", "up",     "down", "left", "right",
        "home",      "end",   "page_up", "page_down", "insert", "delete", "f1",   "f2",   "f3",
        "f4",        "f5",    "f6",      "f7",        "f8",     "f9",     "f10",  "f11",  "f12",
    };
    TB_STATIC_ASSERT(sizeof(names) / sizeof(names[0]) == TB_TERMINAL_KEY_F12 + 1,
                     "every key has a name");
    if ((size_t)key >= sizeof(names) / sizeof(names[0]))
    {
        return "unknown key";
    }
    return names[key];
}
