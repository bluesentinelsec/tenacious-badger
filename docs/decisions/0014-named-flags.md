# 0014: Every argument is a named flag, and any flag may have a one-letter abbreviation

**Date:** 2026-12-01

**Decision:**
- **Every argument is a named flag.** A positional argument is allowed only
  where it is unmistakable.
- **Any flag may have a one-letter abbreviation**, such as `-v` for
  `--verbose`. Multi-letter flags behind a single dash (go doc's `-all`,
  `-src`) are not used.
- **`badger doc` follows it.** It takes go doc's behavior with badger's
  flags:
  - the symbol is `--symbol`, `-s` (`badger doc --symbol Greeting.greet`),
    and with no `--symbol` it shows the project;
  - `--unexported`, `-u`, `--all`, `-a`, `--src` and `--json`.

**Why:** In the author's words: "I do want badger to take named flags
only; I dislike positional arguments except in very obvious cases; I like
explicit behavior. Abbreviations are permitted for CLI args, like '-v' for
verbose".

**Rules out:**
- A positional argument where a reader could mistake what it is, such as
  `badger doc Greeting`.
- Multi-letter flags behind a single dash.

**Replaces:** the part of [decision 0010](0010-go-shaped-toolchain.md) that
allowed no short forms except the global `-C`.
