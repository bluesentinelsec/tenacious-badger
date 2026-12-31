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
#include "badger/upscaler.h"
#include "badger/window.h"

#include "badger/test.h"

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

    *opened = TB_LITERAL(yard){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(tb_window_create(opened->system,
                                          TB_TEMPORARY(tb_window_options, .title = "rays",
                                                       .width = 160, .height = 120),
                                          &opened->window, NULL),
                         ==, TB_WINDOW_OK);
    options.window = opened->window;
    options.device = TB_LITERAL(tb_rhi_device_options){.backend = TB_RHI_BACKEND_NULL};
    TB_TEST_REQUIRE_UINT(tb_renderer_create(&options, &opened->renderer, &error), ==, TB_RHI_OK);
    opened->quad = tb_mesh_create(opened->renderer, vertices, 3, indices, 3);
    opened->skinned = tb_skinned_mesh_create(opened->renderer, bent, 3, indices, 3);
    opened->solid = tb_material_create(opened->renderer, &desc);
    desc.alpha_cutoff = 0.5f;
    opened->cut = tb_material_create(opened->renderer, &desc);
    light.kind = TB_LIGHT_DIRECTIONAL;
    light.direction = TB_LITERAL(tb_vec3){0, -1, -1};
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
        TB_TEST_REQUIRE(
            tb_renderer_begin_frame(opened->renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
        for (int thing = 0; thing < things; thing++)
        {
            const tb_mat4 place =
                tb_mat4_from_trs(TB_LITERAL(tb_vec3){(float)thing, 0, -5.0f}, tb_quat_identity(),
                                 TB_LITERAL(tb_vec3){1, 1, 1});
            tb_renderer_draw_mesh_material(opened->renderer, opened->quad, place, opened->solid);
            tb_renderer_draw_mesh_material(opened->renderer, opened->quad, place, opened->cut);
            tb_renderer_draw_skinned(opened->renderer,
                                     TB_TEMPORARY(tb_skinned_draw, .mesh = opened->skinned,
                                                  .transform = place, .joints = &joint,
                                                  .joint_count = 1, .color = {1, 1, 1, 1}));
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

/* The lights past those with a ray each share one, which is traced only where
 * there are any and shadows are asked for. */
TB_TEST(rays, more_lights_than_have_a_ray_each_share_one)
{
    static yard opened;
    tb_light light = TB_LIGHT_INIT;

    open_yard(&opened);
    for (unsigned lamps = 1; lamps < 6u; lamps++)
    {
        TB_TEST_CONTEXT("%u lamps and the sun", lamps);
        TB_TEST_REQUIRE(tb_renderer_add_light(opened.renderer, &light).id != 0);
        ask(&opened, true, false, false, false);
        draw_things(&opened, 1, 2);
        TB_TEST_EXPECT(recorded(&opened, "ray lights") == (lamps > 3u));
        ask(&opened, false, true, false, false);
        draw_things(&opened, 1, 1);
        TB_TEST_EXPECT(!recorded(&opened, "ray lights"));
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

static bool denoiser_available(tb_rhi_device *device, tb_upscaler_error *error)
{
    (void)device;
    (void)error;
    return true;
}

static bool denoiser_create(tb_rhi_device *device, struct tb_log *log, void **state,
                            tb_upscaler_error *error)
{
    (void)device;
    (void)log;
    (void)error;
    *state = NULL;
    return true;
}

static void denoiser_destroy(void *state)
{
    (void)state;
}

static bool denoiser_render_size(void *state, tb_upscaler_mode mode, uint32_t output_width,
                                 uint32_t output_height, uint32_t *width, uint32_t *height)
{
    (void)state;
    (void)mode;
    *width = output_width / 2u;
    *height = output_height / 2u;
    return true;
}

static bool denoiser_denoises(void *state)
{
    (void)state;
    return true;
}

static bool denoiser_given_guides;

static bool denoiser_record(void *state, const tb_upscaler_frame *frame, tb_upscaler_error *error)
{
    (void)state;
    (void)error;
    denoiser_given_guides = frame->noisy && frame->diffuse_albedo.generation != 0 &&
                            frame->specular_albedo.generation != 0 &&
                            frame->normal_roughness.generation != 0;
    return true;
}

/* An upscaler that denoises takes the engine's denoisers' place, and is told
 * what each surface is, only where rays are traced and it is let to. */
TB_TEST(rays, an_upscaler_that_denoises_stands_in_for_the_denoisers)
{
    static const tb_upscaler denoiser = {.name = "denoiser",
                                         .title = "Denoiser",
                                         .version = 1,
                                         .available = denoiser_available,
                                         .create = denoiser_create,
                                         .destroy = denoiser_destroy,
                                         .render_size = denoiser_render_size,
                                         .record = denoiser_record,
                                         .denoises = denoiser_denoises};
    static yard opened;

    open_yard(&opened);
    TB_TEST_REQUIRE(tb_renderer_add_upscaler(opened.renderer, &denoiser));
    for (unsigned asked = 0; asked < 4u; asked++)
    {
        const bool rays = (asked & 1u) != 0;
        const bool let = (asked & 2u) != 0;
        tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
        TB_TEST_CONTEXT("rays %d, let to %d", rays, let);
        quality.upscaler = "denoiser";
        quality.ray_shadows = rays;
        quality.ray_bounce = rays;
        quality.ray_reconstruction = let;
        tb_renderer_set_quality(opened.renderer, &quality);
        denoiser_given_guides = false;
        draw_things(&opened, 2, 3);
        TB_TEST_EXPECT(denoiser_given_guides == (rays && let));
        TB_TEST_EXPECT(recorded(&opened, "upscaler guides") == (rays && let));
        TB_TEST_EXPECT(recorded(&opened, "denoise shadows") == (rays && !let));
        TB_TEST_EXPECT(recorded(&opened, "ray shadows") == rays);
    }
    close_yard(&opened);
}

/* Where an upscaler denoises after glass is drawn, the lit scene is settled over
 * frames for the glass to show, and only while there is glass. */
TB_TEST(rays, what_is_behind_glass_is_settled_before_an_upscaler_denoises)
{
    static const tb_upscaler denoiser = {.name = "denoiser",
                                         .title = "Denoiser",
                                         .version = 1,
                                         .available = denoiser_available,
                                         .create = denoiser_create,
                                         .destroy = denoiser_destroy,
                                         .render_size = denoiser_render_size,
                                         .record = denoiser_record,
                                         .denoises = denoiser_denoises};
    static yard opened;
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;
    tb_material *solid = NULL;
    tb_material *glass = NULL;

    open_yard(&opened);
    TB_TEST_REQUIRE(tb_renderer_add_upscaler(opened.renderer, &denoiser));
    desc.transmission = 1.0f;
    glass = tb_material_create(opened.renderer, &desc);
    solid = opened.solid;
    quality.upscaler = "denoiser";
    quality.ray_shadows = true;
    for (unsigned step = 0; step < 6u; step++)
    {
        const bool seen = step % 3u != 0;
        const bool denoises = step < 3u;
        TB_TEST_CONTEXT("step %u", step);
        quality.ray_reconstruction = denoises;
        tb_renderer_set_quality(opened.renderer, &quality);
        opened.solid = seen ? glass : solid;
        draw_things(&opened, 2, 3);
        TB_TEST_EXPECT(recorded(&opened, "scene behind") == seen);
        TB_TEST_EXPECT(recorded(&opened, "settle behind") == (seen && denoises));
        TB_TEST_EXPECT(recorded(&opened, "ray history") == (seen || !denoises));
        TB_TEST_EXPECT(recorded(&opened, "denoise shadows") == !denoises);
    }
    opened.solid = solid;
    tb_material_destroy(opened.renderer, glass);
    close_yard(&opened);
}
