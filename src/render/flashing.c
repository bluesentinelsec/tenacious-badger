/* The limit on flashing (tb_renderer_quality::reduce_flashing): the picture, the interface
 * with the scene, is cut in a grid of cells, and a cell that would flash again too soon goes
 * only a part of the way from the last frame shown to the one drawn. FlashingMeter.hlsl says
 * what a flash is and how many there may be. The player's brightness and color vision are
 * made here too, before it is judged what they show. */
#include "renderer_internal.h"

#include "badger/fatal.h"
#include "badger/log.h"
#include "badger/platform.h"

/* CELLS_ACROSS and CELLS_DOWN in Flashing.hlsli. */
#define TB_FLASHING_ACROSS 16u
#define TB_FLASHING_DOWN 9u
/* A frame's part of a second, added up, is lost in the rounding of halves. */
#define TB_FLASHING_CELL_FORMAT TB_RHI_FORMAT_R32G32B32A32_FLOAT
#define TB_FLASHING_SHARE_FORMAT TB_RHI_FORMAT_R16_FLOAT

/* As Flashing.hlsli lays them out. */
typedef struct tb_flashing_constants
{
    uint32_t input;
    uint32_t last;
    uint32_t cells;
    uint32_t sampler;
    uint32_t width;
    uint32_t height;
    uint32_t follows;
    float seconds;
    tb_color_correction correction;
    float power;
    float unused[3];
} tb_flashing_constants;

/* ---------------------------------------------------------------------------
 * What it keeps.
 * ------------------------------------------------------------------------- */

static bool tb_flashing_pipelines(tb_renderer *renderer, tb_rhi_error *error)
{
    tb_flashing *const flashing = &renderer->flashing;
    tb_rhi_graphics_pipeline_desc desc = {.color_count = 1};

    desc.name = "flashing meter";
    desc.colors[0] = TB_FLASHING_CELL_FORMAT;
    if (tb_renderer_pipeline(renderer, "/Engine/Private/FlashingMeter.hlsl", NULL, &desc,
                             &flashing->meter_pipeline, error) != TB_RHI_OK)
    {
        return false;
    }
    desc.name = "flashing spread";
    desc.colors[0] = TB_FLASHING_SHARE_FORMAT;
    if (tb_renderer_pipeline(renderer, "/Engine/Private/FlashingSpread.hlsl", NULL, &desc,
                             &flashing->spread_pipeline, error) != TB_RHI_OK)
    {
        return false;
    }
    desc.name = "flashing";
    desc.colors[0] = tb_renderer_output_format(renderer);
    return tb_renderer_pipeline(renderer, "/Engine/Private/FlashingLimit.hlsl", NULL, &desc,
                                &flashing->limit_pipeline, error) == TB_RHI_OK;
}

static tb_rhi_texture tb_flashing_texture(tb_renderer *renderer, tb_rhi_format format,
                                          uint32_t width, uint32_t height)
{
    tb_rhi_texture made = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    const tb_rhi_texture_desc desc = {.format = format,
                                      .width = width,
                                      .height = height,
                                      .usage =
                                          TB_RHI_TEXTURE_SAMPLED | TB_RHI_TEXTURE_RENDER_TARGET,
                                      .name = "flashing"};

    if (tb_rhi_texture_create(renderer->device, &desc, &made, &error) != TB_RHI_OK)
    {
        tb_fatal("renderer: no memory to limit flashing: %s", error.message);
    }
    return made;
}

