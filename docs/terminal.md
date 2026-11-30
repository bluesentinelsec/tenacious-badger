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

if (!tb_terminal_stream_is_terminal(TB_TERMINAL_STANDARD_INPUT))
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
`tb_terminal_stream_is_terminal()` first, and reads plain lines when the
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

## Threading

A terminal is externally synchronized: one thread at a time calls the
functions that name it. `tb_terminal_stream_is_terminal()` is thread-safe.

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

## Not yet

- A Ruby surface, `Badger::Terminal`.
