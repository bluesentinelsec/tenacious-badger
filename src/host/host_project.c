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
