/* Reflections of what is on the screen: after the lighting pass, a pass follows rays
 * through the depth buffer to the lit scene, and another puts what they found in the
 * place of the sky that each surface was lit to reflect. ScreenReflections.hlsl says
 * how. */
#include "screen_space.h"

#define TB_REFLECTION_FORMAT TB_RHI_FORMAT_R16G16B16A16_FLOAT
/* Meters a ray is followed: past any view's end, as the screen's edge ends most. */
#define TB_REFLECTION_REACH 1000.0f

/* What the second pass reads, as its ApplyIndices lays it out. */
typedef struct tb_reflection_indices
{
    uint32_t base_color;
    uint32_t normal;
    uint32_t surface;
    uint32_t depth;
    uint32_t occlusion;
    uint32_t reflections;
    uint32_t unused[2];
} tb_reflection_indices;

/* Whether reflections are found on the screen, rather than traced or not at all. */
static bool tb_reflections_are_of_the_screen(const tb_renderer *renderer)
{
    return renderer->deferred && renderer->quality.reflections &&
           (renderer->rays.effects & (1u << TB_RAY_REFLECTIONS)) == 0;
}

bool tb_renderer_reflects_screen(const tb_renderer *renderer)
{
    return tb_reflections_are_of_the_screen(renderer) && renderer->quality.reflection_steps > 0;
}

bool tb_renderer_seen_through_reflects(const tb_renderer *renderer)
{
    return tb_reflections_are_of_the_screen(renderer) && renderer->quality.seen_through_steps > 0 &&
           renderer->glossy_count > 0;
}

static uint32_t tb_reflection_index(const tb_render_graph_pass_context *pass,
                                    tb_render_graph_texture texture)
{
    const tb_reflection_recording *const recording = (const tb_reflection_recording *)pass->context;

    return tb_rhi_texture_index(recording->renderer->device,
                                tb_render_graph_rhi_texture(pass->graph, texture));
}

static void tb_reflection_trace(const tb_render_graph_pass_context *pass)
{
    const tb_reflection_recording *const recording = (const tb_reflection_recording *)pass->context;
    const tb_renderer *const renderer = recording->renderer;
    tb_screen_constants constants =
        tb_screen_constants_of(renderer, &recording->projection, TB_REFLECTION_REACH);

    constants.depth = tb_reflection_index(pass, recording->depth);
    constants.normal = tb_reflection_index(pass, recording->normal);
    constants.surface = tb_reflection_index(pass, recording->surface);
    constants.input = tb_reflection_index(pass, recording->scene);
    constants.steps = renderer->quality.reflection_steps;
    tb_rhi_cmd_pipeline(pass->list, renderer->reflection_pipeline);
    tb_rhi_cmd_push_constants(pass->list, &constants, sizeof(constants));
    tb_rhi_cmd_draw(pass->list, 3, 1, 0, 0);
}

static void tb_reflection_apply(const tb_render_graph_pass_context *pass)
{
    const tb_reflection_recording *const recording = (const tb_reflection_recording *)pass->context;
    const tb_renderer *const renderer = recording->renderer;
    tb_reflection_indices indices = {.base_color = tb_reflection_index(pass, recording->base_color),
                                     .normal = tb_reflection_index(pass, recording->normal),
                                     .surface = tb_reflection_index(pass, recording->surface),
                                     .depth = tb_reflection_index(pass, recording->depth),
                                     .reflections = tb_reflection_index(pass, recording->found)};

    if (recording->occlusion.id != 0)
    {
        indices.occlusion = tb_reflection_index(pass, recording->occlusion);
    }
    tb_rhi_cmd_pipeline(pass->list, renderer->reflection_apply_pipeline);
    tb_rhi_cmd_push_constants(pass->list, &indices, sizeof(indices));
    tb_rhi_cmd_constant_buffer(pass->list, 0, renderer->frames[renderer->slot].upload,
                               recording->lighting);
    tb_rhi_cmd_draw(pass->list, 3, 1, 0, 0);
}

