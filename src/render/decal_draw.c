/* Drawing decals: the ones a frame is given, written to its uploads and drawn over its
 * G-buffer before it is lit. Decal.hlsl draws them. */
#include "renderer_internal.h"

#include "badger/assert.h"
#include "badger/memory.h"

#include <math.h>

/* As Decal.hlsl reads one's, by rows. */
typedef struct tb_packed_decal
{
    tb_vec4 clip[4];   /* from the box to the view */
    tb_vec4 to_box[3]; /* from the world to the box */
    tb_vec4 color;
    float roughness;
    float metallic;
    float normal_scale;
    float mirrored;
    tb_vec4 uv;
    tb_vec4 emissive; /* and the alpha cutoff */
    float opacity;
    float whole; /* the cosine of the angle up to which it is whole, and past which gone */
    float gone;
    float mip_bias;
} tb_packed_decal;

/* As DecalIndices lays them out. */
typedef struct tb_decal_indices
{
    uint32_t at;
    uint32_t base_color;
    uint32_t normal;
    uint32_t metallic_roughness;
    uint32_t emissive;
    uint32_t sampler;
    uint32_t depth;
    uint32_t guide;
} tb_decal_indices;

/* The part of a decal's angle at its end over which it fades. */
#define TB_DECAL_ANGLE_FADE 0.35f
/* A decal is drawn whole at this many times the least size it is drawn at. */
#define TB_DECAL_SIZE_FADE 2.0f
#define TB_DECAL_CORNERS 36u
#define TB_DECAL_ALIGNMENT 16u

TB_STATIC_ASSERT(sizeof(tb_packed_decal) == 192, "ReadDecal of Decal.hlsl");

void tb_renderer_draw_decal(tb_renderer *renderer, const tb_decal *decal)
{
    tb_frame_decals *const held = renderer != NULL ? &renderer->decals : NULL;

    TB_ASSERT(renderer != NULL && decal != NULL && decal->material != NULL);
    TB_ASSERT_MSG(renderer->in_frame, "a decal drawn outside a frame");
    TB_ASSERT_MSG(decal->opacity >= 0.0f && decal->opacity <= 1.0f, "an opacity from 0 to 1");
    TB_ASSERT_MSG(decal->angle > 0.0f, "an angle within which a decal is seen");
    if (!renderer->deferred || decal->opacity <= 0.0f)
    {
        return;
    }
    if (held->count == held->capacity)
    {
        held->capacity = held->capacity == 0 ? 32 : held->capacity * 2;
        held->all =
            (tb_frame_decal *)tb_realloc_array(held->all, held->capacity, sizeof(*held->all));
    }
    held->all[held->count] = TB_LITERAL(tb_frame_decal){.decal = *decal, .offset = UINT64_MAX};
    held->count++;
}

/* How many pixels of the output's height a decal's box is, at most, whichever way it is
 * turned. */
static float tb_decal_pixels(const tb_renderer *renderer, const tb_mat4 *transform, float lens)
{
    const tb_vec4 *const columns = transform->columns;
    const tb_vec3 middle = {columns[3].x, columns[3].y, columns[3].z};
    float across = 0.0f;
    float away = 0.0f;

    for (int axis = 0; axis < 3; axis++)
    {
        across += columns[axis].x * columns[axis].x + columns[axis].y * columns[axis].y +
                  columns[axis].z * columns[axis].z;
    }
    across = sqrtf(across);
    if (renderer->camera.projection == TB_CAMERA_ORTHOGRAPHIC)
    {
        return across * lens * 0.5f * (float)renderer->scene_rect.height;
    }
    away = tb_vec3_length(tb_vec3_sub(middle, renderer->camera.position));
    if (away <= across)
    {
        return INFINITY; /* the camera is in it, or nearly */
    }
    return across / away * lens * 0.5f * (float)renderer->scene_rect.height;
}

/* What is left of a decal's opacity by how large it is seen. */
static float tb_decal_shown(const tb_renderer *renderer, const tb_mat4 *transform, float lens)
{
    const float least = renderer->quality.decal_pixels;

    if (least <= 0.0f)
    {
        return 1.0f;
    }
    const float pixels = tb_decal_pixels(renderer, transform, lens);
    return fminf(fmaxf((pixels / least - 1.0f) / (TB_DECAL_SIZE_FADE - 1.0f), 0.0f), 1.0f);
}

