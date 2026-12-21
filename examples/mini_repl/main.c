/* A REPL wired from the editing primitives: an edit buffer, a line history,
 * a completion and a keymap, joined by an edit context. Its language is a
 * few commands over named values:
 *
 *     > set greeting hello, world
 *     > get greeting
 *     hello, world
 *     > names
 *     greeting
 *
 * An entry that ends in a backslash goes on to the next line. Tab completes
 * a command at the start of an entry and a name after one; Ctrl+R searches
 * what was entered; `keys` lists every key and what it does.
 *
 * The same primitives drive it two ways. On a terminal, the line editor
 * (badger/line_editor.h) draws it, given this program's history, completion
 * and keymap. With `--keys`, there is no terminal at all: each keystroke is
 * handed to the edit context, as a GUI's REPL would hand it the keys of its
 * window, and what each entry gives is printed. That is how its tests drive
 * it. It is the reference application of library benchmark T (the REPL
 * primitives) and an independent consumer of them: it needs no window, no
 * GPU and no Ruby.
 *
 * Exit status: 0 once the input ends or `quit` is entered; 1 when the
 * terminal fails; 2 for a wrong command line or keys that cannot be read. */
#include "badger/cli.h"
#include "badger/completion.h"
#include "badger/edit_actions.h"
#include "badger/fmt.h"
#include "badger/line_editor.h"
#include "badger/process.h"
#include "badger/text.h"
#include "badger/text_builder.h"
#include "badger/utf8.h"

#include <stdbool.h>
#include <stdlib.h>

#define NAMES_MAX 32
#define NAME_SIZE 32
#define VALUE_SIZE 128
#define EXIT_USAGE 2

static const char *keys_text = NULL;
static const tb_cli_option options[] = {
    {.short_name = 'k',
     .long_name = "keys",
     .text = &keys_text,
     .name = "KEYS",
     .help = "Press these keys with no terminal, and print what each entry gives: words "
             "apart, each a keystroke (C-r, Tab, Space, Enter) or else text to type."},
};
static const tb_cli_command program = {
    .name = "mini_repl",
    .version = "0.1.0",
    .description = "A REPL of named values, wired from the editing primitives.\n\n",
    .options = options,
    .option_count = TB_CLI_COUNT_OF(options)};

static const char *const commands[] = {"set", "get", "names", "keys", "help", "quit"};

/* The language's state: named values. */
typedef struct named_values
{
    char names[NAMES_MAX][NAME_SIZE];
    char texts[NAMES_MAX][VALUE_SIZE];
    size_t count;
    bool quit;
} named_values;

/* The REPL: the primitives, and the language. */
typedef struct repl
{
    tb_edit_buffer *buffer;
    tb_line_history *history;
    tb_completion *completion;
    tb_keymap *keymap;
    tb_edit_context *context;
    named_values state;
} repl;

/* --- The language --------------------------------------------------------- */

static bool is_command(tb_text word, const char *command)
{
    return tb_text_equal(word, tb_text_from_cstr(command));
}

/* The index of a name, or `count` when it has none. */
static size_t find_name(const named_values *state, tb_text name)
{
    for (size_t index = 0; index < state->count; index++)
    {
        if (tb_text_equal(name, tb_text_from_cstr(state->names[index])))
        {
            return index;
        }
    }
    return state->count;
}

static void set_value(named_values *state, tb_text name, tb_text text, tb_text_builder *output)
{
    size_t index = find_name(state, name);
    if (name.length == 0 || name.length >= NAME_SIZE || text.length >= VALUE_SIZE)
    {
        tb_text_builder_append(output, TB_TEXT("usage: set NAME VALUE, a name of at most 31 "
                                               "bytes and a value of at most 127\n"));
        return;
    }
    if (index == state->count)
    {
        if (state->count == NAMES_MAX)
        {
            tb_text_builder_append(output, TB_TEXT("there is no room for another name\n"));
            return;
        }
        state->count++;
    }
    (void)tb_fmt_buffer(state->names[index], NAME_SIZE, "%.*s", (int)name.length, name.bytes);
    (void)tb_fmt_buffer(state->texts[index], VALUE_SIZE, "%.*s", (int)text.length, text.bytes);
}

/* Runs one entry, appending what it prints. An entry of several lines is
 * one entry: its backslashes and line feeds are spaces. */
