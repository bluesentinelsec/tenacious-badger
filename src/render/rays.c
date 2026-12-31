/* The rays of the hybrid and path tracing lighting modes: an acceleration structure for each mesh
 * drawn and one for the scene, a pass for each effect that traces a ray or a
 * few a pixel, and the passes that denoise what they found, whose results
 * the lighting pass reads. Everything here is made when rays are first asked
 * for, so that a program that never traces one pays for none of it. */
#include "renderer_internal.h"

#include "badger/assert.h"
#include "badger/fatal.h"
#include "badger/fmt.h"
#include "badger/log.h"
#include "badger/memory.h"
#include "badger/skinning.h"

#include <math.h>
#include <string.h>

#define TB_RAY_FORMAT TB_RHI_FORMAT_R16G16B16A16_FLOAT
/* Pixels a side of the group of threads that traces and filters. */
#define TB_RAY_GROUP 8u
/* The farthest a ray goes, in meters. */
#define TB_RAY_FARTHEST 1000.0f
/* The least scratch memory made, and the fewest instances made room for. */
#define TB_RAY_MIN_SCRATCH ((uint64_t)1024 * 1024)
#define TB_RAY_MIN_INSTANCES 256u
/* Frames between two builds of a bent mesh's structure, which is moved in the others:
 * that takes a fraction of the time, and rays find their way through it more slowly the
 * farther its triangles are from where they were built. */
#define TB_RAY_BUILD_EVERY 64u

/* What the rays' passes read by index, as the shaders' RayIndices. */
typedef struct tb_ray_indices
{
    uint32_t base_color;
    uint32_t normal;
    uint32_t surface;
    uint32_t depth;
    uint32_t motion;
    uint32_t geometry;
    uint32_t geometry_before;
    uint32_t input;
    uint32_t history;
    uint32_t output;
    uint32_t signal;  /* a tb_ray_effect */
    uint32_t step;    /* cells between the filter's taps */
    uint32_t spacing; /* pixels a side of a cell */
} tb_ray_indices;

/* The frame's, as the shaders' RayConstants. */
typedef struct tb_ray_constants
{
    tb_mat4 to_previous;
    uint32_t scene[4]; /* its index, the records' offset, the frame, and 1 for a history */
    /* The radians a pixel spans, the farthest a ray goes, and how far the
     * jitter moved since the last frame, in pixels. */
    tb_vec4 cone;
} tb_ray_constants;

/* How many times each effect is filtered, by twice the distance each; one of two
 * pixels a cell once less, which reaches as far. */
static const uint32_t tb_ray_filters[TB_RAY_EFFECT_COUNT] = {
    TB_ENTRY(TB_RAY_SHADOWS, 3u), TB_ENTRY(TB_RAY_REFLECTIONS, 3u), TB_ENTRY(TB_RAY_BOUNCE, 5u),
    TB_ENTRY(TB_RAY_LIGHTS, 3u)};

/* ---------------------------------------------------------------------------
 * Making and forgetting.
 * ------------------------------------------------------------------------- */

static tb_rhi_result tb_rays_make_pipelines(tb_renderer *renderer, tb_rhi_error *error)
{
    static const struct
    {
        const char *path;
        const char *entry;
    } shaders[TB_RAY_PIPELINE_COUNT] = {
        TB_ENTRY(TB_RAY_PIPELINE_SHADOWS, {"/Engine/Private/RayEffects.hlsl", "ShadowsCS"}),
        TB_ENTRY(TB_RAY_PIPELINE_REFLECTIONS, {"/Engine/Private/RayEffects.hlsl", "ReflectionsCS"}),
        TB_ENTRY(TB_RAY_PIPELINE_BOUNCE, {"/Engine/Private/RayEffects.hlsl", "BounceCS"}),
        TB_ENTRY(TB_RAY_PIPELINE_LIGHTS, {"/Engine/Private/RayEffects.hlsl", "LightsCS"}),
        TB_ENTRY(TB_RAY_PIPELINE_PATH_REFLECTIONS,
                 {"/Engine/Private/RayEffects.hlsl", "PathReflectionsCS"}),
        TB_ENTRY(TB_RAY_PIPELINE_PATH_BOUNCE, {"/Engine/Private/RayEffects.hlsl", "PathBounceCS"}),
        TB_ENTRY(TB_RAY_PIPELINE_GEOMETRY, {"/Engine/Private/RayGeometry.hlsl", "MainCS"}),
        TB_ENTRY(TB_RAY_PIPELINE_ACCUMULATE, {"/Engine/Private/Denoise.hlsl", "AccumulateCS"}),
        TB_ENTRY(TB_RAY_PIPELINE_FILTER, {"/Engine/Private/Denoise.hlsl", "FilterCS"}),
        TB_ENTRY(TB_RAY_PIPELINE_UPSAMPLE, {"/Engine/Private/Denoise.hlsl", "UpsampleCS"})};
    tb_rhi_result result = TB_RHI_OK;

    for (size_t index = 0; index < TB_RAY_PIPELINE_COUNT && result == TB_RHI_OK; index++)
    {
        tb_rhi_shader shader = {0};
        result = tb_renderer_shader(renderer, shaders[index].path, NULL, shaders[index].entry,
                                    TB_RHI_STAGE_COMPUTE, &shader, error);
        if (result == TB_RHI_OK)
        {
            result = tb_rhi_compute_pipeline_create(renderer->device,
                                                    TB_TEMPORARY(tb_rhi_compute_pipeline_desc,
                                                                 .compute = shader,
                                                                 .name = shaders[index].entry),
                                                    &renderer->rays.pipelines[index], error);
        }
        tb_rhi_shader_destroy(renderer->device, shader);
    }
    if (result == TB_RHI_OK)
    {
        result = tb_renderer_transparent_pipelines(
            renderer, "/Engine/Private/TransparentTraced.hlsl", renderer->rays.seen_through, error);
    }
    return result;
}

static void tb_rays_destroy_pipelines(tb_renderer *renderer)
{
    for (size_t index = 0; index < TB_RAY_PIPELINE_COUNT; index++)
    {
        tb_rhi_pipeline_destroy(renderer->device, renderer->rays.pipelines[index]);
        renderer->rays.pipelines[index] = TB_LITERAL(tb_rhi_pipeline){0};
    }
    for (size_t side = 0; side < 2; side++)
    {
        tb_rhi_pipeline_destroy(renderer->device, renderer->rays.seen_through[side]);
        renderer->rays.seen_through[side] = TB_LITERAL(tb_rhi_pipeline){0};
    }
}

