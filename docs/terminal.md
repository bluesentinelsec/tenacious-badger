# Terminals

`terminal.h` is the platform interface for the terminal a command-line
program runs in: the console on Windows, and any terminal emulator on Linux
and macOS. It reads what the user types as decoded events, and writes UTF-8
with VT sequences. The `badger` command line and the tools users write are
built on it. Every desktop platform implements it; any other platform's build
reports it as not implemented.

| Platform | Driver | How it is reached |
| --- | --- | --- |
| Windows | The Console API: `GetConsoleMode` and `SetConsoleMode`, `ReadConsoleInputW`, `WriteConsoleW` with VT processing on | `kernel32`, which every program links |
| Linux and Steam Deck | termios, `TIOCGWINSZ`, `SIGWINCH`, and `select()` | the C library |
| macOS | The same as Linux | the C library |

No terminfo database and no curses library is read. Every terminal the
engine supports, Windows Terminal and the Windows console host included,
takes the standard VT sequences, so the engine writes those.

```c
tb_terminal *terminal = NULL;
tb_terminal_error error = TB_TERMINAL_ERROR_INIT;
const tb_terminal_options options = {.bracketed_paste = true};

if (!tb_process_input_is_terminal())
{
    /* Piped input: read plain lines instead. */
}
if (tb_terminal_open(&options, &terminal, &error) != TB_TERMINAL_OK ||
    tb_terminal_enter_raw(terminal, &error) != TB_TERMINAL_OK)
{
    tb_fmt_print_error("no terminal: %s\n", error.message);
}
tb_terminal_event event = {0};
while (tb_terminal_read(terminal, TB_TERMINAL_WAIT_FOREVER, &event, &error) == TB_TERMINAL_OK)
{
    if (event.type == TB_TERMINAL_EVENT_KEY && event.key == TB_TERMINAL_KEY_CHARACTER &&
        event.modifiers == 0)
    {
        (void)tb_terminal_write(terminal, event.text, tb_str_length(event.text), NULL);
    }
}
tb_terminal_close(terminal);
```

## Opening

`tb_terminal_open()` opens the terminal of the process's standard input and
standard output, when both are terminals. Otherwise it returns
`TB_TERMINAL_UNAVAILABLE`: a capability that is missing, as it is when a
program's input comes from a pipe or a file. A program asks
`tb_process_input_is_terminal()` (`process.h`) first, and reads plain lines when the
answer is no. A process has one terminal of the system open at a time.

On Windows, opening turns on the console's VT processing, which closing turns
off again if it was off.

## Raw mode

A terminal opens cooked, as the system left it: the system edits a line,
echoes it, and turns Ctrl+C into a signal. `tb_terminal_enter_raw()` turns all
of that off. Every key comes to the program at once, nothing is echoed, and
Ctrl+C is a key like any other. Output is not translated either, so a line
ends in `"\r\n"`.

| Platform | Raw input | Raw output |
| --- | --- | --- |
| Windows | Line input, echo and processed input off; window and VT input on, and mouse input, without the console's own selection, when the mouse is asked for | `DISABLE_NEWLINE_AUTO_RETURN` |
| Linux and macOS | `ICANON`, `ECHO`, `ISIG`, `IEXTEN`, `ICRNL` and `IXON` off; one byte is enough for a read | `OPOST` off |

Raw mode also turns on the reports the options ask for, and leaving it turns
them off:

| Option | Sequence | Events |
| --- | --- | --- |
| `mouse` | `CSI ?1000h`, `?1002h`, `?1006h`: buttons, motion while one is held, in SGR's form | `TB_TERMINAL_EVENT_MOUSE` |
| `bracketed_paste` | `CSI ?2004h` | `TB_TERMINAL_EVENT_PASTE` |
| `focus` | `CSI ?1004h` | `TB_TERMINAL_EVENT_FOCUS` |

### Putting the mode back

The mode a terminal had is kept, and put back by `tb_terminal_leave_raw()` and
`tb_terminal_close()`. A program that ends without them must not leave the
user's shell raw, so the mode is also put back, and the reports turned off:

