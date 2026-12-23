# The Ruby REPL

`badger repl` evaluates Ruby as it is typed, as `irb` does for CRuby and
`node` does for JavaScript. Each entry's value is printed, its local
variables are kept for the next entry, and the scripts of the current
directory are required by their paths, as a [tool project](tools.md)
requires them. It is the shortest way to try the Ruby API, to explore a
project's classes, and to check what a line of Ruby does before it goes into
a file.

```text
$ badger repl
Tenacious Badger 0.13.0, Ruby by mruby. .help for help; exit or Ctrl+D to leave.
>> speeds = [3, 1, 2]
=> [3, 1, 2]
>> speeds.sort
=> [1, 2, 3]
>> _.sum
=> 6
```

The REPL is a C API of the runtime first (`badger/ruby_repl.h`), and
`badger repl` is its front end ([decision 0010](decisions/0010-go-shaped-toolchain.md),
[decision 0041](decisions/0041-ruby-repl.md)). A program embeds the same
REPL as its own console: [Embedding it](#embedding-it) below.

## Starting it

```text
badger repl                          # in the project here, on the terminal
badger -C tools/weather repl         # in another directory
badger repl --no-history             # keep no history in a file
echo 'puts(6 * 7)' | badger repl     # read entries from a pipe
badger repl < setup.rb               # or a file, entry by entry
badger repl --keys 'x=6*7 Enter x Enter'   # press keys with no terminal
```

| Option | Does |
| --- | --- |
| `--no-history` | Neither reads nor writes the history's file; the history lasts while the REPL runs. |
| `--keys KEYS`, `-k` | Presses the keys given, with no terminal, and prints each entry after its prompt, then what it gives. Words are apart; a word that names a key (`Enter`, `Tab`, `C-r`, `M-f`, `Space`) is that key, and any other word is text typed a character at a time. It is how the REPL's tests drive it, and how to show a session in a script. |
| `--color auto\|always\|never` | badger's own option: whether values, errors and the entry are colored ([color](badger.md#color)). |
| `-C DIR` | badger's own option: runs it in another directory. |

**What it reads from.** On a terminal it edits each entry with the keys
below. When standard input is a pipe or a file it reads entries without
editing, joining lines until an entry is whole, and prints only what the
entries print and give. What is left unfinished at the end of the input is
evaluated, so that its syntax error is reported.

**Leaving.** `exit`, `quit`, `.exit` or Ctrl+D on an empty entry leaves.
`exit(3)` and `.exit 3` leave with that exit status, which becomes
badger's; the end of the input gives 0.

## Entries

An entry is Ruby, one line or many. Enter takes it once Ruby says it is
whole. An open `def`, `class`, `do` block, bracket, string or here document,
or a line that ends in an operator, a dot or a backslash, goes on to a new
line with the continuation prompt `..`:

```text
>> def area(width, height)
..   return width * height
.. end
=> :area
>> area(3, 4)
=> 12
```

**Alt+Enter** (or Esc then Enter) begins a new line whatever the entry is,
and **Ctrl+C** abandons the entry being typed. An entry that no more text
could mend, `1 + )`, is taken at once, so that its error is reported.

**Ctrl+C while an entry runs** stops it, as irb does: the entry raises
`Interrupt` where it is, the error is printed with its backtrace, and the
REPL goes on with every local the entry had changed so far:

```text
>> count = 0
=> 0
>> while true; count += 1; end
^C(repl):2: interrupted (Interrupt)
>> count
=> 48214577
```

`Interrupt` is an `Exception` and no `StandardError`, so an entry's
`rescue => error` lets it through and its `ensure` runs; only
`rescue Interrupt` stops it. It is raised at the next loop's turn or the
next block or method entered, so an entry stuck in one long call of C, as
a huge string's `*` is, stops when that call returns. Another request to
stop while an entry runs, as `kill` sends, interrupts it too and ends the
REPL, with status 143 (129 when the terminal hung up).

**What is kept from entry to entry:**

- **Local variables.** What one entry assigns, the next reads. A block
  keeps the locals it closed over, as in a script.
- **`_`**, the value of the last entry that ran. An entry that raises
  leaves `_` as it was.
- **Methods, classes and constants** defined at the top level, as a script
  defines them.

**What it prints.** A value is printed after `=> ` as `inspect` writes it.
An object whose `inspect` raises is printed as Ruby's plain `to_s`,
`#<Ship:0x...>`, with a note. An error goes to standard error, as Ruby
reports one, with its class and its backtrace:

```text
>> def launch
..   raise(ArgumentError, "no fuel")
.. end
=> :launch
>> launch
(repl):2:in launch: no fuel (ArgumentError)
	from (repl):4
```

The entries are one file, `(repl)`, whose lines are counted on from entry
to entry, so a backtrace through methods defined in earlier entries names
the lines they were typed on.

**What it can reach.** The REPL's state is granted every
[feature](scripting.md#features) this build carries, so `puts`, `p`,
`gets`, `warn`, `exit` and `ARGV` are the console's, and write where the
REPL writes. `require("lib/ship")` reads `lib/ship.rb` of the current
directory, and `require_relative` works from a required file, as in a tool
project ([tools](tools.md)).

## Keys

The REPL edits with Emacs's keys, as readline, irb and most shells do. The
whole list, with each key's action, is `.keys`. These are the ones used
most:

| Keys | Do |
| --- | --- |
| Enter | Take the entry, or with an unfinished one, begin a new line |
| Alt+Enter | Begin a new line of the entry |
| Tab | Complete the name at the cursor; again, list what it could be |
| Up, Down (Ctrl+P, Ctrl+N) | Move between the entry's lines; from the first or the last, recall an older or a newer entry |
| Ctrl+R, Ctrl+S | Search the history as the query is typed, newest or oldest first; Enter takes what is found, Ctrl+G puts the entry back |
| Ctrl+A, Ctrl+E | The start and end of the line |
| Alt+F, Alt+B (Ctrl+Right, Ctrl+Left) | A word forward and back |
| Ctrl+K, Ctrl+U, Ctrl+W, Alt+D | Kill to the end or start of the line, back to a space, or the next word |
| Ctrl+Y, Alt+Y | Paste the newest kill; then go round the older ones |
| Ctrl+_ , Alt+_ | Undo and redo |
| Ctrl+L | Clear the screen |
| Ctrl+C | Abandon the entry; while one runs, interrupt it |
| Ctrl+D | Delete the character under the cursor; on an empty entry, leave |

Text pasted into a terminal that brackets pastes is taken as typed text,
newlines and all, and not run line by line.

## Completion

Tab completes what is at the cursor, from the REPL's own state, without
running any code:

| After | Completes | Example |
| --- | --- | --- |
| A name | Local variables, methods (those entries defined, and Kernel's), constants, globals, instance variables and keywords | `gree` Tab is `greeting` |
| `receiver.` | The receiver's public methods. A receiver is a local, `self`, an instance variable, a global, a constant path, or a literal: a number, a string, a symbol, `[...]` or `{...}` | `greeting.upc` Tab is `greeting.upcase`; `"abc".rev` Tab is `"abc".reverse` |
| `Module::` | The module's constants, and its own methods | `Math::P` Tab is `Math::PI` |
| `require("` | The scripts and directories of the current directory, without `.rb` | `require("li` Tab is `require("lib/` |
| `.` at the start | The REPL's commands | `.hi` Tab is `.history` |

**A receiver that would have to run is not completed.** `make_ship.` Tab
finds nothing, since only calling `make_ship` would say what it returns, and
completion never calls anything. Assign it to a local first:
`ship = make_ship`, then `ship.` Tab.

When the candidates share no longer prefix, a second Tab lists them, each
tagged with what it is (`local`, `method`, `constant`, `keyword`, `file`,
`directory`, `command`). Tab in the list goes round them.

## Commands

A command begins with a dot, as node's REPL has them, so that no command is
ever Ruby. `exit` and `quit` alone also leave, as in irb.

| Command | Does |
| --- | --- |
| `.help` | Says how the REPL is used, and lists its commands. |
| `.keys` | Lists every key and what it does. |
| `.ls` | Lists the names in reach: locals, methods, constants and globals. |
| `.ls RECEIVER` | Lists a receiver's methods, or a module's constants and methods: `.ls greeting`, `.ls Math`. |
| `.history` | Lists the last 20 entries, numbered; `.history 50` lists 50. |
| `.exit` | Leaves; `.exit 3` leaves with exit status 3. |

A program that embeds the REPL adds commands of its own
(`tb_ruby_repl_add_command()`), and they are listed by `.help` and
completed by Tab.

## History

Every entry taken is kept in the history, an entry of several lines as one.
`badger repl` keeps it in `repl_history` under badger's home: `BADGER_HOME`
when it is set, `~/.badger` otherwise. The file is read when the REPL starts
and written after each entry, before the entry runs, so that an entry that
ends the process is kept. It holds the latest 1,000 entries, one to a line,
with a newline in an entry written `\n`. A file that cannot be written is
reported once, and the REPL goes on. `--no-history` neither reads nor
writes it.

## Colors

On a terminal, the entry is colored as it is typed, by what Ruby's own
tokenizer says each part is: keywords magenta, constants bold blue, numbers
cyan, strings green, symbols yellow, regular expressions red, instance and
global variables blue, and comments dim. A value is colored the same way,
and an error is red. `--color never`, or `NO_COLOR`, turns colors off;
[color](badger.md#color) has the whole policy.

## Embedding it

The REPL is `badger/ruby_repl.h`, and needs no host: a game or a tool makes
one as its developer console, in a terminal, in a window ([In a
window](#in-a-window)), or in a test.

```c
tb_ruby_repl_options options = {0};
options.directory = "/path/to/project"; /* what require reads */
options.color = true;
tb_ruby_repl *repl = NULL;
if (tb_ruby_repl_create(&options, &repl) == TB_SCRIPT_OK)
{
    tb_terminal *terminal = NULL;
    if (tb_terminal_open(NULL, &terminal, NULL) == TB_TERMINAL_OK)
    {
        (void)tb_ruby_repl_run(repl, terminal, NULL);
        tb_terminal_close(terminal);
    }
    tb_ruby_repl_destroy(repl);
}
```

**Three front ends, one REPL.** `tb_ruby_repl_run()` reads from a terminal
through the line editor. `tb_ruby_repl_run_plain()` reads lines from a pipe
or a reader of the caller's. `tb_ruby_repl_key()` hands it one keystroke
at a time, with no terminal at all, and evaluates an entry it takes there
and then: what a test does. It returns what the front end should do (draw
the candidates, ring, leave), since the REPL draws nothing itself. A GUI's
REPL evaluates on a thread of its own instead ([In a window](#in-a-window)).

**Every opinion is a field.** The options choose the Ruby state (the
REPL's own, or one of the program's, borrowed), the directory `require`
reads, where values and errors are written (`tb_script_console`), the
history's file and size, the prompts, colors and their styles, and the
banner. The REPL's parts are reached and changed one at a time: its keymap
rebinds a key (`tb_ruby_repl_keymap()`), its completion takes another
source (`tb_ruby_repl_completion()`), and its history and buffer are the
[editing primitives](editing.md).

**Below it is the session**, `badger/script.h`'s primitive: a
`tb_script_session` evaluates entries at the top level of a state with
their locals kept (`tb_script_session_eval()`), says whether an entry is
whole (`tb_script_session_check()`), reads its tokens
(`tb_script_session_tokens()`), and lists the names in reach and a
receiver's members (`tb_script_session_names()`,
`tb_script_session_members()`), all without running anything but the entry.
A program that wants a REPL of a shape of its own builds it from the
session and the editing primitives, as `badger/ruby_repl.h` does.

[`examples/ruby_console`](examples.md) is a program's console made this
way: it defines a class in C, `Thermostat`, that the console reads and
sets, and a command of its own, `.status`.

## In a window

`badger/ruby_repl_view.h` puts the same REPL in a GUI, IDLE's kind: a
widget a program places in its own window as a tool's console, a game's
debug panel, or the studio's REPL. It is a **transcript** over an
**input**:

- **The transcript** is a read-only text box: each entry after its prompts,
  what it printed and its value or its error, colored by Ruby's tokens and
  by what the REPL wrote (the prompt, `=> `, an error and its backtrace).
  Its text is selected and copied as any text box's is, and it keeps to its
  end while output comes, unless it was scrolled up to read. It keeps
  1 MiB by default, dropping its oldest lines whole.
- **The input** is the REPL's edit buffer, drawn with its prompts and its
  colors: every key of [Keys](#keys), Tab to complete with the candidates
  listed under it, Ctrl+R's search shown as at a terminal, and a paste from
  the clipboard (Command+V, Control+V, Control+Shift+V or Shift+Insert)
  taken whole, newlines and all.

**Entries run on a thread of the view's own**, so the window goes on while
one runs. What it prints comes into the transcript as it is printed, Ctrl+C
interrupts it, and keys typed meanwhile are kept and typed once it ends, as
a terminal's type-ahead is. Ruby's `gets` reads a line typed into the input;
Ctrl+D there is the end of the input. Escape ends a completion listed or a
search; otherwise it is the window's, which a host takes to pause.

```c
tb_ruby_repl_view_options options = {0};
options.repl.directory = "/path/to/project";
options.repl.history_path = "/home/me/.badger/repl_history";
tb_ruby_repl_view *view = NULL;
if (tb_ruby_repl_view_create(tb_gui_root(gui), &options, &view) == TB_SCRIPT_OK)
{
    tb_grid(tb_ruby_repl_view_widget(view), &(tb_grid_options){.sticky = TB_STICKY_NSEW});
    tb_widget_focus(tb_ruby_repl_view_input(view));
}
/* ... the GUI is fed and updated each frame; the view needs no call ... */
tb_ruby_repl_view_destroy(view); /* before the GUI */
```

The view's options are the REPL's, with the transcript's limit, the keys
kept while an entry runs, the font's size and a palette of a color for each
style; without one, the view follows the GUI's appearance, light or dark.
Its REPL is reached with `tb_ruby_repl_view_repl()` while no entry runs, to
add a command or bind a key. A front end of a shape of its own is made from
what the view is made from: the REPL's edit context fed keystrokes
(`tb_window_keys_down()` and `tb_window_keys_text()` make a window's keys
ones), `tb_ruby_repl_submit()` on a thread of its own, and the REPL's
output function (`tb_ruby_repl_options.output`), which gives what the REPL
writes a styled run at a time, so that a GUI colors it with no escape
sequences to read.

[`examples/ruby_desktop`](examples.md) is a desktop application whose
window is a REPL view, with a command of its own, `.theme`, that switches
between light and dark.

**In the studio**, the view is the Ruby REPL plugin
([plugins](plugins.md)), in the home screen's Plugins row. `badger repl
--gui` opens it by itself, in the current directory, with the history
`badger repl` keeps; `exit` closes it, and Escape, when nothing of the
REPL's wants it, pauses it under the host's menu. Its look and its
appearance are the options', and change with them.

## What it costs

`tb_bench repl` measures it (release build, Apple M1 Max):

| Case | Time |
| --- | --- |
| An entry evaluated through a session | 1.4 µs |
| An entry evaluated through the REPL, kept in the history | 1.9 µs |
| An entry's tokens read, 80 bytes | 2.0 µs |
| An entry's tokens read, 4 KiB | 93 µs |
| A key typed into an entry, its colors taken | 2.0 µs |
| Tab after a receiver, its methods found and matched | 29 µs |

A key is drawn in a few microseconds, far below what a person notices; the
line editor's own costs are in [editing](editing.md).

## Not yet

- **Vi's keys** (#781).
- **Completion of a method's result**, which would need its type without
  calling it: by design, completion never runs code.

## Compared with irb

| irb | badger repl |
| --- | --- |
| `irb` | `badger repl` |
| `_` | `_` |
| `exit`, `quit`, Ctrl+D | the same, and `.exit` |
| `ls`, `show_source`, `help` commands | `.ls`, `.help`, `.keys`, `.history`: commands begin with a dot |
| `~/.irb_history` | `~/.badger/repl_history` |
| `-r library` | `require("lib/name")` as the first entry |
| Multi-line entries, colors, Tab completion | The same, without running any code to complete |
