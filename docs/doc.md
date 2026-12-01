# Documentation of a project's Ruby

`badger doc` is to show a project's documentation in the terminal, as
`go doc` shows Go's. The runtime does the work ([decision
0008](decisions/0008-badger-is-the-studio.md)), so the command line and the
studio's GUI show the same: `badger/doc.h` reads a project's Ruby into an
index, looks names up in go doc's forms, and renders an entry as text for a
terminal or the whole index as JSON. The command itself is #530.

```c
tb_doc_index *index = tb_doc_index_create();
tb_doc_result result = tb_doc_index_load_project(index, "Weather-Report");
for (size_t at = 0; at < tb_doc_index_problem_count(index); at++)
{
    const tb_doc_problem *problem = tb_doc_index_problem_at(index, at);
    /* lib/broken.rb:4: syntax error, unexpected end of file */
}
const tb_doc_entry *found[8] = {0};
size_t count = 0;
if (tb_doc_lookup(index, "Greeting.greet", false, found, 8, &count) == TB_DOC_LOOKUP_FOUND)
{
    tb_doc_render_options options = {.width = 80};
    size_t length = 0;
    char *text = tb_doc_render_entry(index, found[0], &options, &length);
    tb_free(text);
}
tb_doc_index_destroy(index);
```

## Doc comments

[Decision 0012](decisions/0012-doc-comments.md) has the convention: Go's,
in Ruby's comments. In short:

```ruby
module WeatherReport
  # Greets a name: an example of a public module, which other projects may
  # require.
  module Greeting
    # Returns the greeting for `name`, ending in punctuation; `loud` shouts
    # it.
    #
    #   WeatherReport::Greeting.greet("Seattle", loud: false)
    def self.greet(name, loud: false)
      greeting = "Hello, #{name}"
      return WeatherReport::Internal::Punctuation.exclaim(greeting)
    end
  end
end
```

- The doc comment is the `#` lines directly above the declaration, with no
  blank line between.
- Its first sentence is the summary.
- A line indented past the comment's own is code; `- ` begins a list item.
- Parameters are named in the prose, in backticks. There are no tags.
- A property's `doc:` is its doc.

## What the index reads

`tb_doc_index_load_project()` reads `project.json` and every `.rb` file
under the project's directory, in the order of their paths, except:

- tests, `*_test.rb`;
- directories whose names begin with `.`, such as `.badger` and `.git`;
- `out`, the project's builds.

A file that does not parse, or is not UTF-8, is a problem of the index, and
the rest is read: a caller lists the problems as diagnostics.
`tb_doc_index_add_source()` reads one source, from memory, for a caller that
has its own files.

