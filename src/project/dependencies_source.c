/* Dependencies: the sources of versions, git run through a version-control
 * backend, and one held in memory. */
#include "dependencies_internal.h"

#include "badger/assert.h"
#include "badger/fatal.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/size.h"
#include "badger/str.h"

#include <string.h>

/* Grows an array of `size`-byte elements so that one more fits. */
static void *tb_dependencies_grow(void *elements, size_t count, size_t *capacity, size_t size)
{
    size_t grown = 0;

    if (count < *capacity)
    {
        return elements;
    }
    if (!tb_size_grow(*capacity, count + 1u, size, &grown))
    {
        /* coverage-off: more elements than memory holds */
        tb_fatal("dependencies: a source of more entries than memory holds");
        /* coverage-on */
    }
    *capacity = grown;
    return tb_realloc_array(elements, grown, size);
}

/* -------------------------------------------------------------------------
 * git.
 * ------------------------------------------------------------------------- */

struct tb_dependency_git
{
    tb_dependency_source table;
    const tb_vcs_backend *backend;
    char *store;
};

/* Says that the backend cannot fetch, and how to make it. */
static tb_dependencies_result tb_dependencies_git_unusable(const tb_dependency_git *git,
                                                           char *message, size_t capacity)
{
    if (git->backend->list_tags == NULL || git->backend->fetch_commit == NULL ||
        git->backend->read_file == NULL || git->backend->export_tree == NULL)
    {
        return tb_dependencies_say(TB_DEPENDENCIES_UNAVAILABLE, message, capacity,
                                   "the %s backend cannot fetch packages", git->backend->name);
    }
    if (!git->backend->available(git->backend->context))
    {
        return tb_dependencies_say(TB_DEPENDENCIES_UNAVAILABLE, message, capacity,
                                   "%s is not installed: %s", git->backend->name,
                                   git->backend->install_hint != NULL ? git->backend->install_hint
                                                                      : "install it");
    }
    return TB_DEPENDENCIES_OK;
}

