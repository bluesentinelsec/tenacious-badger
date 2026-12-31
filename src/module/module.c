/* Native modules: a registry of them, each taken by its descriptor whether
 * it is linked into the program or loaded from a shared library. The
 * registry checks, calls, and reports; what is loaded, and when, is the
 * program's to say. */
#include "badger/module.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/semver.h"
#include "badger/str.h"

#include <stddef.h>

/* What stands for a module's name in a message when it has none. */
#define TB_MODULE_UNNAMED "a module"

/* A module in a registry: its descriptor, and where it came from. */
typedef struct tb_module_entry
{
    const tb_module *module;
    tb_library *library; /* NULL for one linked in */
    /* What its library was opened by, to open it again; owned, and NULL
     * for one linked in. */
    char *file;
    tb_library_search search;
} tb_module_entry;

struct tb_module_registry
{
    tb_module_host host;
    tb_module_entry *entries;
    size_t count;
    size_t capacity;
};

/* The address of this is this copy of the runtime's name: a second copy
 * linked into the process has another. */
static const char tb_module_runtime_identity = 0;

const void *tb_module_runtime(void)
{
    return &tb_module_runtime_identity;
}

const char *tb_module_result_name(tb_module_result result)
{
    switch (result)
    {
    case TB_MODULE_OK:
        return "ok";
    case TB_MODULE_INVALID:
        return "not a module";
    case TB_MODULE_ABI_MISMATCH:
        return "built for another ABI";
    case TB_MODULE_RUNTIME_MISMATCH:
        return "built against another runtime";
    case TB_MODULE_DUPLICATE:
        return "already in the registry";
    case TB_MODULE_REFUSED:
        return "refused to load";
    case TB_MODULE_UNAVAILABLE:
        return "library not loaded";
    case TB_MODULE_ENTRY_MISSING:
        return "entry missing";
    case TB_MODULE_NOT_FOUND:
        return "not in the registry";
    case TB_MODULE_BUSY:
        return "refused to unload";
    }
    return "unknown result";
}

/* Record why a call failed, and return the result. */
static tb_module_result tb_module_fail(tb_module_error *error, tb_module_result result,
                                       const char *name, const char *why)
{
    if (error != NULL)
    {
        error->result = result;
        (void)tb_fmt_buffer(error->message, sizeof(error->message), "%s: %s",
                            name != NULL ? name : TB_MODULE_UNNAMED, why);
    }
    return result;
}

static void tb_module_succeed(tb_module_error *error)
{
    if (error != NULL)
    {
        error->result = TB_MODULE_OK;
        error->message[0] = '\0';
    }
}

tb_module_registry *tb_module_registry_create(const tb_module_host *host)
{
    tb_module_registry *const registry = (tb_module_registry *)tb_calloc(1, sizeof(*registry));

    if (host != NULL)
    {
        registry->host = *host;
    }
    return registry;
}

/* A module's place in a registry, by its name; the count when none has it. */
static size_t tb_module_index(const tb_module_registry *registry, const char *name)
{
    for (size_t index = 0; index < registry->count; index++)
    {
        if (tb_str_equal(registry->entries[index].module->name, name))
        {
            return index;
        }
    }
    return registry->count;
}

/* Ask the module at an index to remove what it added. False, with why,
 * when it refuses: nothing of it or of the registry has changed. */
static bool tb_module_ask_to_unload(tb_module_registry *registry, size_t index,
                                    tb_module_error *error)
{
    const tb_module *const module = registry->entries[index].module;
    char why[TB_MODULE_MESSAGE_CAPACITY / 2] = {0};

    if (module->unload == NULL || module->unload(&registry->host, why, sizeof(why)))
    {
        return true;
    }
    why[sizeof(why) - 1] = '\0';
    (void)tb_module_fail(error, TB_MODULE_BUSY, module->name,
                         why[0] != '\0' ? why : "its unload function refused, and did not say why");
    return false;
}

/* Take the module at an index out, once it has unloaded, and close its
 * library. The others keep their order. */
static void tb_module_drop(tb_module_registry *registry, size_t index)
{
    const tb_module_entry entry = registry->entries[index];

    for (size_t at = index; at + 1 < registry->count; at++)
    {
        registry->entries[at] = registry->entries[at + 1];
    }
    registry->count--;
    /* Its descriptor is the library's: nothing reads it from here on. */
    tb_library_close(entry.library);
    tb_str_free(NULL, entry.file);
}