static void evaluate(repl *on, tb_text entry, tb_text_builder *output)
{
    tb_text_builder joined = TB_TEXT_BUILDER_INIT;
    for (size_t index = 0; index < entry.length; index++)
    {
        const bool joins = entry.bytes[index] == '\\' || entry.bytes[index] == '\n';
        tb_text_builder_append_byte(&joined, joins ? ' ' : entry.bytes[index]);
    }
    const tb_text line = tb_text_trim(tb_text_builder_text(&joined), TB_TEXT(" "));
    const size_t space = tb_text_find(line, 0, line.length, TB_TEXT(" "));
    const size_t command_end = space == SIZE_MAX ? line.length : space;
    const tb_text command = tb_text_sub(line, 0, command_end);
    const tb_text rest = tb_text_trim(tb_text_sub(line, command_end, line.length), TB_TEXT(" "));
    const size_t rest_space = tb_text_find(rest, 0, rest.length, TB_TEXT(" "));
    const size_t name_end = rest_space == SIZE_MAX ? rest.length : rest_space;
    const tb_text name = tb_text_sub(rest, 0, name_end);
    if (command.length == 0)
    {
        /* Nothing entered: nothing to do. */
    }
    else if (is_command(command, "set"))
    {
        set_value(&on->state, name,
                  tb_text_trim(tb_text_sub(rest, name_end, rest.length), TB_TEXT(" ")), output);
    }
    else if (is_command(command, "get"))
    {
        const size_t index = find_name(&on->state, name);
        if (index == on->state.count)
        {
            (void)tb_text_builder_append_format(output, "no value is named '%.*s'\n",
                                                (int)name.length, name.bytes);
        }
        else
        {
            (void)tb_text_builder_append_format(output, "%s\n", on->state.texts[index]);
        }
    }
    else if (is_command(command, "names"))
    {
        for (size_t index = 0; index < on->state.count; index++)
        {
            (void)tb_text_builder_append_format(output, "%s\n", on->state.names[index]);
        }
    }
    else if (is_command(command, "keys"))
    {
        tb_keymap_write_help(on->keymap, output);
    }
    else if (is_command(command, "help"))
    {
        tb_text_builder_append(output, TB_TEXT("set NAME VALUE, get NAME, names, keys, quit\n"));
    }
    else if (is_command(command, "quit"))
    {
        on->state.quit = true;
    }
    else
    {
        (void)tb_text_builder_append_format(output, "unknown command '%.*s'; try help\n",
                                            (int)command.length, command.bytes);
    }
    tb_text_builder_release(&joined);
}

/* --- The primitives, wired ------------------------------------------------- */

/* Commands at the start of an entry, and the names after one. */
static void complete(tb_completion *completion, const tb_completion_request *request, void *user)
{
    const named_values *state = user;
    const bool first_word =
        tb_text_trim(tb_text_sub(request->text, 0, request->start), TB_TEXT(" ")).length == 0;
    for (size_t index = 0; first_word && index < TB_CLI_COUNT_OF(commands); index++)
    {
        const tb_completion_candidate candidate = {.text = tb_text_from_cstr(commands[index]),
                                                   .tag = TB_TEXT("command")};
        (void)tb_completion_add(completion, &candidate);
    }
    for (size_t index = 0; !first_word && index < state->count; index++)
    {
        const tb_completion_candidate candidate = {.text = tb_text_from_cstr(state->names[index]),
                                                   .description =
                                                       tb_text_from_cstr(state->texts[index]),
                                                   .tag = TB_TEXT("name")};
        (void)tb_completion_add(completion, &candidate);
    }
}

/* An entry ending in a backslash goes on. */
static bool is_whole(tb_text entry, void *user)
{
    (void)user;
    return !tb_text_ends_with(entry, TB_TEXT("\\"));
}

static void repl_open(repl *on)
{
    tb_edit_buffer_create(NULL, &on->buffer);
    tb_line_history_create(NULL, &on->history);
    tb_completion_create(NULL, &on->completion);
    const tb_completion_source source = {.name = "repl",
                                         .description = "Commands, then names.",
                                         .function = complete,
                                         .user = &on->state};
    (void)tb_completion_add_source(on->completion, &source);
    tb_keymap_create(NULL, &on->keymap);
    tb_edit_actions_bind_emacs(on->keymap);
    const tb_edit_context_options context = {.buffer = on->buffer,
                                             .history = on->history,
                                             .completion = on->completion,
                                             .multiline = true,
                                             .is_complete = is_whole};
    tb_edit_context_create(&context, &on->context);
}

static void repl_close(repl *on)
{
    tb_edit_context_destroy(on->context);
    tb_keymap_destroy(on->keymap);
    tb_completion_destroy(on->completion);
    tb_line_history_destroy(on->history);
    tb_edit_buffer_destroy(on->buffer);
}

/* --- With no terminal: keys handed to the edit context --------------------- */

