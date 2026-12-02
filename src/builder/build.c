/* `badger build` (badger/build.h, decision 0022): the checks, then the
 * package, the runtime, the program and what ships, each step a file of
 * its own; this file runs them in order and says what they do. */
#include "build_internal.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/process.h"
#include "badger/str.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Where a project's own files of badger's are, and its builds' among them. */
#define TB_BUILD_WORK_DIRECTORY ".badger/build"
/* Where results go when the options name nowhere. */
#define TB_BUILD_DEFAULT_OUTPUT "out"

/* ---------------------------------------------------------------------------
 * Messages.
 * ------------------------------------------------------------------------- */

static void tb_build_write(const tb_build_session *session, tb_script_stream stream,
                           const char *text, size_t length)
{
    const tb_script_console *console = session->console;
    (void)console->write_stream(console->context, stream, text, length);
}

void tb_build_say(const tb_build_session *session, const char *format, ...)
{
    va_list arguments = {0};
    va_start(arguments, format);
    char *text = tb_fmt_vstring(NULL, format, arguments);
    va_end(arguments);
    tb_build_write(session, TB_SCRIPT_OUTPUT, text, tb_str_length(text));
    tb_str_free(NULL, text);
}

/* The console's error stream, as a sink for colored diagnostics; its
 * context is one of these. */
typedef struct tb_build_sink
{
    const tb_build_session *session;
} tb_build_sink;

static void tb_build_error_sink(void *context, const char *bytes, size_t length)
{
    const tb_build_sink *sink = context;
    tb_build_write(sink->session, TB_SCRIPT_ERROR, bytes, length);
}

void tb_build_error(const tb_build_session *session, const char *format, ...)
{
    va_list arguments = {0};
    va_start(arguments, format);
    char *text = tb_fmt_vstring(NULL, format, arguments);
    va_end(arguments);
    if (session->color_error)
    {
        tb_build_sink sink = {session};
        tb_color_write_diagnostic(tb_build_error_sink, &sink, true, text, tb_str_length(text));
    }
    else
    {
        tb_build_write(session, TB_SCRIPT_ERROR, text, tb_str_length(text));
    }
    tb_str_free(NULL, text);
}

void tb_build_echo(const tb_build_session *session, const char *text, size_t length)
{
    tb_build_write(session, TB_SCRIPT_ERROR, text, length);
}

/* Whether the console's error stream is colored under `when`, as a tool's
 * diagnostics are (badger/tool.h). */
static bool tb_build_colors(const tb_script_console *console, tb_color_when when)
{
    if (console != tb_script_standard_console())
    {
        return when == TB_COLOR_ALWAYS;
    }
    if (when == tb_color_get_when())
    {
        return tb_color_enabled(TB_PROCESS_ERROR);
    }
    return tb_color_for(when, TB_PROCESS_ERROR);
}

/* ---------------------------------------------------------------------------
 * The target.
 * ------------------------------------------------------------------------- */

/* The processor this program was compiled for, as targets name it. */
static const char *tb_build_host_arch(void)
{
#if defined(__aarch64__) || defined(_M_ARM64)
    return "arm64";
#elif defined(__x86_64__) || defined(_M_X64)
    return "x64";
#else
    return "unknown";
#endif
}

const char *tb_build_host_target(void)
{
    static char target[32] = {0};
    if (target[0] == '\0')
    {
        char *made = tb_fmt_string(NULL, "%s-%s", tb_build_host()->os, tb_build_host_arch());
        size_t length = tb_str_length(made);
        TB_ASSERT(length < sizeof(target));
        memcpy(target, made, length + 1);
        tb_str_free(NULL, made);
    }
    return target;
}

/* Checks the target; false, said, for any but the host's. */
static bool tb_build_check_target(tb_build_session *session)
{
    const char *host = tb_build_host_target();
    const char *target = session->options->target;
    session->target = host;
    if (target == NULL || tb_str_equal(target, host))
    {
        return true;
    }
    tb_build_error(session,
                   "badger build: error: building for %s is not implemented: badger builds for "
                   "the machine it runs on, %s. Build on a %s machine, or leave out --target "
                   "[target]\n",
                   target, host, target);
    return false;
}

