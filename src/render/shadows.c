/* The sun's shadows: cascaded shadow maps (Engel, "Cascaded Shadow Maps",
 * 2006; Dimitrov, 2007). The view to the shadows' distance is cut in
 * slices, each with a square part of one depth texture that looks along the
 * light, so that what is near has finer shadows. A part is fitted to a
 * sphere around its slice and moves by whole texels, so that shadows keep
 * still as the camera turns and moves. Its depth reaches back to whatever
 * the frame draws nearer the light. */
#include "renderer_internal.h"

#include "badger/assert.h"

#include <math.h>
#include <string.h>

/* How far toward logarithmic the slices are cut, from even (0). */
#define TB_SHADOW_SPLIT 0.85f
/* Where the first slice begins, in meters. */
#define TB_SHADOW_NEAR 0.1f
/* A slice's radius is a whole number of these parts of a meter, so that
 * rounding does not change it from frame to frame. */
#define TB_SHADOW_RADIUS_PARTS 16.0f
/* Texels a surface is moved off itself along its normal, against shadows
 * of its own texels. */
#define TB_SHADOW_NORMAL_TEXELS 1.5f

/* What the shadow shader reads, as its ShadowConstants lays it out. */
typedef struct tb_shadow_constants
{
    tb_mat4 clip;     /* from the world */
    tb_vec4 uv;       /* the scale of the texture coordinates, then their offset */
    uint32_t texture; /* the bindless index of what cuts the surface out */
    uint32_t sampler;
    float cutoff;
    float alpha; /* what the texture's alpha is multiplied by */
    uint32_t uploads;
    uint32_t list; /* where in the uploads the batch's part of the view's list is */
} tb_shadow_constants;

TB_STATIC_ASSERT(sizeof(tb_shadow_constants) <= TB_RHI_PUSH_CONSTANT_BYTES,
                 "a shadow's constants as push constants");
TB_STATIC_ASSERT(sizeof(tb_packed_cascade) == 64u, "a cascade in 64 bytes");

float tb_shadow_split(uint32_t index, uint32_t count, float nearest, float farthest)
{
    const float share = (float)index / (float)count;
    const float even = nearest + (farthest - nearest) * share;
    const float logarithmic = nearest * powf(farthest / nearest, share);

    return even + (logarithmic - even) * TB_SHADOW_SPLIT;
}

/* The sphere around the camera's view between two distances. */
static tb_shadow_sphere tb_shadow_slice(const tb_camera *camera, const tb_mat4 *projection,
                                        float from, float to)
{
    const bool perspective = camera->projection == TB_CAMERA_PERSPECTIVE;
    const tb_vec3 forward = tb_quat_rotate(camera->orientation, TB_LITERAL(tb_vec3){0, 0, -1});
    const float across = 1.0f / projection->columns[0].x;
    const float down = 1.0f / projection->columns[1].y;
    const float slope = across * across + down * down; /* a corner's, squared, a meter away */
    tb_shadow_sphere sphere = TB_ZERO;
    float middle = 0.5f * (from + to);
    float radius = sqrtf(slope + 0.25f * (to - from) * (to - from));

    if (perspective)
    {
        /* As far from the near corners as from the far, unless the far lie
         * wider than that. */
        middle = fminf(0.5f * (from + to) * (1.0f + slope), to);
        radius = sqrtf(slope * to * to + (to - middle) * (to - middle));
    }
    sphere.center = tb_vec3_add(camera->position, tb_vec3_scale(forward, middle));
    sphere.radius = ceilf(radius * TB_SHADOW_RADIUS_PARTS) / TB_SHADOW_RADIUS_PARTS;
    return sphere;
}

tb_shadow_sphere tb_sphere_transformed(const tb_mat4 *transform, tb_shadow_sphere sphere)
{
    const tb_vec4 *const columns = transform->columns;
    const float x = tb_vec3_length(TB_LITERAL(tb_vec3){columns[0].x, columns[0].y, columns[0].z});
    const float y = tb_vec3_length(TB_LITERAL(tb_vec3){columns[1].x, columns[1].y, columns[1].z});
    const float z = tb_vec3_length(TB_LITERAL(tb_vec3){columns[2].x, columns[2].y, columns[2].z});

    return TB_LITERAL(tb_shadow_sphere){.center =
                                            tb_mat4_transform_point(*transform, sphere.center),
                                        .radius = sphere.radius * fmaxf(x, fmaxf(y, z))};
}

