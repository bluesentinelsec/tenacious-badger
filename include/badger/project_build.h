/** @file project_build.h
 * @brief A project in C built, run, tested and packaged: what `badger build`,
 * `badger run`, `badger test`, `badger package` and `badger upgrade` do in one
 * (decisions 0056 and 0059, docs/projects.md).
 *
 * The project's own `CMakeLists.txt` is what is built, by CMake and the
 * machine's C compiler. It fetches the engine that the project's manifest names,
 * and compiles it with the project: none has to be installed. An IDE that opens
 * the project builds the same program.
 *
 * @code
 * tb_project_build_options options = TB_PROJECT_BUILD_OPTIONS_INIT;
 * char *program = NULL;
 * options.directory = "/home/me/star-road";              // absolute
 * if (tb_project_build(&options, &program) == TB_BUILD_EXIT_SUCCESS)
 * {
 *     tb_fmt_print("%s\n", program);                     // where the program is
 *     tb_str_free(NULL, program);
 * }
 * @endcode
 *
 * What is built goes in `out/debug` or `out/release` of the project, each kept
 * from build to build, so that only what changed is compiled again.
 *
 * This is the productivity layer. Under it are CMake itself, which builds a
 * project with no badger command, and tb_process_run() (badger/process.h). A
 * tool in Ruby is run and tested by badger/tool.h, and shipped by
 * badger/build.h.
 *
 * @par Threading
 * A build is stage-owned by the thread that calls it, and runs other
 * programs as it goes. Two builds at once of one project, in one
 * configuration, are not supported.
 */
#ifndef TB_PROJECT_BUILD_H
#define TB_PROJECT_BUILD_H

#include "badger/api.h"
#include "badger/build.h"
#include "badger/color.h"
#include "badger/script.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief What to build, and how. Zero-initialize with #TB_PROJECT_BUILD_OPTIONS_INIT. */
typedef struct tb_project_build_options
{
    /** Required, borrowed for the call: the project's directory, absolute. */
    const char *directory;
    /** An optimized build, as is shipped, in place of one to debug. */
    bool release;
    /** Write what each step runs, and all that CMake and the compiler write. */
    bool verbose;
    /** Where diagnostics go, and what the build says of itself, both on its
     * error stream; borrowed; NULL for the process's standard streams. What
     * the project's program and its tests write goes to the process's own. */
    const tb_script_console *console;
    /** When the diagnostics are colored, as tb_build_options::color says. */
    tb_color_when color;
    /** The engine to build with, borrowed for the call: `latest`, a release such as
     * `0.14.0`, a commit, or a directory, from the project's, that has the engine's
     * source or an installed one; NULL for the one the environment's `BADGER_ENGINE`
     * names, or else the project's own. A build with another engine than the project's
     * goes in a directory of its own, such as `out/debug-0.14.0`, and leaves the
     * project's builds as they were. */
    const char *engine;
    /** How the files of the project's `build.directories` ship with it. Unless something here
     * says how, a build to debug has none of them: its program reads the directories
     * themselves, so that a file that changes is seen without a build. The program is the
     * same for either (tb_vfs_mount_carried(), badger/vfs.h). */
    tb_build_files files;
} tb_project_build_options;

/** @brief Options with every field at its default. */
#define TB_PROJECT_BUILD_OPTIONS_INIT                                                              \
    {NULL, false, false, NULL, TB_COLOR_AUTO, NULL, TB_BUILD_FILES_INIT}

/**
 * @brief Build a project's program and its tests.
 *
 * The manifest is checked first, then the toolchain: a C compiler, and CMake
 * 3.25 or later. A missing one is a diagnostic that says what to install. An
 * error of the compiler's is shown as the compiler wrote it.
 *
 * The engine is fetched once, into `.badger/engine` of the project, which takes a
 * network; builds after that take none, and have the same engine until it is moved to
 * another.
 *
 * @param options Required; `options->directory` is required.
 * @param[out] program Optional: receives the path of the program that was built,
 * absolute, owned by the caller, who releases it with tb_str_free(); NULL when
 * the build failed.
 * @return #TB_BUILD_EXIT_SUCCESS; or, said, #TB_BUILD_EXIT_USAGE for more than one key, or
 * #TB_BUILD_EXIT_FAILURE for anything else.
 * @par Threading Stage-owned by the calling thread for the build.
 */
TB_API int tb_project_build(const tb_project_build_options *options, char **program);

/**
 * @brief Build a project, then run its program and wait for it to end, so that
 * no program older than its source is run.
 *
 * The program has the process's own standard streams, environment and current
 * directory.
 *
 * @param options Required; `options->directory` is required.
 * @param arguments The program's arguments, after its own name, borrowed for the
 * call; NULL with a count of 0.
 * @param argument_count Number of `arguments`.
 * @return The program's exit code; or #TB_BUILD_EXIT_FAILURE, said, when it was
 * not built or could not be started.
 * @par Threading Stage-owned by the calling thread until the program ends.
 */
TB_API int tb_project_run(const tb_project_build_options *options, const char *const *arguments,
                          size_t argument_count);

/** @brief Which of a project's tests to run, and how. Zero-initialize with
 * #TB_PROJECT_TEST_OPTIONS_INIT, which runs every one. A test's name is `suite.case`. */
