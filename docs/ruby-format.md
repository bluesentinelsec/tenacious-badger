# The Ruby formatter

Ruby in this project has one layout, and the formatter writes it, as gofmt
does for Go. It is [AGENTS.md](../AGENTS.md)'s "Ruby style: plain and
obvious" made automatic: what a layout can fix, it fixes, and what it cannot,
such as `unless` or a ternary, it reports. There are no options.

The formatter is part of the runtime ([decision
0008](decisions/0008-badger-is-the-studio.md)), so that every front end
formats with the same code: `badger format` (#483), the style check, and a
code editor's plugin to come. `badger/ruby_format.h` is its interface:

```c
tb_ruby_format_output *output = NULL;
tb_ruby_format_result result = tb_ruby_format_source("ship.rb", source, length, &output);
for (size_t index = 0; index < tb_ruby_format_diagnostic_count(output); index++)
{
    const tb_ruby_format_diagnostic *diagnostic = tb_ruby_format_diagnostic_at(output, index);
    /* ship.rb:12: modifier: no if modifier: write the if on its own line */
}
if (result == TB_RUBY_FORMAT_OK && tb_ruby_format_changed(output))
{
    size_t formatted_length = 0;
    const char *formatted = tb_ruby_format_text(output, &formatted_length);
}
tb_ruby_format_destroy(output);
```

| Result | When | The output's text |
| --- | --- | --- |
| `OK` | The source is formatted. Its diagnostics, if any, are faults of style. | The formatted source |
| `INVALID` | The source is not UTF-8. | The source, unchanged |
| `SYNTAX_ERROR` | The source does not compile. One diagnostic, `syntax-error`, says where. | The source, unchanged |
| `UNSAFE` | No layout the formatter knows keeps the program the same. | The source, unchanged |
| `NO_MEMORY` | The parser could not have its memory. | The source, unchanged |
| `TOO_LARGE` | The source has more lines than the parser counts, 65535. | The source, unchanged |

## What it promises

- **The program does not change.** The formatter compiles the source and
  its result with the engine's mruby, and compares the two programs
  instruction by instruction: their instructions, constants, symbols,
  locals, exception handlers and nested methods and blocks. Only the lines
  that their debug information records may differ. A layout whose program
  differs is not used.
- **Comments are kept**, each with its text, in its order.
- **Formatting is idempotent.** A formatted source formats to itself.
- **A source it refuses is left as it is**, byte for byte.

The tests hold it to each promise over every Ruby file of the project, the
demos', the runtime's own (`mrblib` and the gems) and mruby's suites, which
use every form of the language.

## The layout

**Indentation** is two spaces a level. A body is one level in from the line
that opens it: a class, module or method, a block, `if`, `while`, `case`,
`begin`, and the lines inside brackets. `else`, `elsif`, `when`, `in`,
`rescue` and `ensure` line up with what they continue, and so do `end` and a
closing bracket. A line that goes on with a statement begun on the line
before, after an operator or before a leading `.`, is one level further in.

```ruby
total = first +
  second
names = list
  .select do |name|
    name.start_with?("a")
  end
call(first,
  second)
```

**Blocks** are written `do |name| ... end`, with the body on lines of its
own. A block written with braces becomes `do ... end`, when the parser would
read `do` in its place as it reads the brace. It would not in a command's
arguments, where `do` belongs to the command (`puts list.map { |x| x }`), or
in a loop's condition: those braces stay, and the rule `brace-block` reports
them. A lambda's braces become `do ... end` too, and its `->` is reported.

**One statement a line.** A semicolon between statements becomes a line
break. So do `then`, and the `do` of `while`, `until` and `for`: they are
dropped, and what followed them on the line goes on the next. A body never
shares its line with what opens it: `if a then b else c end` becomes five
lines. Semicolons inside parentheses and among a block's parameters stay.

**Spacing.** One space around a binary operator, `=` and `=>`, after a
comma, after a label's colon, and before a comment that follows code. None
inside parentheses and brackets, before a comma, around `.`, `&.` and `::`,
around a range's `..`, after a unary operator, a splat, `&` and a symbol's
colon, and between a method's name and the parenthesis of its arguments. A
hash's braces have a space inside them, `{ a: 1 }`, and an empty one has
none, `{}`. Where two operators written together would be read as one
(`* =` as `*=`), a space is kept between them.

**Blank lines.**

- At most one in a row.
- None at the start or the end of the file, after a line that opens a body,
  or before `end`, a closing bracket, `else` and their kin.
- One around each method, class and module: before its `def`, `class` or
  `module`, unless it begins a body, and after its `end`, unless a body ends
  there. The comments directly above a definition go with it, and the blank
  line goes above them.

**What is written as it was:**

- the text of every string, symbol, regular expression, percent literal and
  here document, and what each interpolates;
- the lines of a here document's body and its terminator;
- comments, less the spaces after them;
- `=begin ... =end` documents, at the start of the line;
- everything after `__END__`.

A line that starts a here document keeps its statements together, since the
body must follow it. A line that ends with a backslash still ends with one.
Lines end in `\n`, and the file ends in one.

**When lines matter.** A program can read its own line numbers, with
`__LINE__`. When the full layout would change what it reads, the formatter
keeps every line where it was, and changes only spacing and indentation:
semicolons, `then`, braces and blank lines stay. Backtraces name the lines
of the formatted file.

## The rules it reports

Each diagnostic has its file, line, column and rule. A rule's name is the
name `tools/check_ruby_style.py` gives it. The lines are the formatted
text's: a file is checked as it will be written.

| Rule | What it reports |
| --- | --- |
| `unless`, `until` | `unless` and `until`, and their modifiers |
| `modifier` | A statement modifier: `x if y`, `x while y`, `x rescue y` |
| `ternary` | `a ? b : c` |
| `word-operator` | `and`, `or` and `not` |
| `brace-block` | A block's braces that `do` would change |
| `numbered-parameter` | `_1` and `it` |
| `symbol-block` | `&:symbol` and `&method(...)` |
| `or-assign` | `\|\|=` and `&&=` |
| `safe-navigation` | `&.` |
| `multiple-assignment` | `a, b = 1, 2` |
| `percent-literal` | `%w`, `%i`, `%q`, `%(...)`, `%r` and the rest |
| `semicolon` | A semicolon the layout keeps, inside parentheses |
| `stabby-lambda` | `->` |
| `endless-def` | `def name = value` |
| `def-parentheses` | A method's parameters without parentheses |
| `call-parentheses` | A call's arguments without parentheses: `puts "a"` |
| `single-quote` | A string in single quotes |
| `interpolation` | An interpolation of anything but a plain name: `"#{ship.name}"` |
| `rescue` | A `rescue` that does not name a class and a variable: `rescue Error => error` |
| `metaprogramming` | `send`, `public_send`, `method_missing`, `define_method`, `instance_variable_get`, `eval` and their kin |
| `one-class` | A second class in a file |
| `file-name` | A file whose class, or whose one module, is not named after it: `ship.rb` holds `Ship` |
| `syntax-error`, `encoding`, `unsafe`, `too-large`, `no-memory` | Why a source was not formatted |

The style asks for more than a reader of tokens can see: an explicit
`return` where a method's value is used, `self.` before an object's own
methods, names in whole words. Review checks those.

## How it reads Ruby

The formatter has no grammar of its own. It reads Ruby with the engine's
mruby parser ([scripting](scripting.md#the-parser)), which reports to a
hook (`mrb_parser_set_token_hook()`, `src/mruby/include/mruby/compile.h`)
each token it hands the grammar, each comment and embedded document it
skips, and `__END__`: its kind, its bytes in the source, and the lexer's
state before and after it. The kinds are the grammar's, so the layout knows
what the parser knew: a `do` of a block from one of a loop, a `{` of a
hash from one of a block, a `-` that negates from one that subtracts, a
modifier `if` from a statement. The layout never changes a token's text,
apart from braces that become `do` and `end`, and the spacing rules keep
the space that the lexer reads a token by, as in `foo -1` and `foo [1]`.

## What it leaves alone

- **Line length.** Long lines are not wrapped, and short ones are not
  joined: a statement keeps the line breaks it was written with.
- **A here document's body** is not indented with the code around it, even
  with `<<~`, which would allow it.

## Not yet

- **The front ends.** `badger format [--check] <paths>...` waits for the
  command shape (#483). The style check in Python, `tools/check_ruby_style.py`,
  is to be replaced by these rules (#487).
- **Ruby in documentation**, the ` ```ruby ` blocks of Markdown and the
  `@code{.rb}` blocks of headers, is neither formatted nor checked by the
  formatter yet (#487).
