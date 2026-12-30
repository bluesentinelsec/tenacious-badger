# Command lines

`badger/cli.h` reads a program's command line into its variables, writes
its help, and says what is wrong with a command line that is wrong. It is
modeled on Python's argparse and on the command lines of `git`, `npm`, and
`cargo`: a program has options, arguments, and commands, and each command
has its own.

## Declaring a command line

A program declares what it accepts as data. Each option or argument is a
`tb_cli_option` whose destination is one of the program's variables; which
destination is set says what kind of entry it is:

| Destination | Takes | Writes |
| --- | --- | --- |
| `flag` | nothing | `true` |
| `counter` | nothing | one more each time, for `-vvv` |
| `text` | any text | the argument itself, borrowed |
| `integer` | `42`, `-7`, `0x2A`, within `minimum` to `maximum` when they differ | the value |
| `number` | a finite decimal | the value |
| `choice` | one of `choices` | its index |
| `texts` | any text, each time it is given | appended to an array of `capacity`, with `*count` |
| `rest` | nothing: it ends the command line | every argument after it, word for word, with `*count` |

A `text` option with an `alone` may be given without a value, and then takes that text:
`--github` and `--github public` are both right. An argument that follows it is its value.

A `rest` option is a **terminator**, as gdb's `--args` is: nothing after it
is read as the command's own, so a program it runs gets its flags and `--`
too. Only a long option may be one. `badger/command.h` declares the one
every command of `badger` that runs a program uses, `--args`
(`tb_command_args_option()`).

An entry with a `short_name`, `long_name`, or `single_dash` is an option. An entry without any of these is
a positional argument, named by `name`. An argument with `texts` takes all
the arguments that are left, and comes last.

```c
static int64_t jobs = 4;   /* The default: what the variable holds. */
static const char *target = NULL;
static bool release = false;

static const tb_cli_option build_options[] = {
    {.short_name = 'j', .long_name = "jobs", .integer = &jobs, .minimum = 1, .maximum = 64,
     .name = "N", .help = "Run N jobs at once."},
    {.long_name = "release", .flag = &release, .help = "Build optimized."},
    {.name = "TARGET", .text = &target, .required = true, .help = "What to build."},
};
```

A `tb_cli_command` holds a table of entries and a table of the commands below
it. The program is the outermost command; its `name` is the program's name,
or, when NULL, the first argument's file name without `.exe`. A program with
a `version` accepts `--version`. A command may name a function to `run`.

## Reading it

```c
tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
if (tb_cli_parse(&program, (size_t)count, arguments, &outcome) != TB_CLI_OK)
{
    return tb_cli_finish(&outcome);
}
/* outcome.command is the command chosen; the variables hold the values. */
```

`tb_cli_run()` does both, then calls the chosen command's `run`, and returns
the status to exit with.

The command line may hold:

- **Options:**
  - short ones, which group: `-v`, `-vq`;
  - long ones: `--verbose`;
  - a value in either form: `-j4`, `-j 4`, `--jobs=4`, `--jobs 4`.
- **Arguments,** in the order the command declares them, between and after
  options.
- **`--`,** after which everything is an argument. `-` alone and negative
  numbers are arguments too.
- **A command's name,** which chooses it. After it, the options of the
  program and of every command chosen on the way are still accepted; a
  command's own option hides one of the same name above it.

A value that begins with `-`, other than a negative number, is not taken as
the value of the option before it: `--output --verbose` is an error, so a
forgotten value is caught. Write `--output=--verbose` for that name.

Use `.single_dash = "c:v"` for `-c:v libx264`. An exact match wins over a
short-option group. Other groups and attached values such as `-xzf archive.tar.gz`
and `-Iinclude` keep their usual meaning. For hundreds of sibling commands,
sort the table by `strcmp(name)` and set `.commands_sorted = true` on its parent
to use binary search.

## Environment and config files

A destination starts with its caller-supplied default. Set an option's
`.environment` and `.config_key` to opt into other sources. The first
available source supplies the value in this order: command line,
environment, config file, destination default. Normal conversion,
range and choice checks also apply to values from those sources.

```c
const char *path = NULL, *profile = "local";
tb_fs_buffer storage = {0};
const tb_cli_option options[] = {
    {.long_name = "config", .text = &path},
    {.long_name = "profile", .text = &profile,
     .environment = "APP_PROFILE", .config_key = "profile"},
};
const tb_cli_command program = {
    .name = "tool", .options = options, .option_count = TB_CLI_COUNT_OF(options),
    .config_path = &path, .config_storage = &storage,
};
```

With `profile = "staging"` in the file, `tool --config settings.conf`
selects staging. Setting `APP_PROFILE=prod` selects prod, and adding
`--profile test` selects test. Read the destinations after a successful
parse. Call `tb_fs_buffer_free(&storage)` after using them, including on
parse errors. Argument and environment strings also borrow their source
storage. Keep the environment stable while using borrowed values.

