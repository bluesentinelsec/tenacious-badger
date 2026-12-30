/* Where the program starts: it reads the command line, and says what greeting.c makes of
 * it. Tests are built without this file, so it holds no rule of its own. */
#include "badger/cli.h"
#include "badger/fmt.h"
#include "badger/process.h"
#include "badger_project.h"
#include "greeting/greeting.h"

#include <stdlib.h>

/* The command line: what it takes, where each value goes, and what --help says. */
static const char *name = NULL;
static const tb_cli_option options[] = {
    {.name = "NAME", .text = &name, .required = true, .help = "Who to greet."},
};
static const tb_cli_command command = {.name = PROJECT_BINARY,
                                       .version = PROJECT_VERSION,
                                       .description = PROJECT_DESCRIPTION "\n\n",
                                       .options = options,
                                       .option_count = TB_CLI_COUNT_OF(options)};

int main(int argument_count, char **argument_values)
{
    tb_arguments arguments = TB_ARGUMENTS_INIT;
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    char greeting[GREETING_CAPACITY] = {0};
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
        greeting_write(name, greeting, sizeof(greeting));
        (void)tb_fmt_print("%s\n", greeting);
        status = tb_fmt_flush() ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    tb_process_release_arguments(&arguments);
    return status;
}
