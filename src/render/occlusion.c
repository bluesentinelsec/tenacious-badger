/* Ambient occlusion: how much of the sky's light the scene around each pixel lets
 * in, traced through the depth buffer and filtered, in two passes before the
 * lighting pass, which reads it. AmbientOcclusion.hlsl says how. */
#include "renderer_internal.h"

#include "badger/assert.h"

/* The frames after which the noise has turned every way it does. */
#define TB_OCCLUSION_TURNS 12u
#define TB_OCCLUSION_FORMAT TB_RHI_FORMAT_R8_UNORM

/* What the shader reads, as its OcclusionConstants lays it out. */
typedef struct tb_occlusion_constants
{
    uint32_t depth;
    uint32_t normal;
    uint32_t traced; /* what the filter reads; 0 for the pass that traces */
    uint32_t turn;
    tb_vec4 unproject;
    tb_vec4 right;
    tb_vec4 up;
    tb_vec4 back;
    tb_vec4 distance;
    uint32_t slices;
    uint32_t steps;
    uint32_t unused[2];
} tb_occlusion_constants;

TB_STATIC_ASSERT(sizeof(tb_occlusion_constants) <= TB_RHI_PUSH_CONSTANT_BYTES,
                 "the occlusion's constants as push constants");

bool tb_renderer_occludes(const tb_renderer *renderer)
{
    /* Traced light that bounces is dark in corners by itself. */
    return renderer->deferred && renderer->quality.occlusion_slices > 0 &&
           (renderer->rays.effects & (1u << TB_RAY_BOUNCE)) == 0;
}

static tb_vec4 tb_occlusion_axis(const tb_renderer *renderer, tb_vec3 axis, float beside)
{
    const tb_vec3 turned = tb_quat_rotate(renderer->camera.orientation, axis);

    return (tb_vec4){turned.x, turned.y, turned.z, beside};
}

/* The frame's constants, but for what each pass reads. The projection's depth is
 * reversed; its last row says whether it is a perspective, whose clip w is the
 * distance, or not, whose clip w is 1. */
static tb_occlusion_constants tb_occlusion_frame(const tb_renderer *renderer,
                                                 const tb_mat4 *projection)
{
    const tb_vec4 *const columns = projection->columns;
    const bool perspective = renderer->camera.projection == TB_CAMERA_PERSPECTIVE;
    const float width = (float)renderer->render_width;
    const float height = (float)renderer->render_height;
    tb_occlusion_constants constants = {
        .turn = renderer->quality.temporal_aa ? renderer->jitter_frame % TB_OCCLUSION_TURNS : 0u,
        .slices = renderer->quality.occlusion_slices,
        .steps = renderer->quality.occlusion_steps};

    constants.right = tb_occlusion_axis(renderer, (tb_vec3){1, 0, 0}, 1.0f / width);
    constants.up = tb_occlusion_axis(renderer, (tb_vec3){0, 1, 0}, 1.0f / height);
    constants.back = tb_occlusion_axis(renderer, (tb_vec3){0, 0, 1}, columns[1].y * 0.5f * height);
    constants.unproject = (tb_vec4){1.0f / columns[0].x, 1.0f / columns[1].y,
                                    perspective ? columns[2].x : -columns[3].x,
                                    perspective ? columns[2].y : -columns[3].y};
    constants.distance = perspective
                             ? (tb_vec4){columns[3].z, columns[2].z, 1.0f, 0.0f}
                             : (tb_vec4){-1.0f / columns[2].z, columns[3].z / columns[2].z, 0, 0};
    constants.distance.w = renderer->quality.occlusion_radius;
    return constants;
}

static void tb_occlusion_draw(const tb_render_graph_pass_context *pass, tb_rhi_pipeline pipeline,
                              bool filter)
{
    const tb_occlusion_recording *const recording = pass->context;
    const tb_renderer *const renderer = recording->renderer;
    tb_occlusion_constants constants = tb_occlusion_frame(renderer, &recording->projection);

    constants.depth = tb_rhi_texture_index(
        renderer->device, tb_render_graph_rhi_texture(pass->graph, recording->depth));
    constants.normal = tb_rhi_texture_index(
        renderer->device, tb_render_graph_rhi_texture(pass->graph, recording->normal));
    if (filter)
    {
        constants.traced = tb_rhi_texture_index(
            renderer->device, tb_render_graph_rhi_texture(pass->graph, recording->traced));
    }
    tb_rhi_cmd_pipeline(pass->list, pipeline);
    tb_rhi_cmd_push_constants(pass->list, &constants, sizeof(constants));
    tb_rhi_cmd_draw(pass->list, 3, 1, 0, 0);
}

static void tb_occlusion_trace(const tb_render_graph_pass_context *pass)
{
    const tb_occlusion_recording *const recording = pass->context;

    tb_occlusion_draw(pass, recording->renderer->occlusion_pipeline, false);
}

static void tb_occlusion_filter(const tb_render_graph_pass_context *pass)
{
    const tb_occlusion_recording *const recording = pass->context;

    tb_occlusion_draw(pass, recording->renderer->occlusion_filter_pipeline, true);
}

static tb_render_graph_texture tb_occlusion_target(tb_renderer *renderer, const char *name)
{
    return tb_render_graph_create_texture(renderer->graph,
                                          &(tb_rhi_texture_desc){.format = TB_OCCLUSION_FORMAT,
                                                                 .width = renderer->render_width,
                                                                 .height = renderer->render_height},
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
    pass.accesses[0] =
        (tb_render_graph_access){.texture = recording->depth, .state = TB_RHI_STATE_SHADER_READ};
    pass.accesses[1] =
        (tb_render_graph_access){.texture = recording->normal, .state = TB_RHI_STATE_SHADER_READ};
    pass.access_count = 2;
    pass.colors[0] = (tb_render_graph_color){.texture = recording->traced, .load = TB_RHI_LOAD_ANY};
    pass.color_count = 1;
    tb_render_graph_add_pass(renderer->graph, &pass);

    pass.name = "occlusion filter";
    pass.execute = tb_occlusion_filter;
    pass.accesses[2] =
        (tb_render_graph_access){.texture = recording->traced, .state = TB_RHI_STATE_SHADER_READ};
    pass.access_count = 3;
    pass.colors[0].texture = recording->output;
    tb_render_graph_add_pass(renderer->graph, &pass);
}

tb_rhi_result tb_renderer_occlusion_create(tb_renderer *renderer, tb_rhi_error *error)
{
    tb_rhi_graphics_pipeline_desc desc = {.name = "ambient occlusion", .color_count = 1};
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
