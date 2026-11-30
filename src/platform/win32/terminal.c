/* The terminal driver of Windows: the console's modes, its input records
 * read with ReadConsoleInputW, and its output written as UTF-16 with
 * WriteConsoleW, with VT processing on. Keys come to the shared decoder as
 * the characters the console gives them; where the console has VT input,
 * its cursor and function keys come as VT sequences too. */
#include "terminal_console.h"

#include "badger/allocator.h"
#include "badger/assert.h"
#include "badger/platform.h"
#include "badger/utf8.h"

#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Records read at a time. */
#define TB_WIN32_TERMINAL_RECORDS 64

/* Bytes of UTF-8 converted and written at a time. */
#define TB_WIN32_TERMINAL_CHUNK 2048

/* Room for the sequences that turn the reports off. */
#define TB_WIN32_TERMINAL_LEAVE_CAPACITY 64

/* Low and high bounds of UTF-16 surrogates. */
#define TB_WIN32_HIGH_SURROGATE_FIRST 0xD800u
#define TB_WIN32_LOW_SURROGATE_FIRST 0xDC00u
#define TB_WIN32_SURROGATE_END 0xE000u
#define TB_WIN32_REPLACEMENT 0xFFFDu

/* The mouse buttons a console reports, and the event's button for each. */
static const struct
{
    DWORD bit;
    tb_terminal_mouse_button button;
} tb_win32_mouse_buttons[] = {
    {FROM_LEFT_1ST_BUTTON_PRESSED, TB_TERMINAL_MOUSE_LEFT},
    {RIGHTMOST_BUTTON_PRESSED, TB_TERMINAL_MOUSE_RIGHT},
    {FROM_LEFT_2ND_BUTTON_PRESSED, TB_TERMINAL_MOUSE_MIDDLE},
};
#define TB_WIN32_MOUSE_BUTTON_COUNT                                                                \
    (sizeof(tb_win32_mouse_buttons) / sizeof(tb_win32_mouse_buttons[0]))

typedef struct tb_win32_terminal
{
    tb_allocator allocator;
    HANDLE input;
    HANDLE output;
    DWORD input_mode;       /* As the terminal was opened. */
    DWORD output_mode;      /* As the terminal was opened. */
    DWORD open_output_mode; /* With VT processing, while open and cooked. */
    bool mouse;             /* The options ask for mouse reports. */
    tb_win32_console_input translation;
    char carry[TB_UTF8_MAX_BYTES]; /* The start of a character written in part. */
    size_t carry_length;
} tb_win32_terminal;

/* The process's one terminal, and what puts its modes back when the process
 * ends in raw mode: set before `raw_active` says so, and not changed while
 * it does. */
static tb_platform_atomic_size tb_win32_terminal_open_count;
static tb_platform_atomic_size tb_win32_terminal_raw_active;
static HANDLE tb_win32_terminal_raw_input;
static HANDLE tb_win32_terminal_raw_output;
static DWORD tb_win32_terminal_exit_input_mode;
static DWORD tb_win32_terminal_exit_output_mode;
static WCHAR tb_win32_terminal_leave[TB_WIN32_TERMINAL_LEAVE_CAPACITY];
static DWORD tb_win32_terminal_leave_length;
static bool tb_win32_terminal_exit_registered;
static void(__cdecl *tb_win32_terminal_previous_abort)(int);

/* ---------------------------------------------------------------------------
 * Translating input records.
 * ------------------------------------------------------------------------- */

