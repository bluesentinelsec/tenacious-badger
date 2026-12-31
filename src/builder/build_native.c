/* A project in C built, run and tested (badger/project_build.h): CMake run on
 * the project's own CMakeLists.txt, with the compiler the host adapter finds
 * and the engine that the project or the caller names (build_engine.c). */
#include "build_native.h"

#include "badger/assert.h"
#include "badger/engine_version.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/process.h"
#include "badger/project_build.h"
#include "badger/str.h"
#include "badger/system.h"
#include "badger/text.h"
#include "badger/text_builder.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

/* What a tree was configured with: one configured otherwise is made anew. */
#define TB_BUILD_CONFIGURED_FILE "badger-configured.txt"
/* What it was told of the project's files, and the key they are obfuscated with. */
#define TB_BUILD_FILES_FILE "badger-files.txt"
#define TB_BUILD_KEY_FILE "package.key"
/* How many digits of a directory's hash, or of a commit, name the tree that is built with
 * the engine there. Two that share them take turns: the tree is made anew. */
#define TB_BUILD_TREE_DIGITS 4
#define TB_BUILD_COMMIT_DIGITS 8

/* What a tree is configured with, one to a line. The engine's own version is one: MSBuild
 * takes no notice of a header that changed under a user's AppData, and would keep
 * objects of an older engine's. */
static char *tb_build_configuration_key(const tb_build_native *native)
{
    const tb_build_toolchain *const toolchain = &native->session.toolchain;
    char *const identity = tb_build_engine_identity(native);
    char *const key =
        tb_fmt_string(NULL, "%s\n%s\n%s\n%s\n%s\n%s\n", native->session.directory, native->engine,
                      identity, toolchain->generator != NULL ? toolchain->generator : "",
                      toolchain->platform != NULL ? toolchain->platform : "",
                      toolchain->identity != NULL ? toolchain->identity : "");
    tb_str_free(NULL, identity);
    return key;
}

/* Whether anything says how the project's files are to ship. */
static bool tb_build_says_files(const tb_build_files *files)
{
    return files->data != TB_BUILD_DATA_DEFAULT || files->obfuscate || files->key_file != NULL ||
           files->password != NULL || files->password_file != NULL || files->random_key;
}

/* Whether the program is to read the project's files where they are. */
static bool tb_build_is_live(const tb_build_native *native)
{
    const tb_build_options *const options = native->session.options;
    return options->debug && !native->packages && !tb_build_says_files(&options->files);
}

/* Decides where the project's files are to be, and by which key; a build that reads them live
 * needs neither, and makes no key. False, said, where they cannot ship as is asked. */
static bool tb_build_decide_files(tb_build_native *native)
{
    tb_build_session *const session = &native->session;
    if (tb_build_is_live(native))
    {
        session->obfuscate = false;
        session->project.data = TB_BUILD_DATA_EMBED;
        return true;
    }
    const int resolved = tb_build_resolve_key(session);
    if (resolved != TB_BUILD_EXIT_SUCCESS)
    {
        native->failure = resolved;
        return false;
    }
    if (session->project.data == TB_BUILD_DATA_ARCHIVE && tb_build_is_library(&session->project))
    {
        tb_build_error(session,
                       "project.json:1:1: error: a library has its files inside it, being loaded "
                       "from wherever its user puts it: \"data\" under \"build\" is \"embed\" "
                       "[data]\n");
        return false;
    }
    return true;
}

/* Puts the key where the tree reads it, before it is made or built. False, said. */
static bool tb_build_place_key(tb_build_native *native)
{
    tb_build_session *const session = &native->session;
    if (!session->obfuscate)
    {
        return true;
    }
    char *const path = tb_build_join(session->work, TB_BUILD_KEY_FILE);
    const bool placed =
        tb_build_make_directories(session->work) && tb_build_write_key(session, path);
    tb_str_free(NULL, path);
    return placed;
}

/* What the tree is told of the project's files, which can be told anew without making it so. */
static void tb_build_files_arguments(const tb_build_native *native, tb_build_strings *arguments)
{
    const tb_build_session *const session = &native->session;
    const bool archive = session->project.data == TB_BUILD_DATA_ARCHIVE;
    char *const key = session->obfuscate ? tb_build_join(session->work, TB_BUILD_KEY_FILE)
                                         : tb_str_dup(NULL, "");

    tb_build_strings_push(arguments, tb_build_is_live(native) ? "-DBADGER_LIVE_FILES=ON"
                                                              : "-DBADGER_LIVE_FILES=OFF");
    tb_build_strings_push(arguments, archive ? "-DBADGER_DATA=archive" : "-DBADGER_DATA=embed");
    tb_build_strings_push(arguments,
                          session->obfuscate ? "-DBADGER_OBFUSCATE=ON" : "-DBADGER_OBFUSCATE=OFF");
    tb_build_strings_push_owned(arguments,
                                tb_fmt_string(NULL, "-DBADGER_PACKAGE_KEY_FILE:STRING=%s", key));
    tb_str_free(NULL, key);
}