Each source is parsed by the engine's own mruby parser, never run. Its token
hook reports every token and comment, as it does for [the
formatter](ruby-format.md#how-it-reads-ruby), so the index knows what the
grammar knew: a `do` that opens a block from one of a loop, a modifier `if`
from one that opens a body. It keeps a stack of what each `end` closes, and
reads declarations only in the body of a module or class, or at the top
level: not in a method, block, condition or loop.

| Declaration | Entry | Path |
| --- | --- | --- |
| `module Greeting`, `module A::B` | module | `WeatherReport::Greeting` |
| `class App < Base` | class, with its superclass | `WeatherReport::Cli::App` |
| `def run(args)` | instance method, with its parameters | `WeatherReport::Cli::App#run` |
| `def self.greet(name)`, or a `def` in `class << self` | class method | `WeatherReport::Greeting.greet` |
| `USAGE = "..."` | constant, with its value | `WeatherReport::Cli::App::USAGE` |
| `attr_reader(:a, :b)` and its kin | an attribute for each name | `Thing#a` |
| `property(:range, :float, doc: "...")` | property, with its type and `doc:` | `Turret#range` |
| `signal(:fired, :missed)` | a signal for each name | `Turret#fired` |
| `def main(args)` at the top level | instance method | `main` |

A module or class opened in several files is one entry, at its declaration
that has a doc comment. `module A::B` makes `A` too, when nothing declared
it. A long constant's value, and a long argument list, is cut and ends in
`...`.

**What is exported.** An entry is exported when another project may use it:

- it is not in an `internal/` directory ([decision
  0011](decisions/0011-tool-project-layout.md));
- it is public: `private` and `protected`, alone, before a `def`, or with
  names (`private(:name)`), and `private_class_method` and
  `private_constant`, are read as Ruby reads them;
- what holds it is exported.

A module opened in `lib/` and in `internal/` is exported, and what
`internal/` declares inside it is not.

## Looking a name up

`tb_doc_lookup()` takes go doc's forms:

| Query | Finds |
| --- | --- |
| *(empty)* | The project: `TB_DOC_LOOKUP_PROJECT` |
| `Greeting` | A module, class or constant by its name; failing that, a method, attribute, property or signal by its name |
| `Cli::App` | One whose path ends so |
| `WeatherReport::Cli::App` | One by its whole path |
| `Greeting.greet` | A class method of Greeting; failing that, any other member named so, as `ri` reads `.` |
| `App#run` | An instance method, attribute, property or signal of App |

Case counts first. Only when nothing matches as written are names compared
without case (`app#RUN`), as go doc does. A whole path counts before the end
of one, and a module, class or constant before a member. When several match
at once, the lookup is `AMBIGUOUS` and gives every candidate. What is not
exported matches only when asked for (go doc's `-u`); otherwise a name that
only it matches is `UNEXPORTED`, so a front end can say that `-u` shows it.

## Rendering

The text is go doc's layout, in Ruby: declarations as Ruby writes them,
docs indented four spaces under them, and notes as Ruby comments. Doc text
is wrapped to the width (80 unless told), and its code lines are kept as
written.

The project, `tb_doc_render_project()`:

```
module WeatherReport # github.com/bluesentinelsec/weather-report

A command-line tool made with badger.

def main(args)
    Runs the application.

module WeatherReport::Cli
class WeatherReport::Cli::App
    The command-line application that main(args) runs: its usage, its version
    and its one action.
module WeatherReport::Greeting
    Greets a name: an example of a public module, which other projects may
    require.

# 2 private or internal members are not shown.
```

A module or class, `tb_doc_render_entry()`: its declaration and doc, then
its constants, class methods, instance methods, attributes, properties,
signals and the modules and classes inside it, a group at a time, each with
its summary:

```
class WeatherReport::Turret < Badger::Actor
    Shoots what comes near.

property(:range, :float, default: 8.0)
    How far it sees.

signal(:fired)
    Emitted with the target.
```

A member: what holds it, then its declaration and whole doc:

```
class WeatherReport::Cli::App

def run(args)
    Runs the application with the program's arguments, and exits with 2 when
    there are none.
```

`include_unexported` shows what is not exported too, and `all` shows each
member's whole doc in place of its summary, as go doc's `-u` and `-all` do.

`tb_doc_render_source()` shows an entry's source, as `go doc -src` does:
the lines of its file from its doc comment to its `end` (`end_line`), as
written. The index keeps every source it read for it.

## JSON

`tb_doc_render_json()` writes the index for a program, such as a GUI or an
editor's plugin:

```json
{
  "project": {"name": "Weather Report", "namespace": "WeatherReport",
              "module": "github.com/bluesentinelsec/weather-report",
              "description": "A command-line tool made with badger.", "version": "0.1.0"},
  "entries": [
    {"kind": "class method", "name": "greet", "path": "WeatherReport::Greeting.greet",
     "parent": "WeatherReport::Greeting", "declaration": "def self.greet(name)",
     "parameters": "(name)", "superclass": "", "type": "", "doc": "...", "summary": "...",
     "file": "lib/greeting.rb", "line": 7, "end_line": 10, "access": "public", "internal": false,
     "exported": true}
  ],
  "problems": [{"file": "lib/broken.rb", "line": 4, "message": "syntax error, ..."}]
}
```

Every field of `tb_doc_entry` is there, its parent as a path and its kind
and access as names.

## Not yet

- **`badger doc`**, the command over this API: #530.
- **The engine's own Ruby API** (`Badger::*`) has no documentation the
  runtime can read: its methods are defined in C, and documented only in
  the [cheat sheet](ruby-cheatsheet.md). #531 proposes a table in C beside
  their definitions, which the index would read.
- **Forms it passes over**: `alias`, `include` and `extend`,
  `module_function`, and classes made by `Struct.new`: #532.
