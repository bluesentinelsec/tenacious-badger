# 0062: Any name makes a project, by one rule

**Date:** 2026-12-31

**Decision:**
- **A project may be named anything** that is one line of text. What the user typed is what people
  see.
- **One rule makes the program's name of it**, `binary`, and everything a machine reads is named by
  that: files, directories, the repository, packages and what CI keeps. It has ASCII letters,
  digits and single hyphens alone.
- **A name that cannot be a program's gets the project's type before it**: `App-2048`,
  `Tool-con`. One without a Latin letter or a digit is told by a hash of its bytes,
  `App-805f5ce7`.
- **The rule is a contract**, written in [badger new](../badger-new.md#6-how-names-are-made-sane)
  and held by tests. Changing it would rename people's programs.

**Why:** The author wants one command to make a project whose CI works, and people name their
projects as they wish. A name that is refused, or that breaks a workflow later, is badger's fault
and not theirs.

**Rules out:**
- Refusing a name for the file it would make.
- Using the display name in a path, a workflow or generated code.

**Replaces:** the refusals, with a suggestion of another name, in the review of `badger new`.
