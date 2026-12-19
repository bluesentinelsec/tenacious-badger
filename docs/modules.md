# Native modules

A native module is C code that extends the runtime: a kind of widget, a
look, an application profile, a binding to a device. It describes itself
with one descriptor, and a program takes it in either of two ways from the
same source: linked in at build time, or loaded while the program runs.
The interface is `badger/module.h`, its code is `src/module/`, and its
CMake functions are in `cmake/BadgerModule.cmake`. Decision
[0033](decisions/0033-shared-code.md) records why.

Shared code is one of three things, and this page is about the second:

| What | How it is shared |
| --- | --- |
| A Ruby library | A `library` project, fetched by `badger get` and pinned in `badger.lock` (decision 0010; #499) |
| A native module | This page: one descriptor, static or dynamic |
| The runtime itself | `badger` or `badger_static`, from source or an SDK ([consuming](consuming.md)) |

## A module

```c
/* weather.c */
#include "badger/fmt.h"
#include "badger/gui.h"
#include "badger/module.h"

static bool weather_load(tb_module_host *host, char *error, size_t capacity)
{
    if (host->gui == NULL)
    {
        tb_fmt_buffer(error, capacity, "it adds a look, and was lent no GUI");
        return false;
    }
    return tb_gui_register_look(host->gui, &weather_look);
}

TB_MODULE_DEFINE(weather, "github.com/someone/weather", "1.2.0", weather_load, NULL)
```

`TB_MODULE_DEFINE` writes the descriptor and the function that returns it:
`tb_module_weather()` where the module is linked in, and the exported
`tb_module_entry()` where it is a shared library. Which it is, the build
says, not the source.

## The contract

It is the same both ways.

- **One descriptor** (`tb_module`): the ABI version it was built for
  (`TB_ABI_VERSION`, the library's one:
  [consuming](consuming.md#which-library-a-program-runs-with)), its name,
  its version, the runtime it was built against, and its `load` and
  `unload`.
- **A name and a version.** The name is unique in a registry: the module's
  path (`github.com/someone/weather`), or a short name. The version is a
  semantic version.
- **A module adds only through registries**, and edits no list: kinds of
  widgets and looks of the GUI it is lent ([gui](gui.md)), application
  profiles ([applications](applications.md)), and whatever else its host
  lends it (`tb_module_host`). A module that needs something it was not
  lent refuses to load, and says so.
- **A module that refuses leaves nothing behind.** `load` returns false
  with a reason, and the module is not kept.
- **A module removes what it added**, in `unload`, where the registry it
  added to lets it, so that it can be loaded again
  ([reloading](#reloading)).

A registry refuses, with a message that names the module and says what to
do:

| Result | When |
| --- | --- |
| `TB_MODULE_INVALID` | No name, a version that is not a semantic version, no runtime or no `load`; or a load from the system's libraries |
| `TB_MODULE_ABI_MISMATCH` | Built for another `TB_ABI_VERSION` |
| `TB_MODULE_RUNTIME_MISMATCH` | Built against another copy of the runtime |
| `TB_MODULE_DUPLICATE` | A module of its name is in the registry |
| `TB_MODULE_REFUSED` | Its `load` returned false |
| `TB_MODULE_UNAVAILABLE` | Its shared library could not be loaded |
| `TB_MODULE_ENTRY_MISSING` | Its shared library does not export `tb_module_entry` |

## The registry

```c
tb_module_registry *modules =
    tb_module_registry_create(&(tb_module_host){.gui = gui, .profiles = profiles});
tb_module_error error = TB_MODULE_ERROR_INIT;

/* linked in */
TB_MODULE_DECLARE(weather);
if (tb_module_registry_add(modules, tb_module_weather(), &error) != TB_MODULE_OK)
{
    tb_fmt_print_error("%s\n", error.message);
}

/* loaded, from beside the executable */
tb_module_registry_load(modules, "weather.dll", TB_LIBRARY_SEARCH_APPLICATION, &error);

tb_module_registry_unload(modules, "github.com/someone/weather");
tb_module_registry_destroy(modules); /* unloads the rest, the last loaded first */
```

A registry is an object of the program's, with the host it lends its
modules. Adding and loading are primitives: they check, call `load`, and
report; what a program loads, and when, is the program's to say.
`tb_module_registry_count()`, `_at()`, `_find()` and `_is_dynamic()` read
it.

## Statically: linked into the program

```cmake
badger_add_module(NAME weather SOURCES weather.c STATIC)
target_link_libraries(game PRIVATE weather)
```

A static module is a static library, compiled against the runtime its
program links: `RUNTIME static`, the default, is `badger_static`, for a
program that ships as one executable; `RUNTIME shared` is `badger`. The
program links it, declares its entry with `TB_MODULE_DECLARE`, and adds
its descriptor to its registry. Nothing is found at run time, and there is
nothing to ship beside the executable.

### Fetched at build time

```cmake
badger_fetch_module(NAME weather
    GIT_REPOSITORY https://github.com/someone/weather.git
    GIT_TAG v1.2.0)
target_link_libraries(game PRIVATE weather)
```

`badger_fetch_module()` is CMake's FetchContent: the module's source is
fetched when the project is configured, and built as its own
`CMakeLists.txt` says, which calls `badger_add_module()`. `GIT_TAG` is
required, a tag or a commit, so that the same source is built every time.
Fetching runs no program of the module's. Its `CMakeLists.txt` is read as
part of the project's configure, as any FetchContent project's is: fetch
only what you would read.

Both functions are in the engine's tree for a project that takes the
engine from source, and in the SDK's package for one that takes it
installed (`find_package(TenaciousBadger)` includes them).

## Dynamically: loaded while the program runs

```cmake
badger_add_module(NAME weather SOURCES weather.c SHARED)
```

A dynamic module is a shared library that exports one symbol,
`tb_module_entry`. It is named the same on every platform but for its
suffix, which is the one CMake gives a library that is loaded and never
linked: `weather.dll` on Windows, `weather.so` on Linux and macOS. A
program loads it
with `tb_module_registry_load()`, through the
[dynamic-library interface](platforms.md):

- from **the application's directory**, by its file name
  (`TB_LIBRARY_SEARCH_APPLICATION`); or
- from **one absolute path** (`TB_LIBRARY_SEARCH_PATH`).

It is never looked for among the system's libraries, in the working
directory, or along a search path, and a load that asks for the system's
is refused.

### One runtime

**A dynamic module shares its host's runtime.** It links the shared
`badger` library and never a copy of its own, so that memory, handles and
registries are one:

- what the runtime allocates for a module, the same allocator frees;
- a widget kind a module registers is a kind of the host's GUI, not of a
  second GUI's code;
- a handle a module is given means what it means to the host.

A program built on `badger_static` therefore takes its modules statically
only. The registry enforces it: a descriptor carries the address that
names the runtime it was built against (`tb_module_runtime()`), and one
that is not the host's is refused with `TB_MODULE_RUNTIME_MISMATCH`.
`badger_add_module(... SHARED RUNTIME static)` is an error at configure
time.

### Reloading

`tb_module_registry_unload()` calls the module's `unload`, then closes its
library; the module is then loaded again, from the same file or a new one.
A module must remove what it registered for that to be sound: a registry
that holds a pointer into an unloaded library must not be read. Application
profiles are removed with `tb_app_profiles_remove()`. The GUI's kinds and
looks have no way to be removed yet (#617), so a module that registers
them stays loaded for the GUI's life.

## Tests

One fixture, `tests/module/module_fixture.c`, is built from one source the
three ways a module is:

| Built | Tested by |
| --- | --- |
| Into the test programs, with their sources | `module_registry.*`: taken, listed, unloaded and taken again; every refusal and its message |
| As a shared library, by `badger_add_module(... SHARED)` | `module_shared.*` in `tb_tests`, which has the shared runtime: loaded by name and by path, unloaded and loaded again; a duplicate; a library that is no module. `module_runtime.*` in `tb_internal_tests`, which has a runtime of its own: refused |
| As a static library on the static runtime, by `badger_add_module(... STATIC)` | `consumers.static_module`: a program that links it and `badger_static`, and nothing else |

## Threading

A registry is externally synchronized: one thread uses it at a time, and a
module's `load` and `unload` run on the thread that called it.
`tb_module_runtime()` and the names are thread-safe.

## Not done yet

- Ruby libraries by `badger get`: #499.
- Modules built against an installed SDK, and `badger_fetch_module()`, are
  not yet checked by a test: #616.
- A Ruby surface, and Ruby classes a module defines in C: #615.
- Removing a GUI's kinds and looks, for a module that adds them and is
  reloaded: #617.
