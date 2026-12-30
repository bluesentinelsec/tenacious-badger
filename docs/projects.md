# A project in C

`badger new` makes a game or a command-line tool in C that builds, runs and
passes its first tests as it is (decision [0056](decisions/0056-projects-in-c.md)).
It needs CMake, a C compiler and an installed badger, and none of badger's
source.

```text
badger new                                          # a game, asking for what it needs
badger new --name "Star Road" --yes                 # the same, asking nothing
badger new --name "Word Count" --type tool --yes    # a command-line tool

badger run                                          # build it and run it
badger test                                         # build it and run its tests
badger build --release                              # build it as it ships
```

[`badger new`](badger-new.md) has every flag and rule.

## Its layout

```text
Star-Road/
  project.json       its name, version, icon and features
  CMakeLists.txt     how it is built: a few lines, which list no file
  README.md          how to build it, and where things are
  .gitignore         what is built, what machines leave, and signing keys
  .gitattributes     line endings, and which files are art and sound
  src/
    main.c           where the program starts
    game.c, game.h   the game: how it starts, moves and is drawn
    player/          a part of the game: player.c, player.h, player_test.c
  data/
    player.png       what the program reads
  out/, .badger/     what is built; never committed
```

A tool has no `game.c` and no `data/`: its `main.c` reads the command line, and
`src/greeting/` is its example. `--no-scaffold` leaves the example out of either.

- **Files are found.** Any `.c` under `src/`, in any directories, is built by the
  next build. A header is included by its path from `src/`:
  `#include "player/player.h"`.
- **A `_test.c` is a test.** It lies beside what it tests, holds cases of
  `TB_TEST()` ([testing your program](consuming.md#testing-your-program)), and is
  in no program that ships. Tests are built without `main.c`, so what is worth
  testing goes in files of its own.
- **`data/` ships inside the program**, which reads a file by the name it has in the
  project: `data/player.png`.
- **`project.json` is the one place** for the name and the version. The code has them
  from `badger_project.h`, which the build writes:

  | In `badger_project.h` | Is |
  | --- | --- |
  | `PROJECT_NAME`, `PROJECT_BINARY`, `PROJECT_VERSION`, `PROJECT_DESCRIPTION`, `PROJECT_ID` | The manifest's `name`, `binary`, `project_version`, `description` and `id`, as string literals |
  | `project_files` | The archive of `data/`, for `tb_app_desc.archive` or `tb_vfs_mount_archive()` |

## Its name, version and icon

They are `project.json`'s, and the program carries them with every build, an IDE's too:

| In the manifest | Where it shows |
| --- | --- |
| `name`, `project_version`, `publisher`, `copyright` | The program's properties, in Windows' Explorer. `badger_project.h` gives the name and the version to the code |
| `binary` | The name of the program's file |
| `icon` | The program's icon on Windows: a square picture, best a PNG of 1024 by 1024 pixels, such as `"/Game/icon.png"`, where `/Game` is the project's directory. Without one the program has badger's |
| `platforms.macos.minimum_os` | The oldest macOS it runs on, where that is later than the engine's own, macOS 13 |

A `--release` build is stripped of what only a debugger needs.

## Building, running and testing it

| Command | Does |
| --- | --- |
| `badger build` | Builds the program and its tests, and writes the program's path, alone, on standard output |
| `badger run [--args ARGUMENTS...]` | Builds, then runs the program, so that what runs is never older than its source. The program has badger's streams and current directory, and its exit code is badger's |
| `badger test [--run TEXT]` | Builds, then runs every `*_test.c`, each case in a process of its own, or only those whose names hold `TEXT` |

- **A build is one to debug** unless `--release` is given. Each is kept, in `out/debug`
  and `out/release`, so that only what changed is compiled again.
- **They run CMake on the project's own `CMakeLists.txt`**, with the compiler they find:
  Visual Studio's on Windows, with no developer prompt, and `$CC` or `cc` elsewhere. A
  missing compiler or CMake is an error that says what to install. `badger --verbose build`
  shows all that they write.
- **What changed is told by its time**, as CMake's generators tell it. The `make` that macOS
  has compares whole seconds, so a file saved in the second it was compiled in is built at
  its next change.
- **The engine is the one that came with the `badger` that is run**, compiled already:
  installed with it, or in the `Engine` directory of a downloaded release. One with no
  engine, such as a `badger` run from its build directory, uses the one that
  `CMAKE_PREFIX_PATH` leads to.

They are a C API first, `badger/project_build.h`: `tb_project_build()`, `tb_project_run()`
and `tb_project_test()`.

CMake alone does the same, and so does an IDE that opens a directory with a
`CMakeLists.txt`:

```text
cmake -S . -B out/build
cmake --build out/build
ctest --test-dir out/build -C Debug
```

Run all of it again once a file was added or removed: Visual Studio reads its projects
before CMake writes them anew. `badger build` sees to that itself.

The program is `out/build/bin/Debug/<binary>`, with every generator. CMake finds badger
where its `bin` directory is on `PATH`, or in `CMAKE_PREFIX_PATH`, which for a downloaded
release is given its `Engine` directory.

## `badger_project()`

The project's `CMakeLists.txt` finds badger and calls one function, which comes with the
SDK (`cmake/BadgerProject.cmake`). It makes three targets, to which a `CMakeLists.txt` may
add after the call:

| Target | Is |
| --- | --- |
| `program` | The program, named by the manifest's `binary` |
| `program_code` | What the program and its tests share: all but `main.c` |
| `program_tests` | The tests, where there are any |

`badger_project(LIBRARIES some_library)` links a library to all three. For anything it
does not do, a project writes CMake of its own over the same library
([consuming](consuming.md)): nothing here is needed to use badger.

The program is linked with `badger_static`, so it needs no library of badger's beside it.
An app carries the engine's shaders. Code is compiled as C17 with strong warnings.

## Not implemented yet

`--language cpp`, an app in Ruby, `--type library` and `--type plugin` are refused, each by
its name, and so is `badger package` in a project in C.
