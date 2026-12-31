/* Showing a frame in high dynamic range, on a display that is in such a mode.
 *
 * Everything is drawn as for standard range, but into a texture of half floats
 * where the scene may go past the interface's white, by a tone curve that ends at
 * the display's peak in white's place. One pass then writes that as HDR10 into
 * the swap chain, whose format and color space change with the display's mode. */
#include "renderer_internal.h"
#include "srgb.h"

#include "badger/assert.h"
#include "badger/engine_settings.h"
#include "badger/fmt.h"
#include "badger/log.h"

#include <math.h>

/* The white of the interface where neither the caller nor the system says: a
 * diffuse white's of ITU-R BT.2408. */
#define TB_HDR_WHITE 203.0f
/* A peak where the display does not say one. */
#define TB_HDR_PEAK 1000.0f
/* The brightest PQ holds, in nits. */
#define TB_HDR_MOST 10000.0f

/* What the output shader reads, as its HdrConstants lays it out. */
typedef struct tb_hdr_constants
{
    uint32_t source;
    float white;
    float peak;
    float power;
    tb_color_correction correction;
} tb_hdr_constants;

void tb_renderer_set_hdr_output(tb_renderer *renderer, const tb_renderer_hdr_output *output)
{
    TB_ASSERT(renderer != NULL && output != NULL);
    TB_ASSERT_MSG(output->white >= 0.0f && output->peak >= 0.0f, "nits are 0 or more");
    if (output->enabled != renderer->hdr.asked.enabled)
    {
        renderer->hdr.refused = false; /* asked anew */
    }
    renderer->hdr.asked = *output;
}

void tb_renderer_hdr_output_from_settings(const struct tb_engine_settings *engine,
                                          tb_renderer_hdr_output *output)
{
    TB_ASSERT(engine != NULL && output != NULL);
    *output = TB_LITERAL(tb_renderer_hdr_output){
        .enabled = tb_setting_boolean(engine->display.hdr),
        .white = (float)tb_setting_number(engine->display.hdr_white),
        .peak = (float)tb_setting_number(engine->display.hdr_peak)};
}

void tb_renderer_hdr_output_status_of(const tb_renderer *renderer,
                                      tb_renderer_hdr_output_status *status)
{
    TB_ASSERT(renderer != NULL && status != NULL);
    *status = TB_LITERAL(tb_renderer_hdr_output_status){.running = renderer->hdr.on,
                                                        .why_not = renderer->hdr.why_not};
    if (renderer->hdr.on)
    {
        status->white = renderer->hdr.white;
        status->peak = renderer->hdr.peak;
    }
}

bool tb_renderer_hdr_output_available(const tb_renderer *renderer)
{
    tb_rhi_display display = {0};

    TB_ASSERT(renderer != NULL);
    return renderer->deferred && tb_rhi_display_of(renderer->device, renderer->window, &display) &&
           display.hdr;
}

/* ---------------------------------------------------------------------------
 * Turning it on and off.
 * ------------------------------------------------------------------------- */