bool tb_renderer_rays_ready(tb_renderer *renderer)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    if (!renderer->capabilities.ray_tracing)
    {
        return false;
    }
    if (renderer->rays.seen_through[1].generation != 0 ||
        tb_rays_make_pipelines(renderer, &error) == TB_RHI_OK)
    {
        return true;
    }
    /* coverage-off: the shaders are the engine's own, so only a device or a
     * build that lacks what the tests' have refuses them */
    tb_rays_destroy_pipelines(renderer);
    renderer->capabilities.ray_tracing = false;
    (void)tb_fmt_buffer(renderer->capabilities.ray_tracing_reason,
                        sizeof(renderer->capabilities.ray_tracing_reason), "%s", error.message);
    if (renderer->log != NULL)
    {
        (void)tb_log_warning(renderer->log, "no rays are traced: %s", error.message);
    }
    return false;
    /* coverage-on */
}

static void tb_rays_destroy_history(tb_renderer *renderer, tb_ray_history *history)
{
    for (size_t index = 0; index < 2; index++)
    {
        tb_rhi_texture_destroy(renderer->device, history->textures[index]);
    }
    *history = TB_LITERAL(tb_ray_history) TB_ZERO;
}

static void tb_rays_destroy_histories(tb_renderer *renderer)
{
    tb_rays *const rays = &renderer->rays;

    for (size_t grid = 0; grid < TB_RAY_GRIDS; grid++)
    {
        tb_rays_destroy_history(renderer, &rays->geometry[grid]);
    }
    for (size_t effect = 0; effect < TB_RAY_EFFECT_COUNT; effect++)
    {
        tb_rays_destroy_history(renderer, &rays->signals[effect]);
    }
    tb_rays_destroy_history(renderer, &rays->behind);
    rays->history_width = 0;
    rays->history_height = 0;
    rays->history_effects = 0;
    rays->history_valid = false;
}

void tb_renderer_rays_forget(tb_renderer *renderer)
{
    tb_rays *const rays = &renderer->rays;

    for (size_t index = 0; index < rays->mesh_count; index++)
    {
        tb_rhi_acceleration_destroy(renderer->device, rays->meshes[index].structure);
        rays->meshes[index].structure = TB_LITERAL(tb_rhi_acceleration){0};
        rays->meshes[index].built = false;
    }
    for (size_t index = 0; index < rays->skin_count; index++)
    {
        tb_rhi_acceleration_destroy(renderer->device, rays->skins[index].structure);
    }
    rays->skin_count = 0;
    tb_rhi_acceleration_destroy(renderer->device, rays->scene);
    rays->scene = TB_LITERAL(tb_rhi_acceleration){0};
    rays->scene_capacity = 0;
    tb_rhi_buffer_destroy(renderer->device, rays->scratch);
    rays->scratch = TB_LITERAL(tb_rhi_buffer){0};
    rays->scratch_capacity = 0;
    rays->effects = 0;
    tb_rays_destroy_histories(renderer);
    tb_rays_destroy_pipelines(renderer);
}

void tb_renderer_rays_destroy(tb_renderer *renderer)
{
    tb_rays *const rays = &renderer->rays;

    tb_renderer_rays_forget(renderer);
    tb_free(rays->meshes);
    tb_free(rays->skins);
    tb_free(rays->builds);
    tb_free(rays->geometries);
    tb_free(rays->instances);
    *rays = TB_LITERAL(tb_rays) TB_ZERO;
}

size_t tb_renderer_rays_add_mesh(tb_renderer *renderer)
{
    tb_rays *const rays = &renderer->rays;
    size_t slot = 0;

    while (slot < rays->mesh_count && rays->meshes[slot].used)
    {
        slot++;
    }
    if (slot == rays->mesh_capacity)
    {
        rays->mesh_capacity = rays->mesh_capacity == 0 ? 64 : rays->mesh_capacity * 2;
        rays->meshes = (tb_ray_mesh *)tb_realloc_array(rays->meshes, rays->mesh_capacity,
                                                       sizeof(*rays->meshes));
    }
    if (slot == rays->mesh_count)
    {
        rays->mesh_count++;
    }
    rays->meshes[slot] = TB_LITERAL(tb_ray_mesh){.used = true};
    return slot;
}

void tb_renderer_rays_remove_mesh(tb_renderer *renderer, size_t slot)
{
    tb_ray_mesh *const mesh = &renderer->rays.meshes[slot];

    /* The frames before may trace it: it goes once the GPU is done. */
    tb_rhi_acceleration_destroy(renderer->device, mesh->structure);
    *mesh = TB_LITERAL(tb_ray_mesh) TB_ZERO;
}

/* ---------------------------------------------------------------------------
 * The frame's scene.
 * ------------------------------------------------------------------------- */

/* What a draw's triangles are, of its own mesh or of the frame's skinned
 * vertices; false when these did not fit in the frame's uploads. */
static bool tb_rays_geometry_of(tb_renderer *renderer, const tb_renderer_draw *draw,
                                uint64_t cpu_skinned, tb_rhi_ray_geometry *geometry)
{
    const tb_mesh *const mesh = draw->mesh;
    const size_t stride = draw->skinned ? sizeof(tb_skinned_vertex) : sizeof(tb_mesh_vertex);

    *geometry =
        TB_LITERAL(tb_rhi_ray_geometry){.vertices = mesh->vertices,
                                        .vertex_stride = sizeof(tb_mesh_vertex),
                                        .vertex_count = (uint32_t)(mesh->vertex_bytes / stride),
                                        .indices = mesh->indices,
                                        .index_count = mesh->index_count,
                                        .index_format = TB_RHI_FORMAT_R32_UINT,
                                        .opaque = true};
    if (draw->skinned_on_cpu)
    {
        geometry->vertices = renderer->frames[renderer->slot].upload;
        geometry->vertex_offset = cpu_skinned + draw->skinned_offset;
        return cpu_skinned != UINT64_MAX;
    }
    if (draw->skinned)
    {
        geometry->vertices = tb_renderer_skinning_buffer(renderer);
        geometry->vertex_offset = draw->skinned_offset;
    }
    return true;
}

