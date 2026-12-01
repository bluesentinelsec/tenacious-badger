# `badger doc`: the command-line experience

**Status:** the specification `badger doc` is built to. The author set its
surface on 2026-12-01: go doc's, a symbol as a positional argument and
`-u`, `-all` and `-src` with go doc's spelling, beside `--json` ([decision
0013](decisions/0013-badger-doc-is-go-doc.md)). The doc comments it shows
are [decision 0012](decisions/0012-doc-comments.md)'s, and the runtime API
under it is `badger/doc.h` ([doc](doc.md)).

`badger doc` shows a project's documentation in the terminal, as `go doc`
shows Go's: the project at a glance, or one module, class or method with
its doc and its members. It reads the project's Ruby with the engine's own
parser and runs none of it.

---

## 1. What the other toolchains do

| | `go doc` | `ri` (Ruby) | `cargo doc` | `pydoc` |
| --- | --- | --- | --- | --- |
| **Where it shows** | The terminal | The terminal | A browser (HTML) | The terminal, or a server |
| **What it reads** | The source | Documentation built ahead of time | The source, built | The imported module |
| **A symbol** | Positional: `go doc strings.Builder.Grow` | Positional: `ri String#upcase` | None: the whole crate | Positional: `pydoc os.path` |
| **Methods** | `Type.Method` | `Class#method`, `Class::method`; `.` for either | — | `module.function` |
| **Unexported** | `-u` | — | `--document-private-items` | Shown with a leading `_` |
| **Every doc at once** | `-all` | — | Always | Always |
| **Source** | `-src` | — | Links to it | — |
| **Case** | Exact first, then insensitive | Exact | — | Exact |

**What badger takes:** go doc's surface whole, `ri`'s `#` for an instance
method and `.` for either, and a `--json` of its own for programs, as `go
test -json` has. It does not build HTML: the studio will show the same
index in its GUI.

---

## 2. The shape of the command

```text
badger doc                       # the project: its namespace, description, modules and classes
badger doc Greeting              # a module or class: its doc, then its members' summaries
badger doc WeatherReport::Greeting   # the same, by its whole path
badger doc Cli::App              # by the end of its path
badger doc Greeting.greet        # a class method; failing that, any member of the name
badger doc App#run               # an instance method, attribute, property or signal
badger doc app#RUN               # names match without case when nothing matches as written
badger doc -u Punctuation        # what is not exported too: private methods, internal/
badger doc -all                  # every member's whole doc, not only its summary
badger doc -src App#run          # the source, from its doc comment to its end
badger doc --json                # the whole index, for a program
badger -C tools/weather doc      # a project elsewhere
```

It shows the project in the current directory, or `-C DIR`'s, as every
command does. The project need not be a tool: any directory's Ruby is read.

---

## 3. What it shows

**The project**, with no symbol:

```text
$ badger doc
module WeatherReport # github.com/bluesentinelsec/weather-report

A command-line tool made with badger.

def main(args)

module WeatherReport::Cli
class WeatherReport::Cli::App
    The command-line application that main(args) runs: its usage, its version
    and its one action.
module WeatherReport::Greeting
    Greets a name: an example of a public module, which other projects may
    require.

# 2 private or internal members are not shown.
```

The namespace and module path come from `project.json`, then its
description and the namespace module's doc. Then the constants and methods
at the top level and in the namespace, and every module and class at every
depth, in order of their paths, each with its summary. The last line says
what `-u` would add.

**A module or class:** its declaration and whole doc, then its constants,
class methods, instance methods, attributes, properties, signals and the
modules and classes inside it, each with its summary:

```text
$ badger doc App
class WeatherReport::Cli::App
    The command-line application that main(args) runs: its usage, its version
    and its one action.

USAGE = "usage: Weather-Report [--help | --version | NAME]"

def run(args)
```

**A member:** what holds it, then its declaration and whole doc:

```text
$ badger doc Greeting.greet
module WeatherReport::Greeting

def self.greet(name)
```

**`-src`:** the symbol's lines as written, from its doc comment to its
`end`.

**`--json`:** the whole index, every entry with every field, and the files
that could not be read; [doc](doc.md#json) has its shape. It takes no
symbol: a program filters the index itself.

Text is wrapped at 80 columns, as go doc's is, whatever the terminal; code
lines in a doc are kept as written.

---

## 4. When it cannot show a symbol

```text
$ badger doc part
badger doc: error: part is ambiguous: it names
	WeatherReport::Greeting.part (class method, lib/greeting.rb:10)
	WeatherReport::Report#part (instance method, lib/report.rb:4)

$ badger doc punctuation
badger doc: error: punctuation is private or internal: badger doc -u punctuation shows it
	WeatherReport::Internal::Punctuation (module, internal/punctuation.rb:5)

$ badger doc Nothing
badger doc: error: no symbol Nothing in the project
```

A file that does not parse is listed as a diagnostic in decision 0010's
shape, and the rest of the project is shown:

```text
lib/broken.rb:4:1: error: syntax error, unexpected end of file, expecting ')'
```

---

## 5. Every flag

| Flag | Does | go doc's |
| --- | --- | --- |
| `SYMBOL` | What to show; without it, the project | `go doc <sym>` |
| `-u`, `--unexported` | Shows what is not exported too: private and protected methods, private constants, and `internal/` | `-u` |
| `-all`, `--all` | Shows each member's whole doc in place of its summary | `-all` |
| `-src`, `--src` | Shows the symbol's source | `-src` |
| `--json` | Writes the whole index as JSON | — |
| `-h`, `--help` | Writes the command's help | `-h` |

---

## 6. Exit codes

| Code | Means |
| --- | --- |
| 0 | Shown, even when some files could not be read. |
| 1 | The symbol is not found, ambiguous or not exported, or the project could not be read; the error says which. |
| 2 | The command line is wrong: an unknown flag, a symbol that is not a name (`App#`), a symbol with `--json`, or `-src` without one. |
