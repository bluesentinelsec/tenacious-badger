/* A tool project, run (badger/tool.h): its manifest loaded, its type and
 * features checked, its main.rb required, and its main(args) called. What
 * cannot run is a diagnostic on the console's error stream, in decision
 * 0010's one shape; what main raises and does not rescue is written as Ruby
 * writes it. */
#include "badger/tool.h"

#include "tool_internal.h"

#include "badger/assert.h"
#include "badger/data.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/package.h"
#include "badger/project.h"
#include "badger/str.h"
#include "badger/vfs.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The type a project has to be, to run as a tool. */
#define TB_TOOL_TYPE "tool"

TB_STATIC_ASSERT(TB_TOOL_PACKAGE_KEY_SIZE == TB_PACKAGE_KEY_SIZE,
                 "a tool's package is keyed as every package is");

bool tb_tool_colors(const tb_script_console *console, tb_color_when when, tb_process_stream stream)
{
    if (console != tb_script_standard_console())
    {
        return when == TB_COLOR_ALWAYS;
    }
    if (when == tb_color_get_when())
    {
        return tb_color_enabled(stream);
    }
    return tb_color_for(when, stream);
}

/* The error stream of a session's script console, as a sink; its context
 * is the session. */
static void tb_tool_error_sink(void *context, const char *bytes, size_t length)
{
    const tb_tool_session *const session = (const tb_tool_session *)context;
    const tb_script_console *const console = session->script_console;
    (void)console->write_stream(console->context, TB_SCRIPT_ERROR, bytes, length);
}

/* The colored console's streams: its error stream's diagnostics colored. */
static bool tb_tool_colored_write(void *context, tb_script_stream stream, const char *bytes,
                                  size_t length)
{
    const tb_tool_session *const session = (const tb_tool_session *)context;
    const tb_script_console *const console = session->script_console;
    if (stream != TB_SCRIPT_ERROR || !session->color_error)
    {
        return console->write_stream(console->context, stream, bytes, length);
    }
    tb_color_write_diagnostic(tb_tool_error_sink, context, true, bytes, length);
    return true;
}

static bool tb_tool_colored_read(void *context, char *bytes, size_t capacity, size_t *length)
{
    const tb_tool_session *const session = (const tb_tool_session *)context;
    const tb_script_console *const console = session->script_console;
    return console->read_input(console->context, bytes, capacity, length);
}

static bool tb_tool_colored_flush(void *context)
{
    const tb_tool_session *const session = (const tb_tool_session *)context;
    const tb_script_console *const console = session->script_console;
    return console->flush(console->context);
}

void tb_tool_begin(tb_tool_session *session, const tb_script_console *given, tb_color_when when)
{
    TB_ASSERT(session != NULL);
    session->script_console = given == NULL ? tb_script_standard_console() : given;
    session->color_error = tb_tool_colors(session->script_console, when, TB_PROCESS_ERROR);
    session->colored = TB_LITERAL(tb_script_console){tb_tool_colored_write, tb_tool_colored_read,
                                                     tb_tool_colored_flush, session};
    session->console = &session->colored;
}

void tb_tool_say(const tb_script_console *console, const char *format, ...)
{
    va_list arguments = TB_ZERO;
    va_start(arguments, format);
    char *text = tb_fmt_vstring(NULL, format, arguments);
    va_end(arguments);
    (void)console->write_stream(console->context, TB_SCRIPT_ERROR, text, tb_str_length(text));
    tb_str_free(NULL, text);
}

/* The manifest's errors, each in the one shape: "[manifest]" names the rule. */
static void tb_tool_say_manifest(const tb_tool_session *session)
{
    for (size_t index = 0; index < tb_data_diagnostics_count(session->diagnostics); index++)
    {
        tb_data_diagnostic diagnostic = TB_ZERO;
        tb_data_diagnostics_at(session->diagnostics, index, &diagnostic);
        if (diagnostic.severity == TB_DATA_ERROR)
        {
            tb_tool_say(session->console, "%s [manifest]\n", diagnostic.message);
        }
    }
}

/* Loads the manifest to run, as a tool does: no start-up scene, which only
 * an app or a plugin starts in. false, said, when the project cannot run. */