static tb_rhi_acceleration tb_rays_make_bottom(tb_renderer *renderer,
                                               const tb_rhi_ray_geometry *geometry, uint32_t flags,
                                               uint64_t *scratch)
{
    const tb_rhi_acceleration_desc desc = {
        .geometries = geometry, .geometry_count = 1, .flags = flags, .name = "mesh to trace"};
    tb_rhi_acceleration made = {0};
    tb_rhi_ray_sizes sizes = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    if (tb_rhi_acceleration_create(renderer->device, &desc, &made, &error) != TB_RHI_OK)
    {
        tb_fatal("renderer: no memory for a mesh's acceleration structure: %s", error.message);
    }
    tb_rhi_acceleration_sizes(renderer->device, &desc, &sizes);
    const uint64_t most =
        sizes.build_scratch > sizes.update_scratch ? sizes.build_scratch : sizes.update_scratch;
    *scratch =
        (most + TB_RHI_RAY_SCRATCH_ALIGNMENT - 1u) & ~(uint64_t)(TB_RHI_RAY_SCRATCH_ALIGNMENT - 1u);
    return made;
}

/* Have the frame build a bottom structure, or update it, with scratch of its own. */
static void tb_rays_add_build(tb_rays *rays, tb_rhi_acceleration target,
                              const tb_rhi_ray_geometry *geometry, uint64_t scratch, bool update)
{
    if (rays->build_count == rays->build_capacity)
    {
        rays->build_capacity = rays->build_capacity == 0 ? 64 : rays->build_capacity * 2;
        rays->builds = (tb_rhi_acceleration_build *)tb_realloc_array(
            rays->builds, rays->build_capacity, sizeof(*rays->builds));
        rays->geometries = (tb_rhi_ray_geometry *)tb_realloc_array(
            rays->geometries, rays->build_capacity, sizeof(*rays->geometries));
    }
    rays->builds[rays->build_count] =
        TB_LITERAL(tb_rhi_acceleration_build){.target = target,
                                              .geometry_count = 1,
                                              .scratch_offset = rays->build_scratch,
                                              .update = update};
    rays->geometries[rays->build_count] = *geometry;
    rays->build_scratch += scratch;
    rays->build_count++;
}

/* The structure of a mesh that does not bend, built the first time. */
static tb_rhi_acceleration tb_rays_still(tb_renderer *renderer, const tb_mesh *mesh,
                                         const tb_rhi_ray_geometry *geometry)
{
    tb_ray_mesh *const kept = &renderer->rays.meshes[mesh->ray_slot];

    if (kept->structure.generation == 0)
    {
        kept->structure = tb_rays_make_bottom(renderer, geometry, 0, &kept->scratch);
    }
    if (!kept->built)
    {
        tb_rays_add_build(&renderer->rays, kept->structure, geometry, kept->scratch, false);
        kept->built = true;
    }
    return kept->structure;
}

/* The structure of the frame's skinned draw of an index. Only its vertices may differ
 * from those it was built of for it to be updated; and the frames' builds are spread
 * over the draws, so that no frame has them all. */
static tb_rhi_acceleration tb_rays_bent(tb_renderer *renderer, size_t index,
                                        const tb_rhi_ray_geometry *geometry)
{
    tb_rays *const rays = &renderer->rays;
    tb_ray_skin *skin = NULL;
    bool update = (rays->frame + index) % TB_RAY_BUILD_EVERY != 0;

    if (index == rays->skin_capacity)
    {
        rays->skin_capacity = rays->skin_capacity == 0 ? 16 : rays->skin_capacity * 2;
        rays->skins =
            (tb_ray_skin *)tb_realloc_array(rays->skins, rays->skin_capacity, sizeof(*rays->skins));
    }
    if (index == rays->skin_count)
    {
        rays->skins[index] = TB_LITERAL(tb_ray_skin) TB_ZERO;
        rays->skin_count++;
    }
    skin = &rays->skins[index];
    if (skin->vertex_count != geometry->vertex_count || skin->index_count != geometry->index_count)
    {
        tb_rhi_acceleration_destroy(renderer->device, skin->structure);
        skin->structure =
            tb_rays_make_bottom(renderer, geometry, TB_RHI_ACCELERATION_UPDATABLE, &skin->scratch);
        skin->vertex_count = geometry->vertex_count;
        skin->index_count = geometry->index_count;
        update = false;
    }
    update = update && skin->indices.index == geometry->indices.index &&
             skin->indices.generation == geometry->indices.generation;
    skin->indices = geometry->indices;
    tb_rays_add_build(rays, skin->structure, geometry, skin->scratch, update);
    return skin->structure;
}

static tb_rhi_ray_instance tb_rays_instance(const tb_renderer_draw *draw,
                                            tb_rhi_acceleration bottom, size_t id)
{
    const tb_vec4 *const columns = draw->transform.columns;

    return TB_LITERAL(tb_rhi_ray_instance){
        .bottom = bottom,
        .transform = {{columns[0].x, columns[1].x, columns[2].x, columns[3].x},
                      {columns[0].y, columns[1].y, columns[2].y, columns[3].y},
                      {columns[0].z, columns[1].z, columns[2].z, columns[3].z}},
        .id = (uint32_t)id,
        .mask = UINT8_MAX,
        .two_sided = true,
        .counter_clockwise = true,
        .cut_out = draw->material != NULL && tb_material_is_cut_out(draw->material)};
}

/* Make the scene's structure large enough. */
static void tb_rays_make_scene(tb_renderer *renderer, uint32_t instances)
{
    tb_rays *const rays = &renderer->rays;
    tb_rhi_acceleration_desc desc = {.name = "scene to trace"};
    tb_rhi_ray_sizes sizes = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    uint32_t capacity = TB_RAY_MIN_INSTANCES;

    if (instances <= rays->scene_capacity)
    {
        return;
    }
    while (capacity < instances)
    {
        capacity *= 2u;
    }
    tb_rhi_acceleration_destroy(renderer->device, rays->scene);
    rays->scene = TB_LITERAL(tb_rhi_acceleration){0};
    desc.max_instances = capacity;
    if (tb_rhi_acceleration_create(renderer->device, &desc, &rays->scene, &error) != TB_RHI_OK)
    {
        tb_fatal("renderer: no memory for the scene's acceleration structure: %s", error.message);
    }
    tb_rhi_acceleration_sizes(renderer->device, &desc, &sizes);
    rays->scene_scratch = sizes.build_scratch;
    rays->scene_capacity = capacity;
}

