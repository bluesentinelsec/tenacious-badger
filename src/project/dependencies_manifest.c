/* Dependencies: what a manifest, a `badger-project` document of the data
 * model, says of packages, read out of it and changed in it. */
#include "dependencies_internal.h"

#include "badger/assert.h"
#include "badger/naming.h"
#include "badger/semver.h"
#include "badger/str.h"

#include <string.h>

/* The lists of dependencies, each with its scope, by their keys. */
typedef struct tb_dependencies_scoped_list
{
    const char *key;
    tb_dependency_scope scope;
} tb_dependencies_scoped_list;

static const tb_dependencies_scoped_list tb_dependencies_lists[] = {
    {"dependencies", TB_DEPENDENCY_SCOPE_BUILD},
    {"test_dependencies", TB_DEPENDENCY_SCOPE_TEST},
    {"platform_dependencies.windows", TB_DEPENDENCY_SCOPE_WINDOWS},
    {"platform_dependencies.macos", TB_DEPENDENCY_SCOPE_MACOS},
    {"platform_dependencies.linux", TB_DEPENDENCY_SCOPE_LINUX},
};

/* The string of `key` in `object`, kept in `arena`; "" when it has none. */
static const char *tb_dependencies_text(tb_arena *arena, const tb_data_node *object,
                                        const char *key)
{
    const tb_data_node *const node = object != NULL ? tb_data_get(object, key) : NULL;

    if (node == NULL || tb_data_node_shape(node) != TB_DATA_STRING)
    {
        return tb_dependencies_keep(arena, "");
    }
    return tb_dependencies_keep(arena, tb_data_string(node, NULL));
}

/* Elements of an array node; 0 for none, or for a value of another shape. */
static size_t tb_dependencies_items(const tb_data_node *node)
{
    if (node == NULL || tb_data_node_shape(node) != TB_DATA_ARRAY)
    {
        return 0;
    }
    return tb_data_count(node);
}

static void tb_dependencies_read_dependency(tb_arena *arena, const tb_data_node *node,
                                            tb_dependency_scope scope, tb_dependency *dependency)
{
    const tb_data_node *const libraries = tb_data_get(node, "libraries");
    const size_t library_count = tb_dependencies_items(libraries);
    const char **names = NULL;

    dependency->module = tb_dependencies_text(arena, node, "module");
    dependency->version = tb_dependencies_text(arena, node, "version");
    dependency->link = tb_str_equal(tb_dependencies_text(arena, node, "link"), "shared")
                           ? TB_DEPENDENCY_LINK_SHARED
                           : TB_DEPENDENCY_LINK_STATIC;
    dependency->scope = scope;
    if (library_count > 0)
    {
        names = (const char **)tb_arena_calloc(arena, library_count, sizeof(*names),
                                               TB_ALIGN_OF(const char *));
        for (size_t index = 0; index < library_count; index++)
        {
            const tb_data_node *const name = tb_data_at(libraries, index);
            names[index] = tb_dependencies_keep(arena, tb_data_node_shape(name) == TB_DATA_STRING
                                                           ? tb_data_string(name, NULL)
                                                           : "");
        }
    }
    dependency->libraries = names;
    dependency->library_count = library_count;
}

static void tb_dependencies_read_dependencies(tb_arena *arena, tb_data_node *root,
                                              tb_dependency_manifest *manifest)
{
    size_t total = 0;
    size_t at = 0;
    tb_dependency *dependencies = NULL;

    for (size_t list = 0; list < TB_DEPENDENCIES_COUNT_OF(tb_dependencies_lists); list++)
    {
        total += tb_dependencies_items(tb_data_find(root, tb_dependencies_lists[list].key));
    }
    if (total == 0)
    {
        return;
    }
    dependencies = (tb_dependency *)tb_arena_calloc(arena, total, sizeof(*dependencies),
                                                    TB_ALIGN_OF(tb_dependency));
    for (size_t list = 0; list < TB_DEPENDENCIES_COUNT_OF(tb_dependencies_lists); list++)
    {
        const tb_data_node *const items = tb_data_find(root, tb_dependencies_lists[list].key);
        for (size_t index = 0; index < tb_dependencies_items(items); index++)
        {
            tb_dependencies_read_dependency(arena, tb_data_at(items, index),
                                            tb_dependencies_lists[list].scope, &dependencies[at]);
            at++;
        }
    }
    manifest->dependencies = dependencies;
    manifest->dependency_count = total;
}

