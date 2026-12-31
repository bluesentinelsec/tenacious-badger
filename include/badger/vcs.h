/** @file vcs.h
 * @brief Version control, through backends: a function table for each
 * system, chosen by name, as `badger new --vcs` chooses one.
 *
 * `badger new` makes a project's repository, and `badger get` will fetch
 * packages from them (decision 0010). Neither knows which system it talks
 * to: each goes through a backend, a table of the operations a project
 * needs, found by name in a registry. Two are built in:
 * - `git`, which runs the user's own `git` as a child process
 *   (badger/process.h), never a library: decision 0009 makes git a tool the
 *   developer supplies;
 * - `none`, which makes no repository and is always available.
 *
 * Another system is added by registering its table, without changing what
 * calls it (AGENTS.md principle 8).
 *
 * Version 2 of the table adds what fetching a package needs (decision 0036):
 * a repository's tags, one commit fetched into a bare repository, a file of
 * a commit, and a commit's tree exported. Version 3 adds a commit of all that
 * a repository holds, which a project is given before it is pushed. badger/dependencies.h's git
 * source runs them; `git` has them and `none` does not.
 *
 * @par Threading
 * Externally synchronized: a registry is changed by one thread at a time.
 * The built-in backends' operations are thread-safe.
 */
#ifndef TB_VCS_H
#define TB_VCS_H

#include "badger/api.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Bytes enough for a message a backend writes. */
#define TB_VCS_MESSAGE_CAPACITY 512

/** @brief A tag of a repository and the commit it names, for tb_vcs_backend::list_tags. */
typedef void tb_vcs_tag_visitor(void *context, const char *tag, const char *commit);

/** @brief A path of a tree, `/` between names, for tb_vcs_backend::export_tree. */
typedef void tb_vcs_path_visitor(void *context, const char *path);

/** @brief Bytes enough for the name of a branch, or a path of a repository, that
 * tb_vcs_repository holds. */
#define TB_VCS_NAME_CAPACITY 1024

/** @brief How a repository is now, for tb_vcs_backend::describe. */
typedef struct tb_vcs_repository
{
    /** Whether the path asked about is the root, not a directory in it. */
    bool is_root;
    /** A file that differs from what is committed, or that is new and not ignored; empty when
     * there is none. */
    char changed[TB_VCS_NAME_CAPACITY];
    /** The branch that is checked out; empty for none. */
    char branch[TB_VCS_NAME_CAPACITY];
    /** Where the remote named `origin` is; empty for none. */
    char remote[TB_VCS_NAME_CAPACITY];
} tb_vcs_repository;