/* Make the scratch memory large enough for the frame's builds: the bottom
 * structures' side by side, then the scene's once they are done. */
static void tb_rays_make_scratch(tb_renderer *renderer)
{
    tb_rays *const rays = &renderer->rays;
    const uint64_t needed =
        rays->build_scratch > rays->scene_scratch ? rays->build_scratch : rays->scene_scratch;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    uint64_t capacity = TB_RAY_MIN_SCRATCH;

    if (needed <= rays->scratch_capacity)
    {
        return;
    }
    while (capacity < needed)
    {
        capacity *= 2u;
    }
    tb_rhi_buffer_destroy(renderer->device, rays->scratch);
    rays->scratch = TB_LITERAL(tb_rhi_buffer){0};
    if (tb_rhi_buffer_create(renderer->device,
                             TB_TEMPORARY(tb_rhi_buffer_desc, .size = capacity,
                                          .usage = TB_RHI_BUFFER_STORAGE,
                                          .name = "acceleration scratch"),
                             &rays->scratch, &error) != TB_RHI_OK)
    {
        tb_fatal("renderer: no memory to build acceleration structures: %s", error.message);
    }
    rays->scratch_capacity = capacity;
    rays->scratch_state = TB_RHI_STATE_COMMON;
}

/* Place a draw as the next of the frame's instances; false when its triangles
 * did not fit in the frame's uploads. */
static bool tb_rays_place(tb_renderer *renderer, const tb_renderer_draw *draw, uint64_t cpu_skinned,
                          uint64_t records, size_t count, size_t *skins)
{
    tb_rays *const rays = &renderer->rays;
    tb_rhi_ray_geometry geometry = TB_ZERO;
    tb_rhi_acceleration bottom = {0};
    tb_ray_record record = {0};

    if (!tb_rays_geometry_of(renderer, draw, cpu_skinned, &geometry))
    {
        return false;
    }
    bottom = draw->skinned ? tb_rays_bent(renderer, *skins, &geometry)
                           : tb_rays_still(renderer, draw->mesh, &geometry);
    *skins += draw->skinned ? 1u : 0u;
    record = tb_renderer_material_record(renderer, draw);
    record.vertices = tb_rhi_buffer_index(renderer->device, geometry.vertices);
    record.vertex_offset = (uint32_t)geometry.vertex_offset;
    record.indices = tb_rhi_buffer_index(renderer->device, geometry.indices);
    tb_rhi_buffer_write(renderer->device, renderer->frames[renderer->slot].upload,
                        records + count * sizeof(record), &record, sizeof(record));
    rays->instances[count] = tb_rays_instance(draw, bottom, count);
    return true;
}

/* Gather the frame's instances, their records written at `records`: how
 * many there are. */
static size_t tb_rays_gather(tb_renderer *renderer, uint64_t cpu_skinned, uint64_t records)
{
    tb_rays *const rays = &renderer->rays;
    size_t count = 0;
    size_t skins = 0;

    rays->build_count = 0;
    rays->build_scratch = 0;
    if (renderer->draw_count > rays->instance_capacity)
    {
        rays->instance_capacity = renderer->draw_count * 2u;
        rays->instances = (tb_rhi_ray_instance *)tb_realloc_array(
            rays->instances, rays->instance_capacity, sizeof(*rays->instances));
    }
    for (size_t index = 0; index < renderer->draw_count; index++)
    {
        const tb_renderer_draw *const draw = &renderer->draws[index];

        /* What is seen through neither stops a ray nor shows in one. */
        if (!tb_material_is_transparent(draw->material) &&
            tb_rays_place(renderer, draw, cpu_skinned, records, count, &skins))
        {
            count++;
        }
    }
    /* With nothing else in view, one of those is placed where no ray meets it,
     * since a scene is never of nothing. */
    for (size_t index = 0; index < renderer->draw_count && count == 0; index++)
    {
        if (tb_rays_place(renderer, &renderer->draws[index], cpu_skinned, records, count, &skins))
        {
            rays->instances[count].mask = 0;
            count++;
        }
    }
    return count;
}

/* The pixels a side that share a ray of an effect. What a mirror shows and the edges
 * of the first lights' shadows are too fine to share one, and an upscaler that
 * denoises is given a ray for every pixel. */
static uint32_t tb_rays_spacing(const tb_renderer *renderer, tb_ray_effect effect)
{
    const bool soft = effect == TB_RAY_BOUNCE || effect == TB_RAY_LIGHTS;

    return soft && renderer->quality.ray_spacing == 2u && !renderer->reconstructing ? 2u : 1u;
}

/* The cells a side of a grid over so many pixels. */
static uint32_t tb_rays_cells(uint32_t pixels, uint32_t spacing)
{
    return (pixels + spacing - 1u) / spacing;
}

static void tb_rays_make_history(tb_renderer *renderer, tb_ray_history *history, uint32_t spacing)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    if (history->textures[0].generation != 0)
    {
        return;
    }
    for (size_t index = 0; index < 2; index++)
    {
        if (tb_rhi_texture_create(
                renderer->device,
                TB_TEMPORARY(tb_rhi_texture_desc, .format = TB_RAY_FORMAT,
                             .width = tb_rays_cells(renderer->render_width, spacing),
                             .height = tb_rays_cells(renderer->render_height, spacing),
                             .usage = TB_RHI_TEXTURE_SAMPLED | TB_RHI_TEXTURE_STORAGE,
                             .name = "ray history"),
                &history->textures[index], &error) != TB_RHI_OK)
        {
            tb_fatal("renderer: no memory for the rays' histories: %s", error.message);
        }
    }
}

