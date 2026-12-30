/* A project in C built, run and tested (badger/project_build.h): CMake run on
 * the project's own CMakeLists.txt, with the compiler the host adapter finds
 * and the engine installed beside this badger. */
#include "build_native.h"

#include "badger/assert.h"
#include "badger/environment.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/process.h"
#include "badger/project_build.h"
#include "badger/str.h"
#include "badger/system.h"
#include "badger/text.h"
#include "badger/text_builder.h"
#include "badger/version.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

/* Where the engine's CMake package is, from the directory it is installed in. */
#define TB_BUILD_PACKAGE_DIRECTORY "lib/cmake/TenaciousBadger"
#define TB_BUILD_PACKAGE_CONFIG "TenaciousBadgerConfig.cmake"
/* Where CMake is told to look for packages by its user. */
#define TB_BUILD_PREFIX_VARIABLE "CMAKE_PREFIX_PATH"
/* What a tree was configured with: one configured otherwise is made anew. */
#define TB_BUILD_CONFIGURED_FILE "badger-configured.txt"

/* Text with each backslash made a slash, which CMake reads on every system. */
static char *tb_build_slashes(const char *path)
{
    char *const text = tb_str_dup(NULL, path);
    for (size_t index = 0; text[index] != '\0'; index++)
    {
        text[index] = text[index] == '\\' ? '/' : text[index];
    }
    return text;
}

/* The CMake package that came with this program; NULL for a program with none. */
static char *tb_build_installed_package(void)
{
    /* Where the engine is from the executable's directory: installed, in an
     * export, and in a macOS bundle (docs/releasing.md). */
    static const char *const places[] = {"..", "Engine", "../Resources/Engine"};
    char *const directory = tb_build_executable_directory();
    char *package = NULL;

    for (size_t index = 0;
         directory != NULL && package == NULL && index < sizeof(places) / sizeof(places[0]);
         index++)
    {
        char *const engine = tb_build_join(directory, places[index]);
        char *const found = tb_build_join(engine, TB_BUILD_PACKAGE_DIRECTORY);
        char *const config = tb_build_join(found, TB_BUILD_PACKAGE_CONFIG);
        if (tb_build_is_file(config))
        {
            package = tb_build_slashes(found);
        }
        tb_str_free(NULL, config);
        tb_str_free(NULL, found);
        tb_str_free(NULL, engine);
    }
    tb_free(directory);
    return package;
}

/* What the user names as where to find the engine, to be released with tb_str_free(), or NULL. */
static char *tb_build_named_prefixes(void)
{
    char *prefixes = NULL;
    (void)tb_environment_get_string(NULL, TB_BUILD_PREFIX_VARIABLE, &prefixes);
    return prefixes;
}

/* Finds the engine to link; false, said. */
static bool tb_build_find_engine(tb_build_native *native)
{
    char *const prefixes = tb_build_named_prefixes();
    const bool named = prefixes != NULL && prefixes[0] != '\0';

    tb_str_free(NULL, prefixes);
    native->package = tb_build_installed_package();
    if (native->package != NULL || named)
    {
        return true;
    }
    tb_build_error(&native->session,
                   "badger build: error: this badger is not installed, so it has no engine to "
                   "link a program with: run an installed badger, or name the directory of one "
                   "in " TB_BUILD_PREFIX_VARIABLE " [engine]\n");
    return false;
}

/* What a tree is configured with, one to a line. This badger's version is one: MSBuild
 * takes no notice of a header that changed under a user's AppData, where badger may be
 * installed, and would keep objects of an older engine's. */
static char *tb_build_configuration_key(const tb_build_native *native)
{
    const tb_build_toolchain *const toolchain = &native->session.toolchain;
    char *const prefixes = tb_build_named_prefixes();
    char *const key = tb_fmt_string(NULL, "%s\n%s\n%s\n%s\n%s\n%s\n", TB_VERSION_STRING,
                                    native->session.directory,
                                    native->package != NULL ? native->package
                                    : prefixes != NULL      ? prefixes
                                                            : "",
                                    toolchain->generator != NULL ? toolchain->generator : "",
                                    toolchain->platform != NULL ? toolchain->platform : "",
                                    toolchain->identity != NULL ? toolchain->identity : "");
    tb_str_free(NULL, prefixes);
    return key;
}