/** @brief A version-control system, as a table of what a project needs of it. */
typedef struct tb_vcs_backend
{
    /** Its name, as `--vcs` gives it: "git". */
    const char *name;
    /** One line about it, for a summary: "git (a repository is made)". */
    const char *summary;
    /** The directory its repository keeps in a project's root, ".git"; NULL
     * for none. A directory that holds only this counts as empty. */
    const char *metadata_directory;
    /** The file it reads the names to ignore from, ".gitignore"; NULL for none. */
    const char *ignore_file;
    /** The file it reads what kind each file is from, ".gitattributes": which are
     * text, and with which line endings; NULL for none. */
    const char *attributes_file;
    /** The version of the table's contract this entry was written for: 4,
     * which added `describe` and `push_tag`; 3 added `commit_all`; 2 added what fetching needs; 1
     * has neither. */
    uint32_t version;
    /** Given to every function. */
    void *context;

    /** Whether it can be used here: its program is installed. Required. */
    bool (*available)(void *context);
    /** How to install it, for a message when it is not available; NULL for none. */
    const char *install_hint;
    /** Whether `path`, an existing directory, is inside a repository of
     * this system. Required. */
    bool (*inside_repository)(void *context, const char *path);
    /** Make a repository whose root is `path`, an existing directory.
     * Required. On failure, `message` holds why. */
    bool (*create_repository)(void *context, const char *path, char *message, size_t capacity);
    /** Fill `buffer` with the user's name as this system knows it, for a
     * project's publisher; false when it knows none. Optional. */
    bool (*user_name)(void *context, char *buffer, size_t capacity);
    /** Fill `buffer` with the user's handle on a hosting service, for an
     * identifier and a module path; false when it knows none. Optional. */
    bool (*user_handle)(void *context, char *buffer, size_t capacity);

    /* What fetching a package needs (decision 0036). Each is optional: a
     * backend without them fetches nothing. Each writes why it failed to
     * `message`, terminated, when it returns false. */

    /** Visit every tag of the repository at `url` with the commit it names,
     * an annotated tag peeled to its commit, as `git ls-remote --tags` lists
     * them. */
    bool (*list_tags)(void *context, const char *url, tb_vcs_tag_visitor *visit,
                      void *visit_context, char *message, size_t capacity);
    /** Make `store` hold `commit` of the repository at `url`: a bare
     * repository, made when it is missing, into which only that commit is
     * fetched. No hook runs. */
    bool (*fetch_commit)(void *context, const char *url, const char *store, const char *commit,
                         char *message, size_t capacity);
    /** Read the file at `path` of `commit` in `store`: on true, `*text` is
     * the caller's, for tb_free(), terminated, `*length` bytes before the
     * terminator. On false, `*missing` says whether the commit simply has no
     * such file. */
    bool (*read_file)(void *context, const char *store, const char *commit, const char *path,
                      char **text, size_t *length, bool *missing, char *message, size_t capacity);
    /** Write the whole tree of `commit` in `store` into `directory`, which
     * exists, as the repository holds it: no line ending converted, a link
     * written as a file of its target, nothing checked out into a work tree
     * and no hook run. Each file made executable is visited. */
    bool (*export_tree)(void *context, const char *store, const char *commit, const char *directory,
                        tb_vcs_path_visitor *executable, void *visit_context, char *message,
                        size_t capacity);

    /** Commit every file under `path`, the root of a repository of this system,
     * that it does not ignore, with `text` as the commit's message. Runs the
     * user's hooks, as a commit of their own does. Optional: a backend without
     * it cannot put a project on a forge (badger/forge.h). When false,
     * `message` holds why. */
    bool (*commit_all)(void *context, const char *path, const char *text, char *message,
                       size_t capacity);

    /* What releasing a project needs (badger/project_release.h). Both are optional: with a
     * backend without them a project is released by hand. */

    /** Say how the repository that holds `path`, an existing directory, is now. Changes
     * nothing. When false, `message` holds why. */
    bool (*describe)(void *context, const char *path, tb_vcs_repository *repository, char *message,
                     size_t capacity);
    /** Tag what is committed in the repository at `path` as `tag`, with `text` as the tag's
     * message, and push the tag and `branch` to `origin`, both or neither. A tag that is not
     * pushed is not kept. When false, `message` holds why. */
    bool (*push_tag)(void *context, const char *path, const char *branch, const char *tag,
                     const char *text, char *message, size_t capacity);
} tb_vcs_backend;

/** @brief Backends, by name. Opaque. */
typedef struct tb_vcs_registry tb_vcs_registry;

/**
 * @brief Make a registry that holds the built-in backends, `git` and `none`.
 * @return The registry; never NULL. Release it with tb_vcs_registry_destroy().
 */
TB_API tb_vcs_registry *tb_vcs_registry_create(void);

/** @brief Release a registry. @param registry A registry, or NULL. */
TB_API void tb_vcs_registry_destroy(tb_vcs_registry *registry);

/**
 * @brief Add a backend, or replace the one of its name.
 * @param registry Required. @param backend Required; copied, its strings and
 * context borrowed while it is registered.
 */
TB_API void tb_vcs_register(tb_vcs_registry *registry, const tb_vcs_backend *backend);

/**
 * @brief Find a backend by name.
 * @param registry Required. @param name Required.
 * @return Its table, valid until the registry changes; NULL for none.
 */
TB_API const tb_vcs_backend *tb_vcs_find(const tb_vcs_registry *registry, const char *name);

/** @brief The number of backends. @param registry Required.
 * @return The count; 2, `git` and `none`, for a new registry. */
TB_API size_t tb_vcs_count(const tb_vcs_registry *registry);

/** @brief A backend, in the order they were registered.
 * @param registry Required. @param index Less than tb_vcs_count().
 * @return Its table, the registry's, valid until the registry changes or is destroyed. Never NULL.
 */
TB_API const tb_vcs_backend *tb_vcs_at(const tb_vcs_registry *registry, size_t index);

/**
 * @brief The built-in git backend, which runs `git` found on PATH.
 * @return A table with static storage duration. Never NULL.
 */
TB_API const tb_vcs_backend *tb_vcs_git(void);

/**
 * @brief The built-in backend that makes no repository.
 * @return A table with static storage duration. Never NULL.
 */
TB_API const tb_vcs_backend *tb_vcs_none(void);

#endif