/* ---------------------------------------------------------------------------
 * Paths of the build.
 * ------------------------------------------------------------------------- */

/* Whether a path is absolute, in this system's form. */
static bool tb_build_absolute(const char *path)
{
    return path[0] == '/' || path[0] == '\\' ||
           (path[0] != '\0' && path[1] == ':' && (path[2] == '/' || path[2] == '\\'));
}

static void tb_build_paths(tb_build_session *session)
{
    const tb_build_options *options = session->options;
    session->directory = tb_str_dup(NULL, options->directory);
    const char *output = options->output == NULL ? TB_BUILD_DEFAULT_OUTPUT : options->output;
    session->output = tb_build_absolute(output) ? tb_str_dup(NULL, output)
                                                : tb_build_join(session->directory, output);
    char *work = tb_build_join(session->directory, TB_BUILD_WORK_DIRECTORY);
    char *leaf =
        tb_fmt_string(NULL, "%s-%s", session->target, options->debug ? "debug" : "release");
    session->work = tb_build_join(work, leaf);
    tb_str_free(NULL, leaf);
    tb_str_free(NULL, work);
    session->configuration = options->debug ? "Debug" : "Release";
}

/* Names what ships, and makes its folder anew; false, said. */
static bool tb_build_prepare_dist(tb_build_session *session)
{
    const tb_build_project *project = &session->project;
    session->dist_name =
        tb_fmt_string(NULL, "%s-%s-%s", project->binary, project->version, session->target);
    char *dist = tb_build_join(session->output, "dist");
    session->dist_folder = tb_build_join(dist, session->dist_name);
    tb_str_free(NULL, dist);
    session->program =
        tb_fmt_string(NULL, "%s%s", project->binary, tb_build_host()->executable_suffix);
    if (!tb_build_remove_tree(session->dist_folder) ||
        !tb_build_make_directories(session->dist_folder) ||
        !tb_build_make_directories(session->work))
    {
        tb_build_error(session,
                       "badger build: error: %s could not be made afresh: is a program in it "
                       "running? [output]\n",
                       session->dist_folder);
        return false;
    }
    return true;
}

static void tb_build_release(tb_build_session *session)
{
    if (session->key_file != NULL)
    {
        /* The key the runner compiled in, hidden; it is kept nowhere else. */
        (void)tb_build_remove_tree(session->key_file);
    }
    tb_build_project_release(&session->project);
    tb_build_toolchain_release(&session->toolchain);
    char **owned[] = {&session->directory, &session->output,      &session->work,
                      &session->source,    &session->sdk,         &session->key_file,
                      &session->dist_name, &session->dist_folder, &session->program,
                      &session->archive};
    for (size_t index = 0; index < sizeof(owned) / sizeof(owned[0]); index++)
    {
        tb_str_free(NULL, *owned[index]);
        *owned[index] = NULL;
    }
    volatile uint8_t *key = session->key;
    for (size_t index = 0; index < sizeof(session->key); index++)
    {
        key[index] = 0;
    }
}

int tb_build_run(const tb_build_options *options)
{
    TB_ASSERT(options != NULL && options->directory != NULL);
    tb_build_session session = {0};
    session.options = options;
    session.console = options->console == NULL ? tb_script_standard_console() : options->console;
    session.color_error = tb_build_colors(session.console, options->color);
    int code = TB_BUILD_EXIT_FAILURE;
    if (!tb_build_check_target(&session))
    {
        goto done;
    }
    tb_build_paths(&session);
    if (!tb_build_load_project(&session))
    {
        goto done;
    }
    code = tb_build_resolve_key(&session);
    if (code != TB_BUILD_EXIT_SUCCESS)
    {
        goto done;
    }
    code = TB_BUILD_EXIT_FAILURE;
    if (!tb_build_find_toolchain(&session) || !tb_build_prepare_dist(&session) ||
        !tb_build_make_package(&session) || !tb_build_prepare_runtime(&session) ||
        !tb_build_link_program(&session) || !tb_build_finish_dist(&session))
    {
        goto done;
    }
    code = TB_BUILD_EXIT_SUCCESS;
done:
    (void)session.console->flush(session.console->context);
    tb_build_release(&session);
    return code;
}
