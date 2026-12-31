/* A program of commands: a registry kept in the order of its names, and
 * the dispatch from a command line to one of them. The program's own
 * command line, which names a command or asks for help or the version, is
 * read by badger/cli.h, from a declaration made for the call out of the
 * registry; each command reads its own arguments. */
#include "badger/command.h"

#include "badger/assert.h"
#include "badger/fatal.h"
#include "badger/memory.h"
#include "badger/process.h"
#include "badger/size.h"
#include "badger/str.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* The registry's first capacity, in commands. */
#define TB_COMMAND_FIRST_CAPACITY 8

struct tb_command_registry
{
    tb_command *entries; /* In the order of their names. */
    size_t count;
    size_t capacity;
};

/* -------------------------------------------------------------------------
 * Streams.
 * ------------------------------------------------------------------------- */

/* The process's streams, written beneath the C runtime's buffers, which are
 * emptied first so that what the program printed comes before. */
static void tb_command_to_output(void *context, const char *bytes, size_t length)
{
    (void)context;
    (void)tb_fmt_flush();
    (void)tb_process_write(TB_PROCESS_OUTPUT, bytes, length);
}

static void tb_command_to_error(void *context, const char *bytes, size_t length)
{
    (void)context;
    (void)tb_fmt_flush_error();
    (void)tb_process_write(TB_PROCESS_ERROR, bytes, length);
}

/* Bytes of standard input read ahead of the line asked for. */
#define TB_COMMAND_INPUT_CAPACITY 4096

/* What was read of standard input past the last line given: the process
 * has one standard input, read by one thread at a time. */
static char tb_command_input[TB_COMMAND_INPUT_CAPACITY];
static size_t tb_command_input_length = 0;
static bool tb_command_input_ended = false;

/* A line of standard input, without "\n" or "\r\n". */
static bool tb_command_read_standard(void *context, char *buffer, size_t capacity, size_t *length)
{
    (void)context;
    for (;;)
    {
        const size_t newline =
            tb_command_input_length == 0
                ? TB_STR_NOT_FOUND
                : tb_str_find_char(tb_command_input, 0, tb_command_input_length, '\n');
        const bool full = tb_command_input_length == sizeof(tb_command_input);
        if (newline != TB_STR_NOT_FOUND || full ||
            (tb_command_input_ended && tb_command_input_length > 0))
        {
            const size_t end = newline != TB_STR_NOT_FOUND ? newline : tb_command_input_length;
            size_t line = end;
            if (line > 0 && tb_command_input[line - 1] == '\r')
            {
                line--;
            }
            *length = line < capacity ? line : capacity - 1u;
            memcpy(buffer, tb_command_input, *length);
            buffer[*length] = '\0';
            const size_t consumed = newline != TB_STR_NOT_FOUND ? end + 1u : end;
            memmove(tb_command_input, tb_command_input + consumed,
                    tb_command_input_length - consumed);
            tb_command_input_length -= consumed;
            return true;
        }
        if (tb_command_input_ended)
        {
            *length = 0;
            buffer[0] = '\0';
            return false;
        }
        size_t read = 0;
        if (!tb_process_read_input(tb_command_input + tb_command_input_length,
                                   sizeof(tb_command_input) - tb_command_input_length, &read) ||
            read == 0)
        {
            tb_command_input_ended = true;
        }
        tb_command_input_length += read;
    }
}

/* A call's streams, with the process's in place of those not given. */
static tb_command_io tb_command_streams(const tb_command_io *given)
{
    tb_command_io io = TB_COMMAND_IO_INIT;

    if (given != NULL)
    {
        io = *given;
    }
    if (io.output == NULL)
    {
        io.output = tb_command_to_output;
        io.output_context = NULL;
    }
    if (io.error == NULL)
    {
        io.error = tb_command_to_error;
        io.error_context = NULL;
    }
    if (io.read_line == NULL)
    {
        io.read_line = tb_command_read_standard;
        io.input_context = NULL;
        io.interactive = tb_process_input_is_terminal();
    }
    return io;
}

