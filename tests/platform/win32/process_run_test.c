/* What only Windows does when it runs another program: the command line it
 * builds splits back, through CommandLineToArgvW, into exactly the program
 * and arguments it was made from, whatever they hold; and a program named
 * without a directory or an extension is found on PATH with ".exe". */
#include "process_run.h"

#include "badger/process.h"
#include "badger/test.h"

#include <shellapi.h>
#include <stdlib.h>
#include <wchar.h>

TB_TEST(platform_process_run_win32, a_command_line_splits_back_into_its_arguments)
{
    static const WCHAR *const arguments[] = {L"plain",
                                             L"two words",
                                             L"",
                                             L"say \"hi\"",
                                             L"back\\slash",
                                             L"ends with\\",
                                             L"trailing\\\\",
                                             L"\\\"q\\\"",
                                             L"tab\there",
                                             L"line\nbreak",
                                             L"\\\\server\\share\\",
                                             L"caf\u00e9 \u65e5\u672c",
                                             L"\"",
                                             L"\\",
                                             L"a\\\\\"b"};
    const size_t count = sizeof(arguments) / sizeof(arguments[0]);
    const WCHAR *const program = L"C:\\Program Files\\Tool\\tool.exe";
    WCHAR *const line = tb_win32_command_line(program, arguments, count);
    int split_count = 0;
    WCHAR **split = NULL;

    TB_TEST_REQUIRE(line != NULL);
    split = CommandLineToArgvW(line, &split_count);
    TB_TEST_REQUIRE(split != NULL);
    TB_TEST_REQUIRE_INT(split_count, ==, (int)count + 1);
    TB_TEST_EXPECT(wcscmp(split[0], program) == 0);
    for (size_t index = 0; index < count; index++)
    {
        TB_TEST_CONTEXT("argument %zu", index);
        TB_TEST_EXPECT(wcscmp(split[index + 1], arguments[index]) == 0);
    }
    (void)LocalFree(split);
    free(line);
}

/* Longer than the 32767 characters a command line may hold. */
#define TEST_LONG_ARGUMENT 40000u

TB_TEST(platform_process_run_win32, a_command_line_too_long_for_windows_is_refused)
{
    static WCHAR long_argument[TEST_LONG_ARGUMENT];
    const WCHAR *arguments[1] = {NULL};

    for (size_t index = 0; index + 1u < TEST_LONG_ARGUMENT; index++)
    {
        long_argument[index] = L'x';
    }
    long_argument[TEST_LONG_ARGUMENT - 1u] = L'\0';
    arguments[0] = long_argument;
    TB_TEST_EXPECT(tb_win32_command_line(L"tool.exe", arguments, 1) == NULL);
}

TB_TEST(platform_process_run_win32, a_program_named_alone_is_found_on_path_with_exe)
{
    /* cmd.exe is in System32, which every PATH holds. */
    const char *const arguments[] = {"/d", "/c", "exit 7"};
    tb_process_command command = TB_PROCESS_COMMAND_INIT;
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;

    command.program = "cmd";
    command.arguments = arguments;
    command.argument_count = 3;
    command.input = TB_PROCESS_PIPE_NULL;
    command.output = TB_PROCESS_PIPE_CAPTURE;
    TB_TEST_REQUIRE_UINT(tb_process_run(&command, &outcome), ==, TB_PROCESS_EXITED);
    TB_TEST_EXPECT_INT(outcome.exit_code, ==, 7);
    tb_process_outcome_release(&outcome);
}
