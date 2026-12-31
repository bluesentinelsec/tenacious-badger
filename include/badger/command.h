/** @file command.h
 * @brief A program of commands, `badger <command> <arguments>...`, with its
 * commands in a registry.
 *
 * A program such as `badger` is a set of commands, as `go`, `cargo`, `git`
 * and `npm` are. Each command is an entry of a registry: a name, a one-line
 * summary, and the function that runs it. tb_command_main() reads the first
 * argument, finds its command, and runs it with the arguments that follow;
 * the command reads them with badger/cli.h, so each command has its own
 * options, arguments and help. A command is added by registering it, at build
 * time or while the program runs, and never by editing a list.
 *
 * @code
 * static int greet(const tb_command_call *call)
 * {
 *     const char *who = "world";
 *     const tb_cli_option options[] = {{.name = "WHO", .text = &who, .help = "Whom to greet."}};
 *     const tb_cli_command command = {.name = call->name, .options = options,
 *                                     .option_count = TB_CLI_COUNT_OF(options)};
 *     tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
 *     if (tb_cli_parse(&command, call->count, call->arguments, &outcome) != TB_CLI_OK)
 *     {
 *         return tb_command_finish(call, &outcome);
 *     }
 *     tb_command_print(call, "hello, %s\n", who);
 *     return EXIT_SUCCESS;
 * }
 *
 * int main(int count, char **values)
 * {
 *     tb_command_registry *registry = tb_command_registry_create();
 *     (void)tb_command_register(registry, &(tb_command){.name = "greet",
 *                                                       .summary = "Greet someone.",
 *                                                       .run = greet});
 *     const tb_command_program program = {.name = "hello", .version = "0.1.0"};
 *     const int status = tb_command_main(registry, &program, (size_t)count,
 *                                        (const char *const *)values, NULL);
 *     tb_command_registry_destroy(registry);
 *     return status;
 * }
 * @endcode
 *
 * **The command line.**
 * - `NAME COMMAND [ARGUMENTS]...` runs the command. Its arguments are its
 *   own: they reach it as a command line whose first argument is
 *   "NAME COMMAND", the name its help and errors begin with.
 * - `NAME` alone runs the program's default command, when it has one, as
 *   `badger` opens the studio. Without one it writes the program's help to
 *   standard error and exits with #TB_CLI_EXIT_USAGE, as `go` does.
 * - `NAME [PROGRAM OPTIONS] COMMAND [ARGUMENTS]...`: options of the program
 *   itself (tb_command_program::options) come before the command's name, as
 *   `git -C DIR status` has them, and apply to every command.
 * - `NAME --help` and `NAME -h` write the program's help: its usage, its
 *   description, its options, and every command with its summary.
 *   `NAME --version` writes its name and version. Help is spelled as
 *   badger/cli.h reads it, `--HELP` and `-H` included.
 * - `NAME COMMAND --help` writes the command's help, which its own parse
 *   gives: before it acts, whatever else its command line holds. It is what
 *   `NAME help COMMAND` writes.
 * - `NAME --OPTION...`, where the first option after the program's own is
 *   not one of them, runs the default command with the arguments from that
 *   option on, so that a program whose default command takes options keeps
 *   them where they were. The default command then writes its help and
 *   errors under the program's own name.
 * - A command that is not registered is an error that names the nearest that
 *   is: "unknown command 'nwe'; did you mean 'new'?".
 *
 * **Built in.** A new registry holds `help` and `version`, which are entries
 * like any other:
 * - `NAME help` writes the program's help to standard output, and
 *   `NAME help COMMAND` runs `NAME COMMAND --help`, as Cargo's does.
 * - `NAME version` writes what `NAME --version` writes, as Cargo's does.
 *
 * **A program's arguments.** A command that runs a program, as
 * `badger run`, `badger test` and `badger debug` do, takes the program's
 * arguments after `--args`, as gdb does, and nowhere else: every word after
 * it is the program's, flags and `--` included. tb_command_args_option()
 * declares it, and tb_command_check_args() refuses a word or a `--` before
 * it, pointing to `--args`, so that every such command reads the same way.
 *
 * **Exit codes.** 0 for success, help and the version, 1 for a failure, and
 * #TB_CLI_EXIT_USAGE (2) for a wrong command line, as Go's commands give
 * them. A command that runs a program exits with that program's code.
 *
 * **A command's own parse comes first.** A command parses its command line
 * before it checks anything else of it or acts, so that `--help` anywhere in
 * it shows the help and does nothing more: never asks a question, never
 * writes a file. A wrong command line it finds beyond what badger/cli.h
 * checks is reported with tb_command_usage_error(), in the shape of the
 * parser's errors.
 *
 * **Color.** Each stream of a call is colored or not on its own
 * (tb_command_colors()), by the program's `--color` (tb_command_style) and
 * badger/color.h's policy. Errors (tb_command_error()), usage errors, and
 * the help's headings and names are colored where their stream is.
 *
 * **Input and output.** A call reads and writes through its streams
 * (tb_command_io): the process's standard input, output and error unless
 * the caller gives others, as tests do. A command asks questions only when
 * the streams are interactive: when a person is at the process's terminal,
 * or when a test says so. On a Windows console the process's text is
 * written and read as UTF-16, so it shows whatever the console's code page.
 *
 * @par Threading
 * Externally synchronized: a registry is changed and run by one thread at a
 * time. tb_command_main() calls each command on its own thread. Two
 * registries are independent.
 */
