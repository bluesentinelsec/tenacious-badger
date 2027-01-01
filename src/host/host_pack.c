/* `badger pack`: directories packed into one file (badger/pack.h), for a level, a mod or
 * what is downloaded. What a project itself carries is packed by its build. */
#include "host_commands.h"

#include "badger/cli.h"
#include "badger/command.h"
#include "badger/pack.h"

#include <stdbool.h>
#include <stddef.h>

/* Bytes enough for the current directory's path. */
#define TB_PACK_PATH_CAPACITY 4096
/* Directories that one command packs, at most. */
#define TB_PACK_MOST_DIRECTORIES 256

int tb_host_command_pack(const tb_command_call *call)
{
    const char *directories[TB_PACK_MOST_DIRECTORIES] = {0};
    size_t directory_count = 0;
    const char *output = NULL;
    tb_host_files_given given = {0};
    const tb_cli_option options[] = {
        {.long_name = "directory",
         .name = "[NAME=]DIR",
         .help = "A directory to pack, or a file; given once for each. Its files are found under "
                 "its path as it is given, or under NAME; with =DIR, under no name.",
         .required = true,
         .texts = directories,
         .capacity = TB_PACK_MOST_DIRECTORIES,
         .count = &directory_count},
        {.short_name = 'o',
         .long_name = "output",
         .name = "FILE",
         .help = "The package to write, such as levels.bpk.",
         .required = true,
         .text = &output},
        tb_host_files_option(&given, TB_HOST_FILES_OBFUSCATE),
        tb_host_files_option(&given, TB_HOST_FILES_KEY_FILE),
        tb_host_files_option(&given, TB_HOST_FILES_PASSWORD),
        tb_host_files_option(&given, TB_HOST_FILES_PASSWORD_FILE),
    };
    const tb_cli_command command = {
        .name = call->name,
        .description =
            "Pack directories into one compressed file, which a program mounts with "
            "tb_vfs_mount_archive_file(): a level, a mod, or what is downloaded. With a password "
            "or a key it is obfuscated too, and the program needs the same one, which "
            "tb_add_package_key() in its CMakeLists.txt compiles in, hidden. What a project itself "
            "carries needs no command: badger build and badger package pack it.\n\n",
        .epilog = "Examples:\n\n"
                  "  badger pack --directory levels --output levels.bpk\n"
                  "  badger pack --directory art --directory sound --output more.bpk "
                  "--password-file password.txt\n"
                  "  badger pack --directory levels/snow=../snow/build -o snow.bpk\n\n",
        .options = options,
        .option_count = TB_CLI_COUNT_OF(options),
    };
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    char directory[TB_PACK_PATH_CAPACITY] = {0};

    if (tb_cli_parse(&command, call->count, call->arguments, &outcome) != TB_CLI_OK)
    {
        return tb_command_finish(call, &outcome);
    }
    if (!tb_host_project_directory(call, directory, sizeof(directory)))
    {
        return TB_BUILD_EXIT_FAILURE;
    }
    const tb_build_files files = tb_host_take_files(call, &given);
    tb_command_flush(call);
    const tb_project_pack_options pack = {.directory = directory,
                                          .entries = directories,
                                          .entry_count = directory_count,
                                          .output = output,
                                          .files = files,
                                          .color = call->style->color};
    return tb_project_pack(&pack);
}
