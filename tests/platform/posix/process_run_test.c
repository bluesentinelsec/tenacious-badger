/* What only Linux and macOS do when they run another program: a program
 * named without a directory is found on PATH, and a child ended by a signal
 * exits as a shell says, with 128 and the signal. */
#include "badger/process.h"
#include "badger/test.h"

/* SIGKILL's number, the same on Linux and macOS. */
#define TEST_SIGKILL 9

/* A shell's code for a child ended by SIGKILL. */
#define TEST_KILLED_CODE (128 + TEST_SIGKILL)

TB_TEST(platform_process_run_posix, a_program_named_alone_is_found_on_path)
{
    const char *const arguments[] = {"-c", "exit 7"};
    tb_process_command command = TB_PROCESS_COMMAND_INIT;
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;

    command.program = "sh";
    command.arguments = arguments;
    command.argument_count = 2;
    command.input = TB_PROCESS_PIPE_NULL;
    TB_TEST_REQUIRE_UINT(tb_process_run(&command, &outcome), ==, TB_PROCESS_EXITED);
    TB_TEST_EXPECT_INT(outcome.exit_code, ==, 7);
    tb_process_outcome_release(&outcome);
}

TB_TEST(platform_process_run_posix, a_child_ended_by_a_signal_exits_as_a_shell_says)
{
    const char *const arguments[] = {"-c", "kill -9 $$"};
    tb_process_command command = TB_PROCESS_COMMAND_INIT;
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;

    command.program = "sh";
    command.arguments = arguments;
    command.argument_count = 2;
    command.input = TB_PROCESS_PIPE_NULL;
    TB_TEST_REQUIRE_UINT(tb_process_run(&command, &outcome), ==, TB_PROCESS_EXITED);
    TB_TEST_EXPECT_INT(outcome.exit_code, ==, TEST_KILLED_CODE);
    tb_process_outcome_release(&outcome);
}

TB_TEST(platform_process_run_posix, a_child_inherits_no_descriptor_but_its_streams)
{
    /* Descriptor 3 and up are the parent's own: none reaches the child. */
    const char *const arguments[] = {"-c", "ls /dev/fd/ | wc -l"};
    tb_process_command command = TB_PROCESS_COMMAND_INIT;
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;
    int descriptors = 0;

    command.program = "sh";
    command.arguments = arguments;
    command.argument_count = 2;
    command.input = TB_PROCESS_PIPE_NULL;
    command.output = TB_PROCESS_PIPE_CAPTURE;
    TB_TEST_REQUIRE_UINT(tb_process_run(&command, &outcome), ==, TB_PROCESS_EXITED);
    TB_TEST_REQUIRE(outcome.output != NULL);
    for (size_t index = 0; index < outcome.output_length; index++)
    {
        const char digit = outcome.output[index];
        if (digit >= '0' && digit <= '9')
        {
            descriptors = descriptors * 10 + (digit - '0');
        }
    }
    /* 0, 1 and 2, and the one ls opens to read the directory; a pipe of the
     * shell's own may add one more. */
    TB_TEST_EXPECT_INT(descriptors, <=, 5);
    tb_process_outcome_release(&outcome);
}