static bool tb_tool_load(tb_tool_session *session, const char *directory)
{
    session->registry = tb_data_registry_create(NULL);
    if (tb_data_register_engine(session->registry) != TB_DATA_OK)
    {
        tb_tool_say(session->console,
                    "%s: error: the engine's types could not be registered [engine]\n", directory);
        return false;
    }
    session->diagnostics = tb_data_diagnostics_create();
    tb_project_options options = {.stage = TB_DATA_STAGE_RUN, .development = true};
    tb_project_result loaded = tb_project_load(session->registry, directory, &options,
                                               &session->project, session->diagnostics);
    tb_tool_say_manifest(session);
    return loaded == TB_PROJECT_OK;
}

/* Checks that the project is a tool; false, said, when it is not. */
static bool tb_tool_check_type(const tb_tool_session *session)
{
    const char *type = tb_project_type(session->project);
    if (!tb_str_equal(tb_project_language(session->project), "ruby"))
    {
        tb_tool_say(session->console,
                    "project.json:1:1: error: a project whose language is \"%s\" is no tool in "
                    "Ruby: tb_project_run() and tb_project_test() are for one in C [language]\n",
                    tb_project_language(session->project));
        return false;
    }
    if (tb_str_equal(type, TB_TOOL_TYPE))
    {
        return true;
    }
    tb_tool_say(session->console,
                "project.json:1:1: error: a project of type \"%s\" is not a tool, which runs "
                "main(args): set \"type\": \"tool\" [tool-type]\n",
                type);
    return false;
}

/* Checks the features the manifest declares; false, said, when one is refused. */
static bool tb_tool_grant(tb_tool_session *session)
{
    session->feature_count = tb_project_feature_count(session->project);
    session->features = (const char **)tb_calloc(
        session->feature_count == 0 ? 1 : session->feature_count, sizeof(char *));
    for (size_t index = 0; index < session->feature_count; index++)
    {
        session->features[index] = tb_project_feature(session->project, index);
    }
    const char *culprit = NULL;
    tb_script_result checked =
        tb_script_features_check(session->features, session->feature_count, &culprit);
    if (checked == TB_SCRIPT_OK)
    {
        return true;
    }
    const char *named = culprit == NULL ? "" : culprit;
    if (checked == TB_SCRIPT_UNAVAILABLE)
    {
        tb_tool_say(session->console,
                    "project.json:1:1: error: features names \"%s\", which this build of the "
                    "engine does not carry [feature]\n",
                    named);
    }
    else if (tb_script_feature_find(named) == NULL)
    {
        tb_tool_say(session->console,
                    "project.json:1:1: error: features names \"%s\", which is no feature the "
                    "engine knows [feature]\n",
                    named);
    }
    else
    {
        tb_tool_say(session->console,
                    "project.json:1:1: error: a feature it declares needs \"%s\": add it to "
                    "\"features\" [feature]\n",
                    named);
    }
    return false;
}

/* Mounts the project's directory at the VFS's root; false, said, when it cannot. */
static bool tb_tool_mount(tb_tool_session *session, const char *directory)
{
    session->source = tb_str_dup(NULL, directory);
    session->vfs = tb_vfs_create(NULL);
    if (tb_vfs_mount_directory(session->vfs, "", 0, session->source, 0) != TB_VFS_OK)
    {
        tb_tool_say(session->console,
                    "%s:1:1: error: the project's directory could not be read: add main.rb, "
                    "defining main(args) [tool-main]\n",
                    TB_TOOL_ENTRY_FILE);
        return false;
    }
    return true;
}

bool tb_tool_open(tb_tool_session *session, const char *directory)
{
    TB_ASSERT(session != NULL && session->console != NULL && directory != NULL);
    return tb_tool_load(session, directory) && tb_tool_check_type(session) &&
           tb_tool_grant(session) && tb_tool_mount(session, directory);
}

tb_script_config tb_tool_script_config(const tb_tool_session *session)
{
    /* One root, the whole VFS: the project's directory. */
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    config.vfs = session->vfs;
    config.roots = NULL;
    config.root_count = 0;
    config.features = session->features;
    config.feature_count = session->feature_count;
    config.console = session->script_console;
    return config;
}

void tb_tool_close(tb_tool_session *session)
{
    tb_vfs_destroy(session->vfs);
    tb_str_free(NULL, session->source);
    tb_free(session->features);
    tb_project_destroy(session->project);
    tb_data_diagnostics_destroy(session->diagnostics);
    tb_data_registry_destroy(session->registry);
    *session = TB_LITERAL(tb_tool_session){0};
}

