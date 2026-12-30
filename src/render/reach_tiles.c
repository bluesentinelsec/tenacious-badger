/* How far anything about each part of a picture is spread by a blur: the farthest of each
 * square tile of pixels, and then of the tile and those about it. A blur that gathers
 * learns from it how far to look, and where it need not look at all. */
#include "renderer_internal.h"

#define TB_REACH_FORMAT TB_RHI_FORMAT_R16G16_FLOAT

/* As ReachTiles.hlsl lays it out. */
typedef struct tb_reach_tiles
{
    uint32_t input;
    uint32_t count;
    uint32_t along[2];
    uint32_t last[2];
} tb_reach_tiles;

/* As ReachNear.hlsl does. */
typedef struct tb_reach_near
{
    uint32_t tiles;
    uint32_t unused;
    uint32_t last[2];
} tb_reach_near;

uint32_t tb_reach_tiles_along(uint32_t pixels, uint32_t tile)
{
    return (pixels + tile - 1u) / tile;
}

tb_render_graph_texture tb_renderer_picture_pass(tb_renderer *renderer, void *context,
                                                 tb_render_graph_execute_function *execute,
                                                 const char *name, const tb_rhi_texture_desc *desc,
                                                 const tb_render_graph_texture *inputs,
                                                 uint32_t count)
{
    const tb_render_graph_texture target =
        tb_render_graph_create_texture(renderer->graph, desc, name);
    tb_render_graph_pass pass = {.name = name, .execute = execute, .context = context};

    for (uint32_t index = 0; index < count; index++)
    {
        pass.accesses[index] = TB_LITERAL(tb_render_graph_access){
            .texture = inputs[index], .state = TB_RHI_STATE_SHADER_READ};
    }
    pass.access_count = count;
    pass.colors[0] = TB_LITERAL(tb_render_graph_color){.texture = target, .load = TB_RHI_LOAD_ANY};
    pass.color_count = 1;
    tb_render_graph_add_pass(renderer->graph, &pass);
    return target;
}

void tb_renderer_picture_draw(const tb_render_graph_pass_context *pass, tb_rhi_pipeline pipeline,
                              const void *constants, uint32_t size)
{
    tb_rhi_cmd_pipeline(pass->list, pipeline);
    tb_rhi_cmd_push_constants(pass->list, constants, size);
    tb_rhi_cmd_draw(pass->list, 3, 1, 0, 0);
}

uint32_t tb_renderer_picture_index(const tb_renderer *renderer,
                                   const tb_render_graph_pass_context *pass,
                                   tb_render_graph_texture texture)
{
    return tb_rhi_texture_index(renderer->device,
                                tb_render_graph_rhi_texture(pass->graph, texture));
}

/* The farthest of each tile, along rows first and then down columns. */
static void tb_reach_across_execute(const tb_render_graph_pass_context *pass)
{
    const tb_reach_recording *const recording = (const tb_reach_recording *)pass->context;
    const tb_reach_tiles constants = {
        .input = tb_renderer_picture_index(recording->renderer, pass, recording->input),
        .count = recording->tile,
        .along = {1u, 0u},
        .last = {recording->width - 1u, recording->height - 1u}};

    tb_renderer_picture_draw(pass, recording->renderer->reach_tiles_pipeline, &constants,
                             sizeof(constants));
}

static void tb_reach_down_execute(const tb_render_graph_pass_context *pass)
{
    const tb_reach_recording *const recording = (const tb_reach_recording *)pass->context;
    const tb_reach_tiles constants = {
        .input = tb_renderer_picture_index(recording->renderer, pass, recording->across),
        .count = recording->tile,
        .along = {0u, 1u},
        .last = {tb_reach_tiles_along(recording->width, recording->tile) - 1u,
                 recording->height - 1u}};

    tb_renderer_picture_draw(pass, recording->renderer->reach_tiles_pipeline, &constants,
                             sizeof(constants));
}

static void tb_reach_near_execute(const tb_render_graph_pass_context *pass)
{
    const tb_reach_recording *const recording = (const tb_reach_recording *)pass->context;
    const tb_reach_near constants = {
        .tiles = tb_renderer_picture_index(recording->renderer, pass, recording->tiles),
        .last = {tb_reach_tiles_along(recording->width, recording->tile) - 1u,
                 tb_reach_tiles_along(recording->height, recording->tile) - 1u}};

    tb_renderer_picture_draw(pass, recording->renderer->reach_near_pipeline, &constants,
                             sizeof(constants));
}

tb_render_graph_texture tb_renderer_reach_record(tb_renderer *renderer,
                                                 tb_reach_recording *recording)
{
    tb_rhi_texture_desc desc = {.format = TB_REACH_FORMAT,
                                .width = tb_reach_tiles_along(recording->width, recording->tile),
                                .height = recording->height};

    recording->renderer = renderer;
    recording->across = tb_renderer_picture_pass(renderer, recording, tb_reach_across_execute,
                                                 "blur tiles across", &desc, &recording->input, 1);
    desc.height = tb_reach_tiles_along(recording->height, recording->tile);
    recording->tiles = tb_renderer_picture_pass(renderer, recording, tb_reach_down_execute,
                                                "blur tiles down", &desc, &recording->across, 1);
    return tb_renderer_picture_pass(renderer, recording, tb_reach_near_execute, "blur tiles near",
                                    &desc, &recording->tiles, 1);
}

tb_rhi_result tb_renderer_picture_pipeline(tb_renderer *renderer, const char *path,
                                           const char *name, tb_rhi_format format,
                                           tb_rhi_pipeline *pipeline, tb_rhi_error *error)
{
    tb_rhi_graphics_pipeline_desc desc = {.colors = {format}, .color_count = 1, .name = name};

    return tb_renderer_pipeline(renderer, path, NULL, &desc, pipeline, error);
}

tb_rhi_result tb_renderer_reach_create(tb_renderer *renderer, tb_rhi_error *error)
{
    tb_rhi_result result = TB_RHI_OK;

    if (!renderer->deferred)
    {
        return TB_RHI_OK;
    }
    result = tb_renderer_picture_pipeline(renderer, "/Engine/Private/ReachTiles.hlsl", "blur tiles",
                                          TB_REACH_FORMAT, &renderer->reach_tiles_pipeline, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    return tb_renderer_picture_pipeline(renderer, "/Engine/Private/ReachNear.hlsl",
                                        "blur tiles near", TB_REACH_FORMAT,
                                        &renderer->reach_near_pipeline, error);
}

void tb_renderer_reach_destroy(tb_renderer *renderer)
{
    tb_rhi_pipeline_destroy(renderer->device, renderer->reach_tiles_pipeline);
    tb_rhi_pipeline_destroy(renderer->device, renderer->reach_near_pipeline);
}