static void tb_reflection_read(tb_render_graph_pass *pass, tb_render_graph_texture texture)
{
    pass->accesses[pass->access_count] =
        TB_LITERAL(tb_render_graph_access){.texture = texture, .state = TB_RHI_STATE_SHADER_READ};
    pass->access_count++;
}

void tb_renderer_reflection_record(tb_renderer *renderer, tb_reflection_recording *recording)
{
    tb_render_graph_pass trace = {
        .name = "screen reflections", .execute = tb_reflection_trace, .context = recording};
    tb_render_graph_pass apply = {
        .name = "apply reflections", .execute = tb_reflection_apply, .context = recording};

    if (!tb_renderer_reflects_screen(renderer) || recording->lighting == UINT64_MAX)
    {
        return;
    }
    recording->renderer = renderer;
    recording->found = tb_render_graph_create_texture(
        renderer->graph,
        TB_TEMPORARY(tb_rhi_texture_desc, .format = TB_REFLECTION_FORMAT,
                     .width = renderer->render_width, .height = renderer->render_height),
        "screen reflections");
    tb_reflection_read(&trace, recording->depth);
    tb_reflection_read(&trace, recording->normal);
    tb_reflection_read(&trace, recording->surface);
    tb_reflection_read(&trace, recording->scene);
    trace.colors[0] =
        TB_LITERAL(tb_render_graph_color){.texture = recording->found, .load = TB_RHI_LOAD_ANY};
    trace.color_count = 1;
    tb_render_graph_add_pass(renderer->graph, &trace);

    tb_reflection_read(&apply, recording->base_color);
    tb_reflection_read(&apply, recording->normal);
    tb_reflection_read(&apply, recording->surface);
    tb_reflection_read(&apply, recording->depth);
    tb_reflection_read(&apply, recording->found);
    if (recording->occlusion.id != 0)
    {
        tb_reflection_read(&apply, recording->occlusion);
    }
    apply.colors[0] =
        TB_LITERAL(tb_render_graph_color){.texture = recording->scene, .load = TB_RHI_LOAD_KEEP};
    apply.color_count = 1;
    tb_render_graph_add_pass(renderer->graph, &apply);
}

tb_rhi_result tb_renderer_reflection_create(tb_renderer *renderer, tb_rhi_error *error)
{
    tb_rhi_graphics_pipeline_desc desc = {.color_count = 1, .name = "screen reflections"};
    tb_rhi_result result = TB_RHI_OK;

    if (!renderer->deferred)
    {
        return TB_RHI_OK;
    }
    desc.colors[0] = TB_REFLECTION_FORMAT;
    result = tb_renderer_pipeline(renderer, "/Engine/Private/ScreenReflections.hlsl", NULL, &desc,
                                  &renderer->reflection_pipeline, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    desc.name = "apply reflections";
    desc.colors[0] = TB_RENDERER_SCENE_FORMAT;
    desc.blend[0] = TB_LITERAL(tb_rhi_blend){.enabled = true,
                                             .color_source = TB_RHI_BLEND_ONE,
                                             .color_dest = TB_RHI_BLEND_ONE,
                                             .color_op = TB_RHI_BLEND_ADD,
                                             .alpha_source = TB_RHI_BLEND_ZERO,
                                             .alpha_dest = TB_RHI_BLEND_ONE,
                                             .alpha_op = TB_RHI_BLEND_ADD};
    return tb_renderer_pipeline(renderer, "/Engine/Private/ScreenReflectionsApply.hlsl", NULL,
                                &desc, &renderer->reflection_apply_pipeline, error);
}

void tb_renderer_reflection_destroy(tb_renderer *renderer)
{
    tb_rhi_pipeline_destroy(renderer->device, renderer->reflection_pipeline);
    tb_rhi_pipeline_destroy(renderer->device, renderer->reflection_apply_pipeline);
}
