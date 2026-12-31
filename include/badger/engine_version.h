/** @file engine_version.h
 * @brief Which engine a project is built with, as its manifest's `engine` and
 * `badger`'s `--engine` say it: the newest release, one release, one commit, or a
 * directory that has one.
 *
 * @code
 * if (tb_engine_version_read("0.14.0") == TB_ENGINE_VERSION_RELEASE)
 * {
 *     // a release, which never changes
 * }
 * @endcode
 *
 * This is a primitive: it reads text, and fetches nothing. What a project does
 * with it is badger/project_build.h's.
 *
 * @par Threading
 * Thread-safe: every function is pure.
 */
#ifndef TB_ENGINE_VERSION_H
#define TB_ENGINE_VERSION_H

#include "badger/api.h"

/** @brief What names the newest release, whichever it is when it is fetched. */
#define TB_ENGINE_VERSION_NEWEST "latest"

/** @brief What text says of an engine. */
typedef enum tb_engine_version
{
    TB_ENGINE_VERSION_NONE,    /**< It names none: another word, or nothing. */
    TB_ENGINE_VERSION_LATEST,  /**< `latest`: the newest release. */
    TB_ENGINE_VERSION_RELEASE, /**< A semantic version without build metadata: `0.14.0`. */
    TB_ENGINE_VERSION_COMMIT,  /**< A commit of the engine's repository, by its 40 digits. */
    /** A directory with the engine's source or an installed engine, from the project's:
     * a path that begins with `./` or `../`. */
    TB_ENGINE_VERSION_DIRECTORY
} tb_engine_version;

/**
 * @brief Read what text says of an engine.
 * @param text Required, borrowed for the call.
 * @return What it names; #TB_ENGINE_VERSION_NONE when it names no engine. Whether
 * there is such a release, commit or directory is not looked at.
 * @par Threading Thread-safe.
 */
TB_API tb_engine_version tb_engine_version_read(const char *text);

#endif
