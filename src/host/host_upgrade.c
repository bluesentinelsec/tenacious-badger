/* `badger upgrade`: the project in the current directory moved to a newer badger library,
 * as `go get -u` moves a dependency (badger/project_build.h). The badger that is run is
 * no part of it: a release of that is downloaded. */
#include "host_commands.h"

#include "badger/build.h"
#include "badger/cli.h"
#include "badger/command.h"
#include "badger/project_build.h"

#include <stddef.h>

/* Bytes enough for the current directory's path. */
#define TB_UPGRADE_PATH_CAPACITY 4096

int tb_host_command_upgrade(const tb_command_call *call)
{
    const char *engine = NULL;
    const tb_cli_option options[] = {
        {.long_name = "engine",
         .name = "ENGINE",
         .help = "Move to this one, newer or older: latest, a release such as 0.14.0, a commit, "
                 "or a directory that begins with ./ or ../. Default: the newest release.",
         .text = &engine},
    };
    const tb_cli_command command = {
        .name = call->name,
        .description =
            "Move the project in the current directory to the newest badger library, which its "
            "next build fetches and compiles. Until then a project is built with what it has, "
            "whatever is released. \"engine\" in project.json says which that is, and is changed "
            "where it names a release. The badger command itself stays as it is, and so does a "
            "tool in Ruby, which it runs.\n\n",
        .epilog = "Examples:\n\n"
                  "  badger upgrade\n"
                  "  badger upgrade --engine 0.14.0\n\n"
                  "To try another for one build, give --engine to badger build.\n\n",
        .options = options,
        .option_count = TB_CLI_COUNT_OF(options),
    };
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    char directory[TB_UPGRADE_PATH_CAPACITY] = {0};

    if (tb_cli_parse(&command, call->count, call->arguments, &outcome) != TB_CLI_OK)
    {
        return tb_command_finish(call, &outcome);
    }
    if (!tb_host_project_directory(call, directory, sizeof(directory)))
    {
        return TB_BUILD_EXIT_FAILURE;
    }
    if (tb_host_project_is_ruby(directory))
    {
        tb_command_error(call, "a tool in Ruby is run and shipped by the badger you have: "
                               "download a newer badger to upgrade it");
        return TB_BUILD_EXIT_FAILURE;
    }
    tb_command_flush(call);
    const tb_project_build_options upgrade = {.directory = directory,
                                              .verbose = call->style->verbosity > 0,
                                              .color = call->style->color,
                                              .engine = engine};
    return tb_project_upgrade(&upgrade);
}
