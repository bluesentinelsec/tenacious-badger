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
badger plugins                  # every native plugin, with what it reads and writes
badger studio --plugin repl     # one plugin by itself, with no home screen
badger help                     # every command
badger help studio              # one command's options, as `badger studio --help`
badger version                  # the release and its commit: `badger 0.14.1+0cdd6bbbb405`
badger --log-file out.log demos # any command's output in a file
badger new                      # a new project in C, asking for what it needs
badger new --name "Weather Report" --yes   # the same, asking nothing
badger -C tools init --directory weather   # init is new; -C runs it in tools/
badger run --args Seattle       # run the project here, given "Seattle"; in C, built first
badger -C tools/weather run     # run one elsewhere
badger test                     # run the project's tests
badger build                    # build a project in C, or ship a tool in Ruby
badger build --release          # the same project, as it ships
badger build --engine 0.14.0    # with another badger library, this once
badger release                  # tag the project's version, which has GitHub publish it
badger pack --directory art -o art.bpk   # directories in one file for a program to read
badger upgrade                  # move a project in C to the newest badger library
badger build --data archive --obfuscate   # its data beside it, obfuscated
badger test --run Greeting      # only those whose names hold "Greeting"
badger test --json              # the report as JSON, for a program
badger doc                      # the project's documentation, as go doc shows Go's
badger doc --symbol Greeting.greet   # one symbol's; -s is short for --symbol
badger repl                     # Ruby evaluated as it is typed, in the project here
badger repl --gui               # the same in a window: the studio's REPL plugin
badger format                   # format the project's Ruby in place
badger fmt -c                   # list what is not formatted, and fail; for CI
```

## Commands

| Command | Does |
| --- | --- |
| `studio` | Opens the studio. Its options are in [the studio](demo.md). |
| `demos` | Lists every demo: its name, its category and its title. |
| `plugins` | Lists every native plugin: its name, its version and its title, and what it reads and writes ([plugins](plugins.md)). |
| `selftest` | Checks that this badger is whole, without a window: its runtime library loads, and its home, pause and options screens build from its content. An export runs it to prove that it starts and carries its files ([releasing](releasing.md)). |
| `new`, `init` | Creates a project: [badger new](#badger-new). `init` is the same command. |
| `run [--debug] [--release] [--engine ENGINE] [--args ARGUMENTS...]` | Runs the project in the current directory, in C built first: [badger run](#badger-run). |
| `build [--debug] [--release] [--engine ENGINE]` | Builds a project in C and writes its program's path ([projects](projects.md#building-running-and-testing-it)), or ships a tool in Ruby as one native program: [badger build](#badger-build). |
| `package [--debug] [--no-check] [--engine ENGINE]`, `dist` | Packages a project in C for people to download, and writes its archive's path ([projects](projects.md#packaging-it)). For a tool in Ruby it is `badger build`, with its options. `dist` is the same command. |
| `test [--debug] [--release] [--engine ENGINE] [--run TEXT] [--list] [--failed] ...` | Runs the tests of the project in the current directory, in C built first: [badger test](#badger-test), and [choosing tests](projects.md#choosing-tests) in C. |
| `release [--dry-run]` | Tags the version that `project.json` says and pushes the tag, from which the project's workflow builds and publishes it: [releasing it](projects.md#releasing-it). In that workflow, `--check TAG` and `--publish TAG` do their parts. |
| `pack --directory DIR... --output FILE` | Packs directories into one compressed file, obfuscated where a password or a key is given, which a program mounts as it does [its own files](projects.md#its-files). |
| `upgrade [--engine ENGINE]` | Moves a project in C to the newest badger library, or to the one named: [badger upgrade](#badger-upgrade). |
| `doc [--symbol SYMBOL] [--unexported] [--all] [--src] [--json]` | Shows the documentation of the project in the current directory: [badger doc](#badger-doc). |
| `format [--check \| -c] [--diff \| -d]`, `fmt` | Formats the Ruby of the project in the current directory: [badger format](#badger-format). `fmt` is the same command. |
| `repl [--no-history] [--keys KEYS] [--gui]` | Evaluates Ruby as it is typed, in the current directory: [badger repl](#badger-repl). |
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
  | `-C DIR` | Runs the command as if it were started in `DIR`, as `go -C`, `git -C` and `cargo -C` do |
  | `--quiet`, `--verbose` | Says less, or more |
  | `--color auto\|always\|never` | Colors the output, [as decision 0019 says](#color): `auto`, the default, colors each stream at a terminal unless `NO_COLOR` is set, as [no-color.org](https://no-color.org) asks |
  | `--log-file FILE` | Writes the command's output, the log included, to this file in place of standard output and standard error, which nothing reads under Proton |
  | `-h`, `--help` | Writes the help: the usage, the options and every command; `--HELP` and `-H` too |
  | `--version` | Writes `badger` and its version |

- **No command** opens the studio. A command line that begins with an option
  that is not one of the program's own, such as `badger --demo shapes`, is
  the studio's. That keeps every command line written before there were
  commands working: the build's card capture, CI's play tests and the
  documented `--demo NAME --card`.
- **An unknown command** is an error that names the nearest:
  `badger: error: unknown command 'demso'; did you mean 'demos'?`.

## Help

Every command, and `badger` itself, shows its help ([decision
0017](decisions/0017-help-everywhere.md)):

- **On `--help` or `-h`, in any case**: `badger new --HELP` and
  `badger new -H` are `badger new --help`. Only help ignores case.
- **Wherever it is given**, before `--args`: `badger new --name x --colour
  --help` shows `new`'s help, not the mistake. Help does nothing else: `badger
  new --help` never asks a question and never creates a file, and `badger run
  --help` runs nothing. After `--args`, `--help` is the program's.
- **The same from `help`**: `badger help new` writes what `badger new --help`
  writes.
- **To standard output, with status 0.** The examples at the end of a
  command's help keep their lines.

A wrong command line is written to standard error, with status 2: the
usage, one line of error, and where to learn more.

```
usage: badger new [options]
badger new: error: unknown option '--colour'; did you mean '--color'?
Run 'badger new --help' for more.
```

A test runs every command `badger --help` lists with each spelling, in an
empty directory, and checks that the help is all that happens.

## badger new

`badger new`, or `badger init`, creates a project, as
[docs/badger-new.md](badger-new.md) specifies: a game or a command-line tool in
C ([projects](projects.md)), or a command-line tool in Ruby.

- **Every value is a named flag**: `--name`, `--type`, `--language`, `--version`,
  `--description`, `--publisher`, `--license`, and the derived `--binary`,
  `--copyright`, `--id`, `--module`, `--directory`, `--vcs`, `--github`, `--ci` and `--engine`. Each is
  given once, in any order. There are no positional arguments.
- **At a terminal**, the seven values a project must have and that were not given are asked for, each
  with a default that Enter accepts and its flag named. A wrong answer says
  why and is asked again. Then a summary shows every value by its flag, and
  `edit` changes a derived one before anything is written. Ending the input
  (Ctrl+D, or Ctrl+Z on Windows) cancels it.
- **Without a terminal, or with `--yes`**, nothing is asked: each value comes
  from its flag or its default, and a wrong one is a usage error.
- **`--dry-run`** shows what would be made and makes nothing.
- **What it makes** has `project.json`, a manifest written in full by the data
  model; `README.md`; `.gitignore` and `.gitattributes`; a thin entry point; and,
  unless `--no-scaffold` leaves it out, example code with its test beside it. In C
  the layout is decision 0056's, and the entry point `src/main.c`. In Ruby it is
  decision 0011's, and the entry point `main.rb`, which hands `main(args)` to
  `<Namespace>::Internal::Cli::App`. They are written beside the destination,
  and moved into place at the end, so a failure leaves nothing.
- **Where**: `--directory`, by default `./<binary>`, which must not exist or
  must be empty. One that holds only `.git` counts as empty, and its
  repository is kept.

### Names, versions and licenses

Each rule `badger new` checks is a runtime API of its own, which the
manifest's own checks share:

| API | Does |
| --- | --- |
| `badger/naming.h` | Derives the binary and the directory from the display name, keeping case: "Weather Report" gives `Weather-Report`; folds accented letters; refuses Windows device names and the names badger keeps (`badger`, `test`, `example`); suggests a name for one refused; makes and checks the lowercase identifier and module path |
| `badger/semver.h` | Reads a semantic version to the letter of Semantic Versioning 2.0.0, with a reason and a place for each refusal, and orders two by precedence |
| `badger/license.h` | Checks an SPDX license identifier or expression, or `proprietary`, and suggests the nearest: `GPL` suggests `GPL-3.0-only` and `GPL-3.0-or-later` |

`badger/project_new.h` holds the values of a new project, their defaults and
their rules, and writes it; `badger new` is its front end on the command
line.

### Version control

Repositories are made through backends, function tables registered by
name (`badger/vcs.h`), so another system is one more registration. The
`git` backend runs the user's own `git` through `tb_process_run()`; `none`
makes nothing. `--vcs` defaults to `git` when it is found and the
destination is not inside a repository already, as Cargo's does, and to
`none` otherwise.

## badger run

`badger run` runs the tool project in the current directory, as `go run .`
and `cargo run --` run theirs. It is the front end of `tb_tool_run()`
(`badger/tool.h`, [tools](tools.md)):

- **It checks first.** A directory without a project, a manifest that is
  wrong, a feature the engine does not carry, a missing `main.rb` or
  `main`, and a syntax error are each a diagnostic on standard error, in
  decision 0010's one shape, and badger exits 1.
- **It grants only what the manifest declares** (decision 0009): a tool
  that calls on a feature it did not declare meets `Badger::FeatureMissing`,
  as its shipped build would.
- **The program's arguments** are its `main(args)` and `ARGV`: everything
  after `--args`, word for word, as gdb's `--args` gives them, and nothing
  else ([below](#a-programs-arguments---args)). `badger run --args
  --verbose Seattle` gives `main` both; `badger run Seattle` and
  `badger run -- Seattle` are usage errors that say to use `--args`.
- **Its streams and its exit code are badger's.** Its standard input,
  output and error are badger's own, and badger exits with its code: 0
  when `main` returns, what `exit(code)` gives, and 1 for an exception it
  did not rescue, written with its backtrace.
- **`-C DIR`**, badger's own option, runs a project elsewhere:
  `badger -C tools/weather run`.

A project whose `type` is not `tool` is not run as one: `project.json:1:1:
error: a project of type "app" is not a tool, which runs main(args): set
"type": "tool" [tool-type]`. A project in C is
built first, and an app is one that runs: [projects](projects.md#building-running-and-testing-it)
has what `run`, `test` and `build` do for it.

## badger test

`badger test` runs the tests of the tool project in the current directory,
as `go test` and `cargo test` run theirs. It is the front end of
`tb_tool_test()` (`badger/tool.h`, [tools](tools.md#testing-a-tool)):

- **Every `*_test.rb` of the project** is a test file, beside the code it
  tests, in `lib/`, `internal/` or anywhere else, at any depth (decision
  0011); there is no `test/` directory, and no `main_test.rb`. A directory
  whose name begins with `.` or `_`, and `out/`, are not searched.
- **A test** is a public method whose name begins with `test_`, of a class
  under `Badger::Test`, the small test library defined in C
  ([the cheat sheet](ruby-cheatsheet.md#badgertest)).
- **It checks first, and grants only what the manifest declares**, as
  `badger run` does: each test file runs in a script state of its own,
  headless, with the project's features and no others.
- **It reports each test**, `PASS`, `FAIL` or `ERROR` with its file and
  name; under one that did not pass, the file and line of the assertion,
  or the exception and its backtrace, and what the test wrote; then a
  summary. A file that does not load is an `ERROR` of its own.
- **`--run TEXT`** runs only the tests whose names, as
  `WeatherReport::GreetingTest#test_greets_a_name`, hold the text.
