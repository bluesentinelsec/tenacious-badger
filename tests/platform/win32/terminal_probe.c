/* The program platform/win32/terminal_console_test.c runs in a
 * pseudoconsole: it opens its console with badger/terminal.h as any
 * command-line program would, and reports what it saw to the file its first
 * argument names, a line at a time. Markers it writes to the console ("READY",
 * "KEYS", "RESIZED") tell the case when to type. It ends in raw mode, so that
 * the exit handler puts the console's modes back. */
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/process.h"
#include "badger/str.h"
#include "badger/terminal.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdlib.h>

/* How long each read waits before the probe gives up. */
#define PROBE_WAIT_NANOSECONDS ((uint64_t)15000000000)

/* The keys the case types before it resizes the console. */
#define PROBE_KEYS 5

/* The UTF-16 units of the text the probe writes and reads back. */
#define PROBE_SHOWN_UNITS 11

static char report[2048];

static void note(const char *line)
{
    const size_t used = tb_str_length(report);
    (void)tb_fmt_buffer(report + used, sizeof(report) - used, "%s\n", line);
}

static void describe(const tb_terminal_event *event)
{
    static const char *const modifiers[] = {"",      "+shift",      "+alt",      "+shift+alt",
                                            "+ctrl", "+shift+ctrl", "+alt+ctrl", "+shift+alt+ctrl"};
    char line[128] = {0};
    switch (event->type)
    {
    case TB_TERMINAL_EVENT_KEY:
        if (event->key == TB_TERMINAL_KEY_CHARACTER)
        {
            (void)tb_fmt_buffer(line, sizeof(line), "'%s'%s", event->text,
                                modifiers[event->modifiers & 7u]);
        }
        else
        {
            (void)tb_fmt_buffer(line, sizeof(line), "%s%s", tb_terminal_key_name(event->key),
                                modifiers[event->modifiers & 7u]);
        }
        break;
    case TB_TERMINAL_EVENT_RESIZE:
        (void)tb_fmt_buffer(line, sizeof(line), "resize: %ux%u", event->size.columns,
                            event->size.rows);
        break;
    case TB_TERMINAL_EVENT_FOCUS:
        (void)tb_fmt_buffer(line, sizeof(line), "focus: %s", event->focused ? "in" : "out");
        break;
    case TB_TERMINAL_EVENT_PASTE:
    case TB_TERMINAL_EVENT_MOUSE:
        (void)tb_fmt_buffer(line, sizeof(line), "other");
        break;
    }
    note(line);
}

/* Read events until one that is not focus, describing each; false when none
 * came in time. */
static bool read_one(tb_terminal *terminal, tb_terminal_event *event)
{
    for (;;)
    {
        if (tb_terminal_read(terminal, PROBE_WAIT_NANOSECONDS, event, NULL) != TB_TERMINAL_OK)
        {
            note("no event came");
            return false;
        }
        describe(event);
        if (event->type != TB_TERMINAL_EVENT_FOCUS)
        {
            return true;
        }
    }
}

static void say(tb_terminal *terminal, const char *text)
{
    (void)tb_terminal_write(terminal, text, tb_str_length(text), NULL);
}

static void run(tb_terminal *terminal)
{
    const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD cooked_input = 0;
    DWORD raw_input = 0;
    tb_terminal_size size = {0};
    tb_terminal_event event = TB_ZERO;

    (void)GetConsoleMode(input, &cooked_input);
    if (tb_terminal_enter_raw(terminal, NULL) != TB_TERMINAL_OK)
    {
        note("raw: refused");
        return;
    }
    (void)GetConsoleMode(input, &raw_input);
    const DWORD cooked_bits = ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT;
    note((raw_input & cooked_bits) == 0 ? "raw: line input, echo and processed input off"
                                        : "raw: still cooked");
    tb_terminal_size_of(terminal, &size);
    char line[64] = {0};
    (void)tb_fmt_buffer(line, sizeof(line), "size: %ux%u", size.columns, size.rows);
    note(line);

    say(terminal, "READY\r\n");
    for (size_t count = 0; count < PROBE_KEYS; count++)
    {
        if (!read_one(terminal, &event))
        {
            return;
        }
    }
    say(terminal, "KEYS\r\n");
    if (!read_one(terminal, &event))
    {
        return;
    }
    say(terminal, "RESIZED\r\n");
    do
    {
        if (tb_terminal_read(terminal, PROBE_WAIT_NANOSECONDS, &event, NULL) != TB_TERMINAL_OK)
        {
            note("no q came");
            return;
        }
    } while (!(event.type == TB_TERMINAL_EVENT_KEY && event.scalar == 'q'));
    /* A character split across two writes is shown whole: what the console
     * holds at the top-left of its window is read back as UTF-16. */
    say(terminal, "\x1b[H\x1b[2Kcaf\xC3");
    say(terminal, "\xA9 \xE2\x82\xAC done");
    static const WCHAR expected[] = L"caf\x00E9 \x20AC done";
    WCHAR held[PROBE_SHOWN_UNITS] = {0};
    DWORD got = 0;
    CONSOLE_SCREEN_BUFFER_INFO information = {0};
    (void)GetConsoleScreenBufferInfo(output, &information);
    const COORD corner = {0, information.srWindow.Top};
    (void)ReadConsoleOutputCharacterW(output, held, PROBE_SHOWN_UNITS, corner, &got);
    bool same = got == PROBE_SHOWN_UNITS;
    for (size_t index = 0; same && index < PROBE_SHOWN_UNITS; index++)
    {
        same = held[index] == expected[index];
    }
    note(same ? "shown: UTF-8 written as it was" : "shown: differs");
    say(terminal, "\r\n");

    DWORD left_input = 0;
    tb_terminal_leave_raw(terminal);
    (void)GetConsoleMode(input, &left_input);
    note(left_input == cooked_input ? "left raw: input mode restored" : "left raw: input differs");
}

int main(int count, char **arguments)
{
    tb_terminal *terminal = NULL;
    const tb_terminal_options options = {NULL, true, true, true};
    const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD output_mode = 0;
    DWORD closed_mode = 0;

    if (count < 2)
    {
        return 2;
    }
    const bool input_is = tb_process_input_is_terminal();
    const bool output_is = tb_process_output_is_terminal();
    note(input_is && output_is ? "terminals: input output" : "terminals: not both");
    (void)GetConsoleMode(output, &output_mode);
    if (tb_terminal_open(&options, &terminal, NULL) != TB_TERMINAL_OK)
    {
        note("open: refused");
    }
    else
    {
        run(terminal);
        tb_terminal_close(terminal);
        (void)GetConsoleMode(output, &closed_mode);
        note(closed_mode == output_mode ? "closed: output mode restored"
                                        : "closed: output mode differs");
    }
    const tb_path_view path = {arguments[1], tb_str_length(arguments[1])};
    if (tb_fs_write_file(path, report, tb_str_length(report)) != TB_FS_OK)
    {
        return 3;
    }
    /* Ending in raw mode: the exit handler puts the modes back. */
    if (tb_terminal_open(&options, &terminal, NULL) == TB_TERMINAL_OK)
    {
        (void)tb_terminal_enter_raw(terminal, NULL);
    }
    return EXIT_SUCCESS;
}
