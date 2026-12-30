// Where the program starts: it reads the command line, and says what greeting.cpp makes of
// it. Tests are built without this file, so it holds no rule of its own.
#include "badger/cli.h"
#include "badger/fmt.h"
#include "badger/process.h"
#include "badger_project.h"
#include "greeting/greeting.h"

#include <cstdlib>

int main(int argument_count, char **argument_values)
{
    // The command line: what it takes, where each value goes, and what --help says.
    const char *name = nullptr;
    const tb_cli_option options[] = {
        {.name = "NAME", .help = "Who to greet.", .required = true, .text = &name},
    };
    const tb_cli_command command = {.name = PROJECT_BINARY,
                                    .description = PROJECT_DESCRIPTION "\n\n",
                                    .version = PROJECT_VERSION,
                                    .options = options,
                                    .option_count = TB_CLI_COUNT_OF(options)};
    tb_arguments arguments = TB_ARGUMENTS_INIT;
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    int status = EXIT_FAILURE;

    if (!tb_process_get_arguments(argument_count, argument_values, &arguments))
    {
        return EXIT_FAILURE;
    }
    if (tb_cli_parse(&command, arguments.count, arguments.values, &outcome) != TB_CLI_OK)
    {
        status = tb_cli_finish(&outcome);
    }
    else
    {
        (void)tb_fmt_print("%s\n", greeting(name).c_str());
        status = tb_fmt_flush() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    tb_process_release_arguments(&arguments);
    return status;
}