bool tb_renderer_limits_flashing(tb_renderer *renderer)
{
    tb_flashing *const flashing = &renderer->flashing;
    const tb_rhi_format format = tb_renderer_output_format(renderer);
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    if (!renderer->deferred || !renderer->quality.reduce_flashing || flashing->refused)
    {
        flashing->follows = false;
        return false;
    }
    if (flashing->width == renderer->width && flashing->height == renderer->height &&
        flashing->format == format)
    {
        return true;
    }
    tb_renderer_flashing_stop(renderer);
    if (!tb_flashing_pipelines(renderer, &error))
    {
        /* coverage-off: the shaders are the engine's own */
        tb_renderer_flashing_stop(renderer);
        flashing->refused = true;
        if (renderer->log != NULL)
        {
            (void)tb_log_warning(renderer->log, "flashing cannot be reduced: %s", error.message);
        }
        return false;
        /* coverage-on */
    }
    for (int index = 0; index < 2; index++)
    {
        flashing->shown[index] =
            tb_flashing_texture(renderer, format, renderer->width, renderer->height);
        flashing->cells[index] = tb_flashing_texture(renderer, TB_FLASHING_CELL_FORMAT,
                                                     TB_FLASHING_ACROSS, TB_FLASHING_DOWN);
    }
    flashing->width = renderer->width;
    flashing->height = renderer->height;
    flashing->format = format;
    return true;
}

void tb_renderer_flashing_stop(tb_renderer *renderer)
{
    tb_flashing *const flashing = &renderer->flashing;

    for (int index = 0; index < 2; index++)
    {
        tb_rhi_texture_destroy(renderer->device, flashing->shown[index]);
        tb_rhi_texture_destroy(renderer->device, flashing->cells[index]);
    }
    tb_rhi_pipeline_destroy(renderer->device, flashing->meter_pipeline);
    tb_rhi_pipeline_destroy(renderer->device, flashing->spread_pipeline);
    tb_rhi_pipeline_destroy(renderer->device, flashing->limit_pipeline);
    *flashing = TB_LITERAL(tb_flashing){0};
}

void tb_renderer_flashing_forget(tb_renderer *renderer)
{
    renderer->flashing.follows = false;
    renderer->flashing.state[0] = TB_RHI_STATE_COMMON;
    renderer->flashing.state[1] = TB_RHI_STATE_COMMON;
}

/* ---------------------------------------------------------------------------
 * The passes.
 * ------------------------------------------------------------------------- */

static uint32_t tb_flashing_index(const tb_render_graph_pass_context *pass,
                                  tb_render_graph_texture texture)
{
    const tb_flashing_recording *const recording = (const tb_flashing_recording *)pass->context;

    return tb_rhi_texture_index(recording->renderer->device,
                                tb_render_graph_rhi_texture(pass->graph, texture));
}

static void tb_flashing_draw(const tb_render_graph_pass_context *pass, tb_rhi_pipeline pipeline,
                             tb_render_graph_texture input, tb_render_graph_texture cells)
{
    const tb_flashing_recording *const recording = (const tb_flashing_recording *)pass->context;
    const tb_renderer *const renderer = recording->renderer;
    tb_flashing_constants constants = {
        .input = tb_flashing_index(pass, input),
        .last = tb_flashing_index(pass, recording->last),
        .cells = tb_flashing_index(pass, cells),
        .sampler = tb_rhi_sampler_index(renderer->device, renderer->canvas_samplers[0]),
        .width = renderer->width,
        .height = renderer->height,
        .follows = recording->follows ? 1u : 0u,
        .seconds = recording->seconds,
        .power = tb_renderer_brightness_power(renderer)};

    tb_color_vision_correction(renderer->quality.color_vision,
                               renderer->quality.color_vision_strength, &constants.correction);
    tb_rhi_cmd_pipeline(pass->list, pipeline);
    tb_rhi_cmd_push_constants(pass->list, &constants, sizeof(constants));
    tb_rhi_cmd_draw(pass->list, 3, 1, 0, 0);
}

static void tb_flashing_meter(const tb_render_graph_pass_context *pass)
{
    const tb_flashing_recording *const recording = (const tb_flashing_recording *)pass->context;

    tb_flashing_draw(pass, recording->renderer->flashing.meter_pipeline, recording->drawn,
                     recording->last_cells);
}

