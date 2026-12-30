/* The toolchain a build runs (build_internal.h): CMake, which must be 3.25
 * or later, and the C compiler the host adapter finds; and how the build
 * runs either, its output kept to be shown only when it fails. */
#include "build_internal.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/process.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>

/* The oldest CMake the runtime builds with (CMakeLists.txt). */
#define TB_BUILD_CMAKE_MAJOR 3
#define TB_BUILD_CMAKE_MINOR 25
/* Bytes of a failed program's output shown, from its end, at most. */
#define TB_BUILD_SHOWN_OUTPUT ((size_t)8 << 10)

/* Shows the end of what a program wrote. */
static void tb_build_show_tail(const tb_build_session *session, const char *text, size_t length)
{
    if (text == NULL || length == 0)
    {
        return;
    }
    size_t start = length > TB_BUILD_SHOWN_OUTPUT ? length - TB_BUILD_SHOWN_OUTPUT : 0;
    tb_build_echo(session, text + start, length - start);
    if (text[length - 1] != '\n')
    {
        tb_build_echo(session, "\n", 1);
    }
}

bool tb_build_run_program(const tb_build_session *session, const char *what, const char *program,
                          const char *const *arguments, size_t count, const char *directory)
{
    const bool verbose = session->options->verbose;
    if (verbose)
    {
        tb_build_say(session, "  %s", program);
        for (size_t index = 0; index < count; index++)
        {
            tb_build_say(session, " %s", arguments[index]);
        }
        tb_build_say(session, "\n");
        (void)session->console->flush(session->console->context);
    }
    tb_process_command command = TB_PROCESS_COMMAND_INIT;
    command.program = program;
    command.arguments = arguments;
    command.argument_count = count;
    command.directory = directory;
    command.input = TB_PROCESS_PIPE_NULL;
    command.output = verbose ? TB_PROCESS_PIPE_INHERIT : TB_PROCESS_PIPE_CAPTURE;
    command.error = verbose ? TB_PROCESS_PIPE_INHERIT : TB_PROCESS_PIPE_CAPTURE;
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;
    tb_process_status status = tb_process_run(&command, &outcome);
    bool ran = status == TB_PROCESS_EXITED && outcome.exit_code == 0;
    if (!ran)
    {
        tb_build_show_tail(session, outcome.output, outcome.output_length);
        tb_build_show_tail(session, outcome.error, outcome.error_length);
        if (status == TB_PROCESS_EXITED)
        {
            tb_build_error(session, "badger build: error: %s failed: %s exited %d%s [toolchain]\n",
                           what, program, outcome.exit_code,
                           verbose ? "" : "; its output is above, and --verbose shows all of it");
        }
        else
        {
            tb_build_error(session, "badger build: error: %s failed: %s: %s [toolchain]\n", what,
                           program, tb_process_status_name(status));
        }
    }
    tb_process_outcome_release(&outcome);
    return ran;
}

char *tb_build_capture(const char *program, const char *const *arguments, size_t count)
{
    tb_process_command command = TB_PROCESS_COMMAND_INIT;
    command.program = program;
    command.arguments = arguments;
    command.argument_count = count;
    command.input = TB_PROCESS_PIPE_NULL;
    command.output = TB_PROCESS_PIPE_CAPTURE;
    command.error = TB_PROCESS_PIPE_CAPTURE;
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;
    tb_process_status status = tb_process_run(&command, &outcome);
    char *text = NULL;
    if (status == TB_PROCESS_EXITED && outcome.exit_code == 0)
    {
        text = tb_str_dup(NULL, outcome.output == NULL ? "" : outcome.output);
    }
    tb_process_outcome_release(&outcome);
    return text;
}

/* Whether `cmake --version` names 3.25 or later. */
static bool tb_build_cmake_recent(const char *version)
{
    static const char prefix[] = "cmake version ";
    size_t at = tb_str_find(version, 0, TB_STR_END, prefix);
    if (at == TB_STR_NOT_FOUND)
    {
        return false;
    }
    const char *digits = version + at + sizeof(prefix) - 1;
    char *end = NULL;
    long major = strtol(digits, &end, 10);
    long minor = end != NULL && *end == '.' ? strtol(end + 1, NULL, 10) : 0;
    return major > TB_BUILD_CMAKE_MAJOR ||
           (major == TB_BUILD_CMAKE_MAJOR && minor >= TB_BUILD_CMAKE_MINOR);
}

/* Finds CMake: the host's, or the one on PATH; false, said. */
static bool tb_build_find_cmake(tb_build_session *session)
{
    static const char *const version_argument[] = {"--version"};
    tb_build_toolchain *toolchain = &session->toolchain;
    if (toolchain->cmake == NULL)
    {
        toolchain->cmake = tb_str_dup(NULL, "cmake");
    }
    char *version = tb_build_capture(toolchain->cmake, version_argument, 1);
    if (version == NULL)
    {
        tb_build_error(session,
                       "badger build: error: CMake was not found, and badger build needs it to "
                       "build the program: install CMake %d.%d or later from https://cmake.org/"
                       "download, or with your system's package manager, and put it on PATH "
                       "[toolchain]\n",
                       TB_BUILD_CMAKE_MAJOR, TB_BUILD_CMAKE_MINOR);
        return false;
    }
    bool recent = tb_build_cmake_recent(version);
    if (!recent)
    {
        size_t end = tb_str_find_char(version, 0, TB_STR_END, '\n');
        char *line =
            tb_str_sub(NULL, version, 0, end == TB_STR_NOT_FOUND ? tb_str_length(version) : end);
        tb_build_error(session,
                       "badger build: error: %s is too old: install CMake %d.%d or later from "
                       "https://cmake.org/download [toolchain]\n",
                       line, TB_BUILD_CMAKE_MAJOR, TB_BUILD_CMAKE_MINOR);
        tb_str_free(NULL, line);
    }
    tb_str_free(NULL, version);
    return recent;
}

bool tb_build_find_toolchain(tb_build_session *session)
{
    return tb_build_host_find_compiler(session) && tb_build_find_cmake(session);
}

bool tb_build_misses_headers(const tb_build_session *session, const char *directory)
{
    static const tb_fs_location untracked[] = {TB_FS_USER_CACHE, TB_FS_USER_CONFIG, TB_FS_TEMP};
    const char *const generator = session->toolchain.generator;
    bool misses = false;

    if (generator == NULL || !tb_str_starts_with(generator, "Visual Studio"))
    {
        return false;
    }
    for (size_t index = 0; index < sizeof(untracked) / sizeof(untracked[0]); index++)
    {
        char *const location = tb_build_location(untracked[index]);
        misses = misses || (location != NULL && tb_build_is_within(directory, location));
        tb_free(location);
    }
    return misses;
}

void tb_build_generator_arguments(const tb_build_session *session, tb_build_strings *arguments)
{
    const tb_build_toolchain *toolchain = &session->toolchain;
    if (toolchain->generator != NULL)
    {
        tb_build_strings_push(arguments, "-G");
        tb_build_strings_push(arguments, toolchain->generator);
    }
    if (toolchain->platform != NULL)
    {
        tb_build_strings_push(arguments, "-A");
        tb_build_strings_push(arguments, toolchain->platform);
    }
}

void tb_build_toolchain_release(tb_build_toolchain *toolchain)
{
    tb_str_free(NULL, toolchain->cmake);
    tb_str_free(NULL, toolchain->generator);
    tb_str_free(NULL, toolchain->platform);
    tb_str_free(NULL, toolchain->identity);
    *toolchain = TB_LITERAL(tb_build_toolchain){0};
}
