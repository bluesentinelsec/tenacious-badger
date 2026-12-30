/** @file project_build.h
 * @brief A project in C built, run, tested and packaged: what `badger build`,
 * `badger run`, `badger test` and `badger package` do in one (decision 0056,
 * docs/projects.md).
 *
 * The project's own `CMakeLists.txt` is what is built, by CMake and the
 * machine's C compiler, against the engine that is installed with this
 * badger. An IDE that opens the project builds the same program.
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
} tb_project_build_options;

/** @brief Options with every field at its default. */
#define TB_PROJECT_BUILD_OPTIONS_INIT {NULL, false, false, NULL, TB_COLOR_AUTO}

/**
 * @brief Build a project's program and its tests.
 *
 * The manifest is checked first, then the toolchain: a C compiler, and CMake
 * 3.25 or later. A missing one is a diagnostic that says what to install. An
 * error of the compiler's is shown as the compiler wrote it.
 *
 * The engine is the one that came with the running program, installed or in an
 * export, found from where its executable is. A badger with none uses the one that
 * `CMAKE_PREFIX_PATH`, in the environment, leads CMake to.
 *
 * @param options Required; `options->directory` is required.
 * @param[out] program Optional: receives the path of the program that was built,
 * absolute, owned by the caller, who releases it with tb_str_free(); NULL when
 * the build failed.
 * @return #TB_BUILD_EXIT_SUCCESS, or #TB_BUILD_EXIT_FAILURE, said.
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

/**
 * @brief Build a project, then run its tests: every `*_test.c` under `src/`.
 *
 * Each case runs in a process of its own, by CTest, which reports on the
 * process's own standard output.
 *
 * @param options Required; `options->directory` is required.
 * @param text Runs only the tests whose names, `suite.case`, hold this text; NULL
 * for every one.
 * @return #TB_BUILD_EXIT_SUCCESS when every test passed, or the project has none;
 * #TB_BUILD_EXIT_FAILURE when one failed, when none holds `text`, or when the
 * project was not built, said.
 * @par Threading Stage-owned by the calling thread until the tests end.
 */
TB_API int tb_project_test(const tb_project_build_options *options, const char *text);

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
} tb_project_package_options;

/** @brief Options with every field at its default. */
#define TB_PROJECT_PACKAGE_OPTIONS_INIT {NULL, false, false, NULL, TB_COLOR_AUTO}

/**
 * @brief Package a project's program for people to download and run on systems like
 * this one.
 *
 * The program is built for release, and what the project's `CMakeLists.txt`
 * installs, with CMake's install(), goes with it. In `out/dist` are then a folder
 * named `<binary>-<version>-<target>`, an archive of it, the archive's SHA-256, and a
 * JSON file that describes both. The folder has the program, `LICENSE`, `NOTICES` with
 * the licenses of what the engine carries, and `README.txt`. An app has what its
 * system's desktop reads: on macOS it is a bundle, `Name.app`, and on Linux it comes with
 * a desktop entry, AppStream metadata and an icon; on Windows these are in the
 * program. It is signed on Windows with a certificate made for this user, and ad hoc
 * on macOS (docs/projects.md says how to sign it otherwise).
 *
 * The archive is then unpacked, and its program is run with `--version`, which
 * must write the project's version and exit 0. A library the program needs that is
 * no part of the system, and does not ship with it, is a warning. A package that fails
 * is not left behind.
 *
 * @param options Required; `options->directory` is required.
 * @param[out] archive Optional: receives the archive's path, absolute, owned by the
 * caller, who releases it with tb_str_free(); NULL when it failed.
 * @return #TB_BUILD_EXIT_SUCCESS, or #TB_BUILD_EXIT_FAILURE, said.
 * @par Threading Stage-owned by the calling thread until it returns.
 */
TB_API int tb_project_package(const tb_project_package_options *options, char **archive);

#endif