/* Make the histories of the frame's size and effects, when they are not. */
static void tb_rays_size_histories(tb_renderer *renderer)
{
    tb_rays *const rays = &renderer->rays;
    /* An upscaler that denoises keeps what it needs of the frames before. */
    const uint32_t kept = (renderer->reconstructing ? 0u : rays->effects) |
                          (rays->settles_behind ? 1u << TB_RAY_SIGNAL_BEHIND : 0u);

    if (kept == 0)
    {
        tb_rays_destroy_histories(renderer);
        return;
    }
    if (rays->history_width == renderer->render_width &&
        rays->history_height == renderer->render_height && rays->history_effects == kept &&
        rays->history_spacing == renderer->quality.ray_spacing)
    {
        return;
    }
    tb_rays_destroy_histories(renderer);
    for (size_t effect = 0; effect < TB_RAY_EFFECT_COUNT; effect++)
    {
        if ((kept & (1u << effect)) != 0)
        {
            const uint32_t spacing = tb_rays_spacing(renderer, (tb_ray_effect)effect);
            tb_rays_make_history(renderer, &rays->signals[effect], spacing);
            tb_rays_make_history(renderer, &rays->geometry[spacing - 1u], spacing);
        }
    }
    if (rays->settles_behind)
    {
        tb_rays_make_history(renderer, &rays->behind, 1);
        tb_rays_make_history(renderer, &rays->geometry[0], 1);
    }
    rays->history_width = renderer->render_width;
    rays->history_height = renderer->render_height;
    rays->history_effects = kept;
    rays->history_spacing = renderer->quality.ray_spacing;
}

/* The radians a pixel spans, down the middle of the view; for an
 * orthographic one, nearly none. */
static float tb_rays_pixel_span(const tb_renderer *renderer)
{
    const tb_mat4 projection = tb_renderer_projection(renderer);

    if (renderer->camera.projection != TB_CAMERA_PERSPECTIVE)
    {
        return 0.0005f;
    }
    return 2.0f / (fabsf(projection.columns[1].y) * (float)renderer->render_height);
}

void tb_renderer_rays_prepare(tb_renderer *renderer, tb_vec2 jitter, uint64_t cpu_skinned,
                              tb_ray_recording *recording)
{
    tb_rays *const rays = &renderer->rays;
    const tb_renderer_quality *const quality = &renderer->quality;
    const tb_rhi_buffer uploads = renderer->frames[renderer->slot].upload;
    tb_ray_constants constants = TB_ZERO;
    uint64_t records = 0;
    uint64_t instances = 0;
    size_t count = 0;

    recording->renderer = renderer;
    recording->constants = UINT64_MAX;
    rays->settles_behind = false;
    rays->effects =
        (quality->ray_shadows ? 1u << TB_RAY_SHADOWS : 0u) |
        (quality->ray_reflections ? 1u << TB_RAY_REFLECTIONS : 0u) |
        (quality->ray_bounce ? 1u << TB_RAY_BOUNCE : 0u) |
        (quality->ray_shadows && tb_renderer_shares_shadows(renderer) ? 1u << TB_RAY_LIGHTS : 0u);
    if (rays->effects == 0 || renderer->draw_count == 0)
    {
        rays->effects = 0;
        return;
    }
    rays->effects |= quality->path_tracing ? TB_RAY_PATHS : 0u;
    records = tb_renderer_upload_reserve(renderer, renderer->draw_count * sizeof(tb_ray_record),
                                         sizeof(tb_ray_record));
    instances = tb_renderer_upload_reserve(
        renderer, renderer->draw_count * TB_RHI_RAY_INSTANCE_BYTES, TB_RHI_RAY_INSTANCE_ALIGNMENT);
    recording->constants =
        tb_renderer_upload_reserve(renderer, sizeof(constants), TB_RHI_CONSTANT_ALIGNMENT);
    if (records == UINT64_MAX || instances == UINT64_MAX || recording->constants == UINT64_MAX)
    {
        rays->effects = 0; /* this frame is drawn as the raster mode's */
        return;
    }
    count = tb_rays_gather(renderer, cpu_skinned, records);
    if (count == 0)
    {
        rays->effects = 0;
        return;
    }
    tb_rhi_ray_instances_write(renderer->device, uploads, instances, rays->instances, count);
    tb_rays_make_scene(renderer, (uint32_t)count);
    tb_rays_make_scratch(renderer);
    for (size_t index = 0; index < rays->build_count; index++)
    {
        rays->builds[index].geometries = &rays->geometries[index];
        rays->builds[index].scratch = rays->scratch;
    }
    rays->scene_build = TB_LITERAL(tb_rhi_acceleration_build){.target = rays->scene,
                                                              .instances = uploads,
                                                              .instance_offset = instances,
                                                              .instance_count = (uint32_t)count,
                                                              .scratch = rays->scratch};
    rays->settles_behind = renderer->reconstructing && renderer->transmissive_count > 0;
    tb_rays_size_histories(renderer);
    constants.to_previous = renderer->previous_clip;
    constants.scene[0] = tb_rhi_acceleration_index(renderer->device, rays->scene);
    constants.scene[1] = (uint32_t)records;
    constants.scene[2] = rays->frame;
    constants.scene[3] = rays->history_valid && renderer->previous_clip_known ? 1u : 0u;
    constants.cone =
        TB_LITERAL(tb_vec4){tb_rays_pixel_span(renderer), TB_RAY_FARTHEST,
                            rays->previous_jitter.x - jitter.x, rays->previous_jitter.y - jitter.y};
    memcpy(recording->scene, constants.scene, sizeof(recording->scene));
    recording->cone = constants.cone;
    rays->previous_jitter = jitter;
    tb_rhi_buffer_write(renderer->device, uploads, recording->constants, &constants,
                        sizeof(constants));
}

/* ---------------------------------------------------------------------------
 * The passes.
 * ------------------------------------------------------------------------- */

static void tb_rays_execute_build(const tb_render_graph_pass_context *pass)
{
    const tb_ray_recording *const recording = (const tb_ray_recording *)pass->context;
    const tb_rays *const rays = &recording->renderer->rays;

    /* The frame before may still trace what this one builds again. */
    tb_rhi_cmd_acceleration_barrier(pass->list);
    if (rays->build_count > 0)
    {
        tb_rhi_cmd_build_accelerations(pass->list, rays->builds, rays->build_count);
        tb_rhi_cmd_acceleration_barrier(pass->list);
        tb_rhi_cmd_barrier(pass->list, TB_TEMPORARY(tb_rhi_barrier, .buffer = rays->scratch,
                                                    .before = TB_RHI_STATE_STORAGE,
                                                    .after = TB_RHI_STATE_STORAGE));
    }
    tb_rhi_cmd_build_accelerations(pass->list, &rays->scene_build, 1);
    tb_rhi_cmd_acceleration_barrier(pass->list);
}