/* Configures the tree, unless it is as this build would configure it: CMake
 * itself sees a change of the project's files as it builds. False, said. */
static bool tb_build_configure(tb_build_native *native)
{
    tb_build_session *const session = &native->session;
    char *const stamp = tb_build_join(native->tree, TB_BUILD_CONFIGURED_FILE);
    char *const key = tb_build_configuration_key(native);
    size_t size = 0;
    uint8_t *const kept = tb_build_is_file(stamp) ? tb_build_read_file(stamp, &size) : NULL;
    tb_build_strings arguments = {0};
    bool configured = kept != NULL && size == tb_str_length(key) && memcmp(kept, key, size) == 0;

    if (configured)
    {
        goto done;
    }
    /* CMake refuses a tree of another generator, or of a project that moved. The
     * stamp says that the tree is badger's own to remove. */
    if (kept != NULL && !tb_build_remove_tree(native->tree))
    {
        tb_build_error(session,
                       "badger build: error: %s could not be made anew: is a program in it "
                       "running? [output]\n",
                       native->tree);
        goto done;
    }
    tb_build_strings_push(&arguments, "-S");
    tb_build_strings_push(&arguments, session->directory);
    tb_build_strings_push(&arguments, "-B");
    tb_build_strings_push(&arguments, native->tree);
    tb_build_generator_arguments(session, &arguments);
    tb_build_strings_push_owned(
        &arguments, tb_fmt_string(NULL, "-DCMAKE_BUILD_TYPE=%s", session->configuration));
    if (native->package != NULL)
    {
        tb_build_strings_push_owned(
            &arguments, tb_fmt_string(NULL, "-DTenaciousBadger_DIR:PATH=%s", native->package));
    }
    configured = tb_build_run_program(session, "preparing the build", session->toolchain.cmake,
                                      (const char *const *)arguments.items, arguments.count, NULL);
    if (configured && !tb_build_write_file(stamp, key, tb_str_length(key)))
    {
        tb_build_error(session, "badger build: error: %s could not be written [output]\n", stamp);
        configured = false;
    }
done:
    tb_build_strings_release(&arguments);
    tb_free(kept);
    tb_str_free(NULL, key);
    tb_str_free(NULL, stamp);
    return configured;
}

/* The processors there are, as text for `--parallel`. */
static char *tb_build_parallel(void)
{
    tb_system_processors processors = {0};
    tb_system_get_processors(&processors);
    return tb_fmt_string(NULL, "%zu", processors.logical_count);
}

/* Lets CMake find the files that came and went. MSBuild reads every project
 * before it builds the first, so one that CMake rewrites during a build is built
 * as it was: with Visual Studio, that is a build of its own. False, said. */
static bool tb_build_find_files(const tb_build_native *native)
{
    const tb_build_session *const session = &native->session;
    const char *const arguments[] = {"--build",  native->tree, "--config", session->configuration,
                                     "--target", "ZERO_CHECK"};

    if (session->toolchain.generator == NULL ||
        !tb_str_starts_with(session->toolchain.generator, "Visual Studio"))
    {
        return true;
    }
    return tb_build_run_program(session, "finding the project's files", session->toolchain.cmake,
                                arguments, sizeof(arguments) / sizeof(arguments[0]), NULL);
}

/* Compiles and links; false, said with what the compiler wrote. */
static bool tb_build_compile(tb_build_native *native)
{
    tb_build_session *const session = &native->session;
    char *const parallel = tb_build_parallel();
    const char *const arguments[] = {
        "--build",    native->tree, "--config",     session->configuration,
        "--parallel", parallel,     "--clean-first"};
    const size_t count = sizeof(arguments) / sizeof(arguments[0]) -
                         (tb_build_misses_headers(session, session->directory) ? 0u : 1u);
    const bool built =
        tb_build_run_program(session, "building", session->toolchain.cmake, arguments, count, NULL);
    tb_str_free(NULL, parallel);
    return built;
}

