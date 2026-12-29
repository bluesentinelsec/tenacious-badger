/* The picture a renderer is asked for, and its bloom: the scene's light in levels, each
 * half the size of the one before, then blended back from the widest up, so that the
 * finest holds light spread over every width. The output transform mixes it with the
 * scene. BloomDown.hlsl and BloomUp.hlsl say how. */
#include "renderer_internal.h"

#include "badger/assert.h"

/* Colors of any brightness in 4 bytes: finer than bloom, which is smooth, can show. */
#define TB_BLOOM_FORMAT TB_RHI_FORMAT_R11G11B10_FLOAT
/* A level smaller than this, each way, adds nothing that is seen. */
#define TB_BLOOM_LEAST_SIDE 8u

/* What both passes read, as their BloomConstants lays it out. */
typedef struct tb_bloom_constants
{
    uint32_t input;
    uint32_t sampler;
    float texel[2];
    float inverse[2];
    float exposure;
    float share;
} tb_bloom_constants;

void tb_renderer_set_picture(tb_renderer *renderer, const tb_picture *picture)
{
    TB_ASSERT(renderer != NULL);
    renderer->picture = picture != NULL ? *picture : (tb_picture)TB_PICTURE_INIT;
    TB_ASSERT_MSG(renderer->picture.bloom >= 0.0f && renderer->picture.bloom <= 1.0f,
                  "a share of the light for bloom, from 0 to 1");
    TB_ASSERT_MSG(renderer->picture.bloom_width >= 0.0f && renderer->picture.bloom_width <= 1.0f,
                  "a bloom's width from 0 to 1");
}

void tb_renderer_picture_of(const tb_renderer *renderer, tb_picture *picture)
{
    TB_ASSERT(renderer != NULL && picture != NULL);
    *picture = renderer->picture;
}

bool tb_renderer_blooms(const tb_renderer *renderer)
{
    return renderer->quality.bloom && renderer->picture.bloom > 0.0f;
}

uint32_t tb_bloom_levels(uint32_t width, uint32_t height, tb_bloom_size *sizes)
{
    uint32_t count = 0;

    while (count < TB_BLOOM_LEVELS && width / 2u >= TB_BLOOM_LEAST_SIDE &&
           height / 2u >= TB_BLOOM_LEAST_SIDE)
    {
        width /= 2u;
        height /= 2u;
        sizes[count] = (tb_bloom_size){width, height};
        count++;
    }
    return count;
}

/* Draw a level from another, or from the scene. */
static void tb_bloom_draw(const tb_render_graph_pass_context *pass, tb_rhi_pipeline pipeline,
                          tb_render_graph_texture input, tb_bloom_size from, tb_bloom_size to,
                          float exposure)
{
    const tb_bloom_step *const step = pass->context;
    const tb_renderer *const renderer = step->recording->renderer;
    const tb_bloom_constants constants = {
        .input =
            tb_rhi_texture_index(renderer->device, tb_render_graph_rhi_texture(pass->graph, input)),
        .sampler = tb_rhi_sampler_index(renderer->device, renderer->canvas_samplers[0]),
        .texel = {1.0f / (float)from.width, 1.0f / (float)from.height},
        .inverse = {1.0f / (float)to.width, 1.0f / (float)to.height},
        .exposure = exposure,
        .share = renderer->picture.bloom_width};

    tb_rhi_cmd_pipeline(pass->list, pipeline);
    tb_rhi_cmd_push_constants(pass->list, &constants, sizeof(constants));
    tb_rhi_cmd_draw(pass->list, 3, 1, 0, 0);
}

static void tb_bloom_down(const tb_render_graph_pass_context *pass)
{
    const tb_bloom_step *const step = pass->context;
    const tb_bloom_recording *const recording = step->recording;
    const tb_renderer *const renderer = recording->renderer;
    const uint32_t level = step->level;

    if (level == 0)
    {
        const tb_bloom_size scene = {renderer->scene_rect.width, renderer->scene_rect.height};
        tb_bloom_draw(pass, renderer->bloom_down_pipeline, recording->scene, scene,
                      recording->sizes[0], tb_renderer_exposure_scale(renderer));
        return;
    }
    tb_bloom_draw(pass, renderer->bloom_down_pipeline, recording->levels[level - 1u],
                  recording->sizes[level - 1u], recording->sizes[level], 0.0f);
}

