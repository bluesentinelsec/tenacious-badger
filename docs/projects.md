# A project in C or C++

`badger new` makes a game or a command-line tool in C that builds, runs and
passes its first tests as it is (decision [0056](decisions/0056-projects-in-c.md)).
It needs CMake, a C compiler and an installed badger, and none of badger's
source. With `--language cpp` it is [in C++](#in-c), and all else here is the same.

```text
badger new                                          # a game, asking for what it needs
badger new --name "Star Road" --yes                 # the same, asking nothing
badger new --name "Word Count" --type tool --yes    # a command-line tool
badger new --name "Star Road" --language cpp        # a game in C++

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
  LICENSE            the text of its license, where badger has it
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

## In C++

`badger new --language cpp` writes the same project in C++20 (decision
[0057](decisions/0057-projects-in-cpp.md)): `main.cpp`, `game.cpp`, and `*_test.cpp` for its
tests. It needs a C++ compiler beside the C one, `$CXX` or `c++` where that is not Visual Studio.

- **The engine's API is the C one**, and its headers are included as they are
  ([from C++](consuming.md#from-c)).
- **C and C++ mix.** Either project may hold `.c` and `.cpp` files. One in C first says
  `LANGUAGES C CXX` in the `project()` of its `CMakeLists.txt`, and the build says so when it
  meets C++ before that.
- **No exception may leave a function that badger calls**, such as a tick or a draw: the engine is
  C, and has nothing to catch it with.
- **The program needs no C++ runtime installed**: it carries its own on Windows and Linux, and
  macOS has one.

## Its name, version and icon

They are `project.json`'s, and the program carries them with every build, an IDE's too:

| In the manifest | Where it shows |
| --- | --- |
| `name`, `project_version`, `publisher`, `copyright` | The program's properties, in Windows' Explorer. `badger_project.h` gives the name and the version to the code |
| `binary` | The name of the program's file |
| `icon` | The program's icon: a square picture, best a PNG of 1024 by 1024 pixels, such as `"/Game/icon.png"`, where `/Game` is the project's directory. Without one the program has badger's |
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

They are a C API first, `badger/project_build.h`: `tb_project_build()`, `tb_project_run()`,
`tb_project_test()` and, for what follows, `tb_project_package()`.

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

## Packaging it

`badger package` makes what people download, for the system it runs on, and writes the path of
one archive:

```text
$ badger package
Building Star-Road 1.2.0 (Release)
Packaged Star-Road 1.2.0 for windows-x64; it runs from its archive
C:/games/Star-Road/out/dist/Star-Road-1.2.0-windows-x64.zip
```

The archive holds one folder of its name. Beside it in `out/dist` are that folder, the
archive's SHA-256, and a JSON file that describes both.

| System | An app | A tool | The archive |
| --- | --- | --- | --- |
| Windows | `Star-Road.exe`, signed | The same | `.zip` |
| macOS | `Star Road.app`, with its `Info.plist` and icon, signed ad hoc | The program, signed ad hoc | `.zip`; `.tar.gz` for a tool |
| Linux | The program, and in `share/` a desktop entry, AppStream metadata and an icon | The program | `.tar.gz` |

Each folder also has `LICENSE`, `NOTICES` with the license of badger and of all that it
carries, and a `README.txt` that says how to start the program. A project's `LICENSE` file is
taken as it is; without one, its manifest's `license` is named, with a warning.

- **It is checked.** The archive is unpacked and its program run with `--version`, which has
  to write the project's version and exit 0. An app answers where its description has
  `.version = PROJECT_VERSION`, as what `badger new` writes does, and opens no window for it. A
  library that the program needs, and that other machines may lack, is a warning. A
  package that fails is not left behind. `--no-check` packages a program without this.
- **Files of its own** go with it where the project's `CMakeLists.txt` installs them:
  `install(FILES manual.pdf DESTINATION docs)`, after `badger_project()`. They are beside
  the program, and on macOS in the bundle's `Contents/Resources`.
- **What desktops show** is the manifest's: `name`, `description`, `publisher`, `icon`, `id`,
  `homepage`, and what `platforms.macos` and `platforms.linux` say.
- **On Windows it is signed** with a certificate made once for the user who packages it, in
  the name of the manifest's `publisher`. Windows does not know it, and may ask before the
  program first runs. `BADGER_WINDOWS_SIGNING_THUMBPRINT` names a certificate of one's own in
  the user's store, and `BADGER_WINDOWS_SIGN=0` leaves the program unsigned.
- **On macOS it is not notarized**, so macOS asks before a downloaded program first runs.

One system does not package for another: run it on each.

## On GitHub

```sh
badger new --name "Star Road" --github --ci github
```

`--github` commits the new project, makes a private repository for it with `gh`, and pushes;
`--github public` makes one that everyone sees. `--ci github` adds a workflow that builds, tests
and packages it on Windows, macOS and Linux after each push, and keeps the packages with each
run. Neither is done unasked ([the rules](badger-new.md#on-github-when-asked)).

The workflow downloads the release of badger that its `BADGER_VERSION` names, and stops when the
archive's checksum is not the release's. Change that line to move to a newer badger.

## `badger_project()`

The project's `CMakeLists.txt` finds badger and calls one function, which comes with the
SDK (`cmake/BadgerProject.cmake`). It makes three targets, to which a `CMakeLists.txt` may
add after the call:

| Target | Is |
| --- | --- |
| `program` | The program, named by the manifest's `binary` |
| `program_code` | What the program and its tests share: all but `main.c` or `main.cpp` |
| `program_tests` | The tests, where there are any |

`badger_project(LIBRARIES some_library)` links a library to all three.
`badger_project(SCREENS)` puts the engine's screens in the program, for a game whose `main`
is `tb_host_play()` ([a game of one scene](demo.md#a-game-of-one-scene)). For anything it
does not do, a project writes CMake of its own over the same library
([consuming](consuming.md)): nothing here is needed to use badger.

The program is linked with `badger_static`, so it needs no library of badger's beside it.
An app carries the engine's shaders, and on a Windows laptop with two GPUs asks for the faster
one. Code is compiled as C17 or C++20 with strong warnings.

## A finished one

[`demo/scenes/foundry`](../demo/scenes/foundry) is a game of one scene as such a project: its
code and its test, its pictures, and a `CMakeLists.txt` that ships a vendor's libraries beside
the program. CI tests it, packages it and plays it on every platform.

## Not implemented yet

An app in Ruby, `--type library` and `--type plugin` are refused, each by
its name. A package is not notarized for macOS, and has no installer (#938).