char *tb_build_native_cached(const tb_build_native *native, const char *name)
{
    char *const path = tb_build_join(native->tree, "CMakeCache.txt");
    size_t size = 0;
    char *const bytes = (char *)tb_build_read_file(path, &size);
    char *const start = tb_fmt_string(NULL, "%s:", name);
    tb_text_splitter lines =
        tb_text_split(tb_text_make(bytes, bytes != NULL ? size : 0), TB_TEXT("\n"));
    tb_text line = {0};
    char *value = NULL;

    /* Each entry is a line, NAME:TYPE=VALUE. */
    while (value == NULL && tb_text_split_next(&lines, &line))
    {
        const size_t equals = tb_text_find_char(line, 0, TB_TEXT_END, '=');
        if (equals != TB_TEXT_NOT_FOUND && tb_text_starts_with(line, tb_text_from_cstr(start)))
        {
            const tb_text rest =
                tb_text_trim(tb_text_make(line.bytes + equals + 1, line.length - equals - 1),
                             TB_TEXT_WHITESPACE);
            if (rest.length == 0)
            {
                break;
            }
            value = tb_fmt_string(NULL, "%.*s", (int)rest.length, rest.bytes);
        }
    }
    tb_str_free(NULL, start);
    tb_free(bytes);
    tb_str_free(NULL, path);
    return value;
}

/* Where badger_project() has the program written. */
static void tb_build_name_program(tb_build_native *native)
{
    tb_build_session *const session = &native->session;
    char *const name = tb_fmt_string(NULL, "bin/%s/%s%s", session->configuration,
                                     session->project.binary, tb_build_host()->executable_suffix);
    native->built = tb_build_join(native->tree, name);
    tb_str_free(NULL, name);
}

void tb_build_native_release(tb_build_native *native)
{
    tb_str_free(NULL, native->tree);
    tb_str_free(NULL, native->package);
    tb_str_free(NULL, native->built);
    tb_build_session_release(&native->session);
}

bool tb_build_native_run(tb_build_native *native, const tb_project_build_options *options)
{
    tb_build_session *const session = &native->session;

    TB_ASSERT(options != NULL && options->directory != NULL);
    native->options.directory = options->directory;
    native->options.debug = !options->release;
    native->options.verbose = options->verbose;
    native->options.console = options->console;
    native->options.color = options->color;
    tb_build_session_begin(session, &native->options);
    session->native = true;
    native->tree = tb_build_join(session->output, options->release ? "release" : "debug");
    if (!tb_build_load_project(session) || !tb_build_find_toolchain(session) ||
        !tb_build_find_engine(native))
    {
        return false;
    }
    tb_build_name_program(native);
    char *const said = tb_fmt_string(NULL, "Building %s %s (%s)\n", session->project.binary,
                                     session->project.version, session->configuration);
    tb_build_echo(session, said, tb_str_length(said));
    tb_str_free(NULL, said);
    tb_build_flush(session);
    if (!tb_build_configure(native) || !tb_build_find_files(native) || !tb_build_compile(native))
    {
        return false;
    }
    if (!tb_build_is_file(native->built))
    {
        tb_build_error(session,
                       "badger build: error: the project was built and its program is not %s: "
                       "CMakeLists.txt calls badger_project(), which writes it there [layout]\n",
                       native->built);
        return false;
    }
    return true;
}

/* Runs a program with the process's own streams, and gives its exit code;
 * TB_BUILD_EXIT_FAILURE, said, when it could not be run. */
