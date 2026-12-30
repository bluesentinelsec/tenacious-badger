/* `badger repl`: the Ruby REPL (badger/ruby_repl.h) in the current
 * directory, whose scripts `require` reads, as irb and node's REPL are. On
 * a terminal it edits with Emacs's keys, completes with Tab and colors as
 * the --color policy says; from a pipe it reads entries plainly; and with
 * --keys it is handed keystrokes with no terminal, as its tests drive it.
 * The history is kept in repl_history under badger's home, BADGER_HOME or
 * ~/.badger, unless --no-history. -C, badger's own option, runs it
 * elsewhere. */
#include "host_commands.h"

#include "badger/cli.h"
#include "badger/command.h"
#include "badger/dependencies.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/process.h"
#include "badger/ruby_repl.h"
#include "badger/terminal.h"
#include "badger/text.h"
#include "badger/utf8.h"

#include <stdbool.h>
#include <stddef.h>

/* Bytes enough for a path. */
#define TB_REPL_PATH_CAPACITY 4096
/* The history's file, under badger's home. */
#define TB_REPL_HISTORY_FILE "repl_history"
/* The longest line read from a pipe or a file; a longer one is cut. */
#define TB_REPL_LINE_CAPACITY 65536

/* The command's streams as the REPL's console: what entries print and what
 * the REPL says go where the command writes, and what it reads, entries
 * and `gets` alike, comes a line at a time from the command's input. */
typedef struct tb_host_repl_streams
{
    const tb_command_call *call;
    /* The line read and not yet given, with its line ending put back. */
    char line[TB_REPL_LINE_CAPACITY];
    size_t length;
    size_t given;
} tb_host_repl_streams;

static bool tb_host_repl_write(void *context, tb_script_stream stream, const char *bytes,
                               size_t length)
{
    const tb_command_call *call = ((const tb_host_repl_streams *)context)->call;
    if (stream == TB_SCRIPT_ERROR)
    {
        call->io->error(call->io->error_context, bytes, length);
    }
    else
    {
        call->io->output(call->io->output_context, bytes, length);
    }
    return true;
}

/* Gives what is left of the line read, reading the next when it is all
 * given; 0 bytes at the end of the input. */
static bool tb_host_repl_read(void *context, char *bytes, size_t capacity, size_t *length)
{
    tb_host_repl_streams *streams = (tb_host_repl_streams *)context;
    *length = 0;
    if (streams->given == streams->length)
    {
        size_t read = 0;
        streams->given = 0;
        streams->length = 0;
        if (!tb_command_read_line(streams->call, streams->line, sizeof(streams->line) - 1, &read))
        {
            return true;
        }
        streams->line[read] = '\n';
        streams->length = read + 1;
    }
    while (*length < capacity && streams->given < streams->length)
    {
        bytes[*length] = streams->line[streams->given];
        (*length)++;
        streams->given++;
    }
    return true;
}

static bool tb_host_repl_flush(void *context)
{
    tb_command_flush(((const tb_host_repl_streams *)context)->call);
    return true;
}

/* Hands the REPL each keystroke of the text: words apart, each a keystroke
 * (C-r, Tab, Space, Enter) or else text typed a character at a time. 2 for
 * keys that are not UTF-8. */
static int tb_host_repl_keys(const tb_command_call *call, tb_ruby_repl *repl, const char *keys)
{
    tb_text_splitter words = tb_text_split(tb_text_from_cstr(keys), TB_TEXT(" "));
    tb_text word = {0};
    while (!tb_ruby_repl_ended(repl) && tb_text_split_next(&words, &word))
    {
        tb_keystroke key = TB_ZERO;
        size_t count = 0;
        if (word.length > 0 && tb_keystroke_parse(word, &key, 1, &count, NULL))
        {
            (void)tb_ruby_repl_key(repl, &key);
            continue;
        }
        for (size_t offset = 0; offset < word.length && !tb_ruby_repl_ended(repl);)
        {
            uint32_t scalar = 0;
            size_t next = 0;
            if (!tb_utf8_decode(word.bytes, word.length, offset, &scalar, &next))
            {
                return tb_command_usage_error(call, "the keys are not UTF-8");
            }
            key = TB_KEYSTROKE_CHAR(scalar, 0);
            (void)tb_ruby_repl_key(repl, &key);
            offset = next;
        }
    }
    tb_command_flush(call);
    return tb_ruby_repl_exit_status(repl);
}

/* Reads entries from the terminal when a person is at it, or else from the
 * command's input a line at a time. */
