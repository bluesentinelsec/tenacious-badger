/* Dependencies: the cache under BADGER_HOME, one read-only tree a commit of
 * a repository, shared by every package of it, and written whole. */
#include "dependencies_internal.h"

#include "badger/assert.h"
#include "badger/environment.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <string.h>

/* What follows a tree's directory in the name of the file that lists its
 * executable files. */
#define TB_DEPENDENCIES_EXECUTABLES ".executables"

tb_dependencies_result tb_dependencies_home(char *buffer, size_t capacity)
{
    static const char *const homes[] = {"HOME", "USERPROFILE"};
    char home[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    size_t length = 0;

    TB_ASSERT(buffer != NULL);
    const tb_environment_result set = tb_environment_get("BADGER_HOME", buffer, capacity, &length);
    if (set == TB_ENVIRONMENT_OK && length > 0)
    {
        return TB_DEPENDENCIES_OK;
    }
    if (set == TB_ENVIRONMENT_BUFFER_TOO_SMALL)
    {
        return TB_DEPENDENCIES_TOO_LARGE;
    }
    for (size_t index = 0; index < TB_DEPENDENCIES_COUNT_OF(homes); index++)
    {
        if (tb_environment_get(homes[index], home, sizeof(home), &length) == TB_ENVIRONMENT_OK &&
            length > 0)
        {
            return tb_dependencies_join(buffer, capacity, home, ".badger")
                       ? TB_DEPENDENCIES_OK
                       : TB_DEPENDENCIES_TOO_LARGE;
        }
    }
    return TB_DEPENDENCIES_NOT_FOUND;
}

/* `<cache>/source/<repository>/<commit>`. */
static bool tb_dependencies_tree_path(const char *cache, const char *repository, const char *commit,
                                      char *tree, size_t capacity)
{
    return tb_fmt_buffer(tree, capacity, "%s/source/%s/%s", cache, repository, commit) < capacity;
}

tb_dependencies_result tb_dependencies_cache_find(const char *cache, const char *repository,
                                                  const char *commit, char *tree, size_t capacity)
{
    tb_fs_info info = TB_ZERO;

    TB_ASSERT(cache != NULL && repository != NULL && commit != NULL && tree != NULL);
    if (!tb_dependencies_tree_path(cache, repository, commit, tree, capacity))
    {
        return TB_DEPENDENCIES_TOO_LARGE;
    }
    if (tb_fs_query(tb_path_from_string(tree), &info) != TB_FS_OK || info.kind != TB_FS_DIRECTORY)
    {
        return TB_DEPENDENCIES_NOT_FOUND;
    }
    return TB_DEPENDENCIES_OK;
}

/* The executable files an export named, one path a line. */
typedef struct tb_dependencies_listing
{
    char *text;
    size_t length;
    size_t capacity;
} tb_dependencies_listing;

static void tb_dependencies_listing_add(void *context, const char *path)
{
    tb_dependencies_listing *const listing = (tb_dependencies_listing *)context;
    const size_t length = tb_str_length(path);
    const size_t needed = listing->length + length + 2u;

    if (needed > listing->capacity)
    {
        size_t capacity = listing->capacity > 0 ? listing->capacity : 256u;
        while (capacity < needed)
        {
            capacity *= 2u;
        }
        listing->text = (char *)tb_realloc(listing->text, capacity);
        listing->capacity = capacity;
    }
    memcpy(listing->text + listing->length, path, length);
    listing->text[listing->length + length] = '\n';
    listing->length += length + 1u;
    listing->text[listing->length] = '\0';
}

/* Makes every file under `path` read-only. */
static bool tb_dependencies_protect(const char *path)
{
    tb_directory directory = {0};
    char name[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    size_t required = 0;
    tb_fs_info info = TB_ZERO;
    bool protected_all = true;

    if (tb_fs_query(tb_path_from_string(path), &info) != TB_FS_OK)
    {
        return false;
    }
    if (info.kind == TB_FS_REGULAR)
    {
        return tb_fs_set_read_only(tb_path_from_string(path), true) == TB_FS_OK;
    }
    if (info.kind != TB_FS_DIRECTORY ||
        tb_directory_open(tb_path_from_string(path), &directory) != TB_FS_OK)
    {
        return info.kind != TB_FS_DIRECTORY;
    }
    while (tb_directory_next(&directory, name, sizeof(name), &required) == TB_FS_OK)
    {
        char child[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
        if (!tb_dependencies_join(child, sizeof(child), path, name) ||
            !tb_dependencies_protect(child))
        {
            protected_all = false;
        }
    }
    (void)tb_directory_close(&directory);
    return protected_all;
}

tb_dependencies_result tb_dependencies_cache_fill(const char *cache,
                                                  const tb_dependency_source *source,
                                                  const char *repository, const char *commit,
                                                  char *tree, size_t capacity, char *message,
                                                  size_t message_capacity)
{
    char parent[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    char staging[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    char executables[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    tb_dependencies_listing listing = {0};
    tb_dependencies_result result = TB_DEPENDENCIES_OK;
    tb_fs_result renamed = TB_FS_OK;

    TB_ASSERT(cache != NULL && source != NULL && repository != NULL && commit != NULL &&
              tree != NULL);
    result = tb_dependencies_cache_find(cache, repository, commit, tree, capacity);
    if (result != TB_DEPENDENCIES_NOT_FOUND)
    {
        return result;
    }
    if (!tb_dependencies_parent(tree, parent, sizeof(parent)) ||
        tb_fmt_buffer(executables, sizeof(executables), "%s%s", tree,
                      TB_DEPENDENCIES_EXECUTABLES) >= sizeof(executables))
    {
        return tb_dependencies_say(TB_DEPENDENCIES_TOO_LARGE, message, message_capacity,
                                   "the cache's path for %s is too long", repository);
    }
    /* The tree is exported beside its place, under a name of its own, so
     * that what is at its place is always whole. */
    if (tb_fs_make_directories(tb_path_from_string(parent)) != TB_FS_OK ||
        tb_fs_temp_directory(tb_path_from_string(parent), staging, sizeof(staging)) != TB_FS_OK)
    {
        return tb_dependencies_say(TB_DEPENDENCIES_OS_ERROR, message, message_capacity,
                                   "could not write in the cache, %s", parent);
    }
    result = source->export_tree(source->context, repository, commit, staging,
                                 tb_dependencies_listing_add, &listing, message, message_capacity);
    if (result != TB_DEPENDENCIES_OK)
    {
        goto cleanup;
    }
    /* The listing is in place before its tree, so that a reader that finds
     * the tree finds the listing. Two processes write the same bytes. */
    if (tb_fs_replace_file_cached(tb_path_from_string(executables),
                                  listing.text != NULL ? listing.text : "",
                                  listing.length) != TB_FS_OK ||
        !tb_dependencies_protect(staging))
    {
        result = tb_dependencies_say(TB_DEPENDENCIES_OS_ERROR, message, message_capacity,
                                     "could not write %s in the cache", executables);
        goto cleanup;
    }
    renamed = tb_fs_rename(tb_path_from_string(staging), tb_path_from_string(tree));
    if (renamed == TB_FS_OK)
    {
        staging[0] = '\0';
        goto cleanup;
    }
    if (tb_dependencies_cache_find(cache, repository, commit, tree, capacity) == TB_DEPENDENCIES_OK)
    {
        /* Another process put the same tree in place first. */
        goto cleanup;
    }
    result = tb_dependencies_say(TB_DEPENDENCIES_OS_ERROR, message, message_capacity,
                                 "could not move %s into the cache: %s", staging,
                                 tb_fs_result_name(renamed));
cleanup:
    if (staging[0] != '\0')
    {
        tb_dependencies_remove_tree(staging);
    }
    tb_free(listing.text);
    return result;
}

/* Says whether a file of a package is executable, from its tree's listing. */
typedef struct tb_dependencies_executables
{
    const char *listing; /* One repository path a line. */
    size_t length;
    const char *directory; /* The package's directory in the repository; "" for its root. */
} tb_dependencies_executables;

static bool tb_dependencies_listed(void *context, const char *path)
{
    const tb_dependencies_executables *const executables =
        (const tb_dependencies_executables *)context;
    char full[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    size_t begin = 0;

    if (executables->directory[0] == '\0')
    {
        (void)tb_fmt_buffer(full, sizeof(full), "%s", path);
    }
    else if (!tb_dependencies_join(full, sizeof(full), executables->directory, path))
    {
        return false;
    }
    const size_t length = tb_str_length(full);
    while (begin < executables->length)
    {
        size_t end = tb_str_find_char(executables->listing, begin, executables->length, '\n');
        if (end == TB_STR_NOT_FOUND)
        {
            end = executables->length;
        }
        if (end - begin == length && memcmp(executables->listing + begin, full, length) == 0)
        {
            return true;
        }
        begin = end + 1u;
    }
    return false;
}

tb_dependencies_result tb_dependencies_cache_checksum(
    const char *cache, const char *repository, const char *commit, const char *directory,
    char checksum[TB_DEPENDENCIES_CHECKSUM_CAPACITY], char *message, size_t message_capacity)
{
    char tree[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    char package[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    char executables_path[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    tb_fs_buffer listing = {0};
    tb_dependencies_executables executables = {0};
    tb_dependencies_result result = TB_DEPENDENCIES_OK;
    const char *const within = directory != NULL ? directory : "";

    TB_ASSERT(checksum != NULL);
    result = tb_dependencies_cache_find(cache, repository, commit, tree, sizeof(tree));
    if (result != TB_DEPENDENCIES_OK)
    {
        return tb_dependencies_say(result, message, message_capacity,
                                   "%s at %s is not in the cache", repository, commit);
    }
    if (!tb_dependencies_join(package, sizeof(package), tree, within) ||
        tb_fmt_buffer(executables_path, sizeof(executables_path), "%s%s", tree,
                      TB_DEPENDENCIES_EXECUTABLES) >= sizeof(executables_path))
    {
        return tb_dependencies_say(TB_DEPENDENCIES_TOO_LARGE, message, message_capacity,
                                   "the cache's path for %s is too long", repository);
    }
    if (tb_fs_read_file(tb_path_from_string(executables_path), NULL, TB_DEPENDENCIES_FILE_LIMIT,
                        &listing) != TB_FS_OK)
    {
        return tb_dependencies_say(TB_DEPENDENCIES_OS_ERROR, message, message_capacity,
                                   "could not read %s", executables_path);
    }
    executables.listing = (const char *)listing.data;
    executables.length = listing.length;
    executables.directory = within;
    result = tb_dependencies_checksum_directory(package, tb_dependencies_listed, &executables,
                                                checksum, message, message_capacity);
    tb_fs_buffer_free(&listing);
    return result;
}

tb_dependencies_result tb_dependencies_cache_verify(const char *cache, const char *repository,
                                                    const char *commit, const char *directory,
                                                    const char *expected, char *message,
                                                    size_t message_capacity)
{
    char checksum[TB_DEPENDENCIES_CHECKSUM_CAPACITY] = {0};
    tb_dependencies_result result = TB_DEPENDENCIES_OK;

    TB_ASSERT(expected != NULL);
    result = tb_dependencies_cache_checksum(cache, repository, commit, directory, checksum, message,
                                            message_capacity);
    if (result != TB_DEPENDENCIES_OK)
    {
        return result;
    }
    if (!tb_str_equal(checksum, expected))
    {
        return tb_dependencies_say(TB_DEPENDENCIES_CHECKSUM_MISMATCH, message, message_capacity,
                                   "%s%s%s at %s is %s, but the lock says %s: the source changed "
                                   "since it was locked; never trust it, and find out why",
                                   repository, directory != NULL && directory[0] != '\0' ? "/" : "",
                                   directory != NULL ? directory : "", commit, checksum, expected);
    }
    return TB_DEPENDENCIES_OK;
}