size_t tb_module_registry_destroy(tb_module_registry *registry)
{
    size_t refused = 0;

    if (registry == NULL)
    {
        return 0;
    }
    while (registry->count > 0)
    {
        const size_t last = registry->count - 1;

        if (tb_module_ask_to_unload(registry, last, NULL))
        {
            tb_module_drop(registry, last);
            continue;
        }
        /* What it registered still points into it: its library is left
         * loaded, and only the registry's own record of it goes. */
        refused++;
        tb_str_free(NULL, registry->entries[last].file);
        registry->count--;
    }
    tb_free(registry->entries);
    tb_free(registry);
    return refused;
}

/* Whether a descriptor may be taken; why not, otherwise. */
static tb_module_result tb_module_check(const tb_module_registry *registry, const tb_module *module,
                                        tb_module_error *error)
{
    char why[TB_MODULE_MESSAGE_CAPACITY / 2] = {0};

    if (module == NULL || module->name == NULL || module->name[0] == '\0')
    {
        return tb_module_fail(error, TB_MODULE_INVALID, NULL, "its descriptor has no name");
    }
    if (module->abi != TB_ABI_VERSION)
    {
        (void)tb_fmt_buffer(why, sizeof(why),
                            "built for module ABI %u, and this runtime's is %u: build it again "
                            "against this runtime",
                            (unsigned)module->abi, (unsigned)TB_ABI_VERSION);
        return tb_module_fail(error, TB_MODULE_ABI_MISMATCH, module->name, why);
    }
    if (module->version == NULL || !tb_semver_is_valid(module->version))
    {
        return tb_module_fail(error, TB_MODULE_INVALID, module->name,
                              "its version is not a semantic version, as 1.2.0 is");
    }
    if (module->runtime == NULL || module->load == NULL)
    {
        return tb_module_fail(error, TB_MODULE_INVALID, module->name,
                              "its descriptor has no runtime or no load function");
    }
    if (module->runtime() != tb_module_runtime())
    {
        return tb_module_fail(error, TB_MODULE_RUNTIME_MISMATCH, module->name,
                              "built against another copy of the runtime: a module loaded while "
                              "the program runs links the shared badger library, and a program "
                              "on the static library links its modules in");
    }
    if (tb_module_index(registry, module->name) != registry->count)
    {
        return tb_module_fail(error, TB_MODULE_DUPLICATE, module->name,
                              "a module of this name is in the registry already");
    }
    return TB_MODULE_OK;
}

/* Check a module, call its load, and keep it, with where it came from. On
 * failure nothing is kept, and the library is the caller's to close. */
static tb_module_result tb_module_take(tb_module_registry *registry, const tb_module *module,
                                       tb_library *library, const char *file,
                                       tb_library_search search, tb_module_error *error)
{
    char why[TB_MODULE_MESSAGE_CAPACITY / 2] = {0};
    const tb_module_result checked = tb_module_check(registry, module, error);

    if (checked != TB_MODULE_OK)
    {
        return checked;
    }
    if (!module->load(&registry->host, why, sizeof(why)))
    {
        why[sizeof(why) - 1] = '\0';
        return tb_module_fail(error, TB_MODULE_REFUSED, module->name,
                              why[0] != '\0' ? why
                                             : "its load function refused, and did not say "
                                               "why");
    }
    if (registry->count == registry->capacity)
    {
        registry->capacity = registry->capacity > 0 ? registry->capacity * 2 : 8;
        registry->entries = (tb_module_entry *)tb_realloc(
            registry->entries, registry->capacity * sizeof(*registry->entries));
    }
    registry->entries[registry->count] = TB_LITERAL(tb_module_entry){
        .module = module,
        .library = library,
        .file = file != NULL ? tb_str_dup(NULL, file) : NULL,
        .search = search,
    };
    registry->count++;
    tb_module_succeed(error);
    return TB_MODULE_OK;
}

tb_module_result tb_module_registry_add(tb_module_registry *registry, const tb_module *module,
                                        tb_module_error *error)
{
    TB_ASSERT(registry != NULL);
    return tb_module_take(registry, module, NULL, NULL, TB_LIBRARY_SEARCH_APPLICATION, error);
}

