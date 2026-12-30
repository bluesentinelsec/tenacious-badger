/** @file process.h
 * @brief The running process: its command-line arguments, as UTF-8; its
 * standard streams, read and written; where its standard output and
 * standard error go; its working directory; and the other programs it runs.
 *
 * Text in the engine is UTF-8. On Windows the C runtime gives `main` its
 * arguments in the system's ANSI code page, where a name outside that code
 * page arrives as question marks; tb_process_get_arguments() reads them
 * again from the system, as UTF-16, and converts them. Linux and macOS give
 * `main` the bytes the program was started with, which are passed on as
 * they are: a file name there need not be UTF-8. Implementations are
 * build-selected.
 *
 * @code
 * int main(int count, char **values)
 * {
 *     tb_arguments arguments = TB_ARGUMENTS_INIT;
 *     if (!tb_process_get_arguments(count, values, &arguments))
 *     {
 *         return EXIT_FAILURE;
 *     }
 *     ...arguments.values[0] to arguments.values[arguments.count - 1]...
 *     tb_process_release_arguments(&arguments);
 * }
 * @endcode
 *
 * @par Threading
 * Thread-safe; each call fills its own arguments.
 */
#ifndef TB_PROCESS_H
#define TB_PROCESS_H

#include "badger/api.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief The arguments of the process. Zero-initialize with
 * #TB_ARGUMENTS_INIT; release with tb_process_release_arguments(). */
typedef struct tb_arguments
{
    size_t count; /**< Number of `values`; at least one, the program. */
    /** The arguments, the program first, each terminated; valid until the
     * arguments are released. */
    const char *const *values;
    void *storage; /**< Private: memory the values live in, or NULL. */
} tb_arguments;

/** @brief Arguments before tb_process_get_arguments(). */
#define TB_ARGUMENTS_INIT {0, NULL, NULL}

/**
 * @brief Get the process's command-line arguments as UTF-8.
 *
 * @param count `main`'s first parameter; at least 1, on every platform.
 * Linux and macOS use it and `values`. Windows reads the command line from
 * the system instead, as SDL_main does, because `main` is given its
 * arguments there in the ANSI code page and not in UTF-8; it splits the
 * line with CommandLineToArgvW, whose rules for quotes and backslashes are
 * the C runtime's in all but rare cases.
 * @param values `main`'s second parameter; required on every platform. On
 * Linux and macOS the arguments returned are these, and stay valid as long
 * as they do.
 * @param[out] arguments Required, as #TB_ARGUMENTS_INIT; filled on success,
 * left so on failure.
 * @return Whether the arguments were got. false only when the system is out
 * of memory or cannot give the command line.
 * @par Threading Thread-safe.
 */
TB_API bool tb_process_get_arguments(int count, char **values, tb_arguments *arguments);

/**
 * @brief Release what tb_process_get_arguments() made, and zero the
 * arguments.
 * @param arguments Required; zero arguments are accepted.
 * @par Threading Must not race any use of the arguments.
 */
TB_API void tb_process_release_arguments(tb_arguments *arguments);

/**
 * @brief Send the process's standard output and standard error to a file,
 * for the rest of its life.
 *
 * Programs write their log to standard error and their results to standard
 * output, and where nothing reads them they are lost: a game started from a
 * launcher, or run under Proton, has neither. This makes or empties the file
 * at `path` and makes both streams write to it, in the order they are
 * written: the C runtime's `stdout` and `stderr`, which tb_fmt_print(),
 * tb_fmt_print_error() and the default logger write to, and the system's own
 * (file descriptors 1 and 2, or the standard handles on Windows), which a
 * crash report writes to. Neither stream is buffered from
 * then on, so the file holds every line written before a crash.
 *
 * @param path The file, as UTF-8; required. Its directory must exist. The
 * file is shared for reading, so another program can follow it as it grows.
 * @return Whether the streams now write to the file. On false the file could
 * not be made, or the streams could not be moved to it, and both still write
 * where they did.
 * @par Threading
 * Call it once, early in `main`, before the program writes to either stream
 * and before it starts other threads: the C standard lets a stream's
 * buffering change only before it is first used.
 */
TB_API bool tb_process_write_output_to(const char *path);

/** @brief A standard stream the process writes to. */
typedef enum tb_process_stream
{
    TB_PROCESS_OUTPUT, /**< Standard output: a program's results. */
    TB_PROCESS_ERROR,  /**< Standard error: its diagnostics. */
} tb_process_stream;

/**
 * @brief Write bytes of UTF-8 to standard output or standard error.
 *
 * They go to the system's stream at once, unbuffered: what tb_fmt_print()
 * and tb_fmt_print_error() hold in the C runtime is not written first, so a
 * caller that writes both calls tb_fmt_flush() before this, to keep their
 * order. Where the stream is a Windows console, the text is written as
 * UTF-16, so the console shows it whatever its code page. A process with no
 * such stream, as one started detached, writes nowhere, and succeeds.
 *
 * @param stream Which. @param bytes Required unless `length` is 0.
 * @param length Bytes to write.
 * @return Whether every byte was written.
 * @par Threading Thread-safe; writes of one stream from several threads may
 * interleave.
 */
