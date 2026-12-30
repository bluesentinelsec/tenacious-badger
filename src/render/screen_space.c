/* The constants of the passes that look around the screen. */
#include "screen_space.h"

#include "badger/assert.h"

/* The frames after which the noise has turned every way it does. */
#define TB_SCREEN_TURNS 12u

TB_STATIC_ASSERT(sizeof(tb_screen_constants) <= TB_RHI_PUSH_CONSTANT_BYTES,
                 "the screen's constants as push constants");

static tb_vec4 tb_screen_axis(const tb_renderer *renderer, tb_vec3 axis, float beside)
{
    const tb_vec3 turned = tb_quat_rotate(renderer->camera.orientation, axis);

    return TB_LITERAL(tb_vec4){turned.x, turned.y, turned.z, beside};
}

tb_vec4 tb_screen_distance(const tb_renderer *renderer, const tb_mat4 *projection)
{
    const tb_vec4 *const columns = projection->columns;

    return renderer->camera.projection == TB_CAMERA_PERSPECTIVE
               ? TB_LITERAL(tb_vec4){columns[3].z, columns[2].z, 1.0f, 0.0f}
               : TB_LITERAL(tb_vec4){-1.0f / columns[2].z, columns[3].z / columns[2].z, 0.0f, 0.0f};
}

/* The projection's depth is reversed; its last row says whether it is a perspective, whose clip w
 * is the distance, or not, whose clip w is 1. */
tb_screen_constants tb_screen_constants_of(const tb_renderer *renderer, const tb_mat4 *projection,
                                           float reach)
{
    const tb_vec4 *const columns = projection->columns;
    const bool perspective = renderer->camera.projection == TB_CAMERA_PERSPECTIVE;
    const float width = (float)renderer->render_width;
    const float height = (float)renderer->render_height;
    tb_screen_constants constants = {
        .turn = renderer->quality.temporal_aa ? renderer->jitter_frame % TB_SCREEN_TURNS : 0u};

    constants.right = tb_screen_axis(renderer, TB_LITERAL(tb_vec3){1, 0, 0}, 1.0f / width);
    constants.up = tb_screen_axis(renderer, TB_LITERAL(tb_vec3){0, 1, 0}, 1.0f / height);
    constants.back =
        tb_screen_axis(renderer, TB_LITERAL(tb_vec3){0, 0, 1}, columns[1].y * 0.5f * height);
    constants.unproject = TB_LITERAL(tb_vec4){1.0f / columns[0].x, 1.0f / columns[1].y,
                                              perspective ? columns[2].x : -columns[3].x,
                                              perspective ? columns[2].y : -columns[3].y};
    constants.distance = tb_screen_distance(renderer, projection);
    constants.distance.w = reach;
    return constants;
}
