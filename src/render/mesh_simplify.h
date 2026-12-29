/* A mesh made simpler step by step, for one level of detail or for many (mesh_simplify.c). */
#ifndef TB_RENDER_MESH_SIMPLIFY_H
#define TB_RENDER_MESH_SIMPLIFY_H

#include "badger/renderer.h"

#include <stddef.h>
#include <stdint.h>

typedef struct tb_simplifier tb_simplifier;

/* A simplifier of a mesh, whose vertices it borrows. Never NULL. */
tb_simplifier *tb_simplifier_create(const tb_mesh_vertex *vertices, size_t vertex_count,
                                    const uint32_t *indices, size_t index_count);
/* Go on until no more than `wanted` triangles are left, or no more can go. */
void tb_simplifier_run(tb_simplifier *simplifier, size_t wanted);
size_t tb_simplifier_triangles(const tb_simplifier *simplifier);
/* Write the triangles left, in the order they were given; how many indices. */
size_t tb_simplifier_write(const tb_simplifier *simplifier, uint32_t *indices);
/* How far what is left is from the full mesh, in its units. */
float tb_simplifier_error(tb_simplifier *simplifier);
void tb_simplifier_destroy(tb_simplifier *simplifier);

#endif
