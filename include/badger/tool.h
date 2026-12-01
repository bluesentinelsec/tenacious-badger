/** @file tool.h
 * @brief A command-line tool project, run: its `src/main.rb` loaded and its
 * `main(args)` called (decisions 0009 and 0010).
 *
 * A tool project is a directory with `project.json` and `src/main.rb`, which
 * defines `def main(args)`. tb_tool_run() is what `badger run` calls, and
 * what a tool's own executable calls from `main`: it loads the project,
 * grants its scripts only the features its manifest declares, calls `main`
 * with the program's arguments, and returns the exit code.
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
#include "badger/script.h"

#include <stddef.h>

/** @brief The exit code of `main` returning, or of `exit` or `exit(true)`. */
#define TB_TOOL_EXIT_SUCCESS 0

/** @brief The exit code of an exception `main` did not rescue, its backtrace
 * written to standard error; and of a project that cannot run: no or a bad
 * manifest, a feature refused, no `src/main.rb`, a syntax error, or no
 * `main`, each a diagnostic on standard error. */
#define TB_TOOL_EXIT_FAILURE 1

/** @brief Reserved for the `badger` command's errors of usage, as Go's tools
 * use 2. tb_tool_run() returns it only when a script calls `exit(2)`. */
#define TB_TOOL_EXIT_USAGE 2

/** @brief How to run a tool. Zero-initialize with #TB_TOOL_OPTIONS_INIT. */
typedef struct tb_tool_options
{
    /** Required, borrowed for the call: the project's directory, which holds
     * `project.json` and `src/main.rb`; an absolute path, as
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
} tb_tool_options;

/** @brief Options with every field at its default. */
#define TB_TOOL_OPTIONS_INIT {NULL, NULL, 0, NULL}

/**
 * @brief Run a tool project: load its manifest, grant its scripts the
 * features it declares and no others, require `src/main.rb`, and call
 * `main(args)`.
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

#endif
