/* Meshes on the GPU: their vertices and indices, uploaded once, and their levels of
 * detail. */
#include "renderer_internal.h"

#include "badger/assert.h"
#include "badger/fatal.h"
#include "badger/memory.h"
#include "badger/skinning.h"

#include <math.h>
#include <string.h>

static tb_rhi_result tb_mesh_upload(tb_rhi_device *device, const tb_mesh *mesh,
                                    const void *vertices, const uint32_t *indices,
                                    tb_rhi_error *error)
{
    const tb_mesh_part last = mesh->levels[mesh->level_count - 1u];
    const size_t index_bytes =
        ((size_t)last.first_index + (size_t)last.index_count) * sizeof(*indices);
    tb_rhi_buffer staging = {0};
    tb_rhi_command_list *list = NULL;
    const tb_rhi_result result =
        tb_rhi_buffer_create(device,
                             &(tb_rhi_buffer_desc){.size = mesh->vertex_bytes + index_bytes,
                                                   .memory = TB_RHI_MEMORY_UPLOAD},
                             &staging, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    tb_rhi_buffer_write(device, staging, 0, vertices, mesh->vertex_bytes);
    tb_rhi_buffer_write(device, staging, mesh->vertex_bytes, indices, index_bytes);
    list = tb_rhi_command_list_begin(device);
    tb_rhi_cmd_barriers(list,
                        (const tb_rhi_barrier[]){{.buffer = mesh->vertices,
                                                  .before = TB_RHI_STATE_COMMON,
                                                  .after = TB_RHI_STATE_COPY_DEST},
                                                 {.buffer = mesh->indices,
                                                  .before = TB_RHI_STATE_COMMON,
                                                  .after = TB_RHI_STATE_COPY_DEST}},
                        2);
    tb_rhi_cmd_copy_buffer(list, mesh->vertices, 0, staging, 0, mesh->vertex_bytes);
    tb_rhi_cmd_copy_buffer(list, mesh->indices, 0, staging, mesh->vertex_bytes, index_bytes);
    tb_rhi_cmd_barriers(list,
                        (const tb_rhi_barrier[]){{.buffer = mesh->vertices,
                                                  .before = TB_RHI_STATE_COPY_DEST,
                                                  .after = mesh->vertex_state},
                                                 {.buffer = mesh->indices,
                                                  .before = TB_RHI_STATE_COPY_DEST,
                                                  .after = TB_RHI_STATE_GEOMETRY}},
                        2);
    uint64_t submission = 0;
    const tb_rhi_result submitted = tb_rhi_submit(device, &list, 1, &submission);
    /* The staging buffer goes once the GPU has copied it. */
    tb_rhi_buffer_destroy(device, staging);
    return submitted;
}

/* A sphere around a mesh's vertices, each of which begins with its place. */
static void tb_mesh_measure(tb_mesh *mesh, size_t stride)
{
    const unsigned char *const bytes = mesh->cpu_vertices;
    tb_vec3 low = {INFINITY, INFINITY, INFINITY};
    tb_vec3 high = {-INFINITY, -INFINITY, -INFINITY};
    float farthest = 0.0f;

    for (size_t at = 0; at + stride <= mesh->vertex_bytes; at += stride)
    {
        tb_vec3 place = {0};
        memcpy(&place, &bytes[at], sizeof(place));
        low = (tb_vec3){fminf(low.x, place.x), fminf(low.y, place.y), fminf(low.z, place.z)};
        high = (tb_vec3){fmaxf(high.x, place.x), fmaxf(high.y, place.y), fmaxf(high.z, place.z)};
    }
    mesh->bound_center = tb_vec3_scale(tb_vec3_add(low, high), 0.5f);
    for (size_t at = 0; at + stride <= mesh->vertex_bytes; at += stride)
    {
        tb_vec3 place = {0};
        memcpy(&place, &bytes[at], sizeof(place));
        farthest = fmaxf(farthest, tb_vec3_length_squared(tb_vec3_sub(place, mesh->bound_center)));
    }
    mesh->bound_radius = sqrtf(farthest);
}

static tb_rhi_result tb_mesh_restore(tb_renderer_upload_target target, tb_renderer_source *source,
                                     tb_rhi_error *error)
{
    const tb_mesh *const mesh = TB_LIST_ENTRY(source, tb_mesh, source);
    return tb_mesh_upload(target.device, mesh, mesh->cpu_vertices, mesh->cpu_indices, error);
}

void tb_renderer_mesh_init(tb_renderer *renderer, tb_mesh *mesh, const void *vertices,
                           size_t vertex_bytes, const tb_mesh_level *levels, size_t level_count,
                           bool skinned)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    size_t index_count = 0;
    for (size_t index = 0; index < level_count; index++)
    {
        TB_ASSERT_MSG(index_count + levels[index].index_count <= UINT32_MAX,
                      "levels of 4 billion indices at most, together");
        mesh->levels[index] = (tb_mesh_part){.first_index = (uint32_t)index_count,
                                             .index_count = (uint32_t)levels[index].index_count,
                                             .error = levels[index].error};
        index_count += levels[index].index_count;
    }
    mesh->level_count = (uint32_t)level_count;
    mesh->index_count = mesh->levels[0].index_count;
    TB_ASSERT(index_count <= (SIZE_MAX - vertex_bytes) / sizeof(*mesh->cpu_indices));
    const size_t index_bytes = index_count * sizeof(*mesh->cpu_indices);
    mesh->vertex_bytes = vertex_bytes;
    mesh->vertex_state = skinned ? TB_RHI_STATE_SHADER_READ : TB_RHI_STATE_GEOMETRY;
    mesh->ray_slot = tb_renderer_rays_add_mesh(renderer);
    mesh->cpu_vertices = tb_malloc(vertex_bytes);
    memcpy(mesh->cpu_vertices, vertices, vertex_bytes);
    tb_mesh_measure(mesh, skinned ? sizeof(tb_skinned_vertex) : sizeof(tb_mesh_vertex));
    mesh->cpu_indices = tb_malloc(index_bytes);
    for (size_t index = 0; index < level_count; index++)
    {
        memcpy(&mesh->cpu_indices[mesh->levels[index].first_index], levels[index].indices,
               levels[index].index_count * sizeof(*mesh->cpu_indices));
    }
    mesh->source.mesh = mesh;
    mesh->source.upload = tb_mesh_restore;
    tb_list_push_back(&renderer->sources, &mesh->source.link);
    if (tb_rhi_buffer_create(renderer->device,
                             &(tb_rhi_buffer_desc){.size = vertex_bytes,
                                                   .usage = TB_RHI_BUFFER_SHADER_READ |
                                                            (skinned ? 0u : TB_RHI_BUFFER_VERTEX),
                                                   .name = "mesh vertices"},
                             &mesh->vertices, &error) != TB_RHI_OK ||
        tb_rhi_buffer_create(
            renderer->device,
            &(tb_rhi_buffer_desc){.size = index_bytes,
                                  .usage = TB_RHI_BUFFER_INDEX | TB_RHI_BUFFER_SHADER_READ,
                                  .name = "mesh indices"},
            &mesh->indices, &error) != TB_RHI_OK ||
        tb_mesh_upload(renderer->device, mesh, vertices, mesh->cpu_indices, &error) != TB_RHI_OK)
    {
        tb_fatal("renderer: no memory for a mesh: %s", error.message);
    }
}

