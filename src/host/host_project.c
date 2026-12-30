/* What the commands that serve a project here share: the project's directory,
 * and whether it is in C, which badger/project_build.h builds, or in Ruby,
 * which badger/tool.h runs. */
#include "host_commands.h"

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

bool tb_host_project_is_native(const char *directory)
{
    tb_data_registry *const registry = tb_data_registry_create(NULL);
    tb_project *project = NULL;
    bool native = false;

    if (tb_data_register_engine(registry) == TB_DATA_OK &&
        tb_project_load(registry, directory, NULL, &project, NULL) == TB_PROJECT_OK)
    {
        native = !tb_str_equal(tb_project_language(project), "ruby");
        tb_project_destroy(project);
    }
    tb_data_registry_destroy(registry);
    return native;
}
