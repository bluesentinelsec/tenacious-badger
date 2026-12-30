/* The Windows side of badger/process.h: a command line in UTF-16, split as
 * the system splits it, and converted to UTF-8, including what the ANSI
 * code page cannot hold; and the standard streams, a pipe, none and a
 * console, each set as the process's standard handle for the test; and the
 * console mode that makes a console show escape sequences. */
#include "badger/process.h"

#include "badger/test.h"
#include "process_arguments.h"
#include "process_run.h"

#include <stdint.h>

TB_TEST(platform_process_win32, a_command_line_is_split_and_converted_to_utf8)
{
    /* The program; "café"; "two words", quoted; a\"b, an escaped quote;
     * U+1F600, outside the Basic Multilingual Plane; an empty argument. */
    static const WCHAR line[] = L"C:\\Games\\burrow.exe caf\u00e9 \"two words\" a\\\"b "
                                L"\xD83D\xDE00 \"\"";
    static const char *const expected[] = {
        "C:\\Games\\burrow.exe", "caf\xC3\xA9", "two words", "a\"b", "\xF0\x9F\x98\x80", "",
    };
    tb_arguments arguments = TB_ARGUMENTS_INIT;

    TB_TEST_REQUIRE(tb_win32_arguments_from(line, &arguments));
    TB_TEST_REQUIRE_UINT(arguments.count, ==, TB_TEST_COUNT_OF(expected));
    for (size_t index = 0; index < arguments.count; index++)
    {
        TB_TEST_CONTEXT("argument %zu", index);
        TB_TEST_EXPECT_STRING(arguments.values[index], ==, expected[index]);
    }
    tb_process_release_arguments(&arguments);
}

/* A lone surrogate is not text; it becomes U+FFFD rather than invalid
 * UTF-8. */
TB_TEST(platform_process_win32, an_unpaired_surrogate_becomes_the_replacement_character)
{
    static const WCHAR line[] = L"program x\xD800y";
    tb_arguments arguments = TB_ARGUMENTS_INIT;

    TB_TEST_REQUIRE(tb_win32_arguments_from(line, &arguments));
    TB_TEST_REQUIRE_UINT(arguments.count, ==, 2);
    TB_TEST_EXPECT_STRING(arguments.values[1], ==, "x\xEF\xBF\xBDy");
    tb_process_release_arguments(&arguments);
}

/* The process's own command line holds this executable's name. */
TB_TEST(platform_process_win32, the_processes_arguments_come_from_the_system)
{
    char program[] = "ignored";
    char *values[] = {program, NULL};
    tb_arguments arguments = TB_ARGUMENTS_INIT;

    TB_TEST_REQUIRE(tb_process_get_arguments(1, values, &arguments));
    TB_TEST_REQUIRE_UINT(arguments.count, >=, 1);
    TB_TEST_EXPECT_STRING(arguments.values[0], !=, "ignored");
    tb_process_release_arguments(&arguments);
}

/* ---------------------------------------------------------------------------
 * The standard streams. Each test sets the process's standard handles to
 * what it reads or feeds, and puts them back.
 * ------------------------------------------------------------------------- */

typedef struct saved_handles
{
    HANDLE input;
    HANDLE output;
    HANDLE error;
} saved_handles;

static saved_handles save_handles(void)
{
    saved_handles saved = {GetStdHandle(STD_INPUT_HANDLE), GetStdHandle(STD_OUTPUT_HANDLE),
                           GetStdHandle(STD_ERROR_HANDLE)};
    return saved;
}

static void restore_handles(saved_handles saved)
{
    (void)SetStdHandle(STD_INPUT_HANDLE, saved.input);
    (void)SetStdHandle(STD_OUTPUT_HANDLE, saved.output);
    (void)SetStdHandle(STD_ERROR_HANDLE, saved.error);
}

/* What is written to a pipe as standard output is read from it as standard
 * input byte for byte, and its writer closing it is the end of the input. */
TB_TEST(platform_process_win32, a_pipe_is_written_and_read_byte_for_byte)
{
    static const char text[] = "caf\xC3\xA9\ntwo";
    HANDLE reader = NULL;
    HANDLE writer = NULL;
    char bytes[64] = {0};
    size_t length = 0;

    TB_TEST_REQUIRE(CreatePipe(&reader, &writer, NULL, 0));
    saved_handles saved = save_handles();
    (void)SetStdHandle(STD_OUTPUT_HANDLE, writer);
    bool written = tb_process_write(TB_PROCESS_OUTPUT, text, sizeof(text) - 1);
    (void)CloseHandle(writer);
    (void)SetStdHandle(STD_INPUT_HANDLE, reader);
    bool read = tb_process_read_input(bytes, sizeof(bytes), &length);
    size_t first = length;
    bool ended = tb_process_read_input(bytes + first, sizeof(bytes) - first, &length);
    restore_handles(saved);
    (void)CloseHandle(reader);
    TB_TEST_EXPECT(written && read && ended);
    TB_TEST_REQUIRE_UINT(first, ==, sizeof(text) - 1);
    TB_TEST_EXPECT_BYTES(bytes, text, sizeof(text) - 1);
    TB_TEST_EXPECT_UINT(length, ==, 0);
}