TB_API bool tb_process_write(tb_process_stream stream, const void *bytes, size_t length);

/**
 * @brief Read bytes of standard input, as many as there are, up to `capacity`,
 * waiting for at least one.
 *
 * Where standard input is a Windows console, what was typed is read as
 * UTF-16 and given as UTF-8, a line ending as "
", and Ctrl+Z at the start
 * of a line ends the input. Elsewhere the bytes are given as they come.
 *
 * @param bytes Required. @param capacity Bytes `bytes` holds; at least 8.
 * @param[out] length Required: bytes read; 0 at the end of the input.
 * @return false when the input could not be read; `length` is then 0.
 * @par Threading One thread reads standard input at a time.
 */
TB_API bool tb_process_read_input(void *bytes, size_t capacity, size_t *length);
/* -------------------------------------------------------------------------
 * The working directory.
 * ------------------------------------------------------------------------- */

/**
 * @brief The process's current working directory, as an absolute path in
 * UTF-8.
 *
 * On Windows the path uses backslashes, as GetCurrentDirectoryW gives it;
 * on Linux and macOS it is the bytes getcwd gives.
 *
 * @param buffer Receives the path, terminated, when it fits; may be NULL
 * when `capacity` is 0, to measure.
 * @param capacity Bytes of `buffer`.
 * @return The path's length in bytes, without the terminator: it fit when
 * this is less than `capacity`. 0 when the directory could not be read, as
 * when it was removed.
 * @par Threading Thread-safe, though another thread may change the directory
 * between two calls.
 */
TB_API size_t tb_process_current_directory(char *buffer, size_t capacity);

/**
 * @brief Make a directory the process's current working directory, as
 * `go -C` and `git -C` do before they run.
 * @param path The directory, UTF-8, absolute or relative to the current one;
 * required.
 * @return Whether it is now the current directory; on false it is unchanged.
 * @par Threading
 * Call it before the program starts threads that use relative paths: the
 * directory is the whole process's.
 */
TB_API bool tb_process_set_current_directory(const char *path);

/**
 * @brief Whether standard input is an interactive terminal: a console on
 * Windows, a TTY on Linux and macOS. A program asks questions only when it
 * is, as `npm init` does; with input from a pipe, a file or nothing, it
 * takes its defaults.
 * @return Whether a person can be typing at it.
 * @par Threading Thread-safe.
 */
TB_API bool tb_process_input_is_terminal(void);

/**
 * @brief Whether standard output is an interactive terminal, as
 * tb_process_input_is_terminal() asks of standard input: a program colors
 * its output only then, unless asked to always.
 * @return Whether a person can be reading it as it is written.
 * @par Threading Thread-safe.
 */
TB_API bool tb_process_output_is_terminal(void);

/**
 * @brief Whether standard error is an interactive terminal, as
 * tb_process_output_is_terminal() asks of standard output: each stream is
 * asked on its own, since one may be a terminal while the other is a pipe or
 * a file.
 * @return Whether a person can be reading it as it is written.
 * @par Threading Thread-safe.
 */
TB_API bool tb_process_error_is_terminal(void);

/**
 * @brief Whether what is written to a standard stream is lost: the process
 * was started without the stream, or with the system's null device in its
 * place, as a program started from a desktop is. Nothing is written to find
 * out, so tb_process_write_output_to() may still follow.
 * @param stream Which.
 * @return Whether nothing can read it; false for a terminal, a file or a
 * pipe, whether or not anything reads the pipe. On Windows a serial port in
 * the stream's place cannot be told from the null device, and is true.
 * @par Threading Thread-safe.
 */
TB_API bool tb_process_is_discarded(tb_process_stream stream);

/**
 * @brief Make a standard stream that is a terminal show escape sequences,
 * such as the colors of badger/color.h, rather than print them. On Windows
 * it turns on the console's virtual-terminal processing; a terminal on Linux
 * and macOS always shows them.
 * @param stream Which.
 * @return Whether the stream shows escape sequences now: false where it is
 * not a terminal, or where the console refused, as one older than Windows 10
 * does; the caller then writes without them.
 * @par Threading Thread-safe; the mode it sets is the console's, shared by
 * the process and every process attached to it, and it is left set.
 */
TB_API bool tb_process_enable_escapes(tb_process_stream stream);

/* -------------------------------------------------------------------------
 * Running another program.
 * ------------------------------------------------------------------------- */

/** @brief What a child process's standard stream is joined to. */
typedef enum tb_process_pipe
{
    /** The parent's own stream: the child reads or writes where the parent
     * does. */
    TB_PROCESS_PIPE_INHERIT,
    /** For output and error only: everything the child writes is kept, for
     * the outcome. */
    TB_PROCESS_PIPE_CAPTURE,
    /** Nothing: input reads as ended, and output is thrown away. */
    TB_PROCESS_PIPE_NULL
} tb_process_pipe;

