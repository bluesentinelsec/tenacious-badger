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
    /** The version of the table's contract this entry was written for; 1. */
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