tb_shadow_cascade tb_shadow_fit(tb_shadow_sphere slice, tb_vec3 way, float nearest, uint32_t side)
{
    const tb_vec3 up =
        fabsf(way.y) > 0.99f ? TB_LITERAL(tb_vec3){0, 0, 1} : TB_LITERAL(tb_vec3){0, 1, 0};
    const tb_vec3 right = tb_vec3_normalize(tb_vec3_cross(way, up));
    const tb_vec3 above = tb_vec3_cross(right, way);
    const float texel = 2.0f * slice.radius / (float)side;
    const float x = floorf(tb_vec3_dot(slice.center, right) / texel) * texel;
    const float y = floorf(tb_vec3_dot(slice.center, above) / texel) * texel;
    const float farthest = tb_vec3_dot(slice.center, way) + slice.radius;
    const float first = fminf(nearest, farthest - 2.0f * slice.radius);
    const float across = 1.0f / slice.radius;
    const float deep = 1.0f / (farthest - first);
    tb_shadow_cascade cascade = TB_ZERO;

    /* Depth is reversed, as the scene's is: 1 nearest the light. */
    cascade.clip.columns[0] =
        TB_LITERAL(tb_vec4){right.x * across, above.x * across, -way.x * deep, 0.0f};
    cascade.clip.columns[1] =
        TB_LITERAL(tb_vec4){right.y * across, above.y * across, -way.y * deep, 0.0f};
    cascade.clip.columns[2] =
        TB_LITERAL(tb_vec4){right.z * across, above.z * across, -way.z * deep, 0.0f};
    cascade.clip.columns[3] = TB_LITERAL(tb_vec4){-x * across, -y * across, farthest * deep, 1.0f};
    cascade.texel = texel;
    cascade.depth_texel = texel * deep;
    return cascade;
}

/* The scene's light that casts shadows: the brightest directional one that
 * may. SIZE_MAX for none. */
static size_t tb_shadow_caster(const tb_renderer *renderer)
{
    size_t caster = SIZE_MAX;
    float brightest = 0.0f;

    for (size_t slot = 0; slot < renderer->light_slots; slot++)
    {
        const tb_light *const light = &renderer->lights[slot].light;
        const float bright = light->intensity * (light->color.x + light->color.y + light->color.z);
        if (renderer->lights[slot].used && light->kind == TB_LIGHT_DIRECTIONAL &&
            light->casts_shadow && bright > brightest)
        {
            caster = slot;
            brightest = bright;
        }
    }
    return caster;
}

static tb_packed_cascade tb_shadow_pack(const tb_shadow_cascade *cascade)
{
    const tb_vec4 *const columns = cascade->clip.columns;

    return TB_LITERAL(tb_packed_cascade){
        .across = {columns[0].x, columns[1].x, columns[2].x, columns[3].x},
        .down = {columns[0].y, columns[1].y, columns[2].y, columns[3].y},
        .deep = {columns[0].z, columns[1].z, columns[2].z, columns[3].z},
        .bias = {cascade->texel * TB_SHADOW_NORMAL_TEXELS, cascade->depth_texel, 0.0f, 0.0f}};
}

/* A part of the map, and the radius of the slice it holds. */
typedef struct tb_cascade_reach
{
    const tb_shadow_cascade *cascade;
    float radius;
} tb_cascade_reach;

/* Whether a draw casts, and its bounds reach into a cascade's square. */
static bool tb_shadow_reaches(const void *context, const tb_renderer *renderer, uint32_t draw)
{
    const tb_cascade_reach *const into = (const tb_cascade_reach *)context;
    const tb_shadow_cascade *const cascade = into->cascade;
    const tb_shadow_sphere bounds = renderer->draws[draw].bounds;
    const tb_vec3 at = tb_mat4_transform_point(cascade->clip, bounds.center);
    const float reach = 1.0f + bounds.radius / into->radius;
    const float deep = bounds.radius * cascade->depth_texel / cascade->texel;

    return fabsf(at.x) <= reach && fabsf(at.y) <= reach && at.z >= -deep &&
           !tb_material_is_transparent(renderer->draws[draw].material);
}

