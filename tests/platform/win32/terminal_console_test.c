/* The terminal driver of Windows: what a console's input records become,
 * given records of the case's own; what is not a console; and the whole
 * driver in a pseudoconsole the case makes with CreatePseudoConsole, in which
 * tb_terminal_probe runs while the case plays the terminal emulator. Nothing
 * is typed into a console a person is using. */
#include "platform/win32/terminal_console.h"

#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/platform.h"
#include "badger/process.h"
#include "badger/str.h"
#include "badger/thread.h"

#include "tb_test.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

/* What a translation handed on: the bytes for the decoder, and the events. */
typedef struct handed
{
    char bytes[64];
    size_t length;
    tb_terminal_event events[8];
    size_t count;
} handed;

static void take_bytes(void *context, const char *bytes, size_t length)
{
    handed *into = context;
    if (into->length + length <= sizeof(into->bytes))
    {
        memcpy(into->bytes + into->length, bytes, length);
    }
    into->length += length;
}

static void take_event(void *context, const tb_terminal_event *event)
{
    handed *into = context;
    if (into->count < TB_TEST_COUNT_OF(into->events))
    {
        into->events[into->count] = *event;
    }
    into->count++;
}

static INPUT_RECORD key(WCHAR character, WORD code, DWORD held, BOOL down)
{
    INPUT_RECORD record = {0};
    record.EventType = KEY_EVENT;
    record.Event.KeyEvent.bKeyDown = down;
    record.Event.KeyEvent.wRepeatCount = 1;
    record.Event.KeyEvent.wVirtualKeyCode = code;
    record.Event.KeyEvent.uChar.UnicodeChar = character;
    record.Event.KeyEvent.dwControlKeyState = held;
    return record;
}

static INPUT_RECORD mouse(SHORT column, SHORT row, DWORD buttons, DWORD flags)
{
    INPUT_RECORD record = {0};
    record.EventType = MOUSE_EVENT;
    record.Event.MouseEvent.dwMousePosition.X = column;
    record.Event.MouseEvent.dwMousePosition.Y = row;
    record.Event.MouseEvent.dwButtonState = buttons;
    record.Event.MouseEvent.dwEventFlags = flags;
    return record;
}

static void translate(tb_win32_console_input *state, const INPUT_RECORD *records, size_t count,
                      handed *into)
{
    const tb_terminal_input input = {take_bytes, take_event, into};
    tb_win32_console_translate(state, records, count, &input);
}

/* The characters of keys go to the decoder as UTF-8, a character beyond
 * U+FFFF joined from its two halves; releases and keys alone are dropped. */
TB_TEST(platform_terminal_win32, key_characters_are_utf8)
{
    tb_win32_console_input state = {0};
    handed got = {0};
    INPUT_RECORD records[] = {
        key(L'a', 'A', 0, TRUE),
        key(L'a', 'A', 0, FALSE),
        key(0x00E9, 0, 0, TRUE),
        key(0xD83D, 0, 0, TRUE),
        key(0xDE00, 0, 0, TRUE),
        key(0, VK_SHIFT, SHIFT_PRESSED, TRUE),
        key(0x0003, 'C', LEFT_CTRL_PRESSED, TRUE),
    };
    records[0].Event.KeyEvent.wRepeatCount = 2;
    translate(&state, records, TB_TEST_COUNT_OF(records), &got);
    TB_TEST_EXPECT_UINT(got.count, ==, 0);
    TB_TEST_REQUIRE_UINT(got.length, ==, 9);
    TB_TEST_EXPECT_BYTES(got.bytes, "aa\xC3\xA9\xF0\x9F\x98\x80\x03", 9);
}

/* A half of a surrogate pair without its other half is U+FFFD. */
TB_TEST(platform_terminal_win32, lone_surrogates_are_replaced)
{
    tb_win32_console_input state = {0};
    handed got = {0};
    const INPUT_RECORD records[] = {
        key(0xDE00, 0, 0, TRUE), key(0xD83D, 0, 0, TRUE), key(L'x', 0, 0, TRUE),
        key(0xD83D, 0, 0, TRUE), key(0xD83D, 0, 0, TRUE),
    };
    translate(&state, records, TB_TEST_COUNT_OF(records), &got);
    TB_TEST_REQUIRE_UINT(got.length, ==, 10);
    TB_TEST_EXPECT_BYTES(got.bytes, "\xEF\xBF\xBD\xEF\xBF\xBDx\xEF\xBF\xBD", 10);
    TB_TEST_EXPECT_UINT(state.high_surrogate, ==, 0xD83D);
}