#ifndef TB_COMMAND_H
#define TB_COMMAND_H

#include "badger/api.h"
#include "badger/cli.h"
#include "badger/color.h"
#include "badger/fmt.h"
#include "badger/process.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief The longest name of a command, in bytes. */
#define TB_COMMAND_NAME_LIMIT 32

/** @brief A registry of commands. Opaque. */
typedef struct tb_command_registry tb_command_registry;

/**
 * @brief Reads one line of input, without its line ending.
 * @param context The stream's context.
 * @param buffer Receives the line, terminated; a longer line is cut.
 * @param capacity Bytes of `buffer`; at least 1.
 * @param[out] length The line's length in `buffer`.
 * @return false at the end of the input, or when it cannot be read.
 */
typedef bool tb_command_read_function(void *context, char *buffer, size_t capacity, size_t *length);

/**
 * @brief Where a call's input comes from and its output goes. Each sink left
 * NULL is the process's stream: standard output for `output`, standard
 * error for `error`, and standard input for `read_line`.
 */
typedef struct tb_command_io
{
    tb_fmt_sink *output;  /**< Receives what the command writes for its user. */
    void *output_context; /**< Passed to `output`. */
    tb_fmt_sink *error;   /**< Receives errors, warnings and usage. */
    void *error_context;  /**< Passed to `error`. */
    /** Reads a line of the user's answers. */
    tb_command_read_function *read_line;
    void *input_context; /**< Passed to `read_line`. */
    /** Whether a person is at the streams, so questions may be asked. With
     * `read_line` NULL it is replaced: by whether standard input is a
     * terminal. */
    bool interactive;
} tb_command_io;

/** @brief Streams that are the process's own. */
#define TB_COMMAND_IO_INIT {NULL, NULL, NULL, NULL, NULL, NULL, false}

/** @brief How much a program says, and how: its `--quiet`, `--verbose` and
 * `--color`, which a program's own options set, for every command. */
typedef struct tb_command_style
{
    /** Less than 0 for quiet, 0 for normal, more than 0 for verbose. */
    int verbosity;
    /** When to color, as `--color` says: tb_command_colors() decides each
     * stream of a call by it. */
    tb_color_when color;
} tb_command_style;

/** @brief Normal output, colored at a terminal. */
#define TB_COMMAND_STYLE_INIT {0, TB_COLOR_AUTO}

typedef struct tb_command_program tb_command_program;

/**
 * @brief What a program does once its own options are read, and before its
 * command runs: send its output to a file, for one.
 * @param program The program. @param context Its `context`.
 * @return EXIT_SUCCESS to run the command; any other status ends the
 * program with it, the function having said why.
 */
typedef int tb_command_start_function(const tb_command_program *program, void *context);

/** @brief A program built of commands, for its help, its version and its
 * own options. Each pointer is borrowed for the call. */
struct tb_command_program
{
    /** Required: the program's name, as its help and errors give it: "badger". */
    const char *name;
    /** Its version, for `--version` and the `version` command; NULL for none. */
    const char *version;
    /** Paragraphs for its help, after the usage, as a tb_cli_command's; NULL for none. */
    const char *description;
    /** Paragraphs at the end of its help; NULL for none. */
    const char *epilog;
    /** The command run when none is named; NULL for none. It must be registered. */
    const char *default_command;
    /** The program's own options, given before the command's name, as
     * `git -C DIR` is; NULL at count zero. Their destinations are written
     * before `start` runs. They may not be `-h`, `--help` or `--version`. */
    const tb_cli_option *options;
    size_t option_count;              /**< Number of `options`. */
    tb_command_start_function *start; /**< Called before the command; NULL for nothing. */
    void *context;                    /**< Given to `start`. */
    /** How much it says, which `start` may set from its options; NULL for
     * normal output, colored at a terminal. */
    const tb_command_style *style;
};

typedef struct tb_command_call tb_command_call;

