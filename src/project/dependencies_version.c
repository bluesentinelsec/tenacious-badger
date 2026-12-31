/* Dependencies: the results' names, versions from tags, module paths split
 * into repositories, and the helpers the module's sources share. */
#include "dependencies_internal.h"

#include "badger/assert.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/naming.h"
#include "badger/str.h"
#include "badger/system.h"

#include <string.h>

/* Elements of a module path at most: a host, a user, a repository and a
 * deep directory. */
#define TB_DEPENDENCIES_MOST_ELEMENTS 64u

/* -------------------------------------------------------------------------
 * Shared helpers.
 * ------------------------------------------------------------------------- */

tb_dependencies_result tb_dependencies_say(tb_dependencies_result result, char *message,
                                           size_t capacity, const char *format, ...)
{
    va_list arguments;

    if (message == NULL || capacity == 0)
    {
        return result;
    }
    va_start(arguments, format);
    (void)tb_fmt_vbuffer(message, capacity, format, arguments);
    va_end(arguments);
    return result;
}

const char *tb_dependencies_keep(tb_arena *arena, const char *text)
{
    const char *const source = text != NULL ? text : "";
    const size_t length = tb_str_length(source);
    char *const copy = (char *)tb_arena_alloc(arena, length + 1u, 1);

    memcpy(copy, source, length + 1u);
    return copy;
}

bool tb_dependencies_join(char *buffer, size_t capacity, const char *first, const char *second)
{
    size_t written = 0;

    if (second == NULL || second[0] == '\0')
    {
        written = tb_fmt_buffer(buffer, capacity, "%s", first);
    }
    else
    {
        written = tb_fmt_buffer(buffer, capacity, "%s/%s", first, second);
    }
    return written < capacity;
}

bool tb_dependencies_parent(const char *path, char *buffer, size_t capacity)
{
    const size_t cut = tb_str_rfind_any(path, 0, TB_STR_END, "/\\");

    if (cut == TB_STR_NOT_FOUND || cut == 0)
    {
        return false;
    }
    return tb_fmt_buffer(buffer, capacity, "%.*s", (int)cut, path) < capacity;
}

bool tb_dependencies_exists(const char *path)
{
    tb_fs_info info = TB_ZERO;
    return tb_fs_query(tb_path_from_string(path), &info) == TB_FS_OK;
}