/* Whether a stream of a call's is colored, under `when`: the process's own
 * by the policy, and a caller's sink only when always says so. */
static bool tb_command_io_colors(const tb_command_io *io, tb_color_when when,
                                 tb_process_stream stream)
{
    tb_fmt_sink *const sink = stream == TB_PROCESS_ERROR ? io->error : io->output;
    tb_fmt_sink *const standard =
        stream == TB_PROCESS_ERROR ? tb_command_to_error : tb_command_to_output;

    if (sink != standard)
    {
        return when == TB_COLOR_ALWAYS;
    }
    if (when == tb_color_get_when())
    {
        return tb_color_enabled(stream);
    }
    return tb_color_for(when, stream);
}

/* When a program colors: as its style says, or automatically. */
static tb_color_when tb_command_when(const tb_command_program *program)
{
    return program->style != NULL ? program->style->color : TB_COLOR_AUTO;
}

/* A parse's finish to a call's streams, each colored under `when`. */
static int tb_command_finish_io(const tb_cli_outcome *outcome, const tb_command_io *io,
                                tb_color_when when)
{
    const tb_cli_streams streams = {
        .output = io->output,
        .output_context = io->output_context,
        .output_color = tb_command_io_colors(io, when, TB_PROCESS_OUTPUT),
        .error = io->error,
        .error_context = io->error_context,
        .error_color = tb_command_io_colors(io, when, TB_PROCESS_ERROR)};
    return tb_cli_finish_with(outcome, &streams);
}

bool tb_command_colors(const tb_command_call *call, tb_process_stream stream)
{
    TB_ASSERT(call != NULL && call->io != NULL && call->style != NULL);
    return tb_command_io_colors(call->io, call->style->color, stream);
}

size_t tb_command_print(const tb_command_call *call, const char *format, ...)
{
    va_list arguments;
    size_t written = 0;

    TB_ASSERT(call != NULL && call->io != NULL && format != NULL);
    va_start(arguments, format);
    written = tb_fmt_vwrite(call->io->output, call->io->output_context, format, arguments);
    va_end(arguments);
    return written;
}

size_t tb_command_print_error(const tb_command_call *call, const char *format, ...)
{
    va_list arguments;
    size_t written = 0;

    TB_ASSERT(call != NULL && call->io != NULL && format != NULL);
    va_start(arguments, format);
    written = tb_fmt_vwrite(call->io->error, call->io->error_context, format, arguments);
    va_end(arguments);
    return written;
}

void tb_command_error(const tb_command_call *call, const char *format, ...)
{
    va_list arguments;

    TB_ASSERT(call != NULL && call->io != NULL && format != NULL);
    va_start(arguments, format);
    char *const message = tb_fmt_vstring(NULL, format, arguments);
    va_end(arguments);
    tb_command_diagnostic(call, "%s: error: %s\n", call->name, message);
    tb_str_free(NULL, message);
}

void tb_command_diagnostic(const tb_command_call *call, const char *format, ...)
{
    va_list arguments;

    TB_ASSERT(call != NULL && call->io != NULL && format != NULL);
    va_start(arguments, format);
    char *const text = tb_fmt_vstring(NULL, format, arguments);
    va_end(arguments);
    tb_color_write_diagnostic(call->io->error, call->io->error_context,
                              tb_command_colors(call, TB_PROCESS_ERROR), text, tb_str_length(text));
    tb_str_free(NULL, text);
}

bool tb_command_read_line(const tb_command_call *call, char *buffer, size_t capacity,
                          size_t *length)
{
    TB_ASSERT(call != NULL && call->io != NULL && buffer != NULL && capacity > 0);
    TB_ASSERT(length != NULL);
    *length = 0;
    buffer[0] = '\0';
    return call->io->read_line(call->io->input_context, buffer, capacity, length);
}

void tb_command_flush(const tb_command_call *call)
{
    TB_ASSERT(call != NULL);
    (void)tb_fmt_flush();
    (void)tb_fmt_flush_error();
}