void tb_tool_say_raised(const tb_script_console *console, const tb_script_error *error)
{
    const char *backtrace = error->backtrace;
    size_t first_end = tb_str_find_char(backtrace, 0, TB_STR_END, '\n');
    if (backtrace[0] == '\0' || first_end == TB_STR_NOT_FOUND)
    {
        tb_tool_say(console, "%s:%d: %s (%s)\n", error->file, (int)error->line, error->message,
                    error->class_name);
        return;
    }
    char *first = tb_str_sub(NULL, backtrace, 0, first_end);
    tb_tool_say(console, "%s: %s (%s)\n", first, error->message, error->class_name);
    tb_str_free(NULL, first);
    size_t start = first_end + 1;
    while (backtrace[start] != '\0')
    {
        size_t end = tb_str_find_char(backtrace, start, TB_STR_END, '\n');
        size_t stop = end == TB_STR_NOT_FOUND ? tb_str_length(backtrace) : end;
        char *frame = tb_str_sub(NULL, backtrace, start, stop);
        tb_tool_say(console, "\tfrom %s\n", frame);
        tb_str_free(NULL, frame);
        start = end == TB_STR_NOT_FOUND ? stop : end + 1;
    }
}

void tb_tool_say_not_loaded(const tb_script_console *console, const tb_script_error *error)
{
    if (error->result == TB_SCRIPT_SYNTAX_ERROR)
    {
        tb_tool_say(console, "%s:%d:1: error: %s [syntax]\n", error->file, (int)error->line,
                    error->message);
        return;
    }
    tb_tool_say_raised(console, error);
}

/* ---------------------------------------------------------------------------
 * A run.
 * ------------------------------------------------------------------------- */

/* The exit code of a call that failed: a SystemExit's status, or 1 with what
 * went wrong said. */
static int tb_tool_failed(const tb_script_console *console, tb_script *script,
                          tb_script_result result)
{
    const tb_script_error *error = tb_script_last_error(script);
    if (result == TB_SCRIPT_RAISED && tb_str_equal(error->class_name, "SystemExit"))
    {
        return (int)error->exit_status;
    }
    if (result == TB_SCRIPT_NOT_FOUND && tb_str_equal(error->file, TB_TOOL_ENTRY_FILE))
    {
        tb_tool_say(console,
                    "%s:1:1: error: a tool's entrypoint is main.rb, which is missing: add it, "
                    "defining main(args) [tool-main]\n",
                    TB_TOOL_ENTRY_FILE);
        return TB_TOOL_EXIT_FAILURE;
    }
    tb_tool_say_not_loaded(console, error);
    return TB_TOOL_EXIT_FAILURE;
}

/* Requires main.rb and calls main(args): the exit code. */
static int tb_tool_main(const tb_script_console *console, tb_script *script,
                        const char *const *arguments, size_t argument_count)
{
    tb_script_result required = tb_script_require(script, TB_TOOL_ENTRY);
    if (required != TB_SCRIPT_OK)
    {
        return tb_tool_failed(console, script, required);
    }
    if (!tb_script_defines(script, TB_TOOL_ENTRY))
    {
        tb_tool_say(console,
                    "%s:1:1: error: a tool defines main(args): add \"def main(args)\" to %s "
                    "[tool-main]\n",
                    TB_TOOL_ENTRY_FILE, TB_TOOL_ENTRY_FILE);
        return TB_TOOL_EXIT_FAILURE;
    }
    tb_script_result called =
        tb_script_call_with_strings(script, TB_TOOL_ENTRY, arguments, argument_count);
    if (called != TB_SCRIPT_OK)
    {
        return tb_tool_failed(console, script, called);
    }
    return TB_TOOL_EXIT_SUCCESS;
}

/* ---------------------------------------------------------------------------
 * A run from a package.
 * ------------------------------------------------------------------------- */

