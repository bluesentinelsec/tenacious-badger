# Editing

The editing primitives are what a REPL, a line editor or a GUI's text field
is made of: the text being typed, the lines typed before it, the keys and what
they do, and completion. None of them knows a terminal or a window, so the
same ones drive a terminal's REPL, a GUI's and a test that presses keys.
Decision [0040](decisions/0040-repl-primitives.md) records them, and library
benchmark T ([scorecard](library-benchmarks.md#t-the-repl-primitives)) holds
them to the benchmarks the author gave.

| Header | What it is | Layer |
| --- | --- | --- |
| `edit_buffer.h` | The text at a cursor: moves, deletions, a kill ring, undo and redo, the change since it was drawn, a highlighter | Primitive |
| `line_history.h` | The lines entered, to recall, search and keep in a file | Primitive; its two file functions are productivity |
| `keymap.h` | Keystrokes as values, sequences of them bound to named actions, keys resolved as they come | Primitive |
| `completion.h` | The word at a cursor, candidates from sources, matched, ranked, chosen and put in place | Primitive |
| `edit_actions.h` | An edit context joining the four, the standard actions of a line editor, and Emacs's keys for them | Productivity |
| `vt.h` | VT sequences for a program that draws a part of a terminal's screen | Primitive |
| `line_editor.h` | A terminal's whole line editor over all of them ([terminals](terminal.md#the-line-editor)) | Productivity |

## A REPL from the primitives

`examples/mini_repl` is a REPL wired from the primitives in a few dozen
lines (`repl_open()` and `press()`), driven two ways: by the line editor on a
terminal, and with `--keys`, by keystrokes handed straight to the edit
context with no terminal, as its tests drive it. The heart of it:

```c
tb_edit_buffer_create(NULL, &buffer);
tb_line_history_create(NULL, &history);
tb_completion_create(NULL, &completion);
(void)tb_completion_add_source(completion, &(tb_completion_source){
    .name = "commands", .function = complete_commands});
tb_keymap_create(NULL, &keymap);
tb_edit_actions_bind_emacs(keymap);
tb_edit_context_create(&(tb_edit_context_options){
    .buffer = buffer, .history = history, .completion = completion}, &context);

tb_keymap_state state = TB_KEYMAP_STATE_INIT;
for (;;)
{
    const tb_keystroke key = next_key(); /* From a terminal, a window or a test. */
    const tb_edit_signal signal = tb_edit_context_key(context, keymap, &state, &key);
    if (signal == TB_EDIT_SIGNAL_ACCEPT)
    {
        evaluate(tb_edit_buffer_text(buffer));
        (void)tb_line_history_add(history, tb_edit_buffer_text(buffer), now);
        tb_edit_context_reset(context);
    }
    draw(context); /* tb_edit_context_shown(), and the buffer's change. */
}
```

A front end does three things: it turns its own keys into `tb_keystroke`
values (a terminal's with `tb_keystroke_from_terminal()`), it acts on the
signal each key returns, and it draws. Everything else is the primitives'.

## The edit buffer

A buffer holds UTF-8 text, always: an edit that would make it otherwise is
refused with `TB_EDIT_INVALID_UTF8` and changes nothing. A position is a byte
offset at a code point's start. Moves, deletions and kills go by a unit:

| Unit | What it is |
| --- | --- |
| `TB_EDIT_CHARACTER` | A grapheme, what a user sees as one: a letter and its marks, a wide character, an emoji sequence, a flag (`cells.h`) |
| `TB_EDIT_CODE_POINT` | One Unicode scalar |
| `TB_EDIT_WORD` | A run of letters, marks, numbers and connector punctuation, as Unicode's `\w`; back to a word's start, forward to its end, as Emacs moves |
| `TB_EDIT_SPACED_WORD` | A run of anything but spaces, tabs and line feeds, as a shell's Ctrl+W takes it |
| `TB_EDIT_LINE` | The cursor's line, to its start or its end |
| `TB_EDIT_BUFFER` | The whole text |

`tb_edit_buffer_move_line()` moves up or down a line, keeping the column the
cursor was on (in cells) across lines too short for it, as editors do, and
`tb_edit_buffer_column()` says which column that is.

**The kill ring.** A kill deletes and keeps what it deleted, the newest
first, up to `kill_ring_size` (16). Kills in a row join: forward ones at the
end of the last, backward ones at its start, so `M-d M-d` then `C-y` puts back
both words. `tb_edit_buffer_yank_pop()`, right after a yank, replaces what was
yanked with the next older kill, round the ring.

**Undo and redo.** Every edit is recorded and undone a step at a time, each
step putting back the text and the cursor exactly. Characters typed in a run
are one step, which a space or a line feed ends; deletions in a run are one;
a move, or an edit of another kind, begins a new one.
`tb_edit_buffer_begin_group()` and `tb_edit_buffer_end_group()` make what is
between them one step. At most `undo_limit` (100) steps are kept, the oldest
let go first. A new edit forgets what could be redone.

**The change.** A front end draws, then asks `tb_edit_buffer_take_change()`
before it draws again: one range of the old text and one of the new between
which the bytes may differ, and whether the cursor moved. Everything before
and after the ranges is unchanged, so a front end redraws from the range's
first line. `tb_edit_buffer_take_change()` also says whether the text was
edited at all: an edit can put back what it took.

**Highlighting.** A highlighter is a function that says which style each
range of the text has; `tb_edit_buffer_styles()` asks it for the ranges in a
part of the text, cuts each to the part, and drops any that is then empty,
out of order or off a code point's boundary, so that what a front end gets is
always sound. What a style
looks like is the front end's: the line editor draws style `n` as its options'
`styles[n]`.

## The line history

A history copies each line added, the oldest first, with a time the caller
gives, up to its capacity (1000), the oldest going first in constant time. An
empty line, and one the same as the newest, are not added unless the options
say to keep them. An entry may hold line feeds: a REPL's often does.

`tb_line_history_find()` finds the nearest entry older or newer than an index
that holds a text, or begins with it. A `tb_line_search` is Ctrl+R's
incremental search: the query grows a character at a time
(`tb_line_search_type()`), the match follows it, Ctrl+R again finds the next
(`tb_line_search_again()`), and each step is taken back exactly
(`tb_line_search_erase()`); a query that matches nothing leaves the last match
where it was and says it failed.

**Persistence.** `tb_line_history_encode()` writes the entries as text, a line
each, the oldest first, with `\\`, `\n` and `\r` escaped so that an entry of
several lines is one line; `tb_line_history_decode()` reads it back, counting
lines it refuses (not UTF-8, or a bad escape) and adding the rest. The two
file functions do the same over a file, which is written whole or not at
all. Times are not written.

## Keystrokes and keymaps

A `tb_keystroke` is a key with its modifiers, whatever sent it: a character
(`TB_KEYSTROKE_CHAR(scalar, modifiers)`) or a named key
(`TB_KEYSTROKE_KEY(TB_KEYSTROKE_UP, modifiers)`). Written as text, it is its
modifiers, each followed by `-` (`C-` Control, `M-` Alt, `S-` Shift, `s-`
Super), then a character or a key's name; a sequence is keystrokes apart by
spaces: `C-x C-s`, `M-Backspace`, `C-Left`. A character is as it was typed,
so Shift is never written with one, and a character with Control is in lower
case, as terminals send it.

A keymap binds sequences of up to four keystrokes to actions, each a name, a
description and a function. Keys are fed one at a time with a
`tb_keymap_state`: a key that ends a binding gives its action
(`TB_KEYMAP_BOUND`), one that begins a binding waits (`TB_KEYMAP_PENDING`),
and one that does neither is given back (`TB_KEYMAP_UNBOUND`), with the keys
of the sequence it broke. A sequence that is both a binding and the start of
another could not be resolved when its key came, so binding one is refused
with `TB_KEYMAP_CONFLICT`, which names the binding in the way.

Actions are defined, replaced and undefined, and keys bound and unbound, while
a program runs; a sequence part way through goes on against the keymap as it
is when its next key comes. `tb_keymap_write_help()` lists every binding with
its action's name and description, for a help screen.

### Keystrokes from a terminal and from a window

A terminal sends each key once, and `tb_keystroke_from_terminal()`
(`badger/line_editor.h`) makes it a keystroke. A window reports a press
twice: a key event that names the key where it is on the keyboard, with the
modifiers held, and the text the system makes of it by the layout. A
`tb_window_keys` (`badger/window_keys.h`) takes both as they come and gives
each press once, so that a GUI's REPL is driven by the same keymaps and edit
actions as a terminal's:

| A press | Its keystroke |
| --- | --- |
| A key with a name of its own: Enter, Tab, Backspace, Escape, the arrows, Home, End, Page Up and Down, Insert, Delete, F1 to F12 | That key with every modifier held: `S-Enter`, `C-Left`, `M-Backspace` |
| A letter, a digit, Space or the grave key with Control, Alt or Super | That character with those modifiers: `C-a`, `M-f`, `s-v`; the text the system types for it, such as "ƒ" for Option+F on a Mac, is not typed too |
| Anything else | Its text, a character keystroke each |

- **Alt, Option on a Mac, is Meta** by default, as Emacs and a terminal set
  so have it. With `alt_types` it types what the system makes of it, as a
  Mac's text fields do, and is a modifier only of a named key.
- **Control with Alt is AltGr**, which types "@" on a German keyboard: the
  text, and no keystroke.
- **A punctuation key with Alt as Meta** is its text with Alt, where the
  system types it: `M-<` on X11 and Wayland.
- **What a window cannot send.** `tb_key` names no punctuation key, so
  Control with one (`C-_`, `C-/`) comes from no window: a keymap for a
  window binds such an action to another key too, as `C-x C-u` is undo.

## Completion

A completion finds the word before the cursor (by default the text since the
last space; `tb_completion_word_identifier()` for a language's names; or a
function of the program's), asks every source registered for candidates, and
keeps those that match:

| Matching | A candidate matches when |
| --- | --- |
| `TB_COMPLETION_PREFIX` | it begins with the word |
| `TB_COMPLETION_PREFIX_IGNORING_CASE` | it begins with the word, ignoring case by Unicode's simple folding |
| `TB_COMPLETION_SUBSEQUENCE` | it holds the word's characters in order, others between: "pst" matches "puts_string" |

They are ranked the closest first: the word itself, then those that begin
with it, then those that do ignoring case, then subsequences, those with the
word's characters together or at a word's start ahead. Within a rank they are
in byte order, or in the order the sources gave them when `keep_order` is
set. A candidate has the text that replaces the word, and may have a display
text, a description and a tag saying what it is.

A front end selects (`tb_completion_select_next()` and its peers) and accepts:
`tb_completion_accept()` replaces the word in an edit buffer as one step of
undo; `tb_completion_cancel()` leaves the buffer alone. Typing on narrows the
candidates with `tb_completion_update()` without asking the sources again.
`tb_completion_layout_of()` lays the candidates out in columns, down then
across, for a width, and in pages of a number of rows.

## The edit context and its actions

`edit_actions.h` is the productivity layer: an edit context holds a buffer and
optionally a history and a completion, and the standard actions act on it.
`tb_edit_actions_bind_emacs()` defines them in a keymap and binds Emacs's
keys, which `edit_actions.h` lists; `tb_edit_actions_define()` defines them
with no keys, for a program that binds its own.

`tb_edit_context_key()` runs the action a key is bound to, types an unbound
character (over the text, in overwrite mode), and rings for any other key. An
action never draws or writes: it returns a signal for the front end.

| Signal | What the front end does |
| --- | --- |
| `TB_EDIT_SIGNAL_NONE` | Draw |
| `TB_EDIT_SIGNAL_PENDING` | Wait for the rest of a sequence |
| `TB_EDIT_SIGNAL_ACCEPT` | Take the entry: the buffer's text |
| `TB_EDIT_SIGNAL_INTERRUPT` | Abandon the entry |
| `TB_EDIT_SIGNAL_END` | End the input |
| `TB_EDIT_SIGNAL_BELL` | Ring, or flash |
| `TB_EDIT_SIGNAL_CLEAR_SCREEN` | Clear what is shown, and draw |
| `TB_EDIT_SIGNAL_LIST_COMPLETIONS` | Show the completion's candidates |

**Recalling** copies an entry into the buffer as a step of undo, and gives
back the text typed before, its cursor too, past the newest. **Searching**
leaves the buffer alone until a key takes the match: `tb_edit_context_shown()`
is what to draw meanwhile, and Escape or Ctrl+G gives back the text as it was.
**With `multiline`**, Enter asks the options' `is_complete` whether the entry
is whole and begins a new line when it is not; Up and Down move between lines
before they recall; a paste keeps its line breaks. `tb_edit_context_paste()`
inserts a paste as one step, with other control characters made spaces.

An action of the program's own is defined in the same keymap: its function is
given the context, so it reaches the buffer with `tb_edit_context_buffer()`
and raises a signal with `tb_edit_context_signal()`.

## Performance

`tb_bench edit` measures, on the release build:

| Case | Apple M1 Max |
| --- | --- |
| A keystroke resolved and done, in a line of 64 B | 0.34 µs |
| The same in a buffer of 64 KiB, of 1 MiB | 0.79 µs, 11.5 µs |
| A key from a terminal's bytes to the line drawn again | 1.7 µs |
| A history of 10,000 or 100,000 searched for a text only the oldest holds | 36 ns an entry; `strstr` over the same lines, 18 ns |
| Ctrl+R and an 11-character query typed, over 100,000 entries | 4.9 ns an entry a character |
| Completion of 1,000, 10,000 and 100,000 candidates by prefix | 116, 172 and 201 ns a candidate, every candidate given by a source and copied |
| The same, 10,000 by subsequence | 514 ns a candidate |
| A key resolved in Emacs's keymap | 65 ns |

An edit costs time linear in the text after it, since the buffer is one array
and its lines' starts are kept for every line: 11.5 µs at 1 MiB, far under a
frame. A gap buffer, or a rope, would make that constant; it waits until a
text that large is edited a key at a time.

## Threading

Every object here is externally synchronized: one thread at a time calls the
functions that name it, or the objects an edit context joins. Different
objects are independent. The keystroke functions, the word functions and
`vt.h` keep no state, and are thread-safe.

## Tests

Every primitive is tested with no terminal (`tests/edit`):

- the buffer on empty, single-line, multi-line, ASCII and multi-byte text,
  undo and redo putting back the cursor, and 5,000 random edits under the
  counting allocator, each change replayed on a copy drawn before it;
- the history's navigation, its searches with and without a match, its
  encoding round trip, and 100,000 entries;
- the keymap's sequences, conflicts and prefixes, rebinding while it runs, and
  its help;
- a window's keys and text made keystrokes once each, with Alt as Meta or as
  typing, AltGr, and punctuation with Alt;
- completion's words, matching, ranking, accepting and cancelling, a custom
  source, and 100,000 candidates;
- the edit context driven entirely by keys through Emacs's keymap, and a help
  listing generated from the primitives.

The same primitives drive a GUI: the Ruby REPL in a window
([repl](repl.md#in-a-window)) feeds its edit context the keystrokes
`badger/window_keys.h` makes of a window's keys, and draws the buffer, its
highlighter's styles and the completion's layout itself.

The line editor is tested byte for byte on virtual terminals
(`tests/terminal/line_editor_test.c`), `vt.h` byte for byte
(`tests/terminal/vt_test.c`), and `examples/mini_repl` by keys with no terminal.

## Not yet

- Vi's keys: #781.
- A line longer than the terminal edited on several rows: #518.
