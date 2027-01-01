# `badger new`: the command-line experience

**Status:** the specification `badger new` is built to (decision 0010). The author
settled it on 2026-11-30, and on 2026-12-29 made C the default language
(decision [0056](decisions/0056-projects-in-c.md)), with these points from their
review:
- **Names keep their case.** "Weather Report" becomes the directory `Weather-Report`, and the program `Weather-Report.exe` on Windows.
- **Every mandatory field is asked for**, with a sane default, so a user can press Enter through every question.
- **`badger init` is an alias of `badger new`.**
- **Version control** is git only for now, run as a subprocess, behind an interface that lets other backends be added later.

`badger new` bootstraps a project for rapid application development. A
newcomer gets from nothing to a running, tested program by pressing Enter a
few times. An expert does the same with one line of flags.

It makes a game or a multi-media application, or a command-line tool, in C or in
C++, and a command-line tool in Ruby. Every other pair of type and language is "not
implemented yet", and is refused by name.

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
  - `app`, a desktop application with a window, menus and buttons, is the default;
  - `game` is a game, or a multi-media application on the whole display, whose manifest's type is `app` too;
  - `tool` is a command-line program;
  - `library`, a shared library in C or C++ ([projects](projects.md#a-shared-library)).
  - `plugin` comes later.
- **The language is `--language`:**
  - `c` is the default;
  - `cpp`, also written `c++`, is C++;
  - `ruby` is for a tool, and a project given only `--language ruby` is one.

```text
badger new
badger new --name "Weather Report"
badger new --name "Weather Report" --type tool --version 0.1.0
badger new --name "Weather Report" --type tool --language ruby
badger new --name "Star Road" --type game --language cpp
badger new --name "Weather Report" --description "Prints today's forecast" --license MIT --yes
badger init --directory .              # make the current, empty directory a project
```

---

## 3. The interactive experience

### Nothing given: one question at a time, and Enter keeps the value shown

```text
$ badger new

Let's create a badger project.

Name
  The name people see. The program's file name is made from it.

  My App › Weather Report

Type
  What this project is.

    ● app        a desktop application: a window, menus and buttons
    ○ game       a game, or a multi-media application on the whole display
    ○ tool       a command-line program
    ○ library    a shared library, for programs to link
    ○ plugin     one tool of the studio                 later

  app › tool

Language
  What it is written in.

    ● c          built by your C compiler
    ○ cpp        C++, built by your C++ compiler
    ○ ruby       for a tool

  c ›

Version
  The release, MAJOR.MINOR.PATCH.

  0.1.0 ›

  Weather-Report
  A command-line program, in ./Weather-Report

  Name             Weather Report
  Program          Weather-Report
    (the program: Weather-Report.exe on Windows)
  Version          0.1.0
  …

  Create this project?
    Accept    Revise    Cancel
  ›

Created tool `Weather-Report` in ./Weather-Report

  To make the same project without questions:
    badger new --name "Weather Report" --type tool --description "Prints today's forecast for a city" --yes

Next:
  cd Weather-Report
  badger run --args Seattle    build it and run it
  badger test                  build it and run its tests
  badger build                 build it, and say where its program is
```

**Why it is shaped this way:**
- **Seven questions, each a press of Enter if the value shown will do.** These are the fields that decision 0010 makes mandatory for software that ships, and the language.
- **A closed set lists every value.** `--type` lists `app`, `game`, `tool`, `library`, and `plugin`, and `--language` lists `c`, `cpp`, and `ruby`. `later` marks a kind this command does not create yet. `--license` lists the usual SPDX identifiers and still accepts another expression. `--vcs` lists `git` and `none`.
- **The question is the name, not the flag.** The confirmation is the values. The finished run prints the command that would make the same project without questions.
- **Nothing is written until the user says Accept.** `Revise` asks again by the field's name. `y`, `yes`, `n`, `no`, and `edit` still work.
- **Defaults come from what the user already has:**
  - the publisher from git's `user.name`, or `Unknown Publisher` without one, which the confirmation flags as a warning;
  - the handle in `--id` and `--module` from git's `github.user` if it is set, otherwise from the publisher's name, normalized;
  - with `--directory` given, the name defaults to that directory's name. So `badger init --directory .` in `weather/` suggests `Weather`.

### Some flags given: badger asks only for the rest

```text
$ badger new --name "Weather Report" --license Apache-2.0

Type
  What this project is.
  …
```

### Changing a value

```text
  Create this project?
    Accept    Revise    Cancel
  › revise

Revise

  Name
  Type
  …
  Module
  …

  › --module

Module
  Where the package is fetched from.

  github.com/michaellong/weather-report › github.com/bluesentinelsec/weather
```

### When an answer is wrong, it says why and asks again

```text
Version
  The release, MAJOR.MINOR.PATCH.

  0.1.0 › 1.0
  ✗ "1.0" is not a semantic version. Use MAJOR.MINOR.PATCH, such as 1.0.0.
```

```text
License
  The SPDX license. Another expression is accepted.

    ● MIT
    ○ Apache-2.0
    ○ BSD-2-Clause

  MIT › GPL
  ✗ "GPL" is not an SPDX license identifier. Did you mean GPL-3.0-only or GPL-3.0-or-later?
    Use "proprietary" if the code is not open source.
```

### Interrupting

Pressing Ctrl-C at any prompt leaves nothing behind. The project is written
to a temporary directory beside its destination and moved into place only
at the end.

```text
  A game made with badger. › ^C
Cancelled. Nothing was created.
```

---

## 4. Without questions: scripts, CI and experts

badger never asks when there is no terminal, as Cargo and Go never ask.
Every field then comes from its flag or its default, exactly the defaults
the questions would have shown.

```text
$ badger new --yes
Created app `My-App` in ./My-App
```

```text
$ badger new --name "Weather Report" --yes
Created app `Weather-Report` in ./Weather-Report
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
$ badger new --name "Weather Report" --type tool --yes --dry-run
Would create tool `Weather-Report` in ./Weather-Report:
  project.json
  CMakeLists.txt
  cmake/badger.cmake
  README.md
  LICENSE
  .gitignore
  .gitattributes
  src/main.c
  src/greeting/greeting.h
  src/greeting/greeting.c
  src/greeting/greeting_test.c
and run `git init`.
```

```text
$ badger new --name "Weather Report" --type tool --yes --no-scaffold --dry-run
Would create tool `Weather-Report` in ./Weather-Report, without the examples (--no-scaffold):
  project.json
  CMakeLists.txt
  cmake/badger.cmake
  README.md
  LICENSE
  .gitignore
  .gitattributes
  src/main.c
  src/project_test.c
and run `git init`.
```

---

## 5. Every flag

| Flag | What it sets | Default | Asked when missing? |
| --- | --- | --- | --- |
| `--name <text>` | The display name, from which the others are derived | `My App`, `My Game`, `My Tool` or `My Library`, or the name of `--directory` when it's given | Yes |
| `--type <app\|game\|tool\|library>` | The kind of project (`plugin` later) | `app`; `tool` with `--language ruby` | Yes |
| `--language <c\|cpp\|ruby>` | What it is written in: `ruby` is for a tool | `c` | Yes |
| `--version <semver>` | Starting version, `MAJOR.MINOR.PATCH` | `0.1.0` | Yes |
| `--description <text>` | One-line description | `A game made with badger.` or `A command-line tool made with badger.` | Yes |
| `--publisher <text>` | Person or organization that publishes it | git `user.name`, else `Unknown Publisher` | Yes |
| `--license <spdx>` | SPDX identifier, or `proprietary` | `MIT` | Yes |
| `--binary <name>` | The program's file name, if it should differ from what's derived | Derived from `--name` | No: shown, editable |
| `--copyright <text>` | Copyright line | `Copyright <year> <publisher>` | No: shown, editable |
| `--id <reverse-dns>` | Identifier used in platform metadata and signatures | `io.github.<handle>.<binary, lowercase>` | No: shown, editable |
| `--module <path>` | Module path, for sharing and fetching | `github.com/<handle>/<binary, lowercase>` | No: shown, editable |
| `--directory <path>` | Where to create it | `./<binary>` | No: shown, editable |
| `--vcs <git\|none>` | Version control | `git` when git is found; `none` when it isn't, or when the directory is already inside a repository | No: shown, editable |
| `--github [private\|public]` | Put it on GitHub, for the people you let in or for everyone; alone it means `private` | `none`: it stays on this computer | No: editable |
| `--ci <github>` | Write workflows for GitHub Actions that build, test, package and release a project in C | `none` | No: editable |
| `--engine <engine>` | The badger library a project in C is built with, which its first build fetches: `latest`, or a release such as `0.14.0` ([which](projects.md#the-badger-it-is-built-with)) | `latest`; none for Ruby | No: editable |
| `--yes` | Accept every default and don't ask | Off | |
| `--dry-run` | Show what would be created, and create nothing | Off | |
| `--no-scaffold` | Leave out the example code and its tests. What is left builds and runs, and in C has one test | Off: the example is written | |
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
| `3D Viewer` | `App-3D-Viewer` | `…app-3d-viewer` | `…/app-3d-viewer` |
| `con` | `App-con` | `…app-con` | `…/app-con` |
| `日本語` | `App-805f5ce7` | `…app-805f5ce7` | `…/app-805f5ce7` |

**Any name of one line makes a project.** People name programs as they please, and what they
typed stays the name that people see: in a window's title, in a desktop's menu, in the README.
Files, directories, repositories and packages have the binary's name alone, so that none of
them, and no step of CI, meets a space, a quote or a letter that some system refuses.

**A name that cannot be a program's gets its type before it**, `App-`, `Tool-` or `Library-`
(decision 0062):
- one that would begin with a digit: `2048` is `App-2048`;
- a Windows device's name (`con`, `NUL`, `Com1`), and those badger keeps, as Go keeps two of
  them (`badger`, `test`, `example`);
- one with no Latin letter or digit, which is told by eight hexadecimal digits, the 32-bit
  FNV-1a hash of its bytes. The same name gives the same digits everywhere. `--binary` gives it a
  better name.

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
- **The names that come of it:**

  | What | Name, for "Star Road" 1.2.0 |
  | --- | --- |
  | The program | `Star-Road`, `Star-Road.exe` |
  | The macOS bundle | `Star Road.app`: the display name, or the binary's where a file cannot have that |
  | The repository on GitHub | `star-road` |
  | A package, and its folder | `Star-Road-1.2.0-<system>-<processor>`, such as `windows-x64`, `macos-arm64` or `linux-x64`, and `-debug` after a debug one's |
  | A library's headers and functions | `star_road/star_road.h`, `star_road_version()` |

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

**In C**, the layout is decision [0056](decisions/0056-projects-in-c.md)'s, which
[a project in C](projects.md) describes: `src/`, `data/`, and a `CMakeLists.txt` of a few
lines. **In C++** it is the same with `.cpp` files (decision
[0057](decisions/0057-projects-in-cpp.md)). The files are the ones under `src/project/templates`, built into badger.

**In Ruby**, the layout is decision [0011](decisions/0011-tool-project-layout.md)'s, as
decision [0027](decisions/0027-scaffold-console-and-private-cli.md) places
the pieces: one entry point at the root, shared code in `lib/`, the command
line in `internal/`, and each test beside the code it tests.

```text
Weather-Report/
├── project.json         every key written, defaults included (decision 0002)
├── README.md            name, description, and how to run, test and ship it
├── LICENSE              the text of the license, where badger has it
├── .gitignore           badger's /.badger/ and /out/, OS and editor leftovers (section 9)
├── .gitattributes       line endings, and which files are art and sound
├── main.rb              the entry point: the command line, Badger::Log and the greeter
├── lib/                 public: what other projects may require
│   ├── greeting.rb      the tool's own work (left out by --no-scaffold)
│   └── greeting_test.rb
└── internal/            private to this project
    └── cli/
        ├── app.rb       WeatherReport::Internal::Cli::App, the command line
        └── app_test.rb
```

The project's namespace comes from its name: "Weather Report" is
`WeatherReport`, and each class's constant follows its path. Every file is
plain Ruby, formatted as `badger format --check` wants it.

`main.rb` wires the pieces and is not tested. It logs with `Badger::Log`:
debug (shown with `--verbose`), info, warning and error. With
`--no-scaffold` it greets by itself, `"Hello, #{name}!"`, and does not
require the greeter.

```ruby
require("internal/cli/app")
require("lib/greeting")

def main(args)
  app = WeatherReport::Internal::Cli::App.new
  values = app.run(args)
  log = Badger::Log.get("Weather-Report")
  if values[:verbose]
    log.level = :debug
  else
    log.level = :info
  end
  name = values[:name]
  text = WeatherReport::Greeting.greet(name)
  log.debug("debug: greeting #{name}")
  log.info(text)
  log.warning("warning: greeting #{name}")
  log.error("error: greeting #{name}")
end
```

`internal/cli/app.rb` reads the command line and returns the values. It does
not greet and it does not log. `--verbose` is the flag `main` hands to the
console log.

```ruby
module WeatherReport
  module Internal
    module Cli
      class App
        def run(args)
          program = Badger::Cli.program("Weather-Report", version: "0.1.0",
            description: "Prints today's forecast for a city")
          program.argument(:name, doc: "Who to greet.")
          program.option(:verbose, :flag, short: "v", doc: "Log at debug.")
          return program.parse(args)
        end
      end
    end
  end
end
```

`lib/greeting.rb` is the tool's own work, small enough to delete:

```ruby
module WeatherReport
  module Greeting
    def self.greet(name)
      return "Hello, #{name}!"
    end
  end
end
```

`project.json`, in part:

```json
{
  "format": "badger-project",
  "version": 4,
  "type": "tool",
  "language": "ruby",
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
- **Older files migrate.** Version 1 called the type `kind`; version 2 renamed it `type`, and a `game` became an `app`. Version 4 added `language`, and a file from before it is in Ruby.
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

- **`.gitignore` is always written**, with or without git, so that a later `git init` finds it. It is short, and each group says why it is there. It ignores what badger writes and what machines leave behind, never anything a project might mean to keep, such as `.vscode/` or `.editorconfig`:

  ```text
  # badger's own, at the project's root: its working files, and the
  # builds and packages it writes.
  /.badger/
  /out/

  # What operating systems leave in a folder.
  .DS_Store
  Thumbs.db

  # Editors' swap and backup files, and what an IDE keeps for one machine.
  *.swp
  *.swo
  *~
  /.vs/
  /.idea/
  /cmake-build-*/
  /CMakeUserPresets.json

  # Keys that sign programs, which are never shared.
  *.pfx
  *.p12
  *.pvk
  ```

- **`.gitattributes` is written beside it**: text has the same line endings on every system, and art, sound and fonts are binary.

### On GitHub, when asked

`--github` puts the project on GitHub, and nothing else does. Once the project is written and
its repository made, `badger new` commits its files, then runs `gh`, GitHub's own command line,
to make the repository and push:

```text
$ badger new --name "Star Road" --github --yes
Created app `Star-Road` in ./Star-Road
Pushed it to https://github.com/bluesentinelsec/star-road (private)
```

- **Private unless you say `public`.**
- **Where it goes is the module path.** `--module github.com/OWNER/NAME` names the repository.
  Without it, the owner is whoever `gh` is signed in as.
- **It needs a repository of its own.** `--vcs none`, a machine without git, and a directory
  inside another repository are usage errors, and nothing is made.
- **When `gh` is missing or signed out, the project is still made**, and committed. The error
  says what to do, then the one command that is left, and the exit code is 1:

  ```text
  Created app `Star-Road` in ./Star-Road
  error: gh is not signed in to GitHub. Run `gh auth login`.
    The project is made and committed, and is not on GitHub. Then run in it:
      gh repo create star-road --private --source . --push
  ```

- **badger sees no password and no token.** Signing in is `gh`'s.

`--ci github` writes two workflows and what they share, with `--github` or without it:
`ci.yml`, which on each push tests and packages the project on `windows-latest`,
`macos-latest` and `ubuntu-latest`, to release and to debug, and `release.yml`, which publishes the
packages when `badger release` pushes a version's tag ([on GitHub](projects.md#on-github)). They
download the release of badger that made the project, by its version, and compare its checksum
with the release's. GitHub lets `gh` push a workflow only
with a permission of its own, unless `gh` pushes by SSH, so `badger new` looks for it before it
makes anything there, and says how to give it: `gh auth refresh --hostname github.com --scopes
workflow`. A tool in Ruby has no workflow yet.

---

## 10. Exit codes

| Code | Meaning |
| --- | --- |
| 0 | Created, or `--dry-run` showed it; also when git is missing or `git init` fails, with a warning |
| 1 | It failed: I/O, git, a cancelled prompt; or the project was made and could not be put on GitHub |
| 2 | Usage error: an unknown or repeated flag, or a value that doesn't validate when nobody can be asked |

Go's tools and Cargo also use 2 for usage errors.

---

## 11. Settled in review

| Question | Answer |
| --- | --- |
| Positional arguments | None: every argument is a named flag |
| `--version` | Kept, scoped to `new` |
| Project type | `--type`, default `app` (decisions 0056 and 0065) |
| Language | `--language`, default `c` (decision 0056) |
| Name normalization | Case kept: "Weather Report" becomes `Weather-Report` and `Weather-Report.exe`. No name is refused for what it would make (decision 0062) |
| Prompts | Every mandatory field, each with a default that Enter accepts |
| `badger init` | An alias of `badger new` |
| Version control | git through a subprocess, behind a backend interface for other systems later |
| Short flags | None, except the global `-C` (recommended; the review left it standing) |
| Default license | MIT (recommended; the review left it standing) |
| README.md | Generated (recommended; the review left it standing) |
| LICENSE | Written for MIT, ISC, 0BSD, BSD-2-Clause, BSD-3-Clause, Zlib, Apache-2.0 and `proprietary`. For any other license a warning says to add its text |
| Templates | Later, with packages (recommended; the review left it standing) |
