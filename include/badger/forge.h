/** @file forge.h
 * @brief A forge: a service that hosts repositories, as GitHub does, as a table of
 * what a new project asks of one.
 *
 * `badger new --github` puts the project it makes on GitHub (badger/project_new.h).
 * It does so through this table, so that a program gives a plan another service, and
 * a test gives it none. One is built in, tb_forge_github(), which runs the user's own
 * `gh` as a child process (badger/process.h): signing in is gh's, and badger neither
 * asks for a password nor sees a token.
 *
 * `badger release` publishes a project's packages through it too
 * (badger/project_release.h).
 *
 * This is the primitive layer: each function does one thing when it is called.
 * tb_project_plan_publish() and tb_project_release_publish() are the productivity layer
 * over it.
 *
 * @par Threading
 * A table is immutable. Whether its functions may be called at once is its own to
 * say; those of tb_forge_github() may.
 */
#ifndef TB_FORGE_H
#define TB_FORGE_H

#include "badger/api.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Bytes enough for a message a forge writes. */
#define TB_FORGE_MESSAGE_CAPACITY 1024

/** @brief A repository to make. Each pointer is borrowed for the call. */
typedef struct tb_forge_repository
{
    /** Required: the root of the local repository, which has a commit. */
    const char *directory;
    /** Required: "owner/name", or "name" alone for the signed-in user's. */
    const char *path;
    /** One line about it; NULL for none. */
    const char *description;
    /** Whether everyone may see it; otherwise only those its owner lets in. */
    bool is_public;
} tb_forge_repository;

/** @brief A release to make, of a tag that the forge has. Each pointer is borrowed for the
 * call. */
typedef struct tb_forge_release
{
    /** Required: the root of a local copy of the repository, which says which it is. */
    const char *directory;
    /** Required: the tag it is of, "v1.2.0". */
    const char *tag;
    /** Required: what it is called, "Star Road 1.2.0". */
    const char *title;
    /** The file that says what is new, from `directory`; NULL for the forge's own list of
     * what changed since the last. */
    const char *notes_file;
    /** The files that people download, from `directory`; NULL with a count of 0. */
    const char *const *files;
    /** Number of `files`. */
    size_t file_count;
    /** Whether it is one to try, which is not offered as the newest. */
    bool is_prerelease;
} tb_forge_release;

/** @brief A forge, as a table of what a project needs of it. */
typedef struct tb_forge
{
    /** Its name: "github". Required. */
    const char *name;
    /** Its name as people write it: "GitHub". Required. */
    const char *label;
    /** Its host, with which a module path begins: "github.com". Required. */
    const char *host;
    /** The version of the table's contract this entry was written for: 2, which added
     * `release`. */
    uint32_t version;
    /** Given to every function; NULL for none. */
    void *context;

    /** Whether a repository can be made now: its program is installed, and the user is
     * signed in. With `workflows`, whether files that tell the forge what to run may be
     * pushed too, which some ask a permission of its own for. Makes nothing. When false,
     * `message` holds why, and what to do about it. Required. */
    bool (*ready)(void *context, bool workflows, char *message, size_t capacity);
    /** Fill `buffer` with the signed-in user's name on the forge; false when it is not
     * known. Required. */
    bool (*user)(void *context, char *buffer, size_t capacity);
    /** Make the repository, make it the local one's `origin`, and push the local one's
     * branch to it. `url` receives where it is, and is empty when it was not made: a
     * failure with a `url` is one of the push. When false, `message` holds why.
     * Required. */
    bool (*create)(void *context, const tb_forge_repository *repository, char *url,
                   size_t url_capacity, char *message, size_t capacity);
    /** Fill `buffer` with the command that does what `create` does, for a person to run
     * in the repository's directory. Required. */
    void (*command)(void *context, const tb_forge_repository *repository, char *buffer,
                    size_t capacity);
    /** Make a release with its files, seen by people once every file is there. `url` receives
     * where it is. When false, there is none, and `message` holds why. Optional: a forge
     * without it has no releases. */
    bool (*release)(void *context, const tb_forge_release *release, char *url, size_t url_capacity,
                    char *message, size_t capacity);
} tb_forge;

/**
 * @brief The built-in forge, GitHub, through `gh` found on PATH.
 * @return A table with static storage duration. Never NULL.
 * @par Threading Thread-safe.
 */
TB_API const tb_forge *tb_forge_github(void);

#endif
