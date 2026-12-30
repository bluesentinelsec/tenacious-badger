/* The shapes: every shape the renderer generates, lit, turning, on a grid,
 * which several demos draw under what they show. */
#include "badger/host_kit.h"

#include "badger/memory.h"

bool tb_host_kit_shapes_create(tb_host_kit *box, void **state)
{
    tb_host_kit_shapes *const scene = (tb_host_kit_shapes *)tb_calloc(1, sizeof(*scene));

    *state = scene;
    for (int shape = 0; shape < TB_HOST_KIT_SHAPE_COUNT; shape++)
    {
        scene->meshes[shape] = tb_mesh_create_shape(box->renderer, (tb_mesh_shape)shape, 0);
    }
    scene->floor = tb_mesh_create_shape(box->renderer, TB_MESH_PLANE, 0);
    return true;
}

void tb_host_kit_shapes_draw(tb_host_kit *box, void *state, const tb_host_kit_frame *frame)
{
    static const tb_vec4 colors[TB_HOST_KIT_SHAPE_COUNT] = {
        {0.90f, 0.35f, 0.30f, 1}, {0.85f, 0.85f, 0.85f, 1}, {0.30f, 0.70f, 0.95f, 1},
        {0.95f, 0.75f, 0.25f, 1}, {0.55f, 0.85f, 0.40f, 1}, {0.80f, 0.45f, 0.90f, 1},
        {0.95f, 0.55f, 0.20f, 1}};
    const tb_host_kit_shapes *const scene = (const tb_host_kit_shapes *)state;
    const float turn = (float)frame->seconds * 0.6f;

    tb_renderer_draw_mesh(box->renderer, scene->floor,
                          tb_mat4_from_trs(TB_LITERAL(tb_vec3){0, -0.01f, 0}, tb_quat_identity(),
                                           TB_LITERAL(tb_vec3){24, 1, 24}),
                          TB_LITERAL(tb_vec4){0.22f, 0.23f, 0.25f, 1});
    for (int shape = 0; shape < TB_HOST_KIT_SHAPE_COUNT; shape++)
    {
        const float x = ((float)shape - (float)(TB_HOST_KIT_SHAPE_COUNT - 1) * 0.5f) * 1.6f;
        const tb_quat spin =
            tb_quat_mul(tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){0, 1, 0}, turn),
                        tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){1, 0, 0}, 0.4f));
        const tb_mat4 transform =
            tb_mat4_from_trs(TB_LITERAL(tb_vec3){x, 0.75f, 0}, spin, TB_LITERAL(tb_vec3){1, 1, 1});
        tb_renderer_draw_mesh(box->renderer, scene->meshes[shape], transform, colors[shape]);
        tb_debug_box(box->renderer, transform, TB_LITERAL(tb_vec3){0.5f, 0.5f, 0.5f},
                     TB_LITERAL(tb_vec4){1, 1, 1, 0.25f}, 0);
    }
    tb_debug_grid(box->renderer, TB_LITERAL(tb_vec3){0, 0, 0}, 24.0f, 24,
                  TB_LITERAL(tb_vec4){0.35f, 0.36f, 0.4f, 1}, 0);
    tb_debug_axes(box->renderer, tb_mat4_identity(), 1.0f, TB_DEBUG_ON_TOP);
    tb_debug_arrow(box->renderer, TB_LITERAL(tb_vec3){0, 2.5f, 0}, TB_LITERAL(tb_vec3){0, 1.6f, 0},
                   TB_LITERAL(tb_vec4){1, 1, 0.3f, 1}, 0);
}

void tb_host_kit_shapes_destroy(tb_host_kit *box, void *state)
{
    tb_host_kit_shapes *const scene = (tb_host_kit_shapes *)state;

    if (scene == NULL)
    {
        return;
    }
    for (int shape = 0; shape < TB_HOST_KIT_SHAPE_COUNT; shape++)
    {
        tb_mesh_destroy(box->renderer, scene->meshes[shape]);
    }
    tb_mesh_destroy(box->renderer, scene->floor);
    tb_free(scene);
}