/* What the tree was told, or is to be, as one text. The caller frees. */
static char *tb_build_files_text(const tb_build_native *native)
{
    tb_build_strings arguments = {0};
    tb_build_files_arguments(native, &arguments);
    char *const text =
        tb_str_join(NULL, (const char *const *)arguments.items, arguments.count, "\n");
    tb_build_strings_release(&arguments);
    return text;
}

/* Keeps what the tree was told. False, said. */
static bool tb_build_keep_files(const tb_build_native *native)
{
    char *const path = tb_build_join(native->tree, TB_BUILD_FILES_FILE);
    char *const text = tb_build_files_text(native);
    const bool kept = tb_build_write_file(path, text, tb_str_length(text));
    if (!kept)
    {
        tb_build_error(&native->session,
                       "badger build: error: %s could not be written [output]\n", path);
    }
    tb_str_free(NULL, text);
    tb_str_free(NULL, path);
    return kept;
}

/* Tells a tree that is made how the project's files ship now, unless it was told. False,
 * said. */
static bool tb_build_configure_files(const tb_build_native *native)
{
    const tb_build_session *const session = &native->session;
    char *const path = tb_build_join(native->tree, TB_BUILD_FILES_FILE);
    char *const text = tb_build_files_text(native);
    size_t size = 0;
    uint8_t *const kept = tb_build_is_file(path) ? tb_build_read_file(path, &size) : NULL;
    bool told = kept != NULL && size == tb_str_length(text) && memcmp(kept, text, size) == 0;

    if (!told)
    {
        tb_build_strings arguments = {0};
        tb_build_files_arguments(native, &arguments);
        tb_build_strings_push(&arguments, native->tree);
        told = tb_build_run_program(session, "preparing the build", session->toolchain.cmake,
                                    (const char *const *)arguments.items, arguments.count, NULL) &&
               tb_build_keep_files(native);
        tb_build_strings_release(&arguments);
    }
    tb_free(kept);
    tb_str_free(NULL, text);
    tb_str_free(NULL, path);
    return told;
}

/* Configures the tree, unless it is as this build would configure it: CMake
 * itself sees a change of the project's files as it builds. False, said. */
