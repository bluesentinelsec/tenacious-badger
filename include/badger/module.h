/** @file module.h
 * @brief Native modules: C code that extends the runtime through its
 * registries, linked into a program or loaded while it runs, by one
 * contract.
 *
 * A module is one source, built either way:
 *
 * @code
 * // weather.c: a module that adds a look to the program's GUI
 * #include "badger/fmt.h"
 * #include "badger/gui.h"
 * #include "badger/module.h"
 *
 * static bool weather_load(tb_module_host *host, char *error, size_t capacity)
 * {
 *     if (host->gui == NULL)
 *     {
 *         tb_fmt_buffer(error, capacity, "it adds a look, and was lent no GUI");
 *         return false;
 *     }
 *     return tb_gui_register_look(host->gui, &weather_look);
 * }
 *
 * static bool weather_unload(tb_module_host *host, char *error, size_t capacity)
 * {
 *     if (tb_gui_unregister_look(host->gui, weather_look.name) == TB_GUI_REGISTRY_IN_USE)
 *     {
 *         tb_fmt_buffer(error, capacity, "the GUI is drawn by its look: set another first");
 *         return false;
 *     }
 *     return true;
 * }
 *
 * TB_MODULE_DEFINE(weather, "github.com/someone/weather", "1.2.0", weather_load, weather_unload)
 * @endcode
 *
 * @code
 * // the program
 * tb_module_registry *modules = tb_module_registry_create(&(tb_module_host){.gui = gui});
 * tb_module_error error = TB_MODULE_ERROR_INIT;
 *
 * // linked in: built with badger_add_module(... STATIC)
 * TB_MODULE_DECLARE(weather);
 * tb_module_registry_add(modules, tb_module_weather(), &error);
 *
 * // or loaded: built with badger_add_module(... SHARED), beside the executable
 * tb_module_registry_load(modules, "weather.dll", TB_LIBRARY_SEARCH_APPLICATION, &error);
 * @endcode
 *
 * **The contract** is the same both ways (decision 0033):
 *
 * - **One descriptor** (#tb_module): the ABI version it was built for, its
 *   name, its version, the runtime it was built against, and two
 *   functions. #TB_MODULE_DEFINE writes it.
 * - **A module adds only through registries**, each lent by its host
 *   (#tb_module_host): kinds of widgets and looks of a GUI (badger/gui.h),
 *   application profiles (badger/app.h), types, components, formats and
 *   migrations of the data model (badger/data.h), behaviors of the scenes
 *   that run (badger/scene.h), commands of the program's command line
 *   (badger/command.h), and native libraries of Ruby, classes defined in C
 *   that a script requires by name (badger/script.h). It edits no list. A module that needs a
 * registry it was not lent refuses to load, and says which.
 * - **A module removes what it added** in `unload`, so that it can be
 *   loaded again, and so that no registry points into a library that is
 *   gone. Where the host still uses what it added (a widget of its kind
 *   exists), it refuses, removes nothing, and stays loaded.
 * - **A dynamic module shares its host's runtime.** It links the shared
 *   `badger` library and never a copy of its own, so that memory, handles
 *   and registries are one: what the runtime allocates for a module is
 *   freed by the same allocator. A program built on `badger_static` takes
 *   modules statically only. A module built against another copy of the
 *   runtime is refused, since its #tb_module::runtime is not the host's.
 * - **A module of another ABI version is refused.** #TB_ABI_VERSION
 *   (badger/runtime.h) grows when a module built before could no longer be
 *   loaded soundly. It is the library's one ABI version: a module has none
 *   of its own.
 * - **Nothing is searched for.** A dynamic module is loaded from the
 *   application's directory, by its file name, or from one absolute path:
 *   never from the system's libraries, the working directory, or a search
 *   path (badger/library.h).
 *
 * **The two layers.** The primitive layer is the registry's
 * tb_module_registry_add(), tb_module_registry_load() and
 * tb_module_registry_unload(), which check, call and report, and decide
 * nothing: what a program loads, and when, is the program's to say. The
 * productivity layer is tb_module_registry_reload(), which is those two
 * calls made in order for a module the registry holds.
 *
 * See docs/modules.md, and `cmake/BadgerModule.cmake` for
 * `badger_add_module()` and `badger_fetch_module()`.
 *
 * @par Threading
 * A registry is externally synchronized: one thread uses it at a time, and
 * a module's `load` and `unload` run on the thread that called the
 * registry. tb_module_runtime() and the names are thread-safe.
 */