static uint32_t tb_win32_modifiers(DWORD state)
{
    uint32_t modifiers = 0;
    if ((state & SHIFT_PRESSED) != 0)
    {
        modifiers |= TB_TERMINAL_MODIFIER_SHIFT;
    }
    if ((state & (LEFT_ALT_PRESSED | RIGHT_ALT_PRESSED)) != 0)
    {
        modifiers |= TB_TERMINAL_MODIFIER_ALT;
    }
    if ((state & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0)
    {
        modifiers |= TB_TERMINAL_MODIFIER_CONTROL;
    }
    return modifiers;
}

/* The key of a virtual-key code that has no character; false for one that
 * names no such key, as Shift alone does. */
static bool tb_win32_named_key(WORD code, tb_terminal_key *key)
{
    static const struct
    {
        WORD code;
        tb_terminal_key key;
    } keys[] = {
        {VK_UP, TB_TERMINAL_KEY_UP},         {VK_DOWN, TB_TERMINAL_KEY_DOWN},
        {VK_LEFT, TB_TERMINAL_KEY_LEFT},     {VK_RIGHT, TB_TERMINAL_KEY_RIGHT},
        {VK_HOME, TB_TERMINAL_KEY_HOME},     {VK_END, TB_TERMINAL_KEY_END},
        {VK_PRIOR, TB_TERMINAL_KEY_PAGE_UP}, {VK_NEXT, TB_TERMINAL_KEY_PAGE_DOWN},
        {VK_INSERT, TB_TERMINAL_KEY_INSERT}, {VK_DELETE, TB_TERMINAL_KEY_DELETE},
        {VK_F1, TB_TERMINAL_KEY_F1},         {VK_F2, TB_TERMINAL_KEY_F2},
        {VK_F3, TB_TERMINAL_KEY_F3},         {VK_F4, TB_TERMINAL_KEY_F4},
        {VK_F5, TB_TERMINAL_KEY_F5},         {VK_F6, TB_TERMINAL_KEY_F6},
        {VK_F7, TB_TERMINAL_KEY_F7},         {VK_F8, TB_TERMINAL_KEY_F8},
        {VK_F9, TB_TERMINAL_KEY_F9},         {VK_F10, TB_TERMINAL_KEY_F10},
        {VK_F11, TB_TERMINAL_KEY_F11},       {VK_F12, TB_TERMINAL_KEY_F12},
    };
    for (size_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index++)
    {
        if (keys[index].code == code)
        {
            *key = keys[index].key;
            return true;
        }
    }
    return false;
}

/* A scalar typed, as UTF-8 for the decoder. Without VT input, Alt comes as
 * a key state: it is sent as terminals send it, as Escape first. */
static void tb_win32_send_scalar(const tb_win32_console_input *state, uint32_t scalar, bool alt,
                                 const tb_terminal_input *input)
{
    char bytes[1 + TB_UTF8_MAX_BYTES] = {0};
    size_t length = 0;

    if (alt && !state->virtual_terminal_input && scalar != 0x1Bu)
    {
        bytes[0] = 0x1B;
        length = 1;
    }
    length += tb_utf8_encode(scalar, bytes + length, sizeof(bytes) - length);
    input->bytes(input->context, bytes, length);
}

/* A unit of UTF-16 of a key: a surrogate pair is joined across records, and
 * a half without its other half is U+FFFD. */
static void tb_win32_key_character(tb_win32_console_input *state, WCHAR unit, bool alt,
                                   const tb_terminal_input *input)
{
    const bool high = unit >= TB_WIN32_HIGH_SURROGATE_FIRST && unit < TB_WIN32_LOW_SURROGATE_FIRST;
    const bool low = unit >= TB_WIN32_LOW_SURROGATE_FIRST && unit < TB_WIN32_SURROGATE_END;
    const uint32_t pending = state->high_surrogate;

    state->high_surrogate = 0;
    if (pending != 0 && !low)
    {
        tb_win32_send_scalar(state, TB_WIN32_REPLACEMENT, false, input);
    }
    if (high)
    {
        state->high_surrogate = unit;
        return;
    }
    if (low && pending == 0)
    {
        tb_win32_send_scalar(state, TB_WIN32_REPLACEMENT, false, input);
        return;
    }
    if (low)
    {
        const uint32_t scalar = 0x10000u + ((pending - TB_WIN32_HIGH_SURROGATE_FIRST) << 10u) +
                                ((uint32_t)unit - TB_WIN32_LOW_SURROGATE_FIRST);
        tb_win32_send_scalar(state, scalar, alt, input);
        return;
    }
    tb_win32_send_scalar(state, unit, alt, input);
}

static void tb_win32_translate_key(tb_win32_console_input *state, const KEY_EVENT_RECORD *key,
                                   const tb_terminal_input *input)
{
    tb_terminal_key named = TB_TERMINAL_KEY_CHARACTER;
    const WORD repeat = key->wRepeatCount > 0 ? key->wRepeatCount : 1;
    const DWORD held = key->dwControlKeyState;
    /* AltGr is Control and Alt at once, and types a character. */
    const bool alt = (held & (LEFT_ALT_PRESSED | RIGHT_ALT_PRESSED)) != 0 &&
                     (held & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) == 0;

    if (!key->bKeyDown)
    {
        return;
    }
    for (WORD count = 0; count < repeat; count++)
    {
        if (key->uChar.UnicodeChar != 0)
        {
            tb_win32_key_character(state, key->uChar.UnicodeChar, alt, input);
        }
        else if (tb_win32_named_key(key->wVirtualKeyCode, &named))
        {
            tb_terminal_event event = {0};
            event.type = TB_TERMINAL_EVENT_KEY;
            event.key = named;
            event.modifiers = tb_win32_modifiers(held);
            input->event(input->context, &event);
        }
    }
}

static void tb_win32_mouse_event(const tb_win32_console_input *state,
                                 const MOUSE_EVENT_RECORD *mouse, tb_terminal_mouse_button button,
                                 tb_terminal_mouse_action action, const tb_terminal_input *input)
{
    tb_terminal_event event = {0};
    const SHORT row = (SHORT)(mouse->dwMousePosition.Y - state->window_top);

    event.type = TB_TERMINAL_EVENT_MOUSE;
    event.button = button;
    event.action = action;
    event.modifiers = tb_win32_modifiers(mouse->dwControlKeyState);
    event.column = mouse->dwMousePosition.X > 0 ? (uint32_t)mouse->dwMousePosition.X : 0;
    event.row = row > 0 ? (uint32_t)row : 0;
    input->event(input->context, &event);
}

static void tb_win32_translate_mouse(tb_win32_console_input *state, const MOUSE_EVENT_RECORD *mouse,
                                     const tb_terminal_input *input)
{
    const DWORD buttons = mouse->dwButtonState & 0xFFFFu;

    if ((mouse->dwEventFlags & MOUSE_WHEELED) != 0)
    {
        /* The high word is how far, signed: away from the user is positive. */
        const SHORT delta = (SHORT)(mouse->dwButtonState >> 16u);
        tb_win32_mouse_event(state, mouse,
                             delta > 0 ? TB_TERMINAL_MOUSE_WHEEL_UP : TB_TERMINAL_MOUSE_WHEEL_DOWN,
                             TB_TERMINAL_MOUSE_PRESS, input);
        return;
    }
    if ((mouse->dwEventFlags & MOUSE_HWHEELED) != 0)
    {
        return;
    }
    bool changed = false;
    for (size_t index = 0; index < TB_WIN32_MOUSE_BUTTON_COUNT; index++)
    {
        const DWORD bit = tb_win32_mouse_buttons[index].bit;
        if ((buttons & bit) == (state->buttons & bit))
        {
            continue;
        }
        changed = true;
        tb_win32_mouse_event(
            state, mouse, tb_win32_mouse_buttons[index].button,
            (buttons & bit) != 0 ? TB_TERMINAL_MOUSE_PRESS : TB_TERMINAL_MOUSE_RELEASE, input);
    }
    state->buttons = buttons;
    if (changed || (mouse->dwEventFlags & MOUSE_MOVED) == 0)
    {
        return;
    }
    /* Motion is reported while a button is held, as terminals report it. */
    for (size_t index = 0; index < TB_WIN32_MOUSE_BUTTON_COUNT; index++)
    {
        if ((buttons & tb_win32_mouse_buttons[index].bit) != 0)
        {
            tb_win32_mouse_event(state, mouse, tb_win32_mouse_buttons[index].button,
                                 TB_TERMINAL_MOUSE_MOVE, input);
            return;
        }
    }
}

/* The console window's size and top row; false when the console does not
 * say. */
static bool tb_win32_window(HANDLE output, tb_terminal_size *size, SHORT *top)
{
    CONSOLE_SCREEN_BUFFER_INFO information = {0};
    if (output == NULL || !GetConsoleScreenBufferInfo(output, &information))
    {
        return false;
    }
    const SMALL_RECT window = information.srWindow;
    size->columns = (uint32_t)(window.Right - window.Left + 1);
    size->rows = (uint32_t)(window.Bottom - window.Top + 1);
    *top = window.Top;
    return true;
}

static void tb_win32_translate_resize(tb_win32_console_input *state,
                                      const WINDOW_BUFFER_SIZE_RECORD *resize,
                                      const tb_terminal_input *input)
{
    tb_terminal_size size = {0};
    SHORT top = 0;

    if (!tb_win32_window(state->output, &size, &top))
    {
        size.columns = resize->dwSize.X > 0 ? (uint32_t)resize->dwSize.X : 0;
        size.rows = resize->dwSize.Y > 0 ? (uint32_t)resize->dwSize.Y : 0;
    }
    state->window_top = top;
    if (size.columns == 0 || size.rows == 0 ||
        (size.columns == state->size.columns && size.rows == state->size.rows))
    {
        return;
    }
    state->size = size;
    tb_terminal_event event = {0};
    event.type = TB_TERMINAL_EVENT_RESIZE;
    event.size = size;
    input->event(input->context, &event);
}

void tb_win32_console_translate(tb_win32_console_input *state, const INPUT_RECORD *records,
                                size_t count, const tb_terminal_input *input)
{
    TB_ASSERT(state != NULL && input != NULL);
    TB_ASSERT(records != NULL || count == 0);
    for (size_t index = 0; index < count; index++)
    {
        const INPUT_RECORD *record = &records[index];
        switch (record->EventType)
        {
        case KEY_EVENT:
            tb_win32_translate_key(state, &record->Event.KeyEvent, input);
            break;
        case MOUSE_EVENT:
            tb_win32_translate_mouse(state, &record->Event.MouseEvent, input);
            break;
        case WINDOW_BUFFER_SIZE_EVENT:
            tb_win32_translate_resize(state, &record->Event.WindowBufferSizeEvent, input);
            break;
        case FOCUS_EVENT: {
            tb_terminal_event event = {0};
            event.type = TB_TERMINAL_EVENT_FOCUS;
            event.focused = record->Event.FocusEvent.bSetFocus != FALSE;
            input->event(input->context, &event);
            break;
        }
        default:
            /* Menu records are the console's own. */
            break;
        }
    }
}

/* ---------------------------------------------------------------------------
 * Putting the modes back when the process ends.
 * ------------------------------------------------------------------------- */

void tb_win32_terminal_restore_for_exit(void)
{
    DWORD written = 0;

    if (tb_platform_atomic_size_exchange(&tb_win32_terminal_raw_active, 0) == 0)
    {
        return;
    }
    if (tb_win32_terminal_leave_length > 0)
    {
        (void)WriteConsoleW(tb_win32_terminal_raw_output, tb_win32_terminal_leave,
                            tb_win32_terminal_leave_length, &written, NULL);
    }
    (void)SetConsoleMode(tb_win32_terminal_raw_input, tb_win32_terminal_exit_input_mode);
    (void)SetConsoleMode(tb_win32_terminal_raw_output, tb_win32_terminal_exit_output_mode);
}

static void __cdecl tb_win32_terminal_at_exit(void)
{
    tb_win32_terminal_restore_for_exit();
}

/* Closing the console, logging off and shutting down end the process: the
 * handler after this one ends it. */
static BOOL WINAPI tb_win32_terminal_on_control(DWORD type)
{
    (void)type;
    tb_win32_terminal_restore_for_exit();
    return FALSE;
}

static void __cdecl tb_win32_terminal_on_abort(int number)
{
    tb_win32_terminal_restore_for_exit();
    (void)signal(number, tb_win32_terminal_previous_abort != NULL ? tb_win32_terminal_previous_abort
                                                                  : SIG_DFL);
    (void)raise(number);
}

/* ---------------------------------------------------------------------------
 * The driver.
 * ------------------------------------------------------------------------- */

static bool tb_win32_terminal_size(void *native, tb_terminal_size *size)
{
    const tb_win32_terminal *terminal = native;
    SHORT top = 0;
    return tb_win32_window(terminal->output, size, &top);
}

static void tb_win32_terminal_close(void *native)
{
    tb_win32_terminal *terminal = native;
    (void)SetConsoleMode(terminal->output, terminal->output_mode);
    (void)SetConsoleMode(terminal->input, terminal->input_mode);
    const tb_allocator allocator = terminal->allocator;
    TB_ALLOCATOR_DELETE(&allocator, tb_win32_terminal, terminal);
    tb_platform_atomic_size_store(&tb_win32_terminal_open_count, 0);
}

static tb_terminal_result tb_win32_terminal_enter_raw(void *native, const char *leave,
                                                      size_t leave_length, tb_terminal_error *error)
{
    tb_win32_terminal *terminal = native;
    const DWORD cooked = ENABLE_ECHO_INPUT | ENABLE_LINE_INPUT | ENABLE_PROCESSED_INPUT;
    DWORD input_mode = (terminal->input_mode & ~cooked) | ENABLE_WINDOW_INPUT;
    const DWORD output_mode = terminal->open_output_mode | DISABLE_NEWLINE_AUTO_RETURN;

    TB_ASSERT(leave_length <= TB_WIN32_TERMINAL_LEAVE_CAPACITY);
    /* The sequences are ASCII: each byte is a unit of UTF-16. */
    for (size_t index = 0; index < leave_length; index++)
    {
        tb_win32_terminal_leave[index] = (WCHAR)(unsigned char)leave[index];
    }
    tb_win32_terminal_leave_length = (DWORD)leave_length;
    tb_win32_terminal_raw_input = terminal->input;
    tb_win32_terminal_raw_output = terminal->output;
    tb_win32_terminal_exit_input_mode = terminal->input_mode;
    tb_win32_terminal_exit_output_mode = terminal->output_mode;
    if (!tb_win32_terminal_exit_registered)
    {
        tb_win32_terminal_exit_registered = atexit(tb_win32_terminal_at_exit) == 0;
    }

    terminal->translation.buttons = 0;
    if (terminal->mouse)
    {
        /* The mouse's records, without the console's own selection. */
        input_mode = (input_mode | ENABLE_MOUSE_INPUT | ENABLE_EXTENDED_FLAGS) &
                     ~(DWORD)ENABLE_QUICK_EDIT_MODE;
    }
    terminal->translation.virtual_terminal_input =
        SetConsoleMode(terminal->input, input_mode | ENABLE_VIRTUAL_TERMINAL_INPUT) != 0;
    if (!terminal->translation.virtual_terminal_input &&
        !SetConsoleMode(terminal->input, input_mode))
    {
        return tb_terminal_fail(error, TB_TERMINAL_SYSTEM_ERROR,
                                "the console's input could not be made raw: error %lu",
                                (unsigned long)GetLastError());
    }
    (void)SetConsoleMode(terminal->output, output_mode);
    (void)tb_win32_window(terminal->output, &terminal->translation.size,
                          &terminal->translation.window_top);
    (void)SetConsoleCtrlHandler(tb_win32_terminal_on_control, TRUE);
    tb_win32_terminal_previous_abort = signal(SIGABRT, tb_win32_terminal_on_abort);
    if (tb_win32_terminal_previous_abort == SIG_ERR)
    {
        /* coverage-off: signal fails only for a signal that is not one */
        tb_win32_terminal_previous_abort = NULL;
        /* coverage-on */
    }
    tb_platform_atomic_size_store(&tb_win32_terminal_raw_active, 1);
    return TB_TERMINAL_OK;
}

static void tb_win32_terminal_leave_raw(void *native)
{
    const tb_win32_terminal *terminal = native;
    tb_platform_atomic_size_store(&tb_win32_terminal_raw_active, 0);
    (void)SetConsoleCtrlHandler(tb_win32_terminal_on_control, FALSE);
    /* Give SIGABRT back its handler, unless another has replaced ours since. */
    void(__cdecl * current)(int) = signal(SIGABRT, SIG_DFL);
    if (current != tb_win32_terminal_on_abort)
    {
        (void)signal(SIGABRT, current);
    }
    else if (tb_win32_terminal_previous_abort != NULL)
    {
        (void)signal(SIGABRT, tb_win32_terminal_previous_abort);
    }
    (void)SetConsoleMode(terminal->input, terminal->input_mode);
    (void)SetConsoleMode(terminal->output, terminal->open_output_mode);
}

static tb_terminal_result tb_win32_terminal_read(void *native, uint64_t nanoseconds,
                                                 const tb_terminal_input *input,
                                                 tb_terminal_error *error)
{
    tb_win32_terminal *terminal = native;
    INPUT_RECORD records[TB_WIN32_TERMINAL_RECORDS] = {0};
    DWORD count = 0;
    DWORD milliseconds = INFINITE;

    if (nanoseconds != TB_TERMINAL_WAIT_FOREVER)
    {
        /* Rounded up, so that a wait is never shorter than asked. */
        const uint64_t rounded = nanoseconds / 1000000u + (nanoseconds % 1000000u != 0 ? 1u : 0u);
        milliseconds = rounded >= INFINITE ? INFINITE - 1u : (DWORD)rounded;
    }
    const DWORD waited = WaitForSingleObject(terminal->input, milliseconds);
    if (waited == WAIT_TIMEOUT)
    {
        return TB_TERMINAL_TIMEOUT;
    }
    if (waited != WAIT_OBJECT_0)
    {
        /* coverage-off: waiting fails only for a handle that is not one */
        return tb_terminal_fail(error, TB_TERMINAL_SYSTEM_ERROR,
                                "the console could not be waited on: error %lu",
                                (unsigned long)GetLastError());
        /* coverage-on */
    }
    if (!ReadConsoleInputW(terminal->input, records, TB_WIN32_TERMINAL_RECORDS, &count))
    {
        /* coverage-off: reading fails only when the console is gone */
        const DWORD failure = GetLastError();
        if (failure == ERROR_BROKEN_PIPE || failure == ERROR_NO_DATA)
        {
            return TB_TERMINAL_CLOSED;
        }
        return tb_terminal_fail(error, TB_TERMINAL_SYSTEM_ERROR,
                                "the console could not be read: error %lu", (unsigned long)failure);
        /* coverage-on */
    }
    tb_win32_console_translate(&terminal->translation, records, count, input);
    return TB_TERMINAL_OK;
}

/* The bytes of `bytes` that end on a whole character: all but a character's
 * start that has not all come. */
static size_t tb_win32_whole(const char *bytes, size_t length)
{
    const size_t look = length < TB_UTF8_MAX_BYTES - 1u ? length : TB_UTF8_MAX_BYTES - 1u;
    for (size_t back = 1; back <= look; back++)
    {
        const unsigned char byte = (unsigned char)bytes[length - back];
        if ((byte & 0xC0u) == 0x80u)
        {
            continue;
        }
        size_t needed = 1;
        if ((byte & 0xE0u) == 0xC0u)
        {
            needed = 2;
        }
        else if ((byte & 0xF0u) == 0xE0u)
        {
            needed = 3;
        }
        else if ((byte & 0xF8u) == 0xF0u)
        {
            needed = 4;
        }
        return needed > back ? length - back : length;
    }
    return length;
}

static tb_terminal_result tb_win32_terminal_put(tb_win32_terminal *terminal, const char *bytes,
                                                size_t length, tb_terminal_error *error)
{
    WCHAR units[TB_WIN32_TERMINAL_CHUNK] = {0};

    if (length == 0)
    {
        return TB_TERMINAL_OK;
    }
    /* Invalid UTF-8 becomes U+FFFD; a chunk is never more units than bytes. */
    const int count =
        MultiByteToWideChar(CP_UTF8, 0, bytes, (int)length, units, (int)TB_WIN32_TERMINAL_CHUNK);
    DWORD done = 0;
    while (done < (DWORD)count)
    {
        DWORD written = 0;
        if (!WriteConsoleW(terminal->output, units + done, (DWORD)count - done, &written, NULL) ||
            written == 0)
        {
            const DWORD failure = GetLastError();
            if (failure == ERROR_BROKEN_PIPE || failure == ERROR_NO_DATA)
            {
                return tb_terminal_fail(error, TB_TERMINAL_CLOSED, "the console is gone");
            }
            return tb_terminal_fail(error, TB_TERMINAL_SYSTEM_ERROR,
                                    "the console could not be written: error %lu",
                                    (unsigned long)failure);
        }
        done += written;
    }
    return TB_TERMINAL_OK;
}

static tb_terminal_result tb_win32_terminal_write(void *native, const char *bytes, size_t length,
                                                  tb_terminal_error *error)
{
    tb_win32_terminal *terminal = native;
    char chunk[TB_WIN32_TERMINAL_CHUNK] = {0};

    while (length > 0)
    {
        /* The character carried from the last chunk or call comes first. */
        memcpy(chunk, terminal->carry, terminal->carry_length);
        size_t filled = terminal->carry_length;
        const size_t taken = length < sizeof(chunk) - filled ? length : sizeof(chunk) - filled;
        memcpy(chunk + filled, bytes, taken);
        filled += taken;
        bytes += taken;
        length -= taken;
        const size_t whole = tb_win32_whole(chunk, filled);
        terminal->carry_length = filled - whole;
        memcpy(terminal->carry, chunk + whole, terminal->carry_length);
        const tb_terminal_result result = tb_win32_terminal_put(terminal, chunk, whole, error);
        if (result != TB_TERMINAL_OK)
        {
            return result;
        }
    }
    return TB_TERMINAL_OK;
}

static const tb_terminal_driver tb_win32_terminal_driver = {
    tb_win32_terminal_close, tb_win32_terminal_enter_raw, tb_win32_terminal_leave_raw,
    tb_win32_terminal_size,  tb_win32_terminal_read,      tb_win32_terminal_write,
};

tb_terminal_result tb_win32_terminal_open_handles(HANDLE input, HANDLE output,
                                                  const tb_terminal_options *options,
                                                  tb_terminal **terminal, tb_terminal_error *error)
{
    DWORD input_mode = 0;
    DWORD output_mode = 0;
    size_t expected = 0;

    TB_ASSERT(terminal != NULL);
    *terminal = NULL;
    if (!GetConsoleMode(input, &input_mode))
    {
        return tb_terminal_fail(error, TB_TERMINAL_UNAVAILABLE, "the input is not a console");
    }
    if (!GetConsoleMode(output, &output_mode))
    {
        return tb_terminal_fail(error, TB_TERMINAL_UNAVAILABLE, "the output is not a console");
    }
    const DWORD open_output_mode =
        output_mode | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING;
    if (!SetConsoleMode(output, open_output_mode))
    {
        /* coverage-off: every console of Windows 10 and later processes VT */
        return tb_terminal_fail(error, TB_TERMINAL_UNAVAILABLE,
                                "the console does not process VT sequences: error %lu",
                                (unsigned long)GetLastError());
        /* coverage-on */
    }
    if (!tb_platform_atomic_size_compare_exchange(&tb_win32_terminal_open_count, &expected, 1))
    {
        (void)SetConsoleMode(output, output_mode);
        return tb_terminal_fail(error, TB_TERMINAL_SYSTEM_ERROR,
                                "the process has a terminal open already");
    }
    const tb_terminal_options defaults = TB_TERMINAL_OPTIONS_INIT;
    const tb_allocator allocator =
        tb_allocator_resolve(options != NULL ? options->allocator : defaults.allocator);
    tb_win32_terminal *native = TB_ALLOCATOR_NEW(&allocator, tb_win32_terminal);
    native->allocator = allocator;
    native->input = input;
    native->output = output;
    native->input_mode = input_mode;
    native->output_mode = output_mode;
    native->open_output_mode = open_output_mode;
    native->mouse = options != NULL && options->mouse;
    native->translation.output = output;
    (void)tb_win32_window(output, &native->translation.size, &native->translation.window_top);
    *terminal = tb_terminal_create(&tb_win32_terminal_driver, native, options);
    if (error != NULL)
    {
        *error = (tb_terminal_error)TB_TERMINAL_ERROR_INIT;
    }
    return TB_TERMINAL_OK;
}

static DWORD tb_win32_standard_handle(tb_terminal_stream stream)
{
    switch (stream)
    {
    case TB_TERMINAL_STANDARD_INPUT:
        return STD_INPUT_HANDLE;
    case TB_TERMINAL_STANDARD_OUTPUT:
        return STD_OUTPUT_HANDLE;
    case TB_TERMINAL_STANDARD_ERROR:
        return STD_ERROR_HANDLE;
    }
    return STD_INPUT_HANDLE;
}

bool tb_terminal_stream_is_terminal(tb_terminal_stream stream)
{
    const HANDLE handle = GetStdHandle(tb_win32_standard_handle(stream));
    DWORD mode = 0;
    return handle != NULL && handle != INVALID_HANDLE_VALUE && GetConsoleMode(handle, &mode) != 0;
}

tb_terminal_result tb_terminal_open(const tb_terminal_options *options, tb_terminal **terminal,
                                    tb_terminal_error *error)
{
    TB_ASSERT(terminal != NULL);
    *terminal = NULL;
    if (!tb_terminal_stream_is_terminal(TB_TERMINAL_STANDARD_INPUT))
    {
        return tb_terminal_fail(error, TB_TERMINAL_UNAVAILABLE, "standard input is not a console");
    }
    if (!tb_terminal_stream_is_terminal(TB_TERMINAL_STANDARD_OUTPUT))
    {
        return tb_terminal_fail(error, TB_TERMINAL_UNAVAILABLE, "standard output is not a console");
    }
    return tb_win32_terminal_open_handles(
        GetStdHandle(STD_INPUT_HANDLE), GetStdHandle(STD_OUTPUT_HANDLE), options, terminal, error);
}