Config files support flat `key=value` lines, optional surrounding quotes,
blank lines, and whole-line `#` comments. The file limit is 1 MiB. The first
matching key supplies the value for an option. Unbound keys are ignored.
Flags accept `true` and `false`. A repeated text option takes its values from
the command line when present, or one fallback string. A parse without a
config file reads argv into caller-provided storage without allocating.

## Shell completion

Call `tb_cli_write_completion(&program, shell, sink, context)` to write a
registration script for `bash`, `zsh`, `fish`, or `powershell`. Source the
output in that shell (after `compinit` for Zsh). The generated script offers
commands and option names for the selected command, including inherited
options. The function returns false if the shell or a declaration's spelling
cannot be represented. See [the acceptance tests](../tests/core/cli_benchmark_test.c)
for complete declarations and command lines.

## What the user sees

`-h` and `--help` are accepted by every command. The help is wrapped at 80
columns:

```
usage: tool build [options] TARGET [FILE...]

Build a target.

arguments:
  TARGET                      What to build.
  FILE                        Sources to build it from.

options:
  -h, --help                  Show this help and exit.
  -j, --jobs N                Run N jobs at once. (1 to 64; default: 4)
      --release               Build optimized.

options of tool:
  -v, --verbose               Say more.
```

The help shows each option's range, choices, how often it may repeat, and
its default. A default is shown for text, integers, numbers, and choices
that are not required.

A description or epilog is paragraphs, each ended by a blank line, and
each wrapped. A paragraph that begins with a space is preformatted and
keeps its lines, so a list of examples stays a list:

```c
.epilog = "Examples:\n\n"
          "  tool build game\n"
          "  tool build --release game\n\n",
```

### Help, in any case, wherever it is given

[Decision 0017](decisions/0017-help-everywhere.md) holds for every program
built on this module:

- **`-h` and `--help` are matched in any case**: `--HELP`, `--Help` and `-H`
  are help too. `-H` stays a command's own when it declares it, as curl's
  header option is. No other option ignores case, `--version` included.
  `tb_cli_is_help()` tells a program that looks at its arguments before it
  parses them whether one asks for help.
- **Help wins wherever it is given**, before `--` or a terminator: after
  other options, and after a mistake. `tool build --jbos --help` explains
  `build`; `tool build -- --help` gives `--help` to `build` as an argument.
  `--version` wins the same way.
- **A command parses first**, before it checks anything else of its command
  line or acts, so that help does nothing more than write the help.

### Errors

A wrong command line gets the usage, one line that says what is wrong, and
where to learn more. Where a name is near what was typed, it is offered:

```
usage: tool [options] <command> ...
tool: error: unknown option '--jbos'; did you mean '--jobs'?
Run 'tool --help' for more.
```

`tb_cli_finish()` writes the help or version to standard output and an error
to standard error. It returns `EXIT_SUCCESS`, or `TB_CLI_EXIT_USAGE` (2) after
an error, as argparse and most command-line programs do. Nothing here ends
the process: the program returns the status from `main`.
`tb_cli_write_help()` and `tb_cli_write_usage()` write to any sink, and
`tb_cli_finish_to()` finishes as `tb_cli_finish()` does, to sinks of the
caller's.

A program of many commands, `badger <command> <arguments>...`, is built on
these with `badger/command.h`: see [the badger command line](badger.md).

## Contracts

A declaration that cannot be read is a contract violation, caught by an
assertion when it is parsed. That includes:

- an entry with no destination or two;
- `-h`, `--help` in any case, or, by a program with a version, `--version`
  declared by the program;
- a name used twice in one command;
- a required argument after an optional one;
- an argument after one that takes all the rest;
- a command with both arguments and commands.

A command declares at most 128 entries, and commands nest at most 8 deep.

