/* The player's brightness (tb_renderer_quality::brightness) and the correction of colors
 * for their vision (color_vision.c): where either is not as the game was made, a frame is
 * drawn into a texture, and one pass writes it changed into what is shown. A frame in high dynamic
 * range has such a pass already (hdr_output.c), which does it. */
#include "renderer_internal.h"

#include "badger/assert.h"
#include "badger/log.h"

/* What the shader reads, as its BrightnessConstants lays it out. */
typedef struct tb_brightness_constants
{
    uint32_t source;
    float power;
    uint32_t unused[2];
    tb_color_correction correction;
} tb_brightness_constants;

float tb_renderer_brightness_power(const tb_renderer *renderer)
{
    const float brightness = renderer->quality.brightness;

    return brightness > 0.0f ? 1.0f / brightness : 1.0f;
}

bool tb_renderer_brightens(tb_renderer *renderer)
{
    const float power = tb_renderer_brightness_power(renderer);
    tb_rhi_graphics_pipeline_desc desc = {.color_count = 1, .name = "brightness"};
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    const bool as_made = power >= 1.0f && power <= 1.0f && !tb_renderer_corrects_colors(renderer) &&
                         !renderer->quality.reduce_flashing;

    if (!renderer->deferred || renderer->hdr.on || as_made)
    {
        return false;
    }
    if (renderer->brightness_pipeline.generation != 0)
    {
        return true;
    }
    if (renderer->brightness_refused)
    {
        return false;
    }
    desc.colors[0] = TB_RENDERER_COLOR_FORMAT;
    if (tb_renderer_pipeline(renderer, "/Engine/Private/Brightness.hlsl", NULL, &desc,
                             &renderer->brightness_pipeline, &error) == TB_RHI_OK)
    {
        return true;
    }
    /* coverage-off: the shader is the engine's own */
    renderer->brightness_refused = true;
    if (renderer->log != NULL)
    {
        (void)tb_log_warning(renderer->log, "neither brightness nor colors can be changed: %s",
                             error.message);
    }
    return false;
    /* coverage-on */
}

void tb_renderer_brightness_stop(tb_renderer *renderer)
{
    tb_rhi_pipeline_destroy(renderer->device, renderer->brightness_pipeline);
    renderer->brightness_pipeline = TB_LITERAL(tb_rhi_pipeline){0};
    renderer->brightness_refused = false;
}

static void tb_brightness_execute(const tb_render_graph_pass_context *pass)
{
    const tb_finish_recording *const recording = (const tb_finish_recording *)pass->context;
    tb_renderer *const renderer = recording->renderer;
    tb_brightness_constants constants = {
        .source = tb_rhi_texture_index(renderer->device,
                                       tb_render_graph_rhi_texture(pass->graph, recording->source)),
        .power = 1.0f};

    if (!recording->changed)
    {
        constants.power = tb_renderer_brightness_power(renderer);
        tb_color_vision_correction(renderer->quality.color_vision,
                                   renderer->quality.color_vision_strength, &constants.correction);
    }
    tb_rhi_cmd_pipeline(pass->list, renderer->brightness_pipeline);
    tb_rhi_cmd_push_constants(pass->list, &constants, sizeof(constants));
    tb_rhi_cmd_draw(pass->list, 3, 1, 0, 0);
}

void tb_renderer_brightness_record(tb_finish_recording *recording, tb_render_graph_texture output)
{
    tb_render_graph_pass pass = {
        .name = "brightness", .execute = tb_brightness_execute, .context = recording};

    pass.accesses[0] = TB_LITERAL(tb_render_graph_access){.texture = recording->source,
                                                          .state = TB_RHI_STATE_SHADER_READ};
    pass.access_count = 1;
    pass.colors[0] = TB_LITERAL(tb_render_graph_color){.texture = output, .load = TB_RHI_LOAD_ANY};
    pass.color_count = 1;
    tb_render_graph_add_pass(recording->renderer->graph, &pass);
}

void tb_renderer_finish_record(tb_renderer *renderer, tb_finish_recording *recording,
                               tb_render_graph_texture source, bool changed,
                               tb_render_graph_texture output)
{
    *recording =
        TB_LITERAL(tb_finish_recording){.renderer = renderer, .source = source, .changed = changed};
    if (renderer->hdr.on)
    {
        tb_renderer_hdr_record(recording, output);
        return;
    }
    tb_renderer_brightness_record(recording, output);
}
