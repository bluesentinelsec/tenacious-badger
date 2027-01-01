/* What the commands that serve a project here share: the project's directory,
 * and whether it is in C, which badger/project_build.h builds, or in Ruby,
 * which badger/tool.h runs. */
#include "host_commands.h"

#include "badger/cli.h"
#include "badger/data.h"
#include "badger/process.h"
#include "badger/project.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stddef.h>

bool tb_host_project_directory(const tb_command_call *call, char *directory, size_t capacity)
{
    const size_t length = tb_process_current_directory(directory, capacity);
    if (length == 0 || length >= capacity)
    {
        tb_command_error(call, "the current directory could not be read");
        return false;
    }
    return true;
}

/* Whether a directory has a project that is compiled or, with `ruby`, one in Ruby. */
static bool tb_host_project_is(const char *directory, bool ruby)
{
    tb_data_registry *const registry = tb_data_registry_create(NULL);
    tb_project *project = NULL;
    bool is = false;

    if (tb_data_register_engine(registry) == TB_DATA_OK &&
        tb_project_load(registry, directory, NULL, &project, NULL) == TB_PROJECT_OK)
    {
        is = tb_str_equal(tb_project_language(project), "ruby") == ruby;
        tb_project_destroy(project);
    }
    tb_data_registry_destroy(registry);
    return is;
}

tb_cli_option tb_host_engine_option(const char **engine)
{
    const tb_cli_option option = {
        .long_name = "engine",
        .name = "ENGINE",
        .help = "Build a project in C with another badger library than its own, this time "
                "alone: latest, a release such as 0.14.0, a commit, or the directory of a copy. "
                "BADGER_ENGINE, in the environment, is the same for every build. Default: "
                "\"engine\" in project.json.",
        .text = engine};
    return option;
}

/* --data's choices, in the order of tb_build_data after its default. */
static const char *const tb_host_data_choices[] = {"embed", "archive"};

tb_cli_option tb_host_files_option(tb_host_files_given *files, tb_host_files_flag flag)
{
    const tb_cli_option options[] = {
        {.short_name = 'd',
         .long_name = "data",
         .help = "Where the program's files go: embed has them inside the program; archive "
                 "writes <binary>.bpk beside it. The manifest's build.data, or embed.",
         .choice = &files->data,
         .choices = tb_host_data_choices,
         .choice_count = TB_CLI_COUNT_OF(tb_host_data_choices),
         .given = &files->data_given},
        {.long_name = "obfuscate",
         .help = "Obfuscate the files with a key that the program has inside it, hidden: the "
                 "one of BADGER_PACKAGE_PASSWORD, or of .badger/package.key, made once. This "
                 "deters casual extraction; it is not security.",
         .flag = &files->files.obfuscate},
        {.long_name = "key-file",
         .name = "PATH",
         .help = "Obfuscate with this key, 64 hexadecimal digits; made when it is missing.",
         .text = &files->files.key_file},
        {.long_name = "password",
         .name = "TEXT",
         .help = "Obfuscate with the key a password gives. Neither is in the program as it is. "
                 "It may be kept in your shell's history: prefer --password-file or "
                 "BADGER_PACKAGE_PASSWORD.",
         .text = &files->files.password},
        {.long_name = "password-file",
         .name = "PATH",
         .help = "The same, with the password in the first line of a file.",
         .text = &files->files.password_file},
        {.long_name = "random-key",
         .help = "Obfuscate with a fresh random key, for this build alone.",
         .flag = &files->files.random_key},
    };
    return options[flag];
}

tb_build_files tb_host_take_files(const tb_command_call *call, const tb_host_files_given *files)
{
    tb_build_files taken = files->files;
    if (files->data_given)
    {
        taken.data = files->data == 0 ? TB_BUILD_DATA_EMBED : TB_BUILD_DATA_ARCHIVE;
    }
    if (taken.password != NULL)
    {
        tb_command_diagnostic(call, "badger: warning: --password may be kept in your shell's "
                                    "history; --password-file or BADGER_PACKAGE_PASSWORD keeps it "
                                    "out [password]\n");
    }
    return taken;
}

bool tb_host_check_no_engine(const tb_command_call *call, const char *engine)
{
    if (engine != NULL)
    {
        tb_command_error(call, "a tool in Ruby is run and shipped by the badger you have: "
                               "--engine is for a project in C");
        return false;
    }
    return true;
}

bool tb_host_check_one_build(const tb_command_call *call, bool debug, bool release)
{
    if (debug && release)
    {
        tb_command_error(call, "--debug and --release are two builds: give one of them");
        return false;
    }
    return true;
}

bool tb_host_project_is_native(const char *directory)
{
    return tb_host_project_is(directory, false);
}

bool tb_host_project_is_ruby(const char *directory)
{
    return tb_host_project_is(directory, true);
}