void tb_renderer_decals_upload(tb_renderer *renderer, tb_mat4 projection, tb_mat4 clip)
{
    tb_frame_decals *const held = &renderer->decals;

    held->drawn = 0;
    for (size_t index = 0; index < held->count; index++)
    {
        tb_frame_decal *const one = &held->all[index];
        const tb_decal *const decal = &one->decal;
        const float angle = fminf(decal->angle, TB_PI);
        const float shown = tb_decal_shown(renderer, &decal->transform, projection.columns[1].y);
        const tb_mat4 to_clip = tb_mat4_transpose(tb_mat4_mul(clip, decal->transform));
        tb_mat4 to_box = TB_ZERO;

        if (shown <= 0.0f || !tb_mat4_inverse(decal->transform, &to_box))
        {
            continue;
        }
        to_box = tb_mat4_transpose(to_box);
        one->look = tb_material_decal_look(decal->material);
        const tb_packed_decal packed = {
            .clip = {to_clip.columns[0], to_clip.columns[1], to_clip.columns[2],
                     to_clip.columns[3]},
            .to_box = {to_box.columns[0], to_box.columns[1], to_box.columns[2]},
            .color = one->look.color,
            .roughness = one->look.roughness,
            .metallic = one->look.metallic,
            .normal_scale = one->look.normal_scale,
            .mirrored = tb_transform_mirrors(&decal->transform) ? 1.0f : 0.0f,
            .uv = one->look.uv,
            .emissive = one->look.emissive_color,
            .opacity = decal->opacity * shown,
            .whole = cosf(angle * (1.0f - TB_DECAL_ANGLE_FADE)),
            /* Every way there is, a surface that faces right away with them. */
            .gone = angle < TB_PI ? cosf(angle) : -2.0f,
            .mip_bias = tb_renderer_mip_bias(renderer)};
        one->offset = tb_renderer_upload(renderer, &packed, sizeof(packed), TB_DECAL_ALIGNMENT);
        held->drawn += one->offset != UINT64_MAX ? 1u : 0u;
    }
}

/* ---------------------------------------------------------------------------
 * The passes.
 * ------------------------------------------------------------------------- */

static uint32_t tb_decal_index_of(const tb_render_graph_pass_context *pass,
                                  tb_render_graph_texture texture)
{
    const tb_decal_recording *const recording = (const tb_decal_recording *)pass->context;

    return tb_rhi_texture_index(recording->renderer->device,
                                tb_render_graph_rhi_texture(pass->graph, texture));
}

static void tb_decal_record_guide(const tb_render_graph_pass_context *pass)
{
    const tb_decal_recording *const recording = (const tb_decal_recording *)pass->context;
    const uint32_t indices[2] = {tb_decal_index_of(pass, recording->gbuffer[0]),
                                 tb_decal_index_of(pass, recording->gbuffer[1])};

    tb_rhi_cmd_pipeline(pass->list, recording->renderer->decal_guide_pipeline);
    tb_rhi_cmd_push_constants(pass->list, indices, sizeof(indices));
    tb_rhi_cmd_draw(pass->list, 3, 1, 0, 0);
}

static void tb_decal_record_all(const tb_render_graph_pass_context *pass)
{
    const tb_decal_recording *const recording = (const tb_decal_recording *)pass->context;
    tb_renderer *const renderer = recording->renderer;
    tb_decal_indices indices = {
        .sampler = tb_rhi_sampler_index(renderer->device, renderer->material_sampler),
        .depth = tb_decal_index_of(pass, recording->depth),
        .guide = tb_decal_index_of(pass, recording->guide)};

    tb_rhi_cmd_pipeline(pass->list, renderer->decal_pipeline);
    tb_rhi_cmd_constant_buffer(pass->list, 0, renderer->frames[renderer->slot].upload,
                               recording->lighting);
    for (size_t index = 0; index < renderer->decals.count; index++)
    {
        const tb_frame_decal *const one = &renderer->decals.all[index];

        if (one->offset == UINT64_MAX)
        {
            continue;
        }
        indices.at = (uint32_t)one->offset;
        indices.base_color = one->look.base_color;
        indices.normal = one->look.normal;
        indices.metallic_roughness = one->look.metallic_roughness;
        indices.emissive = one->look.emissive;
        tb_rhi_cmd_push_constants(pass->list, &indices, sizeof(indices));
        tb_rhi_cmd_draw(pass->list, TB_DECAL_CORNERS, 1, 0, 0);
    }
}

