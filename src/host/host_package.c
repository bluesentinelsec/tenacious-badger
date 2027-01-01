/* `badger package`, and `badger dist`, its other name: the project in the current
 * directory made into what people download. One in C is packaged by
 * badger/project_build.h, and the path of its archive said. A tool in Ruby is shipped
 * as `badger build` ships it, with the same options. */
#include "host_commands.h"

#include "badger/build.h"
#include "badger/cli.h"
#include "badger/command.h"
#include "badger/project_build.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stddef.h>

/* Bytes enough for the current directory's path. */
#define TB_PACKAGE_PATH_CAPACITY 4096

int tb_host_command_package(const tb_command_call *call)
{
    bool no_check = false;
    bool debug = false;
    bool release = false;
    const char *engine = NULL;
    tb_host_files_given given = {0};
    const tb_cli_option options[] = {
        {.long_name = "no-check",
         .help = "Do not unpack the archive and run its program with --version: for a program "
                 "that does not answer it.",
         .flag = &no_check},
        {.long_name = "debug",
         .help = "Package the debug build with its symbols, for a tester or to debug on another "
                 "machine; its archive's name ends in -debug.",
         .flag = &debug},
        {.long_name = "release",
         .help = "Package the release build, which has no symbols. The default.",
         .flag = &release},
        tb_host_files_option(&given, TB_HOST_FILES_DATA),
        tb_host_files_option(&given, TB_HOST_FILES_OBFUSCATE),
        tb_host_files_option(&given, TB_HOST_FILES_KEY_FILE),
        tb_host_files_option(&given, TB_HOST_FILES_PASSWORD),
        tb_host_files_option(&given, TB_HOST_FILES_PASSWORD_FILE),
        tb_host_files_option(&given, TB_HOST_FILES_RANDOM_KEY),
        tb_host_engine_option(&engine),
    };
    const tb_cli_command command = {
        .name = call->name,
        .description =
            "Package the project in the current directory for people to download: its program, "
            "built for release, signed, with its icon, licenses and a README, or its library with "
            "its headers, in one archive for the system badger runs on. The program has its files "
            "inside it, or beside it, as the manifest's \"build\" or these options say. The "
            "archive is unpacked and "
            "its program run, or its library loaded, and the archive's path is written. Results go "
            "in out/dist. A tool in Ruby takes the options "
            "of badger build instead.\n\n",
        .epilog = "Examples:\n\n"
                  "  badger package\n"
                  "  badger package --debug\n"
                  "  badger package --data archive --password-file password.txt\n"
                  "  badger -C games/star-road package\n\n",
        .options = options,
        .option_count = TB_CLI_COUNT_OF(options),
    };
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    char directory[TB_PACKAGE_PATH_CAPACITY] = {0};
    char *archive = NULL;

    if (!tb_host_project_directory(call, directory, sizeof(directory)))
    {
        return TB_BUILD_EXIT_FAILURE;
    }
    if (tb_host_project_is_ruby(directory))
    {
        return tb_host_command_build(call);
    }
    if (tb_cli_parse(&command, call->count, call->arguments, &outcome) != TB_CLI_OK)
    {
        return tb_command_finish(call, &outcome);
    }
    if (!tb_host_check_one_build(call, debug, release))
    {
        return TB_BUILD_EXIT_USAGE;
    }
    const tb_build_files files = tb_host_take_files(call, &given);
    tb_command_flush(call);
    const tb_project_package_options package = {.directory = directory,
                                                .no_check = no_check,
                                                .verbose = call->style->verbosity > 0,
                                                .color = call->style->color,
                                                .engine = engine,
                                                .debug = debug,
                                                .files = files};
    const int code = tb_project_package(&package, &archive);
    if (code == TB_BUILD_EXIT_SUCCESS)
    {
        (void)tb_command_print(call, "%s\n", archive);
    }
    tb_str_free(NULL, archive);
    return code;
}
