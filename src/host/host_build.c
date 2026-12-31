/* `badger build`: the project in the current directory built, and in C the
 * path of its program said (badger/project_build.h). A tool in Ruby is
 * shipped as one native program (decision 0022, badger/build.h), as `badger
 * package` and `badger dist` do of it too (host_package.c). Every argument
 * is a named flag, with a one-letter abbreviation where one is obvious
 * (decision 0014); the manifest's "build" holds the defaults they override.
 * -C, badger's own option, builds a project elsewhere, and its --verbose
 * shows what CMake and the compiler write. */
#include "host_commands.h"

#include "badger/build.h"
#include "badger/cli.h"
#include "badger/command.h"
#include "badger/project_build.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stddef.h>

/* Bytes enough for the current directory's path. */
#define TB_BUILD_PATH_CAPACITY 4096

/* Builds a project in C, and says where its program is. */
static int tb_host_build_native(const tb_command_call *call, const char *directory, bool release,
                                const char *engine, tb_build_files files)
{
    const tb_project_build_options native = {.directory = directory,
                                             .release = release,
                                             .verbose = call->style->verbosity > 0,
                                             .color = call->style->color,
                                             .engine = engine,
                                             .files = files};
    char *program = NULL;

    const int code = tb_project_build(&native, &program);
    if (code == TB_BUILD_EXIT_SUCCESS)
    {
        (void)tb_command_print(call, "%s\n", program);
    }
    tb_str_free(NULL, program);
    return code;
}

int tb_host_command_build(const tb_command_call *call)
{
    tb_host_files_given given = {0};
    bool debug = false;
    bool release = false;
    const char *output = NULL;
    const char *target = NULL;
    const char *engine = NULL;
    const tb_cli_option options[] = {
        tb_host_files_option(&given, TB_HOST_FILES_DATA),
        tb_host_files_option(&given, TB_HOST_FILES_OBFUSCATE),
        tb_host_files_option(&given, TB_HOST_FILES_KEY_FILE),
        tb_host_files_option(&given, TB_HOST_FILES_PASSWORD),
        tb_host_files_option(&given, TB_HOST_FILES_PASSWORD_FILE),
        tb_host_files_option(&given, TB_HOST_FILES_RANDOM_KEY),
        {.long_name = "debug",
         .help = "An unoptimized build with symbols, as a project in C is built unless told "
                 "otherwise.",
         .flag = &debug},
        {.long_name = "release",
         .help = "An optimized build, as a tool in Ruby is built unless told otherwise.",
         .flag = &release},
        {.short_name = 'o',
         .long_name = "out",
         .name = "DIR",
         .help = "For a tool in Ruby: where results go, out/ by default: the folder and archive "
                 "in DIR/dist.",
         .text = &output},
        {.long_name = "target",
         .name = "OS-ARCH",
         .help = "Reserved: the machine badger runs on, such as windows-x64, is the only one.",
         .text = &target},
        tb_host_engine_option(&engine),
    };
    const tb_cli_command command = {
        .name = call->name,
        .description =
            "Build the project in the current directory. It needs a C compiler and CMake. The "
            "program and the tests of a project in C are built, with its own CMakeLists.txt, in "
            "out/debug or out/release, and the path of the program, or of the library, is written. "
            "Its files, those of data/ or of the manifest's build.directories, are read where they "
            "are by a debug build, and are in a release build, or in one that --data or a key is "
            "given for. "
            "A tool in Ruby is "
            "shipped as one native program: its Ruby compiled, its data/ packed, and the "
            "runtime with only the features it declares linked in; the folder, its archive and "
            "checksum, and a manifest for badger get go in out/dist.\n\n",
        .epilog = "Examples:\n\n"
                  "  badger build\n"
                  "  badger build --release\n"
                  "  badger build --engine 0.14.0\n"
                  "  badger build --release --data archive --obfuscate\n"
                  "  badger build --release --password-file secrets/password.txt\n"
                  "  badger -C tools/weather --verbose build --debug -o build-out\n\n",
        .options = options,
        .option_count = TB_CLI_COUNT_OF(options),
    };
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    char directory[TB_BUILD_PATH_CAPACITY] = {0};

    if (tb_cli_parse(&command, call->count, call->arguments, &outcome) != TB_CLI_OK)
    {
        return tb_command_finish(call, &outcome);
    }
    if (!tb_host_project_directory(call, directory, sizeof(directory)))
    {
        return TB_BUILD_EXIT_FAILURE;
    }
    if (!tb_host_check_one_build(call, debug, release))
    {
        return TB_BUILD_EXIT_USAGE;
    }
    if (tb_host_project_is_native(directory))
    {
        if (output != NULL || target != NULL)
        {
            tb_command_error(call, "--out and --target are for a tool in Ruby: a project in C is "
                                   "built in its out/, for this machine");
            return TB_BUILD_EXIT_USAGE;
        }
        const tb_build_files files = tb_host_take_files(call, &given);
        tb_command_flush(call);
        return tb_host_build_native(call, directory, release, engine, files);
    }
    if (!tb_host_check_no_engine(call, engine))
    {
        return TB_BUILD_EXIT_USAGE;
    }
    tb_build_options build = TB_BUILD_OPTIONS_INIT;
    build.directory = directory;
    build.output = output;
    build.files = tb_host_take_files(call, &given);
    build.debug = debug;
    build.target = target;
    build.verbose = call->style->verbosity > 0;
    build.color = call->style->color;
    tb_command_flush(call);
    return tb_build_run(&build);
}