static bool tb_build_configure(tb_build_native *native)
{
    tb_build_session *const session = &native->session;
    char *const stamp = tb_build_join(native->tree, TB_BUILD_CONFIGURED_FILE);
    char *key = tb_build_configuration_key(native);
    size_t size = 0;
    uint8_t *const kept = tb_build_is_file(stamp) ? tb_build_read_file(stamp, &size) : NULL;
    tb_build_strings arguments = {0};
    bool configured = kept != NULL && size == tb_str_length(key) && memcmp(kept, key, size) == 0;

    if (configured)
    {
        configured = tb_build_configure_files(native);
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
    tb_build_files_arguments(native, &arguments);
    tb_build_strings_push_owned(
        &arguments, tb_fmt_string(NULL, "-DCMAKE_BUILD_TYPE=%s", session->configuration));
    if (native->engine_is_other)
    {
        tb_build_strings_push_owned(
            &arguments, tb_fmt_string(NULL, "-DBADGER_ENGINE:STRING=%s", native->engine));
    }
    if (!native->engine_is_directory && !tb_build_is_directory(session->sdk))
    {
        char *const said = tb_fmt_string(
            NULL, "Fetching badger %s, to compile it with the project\n", native->engine);
        tb_build_echo(session, said, tb_str_length(said));
        tb_str_free(NULL, said);
        tb_build_flush(session);
    }
    configured = tb_build_run_program(session, "preparing the build", session->toolchain.cmake,
                                      (const char *const *)arguments.items, arguments.count, NULL);
    /* Fetched by now, the engine says which it is. */
    tb_str_free(NULL, key);
    key = tb_build_configuration_key(native);
    configured = configured && tb_build_keep_files(native);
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

/* Removes the project's own objects, so that they are compiled again whatever MSBuild
 * makes of their headers. The engine's are kept: what was fetched does not change. */
static void tb_build_forget_objects(const tb_build_native *native)
{
    static const char *const targets[] = {"program.dir", "program_code.dir", "program_tests.dir",
                                          "library.dir", "library_code.dir", "library_tests.dir"};

    for (size_t index = 0; index < sizeof(targets) / sizeof(targets[0]); index++)
    {
        char *const objects = tb_build_join(native->tree, targets[index]);
        (void)tb_build_remove_tree(objects);
        tb_str_free(NULL, objects);
    }
}

/* Compiles and links; false, said with what the compiler wrote. */
static bool tb_build_compile(tb_build_native *native)
{
    tb_build_session *const session = &native->session;
    char *const parallel = tb_build_parallel();
    const char *const arguments[] = {
        "--build",    native->tree, "--config",     session->configuration,
        "--parallel", parallel,     "--clean-first"};
    const bool all = native->engine_is_directory && tb_build_misses_headers(session, session->sdk);
    const size_t count = sizeof(arguments) / sizeof(arguments[0]) - (all ? 0u : 1u);

    if (!all && tb_build_misses_headers(session, session->directory))
    {
        tb_build_forget_objects(native);
    }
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

/* Where CMake builds. Another engine than the project's has trees of its own, so that a
 * build with it leaves the project's as they were. Their names are short: Windows' tools
 * take paths of 260 characters at most, and what CMake adds to one is long. */
static void tb_build_name_tree(tb_build_native *native)
{
    const tb_build_session *const session = &native->session;
    const char *const configuration = session->options->debug ? "debug" : "release";
    char digits[65] = {0};
    char *name = NULL;

    if (!native->engine_is_other)
    {
        native->tree = tb_build_join(session->output, configuration);
        return;
    }
    if (native->engine_is_directory)
    {
        tb_build_sha256_hex(native->engine, tb_str_length(native->engine), digits);
        name = tb_fmt_string(NULL, "%s-%.*s", configuration, TB_BUILD_TREE_DIGITS, digits);
    }
    else if (tb_engine_version_read(native->engine) == TB_ENGINE_VERSION_COMMIT)
    {
        name =
            tb_fmt_string(NULL, "%s-%.*s", configuration, TB_BUILD_COMMIT_DIGITS, native->engine);
    }
    else
    {
        name = tb_fmt_string(NULL, "%s-%s", configuration, native->engine);
    }
    native->tree = tb_build_join(session->output, name);
    tb_str_free(NULL, name);
}

/* Where badger_project() has the program, or the library, written. */
static void tb_build_name_program(tb_build_native *native)
{
    tb_build_session *const session = &native->session;
    char *const product = tb_build_product_name(&session->project);
    char *const name = tb_fmt_string(NULL, "bin/%s/%s", session->configuration, product);
    native->built = tb_build_join(native->tree, name);
    tb_str_free(NULL, product);
    tb_str_free(NULL, name);
}

void tb_build_native_release(tb_build_native *native)
{
    tb_str_free(NULL, native->tree);
    tb_str_free(NULL, native->engine);
    tb_str_free(NULL, native->built);
    tb_build_session_release(&native->session);
}

/* That there is a program to run. False, said. */
static bool tb_build_check_runs(const tb_build_session *session)
{
    if (tb_build_is_library(&session->project))
    {
        tb_build_error(session,
                       "project.json:1:1: error: a library is run by the programs that link it: "
                       "badger test runs its tests, and badger package makes what those programs "
                       "need [library]\n");
        return false;
    }
    return true;
}

bool tb_build_native_run(tb_build_native *native, const tb_project_build_options *options)
{
    tb_build_session *const session = &native->session;

    TB_ASSERT(options != NULL && options->directory != NULL);
    native->failure = TB_BUILD_EXIT_FAILURE;
    native->options.directory = options->directory;
    native->options.debug = !options->release;
    native->options.verbose = options->verbose;
    native->options.console = options->console;
    native->options.color = options->color;
    native->options.files = options->files;
    tb_build_session_begin(session, &native->options);
    session->native = true;
    if (!tb_build_load_project(session) || (native->runs && !tb_build_check_runs(session)) ||
        !tb_build_decide_files(native) || !tb_build_choose_engine(native, options->engine) ||
        !tb_build_find_toolchain(session))
    {
        return false;
    }
    tb_build_name_tree(native);
    tb_build_name_program(native);
    char *const said = tb_fmt_string(NULL, "Building %s %s (%s)\n", session->project.binary,
                                     session->project.version, session->configuration);
    tb_build_echo(session, said, tb_str_length(said));
    tb_str_free(NULL, said);
    tb_build_flush(session);
    if (!tb_build_place_key(native) || !tb_build_configure(native) ||
        !tb_build_find_files(native) || !tb_build_compile(native))
    {
        return false;
    }
    if (!tb_build_is_file(native->built))
    {
        tb_build_error(session,
                       "badger build: error: the project was built, and what it makes is not %s: "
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
    const int code = built ? TB_BUILD_EXIT_SUCCESS : native.failure;

    if (program != NULL)
    {
        *program = built ? tb_str_dup(NULL, native.built) : NULL;
    }
    tb_build_native_release(&native);
    return code;
}

int tb_project_run(const tb_project_build_options *options, const char *const *arguments,
                   size_t argument_count)
{
    tb_build_native native = TB_ZERO;
    int code = TB_BUILD_EXIT_FAILURE;

    TB_ASSERT(arguments != NULL || argument_count == 0);
    native.runs = true;
    if (tb_build_native_run(&native, options))
    {
        code = tb_build_run_inherited(&native.session, native.built, arguments, argument_count);
    }
    else
    {
        code = native.failure;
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
    else
    {
        code = native.failure;
    }
    tb_build_native_release(&native);
    return code;
}
