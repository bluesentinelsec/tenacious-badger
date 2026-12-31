/* `badger test`: the tests of the project in the current directory run, as
 * `go test` and `cargo test` run theirs: every *_test.c under src/, built
 * first (badger/project_build.h), or every *_test.rb of a tool in Ruby
 * (badger/tool.h). --run selects tests by name, and --json reports for a
 * program. -C, badger's own option, tests a project
 * elsewhere. */
#include "host_commands.h"

#include "badger/cli.h"
#include "badger/command.h"
#include "badger/project_build.h"
#include "badger/tool.h"

#include <stdbool.h>
#include <stdlib.h>

/* Bytes enough for the current directory's path. */
#define TB_TEST_PATH_CAPACITY 4096

int tb_host_command_test(const tb_command_call *call)
{
    const char *run = NULL;
    bool json = false;
    bool debug = false;
    bool release = false;
    const char *engine = NULL;
    const tb_cli_option options[] = {
        {.long_name = "run",
         .name = "TEXT",
         .help = "Run only the tests whose names hold this text, as greeting, GreetingTest or "
                 "test_greets.",
         .text = &run},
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
            "otherwise.\n\n",
        .epilog = "Examples:\n\n"
                  "  badger test\n"
                  "  badger test --run Greeting\n"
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
    if (!tb_host_check_one_build(call, debug, release))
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
            tb_command_error(call, "--json is not implemented for a project in C");
            return TB_CLI_EXIT_USAGE;
        }
        const tb_project_build_options native = {.directory = directory,
                                                 .release = release,
                                                 .verbose = call->style->verbosity > 0,
                                                 .color = call->style->color,
                                                 .engine = engine};
        return tb_project_test(&native, run);
    }
    if (!tb_host_check_no_engine(call, engine))
    {
        return TB_CLI_EXIT_USAGE;
    }
    tb_tool_test_options test = TB_TOOL_TEST_OPTIONS_INIT;
    test.directory = directory;
    test.run = run;
    test.json = json;
    test.color = call->style->color;
    return tb_tool_test(&test);
}
