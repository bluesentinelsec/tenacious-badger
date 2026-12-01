# The Ruby formatter

Ruby in this project has one layout and one spelling of each thing, and the
formatter writes them, as gofmt and `gofmt -s` do for Go. It is
[AGENTS.md](../AGENTS.md)'s "Ruby style: plain and obvious" made automatic:
where Ruby allows several forms, it writes the one the style chooses,
rewriting `unless`, modifiers, ternaries, single quotes and the rest; what it
cannot rewrite without changing the program, such as `x rescue y` or `||=`,
it reports ([decision 0013](decisions/0013-one-form-formatter.md)). There are
no options.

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

## A project's tree

`tb_ruby_format_tree()` formats a whole project, as Go's `go/format` and
`gofmt -l`, `-d` and `-w` do: front ends such as `badger format` list,
diff or write its files.

```c
tb_ruby_format_tree_options options = {0};
options.write = true; /* zero: check only */
tb_ruby_format_report *report = NULL;
tb_fs_result walked = tb_ruby_format_tree("Weather-Report", &options, &report);
for (size_t index = 0; index < tb_ruby_format_report_count(report); index++)
{
    const tb_ruby_format_file *file = tb_ruby_format_report_file(report, index);
    /* file->path, file->changed, file->written, file->diff, file->output */
}
tb_ruby_format_report_destroy(report);
```

- **The files** are the `.rb` files under the root, tests (`*_test.rb`)
  among them, found without following links and formatted in order of
  path. `tb_ruby_format_selects()` says which: none that is hidden or under
  a hidden directory (`.git`, `.badger`) or one whose name begins with `_`, as `badger test` sets them aside, and none under the root's `out/`,
  where builds and packages go (decisions
  [0010](decisions/0010-go-shaped-toolchain.md) and
  [0011](decisions/0011-tool-project-layout.md)). A caller leaves more out
  with `options.exclude`, paths relative to the root. A root that is a file
  is formatted alone, whatever its name.
- **Each file's entry** says whether formatting changes it (it is not
  formatted, as `gofmt -l` lists), what formatting gave, its diagnostics,
  and a unified diff to its formatted text. A file that cannot be read, or
  written back, says why in its entry; only a directory that cannot be
  read stops the walk.
- **Writing back** replaces each changed file whole, through
  `tb_fs_replace_file()`: a reader sees the old file or the new one, never
  part of either. A file the formatter refuses is not written.
- **The diff**, `tb_ruby_format_diff()`, is `diff -u`'s: `--- a/path` and
  `+++ b/path`, then each change in a hunk with three lines of context,
  found by Myers' algorithm. Past 1024 differences between the texts'
  common start and end, it writes the lines between as one change, which
  is correct if not the shortest.

## What it promises

- **The program does not change.** The formatter compiles the source and
  its result with the engine's mruby, and compares the two programs
  instruction by instruction: their instructions, constants, symbols,
  locals, exception handlers and nested methods and blocks. Only the lines
  that their debug information records may differ. A rewrite or a layout
  whose program differs is not used.
- **Two spellings of one meaning compile alike** for the comparison, and
  only these (mruby's `canonical` compile, `src/mruby/include/mruby/compile.h`;
  a program compiled so is compared, never run):
  - the condition of an `if`, `while` or `until` without the parentheses
    around it and the `!` before it, which swaps the branches or turns
    `while` into `until`: `if !(x)` is `unless x`. That assumes `!` is
    `BasicObject#!`, which the style, reopening no core class, keeps;
  - a local, instance, global or class variable assigned an `if` with both
    branches, or a method returning one, as the `if` with the assignment or
    the `return` in each branch: `x = c ? a : b` is `if c` with `x = a` and
    `x = b`.

  Everything else the parser already compiles alike: `and` and `&&`, `not`
  and `!`, `'a'` and `"a"`, `:a => 1` and `a: 1`, `x += 1` and `x = x + 1`,
  a bare `rescue` and `rescue StandardError`. The same suites the
  formatter is tested on, mruby's, also run as it writes them, and pass.
- **Comments are kept**, each with its text, in its order.
- **Formatting is idempotent.** A formatted source formats to itself.
- **A source it refuses is left as it is**, byte for byte.

The tests hold it to each promise over every Ruby file of the project, the
demos', the runtime's own (`mrblib` and the gems) and mruby's suites, which
use every form of the language.

## One form for each thing

The formatter rewrites each spelling below to the one the style writes,
then lays the result out. Rewriting and layout alternate until the text
settles, since a layout can uncover a rewrite. Each rewrite is tried on
every place it applies, and a rewrite is kept only where the program stays
the same; the places where it does not are found by halving the set, and
left as they are. A program that reads its own lines (`__LINE__`,
backtraces) keeps the rewrites that move no line.