static void tb_dependencies_read_libraries(tb_arena *arena, const tb_data_node *root,
                                           tb_dependency_manifest *manifest)
{
    const tb_data_node *const list = tb_data_get(root, "libraries");
    const size_t count = tb_dependencies_items(list);
    tb_dependency_library *libraries = NULL;

    if (count == 0)
    {
        return;
    }
    libraries = (tb_dependency_library *)tb_arena_calloc(arena, count, sizeof(*libraries),
                                                         TB_ALIGN_OF(tb_dependency_library));
    for (size_t index = 0; index < count; index++)
    {
        const tb_data_node *const item = tb_data_at(list, index);
        libraries[index].name = tb_dependencies_text(arena, item, "name");
        libraries[index].kind = tb_str_equal(tb_dependencies_text(arena, item, "kind"), "native")
                                    ? TB_DEPENDENCY_NATIVE
                                    : TB_DEPENDENCY_RUBY;
        libraries[index].entry = tb_dependencies_text(arena, item, "entry");
        libraries[index].target = tb_dependencies_text(arena, item, "target");
    }
    manifest->libraries = libraries;
    manifest->library_count = count;
}

static void tb_dependencies_read_retractions(tb_arena *arena, const tb_data_node *root,
                                             tb_dependency_manifest *manifest)
{
    const tb_data_node *const list = tb_data_get(root, "retract");
    const size_t count = tb_dependencies_items(list);
    tb_dependency_retraction *retractions = NULL;

    if (count == 0)
    {
        return;
    }
    retractions = (tb_dependency_retraction *)tb_arena_calloc(
        arena, count, sizeof(*retractions), TB_ALIGN_OF(tb_dependency_retraction));
    for (size_t index = 0; index < count; index++)
    {
        const tb_data_node *const item = tb_data_at(list, index);
        retractions[index].version = tb_dependencies_text(arena, item, "version");
        retractions[index].reason = tb_dependencies_text(arena, item, "reason");
    }
    manifest->retractions = retractions;
    manifest->retraction_count = count;
}

static void tb_dependencies_read_replacements(tb_arena *arena, const tb_data_node *root,
                                              tb_dependency_manifest *manifest)
{
    const tb_data_node *const list = tb_data_get(root, "replace");
    const size_t count = tb_dependencies_items(list);
    tb_dependency_replacement *replacements = NULL;

    if (count == 0)
    {
        return;
    }
    replacements = (tb_dependency_replacement *)tb_arena_calloc(
        arena, count, sizeof(*replacements), TB_ALIGN_OF(tb_dependency_replacement));
    for (size_t index = 0; index < count; index++)
    {
        const tb_data_node *const item = tb_data_at(list, index);
        replacements[index].module = tb_dependencies_text(arena, item, "module");
        replacements[index].directory = tb_dependencies_text(arena, item, "directory");
    }
    manifest->replacements = replacements;
    manifest->replacement_count = count;
}

static void tb_dependencies_read_members(tb_arena *arena, const tb_data_node *root,
                                         tb_dependency_manifest *manifest)
{
    const tb_data_node *const list = tb_data_get(root, "packages");
    const size_t count = tb_dependencies_items(list);
    tb_dependency_member *members = NULL;

    if (count == 0)
    {
        return;
    }
    members = (tb_dependency_member *)tb_arena_calloc(arena, count, sizeof(*members),
                                                      TB_ALIGN_OF(tb_dependency_member));
    for (size_t index = 0; index < count; index++)
    {
        const tb_data_node *const item = tb_data_at(list, index);
        members[index].directory = tb_dependencies_text(arena, item, "directory");
        members[index].releases_alone =
            tb_str_equal(tb_dependencies_text(arena, item, "release"), "alone");
    }
    manifest->members = members;
    manifest->member_count = count;
}