| How the process ends | Linux and macOS | Windows |
| --- | --- | --- |
| `exit`, or a return from `main` | An `atexit` handler | An `atexit` handler |
| `abort()` | A `SIGABRT` handler, which raises the signal again | A `SIGABRT` handler, which raises the signal again |
| `SIGTERM`, `SIGHUP`, `SIGINT`, `SIGQUIT` | A handler, which raises the signal again | Not signals on Windows |
| The console closed, logoff, shutdown | `SIGHUP` | A console control handler |
| A crash | A handler of `SIGSEGV`, `SIGBUS`, `SIGFPE` and `SIGILL`, which returns so that the fault happens again, now to the handler that was there before | Not put back: the crash handler owns the process |

Each handler is installed when raw mode is entered, and the one it replaced
comes back when raw mode is left, unless another has been installed since.

## Events

`tb_terminal_read()` waits up to a time for the next event: 0 takes only what
has come, and `TB_TERMINAL_WAIT_FOREVER` waits until something does.

| Event | What it holds |
| --- | --- |
| `TB_TERMINAL_EVENT_KEY` | `key`: a character, with its `scalar` and its UTF-8 `text`, or a named key (Enter, Tab, Backspace, Escape, the arrows, Home, End, Page Up and Down, Insert, Delete, F1 to F12); `modifiers`: Shift, Alt and Control |
| `TB_TERMINAL_EVENT_PASTE` | `paste`: the pasted text, each line ending in `"\n"`, valid until the next read |
| `TB_TERMINAL_EVENT_MOUSE` | `button`, `action` (press, release, move), the cell's `column` and `row` from 0, and `modifiers` |
| `TB_TERMINAL_EVENT_RESIZE` | The new `size`, in cells |
| `TB_TERMINAL_EVENT_FOCUS` | Whether the terminal is `focused` now |

Control with a letter is that letter, lowercase, with
`TB_TERMINAL_MODIFIER_CONTROL`: Ctrl+C is `'c'`. A terminal reports Shift only
with keys that have no character of their own: Shift+A is `'A'`.

### The decoder

What a terminal sends is decoded by one decoder, the same on every platform
(`src/terminal/terminal_decode.c`). It knows:

- UTF-8, with U+FFFD for each byte that is not part of a character;
- the C0 control keys: Enter as a carriage return or a line feed, Tab,
  Backspace as DEL or Ctrl+H, and Control with a letter or a symbol;
- Escape before a key, which is Alt with that key;
- the cursor, editing and function keys of xterm, in their CSI and SS3 forms,
  with xterm's modifiers, and the Linux console's F1 to F5;
- the `CSI u` keys of kitty and fixterms;
- SGR mouse reports, focus reports, and bracketed paste.

A sequence of no key is dropped whole. Escape alone and the start of a
sequence share a byte: an Escape followed by nothing for
`TB_TERMINAL_ESCAPE_DELAY_NANOSECONDS`, 50 milliseconds, is the Escape key,
and a sequence cut short is the Escape key and characters.

On Windows the console gives keys as input records. The characters of keys go
to the decoder as UTF-8, a character beyond U+FFFF joined from its two
records. Where the console has VT input, which every Windows 10 and later
console has, it gives cursor and function keys, and Alt, as VT sequences too.
A console without it gives them as virtual-key codes, which become events
directly, and Alt as a key state, which becomes an Escape first. Resize, focus
and mouse records become events directly.

On Linux and macOS a resize comes as `SIGWINCH`, whose handler writes a byte
to a pipe that the read waits on with the terminal. The size is read again
then, and an event comes when it changed.

## Output

`tb_terminal_write()` writes its bytes at once, with nothing buffered: a
program that writes much, as a line editor redrawing its line does, builds its
output first and writes it once. On Windows the UTF-8 is converted to UTF-16
and written with `WriteConsoleW`, so the console shows it whatever its code
page; a character split across two writes is held until its end comes.

## Virtual terminals

`tb_terminal_open_virtual()` makes a terminal with no system behind it. Its
input is what `tb_terminal_feed()` gives it, its output is kept for
`tb_terminal_output()`, and its size is set with `tb_terminal_resize_virtual()`,
which queues a resize event. It decodes as a real terminal does, and it never
waits: a read takes what was fed, a sequence cut short is keys at once, and
with nothing left the read times out. `tb_terminal_end_input()` ends its
input, after which a read returns `TB_TERMINAL_CLOSED`.

A program's terminal code is tested on a virtual terminal byte for byte, and
recorded input is played back through one.

## The line editor

`line_editor.h` reads a line as readline does: a prompt, a line edited with
Emacs's keys, a history to recall and search, and completion. It is
platform-agnostic, over a terminal of `terminal.h`, real or virtual.