/* Mounts a tool's package at the root; false, said, when it cannot be read. */
static bool tb_tool_mount_package(const tb_script_console *console, struct tb_vfs *vfs,
                                  const tb_tool_package_options *options)
{
    const bool embedded = options->bytes != NULL;
    const tb_vfs_result mounted =
        embedded ? tb_vfs_mount_archive_memory(vfs, "", 0, options->bytes, options->length,
                                               options->key, 0)
                 : tb_vfs_mount_archive_file(vfs, "", 0, options->path, options->key, 0);
    if (mounted == TB_VFS_OK)
    {
        return true;
    }
    const char *name = options->name;
    const char *where = embedded ? "compiled into it" : options->path;
    if (!embedded && (mounted == TB_VFS_NOT_FOUND || mounted == TB_VFS_INPUT_FAILED))
    {
        tb_tool_say(console,
                    "%s: error: its data, %s, is missing or cannot be read: ship it beside the "
                    "program, as badger build made them [package]\n",
                    name, where);
    }
    else if (mounted == TB_VFS_KEY_REQUIRED)
    {
        tb_tool_say(console,
                    "%s: error: its data, %s, is obfuscated, and the program has no key: ship "
                    "the program and its data from one build [package]\n",
                    name, where);
    }
    else if (mounted == TB_VFS_WRONG_KEY)
    {
        tb_tool_say(console,
                    "%s: error: its data, %s, was made with another key: ship the program and "
                    "its data from one build [package]\n",
                    name, where);
    }
    else
    {
        tb_tool_say(console, "%s: error: its data, %s, is damaged or not a package: %s [package]\n",
                    name, where, tb_vfs_result_name(mounted));
    }
    return false;
}

/* Checks the features a package's program grants; false, said, when one is
 * refused, which only a program built wrongly meets. */
static bool tb_tool_grant_package(const tb_script_console *console,
                                  const tb_tool_package_options *options)
{
    const char *culprit = NULL;
    tb_script_result checked =
        tb_script_features_check(options->features, options->feature_count, &culprit);
    if (checked == TB_SCRIPT_OK)
    {
        return true;
    }
    tb_tool_say(console,
                "%s: error: it needs the feature \"%s\", which its build does not carry: build it "
                "again with badger build [feature]\n",
                options->name, culprit == NULL ? "" : culprit);
    return false;
}

int tb_tool_run_package(const tb_tool_package_options *options)
{
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    tb_script_result made = TB_ZERO;
    TB_ASSERT(options != NULL && options->name != NULL);
    TB_ASSERT((options->bytes != NULL) != (options->path != NULL));
    TB_ASSERT(options->arguments != NULL || options->argument_count == 0);
    tb_tool_session session = {0};
    tb_tool_begin(&session, options->console, options->color);
    TB_ASSERT(session.console != NULL);
    const tb_script_console *console = session.console;
    struct tb_vfs *vfs = tb_vfs_create(NULL);
    tb_script *script = NULL;
    int code = TB_TOOL_EXIT_FAILURE;
    if (!tb_tool_grant_package(console, options) || !tb_tool_mount_package(console, vfs, options))
    {
        goto done;
    }
    config.vfs = vfs;
    config.features = options->features;
    config.feature_count = options->feature_count;
    config.console = session.script_console;
    config.arguments = options->arguments;
    config.argument_count = options->argument_count;
    config.bytecode = true;
    made = tb_script_create(&config, &script);
    if (made != TB_SCRIPT_OK)
    {
        tb_tool_say(console, "%s: error: the Ruby runtime could not start: %s [engine]\n",
                    options->name, tb_script_result_name(made));
        goto done;
    }
    code = tb_tool_main(console, script, options->arguments, options->argument_count);
done:
    (void)console->flush(console->context);
    tb_script_destroy(script);
    tb_vfs_destroy(vfs);
    return code;
}

int tb_tool_run(const tb_tool_options *options)
{
    tb_script_config config = TB_SCRIPT_CONFIG_INIT;
    tb_script_result made = TB_ZERO;
    TB_ASSERT(options != NULL && options->directory != NULL);
    TB_ASSERT(options->arguments != NULL || options->argument_count == 0);
    tb_tool_session session = {0};
    tb_tool_begin(&session, options->console, options->color);
    TB_ASSERT(session.console != NULL);
    const tb_script_console *console = session.console;
    tb_script *script = NULL;
    int code = TB_TOOL_EXIT_FAILURE;
    if (!tb_tool_open(&session, options->directory))
    {
        goto done;
    }
    config = tb_tool_script_config(&session);
    config.arguments = options->arguments;
    config.argument_count = options->argument_count;
    made = tb_script_create(&config, &script);
    if (made != TB_SCRIPT_OK)
    {
        tb_tool_say(console, "%s: error: the Ruby runtime could not start: %s [engine]\n",
                    options->directory, tb_script_result_name(made));
        goto done;
    }
    code = tb_tool_main(console, script, options->arguments, options->argument_count);
done:
    (void)console->flush(console->context);
    tb_script_destroy(script);
    tb_tool_close(&session);
    return code;
}