int tb_command_finish(const tb_command_call *call, const tb_cli_outcome *outcome)
{
    TB_ASSERT(call != NULL && call->io != NULL && call->style != NULL);
    return tb_command_finish_io(outcome, call->io, call->style->color);
}

/* -------------------------------------------------------------------------
 * The registry.
 * ------------------------------------------------------------------------- */

/* Lowercase ASCII letters, digits and hyphens, beginning with a letter. */
static bool tb_command_name_is_valid(const char *name)
{
    const size_t length = name != NULL ? tb_str_length(name) : 0;

    if (length == 0 || length > TB_COMMAND_NAME_LIMIT || name[0] < 'a' || name[0] > 'z')
    {
        return false;
    }
    for (size_t index = 0; index < length; index++)
    {
        const char c = name[index];
        const bool allowed = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
        if (!allowed)
        {
            return false;
        }
    }
    return true;
}

/* Where `name` is, or would go, in the registry's order; `found` says which. */
static size_t tb_command_position(const tb_command_registry *registry, const char *name,
                                  bool *found)
{
    size_t first = 0;
    size_t end = registry->count;

    *found = false;
    while (first < end)
    {
        const size_t middle = first + (end - first) / 2;
        const int order = tb_str_compare(name, registry->entries[middle].name);
        if (order == 0)
        {
            *found = true;
            return middle;
        }
        if (order < 0)
        {
            end = middle;
        }
        else
        {
            first = middle + 1;
        }
    }
    return first;
}

tb_command_result tb_command_register(tb_command_registry *registry, const tb_command *command)
{
    bool found = false;
    size_t position = 0;

    TB_ASSERT(registry != NULL && command != NULL);
    TB_ASSERT(tb_command_name_is_valid(command->name));
    TB_ASSERT(command->run != NULL);
    position = tb_command_position(registry, command->name, &found);
    if (found)
    {
        return TB_COMMAND_DUPLICATE;
    }
    if (registry->count == registry->capacity)
    {
        size_t capacity = 0;
        if (!tb_size_grow(registry->capacity, registry->count + 1, sizeof(tb_command), &capacity))
        {
            /* coverage-off: a registry of more commands than memory holds */
            tb_fatal("command registry: too many commands");
            /* coverage-on */
        }
        if (capacity < TB_COMMAND_FIRST_CAPACITY)
        {
            capacity = TB_COMMAND_FIRST_CAPACITY;
        }
        registry->entries =
            (tb_command *)tb_realloc_array(registry->entries, capacity, sizeof(tb_command));
        registry->capacity = capacity;
    }
    for (size_t index = registry->count; index > position; index--)
    {
        registry->entries[index] = registry->entries[index - 1];
    }
    registry->entries[position] = *command;
    registry->count++;
    return TB_COMMAND_OK;
}

tb_command_result tb_command_unregister(tb_command_registry *registry, const char *name)
{
    bool found = false;
    size_t position = 0;

    TB_ASSERT(registry != NULL && name != NULL);
    position = tb_command_position(registry, name, &found);
    if (!found)
    {
        return TB_COMMAND_NOT_FOUND;
    }
    for (size_t index = position; index + 1 < registry->count; index++)
    {
        registry->entries[index] = registry->entries[index + 1];
    }
    registry->count--;
    return TB_COMMAND_OK;
}

const tb_command *tb_command_find(const tb_command_registry *registry, const char *name)
{
    bool found = false;
    size_t position = 0;

    TB_ASSERT(registry != NULL && name != NULL);
    position = tb_command_position(registry, name, &found);
    return found ? &registry->entries[position] : NULL;
}

size_t tb_command_count(const tb_command_registry *registry)
{
    TB_ASSERT(registry != NULL);
    return registry->count;
}

const tb_command *tb_command_at(const tb_command_registry *registry, size_t index)
{
    TB_ASSERT(registry != NULL && index < registry->count);
    return &registry->entries[index];
}

void tb_command_registry_destroy(tb_command_registry *registry)
{
    if (registry == NULL)
    {
        return;
    }
    tb_free(registry->entries);
    tb_free(registry);
}