static uint32_t tb_rays_index(const tb_ray_recording *recording,
                              const tb_render_graph_pass_context *pass,
                              tb_render_graph_texture texture)
{
    return texture.id == 0
               ? 0u
               : tb_rhi_texture_index(recording->renderer->device,
                                      tb_render_graph_rhi_texture(pass->graph, texture));
}

static uint32_t tb_rays_storage(const tb_ray_recording *recording,
                                const tb_render_graph_pass_context *pass,
                                tb_render_graph_texture texture)
{
    return tb_rhi_texture_storage_index(recording->renderer->device,
                                        tb_render_graph_rhi_texture(pass->graph, texture));
}

/* The indices every pass over a grid of the frame shares. */
static tb_ray_indices tb_rays_shared(const tb_ray_recording *recording,
                                     const tb_render_graph_pass_context *pass, uint32_t spacing)
{
    const tb_ray_grid *const grid = &recording->grids[spacing - 1u];

    return TB_LITERAL(tb_ray_indices){
        .base_color = tb_rays_index(recording, pass, recording->base_color),
        .normal = tb_rays_index(recording, pass, recording->normal),
        .surface = tb_rays_index(recording, pass, recording->surface),
        .depth = tb_rays_index(recording, pass, recording->depth),
        .motion = tb_rays_index(recording, pass, recording->motion),
        .geometry = tb_rays_index(recording, pass, grid->geometry),
        .geometry_before = tb_rays_index(recording, pass, grid->geometry_before),
        .spacing = spacing};
}

static void tb_rays_dispatch(const tb_ray_recording *recording, tb_rhi_command_list *list,
                             tb_ray_pipeline pipeline, const tb_ray_indices *indices)
{
    const tb_renderer *const renderer = recording->renderer;
    /* Every pass writes a cell a thread, but for the one that makes pixels of them. */
    const uint32_t spacing = pipeline == TB_RAY_PIPELINE_UPSAMPLE ? 1u : indices->spacing;
    const uint32_t width = tb_rays_cells(renderer->render_width, spacing);
    const uint32_t height = tb_rays_cells(renderer->render_height, spacing);
    const tb_rhi_buffer uploads = renderer->frames[renderer->slot].upload;

    tb_rhi_cmd_pipeline(list, renderer->rays.pipelines[pipeline]);
    tb_rhi_cmd_push_constants(list, indices, sizeof(*indices));
    tb_rhi_cmd_constant_buffer(list, 0, uploads, recording->lighting);
    tb_rhi_cmd_constant_buffer(list, 1, uploads, recording->constants);
    tb_rhi_cmd_dispatch(list, (width + TB_RAY_GROUP - 1u) / TB_RAY_GROUP,
                        (height + TB_RAY_GROUP - 1u) / TB_RAY_GROUP, 1);
}

static void tb_rays_execute_geometry(const tb_render_graph_pass_context *pass)
{
    const tb_ray_grid *const grid = (const tb_ray_grid *)pass->context;
    const tb_ray_recording *const recording = grid->recording;
    tb_ray_indices indices = tb_rays_shared(recording, pass, grid->spacing);

    indices.geometry = 0; /* it is what this pass writes */
    indices.output = tb_rays_storage(recording, pass, grid->geometry);
    tb_rays_dispatch(recording, pass->list, TB_RAY_PIPELINE_GEOMETRY, &indices);
}

static void tb_rays_execute_trace(const tb_render_graph_pass_context *pass)
{
    static const tb_ray_pipeline pipelines[TB_RAY_EFFECT_COUNT][2] = {
        TB_ENTRY(TB_RAY_SHADOWS, {TB_RAY_PIPELINE_SHADOWS, TB_RAY_PIPELINE_SHADOWS}),
        TB_ENTRY(TB_RAY_REFLECTIONS,
                 {TB_RAY_PIPELINE_REFLECTIONS, TB_RAY_PIPELINE_PATH_REFLECTIONS}),
        TB_ENTRY(TB_RAY_BOUNCE, {TB_RAY_PIPELINE_BOUNCE, TB_RAY_PIPELINE_PATH_BOUNCE}),
        TB_ENTRY(TB_RAY_LIGHTS, {TB_RAY_PIPELINE_LIGHTS, TB_RAY_PIPELINE_LIGHTS})};
    const tb_ray_signal *const signal = (const tb_ray_signal *)pass->context;
    const bool paths = (signal->recording->renderer->rays.effects & TB_RAY_PATHS) != 0;
    tb_ray_indices indices = tb_rays_shared(signal->recording, pass, signal->spacing);

    indices.output = tb_rays_storage(signal->recording, pass, signal->traced);
    tb_rays_dispatch(signal->recording, pass->list, pipelines[signal->effect][paths ? 1 : 0],
                     &indices);
}

static void tb_rays_turn(const tb_render_graph_pass_context *pass, tb_render_graph_texture texture,
                         tb_rhi_state before, tb_rhi_state after)
{
    tb_rhi_cmd_barrier(pass->list,
                       TB_TEMPORARY(tb_rhi_barrier,
                                    .texture = tb_render_graph_rhi_texture(pass->graph, texture),
                                    .before = before, .after = after));
}

static uint32_t tb_rays_filters(tb_ray_effect effect, uint32_t spacing)
{
    return tb_ray_filters[effect] - (spacing - 1u);
}

/* Accumulate a signal, then filter it back and forth between two textures.
 * The graph gives the pass what it writes to be stored in, and is given it
 * back so. */