/**
 * @brief What a command does.
 * @param call The program, the command's arguments and its streams; valid for
 * the call.
 * @return The status the program exits with.
 */
typedef int tb_command_function(const tb_command_call *call);

/** @brief A command: an entry of a registry. */
typedef struct tb_command
{
    /** Its name: lowercase ASCII letters, digits and hyphens, beginning with a
     * letter, at most #TB_COMMAND_NAME_LIMIT bytes. Borrowed for as long as
     * it is registered. */
    const char *name;
    /** One line for the program's list of commands; borrowed as `name`. */
    const char *summary;
    tb_command_function *run; /**< Required: what it does. */
    void *context;            /**< Given to `run` in the call. */
    /** The version of its command line, which a registry that replaces it can
     * compare; 1 for a first. */
    uint32_t version;
} tb_command;

/** @brief A command being run. */
struct tb_command_call
{
    const tb_command_program *program;   /**< The program it is a command of. */
    const tb_command_registry *registry; /**< The registry it was found in. */
    const tb_command *command;           /**< Its entry. */
    /** The name its help and errors begin with: "badger new", or the
     * program's own name when it runs as the default command. */
    const char *name;
    /** Number of `arguments`; at least one. */
    size_t count;
    /** Its command line, `name` first, for tb_cli_parse(). */
    const char *const *arguments;
    const tb_command_io *io;       /**< Where it reads and writes; never NULL. */
    const tb_command_style *style; /**< How much it says; never NULL. */
    void *context;                 /**< Its entry's `context`. */
};

/** @brief What a change to a registry came to. */
typedef enum tb_command_result
{
    TB_COMMAND_OK,        /**< Done. */
    TB_COMMAND_DUPLICATE, /**< A command of that name is registered already. */
    TB_COMMAND_NOT_FOUND  /**< No command of that name is registered. */
} tb_command_result;

/**
 * @brief Make a registry that holds the built-in commands, `help` and
 * `version`.
 * @return The registry; never NULL (allocation failure is fatal). Release it
 * with tb_command_registry_destroy().
 */
TB_API tb_command_registry *tb_command_registry_create(void);

/** @brief Release a registry. @param registry A registry, or NULL to do nothing. */
TB_API void tb_command_registry_destroy(tb_command_registry *registry);

/**
 * @brief Add a command.
 *
 * A name that breaks the rules of tb_command::name, or an entry without
 * `run`, is a contract violation, caught by an assertion.
 *
 * @param registry Required.
 * @param command Required; copied, its strings borrowed while it is
 * registered.
 * @return OK; or DUPLICATE with the registry unchanged.
 */
TB_API tb_command_result tb_command_register(tb_command_registry *registry,
                                             const tb_command *command);

/**
 * @brief Remove a command, so that another of its name can be registered in
 * its place.
 * @param registry Required. @param name Required.
 * @return OK; or NOT_FOUND with the registry unchanged.
 */
TB_API tb_command_result tb_command_unregister(tb_command_registry *registry, const char *name);

/**
 * @brief Find a command by name.
 * @param registry Required. @param name Required.
 * @return Its entry, valid until the registry changes; NULL when there is none.
 */
TB_API const tb_command *tb_command_find(const tb_command_registry *registry, const char *name);

/** @brief The number of commands registered. @param registry Required.
 * @return How many commands the registry holds. */
TB_API size_t tb_command_count(const tb_command_registry *registry);

/**
 * @brief A command, in the order of their names.
 * @param registry Required. @param index Less than tb_command_count().
 * @return Its entry, the registry's, valid until the registry changes or is destroyed; never NULL.
 */
TB_API const tb_command *tb_command_at(const tb_command_registry *registry, size_t index);

/**
 * @brief Run a program of commands: find the command its command line names,
 * and run it.
 * @param registry Required; unchanged by the commands while they run.
 * @param program Required.
 * @param count Number of arguments, as `main` receives it; at least one.
 * @param arguments The arguments, the program's own name first; required.
 * @param io Optional; NULL for the process's streams.
 * @return The status to exit with: the command's, or 0 after help or a
 * version, #TB_CLI_EXIT_USAGE after a wrong command line, and 1 when the
 * output could not be written.
 */
TB_API int tb_command_main(const tb_command_registry *registry, const tb_command_program *program,
                           size_t count, const char *const *arguments, const tb_command_io *io);

/**
 * @brief Write the program's help: its usage, description and commands.
 * @param registry Required. @param program Required.
 * @param sink Receives the text; required. @param context Passed to `sink`.
 */
TB_API void tb_command_write_help(const tb_command_registry *registry,
                                  const tb_command_program *program, tb_fmt_sink *sink,
                                  void *context);

