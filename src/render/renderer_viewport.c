/* The renderer's viewport: the part of the window a scene is drawn in, and the
 * camera's rectangle and projection through it. */
#include "renderer_internal.h"

#include "badger/assert.h"
#include "badger/log.h"
#include "badger/window.h"

void tb_renderer_update_viewport(tb_renderer *renderer)
{
    tb_window_state state = TB_ZERO;

    tb_window_state_of(renderer->window, &state);
    renderer->viewport = tb_viewport_compute(
        &renderer->viewport_policy,
        TB_TEMPORARY(tb_viewport_frame, .width = renderer->width, .height = renderer->height,
                     .display_scale = (float)state.content_scale,
                     .aspect_ratio = renderer->aspect_ratio));
    renderer->viewport.target_width =
        renderer->viewport.target_width < renderer->info.max_texture_size
            ? renderer->viewport.target_width
            : renderer->info.max_texture_size;
    renderer->viewport.target_height =
        renderer->viewport.target_height < renderer->info.max_texture_size
            ? renderer->viewport.target_height
            : renderer->info.max_texture_size;
    if (!renderer->deferred)
    {
        /* coverage-off: only a device without bindless resources draws this way,
         * and no backend that tests run on lacks them */
        /* The upscale reads its target by bindless index, as the canvas
         * reads its quads: without, the viewport has no target. */
        renderer->viewport.target_width = 0;
        renderer->viewport.target_height = 0;
        /* coverage-on */
    }
    renderer->scene_rect =
        TB_LITERAL(tb_rhi_rect){(int32_t)renderer->viewport.x, (int32_t)renderer->viewport.y,
                                renderer->viewport.width, renderer->viewport.height};
    if (renderer->viewport.target_width > 0)
    {
        renderer->scene_rect = TB_LITERAL(tb_rhi_rect){0, 0, renderer->viewport.target_width,
                                                       renderer->viewport.target_height};
    }
}

void tb_renderer_set_camera_rect(tb_renderer *renderer, float x, float y, float width, float height)
{
    const bool sized = width > 0.0f && height > 0.0f;

    TB_ASSERT(renderer != NULL);
    renderer->camera_rect[0] = sized ? x : 0.0f;
    renderer->camera_rect[1] = sized ? y : 0.0f;
    renderer->camera_rect[2] = sized ? width : 0.0f;
    renderer->camera_rect[3] = sized ? height : 0.0f;
}

tb_camera_rect tb_renderer_camera_rect(const tb_renderer *renderer)
{
    const tb_vec2 size = renderer->viewport.size;
    const float *const rect = renderer->camera_rect;

    if (!(rect[2] > 0.0f) || !(rect[3] > 0.0f) || !(size.x > 0.0f) || !(size.y > 0.0f))
    {
        return TB_LITERAL(tb_camera_rect){0.0f, 0.0f, 1.0f, 1.0f};
    }
    return TB_LITERAL(tb_camera_rect){rect[0] / size.x, rect[1] / size.y, rect[2] / size.x,
                                      rect[3] / size.y};
}

float tb_renderer_camera_aspect(const tb_renderer *renderer)
{
    const tb_viewport *const viewport = &renderer->viewport;
    const float *const rect = renderer->camera_rect;
    const float across = rect[2] * viewport->scale.x;
    const float down = rect[3] * viewport->scale.y;

    return across > 0.0f && down > 0.0f ? across / down : 0.0f;
}

tb_mat4 tb_renderer_projection(const tb_renderer *renderer)
{
    const tb_viewport *const viewport = &renderer->viewport;
    const float aspect = tb_renderer_camera_aspect(renderer);

    if (aspect > 0.0f)
    {
        /* A picture in a rectangle keeps the camera's vertical extent: its
         * shape is the panel's, not the design's. */
        return tb_camera_projection_in(&renderer->camera, aspect, 0.0f,
                                       tb_renderer_camera_rect(renderer));
    }
    return tb_camera_projection_fit(&renderer->camera, tb_viewport_aspect_of(viewport),
                                    tb_viewport_design_aspect(viewport));
}

void tb_renderer_set_viewport_policy(tb_renderer *renderer, const tb_viewport_policy *policy,
                                     float aspect_ratio)
{
    TB_ASSERT(renderer != NULL && policy != NULL);
    renderer->viewport_policy = *policy;
    renderer->aspect_ratio = aspect_ratio;
    if (policy->render_mode == TB_VIEWPORT_RENDER_VIEWPORT && !renderer->deferred &&
        !renderer->viewport_mode_said && renderer->log != NULL)
    {
        /* coverage-off: only a device without bindless resources draws this way,
         * and no backend that tests run on lacks them */
        (void)tb_log_info(renderer->log,
                          "the viewport render mode needs bindless resources, which %s has "
                          "not; drawing the canvas mode",
                          renderer->info.adapter);
        renderer->viewport_mode_said = true;
        /* coverage-on */
    }
    tb_renderer_update_viewport(renderer);
}

void tb_renderer_viewport_policy(const tb_renderer *renderer, tb_viewport_policy *policy)
{
    TB_ASSERT(renderer != NULL && policy != NULL);
    *policy = renderer->viewport_policy;
}

tb_viewport tb_renderer_viewport(const tb_renderer *renderer)
{
    TB_ASSERT(renderer != NULL);
    return renderer->viewport;
}

void tb_renderer_cmd_viewport(const tb_renderer *renderer, tb_rhi_command_list *list)
{
    const tb_rhi_rect rect = renderer->scene_rect;

    tb_rhi_cmd_viewport(list, (float)rect.x, (float)rect.y, (float)rect.width, (float)rect.height,
                        0.0f, 1.0f);
    tb_rhi_cmd_scissor(list, rect);
}
