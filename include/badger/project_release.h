/** @file project_release.h
 * @brief A project's version released: tagged by its developer, and its packages published by
 * the machines that made them. What `badger release` does (docs/projects.md, decision 0064).
 *
 * A release has two halves, which run on different machines:
 *
 * 1. tb_project_release(), on the developer's: the version that `project.json` says is tagged
 *    `v<version>` in the project's repository, and the tag is pushed.
 * 2. tb_project_release_publish(), on the forge's, where the workflow that `badger new --ci`
 *    writes has built and packaged that tag on each system: the packages in `out/dist` become
 *    the release that people download.
 *
 * @code
 * tb_project_release_options options = TB_PROJECT_RELEASE_OPTIONS_INIT;
 * char *tag = NULL;
 * options.directory = "/home/me/star-road";                  // absolute
 * if (tb_project_release(&options, &tag) == TB_BUILD_EXIT_SUCCESS)
 * {
 *     tb_fmt_print("%s\n", tag);                             // v1.2.0
 *     tb_str_free(NULL, tag);
 * }
 * @endcode
 *
 * This is the productivity layer. Under it are the tables it is given: a version-control
 * system's (badger/vcs.h), whose `describe` and `push_tag` it calls, and a forge's
 * (badger/forge.h), whose `release` it calls.
 *
 * @par Threading
 * Stage-owned by the thread that calls, which waits for the programs that are run.
 */
#ifndef TB_PROJECT_RELEASE_H
#define TB_PROJECT_RELEASE_H

#include "badger/api.h"
#include "badger/build.h"
#include "badger/color.h"
#include "badger/forge.h"
#include "badger/script.h"
#include "badger/vcs.h"

#include <stdbool.h>
#include <stddef.h>

/** @brief What to release, and through what. Zero-initialize with
 * #TB_PROJECT_RELEASE_OPTIONS_INIT. */
typedef struct tb_project_release_options
{
    /** Required, borrowed for the call: the project's directory, absolute, which is the root of
     * its repository. */
    const char *directory;
    /** Check all that can be checked, say what would be done, and do none of it. */
    bool dry_run;
    /** The file that says what is new, for tb_project_release_publish(), from the project's
     * directory, borrowed; NULL for what the forge writes of the changes since the last
     * release. */
    const char *notes_file;
    /** The version-control system, borrowed; NULL for git. */
    const tb_vcs_backend *vcs;
    /** The forge, borrowed; NULL for GitHub. */
    const tb_forge *forge;
    /** Where what is done and what is wrong are said, both on its error stream; borrowed; NULL
     * for the process's standard streams. */
    const tb_script_console *console;
    /** When they are colored, as tb_build_options::color says. */
    tb_color_when color;
} tb_project_release_options;

/** @brief Options with every field at its default. */
#ifdef __cplusplus
#define TB_PROJECT_RELEASE_OPTIONS_INIT                                                            \
    {                                                                                              \
    }
#else
#define TB_PROJECT_RELEASE_OPTIONS_INIT {0}
#endif

/**
 * @brief Tag the version that a project's manifest says, and push the tag with the branch it is
 * on, both or neither.
 *
 * Refused, with what to do about it: a project whose changes are not all committed; one that is
 * on no branch, has no `origin`, or is not the root of its repository; and a version that
 * `origin` has a tag of already, since what was released is not changed. Nothing is built here:
 * the workflow that the tag starts builds it, on machines that have what the repository has and
 * no more.
 *
 * @param options Required; `options->directory` is required.
 * @param[out] tag Optional: receives the tag, `v1.2.0`, owned by the caller, who releases it with
 * tb_str_free(); NULL when it was not made. A dry run gives the one it would make.
 * @return #TB_BUILD_EXIT_SUCCESS, or #TB_BUILD_EXIT_FAILURE, said.
 * @par Threading Stage-owned by the calling thread until it returns.
 */
TB_API int tb_project_release(const tb_project_release_options *options, char **tag);

/**
 * @brief Whether a tag is the one of the version a project's manifest says: what a workflow asks
 * first, so that a tag made by hand of another version builds nothing.
 *
 * @param options Required; `options->directory` is required.
 * @param tag Required: the tag, `v1.2.0`, borrowed for the call.
 * @return #TB_BUILD_EXIT_SUCCESS, or #TB_BUILD_EXIT_FAILURE, said.
 * @par Threading Stage-owned by the calling thread until it returns.
 */
TB_API int tb_project_release_check(const tb_project_release_options *options, const char *tag);

/**
 * @brief Make a forge's release of a tag that it has, out of the project's packages in
 * `out/dist`, for every system and for release and debug, and one `SHA256SUMS` of them all.
 *
 * The tag is checked as tb_project_release_check() does. Each package of this version is
 * compared with the checksum that `badger package` wrote beside it, where that is there; one
 * that differs, and an `out/dist` with none, are errors, and nothing is published. A version
 * with a suffix, `1.2.0-beta.1`, is published as a prerelease.
 *
 * @param options Required; `options->directory` is required.
 * @param tag Required: the tag, `v1.2.0`, borrowed for the call.
 * @param[out] url Optional: receives where the release is, owned by the caller, who releases it
 * with tb_str_free(); NULL when it was not made.
 * @return #TB_BUILD_EXIT_SUCCESS, or #TB_BUILD_EXIT_FAILURE, said.
 * @par Threading Stage-owned by the calling thread until it returns.
 */
TB_API int tb_project_release_publish(const tb_project_release_options *options, const char *tag,
                                      char **url);

#endif
