# Using the engine as a C17 library

All reusable logic belongs to focused modules with documented public APIs under
`include/badger/`. Both library variants expose the same `tb_` C ABI. The game is
an independent consumer, like an application using SDL. Platform implementations
are selected by the build; shared code contains no native OS headers.
[The C cheat sheet](c-cheatsheet.md) lists every public function on one page,
and [the examples](examples.md) are programs that consume the library as this
page describes. `badger new` writes a project that does all of this
([a project in C](projects.md)).

## From source with CMake FetchContent

```cmake
cmake_minimum_required(VERSION 3.25)
project(MyGame LANGUAGES C)
include(FetchContent)
FetchContent_Declare(tenacious_badger
    GIT_REPOSITORY git@github.com:bluesentinelsec/tenacious-badger.git
    GIT_TAG v0.1.0)
FetchContent_MakeAvailable(tenacious_badger)
add_executable(my_game main.c)
target_link_libraries(my_game PRIVATE TenaciousBadger::badger)
set_target_properties(my_game PROPERTIES
    C_STANDARD 17 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
```

Embedded builds default to libraries only: `TB_BUILD_STUDIO`, `TB_BUILD_SHADERS`,
`TB_BUILD_DATA_TOOL`, `TB_BUILD_TESTS` and `TB_BUILD_BENCHMARKS` are off, and so is
`TB_WARNINGS_AS_ERRORS`: a newer compiler's warnings do not stop your build. `TB_INSTALL_SDK` is off too, so that
`cmake --install` installs what is yours and nothing of the engine's. `badger_project()`
([projects](projects.md#badger_project)) and `badger_target_files()` are there too.
The engine has no package dependencies or dependency downloads. Source
consumption fetches only this project. For static linking, use
`TenaciousBadger::badger_static` instead; the target supplies `TB_STATIC` to headers.

## From a published SDK

Download the SDK for your OS, architecture, and Debug/Release configuration,
extract it, and set `CMAKE_PREFIX_PATH` to its root. `make install` (and
`build install` on Windows) writes that same layout into the user prefix, and
puts `badger` on PATH ([development](development.md#install)). Replace the FetchContent
section above with:

```cmake
find_package(TenaciousBadger CONFIG REQUIRED)
```

The SDK includes both library variants, all public/generated headers, CMake
package/target files, license notices, and build metadata. Windows SDKs also
include the dynamic import library. Debug SDKs contain available PDB/dSYM or
embedded debug information. Use the matching build configuration; keep different
SDK configurations in separate prefixes.

On Windows, static consumers must match the SDK's static C runtime (`/MT` for
Release, `/MTd` for Debug):

```cmake
set_property(TARGET my_game PROPERTY
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
```

When using the dynamic library, deploy its DLL beside the Windows executable.
On macOS/Linux, give your application the appropriate runtime library path and
bundle the engine with your distribution. The exported CMake target carries
include paths and linkage; it does not package the application's runtime files.
See [desktop releases](releasing.md) for badger's reference layouts.

## A program that draws: the shader libraries

The renderer draws with the engine's own shaders. It finds those of its
device's backend already compiled in a **shader library**,
`Shaders/<backend>.tbsl`, in the shader files it is given
([shaders](shaders.md), [the shader cache](shader-cache.md)). A program
that ships carries one library for each backend its platform builds, beside
its executable, as `badger` itself does.

The engine's build compiles them, and the SDK holds them, in
`bin/Shaders/`. A program takes them with one line of CMake:

```cmake
add_executable(my_game main.c)
target_link_libraries(my_game PRIVATE TenaciousBadger::badger)
badger_target_shaders(my_game)
```

After `my_game` is built, the libraries are copied to `Shaders/` beside it,
or to `Contents/Resources/Shaders` of a macOS bundle. That is where
`tb_app_run()` looks, unless it is given a VFS of the application's
(`tb_app_desc::vfs`). A program with a renderer of its own mounts the
directory it is in and gives it to the renderer
(`tb_renderer_options::shader_vfs`), as `examples/window` does. Several
programs of one build may share a directory, and its `Shaders/`.

| | What `badger_target_shaders()` copies |
| --- | --- |
| An installed SDK (`find_package`) | The SDK's `bin/Shaders/*.tbsl` |
| The engine in the program's tree (FetchContent) | What the engine's build writes. `TB_BUILD_SHADERS` is off there by default: turn it on before the engine is added, `set(TB_BUILD_SHADERS ON CACHE BOOL "" FORCE)`, or the call stops the configuration and says so |

`badger_shader_backends(<variable>)` gives the backends whose libraries a
program gets: `d3d12;d3d11;opengl;vulkan` on Windows, `metal;opengl` on
macOS, `opengl;vulkan` on Linux, and nothing for an engine built without
them.

**A program without its libraries** still draws wherever its backend's
shaders can be compiled when it starts: OpenGL, Vulkan and Metal by the
engine's own compiler, Direct3D 11 by the compiler that is part of Windows.
That is slower to start, and it is not what a program ships with. Direct3D
12 needs DXC, which a player's machine does not have: there the renderer
is not made, and `tb_renderer_create()` fails with what was looked for and
what to do:

```
renderer: Shaders/d3d12.tbsl is not in the shader files given (in CMake,
badger_target_shaders() puts the engine's beside a program;
docs/consuming.md), and there is no shader compiler: ...
```

The null backend (`--renderer null`, for tests) draws nothing and needs no
shaders.

## A program that is one file

A program linked with `TenaciousBadger::badger_static` needs no engine
library beside it. Its files can be inside it too: its data, and the shader
libraries it draws with.

```cmake
add_executable(my_game main.c)
target_link_libraries(my_game PRIVATE TenaciousBadger::badger_static)
badger_target_files(my_game NAME my_game_files SHADERS
    FILES "sprites=art/sprites" "level.json=levels/first.json")
```

`badger_target_files()` packs the files into one [package](packages.md) and
links it into the program. Each of `FILES` is `NAME=PATH`: a file, or a
directory whose files are packed under `NAME`; `=PATH` packs a directory's
files at the root. `SHADERS` adds the engine's shader libraries, in place of
`badger_target_shaders()`, and `SCREENS` the pause menu, the options and the other screens
that `tb_host_play()` shows. What changes is packed again by the next build.

The program declares the archive by the name it was given, and hands it to
the application runner, which reads it as it reads files beside the
executable:

```c
extern const tb_vfs_archive my_game_files;

const tb_app_desc desc = {.name = "my_game", .profile = "game", .archive = &my_game_files};
```

A game of one scene in the host's shell gives it to `tb_host_play()` instead
([demo](demo.md#a-game-of-one-scene)).

A name found in the archive is the archive's, and any other is looked for
beside the executable. A program without the runner mounts the archive on a
VFS of its own with `tb_vfs_mount_carried()`, as
[`examples/carried_files`](../examples/carried_files) does.

The program is written the same however its files ship, which these say:

- **`KEY_FILE FILE`**, or `PASSWORD_FILE FILE`, obfuscates the package, by the key that
  [`tb_add_package_key()`](packages.md#the-key) makes of the same, and compiles it in.
- **`BESIDE FILE`** writes the package as `FILE` beside the program, and carries nothing inside
  it. The target's property `BADGER_PACKAGE` has the path to `install()`.
- **`LIVE`** packs no directory of `FILES`. The program reads each where it is, so that a file
  that changes is seen without a build: for development, on the machine that built it.

The files are packed by `badger-pack`, which the SDK carries in `bin/`, and
which a build with the engine in its tree makes when it is needed. It runs
while a program is built, and is not shipped with one. Images that are
compressed already are kept as they are; the rest is compressed. The same
files make the same package on every machine, unless it is obfuscated: each of those has a salt
of its own. A program can carry 2 GiB.

## Testing your program

The SDK carries the framework this project tests itself with: `badger/test.h`, in a
library of its own that no program you ship links.

```c
#include "badger/test.h"
#include "player.h"

TB_TEST(player, loses_health_when_hit)
{
    player hero = {.health = 3};
    player_hit(&hero);
    TB_TEST_EXPECT_INT(hero.health, ==, 2);
}
```

```cmake
enable_testing()
badger_add_test_executable(my_game_tests SOURCES player_test.c
    LIBRARIES my_game_code TenaciousBadger::badger_static)
```

Every `TB_TEST()` in `SOURCES` is found when the target builds and is a test of CTest's,
so nothing is listed twice. [Testing](testing.md) says what a test can check, and how to
run a few of them.

## What a static program holds

`badger_static` is an archive with one object for each source file of the
library, and a linker takes an object only when something refers to a symbol
it defines. A program linked with it therefore carries what it calls, and
not the rest: a program that prints holds no window system, no GPU backend,
no GUI and no Ruby.

That is checked, not assumed. `tools/check_static_contents.py` reads a
static program for the symbols it holds, and the library's objects for
which object defines each and which subsystem the object is of, by its
source's directory. It fails when the program holds a subsystem it was told
it must not, and says which object refers to what:

```
python tools/check_static_contents.py --program build/debug/bin/hello \
    --objects build/debug/src/CMakeFiles/badger_static.dir --without ruby --without windowing
```

The examples run it in this tree, as the tests
`examples.<name>.holds_only_what_it_calls`, whose output says each
program's size and how many of the library's objects it holds. These sizes
are of a Debug build on Windows, where the C library is linked in too:

| Program | What it uses | Holds none of | Size |
| --- | --- | --- | --- |
| `hello` | Formatted output, the library's version | Ruby, windowing, RHI, renderer, GUI | 1.3 MiB |
| `isolation_thread` | Threads, a mutex | Ruby, windowing, RHI, renderer, GUI | 1.4 MiB |
| `isolation_file` | The file system, paths | Ruby, windowing, RHI, renderer, GUI | 1.4 MiB |
| `isolation_window` | The window system | Ruby, RHI, renderer, GUI | 1.5 MiB |
| `isolation_image` | The bitmap decoders | Ruby, windowing, RHI, renderer, GUI | 1.8 MiB |
| `isolation_data` | The data model | Ruby, windowing, RHI, renderer, GUI | 1.9 MiB |
| `isolation_gpu_buffer` | The RHI, on the null backend | Ruby, renderer, GUI | 2.4 MiB |
| `isolation_simulation` | The game loop, with no window | Ruby, RHI, renderer, GUI | 2.5 MiB |
| `isolation_console_app` | The application runner, `console` profile | Ruby, windowing, RHI, renderer, GUI, audio, input, the game loop | 1.4 MiB |
| `minimal_service` | The application runner, `console` profile: a daemon | The same | 1.6 MiB |

**A console program on `tb_app_run()` holds no front but its own.** A
profile names what runs its front (`tb_app_profile::driver`), each front's
driver is a source of its own, and a description names its profile, so the
linker takes the window, with its renderer, its GUI, its sound and its
loop, only into a program whose profile has one
([applications](applications.md#a-program-carries-what-it-calls)). A
program that makes a registry of profiles names all six, and holds them
all.

Two of them hold more than they call, and each has an issue:

- **A simulation with no window holds the window system**: the game loop is
  one source for its timing and for the window it may be given (#675).
- **A device on the null backend holds the platform's other backends** and
  the window their swap chains name (#677).

## Which library a program runs with

A program is compiled with one set of headers and runs with a library. With
the shared library those are found at two different times, and are not
always the same release. Each answers for itself:

| Asked of | What | How |
| --- | --- | --- |
| The headers, when compiling | The version the program is built with | `TB_VERSION_STRING`, `TB_VERSION_RELEASE`, and the numbers `TB_VERSION_MAJOR`, `TB_VERSION_MINOR`, `TB_VERSION_PATCH` (`badger/version.h`); `TB_ABI_VERSION` (`badger/runtime.h`) |
| The library, while running | The version the program loaded | `tb_runtime_version_string()`, `tb_runtime_version_release()`, `tb_runtime_version_major()`, `tb_runtime_version_minor()`, `tb_runtime_version_patch()`, `tb_runtime_abi()`, or all four numbers with `tb_runtime_version_get()` |

Those are primitives: they report, and decide nothing. One call compares
the two by the library's own rule, and says why not and what to do:

```c
#include "badger/runtime.h"

const tb_runtime_version built = TB_RUNTIME_VERSION_BUILT;
char why[TB_RUNTIME_MESSAGE_CAPACITY] = {0};

if (tb_runtime_check(&built, why, sizeof(why)) != TB_RUNTIME_OK)
{
    tb_fmt_print_error("%s\n", why);
    return EXIT_FAILURE;
}
```

**The rule.** A program built with one version runs with a library of
another when:

- their ABI versions are the same. `TB_ABI_VERSION` is the library's one
  ABI version: it grows when something built before could no longer run
  soundly, and a native module's descriptor carries the same number
  ([modules](modules.md));
- their major versions are the same;
- before 1.0.0, their minor versions are the same, since until then a minor
  version may break its callers;
- from 1.0.0, the library's minor version is the program's or a later one.

A patch version never matters. `tb_runtime_check()` returns which of these
did not hold (`TB_RUNTIME_ABI_MISMATCH`, `TB_RUNTIME_MAJOR_MISMATCH`,
`TB_RUNTIME_MINOR_MISMATCH`, `TB_RUNTIME_TOO_OLD`). It refuses nothing
itself: what a program does about a mismatch is the program's to say, and a
program with a rule of its own reads the numbers and applies it.
`tb_runtime_check_versions()` is the same rule for any two versions.

A program with no headers asks the same functions. From Python:

```python
library = ctypes.CDLL("badger.dll")
library.tb_runtime_version_string.restype = ctypes.c_char_p
print(library.tb_runtime_version_string().decode())
```

Every public API is **experimental** until 1.0.0: its signature and its
meaning may change in any minor version. What the library exports is listed
in [`api-symbols.txt`](api-symbols.txt), so that a function added, removed
or renamed is a line of a pull request's diff
([from Python](#from-python-and-what-is-exported)).

## Extending the runtime with native modules

A project that takes the engine either way has `badger_add_module()` and
`badger_fetch_module()`: C code of its own, or fetched from a git
repository at configure time, that extends the runtime through its
registries, linked into the program or loaded while it runs. See
[modules](modules.md).

```cmake
badger_fetch_module(NAME weather
    GIT_REPOSITORY https://github.com/someone/weather.git
    GIT_TAG v1.2.0)
target_link_libraries(game PRIVATE weather)
```

## Examples

Whole programs that consume the library this way are under `examples/`:
each builds in this tree and alone against an installed SDK, linked with
the static library and with the shared one. See [examples](examples.md).

## API example and interoperability checks

```c
#include "badger/core.h"

int main(void)
{
    int32_t result = {0};
    if (!tb_sum_i32(20, 22, &result) || result != 42)
    {
        return 1;
    }
    return 0;
}
```

Every desktop CI toolchain tests installed-library calls from Python `ctypes`, an
independently configured C17 program linked to the installed static library, and
a separate FetchContent consumer linked to the dynamic library. These tests run
in both Debug and Release. SDK archives are extracted and their C ABI is checked
again outside the build tree. Downstream programs can use the same documented
ABI without the engine's internal sources or a third-party wrapper.

## From C++

The engine is C17, and its public headers are C++ as well. A program in C++ includes them as
they are, with no `extern "C"` around them, and links the same library:

```cpp
#include "badger/app.h"

const tb_app_desc desc = {.name = "Hello", .version = "0.1.0"};
```

- **They need C++17.** The starting values that name members, such as `TB_MATERIAL_DESC_INIT`,
  and descriptions written as above need C++20, whose designated initializers are C's but for
  one rule: members are named in the order they are declared.
- **A value made in place is written `tb_vec2{1.0f, 2.0f}`**, where C writes
  `(tb_vec2){1.0f, 2.0f}`. `TB_LITERAL(tb_vec2){1.0f, 2.0f}` is both, for a header that both
  languages read (`badger/language.h`). C++ gives no address of such a value: name it first.
- **The test framework is C++ too.** `badger_add_test_executable()` takes `.cpp` sources, and
  `TB_TEST()` and its checks are the same in them.
- **GCC's `-Wextra` warns of members left out** of a description, in C++ alone. They are zero, as
  they are in C, and every zero has a meaning; `-Wno-missing-field-initializers` says so.
- **The engine builds as C++ too**, where a project has no C compiler to give it:
  `-DTB_BUILD_AS_CPP=ON` ([the project as C++](development.md#the-project-as-c)).

`badger new --language cpp` makes a project in C++ that does all of this
([in C++](projects.md#in-c)).

Every test run compiles a source that includes every public header and uses every starting
value, as C++, with each platform's compiler and its warnings as errors.

## From Python, and what is exported

A public operation is a plain C function, so a foreign-function interface
reaches it with no header and no wrapper. `tests/ffi/ctypes_smoke.py` is a
Python program that consumes the installed shared library through `ctypes`,
and does one thing in each of several modules: it asks the library its
version and is refused as a program of another ABI; adds with overflow
checked; allocates and counts; reads the clock; measures, searches and
validates UTF-8 strings; writes, reads and removes a file with a name
outside ASCII; parses JSON into an arena and reads it, and is told where
text that is not JSON goes wrong; and runs its own Python functions on the
job system's worker threads.

```
python tests/ffi/ctypes_smoke.py --prefix stage/sdk
```

It then checks the whole interface by name (`tests/ffi/api_symbols.py`):

- **Every function the public headers declare with `TB_API` resolves in the
  shared library.** A function declared and never defined, defined and not
  exported, or exported under another name fails the check on the platform
  where that is so.
- **The functions are the ones in [`api-symbols.txt`](api-symbols.txt)**, a
  sorted list kept in the repository. A function added, removed or renamed
  without the list fails the check; with it, the change is a line of the
  pull request's diff. One command writes the list again from the headers:

  ```
  python tests/ffi/api_symbols.py --include include --update
  ```

- **Functions defined inline are counted, and are out of reach**: they are
  in no library. They are the small math of `badger/math.h` and a few
  constructors of `badger/gui.h`
  ([conventions](conventions.md#headers-and-prefixes)).

The suite runs both against the build tree, as
`ffi.python_calls_the_library_and_finds_every_function`, and CI runs them
against the installed SDK and against the SDK's archive once extracted.