/**
 * @brief A program to run, with its arguments: never a command for a shell,
 * so no argument is ever split, expanded or quoted by one. Zero-initialize
 * with #TB_PROCESS_COMMAND_INIT. Each pointer is borrowed for the call.
 */
typedef struct tb_process_command
{
    /** Required: the program, UTF-8. A name without a directory, such as
     * "git", is looked for in the directories of `PATH`, in order, and
     * nowhere else: not the current directory. On Windows a name without an
     * extension is looked for with ".exe". A path with a directory is used
     * as it is. */
    const char *program;
    /** Its arguments, after its own name, which the child is given first;
     * NULL with a count of 0. Each is passed as it is: spaces, quotes and
     * backslashes included. */
    const char *const *arguments;
    size_t argument_count; /**< Number of `arguments`. */
    /** The directory it starts in; NULL for the parent's current one. */
    const char *directory;
    /** Its whole environment, each "NAME=VALUE"; NULL for the parent's. */
    const char *const *environment;
    size_t environment_count; /**< Number of `environment`. */
    tb_process_pipe input;    /**< INHERIT or NULL; never CAPTURE. */
    tb_process_pipe output;   /**< Where its standard output goes. */
    tb_process_pipe error;    /**< Where its standard error goes. */
    /** How long to wait for it, in milliseconds; 0 to wait as long as it
     * runs. A child still running then is ended. */
    uint32_t timeout_milliseconds;
} tb_process_command;

/** @brief A command with every field at its default: inherit every stream,
 * no time limit. */
#define TB_PROCESS_COMMAND_INIT                                                                    \
    {NULL,                                                                                         \
     NULL,                                                                                         \
     0,                                                                                            \
     NULL,                                                                                         \
     NULL,                                                                                         \
     0,                                                                                            \
     TB_PROCESS_PIPE_INHERIT,                                                                      \
     TB_PROCESS_PIPE_INHERIT,                                                                      \
     TB_PROCESS_PIPE_INHERIT,                                                                      \
     0}

/** @brief How a run of another program ended. */
typedef enum tb_process_status
{
    TB_PROCESS_EXITED,       /**< It ran and ended; its exit code is in the outcome. */
    TB_PROCESS_NOT_FOUND,    /**< No program of that name was found. */
    TB_PROCESS_START_FAILED, /**< It was found but could not be started. */
    TB_PROCESS_TIMED_OUT,    /**< It ran past the time limit, and was ended. */
    TB_PROCESS_WAIT_FAILED   /**< It started, but waiting for it or reading it failed. */
} tb_process_status;

/** @brief What a run of another program came to. Release with
 * tb_process_outcome_release(). */
typedef struct tb_process_outcome
{
    tb_process_status status; /**< As tb_process_run() returned. */
    /** For EXITED: the status it exited with, 0 to 255 on Linux and macOS,
     * any 32-bit value on Windows. A child ended by a signal on Linux and
     * macOS gives 128 plus the signal, as a shell does. */
    int exit_code;
    /** What it wrote to standard output, when that was captured: terminated,
     * owned by the outcome; NULL otherwise. */
    char *output;
    size_t output_length; /**< Bytes of `output`, without the terminator. */
    /** What it wrote to standard error, when that was captured, as `output`. */
    char *error;
    size_t error_length; /**< Bytes of `error`, without the terminator. */
} tb_process_outcome;

/** @brief An outcome before a run. */
#define TB_PROCESS_OUTCOME_INIT {TB_PROCESS_EXITED, 0, NULL, 0, NULL, 0}

/**
 * @brief Run another program and wait for it to end.
 *
 * On Windows the program starts with CreateProcessW, its arguments quoted
 * so that CommandLineToArgvW and the C runtime give them back exactly. On
 * Linux and macOS it starts with posix_spawn. Captured output is read while
 * the child runs, so a child that writes much never blocks on a full pipe.
 *
 * @param command Required, with a program.
 * @param[out] outcome Required, as #TB_PROCESS_OUTCOME_INIT; filled whatever
 * the status. Release it with tb_process_outcome_release().
 * @return How it ended: EXITED, with the exit code in the outcome; or why it
 * did not.
 * @par Threading
 * Thread-safe; each call runs its own child. A child inherits no handles or
 * descriptors of the parent but its three standard streams.
 */
TB_API tb_process_status tb_process_run(const tb_process_command *command,
                                        tb_process_outcome *outcome);

/**
 * @brief Release what an outcome holds, and make it as #TB_PROCESS_OUTCOME_INIT.
 * @param outcome Required.
 * @par Threading Must not race any use of the outcome.
 */
TB_API void tb_process_outcome_release(tb_process_outcome *outcome);

/**
 * @brief Name a status, for a message: "the program was not found".
 * @param status Any value.
 * @return A string with static storage duration; "unknown status" for no status. Never NULL.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_process_status_name(tb_process_status status);

#endif
