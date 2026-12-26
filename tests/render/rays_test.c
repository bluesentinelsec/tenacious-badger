/* The hybrid lighting mode's passes on the null backend, which every
 * platform runs: which of them a frame records for the effects asked for,
 * for things that are solid, cut out and skinned, as things come and go and
 * the render size changes. What rays find is tested on D3D12. */
#include "badger/light.h"
#include "badger/material.h"
#include "badger/render_graph.h"
#include "badger/renderer.h"
#include "badger/skinning.h"
#include "badger/str.h"
#include "badger/window.h"

#include "tb_test.h"

#define DUMP_CAPACITY 16384u

typedef struct yard
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_mesh *quad;
    tb_skinned_mesh *skinned;
    tb_material *solid;
    tb_material *cut;
    char dump[DUMP_CAPACITY];
} yard;

static void open_yard(yard *opened)
{
    static const tb_mesh_vertex vertices[3] = {{{0, 1, 0}, {0, 0, 1}, {0, 0}},
                                               {{-1, -1, 0}, {0, 0, 1}, {0, 1}},
                                               {{1, -1, 0}, {0, 0, 1}, {1, 1}}};
    static const tb_skinned_vertex bent[3] = {
        {.position = {0, 1, 0}, .normal = {0, 0, 1}, .weights = {1, 0, 0, 0}},
        {.position = {-1, -1, 0}, .normal = {0, 0, 1}, .weights = {1, 0, 0, 0}},
        {.position = {1, -1, 0}, .normal = {0, 0, 1}, .weights = {1, 0, 0, 0}}};
    static const uint32_t indices[3] = {0, 1, 2};
    tb_renderer_options options = {.profile = TB_RENDERER_PROFILE_FULL};
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;
    tb_light light = TB_LIGHT_INIT;
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    *opened = (yard){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(opened->system,
                         &(tb_window_options){.title = "rays", .width = 160, .height = 120},
                         &opened->window, NULL),
        ==, TB_WINDOW_OK);
    options.window = opened->window;
    options.device = (tb_rhi_device_options){.backend = TB_RHI_BACKEND_NULL};
    TB_TEST_REQUIRE_UINT(tb_renderer_create(&options, &opened->renderer, &error), ==, TB_RHI_OK);
    opened->quad = tb_mesh_create(opened->renderer, vertices, 3, indices, 3);
    opened->skinned = tb_skinned_mesh_create(opened->renderer, bent, 3, indices, 3);
    opened->solid = tb_material_create(opened->renderer, &desc);
    desc.alpha_cutoff = 0.5f;
    opened->cut = tb_material_create(opened->renderer, &desc);
    light.kind = TB_LIGHT_DIRECTIONAL;
    light.direction = (tb_vec3){0, -1, -1};
    TB_TEST_REQUIRE(tb_renderer_add_light(opened->renderer, &light).id != 0);
}

static void close_yard(yard *opened)
{
    tb_material_destroy(opened->renderer, opened->cut);
    tb_material_destroy(opened->renderer, opened->solid);
    tb_skinned_mesh_destroy(opened->renderer, opened->skinned);
    tb_mesh_destroy(opened->renderer, opened->quad);
    tb_renderer_destroy(opened->renderer);
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

static void ask(yard *opened, bool shadows, bool reflections, bool bounce, bool paths)
{
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;

    quality.ray_shadows = shadows;
    quality.ray_reflections = reflections;
    quality.ray_bounce = bounce;
    quality.path_tracing = paths;
    tb_renderer_set_quality(opened->renderer, &quality);
}

/* Draw frames of a number of things of each kind, and keep the last one's
 * passes. */
static void draw_things(yard *opened, int things, int frames)
{
    const tb_camera camera = tb_camera_perspective(1.0f);
    const tb_mat4 joint = tb_mat4_identity();

    for (int frame = 0; frame < frames; frame++)
    {
        TB_TEST_REQUIRE(tb_renderer_begin_frame(opened->renderer, &camera, (tb_vec4){0, 0, 0, 1}));
        for (int thing = 0; thing < things; thing++)
        {
            const tb_mat4 place = tb_mat4_from_trs((tb_vec3){(float)thing, 0, -5.0f},
                                                   tb_quat_identity(), (tb_vec3){1, 1, 1});
            tb_renderer_draw_mesh_material(opened->renderer, opened->quad, place, opened->solid);
            tb_renderer_draw_mesh_material(opened->renderer, opened->quad, place, opened->cut);
            tb_renderer_draw_skinned(opened->renderer, &(tb_skinned_draw){.mesh = opened->skinned,
                                                                          .transform = place,
                                                                          .joints = &joint,
                                                                          .joint_count = 1,
                                                                          .color = {1, 1, 1, 1}});
        }
        TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    }
    (void)tb_render_graph_dump(tb_renderer_graph(opened->renderer), opened->dump,
                               sizeof(opened->dump));
}

static bool recorded(const yard *opened, const char *pass)
{
    return tb_str_find(opened->dump, 0, TB_STR_END, pass) != TB_STR_NOT_FOUND;
}

/* Each effect has its passes, and only where it is asked for; traced
 * shadows take the shadow map's place, whether or not paths are followed. */
TB_TEST(rays, a_frame_records_the_effects_asked_for)
{
    static yard opened;

    open_yard(&opened);
    for (unsigned effects = 0; effects < 16u; effects++)
    {
        const bool shadows = (effects & 1u) != 0;
        const bool reflections = (effects & 2u) != 0;
        const bool bounce = (effects & 4u) != 0;
        TB_TEST_CONTEXT("effects %u", effects);
        ask(&opened, shadows, reflections, bounce, (effects & 8u) != 0);
        draw_things(&opened, 2, 3);
        TB_TEST_EXPECT(recorded(&opened, "ray scene") == ((effects & 7u) != 0));
        TB_TEST_EXPECT(recorded(&opened, "ray shadows") == shadows);
        TB_TEST_EXPECT(recorded(&opened, "ray reflections") == reflections);
        TB_TEST_EXPECT(recorded(&opened, "ray bounce") == bounce);
        TB_TEST_EXPECT(recorded(&opened, "sun shadows") != shadows);
    }
    close_yard(&opened);
}

/* Rays go on as the scene empties and grows, the render size changes,
 * and skinning goes to the CPU and back. */
TB_TEST(rays, go_on_as_the_scene_and_the_render_size_change)
{
    static const int counts[] = {1, 0, 3, 90, 2};
    tb_renderer_quality quality = {0};
    static yard opened;

    open_yard(&opened);
    ask(&opened, true, true, true, false);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(counts); index++)
    {
        TB_TEST_CONTEXT("%d things", counts[index]);
        tb_renderer_force_cpu_skinning(opened.renderer, (index & 1u) != 0);
        draw_things(&opened, counts[index], 3);
        TB_TEST_EXPECT(recorded(&opened, "ray scene") == (counts[index] != 0));
        tb_renderer_quality_of(opened.renderer, &quality);
        quality.render_scale = (index & 1u) != 0 ? 1.0f : 0.5f;
        tb_renderer_set_quality(opened.renderer, &quality);
    }
    close_yard(&opened);
}
