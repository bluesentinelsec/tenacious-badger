/* Chains of levels of detail, and one simpler mesh, made by the simplifier. */
#include "badger/mesh_levels.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "mesh_simplify.h"

#include <math.h>
#include <string.h>

/* Fewer triangles than these are not worth a level. */
#define LEAST_TRIANGLES 16u
/* A level that has more than this share of the triangles of the one before is not, either. */
#define MOST_LEFT 0.8

static void check_mesh(const tb_mesh_vertex *vertices, size_t vertex_count, const uint32_t *indices,
                       size_t index_count)
{
    TB_ASSERT(vertices != NULL && indices != NULL);
    TB_ASSERT_MSG(vertex_count > 0 && vertex_count <= UINT32_MAX && index_count > 0 &&
                      index_count % 3 == 0 && index_count <= UINT32_MAX,
                  "a mesh of whole triangles");
    for (size_t index = 0; index < index_count; index++)
    {
        TB_ASSERT_MSG(indices[index] < vertex_count, "an index of a vertex there is");
    }
    (void)vertices;
    (void)vertex_count;
    (void)indices;
}

size_t tb_mesh_simplify(const tb_mesh_vertex *vertices, size_t vertex_count,
                        const uint32_t *indices, size_t index_count, size_t wanted,
                        uint32_t *simplified, float *error)
{
    tb_simplifier *simplifier = NULL;
    size_t count = 0;

    check_mesh(vertices, vertex_count, indices, index_count);
    TB_ASSERT(simplified != NULL);
    simplifier = tb_simplifier_create(vertices, vertex_count, indices, index_count);
    tb_simplifier_run(simplifier, wanted / 3u);
    count = tb_simplifier_write(simplifier, simplified);
    if (error != NULL)
    {
        *error = tb_simplifier_error(simplifier);
    }
    tb_simplifier_destroy(simplifier);
    return count;
}

/* Add levels, each of half the triangles of the last, while they are worth it. */
static void add_coarser(tb_simplifier *simplifier, size_t triangles, tb_mesh_levels *levels,
                        size_t *starts)
{
    size_t used = triangles * 3u;
    size_t before = triangles;

    while (levels->count < TB_MESH_MAX_LEVELS && before / 2u >= LEAST_TRIANGLES)
    {
        tb_mesh_level *const level = &levels->levels[levels->count];
        const float error = levels->levels[levels->count - 1u].error;
        tb_simplifier_run(simplifier, before / 2u);
        const size_t left = tb_simplifier_triangles(simplifier);
        if (left == 0 || (double)left > (double)before * MOST_LEFT)
        {
            return;
        }
        levels->indices = (uint32_t *)tb_realloc_array(levels->indices, used + left * 3u,
                                                       sizeof(*levels->indices));
        level->index_count = tb_simplifier_write(simplifier, &levels->indices[used]);
        level->error = fmaxf(error, tb_simplifier_error(simplifier));
        starts[levels->count] = used;
        used += level->index_count;
        before = left;
        levels->count++;
    }
}

void tb_mesh_levels_make(const tb_mesh_vertex *vertices, size_t vertex_count,
                         const uint32_t *indices, size_t index_count, tb_mesh_levels *levels)
{
    size_t starts[TB_MESH_MAX_LEVELS] = {0};

    check_mesh(vertices, vertex_count, indices, index_count);
    TB_ASSERT(levels != NULL);
    TB_ASSERT_MSG(index_count <= SIZE_MAX / sizeof(*indices) / TB_MESH_MAX_LEVELS,
                  "levels that fit in memory");
    *levels = TB_LITERAL(tb_mesh_levels) TB_MESH_LEVELS_INIT;
    levels->indices = (uint32_t *)tb_malloc(index_count * sizeof(*indices));
    memcpy(levels->indices, indices, index_count * sizeof(*indices));
    levels->levels[0] = TB_LITERAL(tb_mesh_level){.index_count = index_count};
    levels->count = 1;
    if (index_count / 6u >= LEAST_TRIANGLES)
    {
        tb_simplifier *const simplifier =
            tb_simplifier_create(vertices, vertex_count, indices, index_count);
        add_coarser(simplifier, index_count / 3u, levels, starts);
        tb_simplifier_destroy(simplifier);
    }
    for (size_t index = 0; index < levels->count; index++)
    {
        levels->levels[index].indices = &levels->indices[starts[index]];
    }
}

void tb_mesh_levels_release(tb_mesh_levels *levels)
{
    TB_ASSERT(levels != NULL);
    tb_free(levels->indices);
    *levels = TB_LITERAL(tb_mesh_levels) TB_MESH_LEVELS_INIT;
}
