/* What is seen through: the order the frame's blended draws are drawn in, and
 * the pipelines that light them over the scene. */
#include "renderer_internal.h"

#include "badger/sort.h"

/* The farthest first; of two as far away, the one drawn first. */
static int tb_transparent_compare(const void *left, const void *right, void *context)
{
    const tb_transparent_order *const a = (const tb_transparent_order *)left;
    const tb_transparent_order *const b = (const tb_transparent_order *)right;

    (void)context;
    if (a->away != b->away)
    {
        return a->away > b->away ? -1 : 1;
    }
    return a->draw < b->draw ? -1 : 1;
}

size_t tb_renderer_transparent_sort(const tb_renderer *renderer, tb_transparent_order *order)
{
    const tb_vec3 ahead =
        tb_quat_rotate(renderer->camera.orientation, TB_LITERAL(tb_vec3){0, 0, -1});
    size_t count = 0;

    for (size_t index = 0; index < renderer->draw_count; index++)
    {
        const tb_renderer_draw *const draw = &renderer->draws[index];
        if (!tb_material_is_transparent(draw->material))
        {
            continue;
        }
        const tb_vec3 middle = tb_mat4_transform_point(draw->transform, draw->mesh->bound_center);
        order[count].draw = (uint32_t)index;
        order[count].away = tb_vec3_dot(tb_vec3_sub(middle, renderer->camera.position), ahead);
        count++;
    }
    for (size_t index = 0; index < renderer->particles.group_count; index++)
    {
        order[count].draw = (uint32_t)(renderer->draw_count + index);
        order[count].away = renderer->particles.groups[index].away;
        count++;
    }
    tb_sort(order, count, sizeof(*order), tb_transparent_compare, NULL);
    return count;
}

/* ---------------------------------------------------------------------------
 * The renderer's part.
 * ------------------------------------------------------------------------- */

tb_rhi_result tb_renderer_transparent_pipelines(tb_renderer *renderer, const char *path,
                                                tb_rhi_pipeline pipelines[2], tb_rhi_error *error)
{
    const tb_rhi_blend blend = {.enabled = true,
                                .color_source = TB_RHI_BLEND_SOURCE_ALPHA,
                                .color_dest = TB_RHI_BLEND_ONE_MINUS_SOURCE_ALPHA,
                                .alpha_source = TB_RHI_BLEND_ONE,
                                .alpha_dest = TB_RHI_BLEND_ONE_MINUS_SOURCE_ALPHA};
    tb_rhi_graphics_pipeline_desc desc = TB_ZERO;
    tb_rhi_result result = TB_RHI_OK;

    tb_material_vertex_layout(&desc);
    desc.depth_test = true;
    desc.depth_compare = TB_RHI_COMPARE_GREATER;
    desc.depth = TB_RENDERER_DEPTH_FORMAT;
    desc.colors[0] = TB_RENDERER_SCENE_FORMAT;
    desc.colors[1] = TB_RENDERER_MOTION_FORMAT;
    desc.colors[2] = TB_RENDERER_SEEN_THROUGH_FORMAT;
    desc.color_count = 3;
    desc.blend[0] = blend;
    desc.blend[1] = blend;
    desc.blend[2] = blend;
    desc.cull = TB_RHI_CULL_BACK;
    desc.name = "transparent, near faces";
    result = tb_renderer_pipeline(renderer, path, NULL, &desc, &pipelines[0], error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    desc.cull = TB_RHI_CULL_FRONT;
    desc.name = "transparent, far faces";
    return tb_renderer_pipeline(renderer, path, NULL, &desc, &pipelines[1], error);
}

tb_rhi_result tb_renderer_transparent_create(tb_renderer *renderer, tb_rhi_error *error)
{
    tb_rhi_graphics_pipeline_desc desc = {.color_count = 2, .name = "scene behind"};
    tb_rhi_result result = TB_RHI_OK;

    if (!renderer->deferred)
    {
        return TB_RHI_OK;
    }
    result = tb_renderer_transparent_pipelines(renderer, "/Engine/Private/Transparent.hlsl",
                                               renderer->transparent_pipelines, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    desc.colors[0] = TB_RENDERER_SCENE_FORMAT;
    desc.colors[1] = TB_RENDERER_BEHIND_FORMAT;
    return tb_renderer_pipeline(renderer, "/Engine/Private/SceneBehind.hlsl", NULL, &desc,
                                &renderer->scene_behind_pipeline, error);
}

void tb_renderer_transparent_destroy(tb_renderer *renderer)
{
    tb_rhi_pipeline_destroy(renderer->device, renderer->transparent_pipelines[0]);
    tb_rhi_pipeline_destroy(renderer->device, renderer->transparent_pipelines[1]);
    tb_rhi_pipeline_destroy(renderer->device, renderer->scene_behind_pipeline);
}