/* A pipe nobody reads refuses what is written. */
TB_TEST(platform_process_win32, a_pipe_nobody_reads_refuses_writes)
{
    HANDLE reader = NULL;
    HANDLE writer = NULL;

    TB_TEST_REQUIRE(CreatePipe(&reader, &writer, NULL, 0));
    (void)CloseHandle(reader);
    saved_handles saved = save_handles();
    (void)SetStdHandle(STD_ERROR_HANDLE, writer);
    bool written = tb_process_write(TB_PROCESS_ERROR, "lost", 4);
    restore_handles(saved);
    (void)CloseHandle(writer);
    TB_TEST_EXPECT(!written);
}

/* A process started detached has no standard streams: it writes nowhere,
 * and its input is at its end. */
TB_TEST(platform_process_win32, a_process_without_streams_writes_nowhere)
{
    char bytes[16] = {0};
    size_t length = 1;

    saved_handles saved = save_handles();
    (void)SetStdHandle(STD_OUTPUT_HANDLE, NULL);
    (void)SetStdHandle(STD_INPUT_HANDLE, NULL);
    bool written = tb_process_write(TB_PROCESS_OUTPUT, "nowhere", 7);
    bool read = tb_process_read_input(bytes, sizeof(bytes), &length);
    restore_handles(saved);
    TB_TEST_EXPECT(written);
    TB_TEST_EXPECT(read);
    TB_TEST_EXPECT_UINT(length, ==, 0);
}

/* A screen buffer of a console: the process's own console's, or one it makes
 * when it has none. false when no console can be made here. */
static bool open_console(bool *allocated, HANDLE *screen)
{
    *allocated = false;
    *screen =
        CreateConsoleScreenBuffer(GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                  NULL, CONSOLE_TEXTMODE_BUFFER, NULL);
    if (*screen == INVALID_HANDLE_VALUE)
    {
        /* With none, the console made becomes the standard handles. */
        (void)SetStdHandle(STD_INPUT_HANDLE, NULL);
        (void)SetStdHandle(STD_OUTPUT_HANDLE, NULL);
        (void)SetStdHandle(STD_ERROR_HANDLE, NULL);
    }
    if (*screen == INVALID_HANDLE_VALUE && AllocConsole())
    {
        *allocated = true;
        *screen = CreateConsoleScreenBuffer(GENERIC_READ | GENERIC_WRITE,
                                            FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                            CONSOLE_TEXTMODE_BUFFER, NULL);
    }
    return *screen != INVALID_HANDLE_VALUE;
}

/* A console is written as UTF-16, so it shows UTF-8 whatever its code page:
 * more than one piece's worth, split only between characters. */
TB_TEST(platform_process_win32, a_console_shows_utf8_whole)
{
    /* 1022 letters, then the euro sign's three bytes across the end of the
     * first piece of 1024. */
    static char text[1025] = {0};
    static WCHAR shown[1023] = {0};
    DWORD got = 0;
    bool allocated = false;
    HANDLE screen = NULL;

    saved_handles saved = save_handles();
    if (!open_console(&allocated, &screen))
    {
        restore_handles(saved);
        TB_TEST_SKIP("no console can be made here");
        return;
    }
    for (size_t index = 0; index < 1022; index++)
    {
        text[index] = 'a';
    }
    text[1022] = '\xE2';
    text[1023] = '\x82';
    text[1024] = '\xAC';
    COORD size = {80, 50};
    (void)SetConsoleScreenBufferSize(screen, size);
    (void)SetStdHandle(STD_OUTPUT_HANDLE, screen);
    bool written = tb_process_write(TB_PROCESS_OUTPUT, text, sizeof(text));
    restore_handles(saved);
    COORD origin = {0, 0};
    bool read = ReadConsoleOutputCharacterW(screen, shown, 1023, origin, &got) != 0;
    (void)CloseHandle(screen);
    if (allocated)
    {
        (void)FreeConsole();
        restore_handles(saved);
    }
    TB_TEST_EXPECT(written);
    TB_TEST_REQUIRE(read);
    TB_TEST_REQUIRE_UINT(got, ==, 1023);
    TB_TEST_EXPECT_UINT(shown[0], ==, L'a');
    TB_TEST_EXPECT_UINT(shown[1021], ==, L'a');
    TB_TEST_EXPECT_UINT(shown[1022], ==, 0x20AC);
}