tb_cli_option tb_command_args_option(const char *const **arguments, size_t *count)
{
    const tb_cli_option option = {
        .long_name = TB_COMMAND_ARGS,
        .help = "Pass everything after it to the program, word for word, flags and -- "
                "included, as gdb's --args does.",
        .count = count,
        .rest = arguments};

    TB_ASSERT(arguments != NULL && count != NULL);
    return option;
}

int tb_command_usage_error(const tb_command_call *call, const char *format, ...)
{
    va_list arguments;

    TB_ASSERT(call != NULL && call->io != NULL && format != NULL);
    va_start(arguments, format);
    char *const message = tb_fmt_vstring(NULL, format, arguments);
    va_end(arguments);
    tb_command_diagnostic(call, "%s: error: %s\n", call->name, message);
    tb_str_free(NULL, message);
    (void)tb_fmt_write(call->io->error, call->io->error_context, "Run '%s --help' for more.\n",
                       call->name);
    return TB_CLI_EXIT_USAGE;
}

/* Whether help is asked for before the program's arguments begin: the
 * command's parse then gives it, whatever else is wrong. */
static bool tb_command_asks_for_help(const tb_command_call *call)
{
    for (size_t index = 1; index < call->count; index++)
    {
        const char *const argument = call->arguments[index];
        if (tb_str_equal(argument, "--" TB_COMMAND_ARGS) || tb_str_equal(argument, "--"))
        {
            return false;
        }
        if (tb_cli_is_help(argument))
        {
            return true;
        }
    }
    return false;
}

/* Whether an argument is an option of the command's by its name alone, whose value is the
 * next argument. */
static bool tb_command_takes_next(const tb_cli_command *command, const char *argument)
{
    for (size_t index = 0; index < command->option_count; index++)
    {
        const tb_cli_option *const option = &command->options[index];
        const bool valued = option->flag == NULL && option->counter == NULL && option->rest == NULL;
        const bool named =
            tb_str_starts_with(argument, "--")
                ? option->long_name != NULL && tb_str_equal(argument + 2, option->long_name)
                : option->short_name != 0 && argument[1] == option->short_name &&
                      argument[2] == '\0';
        if (valued && named)
        {
            return true;
        }
    }
    return false;
}

bool tb_command_check_args(const tb_command_call *call, const tb_cli_command *command)
{
    TB_ASSERT(call != NULL && command != NULL);
    if (tb_command_asks_for_help(call))
    {
        return true;
    }
    for (size_t index = 1; index < call->count; index++)
    {
        const char *const argument = call->arguments[index];
        if (tb_str_equal(argument, "--" TB_COMMAND_ARGS))
        {
            return true;
        }
        if (tb_str_equal(argument, "--") || argument[0] != '-' || argument[1] == '\0')
        {
            (void)tb_command_usage_error(call, "use --%s to pass arguments to the program",
                                         TB_COMMAND_ARGS);
            return false;
        }
        if (tb_command_takes_next(command, argument))
        {
            index++;
        }
    }
    return true;
}

const char *tb_command_result_name(tb_command_result result)
{
    switch (result)
    {
    case TB_COMMAND_OK:
        return "ok";
    case TB_COMMAND_DUPLICATE:
        return "a command of that name is registered already";
    case TB_COMMAND_NOT_FOUND:
        return "no command of that name is registered";
    }
    return "unknown result";
}

/* -------------------------------------------------------------------------
 * The program's own command line.
 * ------------------------------------------------------------------------- */

/* The program as badger/cli.h declares it: its commands, each with only
 * its name and summary, for its help, and to choose one by name. */
typedef struct tb_command_root
{
    tb_cli_command command;
    tb_cli_command *children;
    char *epilog; /* The program's, or how to learn more about a command. */
} tb_command_root;

