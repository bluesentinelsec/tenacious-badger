# Native modules

A native module is C code that extends the runtime: a kind of widget, a
look, an application profile, a component and its behavior, a file format,
a command, Ruby classes defined in C, a binding to a device. It describes itself with one descriptor,
and a program takes it in either of two ways from the same source: linked
in at build time, or loaded while the program runs. The interface is
`badger/module.h`, its code is `src/module/`, and its CMake functions are
in `cmake/BadgerModule.cmake`. Decision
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

static bool weather_unload(tb_module_host *host, char *error, size_t capacity)
{
    if (tb_gui_unregister_look(host->gui, weather_look.name) == TB_GUI_REGISTRY_IN_USE)
    {
        tb_fmt_buffer(error, capacity, "the GUI is drawn by its look: set another first");
        return false;
    }
    return true;
}

TB_MODULE_DEFINE(weather, "github.com/someone/weather", "1.2.0", weather_load, weather_unload)
```

`TB_MODULE_DEFINE` writes the descriptor and the function that returns it:
`tb_module_weather()` where the module is linked in, and the exported
`tb_module_entry()` where it is a shared library. Which it is, the build
says, not the source.

A whole one is [`examples/module`](../examples/module): `kit.c` adds one
entry to each registry below, and `main.c` is the program that takes it.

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
- **A module adds only through registries**, and edits no list. Its host
  lends them ([the registries](#the-registries-a-module-may-extend)), each
  one optional. A module that needs a registry it was not lent refuses to
  load, and says which.
- **A module that refuses leaves nothing behind.** `load` returns false
  with a reason, and the module is not kept. A load that fails at its third
  entry takes the first two away again, and only those: an entry of the
  same name that was the program's own stays the program's.
- **A module removes what it added**, in `unload`, from every registry it
  added to, so that no registry points into code that is gone, and so that
  it can be loaded again ([reloading](#reloading)).
- **A module that is still in use refuses to unload.** Where the host still
  uses something of the module's (a widget of its kind exists, the GUI is
  drawn by its look, a scene runs its behavior), `unload` returns false
  with a reason, having removed nothing, and the module stays loaded as it
  was. It asks about what can refuse before it removes anything.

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
| `TB_MODULE_NOT_FOUND` | No module of the name is in the registry |
| `TB_MODULE_BUSY` | Its `unload` returned false: the host still uses what it added |

`TB_ABI_VERSION` is 4. It grew to 4 when structures of the renderer, the
engine's settings, materials and animations gained fields, to 3 when the
host began to lend Ruby's native libraries, and to 2 when it began to lend
the data model, the scenes and the commands, and `unload` began to answer: a
module built for an earlier one would read structures of another shape, so it
is refused before either of its functions is called, and told to be built
again.

## The registries a module may extend

A host lends its registries in `tb_module_host`. Each member is NULL where
the program has none.

| What a module adds | The host lends | How it is added | How it is removed | Refused while |
| --- | --- | --- | --- | --- |
| An application profile | `profiles`, a `tb_app_profiles` | `tb_app_profiles_add()` | `tb_app_profiles_remove()` | |
| A type or a component type | `data`, a `tb_data_registry` | `tb_data_define_type()`, `tb_data_add_field()` | `tb_data_remove_type()` | |
| A file format and its migrations: a serializer | `data` | `tb_data_define_format()`, `tb_data_add_migration()` | `tb_data_remove_format()`, which takes its migrations with it | |
| A behavior, which serves a component type on the scenes that run | `scenes`, a `tb_scene_stack` | `tb_scene_stack_add_behavior()` | `tb_scene_stack_remove_behavior()` | A scene on the stack runs it (`TB_SCENE_IN_USE`) |
| A command of the program's command line | `commands`, a `tb_command_registry` | `tb_command_register()` | `tb_command_unregister()` | |
| A native library of Ruby: classes defined in C, which a script requires by name | `ruby`, a `tb_script_libraries` | `tb_script_libraries_add()` | `tb_script_libraries_remove()` | A script state that required it is not destroyed (`TB_SCRIPT_IN_USE`); `tb_script_libraries_users()` asks |
| A kind of widget | `gui`, a `tb_gui` | `tb_gui_register_class()` | `tb_gui_unregister_class()` | A widget of the kind exists (`TB_GUI_REGISTRY_IN_USE`); `tb_gui_class_widget_count()` asks |
| A look | `gui` | `tb_gui_register_look()` | `tb_gui_unregister_look()` | The GUI is drawn by it (`TB_GUI_REGISTRY_IN_USE`); `tb_gui_look_of()` asks |
| A command a layout file names | `gui` | `tb_gui_register_command()` | `tb_gui_unregister_command()` | |
| Anything of the program's own | `user` | As the program says | As the program says | |

- **Every removal is a primitive.** It takes one entry out and reports. It
  destroys no widget, stops no scene and chooses no other look: whoever
  made them does that first.
- **A document goes before its type or its format.** The data model keeps
  no count of the documents of a type, so a host destroys them before it
  unloads a module that defined the type. A scene on the stack is counted,
  since it runs the module's behavior.
- **A registry that is the process's own needs no lending.** A module
  registers a conversion of its own with `tb_fmt_register()` and removes it
  by registering NULL; it adds a handler to a log it is given with
  `tb_log_add_handler()` and takes it out with `tb_log_remove_handler()`.
- **Two registries cannot give back what they are given yet**: a
  version-control backend (`tb_vcs_register()`) and a setting
  (`tb_settings_add()`). A host lends neither, and a module that reaches
  one through `user` stays loaded (#670).
- **There is no registry of importers or decoders.** A serializer is a
  format of the data model. An image is decoded by the engine's three
  formats, a sound by one and a font by one, chosen in the decoder's own
  code (#671).

## Ruby classes defined in C

A module gives Ruby its classes by defining them in C, so that a Ruby
author calls them and never writes a C signature (decision
[0036](decisions/0036-packages.md)). It adds a native library to the
registry its host lends it, `ruby`: a name, and the function that defines
its classes in a state. A script requires the library by that name, which
runs the function once in that state:

```c
static tb_script_result weather_define(tb_script *script, void *context)
{
    tb_script_result result = tb_script_define_error(script, "Weather::Error");
    if (result != TB_SCRIPT_OK)
    {
        return result;
    }
    return tb_script_define_class(script, &station_class); /* Weather::Station */
}