void tb_dependencies_remove_tree(const char *path)
{
    tb_directory directory = {0};
    char name[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    size_t required = 0;
    tb_fs_info info = TB_ZERO;
    const tb_path_view view = tb_path_from_string(path);

    if (tb_fs_query(view, &info) != TB_FS_OK)
    {
        return;
    }
    if (info.kind == TB_FS_DIRECTORY && tb_directory_open(view, &directory) == TB_FS_OK)
    {
        while (tb_directory_next(&directory, name, sizeof(name), &required) == TB_FS_OK)
        {
            char child[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
            if (tb_dependencies_join(child, sizeof(child), path, name))
            {
                tb_dependencies_remove_tree(child);
            }
        }
        (void)tb_directory_close(&directory);
    }
    if (info.kind == TB_FS_REGULAR)
    {
        (void)tb_fs_set_read_only(view, false);
    }
    (void)tb_fs_remove(view);
}

tb_dependency_scope tb_dependencies_platform_scope(tb_dependency_platform platform)
{
    tb_system_os os = TB_ZERO;

    switch (platform)
    {
    case TB_DEPENDENCY_PLATFORM_WINDOWS:
        return TB_DEPENDENCY_SCOPE_WINDOWS;
    case TB_DEPENDENCY_PLATFORM_MACOS:
        return TB_DEPENDENCY_SCOPE_MACOS;
    case TB_DEPENDENCY_PLATFORM_LINUX:
        return TB_DEPENDENCY_SCOPE_LINUX;
    case TB_DEPENDENCY_PLATFORM_HOST:
    default:
        break;
    }
    if (tb_system_get_os(&os) == TB_SYSTEM_OK)
    {
        if (tb_str_equal(os.name, "Windows"))
        {
            return TB_DEPENDENCY_SCOPE_WINDOWS;
        }
        if (tb_str_equal(os.name, "macOS"))
        {
            return TB_DEPENDENCY_SCOPE_MACOS;
        }
        if (tb_str_equal(os.name, "Linux"))
        {
            return TB_DEPENDENCY_SCOPE_LINUX;
        }
    }
    /* A platform of none of the three follows no platform's dependencies. */
    return TB_DEPENDENCY_SCOPE_BUILD;
}

/* -------------------------------------------------------------------------
 * Results.
 * ------------------------------------------------------------------------- */

const char *tb_dependencies_result_name(tb_dependencies_result result)
{
    switch (result)
    {
    case TB_DEPENDENCIES_OK:
        return "ok";
    case TB_DEPENDENCIES_INVALID:
        return "invalid argument";
    case TB_DEPENDENCIES_NOT_FOUND:
        return "not found";
    case TB_DEPENDENCIES_CONFLICT:
        return "two major versions";
    case TB_DEPENDENCIES_RETRACTED:
        return "retracted";
    case TB_DEPENDENCIES_ENGINE_TOO_OLD:
        return "engine too old";
    case TB_DEPENDENCIES_CHECKSUM_MISMATCH:
        return "checksum mismatch";
    case TB_DEPENDENCIES_LOCKED:
        return "lock would change";
    case TB_DEPENDENCIES_OFFLINE:
        return "not in the cache";
    case TB_DEPENDENCIES_UNAVAILABLE:
        return "unavailable";
    case TB_DEPENDENCIES_SOURCE_FAILED:
        return "source failed";
    case TB_DEPENDENCIES_TOO_LARGE:
        return "too large";
    case TB_DEPENDENCIES_OS_ERROR:
        return "operating system error";
    default:
        return "unknown result";
    }
}

/* -------------------------------------------------------------------------
 * Versions from tags.
 * ------------------------------------------------------------------------- */

bool tb_dependencies_tag_version(const char *tag, const char *directory, tb_semver *version)
{
    const char *rest = tag;

    TB_ASSERT(tag != NULL && version != NULL);
    *version = TB_LITERAL(tb_semver) TB_SEMVER_INIT;
    if (directory != NULL && directory[0] != '\0')
    {
        const size_t length = tb_str_length(directory);
        if (!tb_str_starts_with(tag, directory) || tag[length] != '/')
        {
            return false;
        }
        rest = tag + length + 1u;
    }
    if (rest[0] != 'v')
    {
        return false;
    }
    if (tb_semver_parse(rest + 1, version, NULL) != TB_SEMVER_OK || version->build_length > 0)
    {
        *version = TB_LITERAL(tb_semver) TB_SEMVER_INIT;
        return false;
    }
    return true;
}

bool tb_dependencies_tag_name(const char *directory, const char *version, char *buffer,
                              size_t capacity)
{
    size_t written = 0;

    TB_ASSERT(version != NULL && buffer != NULL);
    if (directory != NULL && directory[0] != '\0')
    {
        written = tb_fmt_buffer(buffer, capacity, "%s/v%s", directory, version);
    }
    else
    {
        written = tb_fmt_buffer(buffer, capacity, "v%s", version);
    }
    return written < capacity;
}

/* -------------------------------------------------------------------------
 * Module paths.
 * ------------------------------------------------------------------------- */

/* Hosts whose repositories are always `host/user/repository`. */
static const char *const tb_dependencies_known_hosts[] = {"github.com", "gitlab.com",
                                                          "codeberg.org", "bitbucket.org"};

static bool tb_dependencies_known_host(const char *module, size_t host_length)
{
    for (size_t index = 0; index < TB_DEPENDENCIES_COUNT_OF(tb_dependencies_known_hosts); index++)
    {
        const char *const host = tb_dependencies_known_hosts[index];
        if (tb_str_length(host) == host_length && tb_str_starts_with(module, host))
        {
            return true;
        }
    }
    return false;
}

/* Writes the first `count` elements of `module`, whose element ends are
 * `ends`, as the repository, and the rest as the directory. */
static tb_dependencies_result tb_dependencies_write_split(
    const char *module, const size_t *ends, size_t element_count, size_t count, char *repository,
    size_t repository_capacity, char *directory, size_t directory_capacity)
{
    const size_t cut = ends[count - 1u];
    const char *const rest = count < element_count ? module + cut + 1u : "";

    if (tb_fmt_buffer(repository, repository_capacity, "%.*s", (int)cut, module) >=
            repository_capacity ||
        tb_fmt_buffer(directory, directory_capacity, "%s", rest) >= directory_capacity)
    {
        return TB_DEPENDENCIES_TOO_LARGE;
    }
    return TB_DEPENDENCIES_OK;
}

/* A tag visitor that keeps nothing: probing asks only whether there are any. */
static void tb_dependencies_ignore_tag(void *context, const char *tag, const char *commit)
{
    (void)context;
    (void)tag;
    (void)commit;
}

tb_dependencies_result tb_dependencies_split_module(const char *module,
                                                    const tb_dependency_source *source,
                                                    char *repository, size_t repository_capacity,
                                                    char *directory, size_t directory_capacity,
                                                    char *message, size_t message_capacity)
{
    size_t ends[TB_DEPENDENCIES_MOST_ELEMENTS] = {0};
    size_t element_count = 0;
    const size_t length = module != NULL ? tb_str_length(module) : 0;
    char candidate[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    char said[TB_DEPENDENCIES_MESSAGE_CAPACITY] = {0};

    TB_ASSERT(module != NULL && repository != NULL && directory != NULL);
    if (tb_name_check_module(module) != TB_NAME_OK)
    {
        return tb_dependencies_say(TB_DEPENDENCIES_INVALID, message, message_capacity,
                                   "\"%s\" is not a module path such as github.com/user/name",
                                   module);
    }
    for (size_t index = 0; index <= length; index++)
    {
        if (module[index] != '/' && module[index] != '\0')
        {
            continue;
        }
        if (element_count == TB_DEPENDENCIES_MOST_ELEMENTS)
        {
            return tb_dependencies_say(TB_DEPENDENCIES_TOO_LARGE, message, message_capacity,
                                       "%s has more than %u elements", module,
                                       (unsigned)TB_DEPENDENCIES_MOST_ELEMENTS);
        }
        ends[element_count] = index;
        element_count++;
    }
    if (tb_dependencies_known_host(module, ends[0]))
    {
        if (element_count < 3)
        {
            return tb_dependencies_say(TB_DEPENDENCIES_INVALID, message, message_capacity,
                                       "%s names no repository: on %.*s a module path is "
                                       "host/user/repository",
                                       module, (int)ends[0], module);
        }
        return tb_dependencies_write_split(module, ends, element_count, 3, repository,
                                           repository_capacity, directory, directory_capacity);
    }
    if (source == NULL)
    {
        return tb_dependencies_write_split(module, ends, element_count, element_count, repository,
                                           repository_capacity, directory, directory_capacity);
    }
    /* Another host: the longest prefix the source has is the repository. */
    for (size_t count = element_count; count >= 2; count--)
    {
        (void)tb_fmt_buffer(candidate, sizeof(candidate), "%.*s", (int)ends[count - 1u], module);
        if (source->list_tags(source->context, candidate, tb_dependencies_ignore_tag, NULL, said,
                              sizeof(said)) == TB_DEPENDENCIES_OK)
        {
            return tb_dependencies_write_split(module, ends, element_count, count, repository,
                                               repository_capacity, directory, directory_capacity);
        }
    }
    return tb_dependencies_say(TB_DEPENDENCIES_NOT_FOUND, message, message_capacity,
                               "no prefix of %s is a repository: %s", module, said);
}

bool tb_dependencies_repository_url(const char *repository, char *buffer, size_t capacity)
{
    TB_ASSERT(repository != NULL && buffer != NULL);
    return tb_fmt_buffer(buffer, capacity, "https://%s.git", repository) < capacity;
}
