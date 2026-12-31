/* The light of a sky's cube map, as surfaces take it: a small cube map of the
 * renderer's own, whose levels hold what surfaces reflect of the sky, the rougher the
 * lower, and the light that arrives at each. It is filtered on the GPU, by
 * SkyFilter.hlsl, when the sky changes. */
#include "renderer_internal.h"

#include "badger/assert.h"
#include "badger/fatal.h"
#include "badger/sky.h"

#include <math.h>

/* The first level's texels a side; the last reflection's are an eighth. */
#define TB_SKY_LIGHT_SIDE 128u
/* The ways into the sky each texel is the average of. A processor looks fewer ways for
 * reflections, whose texels are many, or a sky that changes would hold it up for a
 * while. The light that arrives needs them all, to come evenly from every side. */
#define TB_SKY_LIGHT_WAYS 128u
#define TB_SKY_LIGHT_WAYS_SOFTWARE 32u
/* The levels of reflections, from the roughness of SKY_FIRST in Lighting.hlsli to 1,
 * and one more of the light that arrives. */
#define TB_SKY_LIGHT_REFLECTIONS 4u
#define TB_SKY_LIGHT_LEVELS (TB_SKY_LIGHT_REFLECTIONS + 1u)
#define TB_SKY_LIGHT_FIRST 0.25f
#define TB_SKY_LIGHT_FACES 6u
#define TB_SKY_LIGHT_FORMAT TB_RHI_FORMAT_R16G16B16A16_FLOAT

/* As the shader's FilterConstants lays them out. */
typedef struct tb_sky_filter_constants
{
    uint32_t cube;
    uint32_t sampler;
    uint32_t face;
    float roughness; /* 0 for the light that arrives */
    float source_side;
    float source_mips;
    uint32_t ways;
    float unused;
} tb_sky_filter_constants;

static void tb_sky_light_make(tb_renderer *renderer)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    const tb_rhi_texture_desc desc = {.kind = TB_RHI_TEXTURE_CUBE,
                                      .format = TB_SKY_LIGHT_FORMAT,
                                      .width = TB_SKY_LIGHT_SIDE,
                                      .height = TB_SKY_LIGHT_SIDE,
                                      .layers = TB_SKY_LIGHT_FACES,
                                      .mips = TB_SKY_LIGHT_LEVELS,
                                      .usage =
                                          TB_RHI_TEXTURE_SAMPLED | TB_RHI_TEXTURE_RENDER_TARGET,
                                      .name = "sky light"};

    if (tb_rhi_texture_create(renderer->device, &desc, &renderer->sky_light, &error) != TB_RHI_OK)
    {
        tb_fatal("renderer: no memory for the sky's light: %s", error.message);
    }
    renderer->sky_light_state = TB_RHI_STATE_COMMON;
}

static float tb_sky_light_roughness(uint32_t level)
{
    if (level >= TB_SKY_LIGHT_REFLECTIONS)
    {
        return 0.0f;
    }
    return TB_SKY_LIGHT_FIRST *
           powf(1.0f / TB_SKY_LIGHT_FIRST, (float)level / (float)(TB_SKY_LIGHT_REFLECTIONS - 1u));
}