static void tb_rays_execute_denoise(const tb_render_graph_pass_context *pass)
{
    const tb_ray_signal *const signal = (const tb_ray_signal *)pass->context;
    const tb_ray_recording *const recording = signal->recording;
    tb_ray_indices indices = tb_rays_shared(recording, pass, signal->spacing);
    const uint32_t filters = tb_rays_filters(signal->effect, signal->spacing);
    tb_render_graph_texture source = signal->now;

    indices.signal = (uint32_t)signal->effect;
    indices.input = tb_rays_index(recording, pass, signal->traced);
    indices.history = tb_rays_index(recording, pass, signal->before);
    indices.output = tb_rays_storage(recording, pass, signal->now);
    tb_rays_dispatch(recording, pass->list, TB_RAY_PIPELINE_ACCUMULATE, &indices);
    for (uint32_t index = 0; index < filters; index++)
    {
        const tb_render_graph_texture target = signal->filtered[index % 2u];
        tb_rays_turn(pass, source, TB_RHI_STATE_STORAGE, TB_RHI_STATE_SHADER_READ);
        indices.input = tb_rays_index(recording, pass, source);
        indices.output = tb_rays_storage(recording, pass, target);
        indices.step = 1u << index;
        tb_rays_dispatch(recording, pass->list, TB_RAY_PIPELINE_FILTER, &indices);
        tb_rays_turn(pass, source, TB_RHI_STATE_SHADER_READ, TB_RHI_STATE_STORAGE);
        source = target;
    }
}

/* Make pixels of a signal's cells. */
static void tb_rays_execute_upsample(const tb_render_graph_pass_context *pass)
{
    const tb_ray_signal *const signal = (const tb_ray_signal *)pass->context;
    const tb_ray_recording *const recording = signal->recording;
    const uint32_t filters = tb_rays_filters(signal->effect, signal->spacing);
    tb_ray_indices indices = tb_rays_shared(recording, pass, signal->spacing);

    indices.input = tb_rays_index(recording, pass, signal->filtered[(filters - 1u) % 2u]);
    indices.output = tb_rays_storage(recording, pass, signal->upsampled);
    tb_rays_dispatch(recording, pass->list, TB_RAY_PIPELINE_UPSAMPLE, &indices);
}

static void tb_rays_access(tb_render_graph_pass *pass, tb_render_graph_texture texture,
                           tb_rhi_state state)
{
    pass->accesses[pass->access_count] =
        TB_LITERAL(tb_render_graph_access){.texture = texture, .state = state};
    pass->access_count++;
}

/* What every pass over a grid of the G-buffer reads. */
static void tb_rays_read_gbuffer(const tb_ray_recording *recording, uint32_t spacing,
                                 tb_render_graph_pass *pass)
{
    const tb_render_graph_texture before = recording->grids[spacing - 1u].geometry_before;

    tb_rays_access(pass, recording->base_color, TB_RHI_STATE_SHADER_READ);
    tb_rays_access(pass, recording->normal, TB_RHI_STATE_SHADER_READ);
    tb_rays_access(pass, recording->surface, TB_RHI_STATE_SHADER_READ);
    tb_rays_access(pass, recording->depth, TB_RHI_STATE_SHADER_READ);
    tb_rays_access(pass, recording->motion, TB_RHI_STATE_SHADER_READ);
    if (before.id != 0)
    {
        tb_rays_access(pass, before, TB_RHI_STATE_SHADER_READ);
    }
}

static tb_render_graph_texture tb_rays_target(tb_renderer *renderer, uint32_t spacing,
                                              const char *name)
{
    return tb_render_graph_create_texture(
        renderer->graph,
        TB_TEMPORARY(tb_rhi_texture_desc, .format = TB_RAY_FORMAT,
                     .width = tb_rays_cells(renderer->render_width, spacing),
                     .height = tb_rays_cells(renderer->render_height, spacing),
                     .usage = TB_RHI_TEXTURE_SAMPLED | TB_RHI_TEXTURE_STORAGE),
        name);
}

static tb_render_graph_texture tb_rays_import(tb_renderer *renderer, tb_ray_history *history,
                                              uint32_t which, const char *name)
{
    const tb_rhi_state state = history->states[which];

    history->states[which] = TB_RHI_STATE_SHADER_READ;
    return tb_render_graph_import_texture(renderer->graph, history->textures[which], state,
                                          TB_RHI_STATE_SHADER_READ, name);
}

static void tb_rays_record_signal(tb_renderer *renderer, tb_ray_recording *recording,
                                  tb_ray_effect effect)
{
    static const char *const names[TB_RAY_EFFECT_COUNT][3] = {
        TB_ENTRY(TB_RAY_SHADOWS, {"ray shadows", "denoise shadows", "upsample shadows"}),
        TB_ENTRY(TB_RAY_REFLECTIONS,
                 {"ray reflections", "denoise reflections", "upsample reflections"}),
        TB_ENTRY(TB_RAY_BOUNCE, {"ray bounce", "denoise bounce", "upsample bounce"}),
        TB_ENTRY(TB_RAY_LIGHTS, {"ray lights", "denoise lights", "upsample lights"})};
    const uint32_t spacing = tb_rays_spacing(renderer, effect);
    const uint32_t filters = tb_rays_filters(effect, spacing);
    tb_rays *const rays = &renderer->rays;
    tb_ray_signal *const signal = &recording->signals[effect];
    tb_render_graph_pass pass = {
        .name = names[effect][0], .execute = tb_rays_execute_trace, .context = signal};

    signal->recording = recording;
    signal->effect = effect;
    signal->spacing = spacing;
    signal->traced = tb_rays_target(renderer, spacing, "traced");
    tb_rays_read_gbuffer(recording, spacing, &pass);
    tb_rays_access(&pass, signal->traced, TB_RHI_STATE_STORAGE);
    tb_render_graph_add_pass(renderer->graph, &pass);
    if (renderer->reconstructing)
    {
        signal->output = signal->traced; /* the upscaler denoises what it lights */
        return;
    }

    signal->filtered[0] = tb_rays_target(renderer, spacing, "filtered");
    signal->filtered[1] = tb_rays_target(renderer, spacing, "filtered back");
    signal->output = signal->filtered[(filters - 1u) % 2u];
    signal->before = tb_rays_import(renderer, &rays->signals[effect], 1u - rays->history_written,
                                    "signal before");
    signal->now =
        tb_rays_import(renderer, &rays->signals[effect], rays->history_written, "signal now");
    pass = TB_LITERAL(tb_render_graph_pass){
        .name = names[effect][1], .execute = tb_rays_execute_denoise, .context = signal};
    tb_rays_read_gbuffer(recording, spacing, &pass);
    tb_rays_access(&pass, recording->grids[spacing - 1u].geometry, TB_RHI_STATE_SHADER_READ);
    tb_rays_access(&pass, signal->traced, TB_RHI_STATE_SHADER_READ);
    tb_rays_access(&pass, signal->before, TB_RHI_STATE_SHADER_READ);
    tb_rays_access(&pass, signal->now, TB_RHI_STATE_STORAGE);
    tb_rays_access(&pass, signal->filtered[0], TB_RHI_STATE_STORAGE);
    tb_rays_access(&pass, signal->filtered[1], TB_RHI_STATE_STORAGE);
    tb_render_graph_add_pass(renderer->graph, &pass);
    if (spacing == 1)
    {
        return;
    }

    pass = TB_LITERAL(tb_render_graph_pass){
        .name = names[effect][2], .execute = tb_rays_execute_upsample, .context = signal};
    tb_rays_read_gbuffer(recording, spacing, &pass);
    tb_rays_access(&pass, recording->grids[spacing - 1u].geometry, TB_RHI_STATE_SHADER_READ);
    tb_rays_access(&pass, signal->output, TB_RHI_STATE_SHADER_READ);
    signal->upsampled = tb_rays_target(renderer, 1, "upsampled");
    signal->output = signal->upsampled;
    tb_rays_access(&pass, signal->upsampled, TB_RHI_STATE_STORAGE);
    tb_render_graph_add_pass(renderer->graph, &pass);
}

