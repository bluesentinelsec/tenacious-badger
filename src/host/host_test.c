/* `badger test`: the tests of the tool project in the current directory
 * run, as `go test` and `cargo test` run theirs; the front end of
 * badger/tool.h's tb_tool_test(). Every *_test.rb of the project, granted
 * only the features it declares; --run selects tests by name, and --json
 * reports for a program. -C, badger's own option, tests a project
 * elsewhere. */
#include "host_commands.h"

#include "badger/cli.h"
#include "badger/command.h"
#include "badger/process.h"
#include "badger/tool.h"

#include <stdbool.h>
#include <stdlib.h>

/* Bytes enough for the current directory's path. */
#define TB_TEST_PATH_CAPACITY 4096

int tb_host_command_test(const tb_command_call *call)
{
    const char *run = NULL;
    bool json = false;
    const tb_cli_option options[] = {
        {.long_name = "run",
         .name = "TEXT",
         .text = &run,
         .help = "Run only the tests whose names hold this text, as GreetingTest or "
                 "test_greets."},
        {.long_name = "json",
         .flag = &json,
         .help = "Report as one JSON document, for a program to read."},
    };
    const tb_cli_command command = {
        .name = call->name,
        .description =
            "Run the tests of the tool project in the current directory, as go test and cargo "
            "test do: every *_test.rb in it, beside the code it tests, each class under "
            "Badger::Test and each of its test_ methods. They run headless, granted only the "
            "features the project declares. It exits 0 when every test passes, and 1 "
            "otherwise.\n\n",
        .epilog = "Examples:\n\n"
                  "  badger test\n"
                  "  badger test --run Greeting\n"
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
    const size_t length = tb_process_current_directory(directory, sizeof(directory));
    if (length == 0 || length >= sizeof(directory))
    {
        tb_command_error(call, "the current directory could not be read");
        return TB_TOOL_EXIT_FAILURE;
    }
    tb_command_flush(call);
    tb_tool_test_options test = TB_TOOL_TEST_OPTIONS_INIT;
    test.directory = directory;
    test.run = run;
    test.json = json;
    test.color = call->style->color;
    return tb_tool_test(&test);
}