#ifndef TB_MODULE_H
#define TB_MODULE_H

#include "badger/api.h"
#include "badger/language.h"
#include "badger/library.h"
#include "badger/runtime.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct tb_gui;
struct tb_app_profiles;
struct tb_data_registry;
struct tb_scene_stack;
struct tb_command_registry;
struct tb_script_libraries;

/** @brief The symbol a dynamic module exports: a function that returns its
 * descriptor, of the type #tb_module_entry_function. */
#define TB_MODULE_ENTRY "tb_module_entry"

/**
 * @brief What a module may reach: the registries the program lends it.
 * Each member is optional, NULL where the program has none, and a module
 * that needs one it was not lent says so from its `load`. What each points
 * at is the program's, and outlives the module's place in the registry.
 */
typedef struct tb_module_host
{
    void *user; /**< The program's own, for modules written for it. */
    /** A GUI: kinds of widgets (tb_gui_register_class()), looks
     * (tb_gui_register_look()) and named commands
     * (tb_gui_register_command()). */
    struct tb_gui *gui;
    /** Application profiles (tb_app_profiles_add()). */
    struct tb_app_profiles *profiles;
    /** The data model: types and components (tb_data_define_type()), file
     * formats and their migrations (tb_data_define_format(),
     * tb_data_add_migration()). */
    struct tb_data_registry *data;
    /** The scenes that run: behaviors, which serve a component type
     * (tb_scene_stack_add_behavior()). */
    struct tb_scene_stack *scenes;
    /** The commands of the program's command line (tb_command_register()). */
    struct tb_command_registry *commands;
    /** Ruby: native libraries, each a name a script requires and the
     * function that defines its classes in C (tb_script_libraries_add(),
     * badger/script.h). */
    struct tb_script_libraries *ruby;
} tb_module_host;

/** @brief A module's descriptor. Written by #TB_MODULE_DEFINE; static, and
 * valid while the module is linked or loaded. */
typedef struct tb_module
{
    uint32_t abi; /**< #TB_ABI_VERSION, as the module was built. */
    /** Its name, unique in a registry: its module path
     * ("github.com/someone/weather") or a short name. Required. */
    const char *name;
    const char *version; /**< Its own, a semantic version: "1.2.0". Required. */
    /** The runtime it was built against: what tb_module_runtime() returns
     * where the module is. Required. */
    const void *(*runtime)(void);
    /** Register what the module adds. False refuses the load, with why in
     * `error`, terminated; the module must then have left nothing behind.
     * Required. */
    bool (*load)(tb_module_host *host, char *error, size_t capacity);
    /** Remove what `load` added, from every registry it added to. False
     * refuses, with why in `error`, terminated, where the host still uses
     * something of the module's, as a widget of a kind of its; the module
     * must then have removed nothing, and it stays loaded. NULL for a
     * module with nothing to remove. */
    bool (*unload)(tb_module_host *host, char *error, size_t capacity);
} tb_module;

/** @brief The type of a dynamic module's entry, #TB_MODULE_ENTRY. */
typedef const tb_module *tb_module_entry_function(void);

/**
 * @brief An address that names this copy of the runtime: the same from
 * everything that shares it, and another from a second copy linked into the
 * same process.
 * @return The address of an object with static storage duration, the same for the life of the
 * process: to compare, never to read. Never NULL.
 * @par Threading Thread-safe.
 */
TB_API const void *tb_module_runtime(void);

/**
 * @brief Declare a module linked into the program, so that its descriptor
 * is had by name: `tb_module_<identifier>()`. The module and the program may each be in
 * C or in C++. It is written at file scope.
 */
#define TB_MODULE_DECLARE(identifier) TB_EXTERN_C const tb_module *tb_module_##identifier(void)

/** @brief The name of a module's entry: `tb_module_entry` where the module
 * is built as a shared library, which `badger_add_module(... SHARED)` says
 * by defining `TB_MODULE_SHARED`; `tb_module_<identifier>` where it is
 * linked into its program. */
#if defined(TB_MODULE_SHARED)
#define TB_MODULE_ENTRY_NAME(identifier) tb_module_entry
#define TB_MODULE_ENTRY_LINKAGE TB_EXPORT
#else
#define TB_MODULE_ENTRY_NAME(identifier) tb_module_##identifier
#define TB_MODULE_ENTRY_LINKAGE TB_EXTERN_C
#endif

