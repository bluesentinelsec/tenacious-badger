/** @file tool.h
 * @brief A command-line tool project, run: its `main.rb` loaded and its
 * `main(args)` called (decisions 0009 and 0010); and its tests run.
 *
 * A tool project is a directory with `project.json`, whose `type` is
 * `tool`, and `main.rb`, which defines `def main(args)`. tb_tool_run() is
 * what `badger run` calls, and what a tool's own executable calls from
 * `main`: it loads the project, grants its scripts only the features its
 * manifest declares, calls `main` with the program's arguments, and returns
 * the exit code. tb_tool_test() is what `badger test` calls: it runs every
 * `*_test.rb` of the project. tb_tool_run_package() is what a program that
 * `badger build` made calls: it runs the same tool from its package, the
 * bytecode of its Ruby and its `data/`, compiled into the program or in a
 * file beside it.
 *
 * @code
 * int main(int count, char **values)
 * {
 *     tb_arguments arguments = TB_ARGUMENTS_INIT;
 *     if (!tb_process_get_arguments(count, values, &arguments))
 *     {
 *         return TB_TOOL_EXIT_FAILURE;
 *     }
 *     tb_tool_options options = TB_TOOL_OPTIONS_INIT;
 *     options.directory = "path/to/my-tool";
 *     options.arguments = arguments.values + 1;
 *     options.argument_count = arguments.count - 1;
 *     int code = tb_tool_run(&options);
 *     tb_process_release_arguments(&arguments);
 *     return code;
 * }
 * @endcode
 *
 * @par Threading
 * A run is stage-owned by the thread that calls it: the script state it
 * makes is that thread's, from start to end.
 */
#ifndef TB_TOOL_H
#define TB_TOOL_H

#include "badger/api.h"
#include "badger/color.h"
#include "badger/script.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief The exit code of `main` returning, or of `exit` or `exit(true)`. */
#define TB_TOOL_EXIT_SUCCESS 0

/** @brief The exit code of an exception `main` did not rescue, its backtrace
 * written to standard error; and of a project that cannot run: no or a bad
 * manifest, a type other than `tool`, a feature refused, no `main.rb`, a
 * syntax error, or no `main`, each a diagnostic on standard error. */
#define TB_TOOL_EXIT_FAILURE 1

/** @brief Reserved for the `badger` command's errors of usage, as Go's tools
 * use 2. tb_tool_run() returns it only when a script calls `exit(2)`. */
#define TB_TOOL_EXIT_USAGE 2

/** @brief How to run a tool. Zero-initialize with #TB_TOOL_OPTIONS_INIT. */
typedef struct tb_tool_options
{
    /** Required, borrowed for the call: the project's directory, which holds
     * `project.json` and `main.rb`; an absolute path, as
     * tb_project_load() takes. */
    const char *directory;
    /** `main`'s `args`, and `ARGV`: the program's arguments, without its
     * name, borrowed for the call. NULL with a count of 0 for none. */
    const char *const *arguments;
    /** Strings in `arguments`. */
    size_t argument_count;
    /** Where the console feature, and the diagnostics of the run, read and
     * write, borrowed for the call; NULL for the process's standard streams. */
    const tb_script_console *console;
    /** When the diagnostics are colored (badger/color.h): on the standard
     * streams as the policy says under it, and on a caller's console only
     * under #TB_COLOR_ALWAYS. What the program writes is never touched. */
    tb_color_when color;
} tb_tool_options;

/** @brief Options with every field at its default. */
#define TB_TOOL_OPTIONS_INIT {NULL, NULL, 0, NULL, TB_COLOR_AUTO}

/**
 * @brief Run a tool project: load its manifest, as it is checked to run,
 * check that its `type` is `tool`, grant its scripts the features it
 * declares and no others, require `main.rb`, and call `main(args)`.
 *
 * Diagnostics, for a project that cannot run, are written to the console's
 * error stream in one shape: `file:line:column: severity: message [rule]`,
 * a missing `main` among them, which names the fix. An exception that `main`
 * does not rescue is written there as Ruby writes one, with its backtrace.
 *
 * @param options Required; `options->directory` is required.
 * @return The exit code: #TB_TOOL_EXIT_SUCCESS when `main` returns; the
 * status `exit` gives, when a script calls it; or #TB_TOOL_EXIT_FAILURE.
 * @par Threading Stage-owned by the calling thread for the run.
 */
TB_API int tb_tool_run(const tb_tool_options *options);

/** @brief How to run a tool shipped as a package (badger/package.h), as
 * `badger build` makes one. Zero-initialize with #TB_TOOL_PACKAGE_OPTIONS_INIT. */
