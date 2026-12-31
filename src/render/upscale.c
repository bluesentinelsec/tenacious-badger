/* The viewport render mode's upscale: the viewport's target, into which the
 * 3D scene and the design's canvas were drawn at a pixel a unit, drawn into
 * the viewport's rectangle of the swap chain, nearest-neighbour at whole
 * pixels a unit and linear otherwise, with the bars cleared around it. */
#include "renderer_internal.h"

#include "badger/assert.h"

#include <math.h>
#include <string.h>

/* What the upscale shader reads, as its UpscaleConstants lays it out. */
typedef struct tb_upscale_constants
{
    uint32_t source;  /* the target's bindless index */
    uint32_t sampler; /* its sampler's */
    float origin[2];  /* the viewport's top left in the swap chain's pixels */
    float inverse[2]; /* one over the viewport's width and height */
    float extent[2];  /* the units shown, as a fraction of the target's pixels */
    float low[2];     /* the least texture coordinates read: half a texel in */
    float high[2];    /* the most: half a texel inside the units shown */
} tb_upscale_constants;

TB_STATIC_ASSERT(sizeof(tb_upscale_constants) <= TB_RHI_PUSH_CONSTANT_BYTES,
                 "the upscale's constants as push constants");

/* A whole number of pixels a unit, at least 1. */
static bool tb_upscale_is_whole(float value)
{
    return value >= 1.0f && floorf(value) == value;
}

bool tb_upscale_is_nearest(const tb_viewport_policy *policy, const tb_viewport *viewport)
{
    TB_ASSERT(policy != NULL && viewport != NULL);
    return policy->scale_mode == TB_VIEWPORT_SCALE_INTEGER &&
           tb_upscale_is_whole(viewport->scale.x) && tb_upscale_is_whole(viewport->scale.y);
}

/* The texture coordinates of an axis of the target: the units shown, of
 * `pixels` of the target, and the least and most read. */
static void tb_upscale_axis(float units, uint32_t pixels, float *extent, float *low, float *high)
{
    const float side = (float)pixels;
    const float shown = fminf(units, side);

    *extent = units / side;
    *low = 0.5f / side;
    *high = fmaxf(shown - 0.5f, 0.5f) / side;
}

static void tb_upscale_execute(const tb_render_graph_pass_context *pass)
{
    const tb_upscale_recording *const recording = (const tb_upscale_recording *)pass->context;
    tb_renderer *const renderer = recording->renderer;
    const tb_viewport *const viewport = &renderer->viewport;
    const bool nearest = tb_upscale_is_nearest(&renderer->viewport_policy, viewport);
    tb_upscale_constants constants = {0};

    constants.source = tb_rhi_texture_index(
        renderer->device, tb_render_graph_rhi_texture(pass->graph, recording->target));
    constants.sampler =
        tb_rhi_sampler_index(renderer->device, renderer->canvas_samplers[nearest ? 1 : 0]);
    constants.origin[0] = (float)viewport->x;
    constants.origin[1] = (float)viewport->y;
    constants.inverse[0] = 1.0f / (float)viewport->width;
    constants.inverse[1] = 1.0f / (float)viewport->height;
    tb_upscale_axis(viewport->size.x, viewport->target_width, &constants.extent[0],
                    &constants.low[0], &constants.high[0]);
    tb_upscale_axis(viewport->size.y, viewport->target_height, &constants.extent[1],
                    &constants.low[1], &constants.high[1]);
    tb_rhi_cmd_viewport(pass->list, (float)viewport->x, (float)viewport->y, (float)viewport->width,
                        (float)viewport->height, 0.0f, 1.0f);
    tb_rhi_cmd_scissor(pass->list,
                       TB_LITERAL(tb_rhi_rect){(int32_t)viewport->x, (int32_t)viewport->y,
                                               viewport->width, viewport->height});
    tb_rhi_cmd_pipeline(pass->list, recording->pipeline);
    tb_rhi_cmd_push_constants(pass->list, &constants, sizeof(constants));
    tb_rhi_cmd_draw(pass->list, 3, 1, 0, 0);
}

/* Add the pass that draws the target into the viewport's rectangle of `image`,
 * and `bars` around it. */