- **`--json`** writes the report as one JSON document.
- **It exits 0** when every test passes, and when there are none; and 1
  otherwise.

## badger build

`badger build`, or `badger package` or `badger dist`, ships the tool in Ruby
in the current directory as one native program for the machine it runs on,
as [docs/badger-build.md](badger-build.md) specifies ([decision
0022](decisions/0022-badger-build.md)). It is the front end of
`tb_build_run()` (`badger/build.h`):

- **It checks first:** the target, the manifest, the key flags, `main.rb`,
  every file's syntax, and the C compiler and CMake it needs, each a
  diagnostic that says what to fix or install.
- **The program carries** the bytecode of `main.rb`, `lib/` and `internal/`,
  never a test, and the files of `data/`, compiled in (`--data embed`, the
  default) or in `<binary>.bpk` beside it (`--data archive`); and the
  runtime with only the declared features, built once and cached.
- **`--obfuscate`** obfuscates the data with a key compiled in hidden, from
  `--key-file`, `--password`, `--password-file`, `BADGER_PACKAGE_PASSWORD`
  or `--random-key`. The manifest's `"build"` holds the defaults the flags
  override.
- **It writes** `out/dist/<binary>-<version>-<os>-<arch>/` with the
  program, LICENSE, NOTICES and README.md, its `.zip` or `.tar.gz`, the
  archive's `.sha256`, and the dist manifest for `badger get`.