static tb_command_root tb_command_root_make(const tb_command_registry *registry,
                                            const tb_command_program *program)
{
    tb_command_root root = TB_ZERO;

    TB_ASSERT(program != NULL && program->name != NULL);
    /* One element at least, so that an empty registry has a table too. */
    root.children = (tb_cli_command *)tb_calloc(registry->count > 0 ? registry->count : 1u,
                                                sizeof(tb_cli_command));
    /* A registry with commands has a table of them. */
    TB_ASSERT(registry->entries != NULL || registry->count == 0);
    for (size_t index = 0; registry->entries != NULL && index < registry->count; index++)
    {
        root.children[index].name = registry->entries[index].name;
        root.children[index].summary = registry->entries[index].summary;
    }
    root.command.name = program->name;
    root.command.version = program->version;
    root.command.options = program->options;
    root.command.option_count = program->option_count;
    root.command.description = program->description;
    if (program->epilog != NULL)
    {
        root.epilog = tb_str_dup(NULL, program->epilog);
    }
    else if (tb_command_find(registry, "help") != NULL)
    {
        root.epilog = tb_fmt_string(
            NULL, "Run '%s help COMMAND' to learn more about a command.\n\n", program->name);
    }
    root.command.epilog = root.epilog;
    root.command.commands = root.children;
    root.command.command_count = registry->count;
    root.command.commands_sorted = true;
    root.command.command_optional = true;
    return root;
}

static void tb_command_root_release(tb_command_root *root)
{
    tb_free(root->children);
    root->children = NULL;
    tb_str_free(NULL, root->epilog);
    root->epilog = NULL;
}

/* The program's help, colored when `colored` says. */
static void tb_command_help_to(const tb_command_registry *registry,
                               const tb_command_program *program, tb_fmt_sink *sink, void *context,
                               bool colored)
{
    tb_command_root root = tb_command_root_make(registry, program);
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;

    TB_ASSERT(sink != NULL);
    outcome.result = TB_CLI_HELP;
    outcome.path[0] = &root.command;
    outcome.depth = 1;
    outcome.command = &root.command;
    (void)tb_fmt_buffer(outcome.program, sizeof(outcome.program), "%s", program->name);
    tb_cli_write_help_colored(&outcome, sink, context, colored);
    tb_command_root_release(&root);
}

void tb_command_write_help(const tb_command_registry *registry, const tb_command_program *program,
                           tb_fmt_sink *sink, void *context)
{
    tb_command_help_to(registry, program, sink, context, false);
}

/* How a program without a style of its own speaks. */
static const tb_command_style tb_command_plain_style = TB_COMMAND_STYLE_INIT;

/* Run an entry with a command line whose first argument is `name` and whose
 * others are `rest`. */
static int tb_command_run_entry(const tb_command_registry *registry,
                                const tb_command_program *program, const tb_command *command,
                                const char *name, size_t rest_count, const char *const *rest,
                                const tb_command_io *io)
{
    size_t count = 0;
    const char **arguments = NULL;
    int status = EXIT_FAILURE;

    if (!tb_size_add(rest_count, 1, &count))
    {
        /* coverage-off: no command line holds SIZE_MAX arguments */
        return EXIT_FAILURE;
        /* coverage-on */
    }
    arguments = (const char **)tb_calloc(count, sizeof(*arguments));
    arguments[0] = name;
    for (size_t index = 0; index < rest_count; index++)
    {
        arguments[index + 1] = rest[index];
    }
    const tb_command_call call = {.program = program,
                                  .registry = registry,
                                  .command = command,
                                  .name = name,
                                  .count = count,
                                  .arguments = arguments,
                                  .io = io,
                                  .style = program->style != NULL ? program->style
                                                                  : &tb_command_plain_style,
                                  .context = command->context};
    status = command->run(&call);
    tb_free(arguments);
    return status;
}

/* Run the command `word` names with the arguments after it, or say that
 * none is registered by that name, with the nearest that is. */
static int tb_command_dispatch(const tb_command_registry *registry,
                               const tb_command_program *program, const char *const *arguments,
                               size_t rest_count, const char *const *rest, const tb_command_io *io)
{
    const tb_command *const command = tb_command_find(registry, arguments[1]);
    int status = EXIT_FAILURE;

    if (command == NULL)
    {
        tb_command_root root = tb_command_root_make(registry, program);
        tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
        (void)tb_cli_parse(&root.command, 2, arguments, &outcome);
        status = tb_command_finish_io(&outcome, io, tb_command_when(program));
        tb_command_root_release(&root);
        return status;
    }
    char *const name = tb_fmt_string(NULL, "%s %s", program->name, command->name);
    status = tb_command_run_entry(registry, program, command, name, rest_count, rest, io);
    tb_str_free(NULL, name);
    return status;
}