/**
 * @brief Define a module: its descriptor, and the entry that returns it.
 * One source builds both ways.
 * @param identifier A C identifier, the module's name where it is linked
 * in: `tb_module_<identifier>()`.
 * @param module_name Its name, a string.
 * @param module_version Its semantic version, a string.
 * @param load_function Its `load`.
 * @param unload_function Its `unload`, or NULL.
 */
#define TB_MODULE_DEFINE(identifier, module_name, module_version, load_function, unload_function)  \
    static const void *tb_module_##identifier##_runtime(void)                                      \
    {                                                                                              \
        return tb_module_runtime();                                                                \
    }                                                                                              \
    static const tb_module tb_module_##identifier##_descriptor = {                                 \
        TB_ABI_VERSION,  (module_name),    (module_version), tb_module_##identifier##_runtime,     \
        (load_function), (unload_function)};                                                       \
    TB_MODULE_ENTRY_LINKAGE const tb_module *TB_MODULE_ENTRY_NAME(identifier)(void);               \
    TB_MODULE_ENTRY_LINKAGE const tb_module *TB_MODULE_ENTRY_NAME(identifier)(void)                \
    {                                                                                              \
        return &tb_module_##identifier##_descriptor;                                               \
    }

/** @brief What a call of a registry came to. */
typedef enum tb_module_result
{
    TB_MODULE_OK, /**< Done. */
    /** The descriptor is not one: no name, a version that is not a semantic
     * version, no runtime or no `load`; or a search that is not the
     * application's directory or a path. */
    TB_MODULE_INVALID,
    TB_MODULE_ABI_MISMATCH,     /**< The module was built for another #TB_ABI_VERSION. */
    TB_MODULE_RUNTIME_MISMATCH, /**< The module was built against another copy of the runtime. */
    TB_MODULE_DUPLICATE,        /**< A module of its name is in the registry. */
    TB_MODULE_REFUSED,          /**< Its `load` returned false. */
    TB_MODULE_UNAVAILABLE,      /**< Its shared library could not be loaded. */
    TB_MODULE_ENTRY_MISSING,    /**< Its shared library does not export #TB_MODULE_ENTRY. */
    TB_MODULE_NOT_FOUND,        /**< No module of the name is in the registry. */
    /** Its `unload` returned false: the host still uses what it added. It
     * stays loaded, as it was. */
    TB_MODULE_BUSY
} tb_module_result;

/** @brief Bytes of an error's message, its NUL included. */
#define TB_MODULE_MESSAGE_CAPACITY 768

/** @brief Why a call did not succeed. */
typedef struct tb_module_error
{
    tb_module_result result; /**< As the call returned. */
    /** What went wrong, in UTF-8, terminated, naming the module: "weather:
     * built for module ABI 2, and this runtime's is 1". Empty on success. */
    char message[TB_MODULE_MESSAGE_CAPACITY];
} tb_module_error;

/** @brief An error before a call. */
#define TB_MODULE_ERROR_INIT {TB_MODULE_OK, {0}}

/** @brief A registry of modules. Created by tb_module_registry_create();
 * owned by the caller; released by tb_module_registry_destroy(). */
typedef struct tb_module_registry tb_module_registry;

/**
 * @brief Make an empty registry.
 * @param host What its modules are lent; copied. NULL lends nothing. What
 * it points at outlives the registry.
 * @return The registry, for tb_module_registry_destroy(); never NULL.
 */
TB_API tb_module_registry *tb_module_registry_create(const tb_module_host *host);

/**
 * @brief Unload every module, the last loaded first, and release the
 * registry.
 *
 * A module that refuses to unload is left as it is: what it registered
 * stays registered, and its library stays loaded for the life of the
 * process, since closing it would leave the host's registries pointing at
 * code that is gone. Unload such a module first
 * (tb_module_registry_unload()) to learn why it refuses.
 * @param registry A registry, or NULL to do nothing. What its host lends
 * is still alive.
 * @return How many modules refused to unload; 0 when every one went.
 */
TB_API size_t tb_module_registry_destroy(tb_module_registry *registry);

/**
 * @brief Take a module linked into the program: check its descriptor, and
 * call its `load`.
 * @param registry Required.
 * @param module Its descriptor, as `tb_module_<identifier>()` returns it; it outlives its place
 * in the registry. NULL, as a module's entry may give, is refused as #TB_MODULE_INVALID, as a
 * descriptor without a name is.
 * @param[out] error Optional; says why on failure.
 * @return #TB_MODULE_OK, or #TB_MODULE_INVALID, #TB_MODULE_ABI_MISMATCH,
 * #TB_MODULE_RUNTIME_MISMATCH, #TB_MODULE_DUPLICATE or #TB_MODULE_REFUSED,
 * with the registry as it was.
 */
