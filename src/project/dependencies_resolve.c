/* Dependencies: a project resolved, built from the module's primitives and
 * nothing else. The manifest is read; every version selection asks about is
 * found from its repository's tags, its manifest read from the source or the
 * cache; the build is selected; every package's tree is put in the cache and
 * checked against the lock; and the lock is written when it changed. */
#include "dependencies_internal.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/project.h"
#include "badger/sort.h"
#include "badger/str.h"

#include <string.h>

/* The file a package's manifest is. */
#define TB_RESOLVE_MANIFEST "project.json"

/* A version of a package whose manifest has been read. */
typedef struct tb_resolve_package
{
    const char *module;
    const char *version;   /* NULL for a replacement. */
    const char *directory; /* In its repository; or the replacement's, absolute. */
    const char *repository;
    const char *commit;
    tb_dependency_manifest manifest;
} tb_resolve_package;

/* A repository's tags, listed once. */
typedef struct tb_resolve_tag
{
    const char *name;
    const char *commit;
} tb_resolve_tag;

typedef struct tb_resolve_repository
{
    const char *name;
    tb_array *tags; /* tb_resolve_tag */
} tb_resolve_repository;

struct tb_dependencies_resolution
{
    tb_arena *arena;
    tb_dependency_resolved *packages;
    size_t count;
    bool lock_written;
};

typedef struct tb_resolve
{
    const char *project;
    const tb_dependencies_options *options;
    const tb_data_registry *registry;
    const tb_dependency_source *source;
    char cache[TB_DEPENDENCIES_PATH_CAPACITY];
    tb_arena *arena;
    tb_array *packages;     /* tb_resolve_package * */
    tb_array *repositories; /* tb_resolve_repository */
    char *message;
    size_t capacity;
} tb_resolve;

/* -------------------------------------------------------------------------
 * Tags and versions.
 * ------------------------------------------------------------------------- */

static void tb_resolve_keep_tag(void *context, const char *tag, const char *commit)
{
    tb_resolve *const resolve = (tb_resolve *)((void **)context)[0];
    tb_array *const tags = (tb_array *)((void **)context)[1];
    const tb_resolve_tag kept = {tb_dependencies_keep(resolve->arena, tag),
                                 tb_dependencies_keep(resolve->arena, commit)};

    (void)tb_array_push(tags, &kept);
}

/* A repository's tags, listed of the source once. */
static tb_dependencies_result tb_resolve_tags(tb_resolve *resolve, const char *repository,
                                              const tb_array **tags)
{
    tb_resolve_repository made = {0};
    void *context[2] = {0};
    tb_dependencies_result result = TB_DEPENDENCIES_OK;

    for (size_t index = 0; index < tb_array_length(resolve->repositories); index++)
    {
        const tb_resolve_repository *const found =
            TB_ARRAY_AT(resolve->repositories, tb_resolve_repository, index);
        if (tb_str_equal(found->name, repository))
        {
            *tags = found->tags;
            return TB_DEPENDENCIES_OK;
        }
    }
    if (resolve->options->offline)
    {
        return tb_dependencies_say(TB_DEPENDENCIES_OFFLINE, resolve->message, resolve->capacity,
                                   "%s is needed and fetching is off: resolve once online",
                                   repository);
    }
    made.name = tb_dependencies_keep(resolve->arena, repository);
    made.tags = TB_ARRAY_CREATE(NULL, tb_resolve_tag);
    context[0] = resolve;
    context[1] = made.tags;
    result = resolve->source->list_tags(resolve->source->context, repository, tb_resolve_keep_tag,
                                        context, resolve->message, resolve->capacity);
    if (result != TB_DEPENDENCIES_OK)
    {
        tb_array_destroy(made.tags);
        return result;
    }
    (void)tb_array_push(resolve->repositories, &made);
    *tags = made.tags;
    return TB_DEPENDENCIES_OK;
}

/* Whether a package in `directory` releases alone: any tag of its
 * repository is a version with the directory before it. */
static bool tb_resolve_releases_alone(const tb_array *tags, const char *directory)
{
    tb_semver version = TB_SEMVER_INIT;

    if (directory[0] == '\0')
    {
        return false;
    }
    for (size_t index = 0; index < tb_array_length(tags); index++)
    {
        if (tb_dependencies_tag_version(TB_ARRAY_AT(tags, tb_resolve_tag, index)->name, directory,
                                        &version))
        {
            return true;
        }
    }
    return false;
}

/* The repository of a module, and its directory in it, as the module's path
 * names it. */
static tb_dependencies_result tb_resolve_split(tb_resolve *resolve, const char *module,
                                               char *repository, char *directory)
{
    return tb_dependencies_split_module(module, resolve->options->offline ? NULL : resolve->source,
                                        repository, TB_DEPENDENCIES_PATH_CAPACITY, directory,
                                        TB_DEPENDENCIES_PATH_CAPACITY, resolve->message,
                                        resolve->capacity);
}

