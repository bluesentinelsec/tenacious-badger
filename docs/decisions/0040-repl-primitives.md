# 0040: A REPL is made of editing primitives that know no terminal

**Date:** 2026-12-21

Builds on [0035](0035-library-benchmarks.md), which judged the library by
benchmarks of its own, [0030](0030-primitives-and-opinions.md), which gave
every API a primitive and a productivity layer, and
[0038](0038-string-library-benchmarks.md), whose views and builder the
editing primitives hold their text in.

**Decision:**
- **The author asked for an interactive REPL for the Ruby layer, built on
  primitives first**, and gave benchmarks for them, which join the scorecard
  as benchmark T
  ([`docs/library-benchmarks.md`](../library-benchmarks.md#t-the-repl-primitives)):
  - a line editor's buffer: edits at a cursor by byte and by code point,
    moves by character, word, line, buffer and column, a kill ring, bounded
    undo and redo, several lines, the region changed since it was drawn, and
    hooks for syntax colors; the buffer owns its text and its views last
    until the next change;
  - a history: append, previous and next, jump, incremental search both
    ways, times, a size with eviction, entries apart from the buffer, and
    persistence as strings with the file apart;
  - key bindings: a key event with characters, special keys, modifiers and
    sequences, a table of bindings to actions and callbacks, Emacs's
    defaults, rebinding while it runs, and no terminal in any of it;
  - completion: the prefix found by a pluggable rule, candidates from a list
    or a function, filtered and ranked, prefix and subsequence matching,
    display, description and a tag, next, previous, accept and cancel, a
    layout in columns or pages, providers, and an explicit session object;
  - a terminal's raw mode, keys, cursor, clearing, colors, resizes and
    partial updates;
  - help made from the primitives: the bindings with their actions' names
    and descriptions, the sources, the candidates with descriptions;
  - a mini-REPL wired in a few dozen lines, everything tested without a
    terminal, and keystroke latency, large history searches and large
    completion lists measured.
- **The REPL shells, the terminal's and an IDLE-like GUI's, are built on
  them afterwards** (#778, #779).

**Why:** A REPL is the shortest loop between a developer and the runtime,
and the Ruby layer needs one. Its parts are the same as a shell's, a
debugger's console and a GUI's text field: text edited at a cursor, a
history, keys bound to actions, and completion. Made as primitives that
know no terminal, the same parts serve a terminal, a GUI and a test.

**How it is applied** (the implementer's reading, which the author may
change without a new record):
- **Five headers of primitives and one of the productivity layer.**
  `edit_buffer.h`, `line_history.h`, `keymap.h` and `completion.h` know
  nothing of each other except where a completion is accepted into a
  buffer. `edit_actions.h` is the productivity layer: an edit context joins
  a buffer, a history and a completion, and the standard actions (named as
  readline names them) act on it. `vt.h` is the sequences a terminal is drawn
  with. The source is a module of its own, `src/edit`.
- **`line_editor.h` is reshaped as the terminal's productivity layer over
  them**, keeping its byte-for-byte output on one line. Its own history and
  completion functions are removed, with no alias: the history is a
  `tb_line_history` and completion a `tb_completion`, reached through the
  editor or given in its options. That is a breaking change, made before
  1.0.0 as principle 16 allows.
- **An action never draws or writes.** It returns a signal (accept, bell,
  list the candidates, clear the screen, interrupt, end) for the front end,
  so that the actions are the same for a terminal and a GUI.
- **A keymap refuses a sequence that is both a binding and the beginning of
  another**, rather than waiting for a time-out as readline's Escape does:
  with no time-out a keymap is deterministic, and its tests need no clock.
  Alt is a modifier of the keystroke; a terminal's decoder already joins
  Escape and the key after it.
- **The buffer is one array with its lines' starts kept**, so an edit costs
  time linear in the text after it: 11.5 µs a keystroke in 1 MiB on an M1
  Max. A gap buffer or a rope waits until a text that large is edited a key
  at a time.
- **A word is Unicode's `\w`** for moves and kills, and a spaced word, a run
  of anything but space, for Ctrl+W and for the default word of completion,
  as shells take them. Case is ignored in completion and history search by
  Unicode's simple case folding, as regular expressions ignore it (decision
  0039).
- **The history file is a line an entry**, with backslash, line feed and
  carriage return escaped so that an entry of several lines is one line, and
  no times: readable, and diffed and edited by hand.
- **Vi's keys wait** (#781): the keymap has no modes yet.

**Rules out:**
- An editing primitive that writes to a terminal, reads a clock, or keeps a
  global.
- An action of the standard set that a front end must special-case to draw.
- A history or a completion owned only by the line editor, out of reach of
  a GUI.
- A key binding resolved by waiting for time to pass.
