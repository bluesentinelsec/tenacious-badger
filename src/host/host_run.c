/* `badger run`: the project in the current directory run with its program's
 * arguments, as `go run .` and `cargo run` run theirs, and in C built first;
 * the front end of badger/project_build.h and, for Ruby, badger/tool.h. The program's arguments are
 * those after `--args`, word for word, as gdb's `--args` gives them, and nowhere else; its exit
 * code is badger's, and its standard streams are badger's own. -C, badger's
 * own option, runs a project elsewhere. */
#include "host_commands.h"

#include "badger/cli.h"
#include "badger/command.h"
#include "badger/project_build.h"
#include "badger/tool.h"

#include <stdlib.h>

/* Bytes enough for the current directory's path. */
#define TB_RUN_PATH_CAPACITY 4096

int tb_host_command_run(const tb_command_call *call)
{
    const char *const *arguments = NULL;
    size_t argument_count = 0;
    bool debug = false;
    bool release = false;
    const char *engine = NULL;
    const tb_cli_option options[] = {
        {.long_name = "debug",
         .help = "Build a project in C to debug, with symbols and not optimized. The default.",
         .flag = &debug},
        {.long_name = "release",
         .help = "Build a project in C optimized, as it ships, in place of one to debug.",
         .flag = &release},
        tb_host_engine_option(&engine),
        tb_command_args_option(&arguments, &argument_count),
    };
    const tb_cli_command command = {
        .name = call->name,
        .description =
            "Run the project in the current directory, as go run . and cargo run do, its program "
            "given the words after --args. A project in C is built first, so that what runs is "
            "never older than its source. A tool in Ruby runs from its source, granted only the "
            "features it declares. The program's standard input, output and error are badger's, "
            "and its exit code is badger's.\n\n",
        .epilog = "Examples:\n\n"
                  "  badger run\n"
                  "  badger run --args Seattle\n"
                  "  badger run --release\n"
                  "  badger -C tools/weather run --args --verbose Seattle\n\n"
                  "The last runs a project elsewhere, and gives its program both words.\n\n",
        .options = options,
        .option_count = TB_CLI_COUNT_OF(options),
    };
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    char directory[TB_RUN_PATH_CAPACITY] = {0};

    if (!tb_command_check_args(call, &command))
    {
        return TB_CLI_EXIT_USAGE;
    }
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
        const tb_project_build_options native = {.directory = directory,
                                                 .release = release,
                                                 .verbose = call->style->verbosity > 0,
                                                 .color = call->style->color,
                                                 .engine = engine};
        return tb_project_run(&native, argument_count > 0 ? arguments : NULL, argument_count);
    }
    if (!tb_host_check_no_engine(call, engine))
    {
        return TB_CLI_EXIT_USAGE;
    }
    tb_tool_options run = TB_TOOL_OPTIONS_INIT;
    run.directory = directory;
    run.arguments = argument_count > 0 ? arguments : NULL;
    run.argument_count = argument_count;
    run.color = call->style->color;
    return tb_tool_run(&run);
}