static void tb_sky_light_filter(tb_renderer *renderer, const tb_texture *sky)
{
    tb_rhi_command_list *const list = tb_rhi_command_list_begin(renderer->device);
    tb_sky_filter_constants constants = {
        .cube = tb_texture_bindless_index(sky),
        .sampler = tb_rhi_sampler_index(renderer->device, renderer->material_sampler)};
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t mips = 0;
    const uint32_t reflection_ways = renderer->info.backend == TB_RHI_BACKEND_SOFTWARE
                                         ? TB_SKY_LIGHT_WAYS_SOFTWARE
                                         : TB_SKY_LIGHT_WAYS;
    uint64_t submission = 0;

    tb_texture_size(sky, &width, &height, &mips);
    constants.source_side = (float)width;
    constants.source_mips = (float)mips;
    tb_rhi_cmd_barrier(list, TB_TEMPORARY(tb_rhi_barrier, .texture = renderer->sky_light,
                                          .before = renderer->sky_light_state,
                                          .after = TB_RHI_STATE_RENDER_TARGET));
    for (uint32_t image = 0; image < TB_SKY_LIGHT_LEVELS * TB_SKY_LIGHT_FACES; image++)
    {
        const uint32_t level = image / TB_SKY_LIGHT_FACES;
        const tb_rhi_pass pass = {.colors = {{.texture = renderer->sky_light,
                                              .mip = level,
                                              .layer = image % TB_SKY_LIGHT_FACES,
                                              .load = TB_RHI_LOAD_ANY}},
                                  .color_count = 1};
        constants.face = image % TB_SKY_LIGHT_FACES;
        constants.roughness = tb_sky_light_roughness(level);
        constants.ways = constants.roughness > 0.0f ? reflection_ways : TB_SKY_LIGHT_WAYS;
        tb_rhi_cmd_begin_pass(list, &pass);
        tb_rhi_cmd_pipeline(list, renderer->sky_filter_pipeline);
        tb_rhi_cmd_push_constants(list, &constants, sizeof(constants));
        tb_rhi_cmd_draw(list, 3, 1, 0, 0);
        tb_rhi_cmd_end_pass(list);
    }
    tb_rhi_cmd_barrier(list, TB_TEMPORARY(tb_rhi_barrier, .texture = renderer->sky_light,
                                          .before = TB_RHI_STATE_RENDER_TARGET,
                                          .after = TB_RHI_STATE_SHADER_READ));
    renderer->sky_light_state = TB_RHI_STATE_SHADER_READ;
    /* A device lost here is found by the frame, and the light made again after. */
    (void)tb_rhi_submit(renderer->device, &list, 1, &submission);
}

/* Whether the light is of the renderer's sky. Its cube map may have been destroyed
 * and another made in the same memory, so the texture itself is compared. */
static bool tb_sky_light_holds(const tb_renderer *renderer)
{
    const tb_rhi_texture sky = tb_texture_rhi(renderer->sky.cube);

    return !renderer->sky_light_stale && sky.index == renderer->sky_light_of.index &&
           sky.generation == renderer->sky_light_of.generation;
}

void tb_renderer_sky_light_prepare(tb_renderer *renderer)
{
    if (!renderer->deferred || renderer->sky.kind != TB_SKY_CUBE || tb_sky_light_holds(renderer))
    {
        return;
    }
    if (renderer->sky_light.generation == 0)
    {
        tb_sky_light_make(renderer);
    }
    tb_sky_light_filter(renderer, renderer->sky.cube);
    renderer->sky_light_of = tb_texture_rhi(renderer->sky.cube);
    renderer->sky_light_stale = false;
}

void tb_renderer_sky_light_forget(tb_renderer *renderer, bool texture_kept)
{
    renderer->sky_light_stale = true;
    renderer->sky_light_state = TB_RHI_STATE_COMMON;
    if (!texture_kept)
    {
        renderer->sky_light = TB_LITERAL(tb_rhi_texture){0};
    }
}

tb_rhi_result tb_renderer_sky_light_create(tb_renderer *renderer, tb_rhi_error *error)
{
    tb_rhi_graphics_pipeline_desc desc = {.color_count = 1, .name = "sky filter"};

    renderer->sky_light_stale = true;
    if (!renderer->deferred)
    {
        return TB_RHI_OK;
    }
    desc.colors[0] = TB_SKY_LIGHT_FORMAT;
    return tb_renderer_pipeline(renderer, "/Engine/Private/SkyFilter.hlsl", NULL, &desc,
                                &renderer->sky_filter_pipeline, error);
}

void tb_renderer_sky_light_destroy(tb_renderer *renderer)
{
    tb_rhi_texture_destroy(renderer->device, renderer->sky_light);
    tb_rhi_pipeline_destroy(renderer->device, renderer->sky_filter_pipeline);
}