static int tb_host_repl_interactive(const tb_command_call *call, tb_ruby_repl *repl,
                                    tb_host_repl_streams *streams)
{
    tb_terminal *terminal = NULL;
    tb_terminal_error error = TB_ZERO;
    /* A paste is text typed, newlines and all, never entries run a line at
     * a time. */
    tb_terminal_options options = TB_TERMINAL_OPTIONS_INIT;
    options.bracketed_paste = true;
    if (!call->io->interactive || tb_terminal_open(&options, &terminal, &error) != TB_TERMINAL_OK)
    {
        return tb_ruby_repl_run_plain(repl, tb_host_repl_read, streams);
    }
    const int status = tb_ruby_repl_run(repl, terminal, &error);
    tb_terminal_close(terminal);
    if (status == 1 && error.message[0] != '\0')
    {
        tb_command_error(call, "the terminal failed: %s", error.message);
    }
    return status;
}

int tb_host_command_repl(const tb_command_call *call)
{
    const char *keys = NULL;
    bool no_history = false;
    bool gui = false;
    const tb_cli_option options[] = {
        {.long_name = "gui",
         .help = "Open the REPL in a window, the studio's Ruby REPL plugin, as `studio --plugin "
                 "repl` does.",
         .flag = &gui},
        {.long_name = "no-history",
         .help = "Keep no history in a file: neither read it nor write it.",
         .flag = &no_history},
        {.short_name = 'k',
         .long_name = "keys",
         .name = "KEYS",
         .help = "Press these keys with no terminal, and print each entry and what it gives: "
                 "words apart, each a keystroke (Tab, C-r, Space, Enter) or else text to type.",
         .text = &keys},
    };
    const tb_cli_command command = {
        .name = call->name,
        .description =
            "Evaluate Ruby as it is typed, as irb does: each entry's value is printed after =>, "
            "and its local variables are kept for the next. Scripts of the current directory are "
            "required by their paths, as in a tool project. Tab completes names, Ctrl+R searches "
            "the history, and an unfinished entry goes on to the next line. .help lists the "
            "REPL's commands.\n\n"
            "The history is kept in repl_history under BADGER_HOME, or ~/.badger. With standard "
            "input a pipe or a file, entries are read from it without editing.\n\n",
        .epilog = "Examples:\n\n"
                  "  badger repl\n"
                  "  echo 'puts(6 * 7)' | badger repl\n"
                  "  badger repl --no-history --keys 'x=[1,2] Enter x.su Tab Enter'\n"
                  "  badger repl --gui"
                  "\n\n",
        .options = options,
        .option_count = TB_CLI_COUNT_OF(options),
    };
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    if (tb_cli_parse(&command, call->count, call->arguments, &outcome) != TB_CLI_OK)
    {
        return tb_command_finish(call, &outcome);
    }
    if (gui && (keys != NULL || no_history))
    {
        tb_command_error(call, "--gui takes neither --keys nor --no-history");
        return TB_CLI_EXIT_USAGE;
    }
    if (gui)
    {
        return tb_host_open_plugin(call, "repl");
    }
    char directory[TB_REPL_PATH_CAPACITY] = {0};
    const size_t length = tb_process_current_directory(directory, sizeof(directory));
    if (length == 0 || length >= sizeof(directory))
    {
        tb_command_error(call, "the current directory could not be read");
        return 1;
    }
    char home[TB_REPL_PATH_CAPACITY] = {0};
    char history[TB_REPL_PATH_CAPACITY] = {0};
    bool keeps_history = false;
    if (!no_history && tb_dependencies_home(home, sizeof(home)) == TB_DEPENDENCIES_OK)
    {
        const size_t written =
            tb_fmt_buffer(history, sizeof(history), "%s/%s", home, TB_REPL_HISTORY_FILE);
        keeps_history = written > 0 && written < sizeof(history);
    }
    tb_host_repl_streams *streams = (tb_host_repl_streams *)tb_calloc(1, sizeof(*streams));
    streams->call = call;
    const tb_script_console console = {tb_host_repl_write, tb_host_repl_read, tb_host_repl_flush,
                                       streams};
    tb_ruby_repl_options repl_options = {0};
    repl_options.directory = directory;
    repl_options.console = &console;
    repl_options.history_path = keeps_history ? history : NULL;
    repl_options.color = tb_command_colors(call, TB_PROCESS_OUTPUT);
    repl_options.echo = keys != NULL;
    tb_ruby_repl *repl = NULL;
    const tb_script_result made = tb_ruby_repl_create(&repl_options, &repl);
    if (made != TB_SCRIPT_OK)
    {
        tb_command_error(call, "the REPL's script state could not be made (%s)",
                         tb_script_result_name(made));
        tb_free(streams);
        return 1;
    }
    const int status = keys != NULL ? tb_host_repl_keys(call, repl, keys)
                                    : tb_host_repl_interactive(call, repl, streams);
    tb_ruby_repl_destroy(repl);
    tb_free(streams);
    return status;
}