/* Without VT input, Alt with a key is sent as Escape and the key, as
 * terminals send it; AltGr, which is Control and Alt, types its character
 * alone. With VT input, the console has put the Escape in already. */
TB_TEST(platform_terminal_win32, alt_is_escape_without_vt_input)
{
    tb_win32_console_input state = {0};
    handed got = {0};
    const INPUT_RECORD records[] = {
        key(L'x', 'X', LEFT_ALT_PRESSED, TRUE),
        key(0x20AC, 'E', RIGHT_ALT_PRESSED | LEFT_CTRL_PRESSED, TRUE),
        key(0x1B, VK_ESCAPE, LEFT_ALT_PRESSED, TRUE),
    };
    translate(&state, records, TB_TEST_COUNT_OF(records), &got);
    TB_TEST_REQUIRE_UINT(got.length, ==, 6);
    TB_TEST_EXPECT_BYTES(got.bytes, "\x1bx\xE2\x82\xAC\x1b", 6);
    state.virtual_terminal_input = true;
    got = (handed){0};
    translate(&state, records, 1, &got);
    TB_TEST_REQUIRE_UINT(got.length, ==, 1);
    TB_TEST_EXPECT_BYTES(got.bytes, "x", 1);
}

/* Keys without a character are events, with their modifiers. */
TB_TEST(platform_terminal_win32, named_keys_are_events)
{
    tb_win32_console_input state = {0};
    handed got = {0};
    const INPUT_RECORD records[] = {
        key(0, VK_UP, LEFT_CTRL_PRESSED, TRUE),
        key(0, VK_DELETE, SHIFT_PRESSED | RIGHT_ALT_PRESSED, TRUE),
        key(0, VK_F12, 0, TRUE),
        key(0, VK_UP, 0, FALSE),
    };
    translate(&state, records, TB_TEST_COUNT_OF(records), &got);
    TB_TEST_REQUIRE_UINT(got.count, ==, 3);
    TB_TEST_EXPECT_INT(got.events[0].key, ==, TB_TERMINAL_KEY_UP);
    TB_TEST_EXPECT_UINT(got.events[0].modifiers, ==, TB_TERMINAL_MODIFIER_CONTROL);
    TB_TEST_EXPECT_INT(got.events[1].key, ==, TB_TERMINAL_KEY_DELETE);
    TB_TEST_EXPECT_UINT(got.events[1].modifiers, ==,
                        TB_TERMINAL_MODIFIER_SHIFT | TB_TERMINAL_MODIFIER_ALT);
    TB_TEST_EXPECT_INT(got.events[2].key, ==, TB_TERMINAL_KEY_F12);
}

/* Mouse records become presses and releases of each button that changed,
 * motion while a button is held, and the wheel, in cells of the window. */
