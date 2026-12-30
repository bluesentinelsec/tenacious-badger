/* Which level of detail each draw of a frame is drawn in.
 *
 * It is the coarsest whose error the camera sees as no more pixels than the quality allows.
 * Every view of the frame draws the same one: a shadow of another level than the surface it
 * falls on would darken the surface that casts it. */
#include "renderer_internal.h"

#include <math.h>

/* Rays meet the full mesh, and leave a surface by 0.0006 of its distance from the camera
 * (`Above`, RayScene.hlsli): a level that is farther off than that would be in its own shade.
 * This is under it. */
#define TB_DETAIL_RAY_SLOPE 0.0005f

/* The most that a transform makes a length longer by. */
static float tb_detail_scale(const tb_mat4 *transform)
{
    float most = 0.0f;

    for (int axis = 0; axis < 3; axis++)
    {
        const tb_vec4 column = transform->columns[axis];
        most =
            fmaxf(most, tb_vec3_length_squared(TB_LITERAL(tb_vec3){column.x, column.y, column.z}));
    }
    return sqrtf(most);
}

static uint32_t tb_detail_level(const tb_mesh *mesh, float allowed)
{
    uint32_t level = mesh->level_count - 1u;

    while (level > 0 && mesh->levels[level].error > allowed)
    {
        level--;
    }
    return level;
}

void tb_renderer_choose_levels(tb_renderer *renderer)
{
    const tb_renderer_quality *const quality = &renderer->quality;
    const bool flat = renderer->camera.projection == TB_CAMERA_ORTHOGRAPHIC;
    const bool rays = quality->ray_shadows || quality->ray_reflections || quality->ray_bounce;
    const tb_mat4 projection = tb_renderer_projection(renderer);
    /* How large a pixel is; a meter away, where the camera has a perspective. */
    const float pixel = 2.0f / (projection.columns[1].y * (float)renderer->scene_rect.height);
    float slope = quality->mesh_error * pixel;

    if (rays && !flat)
    {
        slope = fminf(slope, TB_DETAIL_RAY_SLOPE);
    }
    for (size_t index = 0; index < renderer->draw_count; index++)
    {
        tb_renderer_draw *const draw = &renderer->draws[index];
        draw->level = 0;
        if (draw->mesh->level_count == 1u || slope <= 0.0f)
        {
            continue;
        }
        const float scale = tb_detail_scale(&draw->transform);
        const float away =
            flat ? 1.0f
                 : tb_vec3_length(tb_vec3_sub(draw->bounds.center, renderer->camera.position)) -
                       draw->bounds.radius;
        if (away > 0.0f && scale > 0.0f)
        {
            draw->level = tb_detail_level(draw->mesh, slope * away / scale);
        }
    }
}

tb_mesh_part tb_renderer_draw_part(const tb_renderer_draw *draw)
{
    return draw->mesh->levels[draw->level];
}