static const tb_script_library weather_ruby = {.name = "github.com/someone/weather",
                                               .define = weather_define};

/* in load */
tb_script_libraries_add(host->ruby, &weather_ruby);

/* in unload, before anything is removed */
if (tb_script_libraries_users(host->ruby, weather_ruby.name) > 0)
{
    tb_fmt_buffer(error, capacity, "a script state required its library: destroy it first");
    return false;
}
tb_script_libraries_remove(host->ruby, weather_ruby.name);
```

```ruby
require("github.com/someone/weather")
station = Weather::Station.new("Seattle")
```

- **The name is the library's import name**: the module's path, or the
  path and the library's name in a package of several
  (`github.com/someone/kit/audio`).
- **The program gives its states the registry** it lends its modules
  (`tb_script_config::libraries`), so that `require` finds what the modules
  added. A state that does not require a library does not have it.
- **What a state defined stays defined**, and its methods are the module's
  code. A module refuses to unload while a state that required its library
  is alive; the program destroys the state first, and the states made after
  a reload define the new code.

How a class, its methods and the C object an instance wraps are defined is
in [scripting](scripting.md#native-libraries-ruby-defined-in-c).
`examples/module` defines `Kit::Dial`.

## The registry

```c
TB_MODULE_DECLARE(weather); /* at file scope: a module that is linked in */

tb_module_registry *modules = tb_module_registry_create(&(tb_module_host){
    .gui = gui, .profiles = profiles, .data = data, .scenes = scenes, .commands = commands,
    .ruby = ruby});
tb_module_error error = TB_MODULE_ERROR_INIT;

/* linked in */
if (tb_module_registry_add(modules, tb_module_weather(), &error) != TB_MODULE_OK)
{
    tb_fmt_print_error("%s\n", error.message);
}

/* loaded, from beside the executable */
tb_module_registry_load(modules, "weather.dll", TB_LIBRARY_SEARCH_APPLICATION, &error);