TB_TEST(platform_terminal_win32, mouse_records_are_events)
{
    tb_win32_console_input state = {0};
    handed got = {0};
    state.window_top = 10;
    const INPUT_RECORD records[] = {
        mouse(3, 12, FROM_LEFT_1ST_BUTTON_PRESSED, 0),
        mouse(4, 12, FROM_LEFT_1ST_BUTTON_PRESSED, MOUSE_MOVED),
        mouse(4, 12, 0, 0),
        mouse(5, 12, 0, MOUSE_MOVED),
        mouse(5, 13, (DWORD)120 << 16u, MOUSE_WHEELED),
        mouse(5, 13, (DWORD)(WORD)-120 << 16u, MOUSE_WHEELED),
        mouse(5, 13, (DWORD)120 << 16u, MOUSE_HWHEELED),
        mouse(0, 5, RIGHTMOST_BUTTON_PRESSED | FROM_LEFT_2ND_BUTTON_PRESSED, DOUBLE_CLICK),
    };
    translate(&state, records, TB_TEST_COUNT_OF(records), &got);
    TB_TEST_REQUIRE_UINT(got.count, ==, 7);
    TB_TEST_EXPECT_INT(got.events[0].button, ==, TB_TERMINAL_MOUSE_LEFT);
    TB_TEST_EXPECT_INT(got.events[0].action, ==, TB_TERMINAL_MOUSE_PRESS);
    TB_TEST_EXPECT_UINT(got.events[0].column, ==, 3);
    TB_TEST_EXPECT_UINT(got.events[0].row, ==, 2);
    TB_TEST_EXPECT_INT(got.events[1].action, ==, TB_TERMINAL_MOUSE_MOVE);
    TB_TEST_EXPECT_UINT(got.events[1].column, ==, 4);
    TB_TEST_EXPECT_INT(got.events[2].action, ==, TB_TERMINAL_MOUSE_RELEASE);
    TB_TEST_EXPECT_INT(got.events[3].button, ==, TB_TERMINAL_MOUSE_WHEEL_UP);
    TB_TEST_EXPECT_INT(got.events[4].button, ==, TB_TERMINAL_MOUSE_WHEEL_DOWN);
    TB_TEST_EXPECT_INT(got.events[5].button, ==, TB_TERMINAL_MOUSE_RIGHT);
    TB_TEST_EXPECT_UINT(got.events[5].row, ==, 0);
    TB_TEST_EXPECT_INT(got.events[6].button, ==, TB_TERMINAL_MOUSE_MIDDLE);
}

/* A resize is an event when the size changed; focus records are events;
 * menu records are the console's own. */
TB_TEST(platform_terminal_win32, resize_focus_and_menu_records)
{
    tb_win32_console_input state = {0};
    handed got = {0};
    INPUT_RECORD records[5] = {0};
    records[0].EventType = WINDOW_BUFFER_SIZE_EVENT;
    records[0].Event.WindowBufferSizeEvent.dwSize.X = 100;
    records[0].Event.WindowBufferSizeEvent.dwSize.Y = 30;
    records[1] = records[0];
    records[2].EventType = WINDOW_BUFFER_SIZE_EVENT;
    records[3].EventType = FOCUS_EVENT;
    records[3].Event.FocusEvent.bSetFocus = TRUE;
    records[4].EventType = MENU_EVENT;
    translate(&state, records, TB_TEST_COUNT_OF(records), &got);
    TB_TEST_REQUIRE_UINT(got.count, ==, 2);
    TB_TEST_EXPECT_INT(got.events[0].type, ==, TB_TERMINAL_EVENT_RESIZE);
    TB_TEST_EXPECT_UINT(got.events[0].size.columns, ==, 100);
    TB_TEST_EXPECT_UINT(got.events[0].size.rows, ==, 30);
    TB_TEST_EXPECT_INT(got.events[1].type, ==, TB_TERMINAL_EVENT_FOCUS);
    TB_TEST_EXPECT(got.events[1].focused);
}

/* A pipe is not a console, as input or as output, and standard streams that
 * are pipes are not a terminal. */
TB_TEST(platform_terminal_win32, pipes_are_not_consoles)
{
    HANDLE reader = NULL;
    HANDLE writer = NULL;
    tb_terminal *terminal = NULL;
    tb_terminal_error error = TB_TERMINAL_ERROR_INIT;

    TB_TEST_REQUIRE(CreatePipe(&reader, &writer, NULL, 0));
    const tb_terminal_result input =
        tb_win32_terminal_open_handles(reader, writer, NULL, &terminal, &error);
    const HANDLE saved_input = GetStdHandle(STD_INPUT_HANDLE);
    const HANDLE saved_output = GetStdHandle(STD_OUTPUT_HANDLE);
    (void)SetStdHandle(STD_INPUT_HANDLE, reader);
    const bool is_terminal = tb_process_input_is_terminal();
    const tb_terminal_result standard = tb_terminal_open(NULL, &terminal, NULL);
    (void)SetStdHandle(STD_INPUT_HANDLE, saved_input);
    (void)SetStdHandle(STD_OUTPUT_HANDLE, saved_output);
    (void)CloseHandle(reader);
    (void)CloseHandle(writer);
    TB_TEST_EXPECT_INT(input, ==, TB_TERMINAL_UNAVAILABLE);
    TB_TEST_EXPECT_STRING(error.message, ==, "the input is not a console");
    TB_TEST_EXPECT(!is_terminal);
    TB_TEST_EXPECT_INT(standard, ==, TB_TERMINAL_UNAVAILABLE);
    TB_TEST_EXPECT_POINTER(terminal, ==, NULL);
}