static tb_dependencies_result tb_dependencies_git_list_tags(void *context, const char *repository,
                                                            tb_dependency_tag_visitor *visit,
                                                            void *visit_context, char *message,
                                                            size_t capacity)
{
    tb_dependency_git *const git = (tb_dependency_git *)context;
    char url[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    char said[TB_VCS_MESSAGE_CAPACITY] = {0};
    tb_dependencies_result usable = TB_DEPENDENCIES_OK;

    if (git->backend->list_tags == NULL)
    {
        return tb_dependencies_git_unusable(git, message, capacity);
    }
    if (!tb_dependencies_repository_url(repository, url, sizeof(url)))
    {
        return tb_dependencies_say(TB_DEPENDENCIES_TOO_LARGE, message, capacity,
                                   "%s is too long a repository", repository);
    }
    if (git->backend->list_tags(git->backend->context, url, visit, visit_context, said,
                                sizeof(said)))
    {
        return TB_DEPENDENCIES_OK;
    }
    usable = tb_dependencies_git_unusable(git, message, capacity);
    if (usable != TB_DEPENDENCIES_OK)
    {
        return usable;
    }
    return tb_dependencies_say(TB_DEPENDENCIES_SOURCE_FAILED, message, capacity,
                               "could not list the versions of %s: %s", repository, said);
}

/* Makes the store of a repository hold a commit: `<store>/<repository>.git`. */
static tb_dependencies_result tb_dependencies_git_fetch(tb_dependency_git *git,
                                                        const char *repository, const char *commit,
                                                        char *store, size_t store_capacity,
                                                        char *message, size_t capacity)
{
    char url[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    char parent[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    char said[TB_VCS_MESSAGE_CAPACITY] = {0};
    tb_dependencies_result usable = tb_dependencies_git_unusable(git, message, capacity);

    if (usable != TB_DEPENDENCIES_OK)
    {
        return usable;
    }
    if (!tb_dependencies_repository_url(repository, url, sizeof(url)) ||
        tb_fmt_buffer(store, store_capacity, "%s/%s.git", git->store, repository) >=
            store_capacity ||
        !tb_dependencies_parent(store, parent, sizeof(parent)))
    {
        return tb_dependencies_say(TB_DEPENDENCIES_TOO_LARGE, message, capacity,
                                   "%s is too long a repository", repository);
    }
    if (tb_fs_make_directories(tb_path_from_string(parent)) != TB_FS_OK)
    {
        return tb_dependencies_say(TB_DEPENDENCIES_OS_ERROR, message, capacity, "could not make %s",
                                   parent);
    }
    if (!git->backend->fetch_commit(git->backend->context, url, store, commit, said, sizeof(said)))
    {
        return tb_dependencies_say(TB_DEPENDENCIES_SOURCE_FAILED, message, capacity,
                                   "could not fetch %s of %s: %s", commit, repository, said);
    }
    return TB_DEPENDENCIES_OK;
}

static tb_dependencies_result tb_dependencies_git_read_file(void *context, const char *repository,
                                                            const char *commit, const char *path,
                                                            char **text, size_t *length,
                                                            char *message, size_t capacity)
{
    tb_dependency_git *const git = (tb_dependency_git *)context;
    char store[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    char said[TB_VCS_MESSAGE_CAPACITY] = {0};
    bool missing = false;
    const tb_dependencies_result fetched =
        tb_dependencies_git_fetch(git, repository, commit, store, sizeof(store), message, capacity);

    if (fetched != TB_DEPENDENCIES_OK)
    {
        return fetched;
    }
    if (git->backend->read_file(git->backend->context, store, commit, path, text, length, &missing,
                                said, sizeof(said)))
    {
        return TB_DEPENDENCIES_OK;
    }
    if (missing)
    {
        return tb_dependencies_say(TB_DEPENDENCIES_NOT_FOUND, message, capacity,
                                   "%s at %s has no %s", repository, commit, path);
    }
    return tb_dependencies_say(TB_DEPENDENCIES_SOURCE_FAILED, message, capacity,
                               "could not read %s of %s at %s: %s", path, repository, commit, said);
}

static tb_dependencies_result tb_dependencies_git_export_tree(
    void *context, const char *repository, const char *commit, const char *directory,
    tb_dependency_path_visitor *executable, void *visit_context, char *message, size_t capacity)
{
    tb_dependency_git *const git = (tb_dependency_git *)context;
    char store[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
    char said[TB_VCS_MESSAGE_CAPACITY] = {0};
    const tb_dependencies_result fetched =
        tb_dependencies_git_fetch(git, repository, commit, store, sizeof(store), message, capacity);

    if (fetched != TB_DEPENDENCIES_OK)
    {
        return fetched;
    }
    if (!git->backend->export_tree(git->backend->context, store, commit, directory, executable,
                                   visit_context, said, sizeof(said)))
    {
        return tb_dependencies_say(TB_DEPENDENCIES_SOURCE_FAILED, message, capacity,
                                   "could not export %s of %s: %s", commit, repository, said);
    }
    return TB_DEPENDENCIES_OK;
}

tb_dependency_git *tb_dependencies_git_create(const tb_vcs_backend *backend, const char *store)
{
    tb_dependency_git *git = NULL;

    TB_ASSERT(backend != NULL && store != NULL && backend->available != NULL);
    git = (tb_dependency_git *)tb_calloc(1, sizeof(*git));
    git->backend = backend;
    git->store = tb_str_dup(NULL, store);
    git->table.name = backend->name;
    git->table.version = 1;
    git->table.context = git;
    git->table.list_tags = tb_dependencies_git_list_tags;
    git->table.read_file = tb_dependencies_git_read_file;
    git->table.export_tree = tb_dependencies_git_export_tree;
    return git;
}

void tb_dependencies_git_destroy(tb_dependency_git *git)
{
    if (git == NULL)
    {
        return;
    }
    tb_str_free(NULL, git->store);
    tb_free(git);
}

const tb_dependency_source *tb_dependencies_git_source(tb_dependency_git *git)
{
    TB_ASSERT(git != NULL);
    return &git->table;
}

/* -------------------------------------------------------------------------
 * Memory.
 * ------------------------------------------------------------------------- */

typedef struct tb_memory_file
{
    char *path;
    char *text;
    bool executable;
} tb_memory_file;

typedef struct tb_memory_commit
{
    char *name;
    tb_memory_file *files;
    size_t file_count;
    size_t file_capacity;
} tb_memory_commit;

typedef struct tb_memory_tag
{
    char *name;
    char *commit;
} tb_memory_tag;

typedef struct tb_memory_repository
{
    char *name;
    tb_memory_commit *commits;
    size_t commit_count;
    size_t commit_capacity;
    tb_memory_tag *tags;
    size_t tag_count;
    size_t tag_capacity;
} tb_memory_repository;

struct tb_dependency_memory
{
    tb_dependency_source table;
    tb_memory_repository *repositories;
    size_t repository_count;
    size_t repository_capacity;
    size_t calls;
};

static tb_memory_repository *tb_memory_find_repository(const tb_dependency_memory *memory,
                                                       const char *name)
{
    for (size_t index = 0; index < memory->repository_count; index++)
    {
        if (tb_str_equal(memory->repositories[index].name, name))
        {
            return &memory->repositories[index];
        }
    }
    return NULL;
}

static tb_memory_commit *tb_memory_find_commit(const tb_memory_repository *repository,
                                               const char *name)
{
    for (size_t index = 0; repository != NULL && index < repository->commit_count; index++)
    {
        if (tb_str_equal(repository->commits[index].name, name))
        {
            return &repository->commits[index];
        }
    }
    return NULL;
}

static tb_memory_repository *tb_memory_repository_of(tb_dependency_memory *memory, const char *name)
{
    tb_memory_repository *repository = tb_memory_find_repository(memory, name);

    if (repository != NULL)
    {
        return repository;
    }
    memory->repositories = (tb_memory_repository *)tb_dependencies_grow(
        memory->repositories, memory->repository_count, &memory->repository_capacity,
        sizeof(*memory->repositories));
    repository = &memory->repositories[memory->repository_count];
    *repository = TB_LITERAL(tb_memory_repository){0};
    repository->name = tb_str_dup(NULL, name);
    memory->repository_count++;
    return repository;
}

static tb_memory_commit *tb_memory_commit_of(tb_memory_repository *repository, const char *name)
{
    tb_memory_commit *commit = tb_memory_find_commit(repository, name);

    if (commit != NULL)
    {
        return commit;
    }
    repository->commits = (tb_memory_commit *)tb_dependencies_grow(
        repository->commits, repository->commit_count, &repository->commit_capacity,
        sizeof(*repository->commits));
    commit = &repository->commits[repository->commit_count];
    *commit = TB_LITERAL(tb_memory_commit){0};
    commit->name = tb_str_dup(NULL, name);
    repository->commit_count++;
    return commit;
}

void tb_dependencies_memory_add_file(tb_dependency_memory *memory, const char *repository,
                                     const char *commit, const char *path, const char *text,
                                     bool executable)
{
    tb_memory_commit *found = NULL;
    tb_memory_file *file = NULL;

    TB_ASSERT(memory != NULL && repository != NULL && commit != NULL && path != NULL &&
              text != NULL);
    found = tb_memory_commit_of(tb_memory_repository_of(memory, repository), commit);
    for (size_t index = 0; index < found->file_count && file == NULL; index++)
    {
        if (tb_str_equal(found->files[index].path, path))
        {
            file = &found->files[index];
            tb_str_free(NULL, file->text);
        }
    }
    if (file == NULL)
    {
        found->files = (tb_memory_file *)tb_dependencies_grow(
            found->files, found->file_count, &found->file_capacity, sizeof(*found->files));
        file = &found->files[found->file_count];
        file->path = tb_str_dup(NULL, path);
        found->file_count++;
    }
    file->text = tb_str_dup(NULL, text);
    file->executable = executable;
}

void tb_dependencies_memory_add_tag(tb_dependency_memory *memory, const char *repository,
                                    const char *tag, const char *commit)
{
    tb_memory_repository *found = NULL;

    TB_ASSERT(memory != NULL && repository != NULL && tag != NULL && commit != NULL);
    found = tb_memory_repository_of(memory, repository);
    for (size_t index = 0; index < found->tag_count; index++)
    {
        if (tb_str_equal(found->tags[index].name, tag))
        {
            tb_str_free(NULL, found->tags[index].commit);
            found->tags[index].commit = tb_str_dup(NULL, commit);
            return;
        }
    }
    found->tags = (tb_memory_tag *)tb_dependencies_grow(found->tags, found->tag_count,
                                                        &found->tag_capacity, sizeof(*found->tags));
    found->tags[found->tag_count].name = tb_str_dup(NULL, tag);
    found->tags[found->tag_count].commit = tb_str_dup(NULL, commit);
    found->tag_count++;
}

static tb_dependencies_result tb_memory_list_tags(void *context, const char *repository,
                                                  tb_dependency_tag_visitor *visit,
                                                  void *visit_context, char *message,
                                                  size_t capacity)
{
    tb_dependency_memory *const memory = (tb_dependency_memory *)context;
    const tb_memory_repository *const found = tb_memory_find_repository(memory, repository);

    memory->calls++;
    if (found == NULL)
    {
        return tb_dependencies_say(TB_DEPENDENCIES_NOT_FOUND, message, capacity,
                                   "there is no repository %s", repository);
    }
    for (size_t index = 0; index < found->tag_count; index++)
    {
        visit(visit_context, found->tags[index].name, found->tags[index].commit);
    }
    return TB_DEPENDENCIES_OK;
}

static tb_dependencies_result tb_memory_read_file(void *context, const char *repository,
                                                  const char *commit, const char *path, char **text,
                                                  size_t *length, char *message, size_t capacity)
{
    tb_dependency_memory *const memory = (tb_dependency_memory *)context;
    const tb_memory_commit *const found =
        tb_memory_find_commit(tb_memory_find_repository(memory, repository), commit);

    memory->calls++;
    for (size_t index = 0; found != NULL && index < found->file_count; index++)
    {
        if (tb_str_equal(found->files[index].path, path))
        {
            *length = tb_str_length(found->files[index].text);
            *text = tb_str_dup(NULL, found->files[index].text);
            return TB_DEPENDENCIES_OK;
        }
    }
    return tb_dependencies_say(TB_DEPENDENCIES_NOT_FOUND, message, capacity, "%s at %s has no %s",
                               repository, commit, path);
}

static tb_dependencies_result tb_memory_export_tree(void *context, const char *repository,
                                                    const char *commit, const char *directory,
                                                    tb_dependency_path_visitor *executable,
                                                    void *visit_context, char *message,
                                                    size_t capacity)
{
    tb_dependency_memory *const memory = (tb_dependency_memory *)context;
    const tb_memory_commit *const found =
        tb_memory_find_commit(tb_memory_find_repository(memory, repository), commit);

    memory->calls++;
    if (found == NULL)
    {
        return tb_dependencies_say(TB_DEPENDENCIES_NOT_FOUND, message, capacity,
                                   "%s has no commit %s", repository, commit);
    }
    for (size_t index = 0; index < found->file_count; index++)
    {
        const tb_memory_file *const file = &found->files[index];
        char path[TB_DEPENDENCIES_PATH_CAPACITY] = {0};
        char parent[TB_DEPENDENCIES_PATH_CAPACITY] = {0};

        if (!tb_dependencies_join(path, sizeof(path), directory, file->path) ||
            !tb_dependencies_parent(path, parent, sizeof(parent)))
        {
            return tb_dependencies_say(TB_DEPENDENCIES_TOO_LARGE, message, capacity,
                                       "%s is too long a path", file->path);
        }
        if (tb_fs_make_directories(tb_path_from_string(parent)) != TB_FS_OK ||
            tb_fs_write_file_cached(tb_path_from_string(path), file->text,
                                    tb_str_length(file->text)) != TB_FS_OK)
        {
            return tb_dependencies_say(TB_DEPENDENCIES_OS_ERROR, message, capacity,
                                       "could not write %s", path);
        }
        if (file->executable)
        {
            executable(visit_context, file->path);
        }
    }
    return TB_DEPENDENCIES_OK;
}

tb_dependency_memory *tb_dependencies_memory_create(void)
{
    tb_dependency_memory *const memory = (tb_dependency_memory *)tb_calloc(1, sizeof(*memory));

    memory->table.name = "memory";
    memory->table.version = 1;
    memory->table.context = memory;
    memory->table.list_tags = tb_memory_list_tags;
    memory->table.read_file = tb_memory_read_file;
    memory->table.export_tree = tb_memory_export_tree;
    return memory;
}

void tb_dependencies_memory_destroy(tb_dependency_memory *memory)
{
    if (memory == NULL)
    {
        return;
    }
    for (size_t at = 0; at < memory->repository_count; at++)
    {
        tb_memory_repository *const repository = &memory->repositories[at];
        for (size_t index = 0; index < repository->commit_count; index++)
        {
            tb_memory_commit *const commit = &repository->commits[index];
            for (size_t file = 0; file < commit->file_count; file++)
            {
                tb_str_free(NULL, commit->files[file].path);
                tb_str_free(NULL, commit->files[file].text);
            }
            tb_free(commit->files);
            tb_str_free(NULL, commit->name);
        }
        for (size_t index = 0; index < repository->tag_count; index++)
        {
            tb_str_free(NULL, repository->tags[index].name);
            tb_str_free(NULL, repository->tags[index].commit);
        }
        tb_free(repository->commits);
        tb_free(repository->tags);
        tb_str_free(NULL, repository->name);
    }
    tb_free(memory->repositories);
    tb_free(memory);
}

size_t tb_dependencies_memory_calls(const tb_dependency_memory *memory)
{
    TB_ASSERT(memory != NULL);
    return memory->calls;
}

const tb_dependency_source *tb_dependencies_memory_source(tb_dependency_memory *memory)
{
    TB_ASSERT(memory != NULL);
    return &memory->table;
}