typedef struct tb_tool_package_options
{
    /** Required, borrowed for the call: the program's name, its binary such
     * as "Weather-Report", which its diagnostics begin with. */
    const char *name;
    /** The package compiled into the program, borrowed for the call; NULL
     * when it is in a file, `path`. */
    const void *bytes;
    /** Bytes of `bytes`. */
    size_t length;
    /** The package's file, an absolute UTF-8 path, borrowed for the call;
     * NULL when it is compiled in. Exactly one of `bytes` and `path` is
     * given. */
    const char *path;
    /** The key of an obfuscated package, #TB_TOOL_PACKAGE_KEY_SIZE bytes,
     * copied; NULL for one that is not obfuscated. */
    const uint8_t *key;
    /** The features its manifest declared, which the program was built
     * with: granted, and no others. Borrowed for the call; NULL with a
     * count of 0 for none. */
    const char *const *features;
    /** Names in `features`. */
    size_t feature_count;
    /** `main`'s `args`, and `ARGV`, as tb_tool_options has them. */
    const char *const *arguments;
    /** Strings in `arguments`. */
    size_t argument_count;
    /** As tb_tool_options::console. */
    const tb_script_console *console;
    /** As tb_tool_options::color. */
    tb_color_when color;
} tb_tool_package_options;

/** @brief Bytes of a package's key: TB_PACKAGE_KEY_SIZE (badger/package.h). */
#define TB_TOOL_PACKAGE_KEY_SIZE 32u

/** @brief Package options with every field at its default. */
#define TB_TOOL_PACKAGE_OPTIONS_INIT                                                               \
    {NULL, NULL, 0, NULL, NULL, NULL, 0, NULL, 0, NULL, TB_COLOR_AUTO}

/**
 * @brief Run a tool from its package: mount it at the root of a VFS, grant
 * the features given and no others, require `main`, and call `main(args)`,
 * as tb_tool_run() does for a project's directory.
 *
 * The package holds the bytecode of the tool's Ruby, `main.mrb` and the
 * rest beside the names of their sources (tb_script_compile()), and its
 * `data/`, which `Badger::Data` reads. A script requires by the source's
 * name, and a backtrace gives it, as in `badger run`.
 *
 * Diagnostics are written as tb_tool_run() writes them, beginning with the
 * program's name for a package that cannot be read: `Weather-Report: error:
 * its data, /opt/weather/Weather-Report.bpk, is missing: ship it beside the
 * program [package]`. A wrong key and a damaged package are diagnostics of
 * their own.
 * @param options Required; `name`, and `bytes` or `path`, are required.
 * @return As tb_tool_run().
 * @par Threading Stage-owned by the calling thread for the run.
 */
TB_API int tb_tool_run_package(const tb_tool_package_options *options);

/** @brief How to run a tool's tests. Zero-initialize with #TB_TOOL_TEST_OPTIONS_INIT. */
typedef struct tb_tool_test_options
{
    /** Required, borrowed for the call: the project's directory, an
     * absolute path, as tb_tool_options has it. */
    const char *directory;
    /** Borrowed for the call: run only the tests whose names hold this text,
     * as "GreetingTest" or "test_greets"; NULL or "" runs every test. */
    const char *run;
    /** Report as one JSON document on the output stream, for a program to
     * read, in place of lines for a person. */
    bool json;
    /** Where the report goes, on the output stream, and the diagnostics of
     * a project that cannot run, on the error stream; borrowed for the
     * call; NULL for the process's standard streams. */
    const tb_script_console *console;
    /** When the report and the diagnostics are colored, as
     * tb_tool_options::color says: a person's report has PASS green, FAIL
     * red and ERROR yellow. JSON is never colored. */
    tb_color_when color;
} tb_tool_test_options;

/** @brief Test options with every field at its default. */
#define TB_TOOL_TEST_OPTIONS_INIT {NULL, NULL, false, NULL, TB_COLOR_AUTO}

/**
 * @brief Run a tool project's tests, as `go test` runs a package's: every
 * `*_test.rb` under its directory, at any depth (decision 0011), each in a
 * script state of its own, granted the features the manifest declares and
 * no others, with `Badger::Test` defined (badger/script.h).
 *
 * The project is opened as tb_tool_run() opens it, and the same
 * diagnostics say why one cannot run. A directory whose name begins with
 * "." or "_", and `out`, are not searched. Each test runs with the console
 * captured: what it writes is reported with it. A file that cannot be
 * required, or raises as it loads, is reported as an error of its own.
 *
 * For a person, the report is a line for each test, `PASS`, `FAIL` or
 * `ERROR`, its file and its name; under one that did not pass, where and
 * why, and what it wrote; then a summary. docs/tools.md has the JSON.
 * @param options Required; `options->directory` is required.
 * @return #TB_TOOL_EXIT_SUCCESS when every test run passed, none failing to
 * load, and when there are none; #TB_TOOL_EXIT_FAILURE otherwise, and for a
 * project that cannot run.
 * @par Threading Stage-owned by the calling thread for the run.
 */
TB_API int tb_tool_test(const tb_tool_test_options *options);

#endif
