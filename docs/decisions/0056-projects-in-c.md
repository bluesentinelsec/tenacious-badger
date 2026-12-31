# 0056: A project is created, built, run, tested and packaged by `badger`, and is in C unless it says otherwise

**Date:** 2026-12-29

**Decision:**
- **Creating, building, running, testing and packaging a project are the
  library's work.** The `badger` command is their first front end, and an export
  screen of the studio a later one.
- **`badger new` makes a project in a language.** C is the default. C++ and Ruby
  are named the same way; until each is supported, asking for one is a "not
  implemented" failure. The command-line tools in Ruby that `badger` makes and
  ships already keep working.
- **`badger build` builds a project**, usually to work on it, and says the path of
  the program.
- **`badger run` builds, then runs**, so that it never runs a program older than
  its source.
- **`badger test`** builds and runs a project's unit tests.
- **`badger package`** makes what is given to players and users: the program, its
  metadata, icon, signature and licenses, in its platform's archive. It is a
  command of its own, no other name of `build`.
- **They wrap CMake.** CMake and a C compiler are what a developer has to have. The
  project's `CMakeLists.txt` is short, is the project's own, and is what `badger
  build` runs, so that an IDE and plain CMake build the same program.
- **The layout is the same for every project in C:**

  ```
  my-game/
    project.json     its name, version, icon and features
    CMakeLists.txt   a few lines
    src/             its C files and headers, in any folders
      main.c         the entry point, kept thin
      player/        player.c, player.h, player_test.c
    data/            what it reads: art, sound, levels
    out/  .badger/   what badger makes; ignored by version control
  ```

- **Sources are found, not listed.** A file added under `src/` is built. A
  `*_test.c` is a test, lies beside what it tests, and never ships.
- **A project is a git repository by default**, with an ignore file and an
  attributes file. Creating it on GitHub, private unless said to be public, and a
  GitHub Actions workflow for Windows, macOS and Linux are each asked for and
  never done unasked.
- **An installed `badger` is enough**: a project in C links the runtime that comes
  with it, already compiled, and needs none of the runtime's source.
- **The foundry demo is the proof.** It becomes such a project, and `badger package`
  makes its release.
- **All of badger compiles cleanly with a C++ compiler too**, its sources as well as
  its headers, once projects in C are proven. Badger stays written in C17.

**Why:** badger is a suite for rapid application development as well as a game
engine, and shipping a program should feel like part of it. The Ruby layer is
younger than the C one, so C comes first and the others follow what it proves.
Developers in C expect `src/`.

**Rules out:**
- Packaging that only this repository's own scripts can do.
- A list of source files kept by hand.
- A build of `badger`'s own beside the one an IDE sees.
- Creating anything on a remote host that the developer did not ask for.

**Replaced in part:** that an installed `badger` is enough, by
[0059](0059-projects-fetch-the-engine.md).

**Replaces:** in [0022](0022-badger-build.md), `package` and `dist` as other names of
`build`; the rest of it stands for tools in Ruby.
[0011](0011-tool-project-layout.md) stays the layout of projects in Ruby.