/* Keys pressed into a console's input, a key down for each character. */
static bool press(HANDLE input, const WCHAR *keys, size_t count)
{
    INPUT_RECORD records[8] = {0};
    if (count > TB_TEST_COUNT_OF(records))
    {
        return false;
    }
    for (size_t index = 0; index < count; index++)
    {
        records[index].EventType = KEY_EVENT;
        records[index].Event.KeyEvent.bKeyDown = TRUE;
        records[index].Event.KeyEvent.wRepeatCount = 1;
        records[index].Event.KeyEvent.wVirtualKeyCode = keys[index] == L'\r' ? VK_RETURN : 0;
        records[index].Event.KeyEvent.uChar.UnicodeChar = keys[index];
    }
    DWORD written = 0;
    return WriteConsoleInputW(input, records, (DWORD)count, &written) && written == count;
}

/* A line typed at a console is read as UTF-8 ending in "\n"; Ctrl+Z at the
 * start of a line ends the input. Only in a console the test makes, so
 * nothing is typed into a console a person is using. */
TB_TEST(platform_process_win32, a_console_line_is_read_as_utf8)
{
    static const WCHAR typed[] = {L'h', 0x00E9, L'\r'};
    static const WCHAR end[] = {0x1A, L'\r'};
    char bytes[64] = {0};
    size_t length = 0;
    size_t first = 0;
    bool allocated = false;
    HANDLE screen = NULL;

    saved_handles saved = save_handles();
    if (!open_console(&allocated, &screen))
    {
        restore_handles(saved);
        TB_TEST_SKIP("no console can be made here");
        return;
    }
    (void)CloseHandle(screen);
    if (!allocated)
    {
        TB_TEST_SKIP("the process has a console already; nothing is typed into it");
        return;
    }
    /* The console made is the process's standard input now. */
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0;
    bool opened = input != NULL && input != INVALID_HANDLE_VALUE && GetConsoleMode(input, &mode);
    bool line = false;
    bool ended = false;
    if (opened)
    {
        line = press(input, typed, TB_TEST_COUNT_OF(typed)) &&
               tb_process_read_input(bytes, sizeof(bytes), &length);
        first = length;
        ended = press(input, end, TB_TEST_COUNT_OF(end)) &&
                tb_process_read_input(bytes + first, sizeof(bytes) - first, &length);
    }
    (void)FreeConsole();
    restore_handles(saved);
    TB_TEST_REQUIRE(opened);
    TB_TEST_EXPECT(line && ended);
    TB_TEST_REQUIRE_UINT(first, ==, 4);
    TB_TEST_EXPECT_BYTES(bytes, "h\xC3\xA9\n", 4);
    TB_TEST_EXPECT_UINT(length, ==, 0);
}

/* ---------------------------------------------------------------------------
 * Escape sequences on a console: virtual-terminal processing turned on
 * through stand-ins for GetConsoleMode and SetConsoleMode, so each answer a
 * console may give is tested, whatever console the tests run in.
 * ------------------------------------------------------------------------- */

/* What the stand-ins answer, and what they were asked. */
static struct
{
    BOOL get_succeeds;
    DWORD mode;
    BOOL set_succeeds;
    size_t sets;
    DWORD mode_set;
} fake_console;

static void fake_console_start(BOOL get_succeeds, DWORD mode, BOOL set_succeeds)
{
    fake_console.get_succeeds = get_succeeds;
    fake_console.mode = mode;
    fake_console.set_succeeds = set_succeeds;
    fake_console.sets = 0;
    fake_console.mode_set = 0;
}

static BOOL WINAPI fake_get_console_mode(HANDLE handle, LPDWORD mode)
{
    (void)handle;
    *mode = fake_console.mode;
    return fake_console.get_succeeds;
}

static BOOL WINAPI fake_set_console_mode(HANDLE handle, DWORD mode)
{
    (void)handle;
    fake_console.sets++;
    fake_console.mode_set = mode;
    return fake_console.set_succeeds;
}

/* Any handle that is not NULL or INVALID_HANDLE_VALUE: the stand-ins do not
 * read it. */
#define FAKE_CONSOLE_HANDLE ((HANDLE)(intptr_t)0x40)

/* A console without the mode gets it, with the processed output it needs,
 * and keeps the modes it had. */