void tb_dependencies_manifest_from_document(tb_data_document *document,
                                            tb_dependency_manifest *manifest)
{
    tb_arena *arena = NULL;
    tb_data_node *root = NULL;

    TB_ASSERT(document != NULL && manifest != NULL && manifest->storage == NULL);
    arena = tb_arena_create(TB_DEPENDENCIES_ARENA_CHUNK);
    root = tb_data_root(document);
    *manifest = TB_LITERAL(tb_dependency_manifest) TB_DEPENDENCY_MANIFEST_INIT;
    manifest->storage = arena;
    manifest->module = tb_dependencies_text(arena, root, "module");
    manifest->type = tb_dependencies_text(arena, root, "type");
    manifest->version = tb_dependencies_text(arena, root, "project_version");
    manifest->license = tb_dependencies_text(arena, root, "license");
    manifest->engine = tb_dependencies_text(arena, root, "engine");
    tb_dependencies_read_dependencies(arena, root, manifest);
    tb_dependencies_read_libraries(arena, root, manifest);
    tb_dependencies_read_retractions(arena, root, manifest);
    tb_dependencies_read_replacements(arena, root, manifest);
    tb_dependencies_read_members(arena, root, manifest);
}

tb_dependencies_result tb_dependencies_manifest_read(const tb_data_registry *registry,
                                                     const char *text, size_t length,
                                                     const char *file_name,
                                                     tb_dependency_manifest *manifest,
                                                     tb_data_diagnostics *diagnostics)
{
    tb_data_load_options options = {0};
    tb_data_document *document = NULL;

    TB_ASSERT(registry != NULL && manifest != NULL);
    options.file_name = file_name;
    options.format = "badger-project";
    options.stage = TB_DATA_STAGE_EDIT;
    if (tb_data_load(registry, text, length, &options, &document, diagnostics) != TB_DATA_OK)
    {
        return TB_DEPENDENCIES_INVALID;
    }
    tb_dependencies_manifest_from_document(document, manifest);
    tb_data_document_destroy(document);
    return TB_DEPENDENCIES_OK;
}

void tb_dependencies_manifest_release(tb_dependency_manifest *manifest)
{
    TB_ASSERT(manifest != NULL);
    tb_arena_destroy((tb_arena *)manifest->storage);
    *manifest = TB_LITERAL(tb_dependency_manifest) TB_DEPENDENCY_MANIFEST_INIT;
}

/* -------------------------------------------------------------------------
 * Changing a document.
 * ------------------------------------------------------------------------- */

/* The array of a scope in a project's root, made when it is missing. */
static tb_data_node *tb_dependencies_list_of(tb_data_node *root, tb_dependency_scope scope)
{
    tb_data_node *parent = root;
    const char *key = "dependencies";
    tb_data_node *list = NULL;

    switch (scope)
    {
    case TB_DEPENDENCY_SCOPE_TEST:
        key = "test_dependencies";
        break;
    case TB_DEPENDENCY_SCOPE_WINDOWS:
        key = "windows";
        break;
    case TB_DEPENDENCY_SCOPE_MACOS:
        key = "macos";
        break;
    case TB_DEPENDENCY_SCOPE_LINUX:
        key = "linux";
        break;
    case TB_DEPENDENCY_SCOPE_BUILD:
    default:
        break;
    }
    if (scope == TB_DEPENDENCY_SCOPE_WINDOWS || scope == TB_DEPENDENCY_SCOPE_MACOS ||
        scope == TB_DEPENDENCY_SCOPE_LINUX)
    {
        parent = tb_data_put(root, "platform_dependencies");
        if (tb_data_node_shape(parent) != TB_DATA_OBJECT)
        {
            tb_data_set_object(parent);
        }
    }
    list = tb_data_put(parent, key);
    if (tb_data_node_shape(list) != TB_DATA_ARRAY)
    {
        tb_data_set_array(list);
    }
    return list;
}

