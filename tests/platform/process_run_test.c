/* Other programs run and waited for, on every platform: their arguments
 * arrive exactly as given, their exit codes and output come back, a missing
 * program and one that runs too long are told apart, and the directory,
 * environment and input they are given are theirs. The program run is
 * tb_process_child (process_child.c), built beside the tests. Also the
 * process's working directory. */
#include "badger/process.h"

#include "badger/test.h"

/* Long enough that a child that only starts and exits never reaches it. */
#define TEST_TIMEOUT_GENEROUS 60000u

/* Short enough that a test of the time limit is quick. */
#define TEST_TIMEOUT_SHORT 300u

/* More than any pipe's buffer, so that a reader that took one stream at a
 * time would leave the child blocked on the other. */
#define TEST_FLOOD_BYTES 1000000
#define TEST_FLOOD_TEXT "1000000"

/* Bytes enough for any output a test here compares whole. */
#define TEST_TEXT_CAPACITY 1024u

static size_t text_length(const char *text)
{
    size_t length = 0;
    while (text[length] != '\0')
    {
        length++;
    }
    return length;
}

/* `text` without the carriage returns the C runtime of Windows writes before
 * each line feed, into `into`, which holds TEST_TEXT_CAPACITY bytes. */
static void without_returns(const char *text, size_t length, char *into)
{
    size_t kept = 0;
    for (size_t index = 0; index < length && kept + 1u < TEST_TEXT_CAPACITY; index++)
    {
        if (text[index] != '\r')
        {
            into[kept] = text[index];
            kept++;
        }
    }
    into[kept] = '\0';
}

static tb_process_status run_child(const char *const *arguments, size_t count,
                                   tb_process_outcome *outcome)
{
    tb_process_command command = TB_PROCESS_COMMAND_INIT;

    command.program = TB_PROCESS_CHILD_PATH;
    command.arguments = arguments;
    command.argument_count = count;
    command.input = TB_PROCESS_PIPE_NULL;
    command.output = TB_PROCESS_PIPE_CAPTURE;
    command.error = TB_PROCESS_PIPE_CAPTURE;
    command.timeout_milliseconds = TEST_TIMEOUT_GENEROUS;
    return tb_process_run(&command, outcome);
}

TB_TEST(platform_process_run, arguments_arrive_exactly_as_given)
{
    /* Spaces, quotes and backslashes in every position, and an empty
     * argument: each must come back whole, with nothing split or eaten. */
    const char *const arguments[] = {
        "echo",        "plain",        "two words",      "",          "say \"hi\"", "back\\slash",
        "ends with\\", "trailing\\\\", "\\\"quoted\\\"", "tab\there", "-",          "--flag=value"};
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;
    const char *const expected = "[plain]\n"
                                 "[two words]\n"
                                 "[]\n"
                                 "[say \"hi\"]\n"
                                 "[back\\slash]\n"
                                 "[ends with\\]\n"
                                 "[trailing\\\\]\n"
                                 "[\\\"quoted\\\"]\n"
                                 "[tab\there]\n"
                                 "[-]\n"
                                 "[--flag=value]\n";

    TB_TEST_REQUIRE_UINT(run_child(arguments, sizeof(arguments) / sizeof(arguments[0]), &outcome),
                         ==, TB_PROCESS_EXITED);
    TB_TEST_EXPECT_INT(outcome.exit_code, ==, 0);
    TB_TEST_REQUIRE(outcome.output != NULL);
    char normalized[TEST_TEXT_CAPACITY] = {0};
    without_returns(outcome.output, outcome.output_length, normalized);
    TB_TEST_EXPECT_STRING(normalized, ==, expected);
    tb_process_outcome_release(&outcome);
    TB_TEST_EXPECT(outcome.output == NULL);
}

TB_TEST(platform_process_run, the_exit_code_comes_back)
{
    const char *const codes[] = {"0", "1", "3", "42", "255"};
    const int expected[] = {0, 1, 3, 42, 255};

    for (size_t index = 0; index < sizeof(codes) / sizeof(codes[0]); index++)
    {
        const char *const arguments[] = {"exit", codes[index]};
        tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;
        TB_TEST_CONTEXT("exit %s", codes[index]);
        TB_TEST_REQUIRE_UINT(run_child(arguments, 2, &outcome), ==, TB_PROCESS_EXITED);
        TB_TEST_EXPECT_INT(outcome.exit_code, ==, expected[index]);
        TB_TEST_EXPECT_UINT(outcome.status, ==, TB_PROCESS_EXITED);
        tb_process_outcome_release(&outcome);
    }
}

