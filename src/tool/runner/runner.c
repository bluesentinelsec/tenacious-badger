/* The generic tool runner: the main of every program `badger build` makes
 * (decision 0022). It finds its package, compiled in or beside it in the
 * program's own directory, never the working directory; puts its key back
 * together when the package is obfuscated; and runs the tool with
 * tb_tool_run_package(), its exit code the program's. What makes one
 * program differ from another is runner_inputs.c, which badger build
 * writes. */
#include "runner_inputs.h"

#include "badger/file.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/process.h"
#include "badger/str.h"
#include "badger/tool.h"

#if TB_RUNNER_OBFUSCATED
#include "tb_runner_key.h"
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The package's path beside the program; NULL when the system does not say
 * where the program is. The caller frees. */
static char *tb_runner_package_path(void)
{
    size_t required = 0;
    (void)tb_fs_get_location(TB_FS_EXECUTABLE, NULL, 0, &required);
    if (required == 0)
    {
        return NULL;
    }
    char *directory = tb_malloc(required + 1);
    if (tb_fs_get_location(TB_FS_EXECUTABLE, directory, required + 1, &required) != TB_FS_OK)
    {
        tb_free(directory);
        return NULL;
    }
    tb_path_result result = TB_PATH_OK;
    char *path = tb_path_join_new(
        NULL, tb_fs_native_style(), TB_LITERAL(tb_path_view){directory, tb_str_length(directory)},
        TB_LITERAL(tb_path_view){tb_runner_package_file, tb_str_length(tb_runner_package_file)},
        &result);
    tb_free(directory);
    return path;
}

int main(int count, char **values)
{
    tb_arguments arguments = TB_ARGUMENTS_INIT;
    if (!tb_process_get_arguments(count, values, &arguments))
    {
        return TB_TOOL_EXIT_FAILURE;
    }
    tb_tool_package_options options = TB_TOOL_PACKAGE_OPTIONS_INIT;
    options.name = tb_runner_name;
    uint8_t key[TB_TOOL_PACKAGE_KEY_SIZE] = {0};
#if TB_RUNNER_OBFUSCATED
    tb_runner_key(key);
    options.key = key;
#endif
    char *path = NULL;
    if (tb_runner_package_size > 0)
    {
        options.bytes = tb_runner_package;
        options.length = tb_runner_package_size;
    }
    else
    {
        path = tb_runner_package_path();
        options.path = path == NULL ? tb_runner_package_file : path;
    }
    options.features = tb_runner_feature_count == 0 ? NULL : tb_runner_features;
    options.feature_count = tb_runner_feature_count;
    if (arguments.count > 1)
    {
        options.arguments = (const char *const *)arguments.values + 1;
        options.argument_count = arguments.count - 1;
    }
    int code = tb_tool_run_package(&options);
    volatile uint8_t *cleared = key;
    for (size_t index = 0; index < sizeof(key); index++)
    {
        cleared[index] = 0;
    }
    tb_free(path);
    tb_process_release_arguments(&arguments);
    return code;
}