Messages and help are UTF-8. Arguments are not checked for UTF-8, because a
file name on Linux or macOS need not be. On Windows, the C runtime gives
`main` its arguments in the system's code page, not in UTF-8: get them from
`tb_process_get_arguments()` ([command-line arguments](platforms.md#command-line-arguments))
and parse those.

```c
int main(int count, char **values)
{
    tb_arguments arguments = TB_ARGUMENTS_INIT;
    int status = EXIT_FAILURE;
    if (!tb_process_get_arguments(count, values, &arguments))
    {
        return EXIT_FAILURE;
    }
    status = tb_cli_run(&program, arguments.count, arguments.values, NULL);
    tb_process_release_arguments(&arguments);
    return status;
}
```

## What a command-line program stands on

A command line is one of the things a console program needs. The others
are primitives of their own, each usable alone, and
`examples/file_transform` uses them all ([examples](examples.md)):

| Need | Where |
| --- | --- |
| The arguments, as UTF-8 | `tb_process_get_arguments` ([platforms](platforms.md#command-line-arguments)) |
| The environment | `badger/environment.h` ([platforms](platforms.md#the-environment)) |
| Standard input and output as streams | `tb_stream_open_standard` ([streams](streams.md#the-standard-streams)) |
| A path from an argument | `tb_path_from_string` ([paths](paths.md)) |
| Being asked to stop | `badger/shutdown.h` ([platforms](platforms.md#being-asked-to-stop)) |
| Cancelling long work | `badger/cancel.h` ([streams](streams.md#cancellation)) |
| Progress | `badger/progress.h`, below |
| Commands, tested in the process | `badger/command.h` ([tools](tools.md)) |

A program asked to stop by Ctrl+C that has nothing to put away needs none
of this: the system ends it. One that writes a file makes a token with
`tb_cancel_create_for_shutdown()`, gives it to its copies, and removes what
is half written when a copy says it was cancelled.

### Progress

Public declaration: `include/badger/progress.h`. Long work says how far it
is, and the library draws it where a person is watching:

```
copying [###############---------------]  50% 2.0 GiB/4.0 GiB 96.3 MiB/s 0:21
```

| Mode | What is written |
| --- | --- |
| `TB_PROGRESS_LINE` | One line, redrawn in place: a carriage return, the line, and an erase to the end of the line. For a terminal |
| `TB_PROGRESS_PLAIN` | A whole line, ended by a line feed, each time, and a last one that says what was done and how long it took. For a log |
| `TB_PROGRESS_SILENT` | Nothing |

- With a total, a line holds a bar, the percentage, the amounts, the rate
  and the time left; without one, the amount and the rate. Amounts are
  bytes in binary units, or plain counts.
- **It never draws more often than its interval**, a tenth of a second for
  a line and five seconds for plain lines unless the options say otherwise,
  so reporting costs a reading of the clock.
- **It cleans up.** `tb_progress_finish` and `tb_progress_cancel` erase the
  line a terminal shows, so the next thing written is not drawn over the
  remains of a bar.
- A line keeps to the width it is given, one column less than the
  terminal's: the bar gives way first.

`tb_progress_begin` is the **primitive**: the caller names a sink, a mode,
a width and, for tests, a clock, and nothing is asked of the process. A
test draws on a virtual [terminal](terminal.md) and checks the bytes.
`tb_progress_begin_standard` is the **productivity layer**, built on it: it
draws a line on standard output or standard error when that is a terminal
that shows escape sequences, and otherwise does what the caller chose,
nothing or plain lines. `tb_stream_copy_with` takes a function that is
given the bytes copied, which is what `tb_progress_update` wants.

## The engine's programs

The studio (`tb_host_main()`), `badger-data` and `badger-shaderc` declare
their command lines with this module. The studio's options include
`--renderer NAME`, `--frames COUNT`, `--set NAME=VALUE`, and
`--log-file FILE`. The last sends standard output and standard error to the
file for the chosen command ([logging](logging.md#writing-the-log-to-a-file)).
Help, version information and parsing errors use the original streams. The
program parses its command line with `tb_cli_parse()`, moves its
output, and then runs the command chosen, where `tb_cli_run()` would do the
first and the last together:

```c
tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
if (tb_cli_parse(&program, arguments.count, arguments.values, &outcome) != TB_CLI_OK)
{
    return tb_cli_finish(&outcome);
}
if (log_file != NULL && !tb_process_write_output_to(log_file))
{
    (void)tb_fmt_print_error("program: error: --log-file %s: the file could not be made\n",
                             log_file);
    return EXIT_FAILURE;
}
return outcome.command->run(&outcome, NULL);
```

## Checking the benchmark ladder

Run the following against a built tree. The acceptance cases check parsed
values and selected commands through the public API.

| Benchmark | Coverage |
| --- | --- |
| 1, 2, 3, 9, 11 | The `core_cli.*` suite covers defaults, conversion, required arguments, clusters, variadic arguments, command help, usage and typo suggestions. |
| 4, 5, 6, 8, 13 | The `cli_ladder.*` suite checks compiler include/define accumulation, Cargo choices and diagnostics, both FFmpeg single-dash spellings, and Git, tar, curl and Docker parsing. |
| 7 | The kubectl case selects every one of 512 children and checks both get and apply. The release benchmark measures the same number of siblings in declaration order and sorted order. |
| 10 | The Docker case declares a subcommand with two short flags, one long flag, three value options and a required image in fewer than 50 lines. |
| 12 | Generate Bash, Zsh, Fish and PowerShell registrations from the tree. Tests check subcommand and inherited option scope. |
| 14 | The random-argv case mixes arbitrary byte strings with valid options, clusters, malformed tokens and empty arguments. Each repetition uses a new seed. |
| 15 | The layered-source case reads a temporary file and checks default, file, environment and CLI precedence. |

```text
tb_tests "core_cli.*" "cli_ladder.*"
tb_bench --repeats 5 cli
tb_tests_sanitized --repeat 1000 cli_ladder.random_argv
```

The last command parses two million generated argument vectors. On Windows
the sanitizer build uses AddressSanitizer. Use a release build for timing,
since debug builds also check declarations on every parse. Rebuild binary
consumers when upgrading to 0.4.0 because the option and command structures
gained fields.
