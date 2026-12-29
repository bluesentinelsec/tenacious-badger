/** @file mesh_levels.h
 * @brief Levels of detail: a mesh in fewer and fewer triangles, for when it is far away.
 *
 * A level is triangles between vertices of the full mesh, so that all of a mesh's levels share
 * its vertices, and a number, its error: how far, in the mesh's own space, what it shows is
 * from what the full mesh does. The renderer draws the coarsest level whose error is too small
 * to see from where the camera is (tb_renderer_quality::mesh_error).
 *
 * **The productivity layer** is tb_mesh_levels_make(), which makes a chain of levels, each of
 * half the triangles of the one before, for tb_mesh_create_levels() to make a mesh of:
 * @code
 * tb_mesh_levels levels = TB_MESH_LEVELS_INIT;
 *
 * tb_mesh_levels_make(vertices, vertex_count, indices, index_count, &levels);
 * mesh = tb_mesh_create_levels(renderer, vertices, vertex_count, levels.levels, levels.count);
 * tb_mesh_levels_release(&levels);
 * @endcode
 * tb_render_model_create() does this for the meshes of a model.
 *
 * **The primitive** is tb_mesh_simplify(), which makes one mesh of as many triangles as it is
 * asked for. tb_mesh_create_levels() takes levels from anywhere: an artist's, or a program's.
 *
 * **How.** A vertex is moved onto a neighbor, again and again, the one first whose move
 * changes the surface least (Garland and Heckbert, "Surface Simplification Using Quadric
 * Error Metrics"). A border, a seam of texture coordinates and a hard edge move only along
 * themselves, so none opens or is lost. A vertex where three or more of them meet stays, so a
 * mesh whose every face has normals of its own does not become simpler.
 *
 * @par Threading
 * Thread-safe: no function keeps state, or needs a renderer.
 */
#ifndef TB_MESH_LEVELS_H
#define TB_MESH_LEVELS_H

#include "badger/api.h"
#include "badger/renderer.h"

#include <stddef.h>
#include <stdint.h>

/** @brief A mesh's levels, as tb_mesh_levels_make() gives them; released by
 * tb_mesh_levels_release(). Start from #TB_MESH_LEVELS_INIT. */
typedef struct tb_mesh_levels
{
    /** The full mesh, then each coarser than the one before; their indices are in `indices`. */
    tb_mesh_level levels[TB_MESH_MAX_LEVELS];
    size_t count;      /**< How many of them there are: 1 or more, once made. */
    uint32_t *indices; /**< Owned: every level's, one after another. */
} tb_mesh_levels;

/** @brief No levels. */
#define TB_MESH_LEVELS_INIT {.count = 0}

/**
 * @brief Make a mesh's levels: the full mesh, and coarser ones of half the triangles each,
 * until there are #TB_MESH_MAX_LEVELS, few triangles are left, or no more can go.
 *
 * It takes the longer the more triangles there are, so it is done as a program loads, on any
 * thread. Its counterpart in the primitive layer is tb_mesh_simplify().
 * @param vertices Required; `vertex_count` of them.
 * @param vertex_count How many vertices; from 1 to `UINT32_MAX`.
 * @param indices Required; `index_count` of them, each less than `vertex_count`; copied.
 * @param index_count How many indices; a multiple of 3, from 3 to `UINT32_MAX`.
 * @param[out] levels Required; receives them, the caller's to release with
 * tb_mesh_levels_release(). What it held is not released.
 * @par Errors Running out of memory ends the process.
 */
TB_API void tb_mesh_levels_make(const tb_mesh_vertex *vertices, size_t vertex_count,
                                const uint32_t *indices, size_t index_count,
                                tb_mesh_levels *levels);

/** @brief Release levels, and leave none.
 * @param levels Required; may hold none. */
TB_API void tb_mesh_levels_release(tb_mesh_levels *levels);

/**
 * @brief Show a mesh in fewer triangles, between vertices that it has. Its counterpart in the
 * productivity layer is tb_mesh_levels_make().
 * @param vertices Required; `vertex_count` of them.
 * @param vertex_count How many vertices; from 1 to `UINT32_MAX`.
 * @param indices Required; `index_count` of them, each less than `vertex_count`.
 * @param index_count How many indices; a multiple of 3, from 3 to `UINT32_MAX`.
 * @param wanted How many indices to come down to. More are left where no more can go.
 * @param[out] simplified Required; room for `index_count` indices, which may not overlap
 * `indices`; receives the triangles left, in the order they had.
 * @param[out] error How far the result is from the full mesh, as tb_mesh_level::error; NULL
 * when nobody asks.
 * @return How many indices there are now: a multiple of 3, and 0 only where no triangle given
 * had an area.
 * @par Errors Running out of memory ends the process.
 */
TB_API size_t tb_mesh_simplify(const tb_mesh_vertex *vertices, size_t vertex_count,
                               const uint32_t *indices, size_t index_count, size_t wanted,
                               uint32_t *simplified, float *error);

#endif
