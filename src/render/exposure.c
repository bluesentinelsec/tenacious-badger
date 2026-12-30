/* The exposure: how many stops brighter or darker the scene is shown. It is a caller's
 * number, or found from the scene's light. Then one pass meters the scene over a small
 * grid, and another goes from the last frame's stops toward those that bring what was
 * metered to a middle gray, in a texture of one texel that the output transform reads.
 * ExposureMeter.hlsl and ExposureAdapt.hlsl say how. */
#include "renderer_internal.h"

#include "badger/assert.h"
#include "badger/fatal.h"
#include "badger/platform.h"

#include <math.h>

/* Halves hold stops to a hundredth, over any range the scene's own halves have. */
#define TB_EXPOSURE_FORMAT TB_RHI_FORMAT_R16_FLOAT
/* METER_SIDE in Exposure.hlsli. */
#define TB_EXPOSURE_METER_SIDE 16u

/* What both passes read, as their ExposureConstants lays it out. */
typedef struct tb_exposure_constants
{
    uint32_t input;
    uint32_t sampler;
    uint32_t last;
    uint32_t follows;
    float least;
    float most;
    float to_bright;
    float to_dark;
} tb_exposure_constants;

/* ---------------------------------------------------------------------------
 * What is asked.
 * ------------------------------------------------------------------------- */

void tb_renderer_set_exposure(tb_renderer *renderer, const tb_renderer_exposure *exposure)
{
    TB_ASSERT(renderer != NULL);
    renderer->exposure =
        exposure != NULL ? *exposure : TB_LITERAL(tb_renderer_exposure) TB_RENDERER_EXPOSURE_INIT;
    TB_ASSERT_MSG(isfinite(renderer->exposure.stops), "an exposure of a number of stops");
    TB_ASSERT_MSG(renderer->exposure.least <= renderer->exposure.most,
                  "an automatic exposure's least stops, not over its most");
    TB_ASSERT_MSG(renderer->exposure.to_bright >= 0.0f && renderer->exposure.to_dark >= 0.0f,
                  "an automatic exposure adapts forward");
}

void tb_renderer_exposure_of(const tb_renderer *renderer, tb_renderer_exposure *exposure)
{
    TB_ASSERT(renderer != NULL && exposure != NULL);
    *exposure = renderer->exposure;
}

float tb_renderer_exposure_scale(const tb_renderer *renderer)
{
    return exp2f(renderer->exposure.stops);
}

float tb_exposure_share(float speed, double seconds)
{
    if (speed <= 0.0f)
    {
        return 1.0f;
    }
    return (float)(1.0 - exp(-(double)speed * seconds));
}

/* ---------------------------------------------------------------------------
 * The passes.
 * ------------------------------------------------------------------------- */

static uint32_t tb_exposure_index(const tb_render_graph_pass_context *pass,
                                  tb_render_graph_texture texture)
{
    const tb_exposure_recording *const recording = (const tb_exposure_recording *)pass->context;

    return tb_rhi_texture_index(recording->renderer->device,
                                tb_render_graph_rhi_texture(pass->graph, texture));
}

static void tb_exposure_meter(const tb_render_graph_pass_context *pass)
{
    const tb_exposure_recording *const recording = (const tb_exposure_recording *)pass->context;
    const tb_renderer *const renderer = recording->renderer;
    const tb_exposure_constants constants = {
        .input = tb_exposure_index(pass, recording->scene),
        .sampler = tb_rhi_sampler_index(renderer->device, renderer->canvas_samplers[0])};

    tb_rhi_cmd_pipeline(pass->list, renderer->exposure_meter_pipeline);
    tb_rhi_cmd_push_constants(pass->list, &constants, sizeof(constants));
    tb_rhi_cmd_draw(pass->list, 3, 1, 0, 0);
}

static void tb_exposure_adapt(const tb_render_graph_pass_context *pass)
{
    const tb_exposure_recording *const recording = (const tb_exposure_recording *)pass->context;
    const tb_renderer *const renderer = recording->renderer;
    const tb_exposure_constants constants = {.input = tb_exposure_index(pass, recording->meter),
                                             .last = tb_exposure_index(pass, recording->last),
                                             .follows = recording->follows ? 1u : 0u,
                                             .least = renderer->exposure.least,
                                             .most = renderer->exposure.most,
                                             .to_bright = recording->to_bright,
                                             .to_dark = recording->to_dark};

    tb_rhi_cmd_pipeline(pass->list, renderer->exposure_adapt_pipeline);
    tb_rhi_cmd_push_constants(pass->list, &constants, sizeof(constants));
    tb_rhi_cmd_draw(pass->list, 3, 1, 0, 0);
}

/* The two textures of stops, one read while the other is written. */
static void tb_exposure_make_kept(tb_renderer *renderer)
{
    const tb_rhi_texture_desc desc = {.format = TB_EXPOSURE_FORMAT,
                                      .width = 1,
                                      .height = 1,
                                      .usage =
                                          TB_RHI_TEXTURE_SAMPLED | TB_RHI_TEXTURE_RENDER_TARGET,
                                      .name = "exposure"};

    for (int index = 0; index < 2; index++)
    {
        tb_rhi_error error = TB_RHI_ERROR_INIT;
        if (tb_rhi_texture_create(renderer->device, &desc, &renderer->exposure_kept[index],
                                  &error) != TB_RHI_OK)
        {
            tb_fatal("renderer: no memory for the exposure: %s", error.message);
        }
        renderer->exposure_state[index] = TB_RHI_STATE_COMMON;
    }
}

