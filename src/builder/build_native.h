/* A project in C as its build goes: what building it (build_native.c) and
 * packaging it (build_native_package.c) share. Private to the builder. */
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
    char *tree;    /* out/debug or out/release, absolute. */
    char *package; /* The engine's CMake package; NULL where CMake is to find it. */
    char *built;   /* The program CMake makes, absolute. */
} tb_build_native;

/* Checks the project and the toolchain, and builds; false, said. */
bool tb_build_native_run(tb_build_native *native, const tb_project_build_options *options);

void tb_build_native_release(tb_build_native *native);

/* What CMake keeps under a name in the tree it configured; NULL for nothing. The
 * caller frees. */
char *tb_build_native_cached(const tb_build_native *native, const char *name);

#endif