void tb_renderer_shadows_prepare(tb_renderer *renderer, tb_shadow_recording *recording)
{
    const tb_mat4 projection = tb_renderer_projection(renderer);
    const float distance = renderer->quality.shadow_distance;
    tb_packed_cascade packed[TB_SHADOW_CASCADES] = TB_ZERO;
    tb_light light = TB_ZERO;
    tb_vec3 way = {0};
    float nearest = INFINITY;

    recording->renderer = renderer;
    recording->caster = SIZE_MAX;
    recording->side = 0;
    recording->caster = tb_shadow_caster(renderer);
    if (renderer->quality.shadow_size == 0 || !renderer->deferred || renderer->draw_count == 0 ||
        ((renderer->rays.effects & (1u << TB_RAY_SHADOWS)) != 0 &&
         !tb_renderer_lights_air(renderer)))
    {
        return;
    }
    if (recording->caster == SIZE_MAX && renderer->light_count > 0)
    {
        return;
    }
    light = recording->caster == SIZE_MAX ? tb_renderer_default_light(renderer)
                                          : renderer->lights[recording->caster].light;
    way = tb_vec3_normalize(light.direction);
    for (size_t index = 0; index < renderer->draw_count; index++)
    {
        if (tb_material_is_transparent(renderer->draws[index].material))
        {
            continue;
        }
        const tb_shadow_sphere bounds = renderer->draws[index].bounds;
        nearest = fminf(nearest, tb_vec3_dot(bounds.center, way) - bounds.radius);
    }
    recording->side = renderer->quality.shadow_size;
    for (uint32_t index = 0; index < TB_SHADOW_CASCADES; index++)
    {
        const tb_shadow_sphere slice = tb_shadow_slice(
            &renderer->camera, &projection,
            tb_shadow_split(index, TB_SHADOW_CASCADES, TB_SHADOW_NEAR, distance),
            tb_shadow_split(index + 1u, TB_SHADOW_CASCADES, TB_SHADOW_NEAR, distance));
        recording->cascades[index] = tb_shadow_fit(slice, way, nearest, recording->side);
        packed[index] = tb_shadow_pack(&recording->cascades[index]);
    }
    recording->offset = tb_renderer_upload(renderer, packed, sizeof(packed), sizeof(packed[0]));
    if (recording->offset == UINT64_MAX)
    {
        recording->side = 0;
        return;
    }
    for (uint32_t index = 0; index < TB_SHADOW_CASCADES; index++)
    {
        const tb_cascade_reach into = {.cascade = &recording->cascades[index],
                                       .radius = recording->cascades[index].texel *
                                                 (float)recording->side * 0.5f};
        recording->seen[index] = tb_renderer_batches_see(renderer, tb_shadow_reaches, &into);
    }
}

void tb_shadow_draw_view(const tb_renderer *renderer, const tb_render_graph_pass_context *pass,
                         const tb_skinned_sources *skinned, const tb_mat4 *clip,
                         const tb_batch_view *view, tb_rhi_pipeline bound)
{
    const uint32_t uploads =
        tb_rhi_buffer_index(renderer->device, renderer->frames[renderer->slot].upload);

    for (size_t index = 0; index < view->run_count; index++)
    {
        const tb_batch_run *const run = tb_renderer_batch_run(renderer, view, index);
        const tb_renderer_draw *const draw = &renderer->draws[run->draw];
        tb_shadow_constants constants = {
            .clip = *clip,
            .uploads = uploads,
            .list = (uint32_t)(view->list + run->first * sizeof(uint32_t))};
        tb_rhi_pipeline pipeline = renderer->shadow_pipeline;
        tb_rhi_buffer vertices = {0};
        uint64_t offset = 0;
        if (!tb_renderer_draw_vertices(renderer, pass->graph, skinned, draw, &vertices, &offset))
        {
            continue; /* the frame's uploads ran out */
        }
        if (tb_material_cutout(draw->material, &constants.texture, &constants.uv,
                               &constants.cutoff))
        {
            pipeline = renderer->shadow_cutout_pipeline;
            constants.sampler = tb_rhi_sampler_index(renderer->device, renderer->material_sampler);
            constants.alpha = draw->color.w;
        }
        if (pipeline.index != bound.index || pipeline.generation != bound.generation)
        {
            tb_rhi_cmd_pipeline(pass->list, pipeline);
            bound = pipeline;
        }
        tb_rhi_cmd_push_constants(pass->list, &constants, sizeof(constants));
        tb_rhi_cmd_vertex_buffer(pass->list, 0, vertices, offset);
        tb_rhi_cmd_index_buffer(pass->list, draw->mesh->indices, 0, TB_RHI_FORMAT_R32_UINT);
        const tb_mesh_part part = tb_renderer_draw_part(draw);
        tb_rhi_cmd_draw_indexed(pass->list, part.index_count, run->count, part.first_index, 0, 0);
    }
}