TB_TEST(platform_process_run, output_and_error_are_captured_apart)
{
    const char *const arguments[] = {"streams"};
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;

    TB_TEST_REQUIRE_UINT(run_child(arguments, 1, &outcome), ==, TB_PROCESS_EXITED);
    TB_TEST_EXPECT_STRING(outcome.output, ==, "out");
    TB_TEST_EXPECT_UINT(outcome.output_length, ==, 3);
    TB_TEST_EXPECT_STRING(outcome.error, ==, "err");
    TB_TEST_EXPECT_UINT(outcome.error_length, ==, 3);
    tb_process_outcome_release(&outcome);
}

TB_TEST(platform_process_run, a_child_that_writes_much_to_both_streams_never_blocks)
{
    const char *const arguments[] = {"flood", TEST_FLOOD_TEXT};
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;
    size_t others = 0;

    TB_TEST_REQUIRE_UINT(run_child(arguments, 2, &outcome), ==, TB_PROCESS_EXITED);
    TB_TEST_EXPECT_UINT(outcome.output_length, ==, TEST_FLOOD_BYTES);
    TB_TEST_EXPECT_UINT(outcome.error_length, ==, TEST_FLOOD_BYTES);
    for (size_t index = 0; index < outcome.output_length; index++)
    {
        others += outcome.output[index] != 'o' ? 1u : 0u;
    }
    TB_TEST_EXPECT_UINT(others, ==, 0);
    tb_process_outcome_release(&outcome);
}

TB_TEST(platform_process_run, streams_not_captured_give_nothing_back)
{
    tb_process_command command = TB_PROCESS_COMMAND_INIT;
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;
    const char *const arguments[] = {"streams"};

    command.program = TB_PROCESS_CHILD_PATH;
    command.arguments = arguments;
    command.argument_count = 1;
    command.input = TB_PROCESS_PIPE_NULL;
    command.output = TB_PROCESS_PIPE_NULL;
    command.error = TB_PROCESS_PIPE_NULL;
    TB_TEST_REQUIRE_UINT(tb_process_run(&command, &outcome), ==, TB_PROCESS_EXITED);
    TB_TEST_EXPECT(outcome.output == NULL);
    TB_TEST_EXPECT(outcome.error == NULL);
    tb_process_outcome_release(&outcome);
}

TB_TEST(platform_process_run, a_program_that_is_not_there_is_not_found)
{
    tb_process_command command = TB_PROCESS_COMMAND_INIT;
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;

    /* By name, looked for in PATH. */
    command.program = "tb-no-such-program-anywhere";
    TB_TEST_EXPECT_UINT(tb_process_run(&command, &outcome), ==, TB_PROCESS_NOT_FOUND);
    TB_TEST_EXPECT_UINT(outcome.status, ==, TB_PROCESS_NOT_FOUND);
    tb_process_outcome_release(&outcome);

    /* By a path, used as it is. */
    command.program = TB_PROCESS_CHILD_PATH ".missing";
    TB_TEST_EXPECT_UINT(tb_process_run(&command, &outcome), ==, TB_PROCESS_NOT_FOUND);
    tb_process_outcome_release(&outcome);
}

TB_TEST(platform_process_run, a_child_past_its_time_is_ended)
{
    tb_process_command command = TB_PROCESS_COMMAND_INIT;
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;
    const char *const arguments[] = {"spin"};

    command.program = TB_PROCESS_CHILD_PATH;
    command.arguments = arguments;
    command.argument_count = 1;
    command.input = TB_PROCESS_PIPE_NULL;
    command.output = TB_PROCESS_PIPE_CAPTURE;
    command.error = TB_PROCESS_PIPE_NULL;
    command.timeout_milliseconds = TEST_TIMEOUT_SHORT;
    TB_TEST_EXPECT_UINT(tb_process_run(&command, &outcome), ==, TB_PROCESS_TIMED_OUT);
    TB_TEST_EXPECT_UINT(outcome.status, ==, TB_PROCESS_TIMED_OUT);
    tb_process_outcome_release(&outcome);

    /* The same with nothing captured, which waits another way. */
    command.output = TB_PROCESS_PIPE_NULL;
    TB_TEST_EXPECT_UINT(tb_process_run(&command, &outcome), ==, TB_PROCESS_TIMED_OUT);
    tb_process_outcome_release(&outcome);
}

