# 0019: Console messages are colored by default, with an opt-out

**Date:** 2026-12-01

**Decision:**
- **Console messages are colored by default** on Windows, macOS and Linux:
  red `error:`, yellow `warning:`, a dim `note:`, bold headings and picked-out
  names in help, green `PASS`, red `FAIL` and yellow `ERROR` in `badger test`,
  and green and red lines in `badger fmt --diff`.
- **One policy in the runtime decides**, in `badger/color.h`, for standard
  output and standard error each on its own. Every writer of console text
  asks it, from `badger`'s diagnostics to a log's levels.
- **`--color auto|always|never` wins.** It is badger's own flag, given before
  the command or, as Cargo takes it, after it, and it holds for the whole
  process. `auto` is the default.
- **`auto` colors a stream only when it is a real terminal.** In this order:
  1. `NO_COLOR` set and not empty turns color off ([no-color.org](https://no-color.org));
  2. `FORCE_COLOR` or `CLICOLOR_FORCE`, set, not empty and not `0`, turn
     it on, as CI logs that show color want;
  3. otherwise the stream must be a terminal, `TERM` must not be `dumb`, and
     the terminal must show escape sequences.
- **On Windows the console's virtual-terminal processing is turned on**
  behind the platform interface (`tb_process_enable_escapes()`). A console
  that refuses it gets plain text.
- **The opt-out is `--color never` or `NO_COLOR`.** There is no setting in a
  file for it yet: a shell's `NO_COLOR` already holds across sessions.

**Why:** In the author's words: "I want to see color'd text in console
messages. Color'd text should be enabled by default on windows, mac, and
linux, with the option to opt-out. Colors can be disabled if the badger
executable is not run from a real shell."

**Rules out:**
- Escape bytes in a pipe, a file or a log, unless `--color always` or
  `FORCE_COLOR` asks for them.
- A command, tool or module that decides on its own whether to color.
- Color that changes what the text says: uncolored output is the same bytes
  without the escapes, so tests and scripts that read it see no difference.
