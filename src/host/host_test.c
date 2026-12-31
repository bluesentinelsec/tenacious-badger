/* `badger test`: the tests of the project in the current directory run, as
 * `go test` and `cargo test` run theirs: every *_test.c under src/, built
 * first (badger/project_build.h), or every *_test.rb of a tool in Ruby
 * (badger/tool.h). Flags select tests, and report for a program. -C, badger's own option, tests a
 * project elsewhere. */
#include "host_commands.h"

#include "badger/cli.h"
#include "badger/command.h"
#include "badger/project_build.h"
#include "badger/tool.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

/* Bytes enough for the current directory's path. */
#define TB_TEST_PATH_CAPACITY 4096
/* The most times a test is repeated, and the most that run at once. */
#define TB_TEST_MOST 1000000

/* Whether the flags that choose tests go together; false, said. */
static bool tb_host_check_tests(const tb_command_call *call, const tb_project_test_options *tests)
{
    if (tests->failed && (tests->run != NULL || tests->skip != NULL))
    {
        tb_command_error(call, "--failed chooses the tests itself: give it without --run and "
                               "--skip");
        return false;
    }
    if (tests->exact && tests->run == NULL)
    {
        tb_command_error(call, "--exact says how --run's text is meant: give --run too");
        return false;
    }
    return true;
}

/* Whether nothing is asked that only a project in C has; false, said. */
static bool tb_host_check_ruby_tests(const tb_command_call *call,
                                     const tb_project_test_options *tests, int64_t repeat,
                                     int64_t jobs)
{
    if (tests->exact || tests->skip != NULL || tests->failed || tests->list || tests->fail_fast ||
        tests->junit != NULL || repeat != 1 || jobs != 0)
    {
        tb_command_error(call,
                         "a tool in Ruby has --run and --json alone: the other ways to choose "
                         "tests are not implemented for it");
        return false;
    }
    return true;
}

int tb_host_command_test(const tb_command_call *call)
{
    tb_project_test_options tests = TB_PROJECT_TEST_OPTIONS_INIT;
    int64_t repeat = 1;
    int64_t jobs = 0;
    bool json = false;
    bool debug = false;
    bool release = false;
    const char *engine = NULL;
    const tb_cli_option options[] = {
        {.long_name = "run",
         .name = "TEXT",
         .help = "Run only the tests whose names hold this text, as greeting, GreetingTest or "
                 "test_greets.",
         .text = &tests.run},
        {.long_name = "exact",
         .help = "Take --run's text for the whole name of a test.",
         .flag = &tests.exact},
        {.long_name = "skip",
         .name = "TEXT",
         .help = "Leave out the tests whose names hold this text.",
         .text = &tests.skip},
        {.long_name = "failed",
         .help = "Run only the tests that failed when they last ran.",
         .flag = &tests.failed},
        {.long_name = "list",
         .help = "Write the names of the tests that would run, and run none.",
         .flag = &tests.list},
        {.long_name = "fail-fast",
         .help = "Start no more tests once one has failed.",
         .flag = &tests.fail_fast},
        {.long_name = "repeat",
         .name = "COUNT",
         .help = "Run each test this many times, or until it fails, to find one that fails now "
                 "and then.",
         .integer = &repeat,
         .minimum = 1,
         .maximum = TB_TEST_MOST},
        {.long_name = "jobs",
         .name = "COUNT",
         .help = "Run this many tests at once. Default: as many as there are processors.",
         .integer = &jobs,
         .minimum = 0,
         .maximum = TB_TEST_MOST},
        {.long_name = "junit",
         .name = "PATH",
         .help = "Write a report here too, in JUnit's XML, which CI systems and editors read.",
         .text = &tests.junit},
        {.long_name = "json",
         .help = "Report as one JSON document, for a program to read; for a tool in Ruby.",
         .flag = &json},
        {.long_name = "debug",
         .help = "Build a project in C to debug, with symbols and not optimized. The default.",
         .flag = &debug},
        {.long_name = "release",
         .help = "Build a project in C optimized, as it ships, in place of one to debug.",
         .flag = &release},
        tb_host_engine_option(&engine),
    };
    const tb_cli_command command = {
        .name = call->name,
        .description =
            "Run the tests of the project in the current directory, as go test and cargo test do. "
            "In C and C++ they are every *_test.c and *_test.cpp under src/, built first. In Ruby "
            "they are every "
            "*_test.rb, each class under Badger::Test and each of its test_ methods, granted "
            "only the features the project declares. It exits 0 when every test passes, and 1 "
            "otherwise.\n\n"
            "A tool in Ruby has --run and --json alone; a project in C or C++ has all but "
            "--json.\n\n",
        .epilog = "Examples:\n\n"
                  "  badger test\n"
                  "  badger test --run Greeting\n"
                  "  badger test --list\n"
                  "  badger --verbose test --run greeting.greets_a_name --exact\n"
                  "  badger test --failed\n"
                  "  badger test --release\n"
                  "  badger -C tools/weather test --json\n\n",
        .options = options,
        .option_count = TB_CLI_COUNT_OF(options),
    };
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    char directory[TB_TEST_PATH_CAPACITY] = {0};

    if (tb_cli_parse(&command, call->count, call->arguments, &outcome) != TB_CLI_OK)
    {
        return tb_command_finish(call, &outcome);
    }
    if (!tb_host_check_one_build(call, debug, release) || !tb_host_check_tests(call, &tests))
    {
        return TB_CLI_EXIT_USAGE;
    }
    if (!tb_host_project_directory(call, directory, sizeof(directory)))
    {
        return TB_TOOL_EXIT_FAILURE;
    }
    tb_command_flush(call);
    if (tb_host_project_is_native(directory))
    {
        if (json)
        {
            tb_command_error(call, "--json is not implemented for a project in C: --junit PATH "
                                   "writes a report for a program");
            return TB_CLI_EXIT_USAGE;
        }
        const tb_project_build_options native = {.directory = directory,
                                                 .release = release,
                                                 .verbose = call->style->verbosity > 0,
                                                 .color = call->style->color,
                                                 .engine = engine};
        tests.repeat = (uint32_t)repeat;
        tests.jobs = (uint32_t)jobs;
        return tb_project_test(&native, &tests);
    }
    if (!tb_host_check_no_engine(call, engine) ||
        !tb_host_check_ruby_tests(call, &tests, repeat, jobs))
    {
        return TB_CLI_EXIT_USAGE;
    }
    tb_tool_test_options test = TB_TOOL_TEST_OPTIONS_INIT;
    test.directory = directory;
    test.run = tests.run;
    test.json = json;
    test.color = call->style->color;
    return tb_tool_test(&test);
}