/* Whether an option takes a value: every destination but a flag or a
 * counter does. */
static bool tb_command_takes_value(const tb_cli_option *option)
{
    return option->flag == NULL && option->counter == NULL;
}

/* How many arguments a program option takes at `argument`, itself included:
 * 0 when it is not one of the program's options, nor help or the version. */
static size_t tb_command_program_option(const tb_command_program *program, const char *argument,
                                        const char *next)
{
    const bool is_long = argument[1] == '-';
    const size_t equals = tb_str_find_char(argument, 0, TB_STR_END, '=');
    const size_t name_end = equals == TB_STR_NOT_FOUND ? tb_str_length(argument) : equals;

    for (size_t index = 0; index < program->option_count; index++)
    {
        const tb_cli_option *const option = &program->options[index];
        bool inline_value = false;
        if (is_long && option->long_name != NULL &&
            tb_str_length(option->long_name) == name_end - 2 &&
            tb_str_matches_at(argument, 2, option->long_name))
        {
            inline_value = equals != TB_STR_NOT_FOUND;
        }
        else if (!is_long && option->short_name != 0 && argument[1] == option->short_name)
        {
            inline_value = argument[2] != '\0';
        }
        else
        {
            continue;
        }
        if (!tb_command_takes_value(option) || inline_value || next == NULL)
        {
            return 1;
        }
        return 2;
    }
    /* After the program's own, so that one it declares as -H is its own. */
    if (tb_cli_is_help(argument) ||
        (program->version != NULL && tb_str_equal(argument, "--version")))
    {
        return 1;
    }
    return 0;
}

/* How many of the arguments, the program's name included, are the
 * program's own: its name, then its options, up to the first argument that
 * is not one of them, or through `--`. */
static size_t tb_command_leading(const tb_command_program *program, size_t count,
                                 const char *const *arguments)
{
    size_t index = 1;

    while (index < count)
    {
        const char *const argument = arguments[index];
        const char *const next = index + 1 < count ? arguments[index + 1] : NULL;
        if (argument[0] != '-' || argument[1] == '\0')
        {
            break;
        }
        if (tb_str_equal(argument, "--"))
        {
            return index + 1;
        }
        const size_t taken = tb_command_program_option(program, argument, next);
        if (taken == 0)
        {
            break;
        }
        index += taken;
    }
    return index;
}

/* The rest of a command line once the program's own options are read: the
 * command named at `first`, the default command with the arguments from
 * `first`, or the program's help when it has none. */
static int tb_command_choose(const tb_command_registry *registry, const tb_command_program *program,
                             size_t count, const char *const *arguments, size_t first,
                             const tb_command_io *io)
{
    const tb_command *const fallback = program->default_command != NULL
                                           ? tb_command_find(registry, program->default_command)
                                           : NULL;

    TB_ASSERT(program->default_command == NULL || fallback != NULL);
    if (first < count && arguments[first][0] != '-')
    {
        const char *const line[] = {arguments[0], arguments[first]};
        return tb_command_dispatch(registry, program, line, count - first - 1,
                                   arguments + first + 1, io);
    }
    if (fallback != NULL)
    {
        return tb_command_run_entry(registry, program, fallback, program->name, count - first,
                                    arguments + first, io);
    }
    if (first < count)
    {
        /* An option the program does not have, and no command to take it. */
        tb_command_root root = tb_command_root_make(registry, program);
        tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
        (void)tb_cli_parse(&root.command, first + 1, arguments, &outcome);
        const int status = tb_command_finish_io(&outcome, io, tb_command_when(program));
        tb_command_root_release(&root);
        return status;
    }
    /* No command and no default: the help, as a usage error, as go's. */
    tb_command_help_to(registry, program, io->error, io->error_context,
                       tb_command_io_colors(io, tb_command_when(program), TB_PROCESS_ERROR));
    return TB_CLI_EXIT_USAGE;
}