/* ---------------------------------------------------------------------------
 * The driver in a pseudoconsole.
 * ------------------------------------------------------------------------- */

/* How long the case waits for the probe at each step. */
#define PATIENCE_MILLISECONDS 20000u
#define POLL_NANOSECONDS ((uint64_t)10000000)

/* What the pseudoconsole wrote, read by a thread of its own so that the
 * pseudoconsole never blocks on a full pipe. */
typedef struct console_output
{
    HANDLE pipe;
    tb_mutex lock;
    char bytes[65536];
    size_t length;
} console_output;

static void drain(void *argument)
{
    console_output *output = argument;
    char chunk[4096] = {0};
    DWORD got = 0;
    while (ReadFile(output->pipe, chunk, sizeof(chunk), &got, NULL) && got > 0)
    {
        tb_mutex_lock(&output->lock);
        const size_t room = sizeof(output->bytes) - output->length;
        const size_t kept = got < room ? got : room;
        memcpy(output->bytes + output->length, chunk, kept);
        output->length += kept;
        tb_mutex_unlock(&output->lock);
    }
}

/* Wait until the pseudoconsole has written `text`. */
static bool wait_for_output(console_output *output, const char *text)
{
    const size_t length = tb_str_length(text);
    const uint64_t deadline =
        tb_platform_clock_nanoseconds() + (uint64_t)PATIENCE_MILLISECONDS * 1000000u;
    while (tb_platform_clock_nanoseconds() < deadline)
    {
        bool found = false;
        tb_mutex_lock(&output->lock);
        for (size_t index = 0; index + length <= output->length && !found; index++)
        {
            found = memcmp(output->bytes + index, text, length) == 0;
        }
        tb_mutex_unlock(&output->lock);
        if (found)
        {
            return true;
        }
        tb_platform_sleep(POLL_NANOSECONDS);
    }
    return false;
}

static bool type(HANDLE pipe, const char *bytes)
{
    DWORD written = 0;
    const DWORD length = (DWORD)tb_str_length(bytes);
    return WriteFile(pipe, bytes, length, &written, NULL) && written == length;
}

/* The lines of the probe's report but its focus events, which a console
 * sends as it pleases. */
static void without_focus(const char *report, size_t length, char *kept, size_t capacity)
{
    size_t used = 0;
    size_t start = 0;
    while (start < length)
    {
        size_t end = start;
        while (end < length && report[end] != '\n')
        {
            end++;
        }
        const size_t line = end - start;
        if (!(line >= 6 && memcmp(report + start, "focus:", 6) == 0) && used + line + 2 < capacity)
        {
            memcpy(kept + used, report + start, line);
            used += line;
            kept[used] = '\n';
            used++;
        }
        start = end + 1;
    }
    kept[used] = '\0';
}

/* The probe opens the pseudoconsole as its terminal, enters raw mode, and
 * reports each event of what the case types, then the size the case gives
 * the pseudoconsole; then it writes UTF-8 in two pieces split inside a
 * character, which the pseudoconsole shows whole, and reports that leaving
 * raw mode and closing put the console's modes back. */
