/* `badger run`: the tool project in the current directory run with its
 * program's arguments, as `go run .` and `cargo run --` run theirs; the
 * front end of badger/tool.h. Everything after `--` is the program's, as in
 * gdb's run; its exit code is badger's, and its standard streams are
 * badger's own. -C, badger's own option, runs a project elsewhere. */
#include "host_commands.h"

#include "badger/cli.h"
#include "badger/command.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/process.h"
#include "badger/str.h"
#include "badger/tool.h"

#include <stdlib.h>

/* Bytes enough for the current directory's path. */
#define TB_RUN_PATH_CAPACITY 4096

/* The program's arguments that may come before `--`, as `go run . a b`. */
#define TB_RUN_MOST_LEADING_ARGUMENTS 64

/* Where the program's own arguments begin: after the first `--`, or the
 * count when there is none. */
static size_t tb_run_separator(const tb_command_call *call)
{
    for (size_t index = 1; index < call->count; index++)
    {
        if (tb_str_equal(call->arguments[index], "--"))
        {
            return index;
        }
    }
    return call->count;
}

int tb_host_command_run(const tb_command_call *call)
{
    const char *leading[TB_RUN_MOST_LEADING_ARGUMENTS] = {NULL};
    size_t leading_count = 0;
    const tb_cli_option options[] = {
        {.name = "ARGUMENTS",
         .texts = leading,
         .capacity = TB_RUN_MOST_LEADING_ARGUMENTS,
         .count = &leading_count,
         .help = "The program's arguments, its main(args). Those that begin with - come after "
                 "--, which ends badger's own."},
    };
    const tb_cli_command command = {
        .name = call->name,
        .description =
            "Run the tool project in the current directory, as go run . and cargo run do: its "
            "manifest and layout checked, granted only the features it declares, its "
            "src/main.rb loaded and main(args) called with the arguments. Everything after -- "
            "is the program's. Its standard input, output and error are badger's, and its exit "
            "code is badger's.\n\n",
        .epilog = "For example: badger run -- Seattle; and badger -C tools/weather run -- "
                  "--verbose Seattle, which runs a project elsewhere.\n\n",
        .options = options,
        .option_count = TB_CLI_COUNT_OF(options),
    };
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    char directory[TB_RUN_PATH_CAPACITY] = {0};
    const size_t separator = tb_run_separator(call);

    /* badger's own options and arguments are those before `--`. */
    if (tb_cli_parse(&command, separator, call->arguments, &outcome) != TB_CLI_OK)
    {
        return tb_command_finish(call, &outcome);
    }
    const size_t length = tb_process_current_directory(directory, sizeof(directory));
    if (length == 0 || length >= sizeof(directory))
    {
        tb_command_error(call, "the current directory could not be read");
        return TB_TOOL_EXIT_FAILURE;
    }
    const size_t trailing = separator < call->count ? call->count - separator - 1u : 0u;
    const size_t total = leading_count + trailing;
    const char **const arguments = tb_calloc(total > 0 ? total : 1u, sizeof(*arguments));
    for (size_t index = 0; index < leading_count; index++)
    {
        arguments[index] = leading[index];
    }
    for (size_t index = 0; index < trailing; index++)
    {
        arguments[leading_count + index] = call->arguments[separator + 1u + index];
    }
    tb_command_flush(call);
    tb_tool_options run = TB_TOOL_OPTIONS_INIT;
    run.directory = directory;
    run.arguments = total > 0 ? arguments : NULL;
    run.argument_count = total;
    const int status = tb_tool_run(&run);
    tb_free(arguments);
    return status;
}
