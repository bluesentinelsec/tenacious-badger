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

/* --data's choices, in the order of tb_build_data after its default. */
static const char *const tb_host_build_data_choices[] = {"embed", "archive"};

/* Builds a project in C, and says where its program is. */
static int tb_host_build_native(const tb_command_call *call, const char *directory, bool release,
                                const char *engine)
{
    const tb_project_build_options native = {.directory = directory,
                                             .release = release,
                                             .verbose = call->style->verbosity > 0,
                                             .color = call->style->color,
                                             .engine = engine};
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
    size_t data = 0;
    bool data_given = false;
    bool obfuscate = false;
    const char *key_file = NULL;
    const char *password = NULL;
    const char *password_file = NULL;
    bool random_key = false;
    bool debug = false;
    bool release = false;
    const char *output = NULL;
    const char *target = NULL;
    const char *engine = NULL;
    const tb_cli_option options[] = {
        {.short_name = 'd',
         .long_name = "data",
         .help = "Where the program's data goes: embed compiles it into the program; archive "
                 "writes <binary>.bpk beside it. The manifest's build.data, or embed.",
         .choice = &data,
         .choices = tb_host_build_data_choices,
         .choice_count = TB_CLI_COUNT_OF(tb_host_build_data_choices),
         .given = &data_given},
        {.long_name = "obfuscate",
         .help = "Obfuscate the data with a key compiled into the program, hidden. This deters "
                 "casual extraction; it is not security.",
         .flag = &obfuscate},
        {.long_name = "key-file",
         .name = "PATH",
         .help = "The key, as 64 hexadecimal digits; made when it is missing. By default "
                 ".badger/package.key, made once.",
         .text = &key_file},
        {.long_name = "password",
         .name = "TEXT",
         .help = "Make the key from a password, which is never compiled in. It may be kept in "
                 "your shell's history: prefer --password-file or BADGER_PACKAGE_PASSWORD.",
         .text = &password},
        {.long_name = "password-file",
         .name = "PATH",
         .help = "Make the key from the first line of a file.",
         .text = &password_file},
        {.long_name = "random-key",
         .help = "A fresh random key for this build alone: the program and its data ship "
                 "together.",
         .flag = &random_key},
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
         .help = "Where results go, out/ by default: the folder and archive in DIR/dist.",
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
            "out/debug or out/release, and the program's path is written. A tool in Ruby is "
            "shipped as one native program: its Ruby compiled, its data/ packed, and the "
            "runtime with only the features it declares linked in; the folder, its archive and "
            "checksum, and a manifest for badger get go in out/dist. The options but "
            "--debug, --release and --engine are for a tool in Ruby.\n\n",
        .epilog = "Examples:\n\n"
                  "  badger build\n"
                  "  badger build --release\n"
                  "  badger build --engine 0.14.0\n"
                  "  badger build --data archive --obfuscate\n"
                  "  badger build --obfuscate --password-file secrets/password.txt\n"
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
    if (debug && release)
    {
        tb_command_error(call, "--debug and --release are two builds: give one of them");
        return TB_BUILD_EXIT_USAGE;
    }
    if (tb_host_project_is_native(directory))
    {
        if (data_given || obfuscate || random_key || key_file != NULL || password != NULL ||
            password_file != NULL || output != NULL || target != NULL)
        {
            tb_command_error(call, "a project in C takes --debug or --release, and --engine");
            return TB_BUILD_EXIT_USAGE;
        }
        tb_command_flush(call);
        return tb_host_build_native(call, directory, release, engine);
    }
    if (!tb_host_check_no_engine(call, engine))
    {
        return TB_BUILD_EXIT_USAGE;
    }
    if (password != NULL)
    {
        tb_command_diagnostic(call, "badger build: warning: --password may be kept in your "
                                    "shell's history; --password-file or "
                                    "BADGER_PACKAGE_PASSWORD keeps it out [password]\n");
    }
    tb_command_flush(call);
    tb_build_options build = TB_BUILD_OPTIONS_INIT;
    build.directory = directory;
    build.output = output;
    if (data_given)
    {
        build.data = data == 0 ? TB_BUILD_DATA_EMBED : TB_BUILD_DATA_ARCHIVE;
    }
    build.obfuscate = obfuscate;
    build.key_file = key_file;
    build.password = password;
    build.password_file = password_file;
    build.random_key = random_key;
    build.debug = debug;
    build.target = target;
    build.verbose = call->style->verbosity > 0;
    build.color = call->style->color;
    return tb_build_run(&build);
}