/* What the denoisers know the surfaces of a grid by, of this frame and of the last. */
static void tb_rays_record_geometry(tb_renderer *renderer, tb_ray_recording *recording,
                                    uint32_t spacing)
{
    tb_rays *const rays = &renderer->rays;
    tb_ray_history *const history = &rays->geometry[spacing - 1u];
    tb_ray_grid *const grid = &recording->grids[spacing - 1u];
    tb_render_graph_pass pass = {
        .name = "ray history", .execute = tb_rays_execute_geometry, .context = grid};

    if (history->textures[0].generation == 0)
    {
        return; /* no effect of the frame has cells of that size */
    }
    grid->recording = recording;
    grid->spacing = spacing;
    grid->geometry_before =
        tb_rays_import(renderer, history, 1u - rays->history_written, "ray geometry before");
    grid->geometry = tb_rays_import(renderer, history, rays->history_written, "ray geometry");
    tb_rays_read_gbuffer(recording, spacing, &pass);
    tb_rays_access(&pass, grid->geometry, TB_RHI_STATE_STORAGE);
    tb_render_graph_add_pass(renderer->graph, &pass);
}

void tb_renderer_rays_record(tb_renderer *renderer, tb_ray_recording *recording)
{
    tb_rays *const rays = &renderer->rays;
    tb_render_graph_pass pass = {.name = "ray scene",
                                 .never_cull = true,
                                 .execute = tb_rays_execute_build,
                                 .context = recording};

    if (rays->effects == 0)
    {
        return;
    }
    recording->scratch =
        tb_render_graph_import_buffer(renderer->graph, rays->scratch, rays->scratch_state,
                                      TB_RHI_STATE_STORAGE, "acceleration scratch");
    rays->scratch_state = TB_RHI_STATE_STORAGE;
    pass.accesses[0] = TB_LITERAL(tb_render_graph_access){.buffer = recording->scratch,
                                                          .state = TB_RHI_STATE_STORAGE};
    pass.access_count = 1;
    if (recording->skinned.id != 0)
    {
        pass.accesses[1] = TB_LITERAL(tb_render_graph_access){.buffer = recording->skinned,
                                                              .state = TB_RHI_STATE_GEOMETRY};
        pass.access_count = 2;
    }
    tb_render_graph_add_pass(renderer->graph, &pass);
    if (recording->lighting == UINT64_MAX)
    {
        return; /* no lights to trace to, and nothing is lit */
    }

    if (!renderer->reconstructing || rays->settles_behind)
    {
        for (uint32_t spacing = 1; spacing <= TB_RAY_GRIDS; spacing++)
        {
            tb_rays_record_geometry(renderer, recording, spacing);
        }
    }
    for (uint32_t effect = 0; effect < TB_RAY_EFFECT_COUNT; effect++)
    {
        if ((rays->effects & (1u << effect)) != 0)
        {
            tb_rays_record_signal(renderer, recording, (tb_ray_effect)effect);
        }
    }
}

static void tb_rays_execute_settle(const tb_render_graph_pass_context *pass)
{
    const tb_ray_recording *const recording = (const tb_ray_recording *)pass->context;
    tb_ray_indices indices = tb_rays_shared(recording, pass, 1);

    indices.signal = TB_RAY_SIGNAL_BEHIND;
    indices.input = tb_rays_index(recording, pass, recording->lit);
    indices.history = tb_rays_index(recording, pass, recording->behind_before);
    indices.output = tb_rays_storage(recording, pass, recording->behind);
    tb_rays_dispatch(recording, pass->list, TB_RAY_PIPELINE_ACCUMULATE, &indices);
}

tb_render_graph_texture tb_renderer_rays_settle(tb_renderer *renderer, tb_ray_recording *recording,
                                                tb_render_graph_texture scene)
{
    tb_rays *const rays = &renderer->rays;
    tb_render_graph_pass pass = {
        .name = "settle behind", .execute = tb_rays_execute_settle, .context = recording};

    if (!rays->settles_behind)
    {
        return scene;
    }
    recording->lit = scene;
    recording->behind_before =
        tb_rays_import(renderer, &rays->behind, 1u - rays->history_written, "light behind before");
    recording->behind =
        tb_rays_import(renderer, &rays->behind, rays->history_written, "light behind now");
    tb_rays_read_gbuffer(recording, 1, &pass);
    tb_rays_access(&pass, recording->grids[0].geometry, TB_RHI_STATE_SHADER_READ);
    tb_rays_access(&pass, recording->lit, TB_RHI_STATE_SHADER_READ);
    tb_rays_access(&pass, recording->behind_before, TB_RHI_STATE_SHADER_READ);
    tb_rays_access(&pass, recording->behind, TB_RHI_STATE_STORAGE);
    tb_render_graph_add_pass(renderer->graph, &pass);
    return recording->behind;
}

void tb_renderer_rays_end_frame(tb_renderer *renderer)
{
    tb_rays *const rays = &renderer->rays;

    rays->history_valid = rays->effects != 0 && (!renderer->reconstructing || rays->settles_behind);
    rays->history_written = 1u - rays->history_written;
    rays->frame++;
    rays->effects = 0;
}