static void tb_shadow_execute(const tb_render_graph_pass_context *pass)
{
    const tb_shadow_recording *const recording = (const tb_shadow_recording *)pass->context;
    const uint32_t side = recording->side;

    for (uint32_t index = 0; index < TB_SHADOW_CASCADES; index++)
    {
        const uint32_t x = (index & 1u) * side;
        const uint32_t y = (index >> 1u) * side;
        tb_rhi_cmd_viewport(pass->list, (float)x, (float)y, (float)side, (float)side, 0.0f, 1.0f);
        tb_rhi_cmd_scissor(pass->list, TB_LITERAL(tb_rhi_rect){(int32_t)x, (int32_t)y, side, side});
        tb_shadow_draw_view(recording->renderer, pass, &recording->skinned,
                            &recording->cascades[index].clip, &recording->seen[index],
                            TB_LITERAL(tb_rhi_pipeline){0});
    }
}

void tb_renderer_shadows_record(tb_renderer *renderer, tb_shadow_recording *recording)
{
    tb_render_graph_pass pass = {
        .name = "shadows", .execute = tb_shadow_execute, .context = recording};

    if (recording->side == 0)
    {
        return;
    }
    recording->map = tb_render_graph_create_texture(
        renderer->graph,
        TB_TEMPORARY(tb_rhi_texture_desc, .format = TB_RENDERER_DEPTH_FORMAT,
                     .width = recording->side * 2u, .height = recording->side * 2u),
        "sun shadows");
    if (recording->skinned.vertices.id != 0)
    {
        pass.accesses[0] = TB_LITERAL(tb_render_graph_access){.buffer = recording->skinned.vertices,
                                                              .state = TB_RHI_STATE_GEOMETRY};
        pass.access_count = 1;
    }
    pass.depth =
        TB_LITERAL(tb_render_graph_depth){.texture = recording->map, .load = TB_RHI_LOAD_CLEAR};
    tb_render_graph_add_pass(renderer->graph, &pass);
}

/* ---------------------------------------------------------------------------
 * The renderer's part.
 * ------------------------------------------------------------------------- */

tb_rhi_result tb_renderer_shadows_create(tb_renderer *renderer, tb_rhi_error *error)
{
    const tb_rhi_vertex_attribute attributes[2] = {
        {.semantic = "POSITION", .format = TB_RHI_FORMAT_R32G32B32_FLOAT},
        {.semantic = "TEXCOORD", .format = TB_RHI_FORMAT_R32G32_FLOAT, .offset = 24}};
    tb_rhi_graphics_pipeline_desc desc = TB_ZERO;
    tb_rhi_result result = TB_RHI_OK;

    if (!renderer->deferred)
    {
        return TB_RHI_OK;
    }
    desc.attributes = attributes;
    desc.attribute_count = 2;
    desc.buffers[0] = TB_LITERAL(tb_rhi_vertex_buffer_layout){.stride = sizeof(tb_mesh_vertex)};
    desc.buffer_count = 1;
    desc.depth_test = true;
    desc.depth_write = true;
    desc.depth_compare = TB_RHI_COMPARE_GREATER;
    desc.depth = TB_RENDERER_DEPTH_FORMAT;
    desc.name = "shadow";
    result = tb_renderer_pipeline_of(renderer, "/Engine/Private/Shadow.hlsl", NULL, NULL, &desc,
                                     &renderer->shadow_pipeline, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    desc.name = "shadow, cut out";
    result = tb_renderer_pipeline_of(renderer, "/Engine/Private/Shadow.hlsl", NULL, "MainPS", &desc,
                                     &renderer->shadow_cutout_pipeline, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    return tb_renderer_light_shadows_create(renderer, error);
}

void tb_renderer_shadows_destroy(tb_renderer *renderer)
{
    tb_rhi_pipeline_destroy(renderer->device, renderer->shadow_pipeline);
    tb_rhi_pipeline_destroy(renderer->device, renderer->shadow_cutout_pipeline);
    tb_renderer_light_shadows_destroy(renderer);
}