TB_TEST(platform_process_win32, escapes_are_turned_on_for_a_console_without_them)
{
    fake_console_start(TRUE, ENABLE_WRAP_AT_EOL_OUTPUT, TRUE);
    TB_TEST_EXPECT(tb_win32_enable_escapes_with(FAKE_CONSOLE_HANDLE, fake_get_console_mode,
                                                fake_set_console_mode));
    TB_TEST_EXPECT_UINT(fake_console.sets, ==, 1);
    TB_TEST_EXPECT_UINT(fake_console.mode_set, ==,
                        ENABLE_WRAP_AT_EOL_OUTPUT | ENABLE_PROCESSED_OUTPUT |
                            ENABLE_VIRTUAL_TERMINAL_PROCESSING);
}

/* A console that has it, as Windows Terminal's does, is left as it is. */
TB_TEST(platform_process_win32, a_console_with_escapes_is_left_alone)
{
    fake_console_start(TRUE, ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING, TRUE);
    TB_TEST_EXPECT(tb_win32_enable_escapes_with(FAKE_CONSOLE_HANDLE, fake_get_console_mode,
                                                fake_set_console_mode));
    TB_TEST_EXPECT_UINT(fake_console.sets, ==, 0);
}

/* A console older than Windows 10 refuses the mode: no escapes, and the
 * policy falls back to plain text. */
TB_TEST(platform_process_win32, a_console_that_refuses_escapes_has_none)
{
    fake_console_start(TRUE, ENABLE_PROCESSED_OUTPUT, FALSE);
    TB_TEST_EXPECT(!tb_win32_enable_escapes_with(FAKE_CONSOLE_HANDLE, fake_get_console_mode,
                                                 fake_set_console_mode));
    TB_TEST_EXPECT_UINT(fake_console.sets, ==, 1);
}

/* A handle that is no console, or none, is never set. */
TB_TEST(platform_process_win32, no_console_has_no_escapes)
{
    fake_console_start(FALSE, 0, TRUE);
    TB_TEST_EXPECT(!tb_win32_enable_escapes_with(FAKE_CONSOLE_HANDLE, fake_get_console_mode,
                                                 fake_set_console_mode));
    TB_TEST_EXPECT(
        !tb_win32_enable_escapes_with(NULL, fake_get_console_mode, fake_set_console_mode));
    TB_TEST_EXPECT(!tb_win32_enable_escapes_with(INVALID_HANDLE_VALUE, fake_get_console_mode,
                                                 fake_set_console_mode));
    TB_TEST_EXPECT_UINT(fake_console.sets, ==, 0);
}

/* Standard output and standard error are asked each on its own: a pipe is
 * no terminal, and shows no escapes. */
TB_TEST(platform_process_win32, a_pipe_is_no_terminal_and_shows_no_escapes)
{
    HANDLE reader = NULL;
    HANDLE writer = NULL;

    TB_TEST_REQUIRE(CreatePipe(&reader, &writer, NULL, 0));
    saved_handles saved = save_handles();
    (void)SetStdHandle(STD_OUTPUT_HANDLE, writer);
    (void)SetStdHandle(STD_ERROR_HANDLE, writer);
    const bool output_terminal = tb_process_output_is_terminal();
    const bool error_terminal = tb_process_error_is_terminal();
    const bool output_escapes = tb_process_enable_escapes(TB_PROCESS_OUTPUT);
    const bool error_escapes = tb_process_enable_escapes(TB_PROCESS_ERROR);
    restore_handles(saved);
    (void)CloseHandle(writer);
    (void)CloseHandle(reader);
    TB_TEST_EXPECT(!output_terminal && !error_terminal);
    TB_TEST_EXPECT(!output_escapes && !error_escapes);
}

/* A console screen buffer, made for the test, is a terminal, and shows
 * escapes once they are turned on: on every Windows the project supports. */
TB_TEST(platform_process_win32, a_console_is_a_terminal_that_shows_escapes)
{
    bool allocated = false;
    HANDLE screen = NULL;

    saved_handles saved = save_handles();
    if (!open_console(&allocated, &screen))
    {
        restore_handles(saved);
        TB_TEST_SKIP("no console can be made here");
        return;
    }
    (void)SetStdHandle(STD_ERROR_HANDLE, screen);
    const bool terminal = tb_process_error_is_terminal();
    const bool escapes = tb_process_enable_escapes(TB_PROCESS_ERROR);
    DWORD mode = 0;
    (void)GetConsoleMode(screen, &mode);
    restore_handles(saved);
    (void)CloseHandle(screen);
    if (allocated)
    {
        (void)FreeConsole();
    }
    TB_TEST_EXPECT(terminal);
    TB_TEST_EXPECT(escapes);
    TB_TEST_EXPECT((mode & ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0);
}
