/* A project in C as its build goes: what building it (build_native.c), testing it
 * (build_tests.c) and packaging it (build_native_package.c) share. Private to the builder. */
#ifndef TB_BUILD_NATIVE_H
#define TB_BUILD_NATIVE_H

#include "build_internal.h"

#include "badger/project_build.h"

#include <stdbool.h>

/* A project's build. Zero-initialize; release with tb_build_native_release(). */
typedef struct tb_build_native
{
    tb_build_options options; /* What the session's parts read. */
    tb_build_session session;
    bool runs;   /* What is built is to be run, so a library is refused. */
    char *tree;  /* out/debug or out/release, absolute; for another engine than the
                  * project's, the same in a directory of out/engines. */
    char *built; /* The program CMake makes, absolute. */
    /* The engine it is built with: `latest`, a release or a commit, or, being the
     * directory of one, that directory. */
    char *engine;
    bool engine_is_directory;
    bool engine_is_other; /* Not the project's own, but one named for this build. */
    bool packages;        /* It is to be packaged, and so carries its files even to debug. */
    int failure;          /* What a build that fails exits with: TB_BUILD_EXIT_USAGE where its
                           * options cannot go together. */
} tb_build_native;

/* Checks the project and the toolchain, and builds; false, said. */
bool tb_build_native_run(tb_build_native *native, const tb_project_build_options *options);

void tb_build_native_release(tb_build_native *native);

/* Runs a program with the process's own streams, and gives its exit code;
 * TB_BUILD_EXIT_FAILURE, said, when it could not be run. */
int tb_build_run_inherited(const tb_build_session *session, const char *program,
                           const char *const *arguments, size_t count);

/* How many jobs run at once where nothing says, as an argument. The caller frees. */
char *tb_build_parallel(void);

/* What CMake keeps under a name in the tree it configured; NULL for nothing. The
 * caller frees. */
char *tb_build_native_cached(const tb_build_native *native, const char *name);

/* ---------------------------------------------------------------------------
 * The engine (build_engine.c).
 * ------------------------------------------------------------------------- */

/* Settles which engine to build with: what the caller names, or else the environment's
 * BADGER_ENGINE, or else the project's; and where it is, into the session's `sdk`, once
 * the build has fetched it. False, said. */
bool tb_build_choose_engine(tb_build_native *native, const char *named);

/* badger's own directory in a project, and where the engines that were fetched are, as
 * src/project/templates/cmake/badger.cmake keeps them. */
#define TB_BUILD_OWN_DIRECTORY ".badger"
#define TB_BUILD_ENGINES ".badger/engine"

/* What tells the engine that is there from another in its place, which the caller
 * frees: empty before it is fetched. */
char *tb_build_engine_identity(const tb_build_native *native);

#endif