## badger upgrade

`badger upgrade` moves the project in C or C++ in the current directory to a newer badger
library ([the badger it is built with](projects.md#the-badger-it-is-built-with)). It is the
front end of `tb_project_upgrade()` (`badger/project_build.h`):

- **Nothing else moves a project.** A release changes no project that was built before it.
- **`--engine`** names the one to move to, newer or older. The same flag means the same on every
  command: `badger new --engine` starts a project with it, `badger upgrade --engine` moves the
  project to it, and `build`, `run`, `test` and `package` use it once.
- **It checks first** that the engine is there. One that is not leaves the project as it was.
- **It upgrades the library, not `badger`**, which is downloaded. So a tool in Ruby, which
  `badger` itself runs, has nothing to upgrade.

## badger format

`badger format`, or `badger fmt`, formats the Ruby of the project in the
current directory, as `go fmt` and `cargo fmt` format theirs; its whole
specification is [badger format](badger-format.md). It is the front end of
`tb_ruby_format_tree()` ([the Ruby formatter](ruby-format.md#a-projects-tree)):

- **Every `.rb` file of the project**, tests included, is written in one
  layout with one spelling of each thing; hidden directories, those whose
  names begin with `_`, and `out/` are left alone.
- **By default it formats in place**, each file replaced whole, and lists
  the files it changed.
- **`--check`** (`-c`) lists the files that are not formatted, and
  **`--diff`** (`-d`) shows how they would change; neither changes a file, and each exits 1
  when there is one, so CI runs `badger format --check`.
- **What the formatter cannot fix** is reported on standard error as
  `file:line:column: error: message [rule]`, and makes it exit 1.

## badger doc

`badger doc` shows the documentation of the project in the current
directory, as `go doc` shows Go's; [badger-doc](badger-doc.md) specifies
it. It is the front end of `badger/doc.h` ([doc](doc.md)):

- **Without `--symbol`**, the project: its namespace and module path, its
  description, then every module and class with its summary.
- **`--symbol SYMBOL`**, or `-s`, in go doc's forms (`Greeting`,
  `Cli::App`, `Greeting.greet`, `App#run`): its declaration and doc, then
  its members' summaries; an ambiguous symbol lists its candidates.
- **`--unexported`** (`-u`) shows what is not exported, **`--all`** (`-a`)
  every member's whole doc, **`--src`** the source, and **`--json`** the
  whole index.

Every argument is a named flag, each with a one-letter abbreviation where
one is obvious ([decision 0014](decisions/0014-named-flags.md)).

## badger repl

`badger repl` evaluates Ruby as it is typed, as `irb` does; [repl](repl.md)
is its guide. It is the front end of `badger/ruby_repl.h`
([decision 0041](decisions/0041-ruby-repl.md)):

- **In the current directory.** `require("lib/ship")` reads the
  directory's `lib/ship.rb`, as `badger run` reads a tool project's, and
  `-C DIR` runs it elsewhere. Every feature the build carries is granted.
- **On a terminal it edits**, with Emacs's keys, Tab completion and colors;
  **from a pipe or a file it reads** entries plainly; and **`--keys KEYS`**
  presses keys with no terminal, printing each entry and what it gives, as
  the tests drive it.
- **The history** is kept in `repl_history` under `BADGER_HOME`, or
  `~/.badger`, unless **`--no-history`**.
- **Its exit code** is what `exit(n)` or `.exit n` gives, and 0 when the
  input ends.
- **`--gui` opens it in a window**: the studio's Ruby REPL plugin
  ([plugins](plugins.md)) by itself, as `badger studio --plugin repl` does,
  in the same directory and with the same history. `exit` closes it.

## A program's arguments: `--args`

A command that runs a program (`badger run` now; `badger debug` later)
takes the program's arguments after `--args`, as gdb
does, and nowhere else. Every word after it is the program's, word for
word, flags and `--` included; `--args` last gives none. A word or a `--`
before it is a usage error that says to use `--args`:
`badger run: error: use --args to pass arguments to the program`, then
`Run 'badger run --help' for more.`

`badger/command.h` makes this one rule for every such command:
`tb_command_args_option()` declares `--args` (badger/cli.h's terminator,
`rest`), and `tb_command_check_args()` refuses what comes before it, unless
help is asked for there.

## Color

Console messages are colored by default ([decision
0019](decisions/0019-console-color.md)), by one policy in the runtime,
`badger/color.h`:

| What | Colored |
| --- | --- |
| A diagnostic, `file:line:column: error: message [rule]`, and a command's or a usage error | The place bold, `error:` red, `warning:` yellow, `note:` dim, the `[rule]` dim |
| Help | `usage:`, `options:`, `commands:` and the other headings bold; option and command names bold cyan |
| `badger test` | `PASS` green, `FAIL` red, `ERROR` yellow, and the summary's `ok` green or `FAIL` red |
| `badger format --diff` | The `---` and `+++` lines bold, `@@` lines dim, removed lines red, added lines green |
| `badger new` | `Created` green, a refused answer's mark red, the summary's name bold, a warning yellow and an aside dim |

Standard output and standard error are decided each on its own, so
`badger test > report.txt` writes a plain report while its errors are red at
the terminal:

- **`--color never`** colors nothing, and **`--color always`** colors
  everything, a pipe and a file included. Either may come after the command,
  as `badger new --color never`, and holds for the whole process.
- **`--color auto`**, the default, colors a stream when `NO_COLOR` is unset
  or empty; when `FORCE_COLOR` or `CLICOLOR_FORCE` is set, not empty and not
  `0`, whatever the stream is; and otherwise only when the stream is a
  terminal whose `TERM` is not `dumb`. On Windows, badger turns on the
  console's virtual-terminal processing, and writes plain text to a console
  that refuses it.

What a project's own program writes, under `badger run` or in a test, is
never colored or changed, and neither is `--json`.

## Exit codes

| Code | Means |
| --- | --- |
| 0 | Success, help, or the version. |
| 1 | The command failed, and said why on standard error. |
| 2 | The command line is wrong: an unknown command or option, or a missing or bad value. The usage, the error and where to learn more are on standard error. |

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
  It parses before anything else, so that help wins; a wrong command line
  it finds beyond the parser's checks is reported with
  `tb_command_usage_error()`, in the parser's shape.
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

The host (`badger/host.h`) registers `studio`, `demos`, `plugins` and `selftest`, and a host
application adds its own through `tb_host_program::commands`, and its native
plugins through `tb_host_program::plugins`.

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
| `--help` wins wherever it is given; errors end with where to learn more | GNU, [clig.dev](https://clig.dev) |
| `badger -C DIR` | Go, git and Cargo |
| `run`, its exit code badger's | `go run .`, `cargo run` |
| `build`, one self-contained program | `go build`, `cargo build --release`, PyInstaller |
| `test`, tests beside the code, `--run` and `--json` | `go test`, `go test -run`, `go test -json` |
| `doc`, a symbol in go doc's forms, unexported, all, source | `go doc`, with `ri`'s `#` |
| `new` makes `0.1.0`, `--vcs git` by default but none inside a repository, `init` | Cargo |
| A module path as the project's identity; Windows device names refused | Go |
| Questions with defaults at a terminal, `--yes` | npm |
| A program's arguments after `--args`, and only there | gdb |

`badger` with no command opening the studio is our own: `go` and `cargo`
have nothing to open.