TB_TEST(platform_process_run, a_child_starts_in_the_directory_given)
{
    /* The child reads a file by a path relative to where it starts: the
     * directory of its own program, where the build puts this file. */
    const char *const arguments[] = {"read", "process_child_fixture.txt"};
    tb_process_command command = TB_PROCESS_COMMAND_INIT;
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;
    char text[TEST_TEXT_CAPACITY] = {0};

    command.program = TB_PROCESS_CHILD_PATH;
    command.arguments = arguments;
    command.argument_count = 2;
    command.directory = TB_PROCESS_CHILD_DIRECTORY;
    command.output = TB_PROCESS_PIPE_CAPTURE;
    command.input = TB_PROCESS_PIPE_NULL;
    TB_TEST_REQUIRE_UINT(tb_process_run(&command, &outcome), ==, TB_PROCESS_EXITED);
    TB_TEST_EXPECT_INT(outcome.exit_code, ==, 0);
    TB_TEST_REQUIRE(outcome.output != NULL);
    without_returns(outcome.output, outcome.output_length, text);
    TB_TEST_EXPECT_STRING(text, ==,
                          "This is the fixture of process_run_test: a file a child reads by a "
                          "relative path.\n");
    tb_process_outcome_release(&outcome);
}

TB_TEST(platform_process_run, a_child_given_an_environment_has_only_that)
{
    const char *const environment[] = {"TB_PROCESS_TEST_VALUE=given value"};
    const char *const asked[] = {"env", "TB_PROCESS_TEST_VALUE"};
    const char *const absent[] = {"env", "PATH"};
    tb_process_command command = TB_PROCESS_COMMAND_INIT;
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;

    command.program = TB_PROCESS_CHILD_PATH;
    command.arguments = asked;
    command.argument_count = 2;
    command.environment = environment;
    command.environment_count = 1;
    command.output = TB_PROCESS_PIPE_CAPTURE;
    command.input = TB_PROCESS_PIPE_NULL;
    TB_TEST_REQUIRE_UINT(tb_process_run(&command, &outcome), ==, TB_PROCESS_EXITED);
    TB_TEST_EXPECT_STRING(outcome.output, ==, "given value");
    tb_process_outcome_release(&outcome);

    command.arguments = absent;
    TB_TEST_REQUIRE_UINT(tb_process_run(&command, &outcome), ==, TB_PROCESS_EXITED);
    TB_TEST_EXPECT_STRING(outcome.output, ==, "(unset)");
    tb_process_outcome_release(&outcome);
}

TB_TEST(platform_process_run, input_joined_to_nothing_reads_as_ended)
{
    const char *const arguments[] = {"input"};
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;

    TB_TEST_REQUIRE_UINT(run_child(arguments, 1, &outcome), ==, TB_PROCESS_EXITED);
    TB_TEST_EXPECT_STRING(outcome.output, ==, "read 0");
    tb_process_outcome_release(&outcome);
}

TB_TEST(platform_process_run, statuses_have_names)
{
    TB_TEST_EXPECT_STRING(tb_process_status_name(TB_PROCESS_EXITED), ==,
                          "the program ran and exited");
    TB_TEST_EXPECT_STRING(tb_process_status_name(TB_PROCESS_NOT_FOUND), ==,
                          "the program was not found");
    TB_TEST_EXPECT_STRING(tb_process_status_name(TB_PROCESS_START_FAILED), ==,
                          "the program could not be started");
    TB_TEST_EXPECT_STRING(tb_process_status_name(TB_PROCESS_TIMED_OUT), ==,
                          "the program ran past its time and was ended");
    TB_TEST_EXPECT_STRING(tb_process_status_name(TB_PROCESS_WAIT_FAILED), ==,
                          "waiting for the program failed");
    TB_TEST_EXPECT_STRING(tb_process_status_name((tb_process_status)99), ==, "unknown status");
}