typedef struct tb_project_test_options
{
    /** Only the tests whose names hold this text; NULL for every one. Borrowed, as all the
     * text here is. */
    const char *run;
    /** `run` is the whole name of a test. Not read without `run`. */
    bool exact;
    /** Leave out the tests whose names hold this text; NULL for none. */
    const char *skip;
    /** Only the tests that failed when they last ran. `run` and `skip` are
     * then not read. */
    bool failed;
    /** Write the names of the tests that would run, one to a line on the console's output, and
     * run none. */
    bool list;
    /** Start no more tests once one has failed. */
    bool fail_fast;
    /** Run each test as many times as this, or until it fails, to find one that fails now and
     * then; 0 is once. */
    uint32_t repeat;
    /** How many tests run at once; 0 for as many as the machine has processors. */
    uint32_t jobs;
    /** Write a report here too, in JUnit's XML, which CI systems and editors read; from the
     * project's directory, unless absolute. NULL for none. */
    const char *junit;
} tb_project_test_options;

/** @brief Every test, once. */
#define TB_PROJECT_TEST_OPTIONS_INIT {NULL, false, NULL, false, false, false, 0, 0, NULL}

/**
 * @brief Build a project, then run its tests: every `*_test.c` under `src/`.
 *
 * Each case runs in a process of its own, by CTest, which reports on the
 * process's own standard output, with all that a test wrote where the build is verbose, and
 * what a failing one wrote in any case.
 *
 * @param options Required; `options->directory` is required.
 * @param tests Which tests, and how; NULL for every one, once.
 * @return #TB_BUILD_EXIT_SUCCESS when every test that ran passed, or the project has none, or
 * none failed last; #TB_BUILD_EXIT_FAILURE when one failed, when `run` or `skip` leaves none, or
 * when the project was not built, said.
 * @par Threading Stage-owned by the calling thread until the tests end.
 */
TB_API int tb_project_test(const tb_project_build_options *options,
                           const tb_project_test_options *tests);

/**
 * @brief Move a project to another engine than the one it is built with: what its
 * manifest's `engine` names.
 *
 * With no engine named, one that says `latest` has the newest release fetched again by
 * its next build, and one that names a release is moved to the newest, in its manifest.
 * A project already there is left as it is. What was fetched of the engine it leaves is
 * removed. It takes a network, except to name a directory.
 *
 * It is the manifest that changes, and not the running program. A build with another
 * engine that leaves the project as it is has tb_project_build_options::engine.
 *
 * @param options Required; `options->directory` is required. `options->engine` is what
 * to move to, as a manifest names it: `latest`, a release, a commit, or a directory that
 * begins with `./` or `../`; NULL for the newest. `options->release` is not read, nor is
 * the environment's `BADGER_ENGINE`.
 * @return #TB_BUILD_EXIT_SUCCESS; or #TB_BUILD_EXIT_FAILURE, said, for an engine that is
 * not there, and with the project as it was; for a file that could not be written; and
 * for a project whose engine is a commit or a directory, which has no newest.
 * @par Threading Stage-owned by the calling thread until it returns.
 */
TB_API int tb_project_upgrade(const tb_project_build_options *options);

/** @brief What to package, and how. Zero-initialize with
 * #TB_PROJECT_PACKAGE_OPTIONS_INIT. */
typedef struct tb_project_package_options
{
    /** Required, borrowed for the call: the project's directory, absolute. */
    const char *directory;
    /** Package a program without unpacking and running it: one that does not
     * answer `--version`. */
    bool no_check;
    /** Write what each step runs, and all that it writes. */
    bool verbose;
    /** As tb_project_build_options::console. */
    const tb_script_console *console;
    /** When the diagnostics are colored, as tb_build_options::color says. */
    tb_color_when color;
    /** As tb_project_build_options::engine. */
    const char *engine;
    /** Package the debug build, with what a debugger reads: for a tester, or to find what
     * goes wrong on another machine. Otherwise the release build, which has none of it. */
    bool debug;
    /** How the project's files ship: as its manifest says, unless this does. A package has
     * them with it in a debug build too. */
    tb_build_files files;
} tb_project_package_options;

/** @brief Options with every field at its default. */
#define TB_PROJECT_PACKAGE_OPTIONS_INIT                                                            \
    {NULL, false, false, NULL, TB_COLOR_AUTO, NULL, false, TB_BUILD_FILES_INIT}

/**
 * @brief Package a project's program for people to download and run on systems like
 * this one.
 *
 * The program is built for release, stripped of symbols, and what the project's `CMakeLists.txt`
 * installs, with CMake's install(), goes with it. In `out/dist` are then a folder
 * named `<binary>-<version>-<target>`, an archive of it, the archive's SHA-256, and a
 * JSON file that describes both. With `options->debug` it is the debug build, `-debug`
 * ends its name, and its symbols go with it: `<binary>.pdb` on Windows, `<binary>.dSYM` on
 * macOS, and in the program on Linux. The folder has the program, `LICENSE`, `NOTICES` with
 * the licenses of what the engine carries, and `README.txt`. An app has what its
 * system's desktop reads: on macOS it is a bundle, `Name.app`, and on Linux it comes with
 * a desktop entry, AppStream metadata and an icon; on Windows these are in the
 * program. It is signed on Windows with a certificate made for this user, and ad hoc
 * on macOS (docs/projects.md says how to sign it otherwise).
 *
 * The archive is then unpacked, and its program is run with `--version`, which
 * must write the project's version and exit 0. A library the program needs that is
 * no part of the system, and does not ship with it, is a warning. A release program with
 * symbols in it is an error. A package that fails
 * is not left behind.
 *
 * @param options Required; `options->directory` is required.
 * @param[out] archive Optional: receives the archive's path, absolute, owned by the
 * caller, who releases it with tb_str_free(); NULL when it failed.
 * @return #TB_BUILD_EXIT_SUCCESS; or, said, #TB_BUILD_EXIT_USAGE for more than one key, or
 * #TB_BUILD_EXIT_FAILURE for anything else.
 * @par Threading Stage-owned by the calling thread until it returns.
 */
TB_API int tb_project_package(const tb_project_package_options *options, char **archive);

#endif