TB_API tb_module_result tb_module_registry_add(tb_module_registry *registry,
                                               const tb_module *module, tb_module_error *error);

/**
 * @brief Load a module from a shared library, and take it as
 * tb_module_registry_add() does. On any failure the library is closed.
 * @param registry Required.
 * @param name The library: its file name, for
 * #TB_LIBRARY_SEARCH_APPLICATION, beside the executable; or an absolute
 * path, for #TB_LIBRARY_SEARCH_PATH. Required.
 * @param search One of those two. #TB_LIBRARY_SEARCH_SYSTEM is refused: a
 * module is the program's, not the system's.
 * @param[out] error Optional; says why on failure.
 * @return #TB_MODULE_OK; #TB_MODULE_INVALID for a `search` that is refused,
 * before any library is opened; #TB_MODULE_UNAVAILABLE or
 * #TB_MODULE_ENTRY_MISSING for the library; or what
 * tb_module_registry_add() returns.
 */
TB_API tb_module_result tb_module_registry_load(tb_module_registry *registry, const char *name,
                                                tb_library_search search, tb_module_error *error);

/**
 * @brief Unload a module by its name: call its `unload`, and close its
 * library when it was loaded from one. It may then be added or loaded
 * again. A primitive; tb_module_registry_reload() is its counterpart.
 * @param registry Required.
 * @param name Required; the module's name. It may be the descriptor's own
 * string, which is not read once the library is closed.
 * @param[out] error Optional; says why on failure.
 * @return #TB_MODULE_OK; #TB_MODULE_NOT_FOUND; or #TB_MODULE_BUSY when the
 * module's `unload` refused, with the module, its library and the registry
 * as they were.
 */
TB_API tb_module_result tb_module_registry_unload(tb_module_registry *registry, const char *name,
                                                  tb_module_error *error);

/**
 * @brief Unload a module and take it again from where it came: the same
 * descriptor for one linked in, and the same file, read again, for one
 * loaded from a shared library, so that a file built anew replaces the code
 * that ran. The productivity layer, made of tb_module_registry_unload()
 * and tb_module_registry_add() or tb_module_registry_load(), which a
 * program calls itself to load from another file or to do something
 * between the two.
 *
 * The module carries nothing over: it removes what it added, and adds it
 * again. It is taken last in the registry's order.
 * @param registry Required. @param name Required; the module's name.
 * @param[out] error Optional; says why on failure.
 * @return #TB_MODULE_OK; #TB_MODULE_NOT_FOUND, or #TB_MODULE_BUSY, with the
 * registry as it was; or what taking it again returned, with the module no
 * longer in the registry.
 */
TB_API tb_module_result tb_module_registry_reload(tb_module_registry *registry, const char *name,
                                                  tb_module_error *error);

/** @brief How many modules the registry holds.
 * @param registry Required.
 * @return The count; an index less than it names a module for tb_module_registry_at(). */
TB_API size_t tb_module_registry_count(const tb_module_registry *registry);

/** @brief A module, by index, in the order they were taken.
 * @param registry Required.
 * @param index From 0, the first taken.
 * @return The module's descriptor, borrowed: it is the module's own, valid while the module is in
 * the registry, and one loaded from a shared library goes with the library when the module is
 * unloaded. NULL past the end. */
TB_API const tb_module *tb_module_registry_at(const tb_module_registry *registry, size_t index);

/** @brief A module, by name.
 * @param registry Required.
 * @param name Required.
 * @return The module's descriptor, borrowed as tb_module_registry_at() gives it. NULL when none
 * has the name. */
TB_API const tb_module *tb_module_registry_find(const tb_module_registry *registry,
                                                const char *name);

/** @brief Whether a module was loaded from a shared library, and not linked
 * in.
 * @param registry Required.
 * @param name Required; the module's name.
 * @return false too when no module has the name. */
TB_API bool tb_module_registry_is_dynamic(const tb_module_registry *registry, const char *name);

/** @brief Name a result, for a message: "built for another ABI"; "unknown
 * result" for another value.
 * @param result Any value.
 * @return A string with static storage duration; "unknown result" for no result. Never NULL.
 * @par Threading Thread-safe. */
TB_API const char *tb_module_result_name(tb_module_result result);

#endif