/* -------------------------------------------------------------------------
 * The working directory.
 * ------------------------------------------------------------------------- */

TB_TEST(platform_process_run, the_working_directory_is_measured_read_and_changed)
{
    char first[4096] = {0};
    char moved[4096] = {0};
    char back[4096] = {0};
    const size_t needed = tb_process_current_directory(NULL, 0);

    TB_TEST_REQUIRE_UINT(needed, >, 0);
    TB_TEST_REQUIRE_UINT(needed, <, sizeof(first));
    /* Too small a buffer is not written, and says how much is needed. */
    TB_TEST_EXPECT_UINT(tb_process_current_directory(first, needed), ==, needed);
    TB_TEST_EXPECT_INT((int)first[0], ==, 0);
    TB_TEST_REQUIRE_UINT(tb_process_current_directory(first, sizeof(first)), ==, needed);
    TB_TEST_EXPECT_UINT(text_length(first), ==, needed);

    TB_TEST_REQUIRE(tb_process_set_current_directory(TB_PROCESS_CHILD_DIRECTORY));
    TB_TEST_REQUIRE_UINT(tb_process_current_directory(moved, sizeof(moved)), >, 0);
    TB_TEST_REQUIRE(tb_process_set_current_directory(first));
    TB_TEST_REQUIRE_UINT(tb_process_current_directory(back, sizeof(back)), ==, needed);
    TB_TEST_EXPECT_STRING(back, ==, first);

    TB_TEST_EXPECT(!tb_process_set_current_directory("tb-no-such-directory-anywhere"));
    TB_TEST_REQUIRE_UINT(tb_process_current_directory(back, sizeof(back)), ==, needed);
    TB_TEST_EXPECT_STRING(back, ==, first);
}

TB_TEST(platform_process_run, whether_input_is_a_terminal_can_be_asked)
{
    /* Under a test runner standard input may or may not be a terminal; the
     * question has an answer either way. */
    (void)tb_process_input_is_terminal();
    (void)tb_process_output_is_terminal();
    (void)tb_process_error_is_terminal();
}

/* A stream given the null device is discarded, and one with a reader is not;
 * each is asked on its own. */
TB_TEST(platform_process_run, a_stream_nothing_can_read_is_discarded)
{
    static const struct
    {
        tb_process_pipe output;
        tb_process_pipe error;
        int code;
    } cases[] = {{TB_PROCESS_PIPE_CAPTURE, TB_PROCESS_PIPE_CAPTURE, 0},
                 {TB_PROCESS_PIPE_NULL, TB_PROCESS_PIPE_CAPTURE, 1},
                 {TB_PROCESS_PIPE_CAPTURE, TB_PROCESS_PIPE_NULL, 2},
                 {TB_PROCESS_PIPE_NULL, TB_PROCESS_PIPE_NULL, 3}};
    const char *const arguments[] = {"discarded"};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(cases); index++)
    {
        tb_process_command command = TB_PROCESS_COMMAND_INIT;
        tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;
        command.program = TB_PROCESS_CHILD_PATH;
        command.arguments = arguments;
        command.argument_count = 1;
        command.input = TB_PROCESS_PIPE_NULL;
        command.output = cases[index].output;
        command.error = cases[index].error;
        command.timeout_milliseconds = TEST_TIMEOUT_GENEROUS;
        TB_TEST_CONTEXT("case %zu", index);
        TB_TEST_REQUIRE_UINT(tb_process_run(&command, &outcome), ==, TB_PROCESS_EXITED);
        TB_TEST_EXPECT_INT(outcome.exit_code, ==, cases[index].code);
        tb_process_outcome_release(&outcome);
    }
    tb_test_context_clear();
}

/* A stream shows escape sequences only where it is a terminal: whatever the
 * test runner gives, the two answers agree. */
TB_TEST(platform_process_run, only_a_terminal_shows_escapes)
{
    if (!tb_process_output_is_terminal())
    {
        TB_TEST_EXPECT(!tb_process_enable_escapes(TB_PROCESS_OUTPUT));
    }
    if (!tb_process_error_is_terminal())
    {
        TB_TEST_EXPECT(!tb_process_enable_escapes(TB_PROCESS_ERROR));
    }
}