/**
 * @brief Write to a call's output, formatted as tb_fmt_print() does.
 * @param call Required. @param format Required. @param ... Its arguments.
 * @return The number of bytes written.
 */
TB_API size_t tb_command_print(const tb_command_call *call, const char *format, ...);

/**
 * @brief Write to a call's error stream, formatted as tb_fmt_print() does.
 * @param call Required. @param format Required. @param ... Its arguments.
 * @return The number of bytes written.
 */
TB_API size_t tb_command_print_error(const tb_command_call *call, const char *format, ...);

/**
 * @brief Read a line of input: the user's answer to a question.
 * @param call Required. @param buffer Receives it, terminated, without its
 * line ending; required. @param capacity Bytes of `buffer`; at least 1.
 * @param[out] length Its length; required.
 * @return false at the end of the input: the user closed it, or there is none.
 */
TB_API bool tb_command_read_line(const tb_command_call *call, char *buffer, size_t capacity,
                                 size_t *length);

/**
 * @brief Make what was written so far reach the user, before a question
 * waits for an answer. The process's streams write at once, so this only
 * matters to a caller's buffered sink.
 * @param call Required.
 */
TB_API void tb_command_flush(const tb_command_call *call);

/**
 * @brief Whether a stream of a call is colored: one of the process's own as
 * tb_color_for() says under the style's `color`, and a sink of the
 * caller's, which is no terminal, only under #TB_COLOR_ALWAYS.
 * @param call Required. @param stream Which: the call's output or its error.
 * @return Whether to color what is written to it.
 */
TB_API bool tb_command_colors(const tb_command_call *call, tb_process_stream stream);

/**
 * @brief Write an error as a command's errors are written: "badger new:
 * error: MESSAGE\n", to the call's error stream, its `error:` red where the
 * stream is colored.
 * @param call Required. @param format Required. @param ... Its arguments.
 */
TB_API void tb_command_error(const tb_command_call *call, const char *format, ...);

/**
 * @brief Write diagnostics in their one shape (decision 0010),
 * `file:line:column: severity: message [rule]`, formatted as tb_fmt_print()
 * does, to the call's error stream, colored as tb_color_write_diagnostic()
 * colors them where the stream is.
 * @param call Required. @param format Required; the lines it makes end in
 * "\n". @param ... Its arguments.
 */
TB_API void tb_command_diagnostic(const tb_command_call *call, const char *format, ...);

/**
 * @brief Report a wrong command line that the command found itself, such as
 * two options that cannot go together, as the parser reports its own: "badger
 * doc: error: MESSAGE", then "Run 'badger doc --help' for more.", to the
 * call's error stream.
 * @param call Required. @param format Required. @param ... Its arguments.
 * @return #TB_CLI_EXIT_USAGE, the status to exit with.
 */
TB_API int tb_command_usage_error(const tb_command_call *call, const char *format, ...);

/**
 * @brief Finish a parse of a command's own command line that did not
 * succeed, as tb_cli_finish() does, to the call's streams, each colored as
 * tb_command_colors() says.
 * @param call Required. @param outcome A parse's outcome; required.
 * @return The status to exit with, as tb_cli_finish() returns it.
 */
TB_API int tb_command_finish(const tb_command_call *call, const tb_cli_outcome *outcome);

/** @brief The option after which every argument is the program's: `--args`. */
#define TB_COMMAND_ARGS "args"

/**
 * @brief Declare `--args`, the terminator after which every argument is the
 * program's, word for word (badger/cli.h's `rest`).
 * @param arguments Receives the program's arguments, borrowed from the
 * command line; left as it is when `--args` is not given. Required.
 * @param count Receives how many; 0 when `--args` is last. Required.
 * @return The option, for a command's table.
 */
TB_API tb_cli_option tb_command_args_option(const char *const **arguments, size_t *count);

/**
 * @brief Refuse what may only come after `--args`: a word that is not an
 * option, or `--`, before it. The value of an option of the command's own is
 * neither, as in `--name value`. Writes "NAME: error: use --args to pass
 * arguments to the program" with tb_command_usage_error(). A command line
 * that asks for help before `--args` passes, for the command's parse to
 * give the help.
 * @param call Required. @param command Required: the command, with its options.
 * @return Whether the command line is right; false after the error is written,
 * and the command exits with #TB_CLI_EXIT_USAGE.
 */
TB_API bool tb_command_check_args(const tb_command_call *call, const tb_cli_command *command);

/** @brief Name a result, for a message: "a command of that name is
 * registered already".
 * @param result Any value.
 * @return A string with static storage duration; "unknown result" for no result. Never NULL. */
TB_API const char *tb_command_result_name(tb_command_result result);

#endif
