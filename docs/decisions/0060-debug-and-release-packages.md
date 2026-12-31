# 0060: Debug and release packages

**Date:** 2026-12-30

**Decision:**
- **A project is distributed as either build.** `badger package` makes the release one, and
  `badger package --debug` the debug one.
- **A release package has no debug symbols**, and its program is stripped. `badger package`
  looks in the program, and refuses one that has them.
- **A debug package has its symbols**, the engine's and the project's, as its system keeps them:
  a `.pdb` beside the program on Windows, a `.dSYM` on macOS, and in the program on Linux.
- **A debug package says so in its name**, `-debug`, after the system it is for.

**Why:** The author ships debug builds to find what goes wrong where there is no compiler, which
takes symbols; and what players download is to be small, and to tell nothing of its source.

**Rules out:** A release package with symbols beside it, and one whose name does not tell it from a
debug one.