static tb_rhi_result tb_hdr_make_pipelines(tb_renderer *renderer, tb_rhi_error *error)
{
    tb_rhi_graphics_pipeline_desc desc = {.color_count = 1, .name = "hdr output"};
    tb_rhi_result result = TB_RHI_OK;

    if (renderer->hdr.encode_pipeline.generation != 0)
    {
        return TB_RHI_OK;
    }
    result = tb_renderer_output_pipelines(renderer, TB_RENDERER_HDR_FORMAT,
                                          &renderer->hdr.pipelines, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    desc.colors[0] = TB_RENDERER_HDR10_FORMAT;
    return tb_renderer_pipeline(renderer, "/Engine/Private/HdrOutput.hlsl", NULL, &desc,
                                &renderer->hdr.encode_pipeline, error);
}

void tb_renderer_hdr_stop(tb_renderer *renderer)
{
    tb_renderer_hdr *const hdr = &renderer->hdr;

    tb_renderer_output_pipelines_destroy(renderer, &hdr->pipelines);
    tb_rhi_pipeline_destroy(renderer->device, hdr->encode_pipeline);
    hdr->encode_pipeline = TB_LITERAL(tb_rhi_pipeline){0};
    hdr->on = false;
}

/* coverage-off: only a driver that refuses the mode its display is in, or a build
 * without the engine's shaders */
void tb_renderer_hdr_refuse(tb_renderer *renderer, const char *why)
{
    tb_renderer_hdr *const hdr = &renderer->hdr;

    hdr->on = false;
    hdr->refused = true;
    (void)tb_fmt_buffer(hdr->refusal, sizeof(hdr->refusal), "%s", why);
    hdr->why_not = hdr->refusal;
    if (renderer->log != NULL)
    {
        (void)tb_log_warning(renderer->log, "no high dynamic range is shown: %s", why);
    }
}
/* coverage-on */

/* Why the next frame is not shown in high dynamic range, though asked for; NULL
 * where it is. */
static const char *tb_hdr_prevented(const tb_renderer *renderer, const tb_rhi_display *display,
                                    bool shows)
{
    if (renderer->hdr.refused)
    {
        return renderer->hdr.refusal;
    }
    if (!shows || !renderer->deferred)
    {
        return "this graphics backend does not show it here";
    }
    if (!display->hdr)
    {
        return "the display shows none now; where it has an HDR mode, the system's display "
               "settings turn it on";
    }
    return NULL;
}

/* How bright white and the brightest are, as asked for or as the display says. */
static void tb_hdr_levels(tb_renderer_hdr *hdr, const tb_rhi_display *display)
{
    const float white = display->sdr_white > 0.0f ? display->sdr_white : TB_HDR_WHITE;
    const float peak = display->peak > 0.0f ? display->peak : TB_HDR_PEAK;

    hdr->white = fminf(hdr->asked.white > 0.0f ? hdr->asked.white : white, TB_HDR_MOST);
    hdr->peak = fminf(hdr->asked.peak > 0.0f ? hdr->asked.peak : peak, TB_HDR_MOST);
    hdr->peak = fmaxf(hdr->peak, hdr->white);
}

bool tb_renderer_hdr_prepare(tb_renderer *renderer)
{
    tb_renderer_hdr *const hdr = &renderer->hdr;
    tb_rhi_display display = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    bool wanted = false;

    hdr->why_not = NULL;
    if (hdr->asked.enabled)
    {
        const bool shows = tb_rhi_display_of(renderer->device, renderer->window, &display);
        hdr->why_not = tb_hdr_prevented(renderer, &display, shows);
        wanted = hdr->why_not == NULL;
        tb_hdr_levels(hdr, &display);
    }
    if (wanted == hdr->on)
    {
        return true;
    }
    if (tb_rhi_wait_idle(renderer->device) != TB_RHI_OK)
    {
        return false; /* the frame finds that the device is lost */
    }
    if (wanted && tb_hdr_make_pipelines(renderer, &error) != TB_RHI_OK)
    {
        /* coverage-off: the shaders are the engine's own */
        tb_renderer_hdr_stop(renderer);
        tb_renderer_hdr_refuse(renderer, error.message);
        return true;
        /* coverage-on */
    }
    /* The swap chain's format changes, so it is made again. */
    tb_renderer_generation_unsteady(renderer);
    tb_rhi_swap_chain_destroy(renderer->chain);
    renderer->chain = NULL;
    hdr->on = wanted;
    return true;
}

/* ---------------------------------------------------------------------------
 * A frame.
 * ------------------------------------------------------------------------- */

static void tb_hdr_execute(const tb_render_graph_pass_context *pass)
{
    const tb_finish_recording *const recording = (const tb_finish_recording *)pass->context;
    tb_renderer *const renderer = recording->renderer;
    tb_hdr_constants constants = {
        .source = tb_rhi_texture_index(renderer->device,
                                       tb_render_graph_rhi_texture(pass->graph, recording->source)),
        .white = renderer->hdr.white,
        .peak = renderer->hdr.peak,
        .power = tb_renderer_brightness_power(renderer)};

    tb_color_vision_correction(renderer->quality.color_vision,
                               renderer->quality.color_vision_strength, &constants.correction);
    tb_rhi_cmd_pipeline(pass->list, renderer->hdr.encode_pipeline);
    tb_rhi_cmd_push_constants(pass->list, &constants, sizeof(constants));
    tb_rhi_cmd_draw(pass->list, 3, 1, 0, 0);
}

void tb_renderer_hdr_record(tb_renderer *renderer, tb_finish_recording *recording,
                            tb_render_graph_texture source, tb_render_graph_texture output)
{
    tb_render_graph_pass pass = {
        .name = "hdr output", .execute = tb_hdr_execute, .context = recording};

    *recording = TB_LITERAL(tb_finish_recording){.renderer = renderer, .source = source};
    pass.accesses[0] =
        TB_LITERAL(tb_render_graph_access){.texture = source, .state = TB_RHI_STATE_SHADER_READ};
    pass.access_count = 1;
    pass.colors[0] = TB_LITERAL(tb_render_graph_color){.texture = output, .load = TB_RHI_LOAD_ANY};
    pass.color_count = 1;
    tb_render_graph_add_pass(renderer->graph, &pass);
}

/* ---------------------------------------------------------------------------
 * A capture, which is in standard range.
 * ------------------------------------------------------------------------- */

/* SMPTE ST 2084's decoding, to nits. */
static float tb_hdr_from_pq(float encoded)
{
    const float power = powf(encoded, 1.0f / 78.84375f);
    const float part = fmaxf(power - 0.8359375f, 0.0f) / (18.8515625f - 18.6875f * power);

    return TB_HDR_MOST * powf(part, 1.0f / 0.1593017578125f);
}

static uint8_t tb_hdr_to_srgb(float linear)
{
    const float encoded = tb_srgb_encode(fminf(fmaxf(linear, 0.0f), 1.0f));

    return (uint8_t)(encoded * 255.0f + 0.5f);
}

void tb_hdr_to_standard(uint8_t *pixels, size_t count, float white)
{
    float nits[1024] = {0};

    TB_ASSERT(pixels != NULL && white > 0.0f);
    for (uint32_t level = 0; level < 1024u; level++)
    {
        nits[level] = tb_hdr_from_pq((float)level / 1023.0f) / white;
    }
    for (size_t index = 0; index < count; index++)
    {
        uint8_t *const pixel = &pixels[index * 4u];
        const uint32_t packed = (uint32_t)pixel[0] | (uint32_t)pixel[1] << 8 |
                                (uint32_t)pixel[2] << 16 | (uint32_t)pixel[3] << 24;
        const float red = nits[packed & 1023u];
        const float green = nits[(packed >> 10) & 1023u];
        const float blue = nits[(packed >> 20) & 1023u];
        /* BT.2020's primaries in BT.709's (ITU-R BT.2087), as BGRA. */
        pixel[2] = tb_hdr_to_srgb(1.6604910f * red - 0.5876411f * green - 0.0728499f * blue);
        pixel[1] = tb_hdr_to_srgb(-0.1245505f * red + 1.1328999f * green - 0.0083494f * blue);
        pixel[0] = tb_hdr_to_srgb(-0.0181508f * red - 0.1005789f * green + 1.1187297f * blue);
        pixel[3] = 255u;
    }
}