tb_module_result tb_module_registry_load(tb_module_registry *registry, const char *name,
                                         tb_library_search search, tb_module_error *error)
{
    TB_ASSERT(registry != NULL);
    TB_ASSERT(name != NULL);
    tb_library_error failure = TB_LIBRARY_ERROR_INIT;
    tb_library *library = NULL;
    tb_library_function found = NULL;

    if (search != TB_LIBRARY_SEARCH_APPLICATION && search != TB_LIBRARY_SEARCH_PATH)
    {
        return tb_module_fail(error, TB_MODULE_INVALID, name,
                              "a module is loaded from the application's directory or from an "
                              "absolute path, never from the system's libraries");
    }
    if (tb_library_open(name, search, &library, &failure) != TB_LIBRARY_OK)
    {
        return tb_module_fail(error, TB_MODULE_UNAVAILABLE, name, failure.message);
    }
    if (tb_library_find_function(library, TB_MODULE_ENTRY, &found, &failure) != TB_LIBRARY_OK)
    {
        tb_library_close(library);
        return tb_module_fail(error, TB_MODULE_ENTRY_MISSING, name,
                              "it does not export " TB_MODULE_ENTRY
                              ": build it with badger_add_module(... SHARED)");
    }
    /* The entry is a function of this type, which TB_MODULE_DEFINE wrote. */
    const tb_module *const module = ((tb_module_entry_function *)found)();
    const tb_module_result taken = tb_module_take(registry, module, library, name, search, error);
    if (taken != TB_MODULE_OK)
    {
        tb_library_close(library);
    }
    return taken;
}

tb_module_result tb_module_registry_unload(tb_module_registry *registry, const char *name,
                                           tb_module_error *error)
{
    TB_ASSERT(registry != NULL);
    TB_ASSERT(name != NULL);
    const size_t index = tb_module_index(registry, name);

    if (index == registry->count)
    {
        return tb_module_fail(error, TB_MODULE_NOT_FOUND, name,
                              "no module of this name is in the registry");
    }
    if (!tb_module_ask_to_unload(registry, index, error))
    {
        return TB_MODULE_BUSY;
    }
    /* The name may be the descriptor's own: it is not read from here on. */
    tb_module_drop(registry, index);
    tb_module_succeed(error);
    return TB_MODULE_OK;
}

tb_module_result tb_module_registry_reload(tb_module_registry *registry, const char *name,
                                           tb_module_error *error)
{
    TB_ASSERT(registry != NULL);
    TB_ASSERT(name != NULL);
    const size_t index = tb_module_index(registry, name);
    tb_module_result result = TB_MODULE_OK;

    if (index == registry->count)
    {
        return tb_module_fail(error, TB_MODULE_NOT_FOUND, name,
                              "no module of this name is in the registry");
    }
    if (!tb_module_ask_to_unload(registry, index, error))
    {
        return TB_MODULE_BUSY;
    }
    /* Where it came from, kept past the entry that held it. */
    const tb_module_entry entry = registry->entries[index];
    registry->entries[index].file = NULL;
    tb_module_drop(registry, index);
    if (entry.file == NULL)
    {
        result = tb_module_registry_add(registry, entry.module, error);
    }
    else
    {
        result = tb_module_registry_load(registry, entry.file, entry.search, error);
    }
    tb_str_free(NULL, entry.file);
    return result;
}

size_t tb_module_registry_count(const tb_module_registry *registry)
{
    TB_ASSERT(registry != NULL);
    return registry->count;
}

const tb_module *tb_module_registry_at(const tb_module_registry *registry, size_t index)
{
    TB_ASSERT(registry != NULL);
    return index < registry->count ? registry->entries[index].module : NULL;
}

const tb_module *tb_module_registry_find(const tb_module_registry *registry, const char *name)
{
    TB_ASSERT(registry != NULL);
    TB_ASSERT(name != NULL);
    const size_t index = tb_module_index(registry, name);

    return index < registry->count ? registry->entries[index].module : NULL;
}

bool tb_module_registry_is_dynamic(const tb_module_registry *registry, const char *name)
{
    TB_ASSERT(registry != NULL);
    TB_ASSERT(name != NULL);
    const size_t index = tb_module_index(registry, name);

    return index < registry->count && registry->entries[index].library != NULL;
}
