# 0044: Badger reads source assets from disk, and ships them embedded or in a pack

**Date:** 2026-12-26

**Decision:**
- **While a program is developed, badger reads its files from disk**, in the
  formats their tools wrote: PNG, JPEG, glTF, Radiance HDR, WAV. Nothing has
  to be cooked first.
- **When a program ships, its files go inside it**: embedded in one
  self-contained executable, or in a pack file beside it (`.bpk`), as Doom and
  Quake had theirs. The code that loads them does not change.
- **Every loader reads through the VFS or from memory**, so that a directory,
  a pack and an embedded pack are the same to it. A loader has a test of each.
- **A loader makes plain CPU data**, which knows nothing of the GPU. Cooked
  formats may come later, as a faster form of the same data. They are an
  optimization of what ships, and never a prerequisite.
- **Each media type is onboarded by itself**, on every desktop platform.

In the author's words: "I have a general expectation that during development,
badger can read files on disk. I have a general expectation that when we ship a
game/program built with badger, we can embed the resources in the binary for a
self-contained, single executable, or in a pack file kind of like Doom, Quake,
etc."

**Why:** A tool or a game is made quickly when a saved file is a file the
program reads. A cooking step before the first picture is what this suite
exists to spare its users.

**Rules out:**
- A runtime that loads only cooked data, as `AGENTS.md` said before.
- A loader that opens paths of the file system and nothing else.

**The one exception:** a vendor's shared library cannot be loaded from inside
an executable, and lies beside it ([0045](0045-ray-tracing-and-dlss.md)).
