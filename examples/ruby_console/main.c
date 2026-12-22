/* A program's developer console: the Ruby REPL (badger/ruby_repl.h) embedded
 * in a program of its own, as a game embeds a console to poke at itself
 * while it runs. The program keeps a thermostat in C, and gives it to Ruby
 * as a class defined in C, so that the console reads and sets it:
 *
 *     >> Thermostat.target
 *     => 20.0
 *     >> Thermostat.target = 22.5
 *     => 22.5
 *     >> .status
 *     target 22.5, heating
 *
 * `.status` is a command of the program's, beside the REPL's own (`.help`
 * lists them). Tab completes Thermostat's methods; Ctrl+R searches what was
 * entered. The REPL makes its own Ruby state, and the program defines its
 * class there; a program with a state of its own gives it in the options
 * instead.
 *
 * On a terminal the REPL edits each entry; from a pipe it reads them
 * plainly; with `--keys` there is no terminal at all, and each keystroke is
 * handed to the REPL, as a GUI hands it the keys of its window. That is how
 * its tests drive it. It is an independent consumer of the REPL: it needs
 * no window, no GPU and no host.
 *
 * Exit status: what `exit` gives, 0 once the input ends; 1 when the REPL
 * cannot start; 2 for a wrong command line. */
#include "badger/cli.h"
#include "badger/fmt.h"
#include "badger/process.h"
#include "badger/ruby_repl.h"
#include "badger/text.h"
#include "badger/utf8.h"

#include <stdbool.h>
#include <stdlib.h>

#define EXIT_USAGE 2

/* What the program keeps, which the console reads and sets. */
typedef struct thermostat
{
    double target;
    double room;
} thermostat;

static thermostat the_thermostat = {20.0, 18.5};

/* Thermostat.target */
static void thermostat_target(tb_script_call *call, void *context)
{
    const thermostat *keeping = context;
    tb_script_return_float(call, keeping->target);
}

/* Thermostat.target = degrees */
static void thermostat_set_target(tb_script_call *call, void *context)
{
    thermostat *keeping = context;
    double degrees = 0.0;
    if (!tb_script_call_float(call, 0, &degrees))
    {
        return;
    }
    if (degrees < 5.0 || degrees > 30.0)
    {
        tb_script_call_raise(call, "Thermostat::OutOfRange", "a target is from 5 to 30 degrees");
        return;
    }
    keeping->target = degrees;
    tb_script_return_float(call, degrees);
}

/* Thermostat.room */
static void thermostat_room(tb_script_call *call, void *context)
{
    const thermostat *keeping = context;
    tb_script_return_float(call, keeping->room);
}

static const tb_script_method thermostat_methods[] = {
    {.name = "target", .function = thermostat_target, .singleton = true},
    {.name = "target=", .function = thermostat_set_target, .arguments = 1, .singleton = true},
    {.name = "room", .function = thermostat_room, .singleton = true},
};

/* .status: a command of the program's, in C. */
static void status_command(tb_ruby_repl *repl, tb_text argument, void *user)
{
    (void)argument;
    const thermostat *keeping = user;
    char line[96] = {0};
    const size_t length = tb_fmt_buffer(line, sizeof(line), "target %.1f, %s\n", keeping->target,
                                        keeping->room < keeping->target ? "heating" : "idle");
    tb_ruby_repl_write(repl, TB_SCRIPT_OUTPUT, tb_text_make(line, length));
}

/* Hands the REPL each keystroke: words apart, each a keystroke (Tab, C-r,
 * Space, Enter) or else text typed a character at a time. */