```c
tb_line_editor *editor = NULL;
tb_line_editor_create(&(tb_line_editor_options){.complete = complete_command}, &editor);
const char *line = NULL;
size_t length = 0;
while (tb_line_editor_read(editor, terminal, "> ", &line, &length, NULL) != TB_LINE_END)
{
    tb_line_editor_add_history(editor, line);
}
```

A read puts the terminal in raw mode, and gives it back as it was. It draws
the prompt and the line on the row the cursor is on, and draws them again,
whole and in one write, after every key: a carriage return, the prompt, the
part of the line that fits, an erase to the end of the row, and a move to the
cursor's column. A line wider than the row scrolls sideways to keep the cursor
in sight, with the last column left empty so that a full row never wraps. A
prompt may hold SGR colors, which take no cells.

| Keys | What they do |
| --- | --- |
| Left, Ctrl+B; Right, Ctrl+F | Move a character |
| Alt+B, Ctrl+Left; Alt+F, Ctrl+Right | Move a word |
| Home, Ctrl+A; End, Ctrl+E | Move to the start or the end |
| Backspace, Ctrl+H; Delete | Delete the character before or under the cursor |
| Ctrl+D | Delete the character under the cursor; on an empty line, end the input |
| Ctrl+K; Ctrl+U | Cut to the end; cut to the start |
| Ctrl+W; Alt+Backspace; Alt+D | Cut the word before back to a space; back to a word's start; cut the word after |
| Ctrl+Y | Paste what was cut last; cuts in a row are cut together |
| Ctrl+T | Swap the characters before and under the cursor |
| Up, Ctrl+P; Down, Ctrl+N | Recall the history |
| Ctrl+R | Search the history as you type |
| Tab | Complete; a second Tab lists what is possible |
| Ctrl+L | Clear the screen |
| Ctrl+C | Abandon the line: `TB_LINE_INTERRUPTED` |
| Enter | Take the line |

A character, to the cursor, is a grapheme: a character with its combining
marks, an emoji sequence, or a flag, which take the cells `cells.h` says, so
a wide character is moved over and deleted as one and drawn two cells wide.

**History.** The history is in memory, the oldest first, up to the options'
capacity (1000 lines). A line is added by the caller, with
`tb_line_editor_add_history()`, unless it is empty or the same as the last.
`tb_line_editor_save_history()` writes it to a file, a line each, replacing the
file whole; `tb_line_editor_load_history()` adds a file's lines. Ctrl+R shows
`(reverse-i-search)` and the query, and the newest line that holds it; Ctrl+R
again finds an older one, Backspace shortens the query, Enter takes the line,
Escape or Ctrl+G gives back the line from before, and any other key takes the
line and does what it does.

**Completion.** Tab calls the options' completion function with the line and
the cursor. It adds candidates with `tb_line_completions_add()`; each replaces
the text from the start of the word before the cursor, or from where
`tb_line_completions_replace_from()` says. One candidate is typed; several are
typed as far as they agree; when they agree no further, Tab rings the bell,
and a second Tab lists them in columns under the line. A command line built
with `cli.h` bridges its commands and options to this function.

**Without a terminal.** A program whose input is a pipe or a file, as
`tb_terminal_stream_is_terminal()` says, reads lines with
`tb_line_editor_read_plain()`: the bytes up to each line feed, without a
carriage return before it, with no prompt and no editing. It reads standard
input, or a reader the caller gives.

## Cells

`cells.h` says how many cells a character takes, as terminals give it: two
for East Asian wide and fullwidth characters and emoji, none for combining
marks, joiners, variation selectors and format characters, one for the rest.
The ranges are compiled in. A grapheme takes the cells of its first character,
and a flag two.

## The screen

`screen.h` is the layer full-screen programs draw with, as curses is. A screen
keeps two grids of cells the terminal's size: what the terminal shows, and
what the program has drawn since. A program draws into windows, rectangles of
the screen, and flushes; the flush writes only the cells that differ, in one
write.

```c
tb_screen *screen = NULL;
(void)tb_screen_open(terminal, NULL, &screen, &error);
const tb_screen_window whole = tb_screen_window_of(screen);
const tb_screen_window status = tb_screen_window_sub(&whole, 0, whole.rows - 1, whole.columns, 1);
const tb_screen_style reverse = {.attributes = TB_SCREEN_REVERSE};
tb_screen_fill(&status, &reverse);
(void)tb_screen_put_text(&status, 1, 0, &reverse, "ready", 5);
(void)tb_screen_flush(screen, &error);
```