static void press(repl *on, tb_keymap_state *state, const tb_keystroke *key,
                  tb_text_builder *output)
{
    const tb_edit_signal signal = tb_edit_context_key(on->context, on->keymap, state, key);
    if (signal == TB_EDIT_SIGNAL_ACCEPT)
    {
        const tb_text entry = tb_edit_buffer_text(on->buffer);
        (void)tb_text_builder_append_format(output, "> %.*s\n", (int)entry.length, entry.bytes);
        (void)tb_line_history_add(on->history, entry, 0);
        evaluate(on, entry, output);
        tb_edit_context_reset(on->context);
    }
    else if (signal == TB_EDIT_SIGNAL_LIST_COMPLETIONS)
    {
        for (size_t index = 0; index < tb_completion_count(on->completion); index++)
        {
            const tb_text text = tb_completion_at(on->completion, index)->display;
            (void)tb_text_builder_append_format(output, "%.*s  ", (int)text.length, text.bytes);
        }
        tb_text_builder_append_byte(output, '\n');
    }
    else if (signal == TB_EDIT_SIGNAL_END)
    {
        on->state.quit = true;
    }
}

static int run_keys(repl *on, tb_text keys)
{
    tb_text_builder output = TB_TEXT_BUILDER_INIT;
    tb_keymap_state state = TB_KEYMAP_STATE_INIT;
    tb_text_splitter words = tb_text_split(keys, TB_TEXT(" "));
    tb_text word = {0};
    while (!on->state.quit && tb_text_split_next(&words, &word))
    {
        tb_keystroke key = {0};
        size_t count = 0;
        if (word.length > 0 && tb_keystroke_parse(word, &key, 1, &count, NULL))
        {
            press(on, &state, &key, &output);
            continue;
        }
        /* Not a keystroke: text, typed a character at a time. */
        for (size_t offset = 0; offset < word.length && !on->state.quit;)
        {
            uint32_t scalar = 0;
            size_t next = 0;
            if (!tb_utf8_decode(word.bytes, word.length, offset, &scalar, &next))
            {
                (void)tb_fmt_print_error("mini_repl: the keys are not UTF-8\n");
                tb_text_builder_release(&output);
                return EXIT_USAGE;
            }
            key = TB_KEYSTROKE_CHAR(scalar, 0);
            press(on, &state, &key, &output);
            offset = next;
        }
    }
    (void)tb_process_write(TB_PROCESS_OUTPUT, output.bytes, output.length);
    tb_text_builder_release(&output);
    return EXIT_SUCCESS;
}

/* --- On a terminal, or reading lines from a pipe ---------------------------- */

static int run_lines(repl *on)
{
    const tb_line_editor_options editor_options = {.history = on->history,
                                                   .completion = on->completion,
                                                   .keymap = on->keymap,
                                                   .multiline = true,
                                                   .is_complete = is_whole,
                                                   .continuation_prompt = ". "};
    tb_line_editor *editor = NULL;
    tb_line_editor_create(&editor_options, &editor);
    tb_terminal *terminal = NULL;
    const bool interactive = tb_terminal_open(NULL, &terminal, NULL) == TB_TERMINAL_OK;
    int status = EXIT_SUCCESS;
    while (!on->state.quit)
    {
        const char *line = NULL;
        size_t length = 0;
        const tb_line_result result =
            interactive ? tb_line_editor_read(editor, terminal, "> ", &line, &length, NULL)
                        : tb_line_editor_read_plain(editor, NULL, NULL, &line, &length);
        if (result == TB_LINE_INTERRUPTED)
        {
            continue;
        }
        if (result != TB_LINE_OK)
        {
            status = result == TB_LINE_END ? EXIT_SUCCESS : EXIT_FAILURE;
            break;
        }
        tb_text_builder output = TB_TEXT_BUILDER_INIT;
        evaluate(on, tb_text_make(line, length), &output);
        (void)tb_process_write(TB_PROCESS_OUTPUT, output.bytes, output.length);
        tb_text_builder_release(&output);
    }
    tb_terminal_close(terminal);
    tb_line_editor_destroy(editor);
    return status;
}

int main(int count, char **values)
{
    tb_arguments arguments = TB_ARGUMENTS_INIT;
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    repl on = {0};
    int status = EXIT_FAILURE;

    if (!tb_process_get_arguments(count, values, &arguments))
    {
        return EXIT_FAILURE;
    }
    if (tb_cli_parse(&program, arguments.count, arguments.values, &outcome) != TB_CLI_OK)
    {
        status = tb_cli_finish(&outcome);
    }
    else
    {
        repl_open(&on);
        status = keys_text != NULL ? run_keys(&on, tb_text_from_cstr(keys_text)) : run_lines(&on);
        repl_close(&on);
    }
    tb_process_release_arguments(&arguments);
    return status;
}