int tb_command_main(const tb_command_registry *registry, const tb_command_program *program,
                    size_t count, const char *const *arguments, const tb_command_io *io)
{
    const tb_command_io streams = tb_command_streams(io);
    tb_command_root root = TB_ZERO;
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    size_t first = 0;
    int status = EXIT_FAILURE;

    TB_ASSERT(registry != NULL && program != NULL && program->name != NULL);
    TB_ASSERT(count >= 1 && arguments != NULL);
    first = tb_command_leading(program, count, arguments);
    root = tb_command_root_make(registry, program);
    if (tb_cli_parse(&root.command, first, arguments, &outcome) != TB_CLI_OK)
    {
        status = tb_command_finish_io(&outcome, &streams, tb_command_when(program));
    }
    else if (program->start != NULL)
    {
        status = program->start(program, program->context);
    }
    else
    {
        status = EXIT_SUCCESS;
    }
    tb_command_root_release(&root);
    if (outcome.result == TB_CLI_OK && status == EXIT_SUCCESS)
    {
        status = tb_command_choose(registry, program, count, arguments, first, &streams);
    }
    if (io == NULL || io->output == NULL || io->error == NULL)
    {
        const bool flushed = tb_fmt_flush() && tb_fmt_flush_error();
        if (!flushed && status == EXIT_SUCCESS)
        {
            /* coverage-off: only a stream that cannot be written fails */
            status = EXIT_FAILURE;
            /* coverage-on */
        }
    }
    return status;
}

/* -------------------------------------------------------------------------
 * The built-in commands.
 * ------------------------------------------------------------------------- */

/* `NAME help [COMMAND]`: the program's help, or the command's own. */
static int tb_command_help(const tb_command_call *call)
{
    const char *topic = NULL;
    const tb_cli_option options[] = {
        {.name = "COMMAND", .help = "The command to explain; none for them all.", .text = &topic},
    };
    const tb_cli_command command = {
        .name = call->name,
        .description = "Explain the program, and list its commands; or explain one command, as "
                       "its --help does.",
        .options = options,
        .option_count = TB_CLI_COUNT_OF(options)};
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;

    if (tb_cli_parse(&command, call->count, call->arguments, &outcome) != TB_CLI_OK)
    {
        return tb_command_finish(call, &outcome);
    }
    if (topic == NULL)
    {
        tb_command_help_to(call->registry, call->program, call->io->output,
                           call->io->output_context, tb_command_colors(call, TB_PROCESS_OUTPUT));
        return EXIT_SUCCESS;
    }
    const char *const line[] = {call->program->name, topic, "--help"};
    return tb_command_dispatch(call->registry, call->program, line, 1, line + 2, call->io);
}

/* `NAME version`: what `NAME --version` writes. */
static int tb_command_version(const tb_command_call *call)
{
    const tb_cli_command command = {.name = call->name,
                                    .description = "Write the program's name and version, as "
                                                   "--version does."};
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;

    if (tb_cli_parse(&command, call->count, call->arguments, &outcome) != TB_CLI_OK)
    {
        return tb_command_finish(call, &outcome);
    }
    if (call->program->version == NULL)
    {
        tb_command_error(call, "%s has no version", call->program->name);
        return EXIT_FAILURE;
    }
    (void)tb_command_print(call, "%s %s\n", call->program->name, call->program->version);
    return EXIT_SUCCESS;
}

tb_command_registry *tb_command_registry_create(void)
{
    tb_command_registry *const registry = (tb_command_registry *)tb_calloc(1, sizeof(*registry));
    const tb_command help = {.name = "help",
                             .summary = "Explain the program, or one of its commands.",
                             .run = tb_command_help,
                             .version = 1};
    const tb_command version = {.name = "version",
                                .summary = "Write the program's version.",
                                .run = tb_command_version,
                                .version = 1};

    (void)tb_command_register(registry, &help);
    (void)tb_command_register(registry, &version);
    return registry;
}
