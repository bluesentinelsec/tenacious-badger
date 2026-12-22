# 0041: The Ruby REPL is a runtime API over script sessions and the editing primitives

**Date:** 2026-12-22

Builds on [0040](0040-repl-primitives.md), which made the editing
primitives a REPL is made of, [0010](0010-go-shaped-toolchain.md), which
made every command a C API of the runtime first, and
[0030](0030-primitives-and-opinions.md), which gave every API a primitive
and a productivity layer.

**Decision:**
- **The author asked for the terminal's Ruby REPL**, and gave benchmarks of
  a high-quality REPL for it to meet: primitives with no terminal, clock or
  global, created and destroyed explicitly, and a headless driver; the line
  editor's buffer, history, key bindings whose actions return signals and
  never draw, and completion; raw mode always restored; a mini-REPL driven
  by the terminal and by synthetic keys with its latency measured; the same
  primitives driving a GUI REPL; a Ruby REPL on mruby that evaluates
  expressions, shows results, takes entries of several lines, keeps a
  history and completes Ruby's names, reachable from C, started by a
  `badger` command and tested by feeding it keys; and its cost measured
  with no hidden dependency. They join the scorecard's benchmark T
  ([`docs/library-benchmarks.md`](../library-benchmarks.md#t-the-repl-primitives)).
- **Its tracking issue** asked for the parser's own judgement of a whole
  entry, completion of constants, a receiver's methods, locals and
  `require` paths, each tagged, colors from Ruby's tokenizer, values printed
  with `inspect` and errors with their backtrace, the history in
  `~/.badger/repl_history`, and a `badger repl` command over a C API (#778).

**Why:** The REPL is the shortest loop between a developer and the Ruby
API. Made a runtime API first, the same REPL is a game's developer
console, a tool's, a GUI's and a test's, as the command line's is.

**How it is applied** (the implementer's reading, which the author may
change without a new record):
- **Two layers.** A **script session** (`tb_script_session`, in
  `badger/script.h`) is the primitive: entries evaluated at the top level
  of a state, their local variables kept from one to the next as mirb keeps
  them, `_` the last value, errors in one file, `(repl)`, whose lines count
  on; and, without running anything, whether an entry is whole (from the
  parser's own state, as mirb asks it), its tokens (from the parser's token
  hook), the names in reach, a receiver's members and the scripts a
  `require` names. **`badger/ruby_repl.h`** is the productivity layer: a
  REPL joins a session to an edit buffer, a line history, a completion and
  a keymap, and adds the REPL's opinions, each an option, a command, a
  source or a binding.
- **Three front ends, one REPL**: a terminal through the line editor, a
  pipe a line at a time, and keystrokes handed to it with no terminal,
  which is what a GUI's REPL and the tests do. A front end is told what to
  do by the edit context's signals; the REPL draws nothing.
- **Completion never runs code.** A receiver is completed only when its
  class is known without a call: a local, `self`, an instance variable, a
  global, a constant path or a literal. Kernel's functions, hooks and names
  beginning with two underscores are left out after a receiver, as irb
  leaves out private methods.
- **Commands begin with a dot**, as node's REPL has them, so that no command
  is ever Ruby: `.help`, `.keys`, `.ls`, `.history`, `.exit`. `exit` and
  `quit` alone leave, as in irb, and `exit(n)` gives the exit status.
- **The history is written after each entry, before it runs**, so that an
  entry that ends the process is kept; `badger repl` keeps it in
  `repl_history` under `BADGER_HOME`, or `~/.badger`.
- **`badger repl` runs in the current directory** and grants every feature
  the build carries, since a REPL is for trying things; `require` reads the
  directory's scripts as `badger run` does.
- **mruby gains `mrb_gv_foreach()`**, to list the globals, beside its
  `mrb_iv_foreach()`.

**What it rules out:** a REPL that draws for itself, so that only one front
end could use it; completion that calls a method to learn what it returns;
commands that could be mistaken for Ruby; and a REPL in the host alone,
which no other program could embed. Interrupting a running entry is left
for #783.
