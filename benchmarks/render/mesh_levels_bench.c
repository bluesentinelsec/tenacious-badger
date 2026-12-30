/* Meshes' levels of detail, as they are made while a program loads: a sphere of a model's
 * size and of a sculpture's, down through every level, their errors measured. Operations are
 * triangles of the full mesh. */
#include "tb_bench.h"

#include "badger/memory.h"
#include "badger/mesh_levels.h"

#include <stddef.h>
#include <stdint.h>

typedef struct levels_state
{
    tb_mesh_vertex *vertices;
    uint32_t *indices;
    size_t vertex_count;
    size_t index_count;
} levels_state;

static void run_make(void *context)
{
    const levels_state *const state = (const levels_state *)context;
    tb_mesh_levels levels = TB_MESH_LEVELS_INIT;

    tb_mesh_levels_make(state->vertices, state->vertex_count, state->indices, state->index_count,
                        &levels);
    tb_bench_keep(levels.count);
    tb_mesh_levels_release(&levels);
}

void tb_bench_mesh_levels(tb_bench *bench)
{
    static const char *const names[2] = {"a sphere of 4,096 triangles",
                                         "a sphere of 65,536 triangles"};
    static const uint32_t details[2] = {64, 256};

    if (!tb_bench_wants(bench, "mesh_levels"))
    {
        return;
    }
    for (size_t index = 0; index < 2; index++)
    {
        levels_state state = {0};
        tb_mesh_generate(TB_MESH_SPHERE, details[index], &state.vertices, &state.vertex_count,
                         &state.indices, &state.index_count);
        const tb_bench_case one = {.name = names[index],
                                   .variant = "tb_mesh_levels_make",
                                   .operations = (double)(state.index_count / 3u),
                                   .run = run_make,
                                   .context = &state};
        tb_bench_measure(bench, "mesh_levels", &one, 1);
        tb_free(state.vertices);
        tb_free(state.indices);
    }
}