tb_mesh *tb_mesh_create(tb_renderer *renderer, const tb_mesh_vertex *vertices, size_t vertex_count,
                        const uint32_t *indices, size_t index_count)
{
    return tb_mesh_create_levels(renderer, vertices, vertex_count,
                                 &(tb_mesh_level){.indices = indices, .index_count = index_count},
                                 1);
}

tb_mesh *tb_mesh_create_levels(tb_renderer *renderer, const tb_mesh_vertex *vertices,
                               size_t vertex_count, const tb_mesh_level *levels, size_t level_count)
{
    TB_ASSERT(renderer != NULL && vertices != NULL && levels != NULL);
    TB_ASSERT_MSG(level_count > 0 && level_count <= TB_MESH_MAX_LEVELS,
                  "from 1 to TB_MESH_MAX_LEVELS levels");
    TB_ASSERT_MSG(vertex_count > 0 && vertex_count <= SIZE_MAX / sizeof(*vertices),
                  "a mesh of vertices");
    for (size_t index = 0; index < level_count; index++)
    {
        TB_ASSERT_MSG(levels[index].indices != NULL && levels[index].index_count > 0 &&
                          levels[index].index_count % 3 == 0 &&
                          levels[index].index_count <= UINT32_MAX,
                      "a mesh of whole triangles");
        TB_ASSERT_MSG(levels[index].error >= (index == 0 ? 0.0f : levels[index - 1u].error),
                      "each level with an error no less than the one before");
    }
    tb_mesh *const mesh = tb_calloc(1, sizeof(*mesh));
    tb_renderer_mesh_init(renderer, mesh, vertices, vertex_count * sizeof(*vertices), levels,
                          level_count, false);
    return mesh;
}

size_t tb_mesh_level_count(const tb_mesh *mesh)
{
    TB_ASSERT(mesh != NULL);
    return mesh->level_count;
}

tb_mesh *tb_mesh_create_shape(tb_renderer *renderer, tb_mesh_shape shape, uint32_t detail)
{
    tb_mesh_vertex *vertices = NULL;
    uint32_t *indices = NULL;
    size_t vertex_count = 0;
    size_t index_count = 0;
    tb_mesh *mesh = NULL;

    tb_mesh_generate(shape, detail, &vertices, &vertex_count, &indices, &index_count);
    mesh = tb_mesh_create(renderer, vertices, vertex_count, indices, index_count);
    tb_free(vertices);
    tb_free(indices);
    return mesh;
}

void tb_renderer_mesh_release(tb_renderer *renderer, tb_mesh *mesh)
{
    tb_list_remove(&mesh->source.link);
    tb_free(mesh->cpu_vertices);
    tb_free(mesh->cpu_indices);
    tb_renderer_rays_remove_mesh(renderer, mesh->ray_slot);
    tb_rhi_buffer_destroy(renderer->device, mesh->vertices);
    tb_rhi_buffer_destroy(renderer->device, mesh->indices);
}

void tb_mesh_destroy(tb_renderer *renderer, tb_mesh *mesh)
{
    TB_ASSERT(renderer != NULL);
    if (mesh == NULL)
    {
        return;
    }
    tb_renderer_mesh_release(renderer, mesh);
    tb_free(mesh);
}