void tb_renderer_decals_record(tb_renderer *renderer, tb_decal_recording *recording)
{
    tb_render_graph_pass pass = {
        .name = "decal guide", .execute = tb_decal_record_guide, .context = recording};

    if (renderer->decals.drawn == 0 || recording->lighting == UINT64_MAX)
    {
        return;
    }
    recording->renderer = renderer;
    recording->guide = tb_render_graph_create_texture(
        renderer->graph,
        TB_TEMPORARY(tb_rhi_texture_desc, .format = TB_RENDERER_GUIDE_FORMAT,
                     .width = renderer->render_width, .height = renderer->render_height),
        "decal guide");
    for (uint32_t target = 0; target < 2; target++)
    {
        pass.accesses[target] = TB_LITERAL(tb_render_graph_access){
            .texture = recording->gbuffer[target], .state = TB_RHI_STATE_SHADER_READ};
    }
    pass.access_count = 2;
    pass.colors[0] =
        TB_LITERAL(tb_render_graph_color){.texture = recording->guide, .load = TB_RHI_LOAD_ANY};
    pass.color_count = 1;
    tb_render_graph_add_pass(renderer->graph, &pass);

    pass = TB_LITERAL(tb_render_graph_pass){
        .name = "decals", .execute = tb_decal_record_all, .context = recording};
    pass.accesses[0] = TB_LITERAL(tb_render_graph_access){.texture = recording->depth,
                                                          .state = TB_RHI_STATE_SHADER_READ};
    pass.accesses[1] = TB_LITERAL(tb_render_graph_access){.texture = recording->guide,
                                                          .state = TB_RHI_STATE_SHADER_READ};
    pass.access_count = 2;
    for (uint32_t target = 0; target < TB_RENDERER_GBUFFER_MOTION; target++)
    {
        pass.colors[target] = TB_LITERAL(tb_render_graph_color){
            .texture = recording->gbuffer[target], .load = TB_RHI_LOAD_KEEP};
    }
    pass.color_count = TB_RENDERER_GBUFFER_MOTION;
    tb_render_graph_add_pass(renderer->graph, &pass);
}

/* ---------------------------------------------------------------------------
 * The renderer's part.
 * ------------------------------------------------------------------------- */

tb_rhi_result tb_renderer_decals_create(tb_renderer *renderer, tb_rhi_error *error)
{
    const tb_rhi_blend over = {.enabled = true,
                               .color_source = TB_RHI_BLEND_SOURCE_ALPHA,
                               .color_dest = TB_RHI_BLEND_ONE_MINUS_SOURCE_ALPHA,
                               .alpha_source = TB_RHI_BLEND_ONE,
                               .alpha_dest = TB_RHI_BLEND_ONE_MINUS_SOURCE_ALPHA};
    tb_rhi_graphics_pipeline_desc guide = {
        .colors = {TB_RENDERER_GUIDE_FORMAT}, .color_count = 1, .name = "decal guide"};
    tb_rhi_graphics_pipeline_desc desc = {
        .cull = TB_RHI_CULL_FRONT,
        .blend = {over, over, over, over},
        .colors = {TB_RENDERER_BASE_COLOR_FORMAT, TB_RENDERER_NORMAL_FORMAT,
                   TB_RENDERER_SURFACE_FORMAT, TB_RENDERER_EMISSIVE_FORMAT},
        .color_count = TB_RENDERER_GBUFFER_MOTION,
        .name = "decal"};
    tb_rhi_result result = TB_RHI_OK;

    if (!renderer->deferred)
    {
        return TB_RHI_OK;
    }
    /* Whether a surface takes decals stays as it is, and so do how much of the sky it sees
     * and whether it is lit. */
    desc.blend[0].write_mask_off = 8u;
    desc.blend[2].write_mask_off = 4u | 8u;
    /* The light it gives is added to what is left of the surface's own. */
    desc.blend[3].color_source = TB_RHI_BLEND_ONE;
    result = tb_renderer_pipeline(renderer, "/Engine/Private/DecalGuide.hlsl", NULL, &guide,
                                  &renderer->decal_guide_pipeline, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    return tb_renderer_pipeline(renderer, "/Engine/Private/Decal.hlsl", NULL, &desc,
                                &renderer->decal_pipeline, error);
}

void tb_renderer_decals_destroy(tb_renderer *renderer)
{
    tb_free(renderer->decals.all);
    renderer->decals = TB_LITERAL(tb_frame_decals){0};
    tb_rhi_pipeline_destroy(renderer->device, renderer->decal_pipeline);
    tb_rhi_pipeline_destroy(renderer->device, renderer->decal_guide_pipeline);
}
