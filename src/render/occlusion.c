/* Ambient occlusion: how much of the sky's light the scene around each pixel lets
 * in, traced through the depth buffer and filtered, in two passes before the
 * lighting pass, which reads it. AmbientOcclusion.hlsl says how. */
#include "screen_space.h"

#define TB_OCCLUSION_FORMAT TB_RHI_FORMAT_R8_UNORM

bool tb_renderer_occludes(const tb_renderer *renderer)
{
    /* Traced light that bounces is dark in corners by itself. */
    return renderer->deferred && renderer->quality.occlusion_slices > 0 &&
           (renderer->rays.effects & (1u << TB_RAY_BOUNCE)) == 0;
}

static void tb_occlusion_draw(const tb_render_graph_pass_context *pass, tb_rhi_pipeline pipeline,
                              bool filter)
{
    const tb_occlusion_recording *const recording = (const tb_occlusion_recording *)pass->context;
    const tb_renderer *const renderer = recording->renderer;
    tb_screen_constants constants = tb_screen_constants_of(renderer, &recording->projection,
                                                           renderer->quality.occlusion_radius);

    constants.slices = renderer->quality.occlusion_slices;
    constants.steps = renderer->quality.occlusion_steps;
    constants.depth = tb_rhi_texture_index(
        renderer->device, tb_render_graph_rhi_texture(pass->graph, recording->depth));
    constants.normal = tb_rhi_texture_index(
        renderer->device, tb_render_graph_rhi_texture(pass->graph, recording->normal));
    if (filter)
    {
        constants.input = tb_rhi_texture_index(
            renderer->device, tb_render_graph_rhi_texture(pass->graph, recording->traced));
    }
    tb_rhi_cmd_pipeline(pass->list, pipeline);
    tb_rhi_cmd_push_constants(pass->list, &constants, sizeof(constants));
    tb_rhi_cmd_draw(pass->list, 3, 1, 0, 0);
}

static void tb_occlusion_trace(const tb_render_graph_pass_context *pass)
{
    const tb_occlusion_recording *const recording = (const tb_occlusion_recording *)pass->context;

    tb_occlusion_draw(pass, recording->renderer->occlusion_pipeline, false);
}

static void tb_occlusion_filter(const tb_render_graph_pass_context *pass)
{
    const tb_occlusion_recording *const recording = (const tb_occlusion_recording *)pass->context;

    tb_occlusion_draw(pass, recording->renderer->occlusion_filter_pipeline, true);
}

static tb_render_graph_texture tb_occlusion_target(tb_renderer *renderer, const char *name)
{
    return tb_render_graph_create_texture(
        renderer->graph,
        TB_TEMPORARY(tb_rhi_texture_desc, .format = TB_OCCLUSION_FORMAT,
                     .width = renderer->render_width, .height = renderer->render_height),
        name);
}

void tb_renderer_occlusion_record(tb_renderer *renderer, tb_occlusion_recording *recording)
{
    tb_render_graph_pass pass = {
        .name = "ambient occlusion", .execute = tb_occlusion_trace, .context = recording};

    if (!tb_renderer_occludes(renderer))
    {
        return;
    }
    recording->renderer = renderer;
    recording->traced = tb_occlusion_target(renderer, "traced occlusion");
    recording->output = tb_occlusion_target(renderer, "ambient occlusion");
    pass.accesses[0] = TB_LITERAL(tb_render_graph_access){.texture = recording->depth,
                                                          .state = TB_RHI_STATE_SHADER_READ};
    pass.accesses[1] = TB_LITERAL(tb_render_graph_access){.texture = recording->normal,
                                                          .state = TB_RHI_STATE_SHADER_READ};
    pass.access_count = 2;
    pass.colors[0] =
        TB_LITERAL(tb_render_graph_color){.texture = recording->traced, .load = TB_RHI_LOAD_ANY};
    pass.color_count = 1;
    tb_render_graph_add_pass(renderer->graph, &pass);

    pass.name = "occlusion filter";
    pass.execute = tb_occlusion_filter;
    pass.accesses[2] = TB_LITERAL(tb_render_graph_access){.texture = recording->traced,
                                                          .state = TB_RHI_STATE_SHADER_READ};
    pass.access_count = 3;
    pass.colors[0].texture = recording->output;
    tb_render_graph_add_pass(renderer->graph, &pass);
}

tb_rhi_result tb_renderer_occlusion_create(tb_renderer *renderer, tb_rhi_error *error)
{
    tb_rhi_graphics_pipeline_desc desc = {.color_count = 1, .name = "ambient occlusion"};
    tb_rhi_result result = TB_RHI_OK;

    if (!renderer->deferred)
    {
        return TB_RHI_OK;
    }
    desc.colors[0] = TB_OCCLUSION_FORMAT;
    result = tb_renderer_pipeline(renderer, "/Engine/Private/AmbientOcclusion.hlsl", NULL, &desc,
                                  &renderer->occlusion_pipeline, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    desc.name = "occlusion filter";
    return tb_renderer_pipeline(renderer, "/Engine/Private/OcclusionFilter.hlsl", NULL, &desc,
                                &renderer->occlusion_filter_pipeline, error);
}

void tb_renderer_occlusion_destroy(tb_renderer *renderer)
{
    tb_rhi_pipeline_destroy(renderer->device, renderer->occlusion_pipeline);
    tb_rhi_pipeline_destroy(renderer->device, renderer->occlusion_filter_pipeline);
}