/* Writes a dependency's keys into an object of a list. */
static void tb_dependencies_write_dependency(tb_data_node *item, const tb_dependency *dependency)
{
    tb_data_node *libraries = NULL;

    if (tb_data_node_shape(item) != TB_DATA_OBJECT)
    {
        tb_data_set_object(item);
    }
    tb_data_set_string(tb_data_put(item, "module"), dependency->module,
                       tb_str_length(dependency->module));
    tb_data_set_string(tb_data_put(item, "version"), dependency->version,
                       tb_str_length(dependency->version));
    if (dependency->link == TB_DEPENDENCY_LINK_SHARED)
    {
        tb_data_set_string(tb_data_put(item, "link"), "shared", 6);
    }
    else
    {
        tb_data_set_string(tb_data_put(item, "link"), "static", 6);
    }
    libraries = tb_data_put(item, "libraries");
    tb_data_set_array(libraries);
    for (size_t index = 0; index < dependency->library_count; index++)
    {
        const char *const name = dependency->libraries[index];
        tb_data_set_string(tb_data_append(libraries), name, tb_str_length(name));
    }
}

tb_dependencies_result tb_dependencies_manifest_set(tb_data_document *document,
                                                    const tb_dependency *dependency)
{
    tb_data_node *list = NULL;
    tb_data_node *item = NULL;
    tb_data_load_options options = {0};

    TB_ASSERT(document != NULL && dependency != NULL && dependency->module != NULL &&
              dependency->version != NULL);
    TB_ASSERT(dependency->library_count == 0 || dependency->libraries != NULL);
    if (!tb_str_equal(tb_data_document_format(document), "badger-project") ||
        tb_name_check_module(dependency->module) != TB_NAME_OK ||
        !tb_semver_is_valid(dependency->version))
    {
        return TB_DEPENDENCIES_INVALID;
    }
    list = tb_dependencies_list_of(tb_data_root(document), dependency->scope);
    for (size_t index = 0; index < tb_data_count(list) && item == NULL; index++)
    {
        tb_data_node *const candidate = tb_data_at(list, index);
        const tb_data_node *const module = tb_data_get(candidate, "module");
        if (module != NULL && tb_data_node_shape(module) == TB_DATA_STRING &&
            tb_str_equal(tb_data_string(module, NULL), dependency->module))
        {
            item = candidate;
        }
    }
    if (item == NULL)
    {
        item = tb_data_append(list);
    }
    tb_dependencies_write_dependency(item, dependency);
    /* A check fills in what the new values leave out, and describes them,
     * so that the document is written as any other; an error elsewhere in
     * it is the caller's to see when it checks for its own stage. */
    options.stage = TB_DATA_STAGE_EDIT;
    (void)tb_data_check_document(document, &options, NULL);
    return TB_DEPENDENCIES_OK;
}

bool tb_dependencies_manifest_remove(tb_data_document *document, const char *module)
{
    tb_data_node *const root = tb_data_root(document);
    bool removed = false;

    TB_ASSERT(document != NULL && module != NULL);
    for (size_t list = 0; list < TB_DEPENDENCIES_COUNT_OF(tb_dependencies_lists); list++)
    {
        tb_data_node *const items = tb_data_find(root, tb_dependencies_lists[list].key);
        size_t index = 0;
        while (index < tb_dependencies_items(items))
        {
            const tb_data_node *const name = tb_data_get(tb_data_at(items, index), "module");
            if (name != NULL && tb_data_node_shape(name) == TB_DATA_STRING &&
                tb_str_equal(tb_data_string(name, NULL), module))
            {
                tb_data_remove_at(items, index);
                removed = true;
                continue;
            }
            index++;
        }
    }
    return removed;
}
