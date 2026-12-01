/* A tool project, run (badger/tool.h): its manifest loaded, its features
 * granted, its src/main.rb required, and its main(args) called. What cannot
 * run is a diagnostic on the console's error stream, in decision 0010's one
 * shape; what main raises and does not rescue is written as Ruby writes it. */
#include "badger/tool.h"

#include "badger/assert.h"
#include "badger/data.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/project.h"
#include "badger/str.h"
#include "badger/vfs.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Where a tool's Ruby is, in its directory and in the VFS. */
#define TB_TOOL_SOURCE "src"
/* Its entrypoint, required by its name in the source directory. */
#define TB_TOOL_ENTRY "main"
#define TB_TOOL_ENTRY_FILE "src/main.rb"

/* What a run holds, released at its end. */
typedef struct tb_tool_run_state
{
    const tb_script_console *console;
    tb_data_registry *registry;
    tb_data_diagnostics *diagnostics;
    tb_project *project;
    const char **features;
    size_t feature_count;
    char *source;
    tb_vfs *vfs;
    tb_script *script;
} tb_tool_run_state;

/* Writes a line, formatted, to the console's error stream. */
static void tb_tool_say(const tb_script_console *console, const char *format, ...)
{
    va_list arguments = {0};
    va_start(arguments, format);
    char *text = tb_fmt_vstring(NULL, format, arguments);
    va_end(arguments);
    (void)console->write_stream(console->context, TB_SCRIPT_ERROR, text, tb_str_length(text));
    tb_str_free(NULL, text);
}

/* The manifest's errors, each in the one shape: "[manifest]" names the rule. */
static void tb_tool_say_manifest(const tb_tool_run_state *run)
{
    for (size_t index = 0; index < tb_data_diagnostics_count(run->diagnostics); index++)
    {
        tb_data_diagnostic diagnostic = {0};
        tb_data_diagnostics_at(run->diagnostics, index, &diagnostic);
        if (diagnostic.severity == TB_DATA_ERROR)
        {
            tb_tool_say(run->console, "%s [manifest]\n", diagnostic.message);
        }
    }
}

/* Loads the manifest; false, said, when the project cannot run. */
static bool tb_tool_load(tb_tool_run_state *run, const char *directory)
{
    run->registry = tb_data_registry_create();
    if (tb_data_register_engine(run->registry) != TB_DATA_OK)
    {
        tb_tool_say(run->console,
                    "%s: error: the engine's types could not be registered [engine]\n", directory);
        return false;
    }
    run->diagnostics = tb_data_diagnostics_create();
    /* Checked as an editor checks it: what a game needs to run, a start-up
     * scene first, a tool does not. A value missing is a warning, which a
     * tool's run does not show; any error is the manifest's. */
    tb_project_options options = {.stage = TB_DATA_STAGE_EDIT, .development = true};
    tb_project_result loaded =
        tb_project_load(run->registry, directory, &options, &run->project, run->diagnostics);
    tb_tool_say_manifest(run);
    return loaded == TB_PROJECT_OK;
}

/* Checks the features the manifest declares; false, said, when one is refused. */
static bool tb_tool_grant(tb_tool_run_state *run)
{
    run->feature_count = tb_project_feature_count(run->project);
    run->features = tb_calloc(run->feature_count == 0 ? 1 : run->feature_count, sizeof(char *));
    for (size_t index = 0; index < run->feature_count; index++)
    {
        run->features[index] = tb_project_feature(run->project, index);
    }
    const char *culprit = NULL;
    tb_script_result checked =
        tb_script_features_check(run->features, run->feature_count, &culprit);
    if (checked == TB_SCRIPT_OK)
    {
        return true;
    }
    const char *named = culprit == NULL ? "" : culprit;
    if (checked == TB_SCRIPT_UNAVAILABLE)
    {
        tb_tool_say(run->console,
                    "project.json:1:1: error: features names \"%s\", which this build of the "
                    "engine does not carry [feature]\n",
                    named);
    }
    else if (tb_script_feature_find(named) == NULL)
    {
        tb_tool_say(run->console,
                    "project.json:1:1: error: features names \"%s\", which is no feature the "
                    "engine knows [feature]\n",
                    named);
    }
    else
    {
        tb_tool_say(run->console,
                    "project.json:1:1: error: a feature it declares needs \"%s\": add it to "
                    "\"features\" [feature]\n",
                    named);
    }
    return false;
}

/* Mounts src/ and makes the script state; false, said, when it cannot. */
static bool tb_tool_start(tb_tool_run_state *run, const tb_tool_options *options)
{
    tb_path_result joined = TB_PATH_OK;
    run->source =
        tb_path_join_new(NULL, tb_fs_native_style(),
                         (tb_path_view){options->directory, tb_str_length(options->directory)},
                         (tb_path_view){TB_TOOL_SOURCE, sizeof(TB_TOOL_SOURCE) - 1}, &joined);
    run->vfs = tb_vfs_create(NULL);
    if (run->source == NULL ||
        tb_vfs_mount_directory(run->vfs, TB_TOOL_SOURCE, sizeof(TB_TOOL_SOURCE) - 1, run->source,
                               0) != TB_VFS_OK)
    {
        tb_tool_say(run->console,
                    "%s:1:1: error: a tool's Ruby is in src, which is missing: add src/main.rb, "
                    "defining main(args) [tool-main]\n",
                    TB_TOOL_ENTRY_FILE);
        return false;
    }
    static const char *const roots[] = {TB_TOOL_SOURCE};
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = run->vfs;
    config.roots = roots;
    config.root_count = 1;
    config.features = run->features;
    config.feature_count = run->feature_count;
    config.console = run->console;
    config.arguments = options->arguments;
    config.argument_count = options->argument_count;
    tb_script_result made = tb_script_create(&config, &run->script);
    if (made != TB_SCRIPT_OK)
    {
        tb_tool_say(run->console, "%s: error: the Ruby runtime could not start: %s [engine]\n",
                    options->directory, tb_script_result_name(made));
        return false;
    }
    return true;
}

