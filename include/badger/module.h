/** @file module.h
 * @brief Native modules: C code that extends the runtime through its
 * registries, linked into a program or loaded while it runs, by one
 * contract.
 *
 * A module is one source, built either way:
 *
 * @code
 * // weather.c: a module that adds a look to the program's GUI
 * #include "badger/gui.h"
 * #include "badger/module.h"
 *
 * static bool weather_load(tb_module_host *host, char *error, size_t capacity)
 * {
 *     (void)error;
 *     (void)capacity;
 *     return host->gui != NULL && tb_gui_register_look(host->gui, &weather_look);
 * }
 *
 * static void weather_unload(tb_module_host *host)
 * {
 *     (void)host; // what it registered goes with the GUI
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
 * - **A module adds only through registries**: kinds of widgets and looks
 *   of the GUI it is lent (badger/gui.h), application profiles
 *   (badger/app.h), and whatever else its host lends it. It edits no list.
 * - **A module removes what it added** in `unload`, where the registry it
 *   added to lets it, so that it can be loaded again.
 * - **A dynamic module shares its host's runtime.** It links the shared
 *   `badger` library and never a copy of its own, so that memory, handles
 *   and registries are one: what the runtime allocates for a module is
 *   freed by the same allocator. A program built on `badger_static` takes
 *   modules statically only. A module built against another copy of the
 *   runtime is refused, since its #tb_module::runtime is not the host's.
 * - **A module of another ABI version is refused.** #TB_MODULE_ABI grows
 *   when a module built before could no longer be loaded soundly.
 * - **Nothing is searched for.** A dynamic module is loaded from the
 *   application's directory, by its file name, or from one absolute path:
 *   never from the system's libraries, the working directory, or a search
 *   path (badger/library.h).
 *
 * The registry is both layers at once, small as it is: adding and loading
 * are primitives, which report and decide nothing; what a program loads,
 * and when, is the program's to say.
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
#include "badger/library.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct tb_gui;
struct tb_app_profiles;

/** @brief The version of the contract between a module and its host. A
 * registry refuses a module built for another. */
#define TB_MODULE_ABI 1u

/** @brief The symbol a dynamic module exports: a function that returns its
 * descriptor, of the type #tb_module_entry_function. */
#define TB_MODULE_ENTRY "tb_module_entry"

/**
 * @brief What a module may reach: what the program lends it. Each member
 * is optional, and a module that needs one it was not lent says so from
 * its `load`.
 */
typedef struct tb_module_host
{
    void *user;                       /**< The program's own, for modules written for it. */
    struct tb_gui *gui;               /**< A GUI to register kinds of widgets and looks with. */
    struct tb_app_profiles *profiles; /**< A registry of application profiles. */
} tb_module_host;

/** @brief A module's descriptor. Written by #TB_MODULE_DEFINE; static, and
 * valid while the module is linked or loaded. */
typedef struct tb_module
{
    uint32_t abi; /**< #TB_MODULE_ABI, as the module was built. */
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
    /** Remove what `load` added. Optional. */
    void (*unload)(tb_module_host *host);
} tb_module;

/** @brief The type of a dynamic module's entry, #TB_MODULE_ENTRY. */
typedef const tb_module *tb_module_entry_function(void);

/**
 * @brief An address that names this copy of the runtime: the same from
 * everything that shares it, and another from a second copy linked into the
 * same process.
 * @par Threading Thread-safe.
 */
TB_API const void *tb_module_runtime(void);

/**
 * @brief Declare a module linked into the program, so that its descriptor
 * is had by name: `tb_module_<identifier>()`.
 */
#define TB_MODULE_DECLARE(identifier) const tb_module *tb_module_##identifier(void)

/** @brief The name of a module's entry: `tb_module_entry` where the module
 * is built as a shared library, which `badger_add_module(... SHARED)` says
 * by defining `TB_MODULE_SHARED`; `tb_module_<identifier>` where it is
 * linked into its program. */
#if defined(TB_MODULE_SHARED)
#define TB_MODULE_ENTRY_NAME(identifier) tb_module_entry
#define TB_MODULE_ENTRY_LINKAGE TB_EXPORT
#else
#define TB_MODULE_ENTRY_NAME(identifier) tb_module_##identifier
#define TB_MODULE_ENTRY_LINKAGE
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
        TB_MODULE_ABI,   (module_name),    (module_version), tb_module_##identifier##_runtime,     \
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
    TB_MODULE_ABI_MISMATCH,     /**< The module was built for another #TB_MODULE_ABI. */
    TB_MODULE_RUNTIME_MISMATCH, /**< The module was built against another copy of the runtime. */
    TB_MODULE_DUPLICATE,        /**< A module of its name is in the registry. */
    TB_MODULE_REFUSED,          /**< Its `load` returned false. */
    TB_MODULE_UNAVAILABLE,      /**< Its shared library could not be loaded. */
    TB_MODULE_ENTRY_MISSING,    /**< Its shared library does not export #TB_MODULE_ENTRY. */
    TB_MODULE_NOT_FOUND         /**< No module of the name is in the registry. */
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
 * @return The registry; never NULL.
 */
TB_API tb_module_registry *tb_module_registry_create(const tb_module_host *host);

/** @brief Unload every module, the last loaded first, and release the
 * registry. NULL is ignored. */
TB_API void tb_module_registry_destroy(tb_module_registry *registry);

/**
 * @brief Take a module linked into the program: check its descriptor, and
 * call its `load`.
 * @param module Its descriptor, as `tb_module_<identifier>()` returns it;
 * required, and it outlives its place in the registry.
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
 * @param name The library: its file name, for
 * #TB_LIBRARY_SEARCH_APPLICATION, beside the executable; or an absolute
 * path, for #TB_LIBRARY_SEARCH_PATH. Required.
 * @param search One of those two. #TB_LIBRARY_SEARCH_SYSTEM is refused: a
 * module is the program's, not the system's.
 * @param[out] error Optional; says why on failure.
 * @return #TB_MODULE_OK; #TB_MODULE_UNAVAILABLE or
 * #TB_MODULE_ENTRY_MISSING for the library; or what
 * tb_module_registry_add() returns.
 */
TB_API tb_module_result tb_module_registry_load(tb_module_registry *registry, const char *name,
                                                tb_library_search search, tb_module_error *error);

/**
 * @brief Unload a module by its name: call its `unload`, and close its
 * library when it was loaded from one. It may then be added or loaded
 * again.
 * @return #TB_MODULE_OK, or #TB_MODULE_NOT_FOUND.
 */
TB_API tb_module_result tb_module_registry_unload(tb_module_registry *registry, const char *name);

/** @brief How many modules the registry holds. */
TB_API size_t tb_module_registry_count(const tb_module_registry *registry);

/** @brief A module, by index, in the order they were taken.
 * @return NULL past the end. */
TB_API const tb_module *tb_module_registry_at(const tb_module_registry *registry, size_t index);

/** @brief A module, by name. @param name Required.
 * @return NULL when none has it. */
TB_API const tb_module *tb_module_registry_find(const tb_module_registry *registry,
                                                const char *name);

/** @brief Whether a module was loaded from a shared library, and not linked
 * in. @return false too when no module has the name. */
TB_API bool tb_module_registry_is_dynamic(const tb_module_registry *registry, const char *name);

/** @brief Name a result, for a message: "built for another ABI"; "unknown
 * result" for another value. @par Threading Thread-safe. */
TB_API const char *tb_module_result_name(tb_module_result result);

#endif