static tb_render_graph_texture tb_exposure_import(tb_renderer *renderer, uint32_t index,
                                                  const char *name)
{
    const tb_render_graph_texture imported = tb_render_graph_import_texture(
        renderer->graph, renderer->exposure_kept[index], renderer->exposure_state[index],
        TB_RHI_STATE_SHADER_READ, name);

    renderer->exposure_state[index] = TB_RHI_STATE_SHADER_READ;
    return imported;
}

void tb_renderer_exposure_record(tb_renderer *renderer, tb_exposure_recording *recording)
{
    tb_render_graph_pass meter = {
        .name = "exposure meter", .execute = tb_exposure_meter, .context = recording};
    tb_render_graph_pass adapt = {
        .name = "exposure", .execute = tb_exposure_adapt, .context = recording};
    const uint64_t now = tb_platform_clock_nanoseconds();
    const uint32_t written = renderer->exposure_written;

    if (!renderer->exposure.automatic)
    {
        renderer->exposure_follows = false;
        return;
    }
    if (renderer->exposure_kept[0].generation == 0)
    {
        tb_exposure_make_kept(renderer);
        renderer->exposure_follows = false;
    }
    const double seconds = tb_renderer_frame_seconds(renderer, renderer->exposure_metered, now);
    recording->renderer = renderer;
    recording->follows = renderer->exposure_follows;
    recording->to_bright = tb_exposure_share(renderer->exposure.to_bright, seconds);
    recording->to_dark = tb_exposure_share(renderer->exposure.to_dark, seconds);
    recording->meter = tb_render_graph_create_texture(
        renderer->graph,
        TB_TEMPORARY(tb_rhi_texture_desc, .format = TB_EXPOSURE_FORMAT,
                     .width = TB_EXPOSURE_METER_SIDE, .height = TB_EXPOSURE_METER_SIDE),
        "exposure meter");
    recording->last = tb_exposure_import(renderer, 1u - written, "last exposure");
    recording->output = tb_exposure_import(renderer, written, "exposure");

    meter.accesses[0] = TB_LITERAL(tb_render_graph_access){.texture = recording->scene,
                                                           .state = TB_RHI_STATE_SHADER_READ};
    meter.access_count = 1;
    meter.colors[0] =
        TB_LITERAL(tb_render_graph_color){.texture = recording->meter, .load = TB_RHI_LOAD_ANY};
    meter.color_count = 1;
    tb_render_graph_add_pass(renderer->graph, &meter);

    adapt.accesses[0] = TB_LITERAL(tb_render_graph_access){.texture = recording->meter,
                                                           .state = TB_RHI_STATE_SHADER_READ};
    adapt.accesses[1] = TB_LITERAL(tb_render_graph_access){.texture = recording->last,
                                                           .state = TB_RHI_STATE_SHADER_READ};
    adapt.access_count = 2;
    adapt.colors[0] =
        TB_LITERAL(tb_render_graph_color){.texture = recording->output, .load = TB_RHI_LOAD_ANY};
    adapt.color_count = 1;
    tb_render_graph_add_pass(renderer->graph, &adapt);

    renderer->exposure_metered = now;
    renderer->exposure_written = 1u - written;
    renderer->exposure_follows = true;
}

/* ---------------------------------------------------------------------------
 * The renderer's part.
 * ------------------------------------------------------------------------- */

void tb_renderer_exposure_forget(tb_renderer *renderer, bool textures_kept)
{
    renderer->exposure_follows = false;
    for (int index = 0; index < 2; index++)
    {
        renderer->exposure_state[index] = TB_RHI_STATE_COMMON;
        if (!textures_kept)
        {
            renderer->exposure_kept[index] = TB_LITERAL(tb_rhi_texture){0};
        }
    }
}

tb_rhi_result tb_renderer_exposure_create(tb_renderer *renderer, tb_rhi_error *error)
{
    tb_rhi_graphics_pipeline_desc desc = {.color_count = 1, .name = "exposure meter"};
    tb_rhi_result result = TB_RHI_OK;

    renderer->exposure = TB_LITERAL(tb_renderer_exposure) TB_RENDERER_EXPOSURE_INIT;
    if (!renderer->deferred)
    {
        return TB_RHI_OK;
    }
    desc.colors[0] = TB_EXPOSURE_FORMAT;
    result = tb_renderer_pipeline(renderer, "/Engine/Private/ExposureMeter.hlsl", NULL, &desc,
                                  &renderer->exposure_meter_pipeline, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    desc.name = "exposure";
    return tb_renderer_pipeline(renderer, "/Engine/Private/ExposureAdapt.hlsl", NULL, &desc,
                                &renderer->exposure_adapt_pipeline, error);
}

void tb_renderer_exposure_destroy(tb_renderer *renderer)
{
    for (int index = 0; index < 2; index++)
    {
        tb_rhi_texture_destroy(renderer->device, renderer->exposure_kept[index]);
    }
    tb_rhi_pipeline_destroy(renderer->device, renderer->exposure_meter_pipeline);
    tb_rhi_pipeline_destroy(renderer->device, renderer->exposure_adapt_pipeline);
}