static int tb_build_run_inherited(const tb_build_session *session, const char *program,
                                  const char *const *arguments, size_t count)
{
    tb_process_command command = TB_PROCESS_COMMAND_INIT;
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;
    int code = TB_BUILD_EXIT_FAILURE;

    command.program = program;
    command.arguments = arguments;
    command.argument_count = count;
    const tb_process_status status = tb_process_run(&command, &outcome);
    if (status == TB_PROCESS_EXITED)
    {
        code = outcome.exit_code;
    }
    else
    {
        tb_build_error(session, "badger build: error: %s: %s [toolchain]\n", program,
                       tb_process_status_name(status));
    }
    tb_process_outcome_release(&outcome);
    return code;
}

int tb_project_build(const tb_project_build_options *options, char **program)
{
    tb_build_native native = TB_ZERO;
    const bool built = tb_build_native_run(&native, options);

    if (program != NULL)
    {
        *program = built ? tb_str_dup(NULL, native.built) : NULL;
    }
    tb_build_native_release(&native);
    return built ? TB_BUILD_EXIT_SUCCESS : TB_BUILD_EXIT_FAILURE;
}

int tb_project_run(const tb_project_build_options *options, const char *const *arguments,
                   size_t argument_count)
{
    tb_build_native native = TB_ZERO;
    int code = TB_BUILD_EXIT_FAILURE;

    TB_ASSERT(arguments != NULL || argument_count == 0);
    if (tb_build_native_run(&native, options))
    {
        code = tb_build_run_inherited(&native.session, native.built, arguments, argument_count);
    }
    tb_build_native_release(&native);
    return code;
}

/* CTest, which is installed beside CMake. */
static char *tb_build_ctest(const tb_build_session *session)
{
    static const char suffix[] = "cmake.exe";
    const char *const cmake = session->toolchain.cmake;
    if (!tb_str_ends_with(cmake, suffix))
    {
        return tb_str_dup(NULL, "ctest");
    }
    char *const directory = tb_str_sub(NULL, cmake, 0, tb_str_length(cmake) - (sizeof(suffix) - 1));
    char *const ctest = tb_str_cat(NULL, directory, "ctest.exe");
    tb_str_free(NULL, directory);
    return ctest;
}

/* A pattern of CTest's that matches text and nothing else. */
static char *tb_build_literal_pattern(const char *text)
{
    tb_text_builder pattern = {0};

    tb_text_builder_init(&pattern, NULL);
    for (size_t index = 0; text[index] != '\0'; index++)
    {
        if (tb_str_find_char("\\.+*?[](){}^$|", 0, TB_STR_END, text[index]) != TB_STR_NOT_FOUND)
        {
            tb_text_builder_append_byte(&pattern, '\\');
        }
        tb_text_builder_append_byte(&pattern, text[index]);
    }
    return tb_text_builder_finish_cstr(&pattern, NULL);
}

int tb_project_test(const tb_project_build_options *options, const char *text)
{
    tb_build_native native = TB_ZERO;
    int code = TB_BUILD_EXIT_FAILURE;

    if (tb_build_native_run(&native, options))
    {
        char *const ctest = tb_build_ctest(&native.session);
        char *const parallel = tb_build_parallel();
        char *const pattern = text != NULL ? tb_build_literal_pattern(text) : NULL;
        /* A project may have no tests yet; text that no test holds is a mistake. */
        const char *const arguments[] = {"--test-dir",
                                         native.tree,
                                         "--build-config",
                                         native.session.configuration,
                                         "--output-on-failure",
                                         "--parallel",
                                         parallel,
                                         text != NULL ? "--no-tests=error" : "--no-tests=ignore",
                                         "--tests-regex",
                                         pattern};
        const size_t count = sizeof(arguments) / sizeof(arguments[0]) - (text != NULL ? 0 : 2);
        code = tb_build_run_inherited(&native.session, ctest, arguments, count) == 0
                   ? TB_BUILD_EXIT_SUCCESS
                   : TB_BUILD_EXIT_FAILURE;
        tb_str_free(NULL, pattern);
        tb_str_free(NULL, parallel);
        tb_str_free(NULL, ctest);
    }
    tb_build_native_release(&native);
    return code;
}