| Ruby allows | The formatter writes | Notes |
| --- | --- | --- |
| `unless c` | `if !c` | `!c` for one name or literal, `!(c)` for more; `unless !c` becomes `if c` |
| `until c` | `while !c` | as `unless` |
| `x if c`, `x unless c`, `x while c`, `x until c` | `if c`, `x`, `end` on lines of their own | The last modifier of a statement first: `x if a if b` becomes two `if`s. Not `begin ... end while c`, which runs its body first, nor a statement that starts a here document |
| `c ? a : b` as a statement | `if c`, `a`, `else`, `b`, `end` | `c ? a : d ? b : e` becomes `if`, `elsif`, `else` |
| `x = c ? a : b`, `return c ? a : b` | an `if` that assigns or returns in each branch | `x` a local, instance, global or class variable |
| `if (c)`, `while (c)` and their kin | `if c` | Kept around an assignment, `while (line = gets)` |
| `not x`, `a and b`, `a or b` | `!x`, `a && b`, `a \|\| b` | With parentheses where `&&` and `\|\|` bind tighter than `and` and `or` did: `a or b and c` becomes `(a \|\| b) && c` |
| `x += 1` and every operator but `\|\|=` and `&&=` | `x = x + 1` | `x` a variable; the right side in parentheses unless it is one operand |
| `puts "a"`, `super x`, `yield x` | `puts("a")`, `super(x)`, `yield(x)` | A command's arguments end where Ruby ends them: at the line's end, a modifier, `and`, `or`, or the command's `do` |
| `def name a, b` | `def name(a, b)` | |
| `def name()` | `def name` | |
| `receiver.name()` | `receiver.name` | A call without a receiver keeps its `()`, which tells it from a local variable |
| `def name(a) = value` | `def name(a)`, `value`, `end` | |
| `Foo::name`, `Foo::Name()` | `Foo.name`, `Foo.Name()` | `::` is for constants |
| `proc.(x)` | `proc.call(x)` | |
| `rescue => error`, `rescue` | `rescue StandardError => error`, `rescue StandardError` | The class a bare `rescue` rescues, named |
| `'text'`, `%q(text)` | `"text"` | Escaping `"`, `\` and a `#` before `{`, `$` or `@` |
| `%Q(text)`, `%(text)` | `"text"` | |
| `"\(\-"` | `"(-"` | No backslash before punctuation that needs none; `\"`, `\\` and `\#{` keep theirs |
| `"\x4Fé"` | `"\x4fé"` | Hexadecimal escapes in lowercase |
| `?a` | `"a"` | |
| `:"name"` | `:name` | When the name needs no quotes |
| `%w[a b]` | `["a", "b"]` | One element a line when the list was on several |
| `:name => value` | `name: value` | For a name that is a label; other keys keep `=>` |
| `[1, 2,]`, `{ a: 1, }`, `f(1,)` | `[1, 2]`, `{ a: 1 }`, `f(1)` | No trailing comma, on one line or several |
| `0X1F`, `1E3`, `017`, `0d10` | `0x1f`, `1e3`, `0o17`, `10` | Lowercase letters, `0o` for octal, no `0d` |
| `{ \|x\| ... }` | `do \|x\| ... end` | The layout's (below) |
| `then`, `;`, a loop's `do` | a line break | The layout's |

What a rewrite does not reach stays as written, and its rule reports it:
code inside a string's interpolation, a ternary inside an expression
(`p(a ? b : c)`), and the forms no rewrite can make equal, listed under
[the rules it reports](#the-rules-it-reports).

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

A rule whose spelling the formatter rewrites reports only what a rewrite
left: a modifier in a statement that starts a here document, `unless` in a
program whose lines a rewrite would move. The others report what no rewrite
can make the same program, and say why below.

| Rule | What it reports |
| --- | --- |
| `unless`, `until` | `unless` and `until` the rewrites left: in `begin ... end until c`, or where they would move a line a program reads |
| `modifier` | A statement modifier left as it is: always `x rescue y`, which rescues what `x` raises, and `begin ... end while c` |
| `ternary` | `a ? b : c` inside an expression, such as an argument |
| `word-operator` | `and`, `or` and `not` the rewrites left |
| `brace-block` | A block's braces that `do` would change: in a loop's condition |
| `numbered-parameter` | `_1` and `it`: naming the parameter changes the block's locals |
| `symbol-block` | `&:symbol` and `&method(...)`: a block differs in arity and in what it may call |
| `or-assign` | `\|\|=` and `&&=`: an `if` would differ in the statement's value and in `false` |
| `safe-navigation` | `&.`: comparing with `nil` would treat `false` otherwise |
| `multiple-assignment` | `a, b = 1, 2`: the right side is evaluated before any assignment |
| `percent-literal` | `%i`, `%W`, `%I`, `%r`, `%x` and `%s`: `%i` makes its symbols at run time, the others interpolate or are no string |
| `semicolon` | A semicolon the layout keeps, inside parentheses |
| `stabby-lambda` | `->`: `lambda` is a method call, `->` is not |
| `endless-def` | `def name = value` without parentheses, which compiles otherwise than its `def ... end` |
| `def-parentheses` | A method's parameters without parentheses, left as they are |
| `call-parentheses` | A call's arguments without parentheses, left as they are: in an interpolation |
| `single-quote` | A string in single quotes, left as it is: in an interpolation |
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

The rewrites read the same tokens, with the brackets and keyword bodies
paired and each token's depth, and find the statement or expression around
a token from them: a statement ends at a newline the lexer returns, a `;`,
`then` and their kin, or the closer of what holds it, and a command's
arguments also at a modifier, `and`, `or` and the command's `do`. Each
rewrite is an edit of the text, kept or left by the comparison.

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
- **`%i[a b]`** is reported, not rewritten: the comparison tells its
  symbols, made at run time, from `[:a, :b]`'s (#536).