TB_TEST(platform_terminal_win32, the_driver_in_a_pseudoconsole)
{
    static wchar_t command[1024] = {0};
    static char report_path[MAX_PATH] = {0};
    static console_output output = {0};
    HANDLE input_read = NULL;
    HANDLE input_write = NULL;
    HANDLE output_write = NULL;
    HPCON console = NULL;
    PROCESS_INFORMATION process = {0};
    STARTUPINFOEXW startup = {0};
    SIZE_T attributes_size = 0;
    char attributes[256] = {0};
    tb_thread reader = {0};
    bool ready = false;
    bool shown = false;
    DWORD ended = WAIT_FAILED;

    output = (console_output){0};
    char directory[MAX_PATH] = {0};
    const DWORD directory_length = GetTempPathA(MAX_PATH, directory);
    TB_TEST_REQUIRE(directory_length > 0 && directory_length < MAX_PATH - 40);
    TB_TEST_REQUIRE(tb_fmt_buffer(report_path, sizeof(report_path), "%stb_terminal_probe_%lu.txt",
                                  directory, (unsigned long)GetCurrentProcessId()) > 0);
    TB_TEST_REQUIRE(swprintf(command, TB_TEST_COUNT_OF(command), L"\"%hs\" \"%hs\"",
                             TB_TERMINAL_PROBE, report_path) > 0);
    TB_TEST_REQUIRE(CreatePipe(&input_read, &input_write, NULL, 0));
    TB_TEST_REQUIRE(CreatePipe(&output.pipe, &output_write, NULL, 0));
    const COORD size = {80, 25};
    if (FAILED(CreatePseudoConsole(size, input_read, output_write, 0, &console)))
    {
        TB_TEST_SKIP("this Windows has no pseudoconsole");
        return;
    }
    /* The pseudoconsole has its own handles to these now. */
    (void)CloseHandle(input_read);
    (void)CloseHandle(output_write);
    tb_thread_create(&reader, drain, &output);

    TB_TEST_REQUIRE(!InitializeProcThreadAttributeList(NULL, 1, 0, &attributes_size) &&
                    attributes_size <= sizeof(attributes));
    startup.lpAttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)(void *)attributes;
    TB_TEST_REQUIRE(
        InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &attributes_size));
    TB_TEST_REQUIRE(UpdateProcThreadAttribute(startup.lpAttributeList, 0,
                                              PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, console,
                                              sizeof(console), NULL, NULL));
    startup.StartupInfo.cb = sizeof(startup);
    /* No standard handles of the case's: the probe's are the pseudoconsole's. */
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    const BOOL started =
        CreateProcessW(NULL, command, NULL, NULL, FALSE, EXTENDED_STARTUPINFO_PRESENT, NULL, NULL,
                       &startup.StartupInfo, &process);
    if (started)
    {
        ready = wait_for_output(&output, "READY");
        if (ready)
        {
            (void)type(input_write, "a\xC3\xA9\x1b[A\x03\r");
            /* The probe reports the keys before it waits for the resize. */
            (void)wait_for_output(&output, "KEYS");
            const COORD wider = {100, 30};
            (void)ResizePseudoConsole(console, wider);
            (void)wait_for_output(&output, "RESIZED");
            (void)type(input_write, "q");
            shown = wait_for_output(&output, "caf\xC3\xA9 \xE2\x82\xAC done");
        }
        ended = WaitForSingleObject(process.hProcess, PATIENCE_MILLISECONDS);
        if (ended != WAIT_OBJECT_0)
        {
            (void)TerminateProcess(process.hProcess, 1);
        }
    }
    DWORD status = 1;
    if (started)
    {
        (void)GetExitCodeProcess(process.hProcess, &status);
        (void)CloseHandle(process.hThread);
        (void)CloseHandle(process.hProcess);
    }
    DeleteProcThreadAttributeList(startup.lpAttributeList);
    ClosePseudoConsole(console);
    (void)CloseHandle(input_write);
    tb_thread_join(&reader);
    (void)CloseHandle(output.pipe);

    tb_fs_buffer report = {0};
    const tb_path_view path = {report_path, tb_str_length(report_path)};
    const tb_fs_result read = tb_fs_read_file(path, NULL, 65536, &report);
    char kept[1024] = {0};
    if (read == TB_FS_OK)
    {
        without_focus((const char *)report.data, report.length, kept, sizeof(kept));
    }
    tb_fs_buffer_free(&report);
    (void)tb_fs_remove(path);
    TB_TEST_REQUIRE(started);
    TB_TEST_EXPECT(ready);
    TB_TEST_EXPECT(ended == WAIT_OBJECT_0);
    TB_TEST_EXPECT_UINT(status, ==, 0);
    TB_TEST_EXPECT(shown);
    TB_TEST_REQUIRE_INT(read, ==, TB_FS_OK);
    TB_TEST_EXPECT_STRING(kept, ==,
                          "terminals: input output\n"
                          "raw: line input, echo and processed input off\n"
                          "size: 80x25\n"
                          "'a'\n'\xC3\xA9'\nup\n'c'+ctrl\nenter\n"
                          "resize: 100x30\n"
                          "left raw: input mode restored\n"
                          "closed: output mode restored\n");
}
