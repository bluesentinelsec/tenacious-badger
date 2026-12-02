# `badger new`: the command-line experience

**Status:** the specification `badger new` is built to (decision 0010). The author
settled it on 2026-11-30, with these points from their review:
- **Names keep their case.** "Weather Report" becomes the directory `Weather-Report`, and the program `Weather-Report.exe` on Windows.
- **Every mandatory field is asked for**, with a sane default, so a user can press Enter through every question.
- **`badger init` is an alias of `badger new`.**
- **Version control** is git only for now, run as a subprocess, behind an interface that lets other backends be added later.

`badger new` bootstraps an idiomatic badger-ruby project for rapid
application development. A newcomer gets from nothing to a running, tested,
shippable command-line tool by pressing Enter a few times. An expert does
the same with one line of flags.

The near-term milestone covers command-line tools only (`--type tool`). The
other types appear here only to show that the design has room for them.

---

## 1. What the other toolchains do

| | `cargo new` / `cargo init` | `go mod init` | `gonew` | `npm init` |
| --- | --- | --- | --- | --- |
| **Prompts?** | Never | Never | Never | Yes, unless `-y` |
| **Project type** | `--bin` (default), `--lib` | None | Given by the template | Given by the initializer (`npm init react-app`) |
| **Name** | Positional path, or `--name` | Positional module path | Positional module path | Prompted, defaults to the directory |
| **Version** | Fixed `0.1.0` | None (tags) | None | Prompted; `--init-version`, default `1.0.0` |
| **Author** | No longer filled in (`authors` deprecated) | None | None | `--init-author-name`, `--init-author-url` |
| **License** | None | None | None | Prompted; `--init-license`, default `ISC` |
| **Version control** | `--vcs git\|hg\|pijul\|fossil\|none`; git by default, none when already inside a repository | None | None | None (you run `git init` yourself) |
| **Existing directory** | `new` needs a new path; `init` adopts the current directory and keeps your files | `go.mod` must not exist | Must be empty | Adds fields and keeps existing ones |
| **Templates** | None | None | Any module is a template | Any `create-*` package |
| **Accept all defaults** | Always, since it never asks | Always | Always | `-y`, `--yes` |
| **Shared flags** | `-q`, `-v`, `--color`, `-C`, `--config` | (go's build flags) | None | `--scope`, `-w` (workspaces) |
| **Name rules** | Letters, digits, `-` and `_`; a valid identifier, not a keyword; crates.io adds ASCII only, at most 64 characters, no Windows device names | Slash-separated elements; letters, digits, `-` `.` `_` `~`; no Windows device names; fetchable paths need a dot in the first element; `/vN` from version 2 | Go's | npm's |

**Where badger differs from all of them:** every argument is a named flag,
so a command line reads like a filled-in form:

```text
badger new --name "Weather Report" --type tool --version 0.1.0
```

**What badger takes from each:**
- **From Cargo:**
  - a fixed `0.1.0` starting version;
  - `--vcs`, including skipping repository creation inside an existing repository;
  - a short "Created …" message, and the quiet, verbose and color flags.
- **From Go:**
  - the module path as the identity of a package, fetched from where it lives;
  - Windows device-name checks;
  - `-C <dir>`;
  - `gonew` as the model for templates later.
- **From npm:**
  - asking questions with defaults when a person is at the terminal;
  - `--yes`.

---

## 2. The shape of the command

```text
badger new  [--flag value]...
badger init [--flag value]...       the same command: init is an alias of new
```

- **Every value is a named flag.** There are no positional arguments, and the flags may come in any order.
- **Every field a project needs is asked for** when a person is at the terminal, unless its flag was given. Each question shows a sane default, so Enter accepts it. With no terminal, or with `--yes`, every field takes its default.
- **The project type is `--type`:**
  - `tool` is the default and the only type in this milestone;
  - `app`, `library` and `plugin` come later.

```text
badger new
badger new --name "Weather Report"
badger new --name "Weather Report" --type tool --version 0.1.0
badger new --name "Weather Report" --description "Prints today's forecast" --license MIT --yes
badger init --directory .              # make the current, empty directory a project
```

---

## 3. The interactive experience

### Nothing given: badger asks, and Enter accepts every default

```text
$ badger new

Let's create a badger project. Press Enter to accept the value in brackets.

  Name (--name)                 [My Tool] › Weather Report
  Type (--type)                 [tool] ›
  Version (--version)           [0.1.0] ›
  Description (--description)   [A command-line tool made with badger.] › Prints today's forecast for a city
  Publisher (--publisher)       [Michael Long] ›
  License (--license)           [MIT] ›

  ┌ Weather-Report ──────────────────────────────────────────────
  │ --type          tool (a command-line program)
  │ --name          Weather Report
  │ --binary        Weather-Report        (the program: Weather-Report.exe on Windows)
  │ --version       0.1.0
  │ --description   Prints today's forecast for a city
  │ --publisher     Michael Long
  │ --copyright     Copyright 2026 Michael Long
  │ --license       MIT
  │ --id            io.github.michaellong.weather-report
  │ --module        github.com/michaellong/weather-report
  │ --directory     ./Weather-Report
  │ --vcs           git
  └──────────────────────────────────────────────────────────────

  Create it? [Y/n/edit] ›

Created tool `Weather-Report` in ./Weather-Report

  To make the same project without questions:
    badger new --name "Weather Report" --description "Prints today's forecast for a city" --yes

Next:
  cd Weather-Report
  badger run --args Seattle    run it, passing "Seattle" to main(args)
  badger test                  run its tests
  badger build                 ship it as one program, in out/dist
```

**Why it is shaped this way:**
- **Six questions, each a press of Enter if the default will do.** These are the fields that decision 0010 makes mandatory for software that ships.
- **Each question names its flag** (`Name (--name)`), so the prompts teach the flags. The finished run prints the one-line command that would make the same project without questions.
- **The summary lists every value by its flag**, the derived ones included, so what is shown is exactly what could be typed. Derived values can be changed with `edit`.
- **Nothing is written until the user says yes.**
- **Defaults come from what the user already has:**
  - the publisher from git's `user.name`, or `Unknown Publisher` without one, which the summary flags as a warning;
  - the handle in `--id` and `--module` from git's `github.user` if it is set, otherwise from the publisher's name, normalized;
  - with `--directory` given, the name defaults to that directory's name. So `badger init --directory .` in `weather/` suggests `Weather`.

### Some flags given: badger asks only for the rest

```text
$ badger new --name "Weather Report" --license Apache-2.0
  Type (--type)                 [tool] ›
  Version (--version)           [0.1.0] ›
  Description (--description)   [A command-line tool made with badger.] ›
  Publisher (--publisher)       [Michael Long] ›
  …summary…
  Create it? [Y/n/edit] ›
```

### Changing a derived value

```text
  Create it? [Y/n/edit] › edit

  Which one?  --binary  --copyright  --id  --module  --directory  --vcs
  › --module
  --module   [github.com/michaellong/weather-report] › github.com/bluesentinelsec/weather

  Create it? [Y/n/edit] ›
```

### When an answer is wrong, it says why and asks again

```text
  Name (--name)                 [My Tool] › 3D!!
  ✗ A name must start with a letter. Try "Viewer 3D".
  Name (--name)                 [My Tool] › con
  ✗ "con" is reserved by Windows and can't be a program's name. Try "Con Tool".
  Name (--name)                 [My Tool] › Weather Report
```

```text
  Version (--version)           [0.1.0] › 1.0
  ✗ "1.0" is not a semantic version. Use MAJOR.MINOR.PATCH, such as 1.0.0.
```

```text
  License (--license)           [MIT] › GPL
  ✗ "GPL" is not an SPDX license identifier. Did you mean GPL-3.0-only or GPL-3.0-or-later?
    Use "proprietary" if the code is not open source.
```

### Interrupting

Pressing Ctrl-C at any prompt leaves nothing behind. The project is written
to a temporary directory beside its destination and moved into place only
at the end.

```text
  Description (--description)   [A command-line tool made with badger.] › ^C
Cancelled. Nothing was created.
```

---

## 4. Without questions: scripts, CI and experts

badger never asks when there is no terminal, as Cargo and Go never ask.
Every field then comes from its flag or its default, exactly the defaults
the questions would have shown.

```text
$ badger new --yes
Created tool `My-Tool` in ./My-Tool
```

```text
$ badger new --name "Weather Report" --yes
Created tool `Weather-Report` in ./Weather-Report
```

```text
$ badger new \
    --type tool \
    --name "Weather Report" \
    --version 0.1.0 \
    --description "Prints today's forecast for a city" \
    --publisher "bluesentinelsec" \
    --license Apache-2.0 \
    --module github.com/bluesentinelsec/weather-report \
    --directory ./tools/weather
Created tool `Weather-Report` in ./tools/weather
```

```text
$ badger new --name "Weather Report" --version 1.0 --yes
error: --version "1.0" is not a semantic version. Use MAJOR.MINOR.PATCH, such as 1.0.0.
```

```text
$ badger new --name "Weather Report" --colour never
error: unknown flag --colour. Did you mean --color?
```

```text
$ badger new --name "Weather Report" --yes --dry-run
Would create tool `Weather-Report` in ./Weather-Report:
  project.json
  README.md
  .gitignore
  main.rb
  lib/cli/app.rb
  lib/cli/app_test.rb
  lib/greeting.rb
  lib/greeting_test.rb
  internal/punctuation.rb
  internal/punctuation_test.rb
and run `git init`.
```

```text
$ badger new --name "Weather Report" --yes --no-scaffold --dry-run
Would create tool `Weather-Report` in ./Weather-Report, without the examples (--no-scaffold):
  project.json
  README.md
  .gitignore
  main.rb
  lib/cli/app.rb
  lib/cli/app_test.rb
and run `git init`.
```

---

## 5. Every flag

| Flag | What it sets | Default | Asked when missing? |
| --- | --- | --- | --- |
| `--name <text>` | The display name, from which the others are derived | `My Tool`, or the name of `--directory` when it's given | Yes |
| `--type <tool>` | The kind of project (`app`, `library` and `plugin` later) | `tool` | Yes |
| `--version <semver>` | Starting version, `MAJOR.MINOR.PATCH` | `0.1.0` | Yes |
| `--description <text>` | One-line description | `A command-line tool made with badger.` | Yes |
| `--publisher <text>` | Person or organization that publishes it | git `user.name`, else `Unknown Publisher` | Yes |
| `--license <spdx>` | SPDX identifier, or `proprietary` | `MIT` | Yes |
| `--binary <name>` | The program's file name, if it should differ from what's derived | Derived from `--name` | No: shown, editable |
| `--copyright <text>` | Copyright line | `Copyright <year> <publisher>` | No: shown, editable |
| `--id <reverse-dns>` | Identifier used in platform metadata and signatures | `io.github.<handle>.<binary, lowercase>` | No: shown, editable |
| `--module <path>` | Module path, for sharing and fetching | `github.com/<handle>/<binary, lowercase>` | No: shown, editable |
| `--directory <path>` | Where to create it | `./<binary>` | No: shown, editable |
| `--vcs <git\|none>` | Version control | `git` when git is found; `none` when it isn't, or when the directory is already inside a repository | No: shown, editable |
| `--yes` | Accept every default and don't ask | Off | |
| `--dry-run` | Show what would be created, and create nothing | Off | |
| `--no-scaffold` | Leave out the examples (`lib/greeting.rb`, `internal/punctuation.rb` and their tests); `main.rb` and the application in `lib/cli/` are always written | Off: the examples are written | |
| `-C <dir>` | Run as if started in `<dir>` (global, as in go, git and cargo) | Current directory | |
| `--quiet` / `--verbose` | Less or more output (global) | Normal | |
| `--color <auto\|always\|never>` | Color (global; `NO_COLOR` is honored; [decision 0019](decisions/0019-console-color.md)) | `auto` | |
| `--help` | Help, with the examples above | | |

**Rules for every flag:**
- Each flag is written once, as `--flag value` or `--flag=value`. Repeating a flag is an error.
- The flags may come in any order.
- An unknown flag is an error that suggests the nearest one.
- Its flags have no short forms yet, apart from the global `-C`; decision 0014 now allows a one-letter abbreviation for any flag.

**Deliberately absent:**
- positional arguments;
- an edition flag: there is one badger;
- a registry flag: there is no central registry;
- author email and URL: not in decision 0010;
- configurable layout: the layout is fixed;
- templates: later, as `--template <module>` in the style of gonew, with packages.

---

## 6. How names are made sane

`--name` is free text. From it, badger derives names that are safe on every platform:

| `--name` | `--binary` and `--directory` | `--id` | `--module` |
| --- | --- | --- | --- |
| `Weather Report` | `Weather-Report` | `io.github.michaellong.weather-report` | `github.com/michaellong/weather-report` |
| `weather_report` | `weather-report` | `…weather-report` | `…/weather-report` |
| `  Café   Ünïcode  ` | `Cafe-Unicode` | `…cafe-unicode` | `…/cafe-unicode` |
| `My--Tool!!` | `My-Tool` | `…my-tool` | `…/my-tool` |
| `3D Viewer` | refused: "must start with a letter"; suggests `Viewer 3D` | | |
| `con`, `NUL`, `Com1` | refused: reserved by Windows | | |
| `badger`, `test`, `example` | refused: reserved by badger, as Go reserves `test` and `example` | | |

**The rules for `--binary`:**
- **Characters:** ASCII letters, keeping their case, digits and single hyphens.
- **Shape:** it starts with a letter, doesn't end with a hyphen, and is at most 64 characters long.
- **Reserved names:** it can't be a Windows device name, or a name badger reserves. Both are compared without regard to case.
- **How it's derived:**
  - Accented letters are folded to plain ones.
  - Spaces, underscores and any other characters become a hyphen.
  - Runs of hyphens collapse to one.
  - Case is kept.
- **The program's file** is `--binary`, plus `.exe` on Windows.
- **A `--binary` given explicitly** must already follow these rules; it is not rewritten.

Two names that differ only by case are the same name on Windows and macOS,
so badger treats them as the same when it checks a directory or a
dependency.

**`--id`** is reverse DNS, all lowercase. Its segments are letters, digits
and hyphens.

**`--module`** is all lowercase, and follows Go's rules for a fetchable
path: a first element with a dot, letters, digits, `-` `.` `_` `~`, and no
Windows device names. Unlike Go, it never needs a `/vN` suffix (decision
0010).

---

## 7. What it creates

The layout is decision [0011](decisions/0011-tool-project-layout.md)'s: one
entry point at the root, the public code in `lib/`, the private code in
`internal/`, and each test beside the code it tests.

```text
Weather-Report/
├── project.json         every key written, defaults included (decision 0002)
├── README.md            name, description, and how to run, test and ship it
├── .gitignore           badger's /.badger/ and /out/, OS and editor leftovers (section 9)
├── main.rb              the one entry point: main(args), which runs the application
├── lib/                 public: what other projects may require
│   ├── cli/
│   │   ├── app.rb       WeatherReport::Cli::App, the command-line application
│   │   └── app_test.rb
│   ├── greeting.rb      an example public module (left out by --no-scaffold)
│   └── greeting_test.rb
└── internal/            private to this project (left out by --no-scaffold)
    ├── punctuation.rb   an example private module
    └── punctuation_test.rb
```

The project's namespace comes from its name: "Weather Report" is
`WeatherReport`, and each class's constant follows its path. Every file is
plain Ruby, formatted as `badger format --check` wants it.

`main.rb`, which only hands the arguments to the application, and is not
tested:

```ruby
# Weather Report: the entry point, which runs the command-line application.
require("lib/cli/app")

def main(args)
  app = WeatherReport::Cli::App.new
  app.run(args)
end
```

`lib/cli/app.rb`, the application: its usage, its version, and its one
action, which greets a name with the example module. With `--no-scaffold` it
greets by itself, `puts("Hello, #{first}!")`, and requires nothing.

```ruby
require("lib/greeting")

module WeatherReport
  module Cli
    # The command-line application that main(args) runs: its usage, its version
    # and its one action.
    class App
      USAGE = "usage: Weather-Report [--help | --version | NAME]"

      def run(args)
        if args.length == 0
          STDERR.puts(USAGE)
          exit(2)
        end

        first = args[0]
        if first == "--help"
          puts(USAGE)
          puts("Prints today's forecast for a city")
          return
        end
        if first == "--version"
          puts("Weather-Report 0.1.0")
          return
        end

        puts(WeatherReport::Greeting.greet(first))
      end
    end
  end
end
```

`lib/cli/app_test.rb`, in the shape of `Badger::Test`, the test library
`badger test` runs ([tools](tools.md#testing-a-tool)); every test
`badger new` writes passes under it:

```ruby
module WeatherReport
  module Cli
    class AppTest < Badger::Test
      def test_without_a_name_it_says_how_to_use_it
        result = run_main([])
        assert_equal(2, result.exit_code)
        assert_includes(result.stderr, "usage: Weather-Report")
      end

      def test_it_says_its_version
        result = run_main(["--version"])
        assert_equal(0, result.exit_code)
        assert_includes(result.stdout, "0.1.0")
      end

      def test_it_greets_a_name
        result = run_main(["Seattle"])
        assert_equal(0, result.exit_code)
        assert_includes(result.stdout, "Hello, Seattle!")
      end
    end
  end
end
```

`lib/greeting.rb`, an example public module, and its test:

```ruby
require("internal/punctuation")

module WeatherReport
  # Greets a name: an example of a public module, which other projects may
  # require.
  module Greeting
    def self.greet(name)
      greeting = "Hello, #{name}"
      return WeatherReport::Internal::Punctuation.exclaim(greeting)
    end
  end
end
```

```ruby
require("lib/greeting")

module WeatherReport
  class GreetingTest < Badger::Test
    def test_greets_a_name
      assert_equal("Hello, Seattle!", WeatherReport::Greeting.greet("Seattle"))
    end
  end
end
```

`internal/punctuation.rb`, an example private module, and its test:

```ruby
module WeatherReport
  module Internal
    # Ends a sentence: an example of a private module, which only this project's
    # code may require.
    module Punctuation
      def self.exclaim(text)
        return "#{text}!"
      end
    end
  end
end
```

```ruby
require("internal/punctuation")

module WeatherReport
  module Internal
    class PunctuationTest < Badger::Test
      def test_exclaims
        assert_equal("Hello!", WeatherReport::Internal::Punctuation.exclaim("Hello"))
      end
    end
  end
end
```

`project.json`, in part:

```json
{
  "format": "badger-project",
  "version": 2,
  "type": "tool",
  "name": "Weather Report",
  "binary": "Weather-Report",
  "project_version": "0.1.0",
  "description": "Prints today's forecast for a city",
  "publisher": "Michael Long",
  "copyright": "Copyright 2026 Michael Long",
  "license": "MIT",
  "id": "io.github.michaellong.weather-report",
  "module": "github.com/michaellong/weather-report",
  "features": ["console"],
  "dependencies": []
}
```

- **One vocabulary.** The manifest's keys match the flags' names, so what a user types, what the summary shows and what the file holds use the same words.
- **Version 1 files migrate.** Today's manifest calls the type `kind`; version 2 renames it `type`, and a `game` becomes an `app`.
- **`dependencies` is written empty now**, so that `badger get` and `badger install` have their place in every manifest from the start.

---

## 8. Where it creates the project

`badger init` is the same command as `badger new`.

- **The destination is `--directory`**, by default `./<binary>`. It must not exist, or must be empty.
- **A directory that holds only a `.git` directory counts as empty**, so an empty repository just cloned can become a project. Its repository is reused, and `git init` is skipped.
- **The current directory** becomes the project with `--directory .`.

```text
$ git clone https://github.com/bluesentinelsec/weather && cd weather
$ badger init --directory . --yes
Created tool `Weather` here, in the existing git repository.
```

```text
$ badger new --name "Weather Report"
error: ./Weather-Report already exists and is not empty.
  Choose another place with --directory, or another name with --name.
```

```text
$ badger new --directory .
error: this directory is already a badger project (project.json).
```

---

## 9. Version control

- **Through a backend.** Repositories are created through a version-control backend interface: a function table with one entry per operation (create a repository, find whether a path is inside one, add an ignore file, commit later), chosen by `--vcs`.
- **git first.** The first backend is git, run as a subprocess of the user's own `git` (decision 0009 makes git a requirement). Other backends can be added later behind the same interface without changing `badger new`.
- **`--vcs none`** creates no repository, and says nothing about it.
- **By default a project is a repository**, since most projects want one: `git init` runs in the project after its files are written, as a subprocess.
- **When git is missing**, `--vcs` defaults to `none`, the summary flags it, and the project is still made. A warning on standard error says what to do, and the exit code is 0. `--quiet` keeps the warning:

  ```text
  $ badger new --name "Weather Report" --yes
  Created tool `Weather-Report` in ./Weather-Report
  warning: git was not found, so the project has no repository. Once git is installed, run `git init` in the project. Install git from https://git-scm.com, or choose --vcs none.
  ```

- **Asking for `--vcs git` when git is missing** is a usage error (exit code 2) that says how to install git, and nothing is made.
- **When `git init` fails**, the project is kept without the half-made repository, and git's own reason is a warning. The exit code is 0:

  ```text
  Created tool `Weather-Report` in ./Weather-Report
  warning: git init failed: <git's message, its lines joined by "; ">
    The project was made without a repository; run `git init` in it to make one.
  ```

- **Inside an existing repository**, as Cargo does, no repository is made, and one line says so:

  ```text
  $ cd my-monorepo && badger new --name "Weather Report" --yes
  Created tool `Weather-Report` in ./Weather-Report
  No git repository is made: the project is inside one already.
  ```

- **`.gitignore` is always written**, with or without git, so that a later `git init` finds it. It is short, and each group says why it is there. It ignores what badger writes and what machines leave behind, never anything a project might mean to keep, such as editor settings:

  ```text
  # badger's own, at the project's root: its working files, and the
  # builds and packages it writes.
  /.badger/
  /out/

  # What operating systems leave in a folder.
  .DS_Store
  Thumbs.db

  # Editors' swap and backup files.
  *.swp
  *.swo
  *~
  ```

---

## 10. Exit codes

| Code | Meaning |
| --- | --- |
| 0 | Created, or `--dry-run` showed it; also when git is missing or `git init` fails, with a warning |
| 1 | It failed: I/O, git, a cancelled prompt |
| 2 | Usage error: an unknown or repeated flag, or a value that doesn't validate when nobody can be asked |

Go's tools and Cargo also use 2 for usage errors.

---

## 11. Settled in review

| Question | Answer |
| --- | --- |
| Positional arguments | None: every argument is a named flag |
| `--version` | Kept, scoped to `new` |
| Project type | `--type`, default `tool` |
| Name normalization | Case kept: "Weather Report" becomes `Weather-Report` and `Weather-Report.exe` |
| Prompts | Every mandatory field, each with a default that Enter accepts |
| `badger init` | An alias of `badger new` |
| Version control | git through a subprocess, behind a backend interface for other systems later |
| Short flags | None, except the global `-C` (recommended; the review left it standing) |
| Default license | MIT (recommended; the review left it standing) |
| README.md | Generated (recommended; the review left it standing) |
| Templates | Later, with packages (recommended; the review left it standing) |