/* What a script raised and did not rescue, as Ruby writes it: where, the
 * message and the class, then each frame it came through. */
static void tb_tool_say_raised(const tb_tool_run_state *run, const tb_script_error *error)
{
    const char *backtrace = error->backtrace;
    size_t first_end = tb_str_find_char(backtrace, 0, TB_STR_END, '\n');
    if (backtrace[0] == '\0' || first_end == TB_STR_NOT_FOUND)
    {
        tb_tool_say(run->console, "%s:%d: %s (%s)\n", error->file, (int)error->line, error->message,
                    error->class_name);
        return;
    }
    char *first = tb_str_sub(NULL, backtrace, 0, first_end);
    tb_tool_say(run->console, "%s: %s (%s)\n", first, error->message, error->class_name);
    tb_str_free(NULL, first);
    size_t start = first_end + 1;
    while (backtrace[start] != '\0')
    {
        size_t end = tb_str_find_char(backtrace, start, TB_STR_END, '\n');
        size_t stop = end == TB_STR_NOT_FOUND ? tb_str_length(backtrace) : end;
        char *frame = tb_str_sub(NULL, backtrace, start, stop);
        tb_tool_say(run->console, "\tfrom %s\n", frame);
        tb_str_free(NULL, frame);
        start = end == TB_STR_NOT_FOUND ? stop : end + 1;
    }
}

/* The exit code of a call that failed: a SystemExit's status, or 1 with what
 * went wrong said. */
static int tb_tool_failed(const tb_tool_run_state *run, tb_script_result result)
{
    const tb_script_error *error = tb_script_last_error(run->script);
    if (result == TB_SCRIPT_RAISED && tb_str_equal(error->class_name, "SystemExit"))
    {
        return (int)error->exit_status;
    }
    if (result == TB_SCRIPT_SYNTAX_ERROR)
    {
        tb_tool_say(run->console, "%s:%d:1: error: %s [syntax]\n", error->file, (int)error->line,
                    error->message);
        return TB_TOOL_EXIT_FAILURE;
    }
    if (result == TB_SCRIPT_NOT_FOUND && tb_str_equal(error->file, TB_TOOL_ENTRY_FILE))
    {
        tb_tool_say(run->console,
                    "%s:1:1: error: a tool's entrypoint is src/main.rb, which is missing: add it, "
                    "defining main(args) [tool-main]\n",
                    TB_TOOL_ENTRY_FILE);
        return TB_TOOL_EXIT_FAILURE;
    }
    tb_tool_say_raised(run, error);
    return TB_TOOL_EXIT_FAILURE;
}

/* Requires src/main.rb and calls main(args): the exit code. */
static int tb_tool_main(tb_tool_run_state *run, const tb_tool_options *options)
{
    tb_script_result required = tb_script_require(run->script, TB_TOOL_ENTRY);
    if (required != TB_SCRIPT_OK)
    {
        return tb_tool_failed(run, required);
    }
    if (!tb_script_defines(run->script, TB_TOOL_ENTRY))
    {
        tb_tool_say(run->console,
                    "%s:1:1: error: a tool defines main(args): add \"def main(args)\" to %s "
                    "[tool-main]\n",
                    TB_TOOL_ENTRY_FILE, TB_TOOL_ENTRY_FILE);
        return TB_TOOL_EXIT_FAILURE;
    }
    tb_script_result called = tb_script_call_with_strings(
        run->script, TB_TOOL_ENTRY, options->arguments, options->argument_count);
    if (called != TB_SCRIPT_OK)
    {
        return tb_tool_failed(run, called);
    }
    return TB_TOOL_EXIT_SUCCESS;
}

int tb_tool_run(const tb_tool_options *options)
{
    TB_ASSERT(options != NULL && options->directory != NULL);
    TB_ASSERT(options->arguments != NULL || options->argument_count == 0);
    tb_tool_run_state run = {0};
    run.console = options->console == NULL ? tb_script_standard_console() : options->console;
    int code = TB_TOOL_EXIT_FAILURE;
    if (tb_tool_load(&run, options->directory) && tb_tool_grant(&run) &&
        tb_tool_start(&run, options))
    {
        code = tb_tool_main(&run, options);
    }
    (void)run.console->flush(run.console->context);
    tb_script_destroy(run.script);
    tb_vfs_destroy(run.vfs);
    tb_str_free(NULL, run.source);
    tb_free(run.features);
    tb_project_destroy(run.project);
    tb_data_diagnostics_destroy(run.diagnostics);
    tb_data_registry_destroy(run.registry);
    return code;
}