static int press_keys(tb_ruby_repl *repl, const char *keys)
{
    tb_text_splitter words = tb_text_split(tb_text_from_cstr(keys), TB_TEXT(" "));
    tb_text word = {0};
    while (!tb_ruby_repl_ended(repl) && tb_text_split_next(&words, &word))
    {
        tb_keystroke key = {0};
        size_t count = 0;
        if (tb_keystroke_parse(word, &key, 1, &count, NULL))
        {
            (void)tb_ruby_repl_key(repl, &key);
            continue;
        }
        size_t offset = 0;
        uint32_t scalar = 0;
        size_t next = 0;
        while (offset < word.length &&
               tb_utf8_decode(word.bytes, word.length, offset, &scalar, &next))
        {
            key = TB_KEYSTROKE_CHAR(scalar, 0);
            (void)tb_ruby_repl_key(repl, &key);
            offset = next;
        }
    }
    return tb_ruby_repl_exit_status(repl);
}

/* On a terminal, edited; from a pipe, plainly. */
static int read_entries(tb_ruby_repl *repl)
{
    tb_terminal *terminal = NULL;
    tb_terminal_options options = TB_TERMINAL_OPTIONS_INIT;
    options.bracketed_paste = true;
    if (!tb_process_input_is_terminal() ||
        tb_terminal_open(&options, &terminal, NULL) != TB_TERMINAL_OK)
    {
        return tb_ruby_repl_run_plain(repl, NULL, NULL);
    }
    const int status = tb_ruby_repl_run(repl, terminal, NULL);
    tb_terminal_close(terminal);
    return status;
}

int main(int count, char **values)
{
    tb_arguments arguments = TB_ARGUMENTS_INIT;
    if (!tb_process_get_arguments(count, values, &arguments))
    {
        return EXIT_FAILURE;
    }
    const char *keys = NULL;
    const tb_cli_option options[] = {
        {.short_name = 'k',
         .long_name = "keys",
         .text = &keys,
         .name = "KEYS",
         .help = "Press these keys with no terminal: words apart, each a keystroke (C-r, Tab, "
                 "Space, Enter) or else text to type."},
    };
    const tb_cli_command command = {
        .name = "ruby_console",
        .version = "0.1.0",
        .description = "A program's developer console: Ruby, with a thermostat to set.\n\n",
        .options = options,
        .option_count = TB_CLI_COUNT_OF(options)};
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    if (tb_cli_parse(&command, arguments.count, arguments.values, &outcome) != TB_CLI_OK)
    {
        tb_process_release_arguments(&arguments);
        return tb_cli_finish(&outcome);
    }

    /* The REPL's opinions, each a field: its prompt, its history file and
     * its colors among them. A console of a program keeps no history. */
    tb_ruby_repl_options repl_options = {0};
    repl_options.color = keys == NULL && tb_process_output_is_terminal();
    repl_options.echo = keys != NULL;
    repl_options.banner = keys != NULL ? "" : "The thermostat's console. .status, or Ruby.";
    tb_ruby_repl *repl = NULL;
    if (tb_ruby_repl_create(&repl_options, &repl) != TB_SCRIPT_OK)
    {
        (void)tb_fmt_print_error("ruby_console: the REPL could not start\n");
        tb_process_release_arguments(&arguments);
        return EXIT_FAILURE;
    }

    tb_script *script = tb_script_session_script(tb_ruby_repl_session(repl));
    const tb_script_class thermostat_class = {.name = "Thermostat",
                                              .methods = thermostat_methods,
                                              .method_count = 3,
                                              .context = &the_thermostat};
    const tb_ruby_repl_command status = {"status", "Say what the thermostat is doing.",
                                         status_command, &the_thermostat};
    if (tb_script_define_class(script, &thermostat_class) != TB_SCRIPT_OK ||
        tb_script_define_error(script, "Thermostat::OutOfRange") != TB_SCRIPT_OK ||
        !tb_ruby_repl_add_command(repl, &status))
    {
        (void)tb_fmt_print_error("ruby_console: %s\n", tb_script_last_error(script)->message);
        tb_ruby_repl_destroy(repl);
        tb_process_release_arguments(&arguments);
        return EXIT_FAILURE;
    }

    const int exit_status = keys != NULL ? press_keys(repl, keys) : read_entries(repl);
    tb_ruby_repl_destroy(repl);
    tb_process_release_arguments(&arguments);
    return exit_status;
}