static void tb_bloom_up(const tb_render_graph_pass_context *pass)
{
    const tb_bloom_step *const step = pass->context;
    const tb_bloom_recording *const recording = step->recording;
    const uint32_t level = step->level;

    tb_bloom_draw(pass, recording->renderer->bloom_up_pipeline, recording->levels[level + 1u],
                  recording->sizes[level + 1u], recording->sizes[level], 0.0f);
}

/* Add a pass that draws a level from a texture. */
static void tb_bloom_add(tb_renderer *renderer, tb_bloom_step *step,
                         tb_render_graph_execute_function *execute, const char *name,
                         tb_render_graph_texture input, tb_rhi_load load)
{
    tb_render_graph_pass pass = {.name = name, .execute = execute, .context = step};

    pass.accesses[0] =
        (tb_render_graph_access){.texture = input, .state = TB_RHI_STATE_SHADER_READ};
    pass.access_count = 1;
    pass.colors[0] =
        (tb_render_graph_color){.texture = step->recording->levels[step->level], .load = load};
    pass.color_count = 1;
    tb_render_graph_add_pass(renderer->graph, &pass);
}

void tb_renderer_bloom_record(tb_renderer *renderer, tb_bloom_recording *recording)
{
    uint32_t count = 0;

    if (!tb_renderer_blooms(renderer))
    {
        return;
    }
    count =
        tb_bloom_levels(renderer->scene_rect.width, renderer->scene_rect.height, recording->sizes);
    recording->renderer = renderer;
    for (uint32_t level = 0; level < count; level++)
    {
        const tb_bloom_size size = recording->sizes[level];
        tb_bloom_step *const step = &recording->down[level];
        *step = (tb_bloom_step){recording, level};
        recording->levels[level] = tb_render_graph_create_texture(
            renderer->graph,
            &(tb_rhi_texture_desc){
                .format = TB_BLOOM_FORMAT, .width = size.width, .height = size.height},
            "bloom");
        tb_bloom_add(renderer, step, tb_bloom_down, "bloom down",
                     level == 0 ? recording->scene : recording->levels[level - 1u],
                     TB_RHI_LOAD_ANY);
    }
    for (uint32_t above = 1; above < count; above++)
    {
        const uint32_t level = count - 1u - above;
        tb_bloom_step *const step = &recording->up[level];
        *step = (tb_bloom_step){recording, level};
        tb_bloom_add(renderer, step, tb_bloom_up, "bloom up", recording->levels[level + 1u],
                     TB_RHI_LOAD_KEEP);
    }
    if (count > 0)
    {
        recording->output = recording->levels[0];
    }
}

tb_rhi_result tb_renderer_bloom_create(tb_renderer *renderer, tb_rhi_error *error)
{
    tb_rhi_graphics_pipeline_desc desc = {.name = "bloom down", .color_count = 1};
    tb_rhi_result result = TB_RHI_OK;

    renderer->picture = (tb_picture)TB_PICTURE_INIT;
    if (!renderer->deferred)
    {
        return TB_RHI_OK;
    }
    desc.colors[0] = TB_BLOOM_FORMAT;
    result = tb_renderer_pipeline(renderer, "/Engine/Private/BloomDown.hlsl", NULL, &desc,
                                  &renderer->bloom_down_pipeline, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    desc.name = "bloom up";
    /* The alpha the shader gives is the share the wider level takes. */
    desc.blend[0] = (tb_rhi_blend){.enabled = true,
                                   .color_source = TB_RHI_BLEND_SOURCE_ALPHA,
                                   .color_dest = TB_RHI_BLEND_ONE_MINUS_SOURCE_ALPHA,
                                   .color_op = TB_RHI_BLEND_ADD,
                                   .alpha_source = TB_RHI_BLEND_ZERO,
                                   .alpha_dest = TB_RHI_BLEND_ONE,
                                   .alpha_op = TB_RHI_BLEND_ADD};
    return tb_renderer_pipeline(renderer, "/Engine/Private/BloomUp.hlsl", NULL, &desc,
                                &renderer->bloom_up_pipeline, error);
}

void tb_renderer_bloom_destroy(tb_renderer *renderer)
{
    tb_rhi_pipeline_destroy(renderer->device, renderer->bloom_down_pipeline);
    tb_rhi_pipeline_destroy(renderer->device, renderer->bloom_up_pipeline);
}
