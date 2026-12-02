/* `badger run`: the tool project in the current directory run with its
 * program's arguments, as `go run .` and `cargo run` run theirs; the front
 * end of badger/tool.h. The program's arguments are those after `--args`,
 * word for word, as gdb's `--args` gives them, and nowhere else; its exit
 * code is badger's, and its standard streams are badger's own. -C, badger's
 * own option, runs a project elsewhere. */
#include "host_commands.h"

#include "badger/cli.h"
#include "badger/command.h"
#include "badger/process.h"
#include "badger/tool.h"

#include <stdlib.h>

/* Bytes enough for the current directory's path. */
#define TB_RUN_PATH_CAPACITY 4096

int tb_host_command_run(const tb_command_call *call)
{
    const char *const *arguments = NULL;
    size_t argument_count = 0;
    const tb_cli_option options[] = {tb_command_args_option(&arguments, &argument_count)};
    const tb_cli_command command = {
        .name = call->name,
        .description =
            "Run the tool project in the current directory, as go run . and cargo run do: its "
            "manifest and layout checked, granted only the features it declares, its "
            "main.rb loaded and main(args) called with the words after --args. Its "
            "standard input, output and error are badger's, and its exit code is badger's.\n\n",
        .epilog = "Examples:\n\n"
                  "  badger run --args Seattle\n"
                  "  badger -C tools/weather run --args --verbose Seattle\n\n"
                  "The second runs a project elsewhere, and gives main both words.\n\n",
        .options = options,
        .option_count = TB_CLI_COUNT_OF(options),
    };
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    char directory[TB_RUN_PATH_CAPACITY] = {0};

    if (!tb_command_check_args(call))
    {
        return TB_CLI_EXIT_USAGE;
    }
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
    tb_tool_options run = TB_TOOL_OPTIONS_INIT;
    run.directory = directory;
    run.arguments = argument_count > 0 ? arguments : NULL;
    run.argument_count = argument_count;
    run.color = call->style->color;
    return tb_tool_run(&run);
}