static void tb_upscale_add(tb_renderer *renderer, tb_upscale_recording *recording,
                           tb_render_graph_texture image, tb_vec4 bars, const char *name)
{
    tb_render_graph_pass pass = {.name = name, .execute = tb_upscale_execute, .context = recording};

    recording->renderer = renderer;
    pass.accesses[0] = TB_LITERAL(tb_render_graph_access){.texture = recording->target,
                                                          .state = TB_RHI_STATE_SHADER_READ};
    pass.access_count = 1;
    pass.colors[0] = TB_LITERAL(tb_render_graph_color){.texture = image, .load = TB_RHI_LOAD_CLEAR};
    memcpy(pass.colors[0].clear, &bars, sizeof(pass.colors[0].clear));
    pass.color_count = 1;
    tb_render_graph_add_pass(renderer->graph, &pass);
}

void tb_renderer_upscale_record(tb_renderer *renderer, tb_upscale_recording *recording,
                                tb_render_graph_texture target, tb_render_graph_texture image)
{
    *recording = TB_LITERAL(tb_upscale_recording){.pipeline = tb_renderer_output(renderer)->upscale,
                                                  .target = target};
    tb_upscale_add(renderer, recording, image, renderer->viewport_policy.bar_color,
                   "viewport upscale");
}

void tb_renderer_upscale_record_opacity(tb_renderer *renderer, tb_upscale_recording *recording,
                                        tb_render_graph_texture target,
                                        tb_render_graph_texture opacity)
{
    *recording = TB_LITERAL(tb_upscale_recording){.pipeline = renderer->upscale_opacity_pipeline,
                                                  .target = target};
    tb_upscale_add(renderer, recording, opacity, TB_LITERAL(tb_vec4){0},
                   "interface opacity upscale");
}

static void tb_copy_execute(const tb_render_graph_pass_context *pass)
{
    const tb_upscale_recording *const recording = (const tb_upscale_recording *)pass->context;
    const tb_renderer *const renderer = recording->renderer;
    const float width = (float)renderer->width;
    const float height = (float)renderer->height;
    const tb_upscale_constants constants = {
        .source = tb_rhi_texture_index(renderer->device,
                                       tb_render_graph_rhi_texture(pass->graph, recording->target)),
        .sampler = tb_rhi_sampler_index(renderer->device, renderer->canvas_samplers[1]),
        .inverse = {1.0f / width, 1.0f / height},
        .extent = {1.0f, 1.0f},
        .high = {1.0f, 1.0f}};

    tb_rhi_cmd_pipeline(pass->list, tb_renderer_output(renderer)->upscale);
    tb_rhi_cmd_push_constants(pass->list, &constants, sizeof(constants));
    tb_rhi_cmd_draw(pass->list, 3, 1, 0, 0);
}

void tb_renderer_copy_record(tb_renderer *renderer, tb_upscale_recording *recording,
                             tb_render_graph_texture source, tb_render_graph_texture image)
{
    tb_render_graph_pass pass = {
        .name = "copy the scene", .execute = tb_copy_execute, .context = recording};

    *recording = TB_LITERAL(tb_upscale_recording){.renderer = renderer, .target = source};
    pass.accesses[0] =
        TB_LITERAL(tb_render_graph_access){.texture = source, .state = TB_RHI_STATE_SHADER_READ};
    pass.access_count = 1;
    pass.colors[0] = TB_LITERAL(tb_render_graph_color){.texture = image, .load = TB_RHI_LOAD_ANY};
    pass.color_count = 1;
    tb_render_graph_add_pass(renderer->graph, &pass);
}

tb_rhi_result tb_renderer_upscale_pipeline(tb_renderer *renderer, tb_rhi_format format,
                                           tb_rhi_pipeline *pipeline, tb_rhi_error *error)
{
    tb_rhi_graphics_pipeline_desc desc = {.color_count = 1, .name = "viewport upscale"};

    desc.colors[0] = format;
    return tb_renderer_pipeline(renderer, "/Engine/Private/Upscale.hlsl", NULL, &desc, pipeline,
                                error);
}

tb_rhi_result tb_renderer_upscale_create(tb_renderer *renderer, tb_rhi_error *error)
{
    tb_rhi_graphics_pipeline_desc desc = {.color_count = 1, .name = "interface opacity upscale"};

    if (!renderer->deferred)
    {
        return TB_RHI_OK;
    }
    desc.colors[0] = TB_CANVAS_OPACITY_FORMAT;
    return tb_renderer_pipeline(renderer, "/Engine/Private/Upscale.hlsl", NULL, &desc,
                                &renderer->upscale_opacity_pipeline, error);
}

void tb_renderer_upscale_destroy(tb_renderer *renderer)
{
    tb_rhi_pipeline_destroy(renderer->device, renderer->upscale_opacity_pipeline);
}
