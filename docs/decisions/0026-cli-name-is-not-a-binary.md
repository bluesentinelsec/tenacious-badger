# 0026: A program's command-line name is not a binary name

**Date:** 2026-12-04

**Decision:**
- **`Badger::Cli.program` takes the name it is given.** That string is what
  help and errors print. Capitals stay. The method does not judge the
  spelling, the length, or whether the name could be a file.
- **A binary stays a binary.** `badger new` still derives the program's file
  name from the display name: letters keep their case, other characters fold
  to hyphens, and the result follows the rules in `badger/naming.h`. The
  scaffold passes that result to `Badger::Cli.program`. The check lives
  there, when the project is created.
- **An argument's name is neither of those.** `:output_file` becomes
  `--output-file`. It is a lowercase word of letters, digits and `_`.

**Why:** The author wants binary names normalized, and a command line that
runs. The first `Badger::Cli` rejected `My-Tool` because it treated the
program's name as a lowercase identifier. A project created with the
default name then raised before it could read its arguments.

**Rules out:**
- Checking a program name with the binary rules, or with any character class
  of our own, inside `Badger::Cli`.
- Folding a binary's capitals away. The naming module keeps the case it is
  given.

**Replaces:** nothing. It applies 0025's rule that a binding holds no rule
of its own to the program name.
