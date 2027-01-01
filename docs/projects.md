# A project in C or C++

`badger new` makes a desktop application, a game, a command-line tool or a shared library in C
that builds, runs and passes its first tests as it is (decision [0056](decisions/0056-projects-in-c.md)).
It needs CMake and a C compiler. badger's library does not have to be installed: the
first build [fetches it](#the-badger-it-is-built-with). With `--language cpp` it is [in C++](#in-c), and all else here is the same.

```text
badger new                                          # a desktop application, asking for what it needs
badger new --name "Word Pad" --yes                  # the same, asking nothing
badger new --name "Star Road" --type game --yes     # a game
badger new --name "Word Count" --type tool --yes    # a command-line tool
badger new --name "Word Pad" --language cpp         # in C++

badger run                                          # build it and run it
badger test                                         # build it and run its tests
badger build --release                              # build it as it ships
badger package                                      # make what people download
badger package --debug                              # make one to find a bug with
badger release                                      # tag this version, which publishes it
badger upgrade                                      # move it to a newer badger
```

[`badger new`](badger-new.md) has every flag and rule.

## The kinds

Every command and flag means the same for each kind (decision
[0065](decisions/0065-applications-and-games.md)).

| `--type` | Is | What it begins as | Where to begin |
| --- | --- | --- | --- |
| `app`, the default | A desktop application | A window with a menu bar, a text box, a button and keys of its own; light and dark | `src/window.c` |
| `game` | A game, or a multi-media application on the whole display | A picture that the keyboard or a gamepad moves, in a loop of fixed steps | `src/game.c` |
| `tool` | A command-line program | A greeting by the name it is given | `src/main.c` |
| `library` | A shared library | Functions, their public header, and what programs link it by | [A shared library](#a-shared-library) |

An application and a game are both of the type `app` in their manifests: they are the same kind of
program, run by the same function, and either has the [GUI](gui.md), the canvas, the pictures and
the sound of the other. What makes them two is their [profile](applications.md), one line of the code that says what
a program of its kind does by default: a window that is resized and measured in logical pixels, or
the whole display and a design of 1920 by 1080 units.

## Its layout

A game's:

```text
Star-Road/
  project.json       its name, version, icon and features
  CMakeLists.txt     how it is built: a few lines, which list no file
  cmake/badger.cmake fetches badger's library
  README.md          how to build it, and where things are
  LICENSE            the text of its license, where badger has it
  .gitignore         what is built, what machines leave, and signing keys
  .gitattributes     line endings, and which files are art and sound
  .github/           what GitHub builds, tests and releases it by, with --ci github
  src/
    main.c           where the program starts
    game.c, game.h   the game: how it starts, moves and is drawn
    player/          a part of the game: player.c, player.h, player_test.c
  data/
    player.png       what the program reads
  out/, .badger/     what is built; never committed
```

A desktop application has `window.c` for `game.c`, `window_test.c`, which tests the window with none
on the screen, and `src/words/` for its example. A tool has neither, and no `data/`: its `main.c`
reads the command line, and `src/greeting/` is its example. `--no-scaffold` leaves the example out,
with one test of what is left, so that `badger test` works from the start.

- **Files are found.** Any `.c` under `src/`, in any directories, is built by the
  next build. A header is included by its path from `src/`:
  `#include "player/player.h"`.
- **A `_test.c` is a test.** It lies beside what it tests, holds cases of
  `TB_TEST()` ([testing your program](consuming.md#testing-your-program)), and is
  in no program that ships. Tests are built without `main.c`, so what is worth
  testing goes in files of its own.
- **`data/` ships [with the program](#its-files)**, which reads a file by the name it has in the
  project: `data/player.png`.
- **`project.json` is the one place** for the name and the version. The code has them
  from `badger_project.h`, which the build writes:

  | In `badger_project.h` | Is |
  | --- | --- |
  | `PROJECT_NAME`, `PROJECT_BINARY`, `PROJECT_VERSION`, `PROJECT_DESCRIPTION`, `PROJECT_ID` | The manifest's `name`, `binary`, `project_version`, `description` and `id`, as string literals |
  | `project_files` | The project's [files](#its-files), for `tb_app_desc.archive` or `tb_vfs_mount_carried()` |

## A shared library

`badger new --type library` makes a shared library, for programs that need not know of badger:
in C or C++, in Python through `ctypes`, or in anything that calls a C function.

```text
Star-Kit/
  include/star_kit/  the headers that ship with it
    star_kit.h       its version; add to it what every user needs
    greeting.h       the example's, which --no-scaffold leaves out
    export.h         STAR_KIT_API, which marks what a program may call
  src/               how it is done, with tests beside it
  data/              files it reads, which ship inside it
```

`build`, `test`, `package`, `upgrade` and their flags are as for any project. `run` is not: a
library is run by the programs that link it.

- **badger is inside it**, linked statically, and its functions are not given to the library's
  users. A header under `include/` includes none of badger's.
- **What it gives is in C**, in a library written in C++ too. Each compiler has a `std::string`
  of its own, and what the library allocates is the library's to release.
- **Its name in C** is made of `binary`: `Star-Kit` gives `star_kit` and `STAR_KIT_API`.
- **`badger package`** makes an archive with `include/`, the library in `bin/` on Windows and
  `lib/` elsewhere, and a CMake package. It loads the library from there, in place of running a
  program. Who has the archive writes:

  ```cmake
  find_package(Star-Kit REQUIRED CONFIG)   # with CMAKE_PREFIX_PATH naming the folder
  target_link_libraries(my_program PRIVATE Star-Kit::Star-Kit)
  ```

- **A program made with badger** that links such a library has two badgers, its own and the
  library's, which share nothing. To add to badger itself, write a
  [native module](modules.md).

## In C++

`badger new --language cpp` writes the same project in C++20 (decision
[0057](decisions/0057-projects-in-cpp.md)): `main.cpp`, `window.cpp` or `game.cpp`, and `*_test.cpp` for its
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

## The badger it is built with

A project in C or C++ is compiled together with badger's library, from its source, and links
it statically. Which badger that is, `engine` in `project.json` says:

| `engine` | Is |
| --- | --- |
| `"latest"` | The newest release when it is fetched. What `badger new` writes |
| `"0.14.0"` | That release: `badger new --engine 0.14.0` |
| 40 hexadecimal digits | That commit |
| `"../badger"` | A directory, from the project's, with badger's source or an installed one |

- **It is fetched once**, by the first build, into `.badger/engine`, with CMake's
  FetchContent and no git. That takes a network, and compiling it takes a minute or more.
  Builds after that take neither.
- **`latest` does not move under you.** What was fetched stays until `badger upgrade`, so a
  release never changes a build that worked. A new clone, and a CI run, fetch the newest.
  Name a release for every machine to have the same.
- **`badger upgrade`** asks what the newest release is. A project that names `latest` fetches it
  at its next build, and one that names a release has its manifest changed to the newest.
  `badger upgrade --engine 0.14.0` moves it to that one, newer or older. The project alone
  moves: the `badger` command is another download.
- **`--engine`** builds with another this time, and changes nothing of the project's:
  `badger build --engine 0.14.0`, or the path of a copy of badger that is being worked on.
  `run`, `test` and `package` take it too. What it builds goes in a directory of its own, such
  as `out/debug-0.14.0`. `BADGER_ENGINE`, in the environment, does the same for every build.
- **CMake alone does the same**, since `cmake/badger.cmake` is the project's own. There,
  another engine is `-DBADGER_ENGINE=0.14.0`, in a build directory of its own.
- **From elsewhere:** `BADGER_REPOSITORY`, in the environment, is the address of a copy of
  badger's repository, for a network that does not reach GitHub.

A tool in Ruby has no `engine`: the `badger` that is installed runs it and ships it.

## Building, running and testing it

| Command | Does |
| --- | --- |
| `badger build` | Builds the program and its tests, and writes the program's path, alone, on standard output |
| `badger run [--args ARGUMENTS...]` | Builds, then runs the program, so that what runs is never older than its source. The program has badger's streams and current directory, and its exit code is badger's |
| `badger test [--run TEXT]` | Builds, then runs every `*_test.c`, each case in a process of its own, or [only some](#choosing-tests) |

- **A build is one to debug** unless `--release` is given. Each is kept, in `out/debug`
  and `out/release`, so that only what changed is compiled again.
- **They run CMake on the project's own `CMakeLists.txt`**, with the compiler they find:
  Visual Studio's on Windows, with no developer prompt, and `$CC` or `cc` elsewhere. A
  missing compiler or CMake is an error that says what to install. `badger --verbose build`
  shows all that they write.
- **What changed is told by its time**, as CMake's generators tell it. The `make` that macOS
  has compares whole seconds, so a file saved in the second it was compiled in is built at
  its next change.

How the project's files ship can be said for one build, by the options in
[its files](#its-files).

They are a C API first, `badger/project_build.h`: `tb_project_build()`, `tb_project_run()`,
`tb_project_test()`, `tb_project_upgrade()` and, for what follows, `tb_project_package()`.

CMake alone does the same, and so does an IDE that opens a directory with a
`CMakeLists.txt`:

```text
cmake -S . -B out/build
cmake --build out/build
ctest --test-dir out/build -C Debug
```

Run all of it again once a file was added or removed: Visual Studio reads its projects
before CMake writes them anew. `badger build` sees to that itself.

The program is `out/build/bin/Debug/<binary>`, with every generator.

### Choosing tests

A test's name is `suite.case`: `TB_TEST(greeting, greets_a_name)` is `greeting.greets_a_name`.

| Flag of `badger test` | Does |
| --- | --- |
| `--list` | Writes the names of the tests that would run, one to a line, and runs none |
| `--run TEXT` | Runs those whose names hold the text: a suite, a case or a part of either |
| `--exact` | Takes `--run`'s text for a whole name |
| `--skip TEXT` | Leaves out those whose names hold the text |
| `--failed` | Runs those that failed when they last ran |
| `--fail-fast` | Starts no more once one has failed |
| `--repeat COUNT` | Runs each so many times, or until it fails, to find one that fails now and then |
| `--jobs COUNT` | Runs so many at once; `--jobs 1` runs one after another |
| `--junit PATH` | Writes a report too, in JUnit's XML, which CI systems and editors read |

They go together, but for `--failed`, which chooses the tests itself. `badger --verbose test` shows
all that each test writes, and not only what a failing one does. To step through a test, open
`program_tests`, in `out/debug`, in a debugger, with the name of the test as its argument.

## Its files

A program reads its files by the names they have in the project, `data/player.png`, wherever
they are. Where that is changes from development to release, and the program does not.

| When | Where its files are |
| --- | --- |
| A debug build | In the project's own directories, read as they are: a file that changes is there the next time the program opens it, with no build |
| A release build, and every package | Compressed, inside the program: one file to give to people |
| The same, with `"data": "archive"` | Compressed, in `Star-Road.bpk` beside the program, as Doom has its `.wad`: large files, or files that are updated by themselves. In a macOS app it is in `Contents/Resources` |

`"build"` in `project.json` says it for the project:

```json
"build": {
  "directories": ["data", "art/levels"],
  "data": "archive",
  "obfuscate": true
}
```

- **`directories`** are the project's, each under its own name: `art/levels/snow.json`. `data` is the
  one unless it says so, and need not be there.
- **`obfuscate`** hides them, the names too, with ChaCha20 and a key that the program has
  inside it in three parts, so that `strings`, or an archive tool, shows nothing. **It is not
  security:** who runs the program in a debugger can find the key.
- **The key** is made from a password in `BADGER_PACKAGE_PASSWORD`, in the environment, which is
  a secret in CI. Without one it is kept in `.badger/package.key`, made once and never
  committed. The password itself is nowhere in the program.

`badger build` and `badger package` take the same for one build, over the manifest: `--data`,
`--obfuscate`, and `--password-file`, `--password`, `--key-file` or `--random-key`, each of which
obfuscates. A debug build that is given one has its files with it too.

The application runner reads them once it is given `.archive = &project_files`, as what
`badger new` writes does. A program without it mounts them on a VFS of its own:

```c
#include "badger/vfs.h"
#include "badger_project.h"

char problem[1024] = {0};
tb_vfs *const files = tb_vfs_create(NULL);
if (tb_vfs_mount_carried(files, "", 0, &project_files, 0, problem, sizeof(problem)) != TB_VFS_OK)
{
    (void)tb_fmt_print_error("%s\n", problem); /* Star-Road.bpk is missing, ... */
}
```

**`badger pack`** makes such a file of any directories, for a level, a mod, or what is
downloaded, which the program mounts with `tb_vfs_mount_archive_file()`:

```text
badger pack --directory levels --output levels.bpk
badger pack --directory art --directory sound -o more.bpk --password-file password.txt
```

A program opens one with a password by the key that `tb_package_key_from_password()` gives, or
that [`tb_add_package_key()`](packages.md#the-key) compiles in. A library has its files inside it
always, being loaded from wherever its user puts it.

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

- **On Linux it runs where glibc is 2.34 or newer**, whatever it was built on: Ubuntu 22.04,
  Debian 12, Fedora 35, Red Hat 9, SteamOS and what came after. A program that calls a newer function
  of the C library needs more, as one in C++ that calls `strtol` or `sscanf` needs 2.38. Its
  `README.txt` says which glibc it does.
- **It has no symbols.** The release build is optimized, stripped, and says nothing of its
  source; one that has debug symbols, which only options of the project's own can give it, is
  not packaged.
- **`--debug`** packages the debug build in its place, for a tester, or to find what goes wrong on
  another machine. Its symbols go with it, badger's and the project's: `Star-Road.pdb` on
  Windows, `Star-Road.dSYM` on macOS, and in the program on Linux. The archive's name ends in
  `-debug`, so that both are kept and neither is taken for the other.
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
`--github public` makes one that everyone sees. `--ci github` adds what GitHub Actions runs.
Neither is done unasked ([the rules](badger-new.md#on-github-when-asked)).

| File, in `.github/` | Runs | Does |
| --- | --- | --- |
| `workflows/ci.yml` | On each push to the main branch, on each pull request, and when asked | Tests the debug build and the release build, and packages both, on Windows, macOS and Linux. The packages are kept with the run |
| `workflows/release.yml` | When a tag that begins with `v` is pushed | Checks that the tag is the version's, runs `ci.yml` for it, and publishes the packages |
| `actions/badger/action.yml` | In each job of both | Downloads the `badger` command that its `BADGER_VERSION` names, and stops when the archive's checksum is not the release's |

Every step is a `badger` command that does the same on your own machine. Change
`BADGER_VERSION` to move to a newer one. The library is the project's `engine`, fetched there as
anywhere. A project whose files are obfuscated by a password has it in the repository's secret
`BADGER_PACKAGE_PASSWORD`.

## Releasing it

```text
$ badger release
Tagged v1.2.0, and pushed it with main to https://github.com/someone/star-road.git
GitHub builds, tests and packages it on each system, then publishes it: see Actions in the repository
v1.2.0
```

1. Raise `project_version` in `project.json`, the one place that has the version, and commit it.
2. Run `badger release`. It tags what is committed, and pushes the tag and the branch, both or
   neither. `--dry-run` checks everything and does nothing.

The release that GitHub then makes has, for each system, a package to download and one to debug,
and one `SHA256SUMS` of them all:

```text
Star-Road-1.2.0-windows-x64.zip       Star-Road-1.2.0-windows-x64-debug.zip
Star-Road-1.2.0-macos-arm64.zip       Star-Road-1.2.0-macos-arm64-debug.zip
Star-Road-1.2.0-linux-x64.tar.gz      Star-Road-1.2.0-linux-x64-debug.tar.gz
```

- **It is refused** while a change is not committed, on no branch, and for a version that is
  released already: people have that one, and a new one is a new number.
- **A version with a suffix**, `1.3.0-beta.1`, is published as a prerelease, which GitHub does
  not offer as the newest.
- **A tag made by hand**, `git tag v1.2.0` and `git push origin v1.2.0`, does the same. One that is
  not the version's builds nothing.
- **What is new** is GitHub's own list of what was merged. `badger release --publish TAG --notes
  FILE` in `release.yml` takes a file in its place.
- **A failed run** publishes nothing. Run it again from GitHub's page; or, when the code has to
  change, raise the version.

In C it is `badger/project_release.h`: `tb_project_release()`, `tb_project_release_check()` and
`tb_project_release_publish()`, over a table for the version control and one for the forge.

## `badger_project()`

The project's `CMakeLists.txt` fetches badger and calls one function, which comes with it
(`cmake/BadgerProject.cmake`). It makes three targets, to which a `CMakeLists.txt` may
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
the program. Its `engine` is the tree it is in. CI tests it, packages it and plays it on every
platform.

## Not implemented yet

An application, a game and a library in Ruby, and `--type plugin`, are refused, each by
its name. A package is not notarized for macOS, and has no installer (#938).