**The terminal's screen.** Opening a screen switches the terminal to its
alternate screen (`CSI ?1049h`) and hides the cursor; closing it resets the
style, shows the cursor, and gives the main screen back. A screen opened with
`main_screen` draws on the main screen instead. The first flush, and the first
after `tb_screen_resize()` or `tb_screen_invalidate()`, clears the terminal
and draws every cell.

**Cells and text.** A cell holds a grapheme, up to 15 bytes of UTF-8, and a
style. A wide grapheme takes two cells, and drawing over either half leaves a
space in the other. One that would cross a window's right edge is a space.
Control characters and graphemes of no cells are not drawn, and bytes that are
not UTF-8 are U+FFFD.

**Windows** are values: a screen and a rectangle. `tb_screen_window_sub()` cuts
a window to fit inside its parent, and drawing never leaves a window or the
screen.

**Styles.** A style is a foreground and a background color and attributes:
bold, dim, italic, underline, reverse and strikethrough. A color is the
terminal's default, one of 256 indexed colors, or 24-bit RGB. The flush writes
each style as one SGR sequence from the default, only when the style changes,
and the default again at its end. A terminal that shows fewer colors gets the
nearest it shows:

| Colors | RGB | Indexed 16 to 255 | Indexed 0 to 15 |
| --- | --- | --- | --- |
| `TRUECOLOR` | `38;2;r;g;b` | `38;5;n` | `30` to `37`, `90` to `97` |
| `256` | The nearest of the cube and the grays, `38;5;n` | `38;5;n` | The same |
| `16` | The nearest of xterm's 16 | The nearest of xterm's 16 | The same |
| `NONE` | Nothing | Nothing | Nothing |

`TB_SCREEN_COLORS_AUTOMATIC` reads the environment: none where `NO_COLOR` is
set; truecolor where `COLORTERM` is `truecolor` or `24bit`, under Windows
Terminal (`WT_SESSION`), or where `TERM` is not set, as in a Windows console;
256 where `TERM` names 256 colors; 16 otherwise.

**Cursor motion.** The flush visits changed cells row by row and moves the
cursor the shortest way it knows: not at all to the next cell, a carriage
return to the start of the row, `CSI n C` forward, `CSI n D` back, a carriage
return and line feed to the start of the next row, and `CSI row;col H`
otherwise. After writing into the last column the cursor's place is not
trusted, since terminals differ there, and the next move is absolute. The
cursor is shown at the cell `tb_screen_show_cursor()` names, or hidden.

**Resizes.** On `TB_TERMINAL_EVENT_RESIZE` a program calls `tb_screen_resize()`
with the new size, which blanks the screen, and draws it again.

## Threading

A terminal, a line editor and a screen are each externally synchronized:
one thread at a time calls the functions that name it. The functions of
`cells.h` are thread-safe.

## Tests

The decoder is tested on a virtual terminal, a sequence at a time, and fed a
byte at a time (`tests/terminal`). Each driver is tested on a terminal its
test makes, never on the one a person is using:

- on Linux and macOS, a pseudo-terminal from `posix_openpt()`, `grantpt()` and
  `unlockpt()`, whose master the test reads and writes as a terminal emulator
  would (`tests/platform/posix/terminal_pty_test.c`). A child process checks
  that exiting, and being ended by a signal, in raw mode puts the mode back;
- on Windows, a pseudoconsole from `CreatePseudoConsole()`, in which
  `tb_terminal_probe` opens its terminal as a command-line program does, while
  the test types into the pseudoconsole and resizes it
  (`tests/platform/win32/terminal_console_test.c`). The translation of input
  records is tested with records the test makes.

The line editor is tested on virtual terminals: recorded keys are fed as a
terminal sends them, and the line read and every byte the editor wrote are
compared with what is expected (`tests/terminal/line_editor_test.c`). The
screen is tested the same way: what each flush writes is compared byte for
byte, and recorded keys are decoded and drawn (`tests/terminal/screen_test.c`).

## Not yet

- A Ruby surface, `Badger::Terminal`: #513.
- Plain lines read through `process.h` rather than the C library: #514.
- Width and grapheme tables generated from the Unicode data: #515.
- The Windows console's mode put back after a crash: #516.
- Completion from a `cli.h` command tree: #517.
- Lines longer than the terminal edited on several rows: #518.
