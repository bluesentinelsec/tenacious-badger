# The `badger` command line

`badger` is a program of commands, `badger <command> <arguments>...`, as
`go`, `cargo`, `git` and `npm` are ([decision
0010](decisions/0010-go-shaped-toolchain.md)). With no command it opens the
studio, as it always has.

```
badger                          # the studio: the home screen of demos
badger studio --demo shapes     # the studio, playing a demo at once
badger --demo shapes            # the same: options first are the studio's
badger demos                    # every demo, with its category
badger help                     # every command
badger help studio              # one command's options, as `badger studio --help`
badger version                  # the version, as `badger --version`
badger --log-file out.log demos # any command's output in a file
```

## Commands

| Command | Does |
| --- | --- |
| `studio` | Opens the studio. Its options are in [the studio](demo.md). |
| `demos` | Lists every demo: its name, its category and its title. |
| `help [COMMAND]` | Explains the program and lists its commands, or explains one command. |
| `version` | Writes `badger` and its version. |

## The shape of a command line

- **`badger [options] COMMAND [arguments]...`** runs a command. Everything
  after the command's name is the command's own: its options, its
  arguments, and its `--help`.
- **The program's own options** come before the command's name, as
  `git -C DIR status` has them, and apply to whatever command runs:

  | Option | Does |
  | --- | --- |
  | `--log-file FILE` | Writes the command's output, the log included, to this file in place of standard output and standard error, which nothing reads under Proton |
  | `-h`, `--help` | Writes the help: the usage, the options and every command |
  | `--version` | Writes `badger` and its version |

- **No command** opens the studio. A command line that begins with an option
  that is not one of the program's own, such as `badger --demo shapes`, is
  the studio's. That keeps every command line written before there were
  commands working: the build's card capture, CI's play tests and the
  documented `--demo NAME --card`.
- **An unknown command** is an error that names the nearest:
  `badger: error: unknown command 'demso'; did you mean 'demos'?`.

## A program's arguments: `--args`

A command that runs a program (`badger run` now; `badger test` and
`badger debug` later) takes the program's arguments after `--args`, as gdb
does, and nowhere else. Every word after it is the program's, word for
word, flags and `--` included; `--args` last gives none. A word or a `--`
before it is a usage error that says to use `--args`:
`badger run: error: use --args to pass arguments to the program`.

`badger/command.h` makes this one rule for every such command:
`tb_command_args_option()` declares `--args` (badger/cli.h's terminator,
`rest`), and `tb_command_check_args()` refuses what comes before it.

## Exit codes

| Code | Means |
| --- | --- |
| 0 | Success, help, or the version. |
| 1 | The command failed, and said why on standard error. |
| 2 | The command line is wrong: an unknown command or option, or a missing or bad value. The usage and the error are on standard error. |

A command that runs a program exits with that program's code. These are
Go's codes: 2 for usage, as `go` and argparse give it.

## Commands are a runtime API

Every command is a C API of the runtime first, and `badger.exe` is a thin
front end, so the studio's GUI and the command line cannot disagree
(principle 7). The program is built on `badger/command.h`:

- **A registry of commands** (`tb_command_registry`). An entry has a name, a
  one-line summary, the function that runs it, a context and a version.
  `tb_command_register()` adds one at build time or while the program runs,
  `tb_command_unregister()` removes one so that another can take its place,
  and `tb_command_at()` lists them in the order of their names. Adding a
  command never means editing a central list (principle 8).
- **`help` and `version` are built in**: a new registry holds them, as
  entries like any other. `help COMMAND` runs `COMMAND --help`, as Cargo's
  does, and `version` writes what `--version` writes, as Cargo's does.
- **`tb_command_main()`** reads the program's own options with
  `badger/cli.h`, calls the program's `start`, then runs the command named,
  or the default one. Each command reads its own arguments with
  `badger/cli.h`, under its full name: errors begin `badger studio: error:`.
- **Each call has its streams** (`tb_command_io`): the process's standard
  output and standard error, or sinks that a test reads.

```c
static int greet(const tb_command_call *call)
{
    const char *who = "world";
    const tb_cli_option options[] = {{.name = "WHO", .text = &who, .help = "Whom to greet."}};
    const tb_cli_command command = {.name = call->name, .options = options,
                                    .option_count = TB_CLI_COUNT_OF(options)};
    tb_cli_outcome outcome = TB_CLI_OUTCOME_INIT;
    if (tb_cli_parse(&command, call->count, call->arguments, &outcome) != TB_CLI_OK)
    {
        return tb_command_finish(call, &outcome);
    }
    tb_command_print(call, "hello, %s\n", who);
    return EXIT_SUCCESS;
}
```

The host (`badger/host.h`) registers `studio` and `demos`, and a host
application adds its own through `tb_host_program::commands`.

## Where it follows Go and Cargo

| Behavior | Follows |
| --- | --- |
| `badger <command> <arguments>...`, a command's arguments its own | Go and Cargo |
| The program's own options before the command, `badger --log-file FILE demos` | `go -C`, `git -C` |
| No command and no default: the help on standard error, status 2 | Go |
| `help COMMAND` is `COMMAND --help` | Cargo |
| `version` writes what `--version` writes, `badger X.Y.Z` | Cargo |
| Exit codes 0, 1 and 2 | Go |
| An unknown command names the nearest | Cargo and git |
| A program's arguments after `--args`, and only there | gdb |

`badger` with no command opening the studio is our own: `go` and `cargo`
have nothing to open.