/* The versions of a package there are, from the cache when offline. */
static void tb_resolve_cached_versions(tb_resolve *resolve, const char *module,
                                       tb_dependency_version_visitor *visit, void *visit_context)
{
    char path[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    char name[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    tb_directory directory = {0};
    size_t required = 0;

    if (tb_fmt_buffer(path, sizeof(path), "%s/versions/%s/@v", resolve->cache, module) >=
            sizeof(path) ||
        tb_directory_open(tb_path_from_string(path), &directory) != TB_FS_OK)
    {
        return;
    }
    while (tb_directory_next(&directory, name, sizeof(name), &required) == TB_FS_OK)
    {
        if (tb_str_ends_with(name, ".info"))
        {
            name[tb_str_length(name) - 5u] = '\0';
            visit(visit_context, name);
        }
    }
    (void)tb_directory_close(&directory);
}

static tb_dependencies_result tb_resolve_versions(void *context, const char *module,
                                                  tb_dependency_version_visitor *visit,
                                                  void *visit_context, char *message,
                                                  size_t capacity)
{
    tb_resolve *const resolve = (tb_resolve *)context;
    char repository[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    char directory[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    const tb_array *tags = NULL;
    tb_dependencies_result result = TB_DEPENDENCIES_OK;

    (void)message;
    (void)capacity;
    if (resolve->options->offline)
    {
        tb_resolve_cached_versions(resolve, module, visit, visit_context);
        return TB_DEPENDENCIES_OK;
    }
    result = tb_resolve_split(resolve, module, repository, directory);
    if (result == TB_DEPENDENCIES_OK)
    {
        result = tb_resolve_tags(resolve, repository, &tags);
    }
    if (result != TB_DEPENDENCIES_OK)
    {
        return result;
    }
    const char *const prefix = tb_resolve_releases_alone(tags, directory) ? directory : "";
    for (size_t index = 0; index < tb_array_length(tags); index++)
    {
        const char *const tag = TB_ARRAY_AT(tags, tb_resolve_tag, index)->name;
        tb_semver version = TB_SEMVER_INIT;
        if (tb_dependencies_tag_version(tag, prefix, &version))
        {
            /* The version is the tag after its `v`. */
            visit(visit_context, tag + tb_str_length(prefix) + (prefix[0] != '\0' ? 2u : 1u));
        }
    }
    return TB_DEPENDENCIES_OK;
}

/* -------------------------------------------------------------------------
 * Manifests.
 * ------------------------------------------------------------------------- */

/* Reads a manifest's text into a package's manifest. */
static tb_dependencies_result tb_resolve_parse(tb_resolve *resolve, const char *text, size_t length,
                                               const char *name, tb_dependency_manifest *manifest)
{
    tb_data_diagnostics *const diagnostics = tb_data_diagnostics_create();
    tb_dependencies_result result =
        tb_dependencies_manifest_read(resolve->registry, text, length, name, manifest, diagnostics);

    if (result != TB_DEPENDENCIES_OK)
    {
        tb_data_diagnostic first = TB_ZERO;
        for (size_t index = 0; index < tb_data_diagnostics_count(diagnostics); index++)
        {
            tb_data_diagnostics_at(diagnostics, index, &first);
            if (first.severity == TB_DATA_ERROR)
            {
                break;
            }
        }
        result = tb_dependencies_say(result, resolve->message, resolve->capacity, "%s",
                                     first.message != NULL ? first.message : name);
    }
    tb_data_diagnostics_destroy(diagnostics);
    return result;
}

/* A package read before, by module and version, or by replacement. */
static tb_resolve_package *tb_resolve_find(const tb_resolve *resolve, const char *module,
                                           const char *version)
{
    for (size_t index = 0; index < tb_array_length(resolve->packages); index++)
    {
        tb_resolve_package *const package =
            *TB_ARRAY_AT(resolve->packages, tb_resolve_package *, index);
        const bool same_version =
            version == NULL ? package->version == NULL
                            : package->version != NULL && tb_str_equal(package->version, version);
        if (tb_str_equal(package->module, module) && same_version)
        {
            return package;
        }
    }
    return NULL;
}

static tb_resolve_package *tb_resolve_add(tb_resolve *resolve, const char *module,
                                          const char *version)
{
    tb_resolve_package *const package = (tb_resolve_package *)tb_calloc(1, sizeof(*package));

    package->module = tb_dependencies_keep(resolve->arena, module);
    package->version = version != NULL ? tb_dependencies_keep(resolve->arena, version) : NULL;
    package->manifest = TB_LITERAL(tb_dependency_manifest) TB_DEPENDENCY_MANIFEST_INIT;
    (void)tb_array_push(resolve->packages, &package);
    return package;
}

/* Whether a path is absolute on any of the platforms: `/x`, `C:/x`, `C:\x`. */
static bool tb_resolve_absolute(const char *path)
{
    return path[0] == '/' || path[0] == '\\' || (path[0] != '\0' && path[1] == ':');
}

/* A replacement's manifest, from its directory on disk. */
static tb_dependencies_result tb_resolve_replacement(tb_resolve *resolve, const char *module,
                                                     const char *directory,
                                                     const tb_dependency_manifest **manifest)
{
    char absolute[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    char file[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    tb_fs_buffer text = {0};
    tb_resolve_package *package = tb_resolve_find(resolve, module, NULL);
    tb_dependencies_result result = TB_DEPENDENCIES_OK;

    if (package != NULL)
    {
        *manifest = &package->manifest;
        return TB_DEPENDENCIES_OK;
    }
    const bool fits =
        tb_resolve_absolute(directory)
            ? tb_fmt_buffer(absolute, sizeof(absolute), "%s", directory) < sizeof(absolute)
            : tb_dependencies_join(absolute, sizeof(absolute), resolve->project, directory);
    if (!fits || !tb_dependencies_join(file, sizeof(file), absolute, TB_RESOLVE_MANIFEST))
    {
        return tb_dependencies_say(TB_DEPENDENCIES_TOO_LARGE, resolve->message, resolve->capacity,
                                   "the replacement of %s, %s, is too long a path", module,
                                   directory);
    }
    if (tb_fs_read_file(tb_path_from_string(file), NULL, TB_DEPENDENCIES_FILE_LIMIT, &text) !=
        TB_FS_OK)
    {
        return tb_dependencies_say(TB_DEPENDENCIES_NOT_FOUND, resolve->message, resolve->capacity,
                                   "%s is replaced by %s, which has no %s", module, absolute,
                                   TB_RESOLVE_MANIFEST);
    }
    package = tb_resolve_add(resolve, module, NULL);
    package->directory = tb_dependencies_keep(resolve->arena, absolute);
    result =
        tb_resolve_parse(resolve, (const char *)text.data, text.length, file, &package->manifest);
    tb_fs_buffer_free(&text);
    *manifest = &package->manifest;
    return result;
}

/* `<cache>/versions/<module>/@v/<version><suffix>`. */
static bool tb_resolve_version_file(const tb_resolve *resolve, const char *module,
                                    const char *version, const char *suffix, char *path,
                                    size_t capacity)
{
    return tb_fmt_buffer(path, capacity, "%s/versions/%s/@v/%s%s", resolve->cache, module, version,
                         suffix) < capacity;
}

/* A manifest the cache kept for a version: its commit, repository and
 * directory in the `.info` file, a line each, and its text in the `.json`
 * file. */
static bool tb_resolve_cached_manifest(tb_resolve *resolve, tb_resolve_package *package)
{
    char info_path[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    char text_path[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    const char *lines[3] = {0};
    tb_fs_buffer info = {0};
    tb_fs_buffer text = {0};
    size_t begin = 0;
    bool found = false;

    if (!tb_resolve_version_file(resolve, package->module, package->version, ".info", info_path,
                                 sizeof(info_path)) ||
        !tb_resolve_version_file(resolve, package->module, package->version, ".json", text_path,
                                 sizeof(text_path)) ||
        tb_fs_read_file(tb_path_from_string(info_path), NULL, TB_DEPENDENCIES_FILE_LIMIT, &info) !=
            TB_FS_OK)
    {
        return false;
    }
    char *const data = (char *)info.data;
    /* Each line is ended in place, so the next is looked for in bytes. */
    for (size_t line = 0; line < TB_DEPENDENCIES_COUNT_OF(lines); line++)
    {
        const char *const end = (const char *)memchr(data + begin, '\n', info.length - begin);
        if (begin >= info.length || end == NULL)
        {
            break;
        }
        const size_t at = (size_t)(end - data);
        data[at] = '\0';
        lines[line] = data + begin;
        begin = at + 1u;
    }
    if (lines[2] != NULL && tb_fs_read_file(tb_path_from_string(text_path), NULL,
                                            TB_DEPENDENCIES_FILE_LIMIT, &text) == TB_FS_OK)
    {
        package->commit = tb_dependencies_keep(resolve->arena, lines[0]);
        package->repository = tb_dependencies_keep(resolve->arena, lines[1]);
        package->directory = tb_dependencies_keep(resolve->arena, lines[2]);
        found = tb_resolve_parse(resolve, (const char *)text.data, text.length, text_path,
                                 &package->manifest) == TB_DEPENDENCIES_OK;
    }
    tb_fs_buffer_free(&info);
    tb_fs_buffer_free(&text);
    return found;
}

/* Keeps a version's manifest in the cache: its text first, then the file
 * that says where it is, whose presence a reader goes by. */
static void tb_resolve_keep_manifest(tb_resolve *resolve, const tb_resolve_package *package,
                                     const char *text, size_t length)
{
    char info_path[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    char text_path[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    char parent[TB_DEPENDENCIES_PATH_CAPACITY] = {0};

    if (!tb_resolve_version_file(resolve, package->module, package->version, ".info", info_path,
                                 sizeof(info_path)) ||
        !tb_resolve_version_file(resolve, package->module, package->version, ".json", text_path,
                                 sizeof(text_path)) ||
        !tb_dependencies_parent(info_path, parent, sizeof(parent)))
    {
        return;
    }
    char *const info = tb_fmt_string(NULL, "%s\n%s\n%s\n", package->commit, package->repository,
                                     package->directory);
    /* A cache that cannot be written is read from the source next time. */
    if (tb_fs_make_directories(tb_path_from_string(parent)) == TB_FS_OK &&
        tb_fs_replace_file_cached(tb_path_from_string(text_path), text, length) == TB_FS_OK)
    {
        (void)tb_fs_replace_file_cached(tb_path_from_string(info_path), info, tb_str_length(info));
    }
    tb_str_free(NULL, info);
}

/* Reads a file of a repository at a commit, from the source. */
static tb_dependencies_result tb_resolve_read(tb_resolve *resolve, const char *repository,
                                              const char *commit, const char *directory,
                                              char **text, size_t *length)
{
    char path[TB_DEPENDENCIES_PATH_CAPACITY] = {0};

    if (directory[0] == '\0')
    {
        (void)tb_fmt_buffer(path, sizeof(path), "%s", TB_RESOLVE_MANIFEST);
    }
    else if (!tb_dependencies_join(path, sizeof(path), directory, TB_RESOLVE_MANIFEST))
    {
        return TB_DEPENDENCIES_TOO_LARGE;
    }
    return resolve->source->read_file(resolve->source->context, repository, commit, path, text,
                                      length, resolve->message, resolve->capacity);
}

/* Finds the directory of a package in its repository at a commit, by the
 * root manifest's packages, each of which names its module (Cargo's lookup
 * by name, so that an author may move one); else the module's own path. */
static tb_dependencies_result tb_resolve_locate(tb_resolve *resolve, const char *module,
                                                const char *repository, const char *commit,
                                                const char *named, const char **directory)
{
    char *text = NULL;
    size_t length = 0;
    tb_dependency_manifest root = TB_DEPENDENCY_MANIFEST_INIT;
    tb_dependencies_result result = TB_DEPENDENCIES_OK;

    *directory = named;
    if (named[0] == '\0')
    {
        return TB_DEPENDENCIES_OK;
    }
    result = tb_resolve_read(resolve, repository, commit, "", &text, &length);
    if (result == TB_DEPENDENCIES_NOT_FOUND)
    {
        return TB_DEPENDENCIES_OK;
    }
    if (result == TB_DEPENDENCIES_OK)
    {
        result = tb_resolve_parse(resolve, text, length, TB_RESOLVE_MANIFEST, &root);
    }
    tb_free(text);
    text = NULL;
    for (size_t index = 0; result == TB_DEPENDENCIES_OK && index < root.member_count; index++)
    {
        const char *const candidate = root.members[index].directory;
        tb_dependency_manifest member = TB_DEPENDENCY_MANIFEST_INIT;
        if (tb_resolve_read(resolve, repository, commit, candidate, &text, &length) !=
            TB_DEPENDENCIES_OK)
        {
            continue;
        }
        if (tb_resolve_parse(resolve, text, length, TB_RESOLVE_MANIFEST, &member) ==
                TB_DEPENDENCIES_OK &&
            tb_str_equal(member.module, module))
        {
            *directory = tb_dependencies_keep(resolve->arena, candidate);
        }
        tb_dependencies_manifest_release(&member);
        tb_free(text);
        text = NULL;
    }
    tb_dependencies_manifest_release(&root);
    return result;
}

/* A version's manifest, from the source: the commit its tag names, the
 * package's directory there, and its file. */
static tb_dependencies_result tb_resolve_fetch_manifest(tb_resolve *resolve,
                                                        tb_resolve_package *package)
{
    char repository[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    char directory[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    char tag[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    const tb_array *tags = NULL;
    const char *located = NULL;
    char *text = NULL;
    size_t length = 0;
    tb_dependencies_result result =
        tb_resolve_split(resolve, package->module, repository, directory);

    if (result == TB_DEPENDENCIES_OK)
    {
        result = tb_resolve_tags(resolve, repository, &tags);
    }
    if (result != TB_DEPENDENCIES_OK)
    {
        return result;
    }
    package->repository = tb_dependencies_keep(resolve->arena, repository);
    (void)tb_dependencies_tag_name(tb_resolve_releases_alone(tags, directory) ? directory : "",
                                   package->version, tag, sizeof(tag));
    for (size_t index = 0; index < tb_array_length(tags) && package->commit == NULL; index++)
    {
        const tb_resolve_tag *const found = TB_ARRAY_AT(tags, tb_resolve_tag, index);
        if (tb_str_equal(found->name, tag))
        {
            package->commit = found->commit;
        }
    }
    if (package->commit == NULL)
    {
        return tb_dependencies_say(TB_DEPENDENCIES_NOT_FOUND, resolve->message, resolve->capacity,
                                   "%s has no version %s: %s has no tag %s", package->module,
                                   package->version, repository, tag);
    }
    result = tb_resolve_locate(resolve, package->module, repository, package->commit, directory,
                               &located);
    if (result != TB_DEPENDENCIES_OK)
    {
        return result;
    }
    package->directory = tb_dependencies_keep(resolve->arena, located);
    result = tb_resolve_read(resolve, repository, package->commit, located, &text, &length);
    if (result == TB_DEPENDENCIES_NOT_FOUND)
    {
        result = tb_dependencies_say(result, resolve->message, resolve->capacity,
                                     "%s %s is not a package: %s at %s has no %s%s%s",
                                     package->module, package->version, repository, tag, located,
                                     located[0] != '\0' ? "/" : "", TB_RESOLVE_MANIFEST);
    }
    if (result == TB_DEPENDENCIES_OK)
    {
        result = tb_resolve_parse(resolve, text, length, TB_RESOLVE_MANIFEST, &package->manifest);
    }
    if (result == TB_DEPENDENCIES_OK)
    {
        tb_resolve_keep_manifest(resolve, package, text, length);
    }
    tb_free(text);
    return result;
}

static tb_dependencies_result tb_resolve_manifest(void *context, const char *module,
                                                  const char *version, const char *directory,
                                                  const tb_dependency_manifest **manifest,
                                                  char *message, size_t capacity)
{
    tb_resolve *const resolve = (tb_resolve *)context;
    tb_resolve_package *package = NULL;

    (void)message;
    (void)capacity;
    if (directory != NULL)
    {
        return tb_resolve_replacement(resolve, module, directory, manifest);
    }
    package = tb_resolve_find(resolve, module, version);
    if (package != NULL)
    {
        *manifest = &package->manifest;
        return TB_DEPENDENCIES_OK;
    }
    package = tb_resolve_add(resolve, module, version);
    *manifest = &package->manifest;
    if (tb_resolve_cached_manifest(resolve, package))
    {
        return TB_DEPENDENCIES_OK;
    }
    if (resolve->options->offline)
    {
        return tb_dependencies_say(TB_DEPENDENCIES_OFFLINE, resolve->message, resolve->capacity,
                                   "%s %s is not in the cache, and fetching is off: resolve once "
                                   "online",
                                   module, version);
    }
    tb_dependencies_manifest_release(&package->manifest);
    package->commit = NULL;
    package->repository = NULL;
    package->directory = NULL;
    return tb_resolve_fetch_manifest(resolve, package);
}

/* -------------------------------------------------------------------------
 * Updating the manifest.
 * ------------------------------------------------------------------------- */

/* The newest release of one major a list of versions holds, copied: a
 * version visited is valid only during its visit. */
typedef struct tb_resolve_newest
{
    tb_semver major;
    char best[TB_DEPENDENCIES_MESSAGE_CAPACITY];
} tb_resolve_newest;

static void tb_resolve_collect_version(void *context, const char *version)
{
    tb_resolve_newest *const newest = (tb_resolve_newest *)context;
    tb_semver parsed = TB_SEMVER_INIT;
    tb_semver current = TB_SEMVER_INIT;

    if (tb_semver_parse(version, &parsed, NULL) != TB_SEMVER_OK || parsed.prerelease_length > 0 ||
        parsed.major != newest->major.major)
    {
        return;
    }
    if (newest->best[0] == '\0' || (tb_semver_parse(newest->best, &current, NULL) == TB_SEMVER_OK &&
                                    tb_semver_compare(&parsed, &current) > 0))
    {
        (void)tb_fmt_buffer(newest->best, sizeof(newest->best), "%s", version);
    }
}

/* Whether a dependency is one the options move. */
static bool tb_resolve_updates(const tb_dependencies_options *options, const char *module)
{
    if (options->update == TB_DEPENDENCIES_UPDATE_ALL)
    {
        return true;
    }
    for (size_t index = 0; index < options->module_count; index++)
    {
        if (tb_str_equal(options->modules[index], module))
        {
            return true;
        }
    }
    return false;
}

/* Moves each dependency the options name to the newest release of its
 * major, in the document. `*changed` says whether any moved. */
static tb_dependencies_result tb_resolve_update(tb_resolve *resolve, tb_data_document *document,
                                                const tb_dependency_manifest *manifest,
                                                bool *changed)
{
    *changed = false;
    for (size_t index = 0; index < resolve->options->module_count; index++)
    {
        bool named = false;
        for (size_t at = 0; at < manifest->dependency_count && !named; at++)
        {
            named =
                tb_str_equal(manifest->dependencies[at].module, resolve->options->modules[index]);
        }
        if (!named)
        {
            return tb_dependencies_say(TB_DEPENDENCIES_NOT_FOUND, resolve->message,
                                       resolve->capacity,
                                       "the project does not depend on %s, so it cannot be updated",
                                       resolve->options->modules[index]);
        }
    }
    for (size_t index = 0; index < manifest->dependency_count; index++)
    {
        const tb_dependency *const dependency = &manifest->dependencies[index];
        tb_resolve_newest found = TB_ZERO;
        tb_dependencies_result result = TB_DEPENDENCIES_OK;

        if (!tb_resolve_updates(resolve->options, dependency->module) ||
            tb_semver_parse(dependency->version, &found.major, NULL) != TB_SEMVER_OK)
        {
            continue;
        }
        const tb_semver asked = found.major;
        result = tb_resolve_versions(resolve, dependency->module, tb_resolve_collect_version,
                                     &found, resolve->message, resolve->capacity);
        if (result != TB_DEPENDENCIES_OK)
        {
            return result;
        }
        tb_semver newest = TB_SEMVER_INIT;
        if (found.best[0] == '\0' || tb_semver_parse(found.best, &newest, NULL) != TB_SEMVER_OK ||
            tb_semver_compare(&newest, &asked) <= 0)
        {
            continue;
        }
        tb_dependency moved = *dependency;
        moved.version = tb_dependencies_keep(resolve->arena, found.best);
        result = tb_dependencies_manifest_set(document, &moved);
        if (result != TB_DEPENDENCIES_OK)
        {
            return result;
        }
        *changed = true;
    }
    return TB_DEPENDENCIES_OK;
}

/* Writes a document to a file, whole and at once. */
static tb_dependencies_result tb_resolve_save_document(tb_resolve *resolve,
                                                       const tb_data_document *document,
                                                       const char *path)
{
    tb_stream stream = {0};
    size_t length = 0;
    tb_dependencies_result result = TB_DEPENDENCIES_OK;

    tb_stream_open_buffer(NULL, &stream);
    if (tb_data_save(document, &stream) != TB_DATA_OK)
    {
        result = TB_DEPENDENCIES_OS_ERROR;
    }
    const unsigned char *const bytes = tb_stream_buffer_bytes(&stream, &length);
    if (result == TB_DEPENDENCIES_OK &&
        tb_fs_replace_file(tb_path_from_string(path), bytes, length) != TB_FS_OK)
    {
        result = TB_DEPENDENCIES_OS_ERROR;
    }
    (void)tb_stream_close(&stream);
    if (result != TB_DEPENDENCIES_OK)
    {
        return tb_dependencies_say(result, resolve->message, resolve->capacity,
                                   "could not write %s", path);
    }
    return TB_DEPENDENCIES_OK;
}

/* Writes a lock to a file, whole and at once. */
static tb_dependencies_result tb_resolve_save_lock(tb_resolve *resolve,
                                                   const tb_dependency_lock *lock, const char *path)
{
    tb_stream stream = {0};
    size_t length = 0;
    tb_dependencies_result result = TB_DEPENDENCIES_OK;

    tb_stream_open_buffer(NULL, &stream);
    result = tb_dependencies_lock_write(lock, &stream);
    const unsigned char *const bytes = tb_stream_buffer_bytes(&stream, &length);
    if (result == TB_DEPENDENCIES_OK &&
        tb_fs_replace_file(tb_path_from_string(path), bytes, length) != TB_FS_OK)
    {
        result = TB_DEPENDENCIES_OS_ERROR;
    }
    (void)tb_stream_close(&stream);
    if (result != TB_DEPENDENCIES_OK)
    {
        return tb_dependencies_say(result, resolve->message, resolve->capacity,
                                   "could not write %s", path);
    }
    return TB_DEPENDENCIES_OK;
}

/* -------------------------------------------------------------------------
 * The resolution.
 * ------------------------------------------------------------------------- */

static int tb_resolve_compare(const void *left, const void *right, void *context)
{
    (void)context;
    return tb_str_compare(((const tb_dependency_resolved *)left)->module,
                          ((const tb_dependency_resolved *)right)->module);
}

/* Puts a package's tree in the cache, checks it against the lock, and pins
 * it in the new lock. */
static tb_dependencies_result tb_resolve_pin(tb_resolve *resolve,
                                             const tb_dependency_selected *selected,
                                             const tb_dependency_lock *old,
                                             tb_dependency_lock *lock,
                                             tb_dependency_resolved *resolved)
{
    const tb_resolve_package *const package =
        tb_resolve_find(resolve, selected->module, selected->version);
    const tb_dependency_locked *const before = tb_dependencies_lock_find(old, selected->module);
    char tree[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    char directory[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    char checksum[TB_DEPENDENCIES_CHECKSUM_CAPACITY] = {0};
    tb_dependency_locked pinned = {0};
    tb_dependencies_result result = TB_DEPENDENCIES_OK;

    TB_ASSERT(package != NULL && package->commit != NULL);
    const bool same_version = before != NULL && tb_str_equal(before->version, selected->version);
    if (same_version && !tb_str_equal(before->commit, package->commit))
    {
        return tb_dependencies_say(
            TB_DEPENDENCIES_CHECKSUM_MISMATCH, resolve->message, resolve->capacity,
            "%s %s is now commit %s, but the lock pins %s: its tag was "
            "moved or its repository rewritten; never trust it, and find "
            "out why",
            selected->module, selected->version, package->commit, before->commit);
    }
    if (resolve->options->offline)
    {
        result = tb_dependencies_cache_find(resolve->cache, package->repository, package->commit,
                                            tree, sizeof(tree));
        if (result == TB_DEPENDENCIES_NOT_FOUND)
        {
            return tb_dependencies_say(TB_DEPENDENCIES_OFFLINE, resolve->message, resolve->capacity,
                                       "%s %s is not in the cache, and fetching is off: resolve "
                                       "once online",
                                       selected->module, selected->version);
        }
    }
    else
    {
        result = tb_dependencies_cache_fill(resolve->cache, resolve->source, package->repository,
                                            package->commit, tree, sizeof(tree), resolve->message,
                                            resolve->capacity);
    }
    if (result == TB_DEPENDENCIES_OK)
    {
        result = tb_dependencies_cache_checksum(resolve->cache, package->repository,
                                                package->commit, package->directory, checksum,
                                                resolve->message, resolve->capacity);
    }
    if (result != TB_DEPENDENCIES_OK)
    {
        return result;
    }
    if (same_version && !tb_str_equal(before->checksum, checksum))
    {
        return tb_dependencies_say(TB_DEPENDENCIES_CHECKSUM_MISMATCH, resolve->message,
                                   resolve->capacity,
                                   "%s %s has the checksum %s, but the lock says %s: its source "
                                   "changed since it was locked; never trust it, and find out why",
                                   selected->module, selected->version, checksum, before->checksum);
    }
    if (!tb_dependencies_join(directory, sizeof(directory), tree, package->directory))
    {
        return TB_DEPENDENCIES_TOO_LARGE;
    }
    pinned.module = selected->module;
    pinned.version = selected->version;
    pinned.commit = package->commit;
    pinned.checksum = checksum;
    pinned.kind = selected->kind;
    pinned.link = selected->link;
    tb_dependencies_lock_put(lock, &pinned);
    resolved->commit = tb_dependencies_keep(resolve->arena, package->commit);
    resolved->checksum = tb_dependencies_keep(resolve->arena, checksum);
    resolved->directory = tb_dependencies_keep(resolve->arena, directory);
    resolved->change = TB_DEPENDENCY_UNCHANGED;
    if (before == NULL)
    {
        resolved->change = TB_DEPENDENCY_NEW;
    }
    else if (!same_version)
    {
        resolved->change = TB_DEPENDENCY_MOVED;
        resolved->previous_version = tb_dependencies_keep(resolve->arena, before->version);
    }
    return TB_DEPENDENCIES_OK;
}

/* The packages of a selection, each pinned, and those the old lock held
 * that it does not. */
static tb_dependencies_result tb_resolve_pin_all(tb_resolve *resolve,
                                                 const tb_dependency_selection *selection,
                                                 const tb_dependency_lock *old,
                                                 tb_dependency_lock *lock,
                                                 tb_dependencies_resolution *resolution)
{
    const size_t selected_count = tb_dependencies_selection_count(selection);
    size_t removed = 0;

    for (size_t index = 0; index < tb_dependencies_lock_count(old); index++)
    {
        const tb_dependency_locked *const locked = tb_dependencies_lock_at(old, index);
        const tb_dependency_selected *const found =
            tb_dependencies_selection_find(selection, locked->module);
        removed += found == NULL ? 1u : 0u;
    }
    if (selected_count + removed > 0)
    {
        resolution->packages = (tb_dependency_resolved *)tb_calloc(selected_count + removed,
                                                                   sizeof(*resolution->packages));
    }
    for (size_t index = 0; index < selected_count; index++)
    {
        const tb_dependency_selected *const selected =
            tb_dependencies_selection_at(selection, index);
        tb_dependency_resolved *const resolved = &resolution->packages[resolution->count];
        tb_dependencies_result result = TB_DEPENDENCIES_OK;

        *resolved = TB_LITERAL(tb_dependency_resolved){0};
        resolved->module = tb_dependencies_keep(resolve->arena, selected->module);
        resolved->version = tb_dependencies_keep(resolve->arena, selected->version);
        resolved->kind = selected->kind;
        resolved->link = selected->link;
        resolved->test_only = selected->test_only;
        resolved->skipped = selected->skipped != NULL
                                ? tb_dependencies_keep(resolve->arena, selected->skipped)
                                : NULL;
        resolved->commit = "";
        resolved->checksum = "";
        resolution->count++;
        if (selected->replacement != NULL)
        {
            const tb_resolve_package *const package =
                tb_resolve_find(resolve, selected->module, NULL);
            resolved->directory = package != NULL ? package->directory : "";
            resolved->change = TB_DEPENDENCY_REPLACED;
            continue;
        }
        result = tb_resolve_pin(resolve, selected, old, lock, resolved);
        if (result != TB_DEPENDENCIES_OK)
        {
            return result;
        }
    }
    for (size_t index = 0; index < tb_dependencies_lock_count(old); index++)
    {
        const tb_dependency_locked *const locked = tb_dependencies_lock_at(old, index);
        const tb_dependency_selected *const found =
            tb_dependencies_selection_find(selection, locked->module);
        /* One the build still holds, if only from a directory, is listed
         * already. */
        if (found != NULL)
        {
            continue;
        }
        tb_dependency_resolved *const resolved = &resolution->packages[resolution->count];
        *resolved = TB_LITERAL(tb_dependency_resolved){0};
        resolved->module = tb_dependencies_keep(resolve->arena, locked->module);
        resolved->version = tb_dependencies_keep(resolve->arena, locked->version);
        resolved->commit = "";
        resolved->checksum = "";
        resolved->directory = "";
        resolved->kind = locked->kind;
        resolved->link = locked->link;
        resolved->change = TB_DEPENDENCY_REMOVED;
        resolution->count++;
    }
    return TB_DEPENDENCIES_OK;
}

/* Says the first way two locks differ, for a refusal to change one. */
static void tb_resolve_describe_change(const tb_dependency_lock *old,
                                       const tb_dependency_lock *lock, char *buffer,
                                       size_t capacity)
{
    for (size_t index = 0; index < tb_dependencies_lock_count(lock); index++)
    {
        const tb_dependency_locked *const now = tb_dependencies_lock_at(lock, index);
        const tb_dependency_locked *const before = tb_dependencies_lock_find(old, now->module);
        if (before == NULL)
        {
            (void)tb_fmt_buffer(buffer, capacity, "%s %s would be added", now->module,
                                now->version);
            return;
        }
        if (!tb_str_equal(before->version, now->version))
        {
            (void)tb_fmt_buffer(buffer, capacity, "%s would move from %s to %s", now->module,
                                before->version, now->version);
            return;
        }
        if (before->kind != now->kind || before->link != now->link)
        {
            (void)tb_fmt_buffer(buffer, capacity, "%s would be built another way", now->module);
            return;
        }
    }
    for (size_t index = 0; index < tb_dependencies_lock_count(old); index++)
    {
        const tb_dependency_locked *const before = tb_dependencies_lock_at(old, index);
        if (tb_dependencies_lock_find(lock, before->module) == NULL)
        {
            (void)tb_fmt_buffer(buffer, capacity, "%s would be removed", before->module);
            return;
        }
    }
    (void)tb_fmt_buffer(buffer, capacity, "it would change");
}

/* Reads the lock beside the project, or makes an empty one. */
static tb_dependencies_result tb_resolve_read_lock(tb_resolve *resolve, const char *path,
                                                   tb_dependency_lock **lock, bool *found)
{
    tb_fs_buffer text = {0};
    const tb_fs_result read =
        tb_fs_read_file(tb_path_from_string(path), NULL, TB_DEPENDENCIES_FILE_LIMIT, &text);
    tb_dependencies_result result = TB_DEPENDENCIES_OK;

    *found = read == TB_FS_OK;
    if (read == TB_FS_NOT_FOUND)
    {
        *lock = tb_dependencies_lock_create();
        return TB_DEPENDENCIES_OK;
    }
    if (read != TB_FS_OK)
    {
        return tb_dependencies_say(TB_DEPENDENCIES_OS_ERROR, resolve->message, resolve->capacity,
                                   "could not read %s: %s", path, tb_fs_result_name(read));
    }
    result = tb_dependencies_lock_read((const char *)text.data, text.length, lock, resolve->message,
                                       resolve->capacity);
    tb_fs_buffer_free(&text);
    return result;
}

/* Reads the project's manifest, as a document kept to be changed. */
static tb_dependencies_result tb_resolve_read_project(tb_resolve *resolve, const char *path,
                                                      tb_data_document **document)
{
    tb_fs_buffer text = {0};
    tb_data_load_options options = {0};
    tb_data_diagnostics *diagnostics = NULL;
    const tb_fs_result read =
        tb_fs_read_file(tb_path_from_string(path), NULL, TB_DEPENDENCIES_FILE_LIMIT, &text);
    tb_dependencies_result result = TB_DEPENDENCIES_OK;

    if (read != TB_FS_OK)
    {
        return tb_dependencies_say(read == TB_FS_NOT_FOUND ? TB_DEPENDENCIES_NOT_FOUND
                                                           : TB_DEPENDENCIES_OS_ERROR,
                                   resolve->message, resolve->capacity, "could not read %s: %s",
                                   path, tb_fs_result_name(read));
    }
    diagnostics = tb_data_diagnostics_create();
    options.file_name = path;
    options.format = "badger-project";
    options.stage = TB_DATA_STAGE_EDIT;
    if (tb_data_load(resolve->registry, (const char *)text.data, text.length, &options, document,
                     diagnostics) != TB_DATA_OK)
    {
        tb_data_diagnostic first = TB_ZERO;
        for (size_t index = 0; index < tb_data_diagnostics_count(diagnostics); index++)
        {
            tb_data_diagnostics_at(diagnostics, index, &first);
            if (first.severity == TB_DATA_ERROR)
            {
                break;
            }
        }
        result = tb_dependencies_say(TB_DEPENDENCIES_INVALID, resolve->message, resolve->capacity,
                                     "%s", first.message != NULL ? first.message : path);
    }
    tb_data_diagnostics_destroy(diagnostics);
    tb_fs_buffer_free(&text);
    return result;
}

/* Finishes the work: the lock compared, refused, or written. */
static tb_dependencies_result tb_resolve_settle(tb_resolve *resolve, const char *lock_path,
                                                const tb_dependency_lock *old, bool had_lock,
                                                const tb_dependency_lock *lock,
                                                tb_dependencies_resolution *resolution)
{
    char change[TB_DEPENDENCIES_MESSAGE_CAPACITY] = {0};
    const bool same = tb_dependencies_lock_equal(old, lock);

    if (same && (had_lock || tb_dependencies_lock_count(lock) == 0))
    {
        return TB_DEPENDENCIES_OK;
    }
    if (resolve->options->locked)
    {
        if (!had_lock)
        {
            return tb_dependencies_say(TB_DEPENDENCIES_LOCKED, resolve->message, resolve->capacity,
                                       "the project has no %s, and changing the lock is refused: "
                                       "resolve without --locked and commit the lock",
                                       TB_DEPENDENCIES_LOCK_FILE_NAME);
        }
        tb_resolve_describe_change(old, lock, change, sizeof(change));
        return tb_dependencies_say(TB_DEPENDENCIES_LOCKED, resolve->message, resolve->capacity,
                                   "%s would change, and changing it is refused: %s; resolve "
                                   "without --locked and commit the lock",
                                   TB_DEPENDENCIES_LOCK_FILE_NAME, change);
    }
    resolution->lock_written = true;
    return tb_resolve_save_lock(resolve, lock, lock_path);
}

/* The cache's directory and the source, from the options or by default. */
static tb_dependencies_result tb_resolve_prepare(tb_resolve *resolve, tb_dependency_git **git,
                                                 tb_data_registry **registry)
{
    char home[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    char store[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    tb_dependencies_result result = TB_DEPENDENCIES_OK;

    if (resolve->options->locked && resolve->options->update != TB_DEPENDENCIES_UPDATE_NONE)
    {
        return tb_dependencies_say(TB_DEPENDENCIES_INVALID, resolve->message, resolve->capacity,
                                   "an update changes the lock, which --locked refuses");
    }
    if (resolve->options->offline && resolve->options->update != TB_DEPENDENCIES_UPDATE_NONE)
    {
        return tb_dependencies_say(TB_DEPENDENCIES_OFFLINE, resolve->message, resolve->capacity,
                                   "an update asks for the newest versions, which fetching "
                                   "nothing cannot learn");
    }
    if (resolve->options->cache != NULL)
    {
        if (tb_fmt_buffer(resolve->cache, sizeof(resolve->cache), "%s", resolve->options->cache) >=
            sizeof(resolve->cache))
        {
            return TB_DEPENDENCIES_TOO_LARGE;
        }
    }
    else
    {
        result = tb_dependencies_home(home, sizeof(home));
        if (result != TB_DEPENDENCIES_OK)
        {
            return tb_dependencies_say(result, resolve->message, resolve->capacity,
                                       "there is no home directory for the cache: set "
                                       "BADGER_HOME");
        }
        if (!tb_dependencies_join(resolve->cache, sizeof(resolve->cache), home, "cache"))
        {
            return TB_DEPENDENCIES_TOO_LARGE;
        }
    }
    if (resolve->options->source == NULL)
    {
        if (!tb_dependencies_join(store, sizeof(store), resolve->cache, "git"))
        {
            return TB_DEPENDENCIES_TOO_LARGE;
        }
        *git = tb_dependencies_git_create(tb_vcs_git(), store);
        resolve->source = tb_dependencies_git_source(*git);
    }
    else
    {
        resolve->source = resolve->options->source;
    }
    if (resolve->options->registry == NULL)
    {
        *registry = tb_data_registry_create(NULL);
        if (tb_data_register_engine(*registry) != TB_DATA_OK)
        {
            /* coverage-off: the engine's own types are always registered */
            return TB_DEPENDENCIES_INVALID;
            /* coverage-on */
        }
        resolve->registry = *registry;
    }
    else
    {
        resolve->registry = resolve->options->registry;
    }
    return TB_DEPENDENCIES_OK;
}

static void tb_resolve_release(tb_resolve *resolve)
{
    for (size_t index = 0; index < tb_array_length(resolve->packages); index++)
    {
        tb_resolve_package *const package =
            *TB_ARRAY_AT(resolve->packages, tb_resolve_package *, index);
        tb_dependencies_manifest_release(&package->manifest);
        tb_free(package);
    }
    for (size_t index = 0; index < tb_array_length(resolve->repositories); index++)
    {
        tb_array_destroy(TB_ARRAY_AT(resolve->repositories, tb_resolve_repository, index)->tags);
    }
    tb_array_destroy(resolve->packages);
    tb_array_destroy(resolve->repositories);
}

tb_dependencies_result tb_dependencies_resolve(const char *directory,
                                               const tb_dependencies_options *options,
                                               tb_dependencies_resolution **resolution,
                                               char *message, size_t capacity)
{
    const tb_dependencies_options defaults = TB_DEPENDENCIES_OPTIONS_INIT;
    tb_resolve resolve = {0};
    tb_dependency_git *git = NULL;
    tb_data_registry *registry = NULL;
    tb_data_document *document = NULL;
    tb_dependency_manifest manifest = TB_DEPENDENCY_MANIFEST_INIT;
    tb_dependency_lock *old = NULL;
    tb_dependency_lock *lock = NULL;
    tb_dependency_selection *selection = NULL;
    tb_dependencies_resolution *made = NULL;
    tb_dependency_select_options select = TB_ZERO;
    tb_dependency_graph graph = {0};
    char manifest_path[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    char lock_path[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    bool had_lock = false;
    bool updated = false;
    tb_dependencies_result result = TB_DEPENDENCIES_OK;

    TB_ASSERT(directory != NULL && resolution != NULL);
    *resolution = NULL;
    resolve.project = directory;
    resolve.options = options != NULL ? options : &defaults;
    resolve.message = message;
    resolve.capacity = capacity;
    resolve.arena = tb_arena_create(TB_DEPENDENCIES_ARENA_CHUNK);
    resolve.packages = TB_ARRAY_CREATE(NULL, tb_resolve_package *);
    resolve.repositories = TB_ARRAY_CREATE(NULL, tb_resolve_repository);
    made = (tb_dependencies_resolution *)tb_calloc(1, sizeof(*made));
    if (!tb_dependencies_join(manifest_path, sizeof(manifest_path), directory,
                              TB_PROJECT_FILE_NAME) ||
        !tb_dependencies_join(lock_path, sizeof(lock_path), directory,
                              TB_DEPENDENCIES_LOCK_FILE_NAME))
    {
        result = TB_DEPENDENCIES_TOO_LARGE;
        goto cleanup;
    }
    result = tb_resolve_prepare(&resolve, &git, &registry);
    if (result == TB_DEPENDENCIES_OK)
    {
        result = tb_resolve_read_project(&resolve, manifest_path, &document);
    }
    if (result == TB_DEPENDENCIES_OK)
    {
        result = tb_resolve_read_lock(&resolve, lock_path, &old, &had_lock);
    }
    if (result != TB_DEPENDENCIES_OK)
    {
        goto cleanup;
    }
    tb_dependencies_manifest_from_document(document, &manifest);
    if (resolve.options->update != TB_DEPENDENCIES_UPDATE_NONE)
    {
        result = tb_resolve_update(&resolve, document, &manifest, &updated);
        if (result != TB_DEPENDENCIES_OK)
        {
            goto cleanup;
        }
        tb_dependencies_manifest_release(&manifest);
        tb_dependencies_manifest_from_document(document, &manifest);
    }
    graph.context = &resolve;
    graph.versions = tb_resolve_versions;
    graph.manifest = tb_resolve_manifest;
    select = resolve.options->select;
    if (select.lock == NULL && resolve.options->update == TB_DEPENDENCIES_UPDATE_NONE)
    {
        select.lock = old;
    }
    result = tb_dependencies_select(&manifest, &graph, &select, &selection, message, capacity);
    if (result != TB_DEPENDENCIES_OK)
    {
        goto cleanup;
    }
    lock = tb_dependencies_lock_create();
    result = tb_resolve_pin_all(&resolve, selection, old, lock, made);
    if (result == TB_DEPENDENCIES_OK)
    {
        result = tb_resolve_settle(&resolve, lock_path, old, had_lock, lock, made);
    }
    if (result == TB_DEPENDENCIES_OK && updated)
    {
        result = tb_resolve_save_document(&resolve, document, manifest_path);
    }
cleanup:
    if (result == TB_DEPENDENCIES_OK)
    {
        if (made->count > 1)
        {
            tb_sort(made->packages, made->count, sizeof(*made->packages), tb_resolve_compare, NULL);
        }
        made->arena = resolve.arena;
        resolve.arena = NULL;
        *resolution = made;
        made = NULL;
    }
    tb_dependencies_resolution_destroy(made);
    tb_dependencies_selection_destroy(selection);
    tb_dependencies_lock_destroy(lock);
    tb_dependencies_lock_destroy(old);
    tb_dependencies_manifest_release(&manifest);
    tb_data_document_destroy(document);
    tb_resolve_release(&resolve);
    tb_arena_destroy(resolve.arena);
    tb_data_registry_destroy(registry);
    tb_dependencies_git_destroy(git);
    return result;
}

void tb_dependencies_resolution_destroy(tb_dependencies_resolution *resolution)
{
    if (resolution == NULL)
    {
        return;
    }
    tb_free(resolution->packages);
    tb_arena_destroy(resolution->arena);
    tb_free(resolution);
}

size_t tb_dependencies_resolution_count(const tb_dependencies_resolution *resolution)
{
    TB_ASSERT(resolution != NULL);
    return resolution->count;
}

const tb_dependency_resolved *tb_dependencies_resolution_at(
    const tb_dependencies_resolution *resolution, size_t index)
{
    TB_ASSERT(resolution != NULL && index < resolution->count);
    return &resolution->packages[index];
}

bool tb_dependencies_resolution_lock_written(const tb_dependencies_resolution *resolution)
{
    TB_ASSERT(resolution != NULL);
    return resolution->lock_written;
}