static void tb_flashing_spread(const tb_render_graph_pass_context *pass)
{
    const tb_flashing_recording *const recording = (const tb_flashing_recording *)pass->context;

    tb_flashing_draw(pass, recording->renderer->flashing.spread_pipeline, recording->cells,
                     recording->cells);
}

static void tb_flashing_limit(const tb_render_graph_pass_context *pass)
{
    const tb_flashing_recording *const recording = (const tb_flashing_recording *)pass->context;

    tb_flashing_draw(pass, recording->renderer->flashing.limit_pipeline, recording->drawn,
                     recording->shares);
}

/* A pass that reads some textures, every one of them already written, and draws one. */
static void tb_flashing_add(tb_flashing_recording *recording, const char *name,
                            void (*execute)(const tb_render_graph_pass_context *),
                            const tb_render_graph_texture *read, uint32_t read_count,
                            tb_render_graph_texture written)
{
    tb_render_graph_pass pass = {.name = name, .execute = execute, .context = recording};

    for (uint32_t index = 0; index < read_count; index++)
    {
        pass.accesses[index] = TB_LITERAL(tb_render_graph_access){
            .texture = read[index], .state = TB_RHI_STATE_SHADER_READ};
    }
    pass.access_count = read_count;
    pass.colors[0] =
        TB_LITERAL(tb_render_graph_color){.texture = written, .load = TB_RHI_LOAD_ANY};
    pass.color_count = 1;
    tb_render_graph_add_pass(recording->renderer->graph, &pass);
}

static tb_render_graph_texture tb_flashing_import(tb_renderer *renderer, tb_rhi_texture texture,
                                                  tb_rhi_state state, const char *name)
{
    return tb_render_graph_import_texture(renderer->graph, texture, state,
                                          TB_RHI_STATE_SHADER_READ, name);
}

tb_render_graph_texture tb_renderer_flashing_record(tb_renderer *renderer,
                                                    tb_flashing_recording *recording,
                                                    tb_render_graph_texture drawn)
{
    tb_flashing *const flashing = &renderer->flashing;
    const uint32_t written = flashing->written;
    const uint32_t before = 1u - written;
    const uint64_t now = tb_platform_clock_nanoseconds();

    *recording = TB_LITERAL(tb_flashing_recording){
        .renderer = renderer,
        .drawn = drawn,
        .follows = flashing->follows,
        .seconds = (float)tb_renderer_frame_seconds(renderer, flashing->metered, now)};
    recording->last = tb_flashing_import(renderer, flashing->shown[before], flashing->state[before],
                                         "last frame shown");
    recording->last_cells = tb_flashing_import(renderer, flashing->cells[before],
                                               flashing->state[before], "last flashing cells");
    recording->shown = tb_flashing_import(renderer, flashing->shown[written],
                                          flashing->state[written], "frame shown");
    recording->cells = tb_flashing_import(renderer, flashing->cells[written],
                                          flashing->state[written], "flashing cells");
    recording->shares = tb_render_graph_create_texture(
        renderer->graph,
        TB_TEMPORARY(tb_rhi_texture_desc, .format = TB_FLASHING_SHARE_FORMAT,
                     .width = TB_FLASHING_ACROSS, .height = TB_FLASHING_DOWN),
        "flashing shares");
    const tb_render_graph_texture metered[] = {drawn, recording->last, recording->last_cells};
    const tb_render_graph_texture limited[] = {drawn, recording->last, recording->shares};
    tb_flashing_add(recording, "flashing meter", tb_flashing_meter, metered, 3, recording->cells);
    tb_flashing_add(recording, "flashing spread", tb_flashing_spread, &recording->cells, 1,
                    recording->shares);
    tb_flashing_add(recording, "flashing", tb_flashing_limit, limited, 3, recording->shown);
    flashing->state[0] = TB_RHI_STATE_SHADER_READ;
    flashing->state[1] = TB_RHI_STATE_SHADER_READ;
    flashing->written = before;
    flashing->metered = now;
    flashing->follows = true;
    return recording->shown;
}