tb_module_registry_reload(modules, "github.com/someone/weather", &error);
if (tb_module_registry_unload(modules, "github.com/someone/weather", &error) == TB_MODULE_BUSY)
{
    tb_fmt_print_error("%s\n", error.message); /* what the program must let go of first */
}
tb_module_registry_destroy(modules); /* unloads the rest, the last loaded first */
```

A registry is an object of the program's, with the host it lends its
modules. What the host points at outlives the registry: a program destroys
its registry of modules before its GUI and its other registries, since a
module removes what it added from registries that are still there.

- **The primitive layer** is `tb_module_registry_add()`,
  `tb_module_registry_load()` and `tb_module_registry_unload()`: they
  check, call the module, and report. What a program loads, and when, is
  the program's to say.
- **The productivity layer** is `tb_module_registry_reload()`: an unload,
  then an add of the same descriptor or a load of the same file. A program
  that loads from another file, or does something between the two, calls
  the primitives.
- `tb_module_registry_count()`, `_at()`, `_find()` and `_is_dynamic()` read
  it.
- **`tb_module_registry_destroy()` returns how many modules refused to
  unload.** Such a module is left as it is: what it registered stays
  registered, and its library stays loaded for the life of the process,
  since closing it would leave the host's registries pointing at code that
  is gone.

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

**Where it is installed.** A dynamic module ships in the directory of the
executable that loads it, beside the shared `badger` library, and is built
there:

```cmake
set_target_properties(weather PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:game>")
install(TARGETS weather LIBRARY DESTINATION bin)
```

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

Everything loaded can be reloaded, and a module is. The contract:

1. **The host lets go.** It destroys the widgets of the module's kinds,
   sets a look that is not the module's, takes off the scenes that run its
   behaviors, destroys the documents of its types and formats, and destroys
   the script states that required its native library.
2. **The module removes what it added**, in `unload`. Where the host has
   not let go, it refuses and stays, and the registry returns
   `TB_MODULE_BUSY` with what the host must do.
3. **The registry closes its library**, when it was loaded from one. No
   registry holds an address of it by then.
4. **It is taken again**: the same descriptor for a module linked in, and
   the file read again for one loaded, so that a library built anew
   replaces the code that ran. It adds its entries again, and is the last
   in the registry's order.

`tb_module_registry_reload()` is steps 2 to 4. A reload that fails at step
4 leaves the module out of the registry, with the reason.

A module carries no state across a reload: what it added is removed and
added again, and a widget or a document made before is gone with step 1.
Carrying state over through the data model, as principle 9 asks of what is
reloaded, is not done (#672).

## Outside the tree

`examples/module` is built as a project of its own would build a module:
`tools/build_examples.py` copies it out of the checkout and builds it
against the installed SDK alone, so that `badger_add_module()` runs from
the SDK's package, on Windows, macOS and Linux
([examples](examples.md)). Its two programs are the two ways:

| Program | Library | The module |
| --- | --- | --- |
| `module` | `badger_static` | `module_kit_linked`, linked in, taken by `tb_module_registry_add()` |
| `module_shared` | `badger` | `module_kit`, a shared library beside the program, taken by `tb_module_registry_load()` |

## Tests

| Built | Tested by |
| --- | --- |
| A fixture that adds a profile, `tests/module/module_fixture.c`, compiled into the test programs | `module_registry.*`: taken, listed, unloaded, reloaded and taken again; every refusal and its message, the ABI before this one among them; a module still in use that refuses to unload |
| The same fixture as a shared library, by `badger_add_module(... SHARED)` | `module_shared.*` in `tb_tests`, which has the shared runtime: loaded by name and by path, unloaded, reloaded; a duplicate; a library that is no module. `module_runtime.*` in `tb_internal_tests`, which has a runtime of its own: refused |
| The same fixture as a static library on the static runtime, by `badger_add_module(... STATIC)` | `consumers.static_module`: a program that links it and `badger_static`, and nothing else |
| The kit, `examples/module/kit.c`, which adds an entry to each registry, compiled into the test programs | `module_kit.*`: each entry found and used (the profile run, the component's behavior run on a scene, a file migrated and written, the command run, a widget built from a layout file, the GUI drawn by the look, the native library required and called from Ruby); the unload refused while each is in use; every entry gone after it; reloaded twice with nothing left allocated; a host that lends too little; a load that fails midway |
| The kit as a shared library | `module_kit_shared.*` in `tb_tests`: the same checks, loaded |
| The kit and its program, in the tree and against the installed SDK | `examples.module.*`, and `tools/build_examples.py` |
| The removals themselves | `gui_registry.*`, `module_removal.*` |

## Threading

A registry is externally synchronized: one thread uses it at a time, and a
module's `load` and `unload` run on the thread that called it.
`tb_module_runtime()` and the names are thread-safe.

## Not done yet

- Ruby libraries by `badger get`: #499.
- `badger_fetch_module()` is not yet checked by a test: #616.
- What Ruby defined in C cannot do yet (a superclass, optional arguments,
  blocks, values other than nil, booleans, numbers and Strings): #747.
- The rest of a Ruby surface, profiles and applications from a script:
  #615.
- A version-control backend and a setting cannot be removed: #670.
- A registry of importers and decoders: #671.
- State carried across a reload: #672.
