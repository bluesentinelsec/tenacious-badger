/* The Windows side of badger/process.h: a command line in UTF-16, split as
 * the system splits it, and converted to UTF-8, including what the ANSI
 * code page cannot hold; and the standard streams, a pipe, none and a
 * console, each set as the process's standard handle for the test. */
#include "badger/process.h"

#include "process_arguments.h"
#include "tb_test.h"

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

/* A pipe takes what is written byte for byte, gives what is fed to it the
 * same way, and its writer closing it is the end of the input. */
TB_TEST(platform_process_win32, a_pipe_is_written_and_read_byte_for_byte)
{
    static const char text[] = "caf\xC3\xA9\n";
    HANDLE reader = NULL;
    HANDLE writer = NULL;
    char bytes[64] = {0};
    DWORD got = 0;
    size_t length = 0;

    TB_TEST_REQUIRE(CreatePipe(&reader, &writer, NULL, 0));
    saved_handles saved = save_handles();
    (void)SetStdHandle(STD_OUTPUT_HANDLE, writer);
    bool written = tb_process_write(TB_PROCESS_OUTPUT, text, sizeof(text) - 1);
    restore_handles(saved);
    TB_TEST_EXPECT(written);
    TB_TEST_REQUIRE(ReadFile(reader, bytes, sizeof(bytes), &got, NULL));
    TB_TEST_REQUIRE_UINT(got, ==, sizeof(text) - 1);
    TB_TEST_EXPECT_BYTES(bytes, text, sizeof(text) - 1);

    TB_TEST_REQUIRE(WriteFile(writer, "two\nlines", 9, &got, NULL));
    (void)CloseHandle(writer);
    (void)SetStdHandle(STD_INPUT_HANDLE, reader);
    bool read = tb_process_read_input(bytes, sizeof(bytes), &length);
    size_t first = length;
    bool ended = tb_process_read_input(bytes + first, sizeof(bytes) - first, &length);
    restore_handles(saved);
    (void)CloseHandle(reader);
    TB_TEST_EXPECT(read && ended);
    TB_TEST_REQUIRE_UINT(first, ==, 9);
    TB_TEST_EXPECT_BYTES(bytes, "two\nlines", 9);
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
    HANDLE input = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE,
                               FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    bool opened = input != INVALID_HANDLE_VALUE;
    bool line = false;
    bool ended = false;
    if (opened)
    {
        (void)SetStdHandle(STD_INPUT_HANDLE, input);
        line = press(input, typed, TB_TEST_COUNT_OF(typed)) &&
               tb_process_read_input(bytes, sizeof(bytes), &length);
        first = length;
        ended = press(input, end, TB_TEST_COUNT_OF(end)) &&
                tb_process_read_input(bytes + first, sizeof(bytes) - first, &length);
        (void)CloseHandle(input);
    }
    (void)FreeConsole();
    restore_handles(saved);
    TB_TEST_REQUIRE(opened);
    TB_TEST_EXPECT(line && ended);
    TB_TEST_REQUIRE_UINT(first, ==, 4);
    TB_TEST_EXPECT_BYTES(bytes, "h\xC3\xA9\n", 4);
    TB_TEST_EXPECT_UINT(length, ==, 0);
}
