# 0013: `badger doc` takes go doc's surface

**Date:** 2026-12-01

**Decision:**
- **`badger doc` is shaped as `go doc` is**, past decision 0010's rule that
  every argument is a named flag:
  - the symbol is a positional argument, `badger doc Greeting.greet`, as
    `go doc`'s and `ri`'s are;
  - go doc's own flags keep go doc's spelling, `-u`, `-all` and `-src`,
    each with a long form beside it (`--unexported`, `--all`, `--src`);
  - `--json` writes the whole index for a program, as `go test -json` does.
- **Methods are named as `ri` names them:** `Class#method` for an instance
  method, `.` for a class method first and then any member.
- **Text is wrapped at 80 columns**, as go doc's is, whatever the terminal.

**Why:** In the author's words, emulate go doc where in doubt. A symbol is
what `badger doc` is for, and people who know `go doc` or `ri` type it bare;
a flag around it would only be in the way.

**Rules out:**
- `badger doc --symbol NAME`.
- Short or single-dash forms on other commands, which decision 0010 still
  governs: this is go doc's surface, kept for `badger doc` alone.

**Replaces:** decision 0010 in part, for `badger doc` only: its rule that
there are no positional arguments and no short forms but `-C`.
