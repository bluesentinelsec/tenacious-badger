/* The fog as it is seen, on every backend there is and the software renderer: it takes and
 * gives light by how much of it lies before a surface, with its cells or without, before
 * what is solid, what is seen through and the sky; a lamp lights it but where something is
 * in the way; and frames blended show what one alone does. */
#include "badger/fog.h"
#include "badger/light.h"
#include "badger/material.h"
#include "badger/renderer.h"
#include "badger/window.h"
#include "engine_test.h"

#include "golden.h"
#include "tb_test.h"

#include <math.h>

/* The view's height, in meters. */
#define VIEW 4.0f
/* What a level may be off by, of 255: a rounding, and as much of a blend. */
#define NEAR 3
/* The same of what is lit in cells, which frames look at in other places. */
#define NEAR_IN_CELLS 12

static tb_rhi_backend tb_test_backend = TB_RHI_BACKEND_D3D12;

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_mesh *quad;
    tb_material *black;
    tb_log *log;
} screen;

/* What validation warns of fails the case. */
static bool hear(void *context, const tb_log_record *record, const char *text, size_t text_length)
{
    (void)text;
    (void)text_length;
    (void)context;
    if (record->level >= TB_LOG_WARNING)
    {
        TB_TEST_FAIL("validation: %.*s", (int)record->length, record->message);
    }
    return true;
}

static void close_screen(screen *opened)
{
    tb_material_destroy(opened->renderer, opened->black);
    tb_mesh_destroy(opened->renderer, opened->quad);
    tb_renderer_destroy(opened->renderer);
    (void)tb_log_shutdown();
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

/* A frame of the raster mode with nothing in it but its lights, their shadows and fog. */
static void ask(screen *opened, uint32_t fog_slices, uint32_t light_shadows, bool temporal)
{
    tb_renderer_set_quality(opened->renderer, &(tb_renderer_quality){.render_scale = 1.0f,
                                                                     .temporal_aa = temporal,
                                                                     .max_lights = 16,
                                                                     .fog_slices = fog_slices,
                                                                     .light_shadows = light_shadows,
                                                                     .light_shadow_size = 2048});
}

static void open_screen(screen *opened)
{
    static const tb_mesh_vertex vertices[4] = {{{-1, 1, 0}, {0, 0, 1}, {0, 0}},
                                               {{1, 1, 0}, {0, 0, 1}, {1, 0}},
                                               {{-1, -1, 0}, {0, 0, 1}, {0, 1}},
                                               {{1, -1, 0}, {0, 0, 1}, {1, 1}}};
    static const uint32_t indices[6] = {0, 2, 1, 1, 2, 3};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_renderer_options options = {.profile = TB_RENDERER_PROFILE_FULL};
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;

    *opened = (screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    opened->window = golden_window(opened->system, "fog");
    opened->log = tb_engine_test_log("test.fog", hear, NULL);
    options.window = opened->window;
    options.log = opened->log;
    options.device =
        (tb_rhi_device_options){.backend = tb_test_backend,
                                .adapter = tb_test_backend == TB_RHI_BACKEND_D3D12 ||
                                                   tb_test_backend == TB_RHI_BACKEND_D3D11
                                               ? TB_RHI_ADAPTER_SOFTWARE
                                               : TB_RHI_ADAPTER_HIGH_PERFORMANCE,
                                .validation = true};
    if (tb_renderer_create(&options, &opened->renderer, &error) != TB_RHI_OK)
    {
        (void)tb_log_shutdown();
        tb_window_destroy(opened->window);
        tb_window_system_close(opened->system);
        TB_TEST_SKIP("no renderer: %s", error.message);
    }
    opened->quad = tb_mesh_create(opened->renderer, vertices, 4, indices, 6);
    desc.double_sided = true;
    desc.base_color_factor = (tb_vec4){0, 0, 0, 1};
    desc.roughness = 1.0f;
    opened->black = tb_material_create(opened->renderer, &desc);
    tb_renderer_set_ambient(opened->renderer, (tb_vec3){0}, (tb_vec3){0});
    ask(opened, 0, 4, false);
}

static void expect_level(int found, int wanted, int off_by)
{
    TB_TEST_EXPECT_INT(found, >=, wanted - off_by);
    TB_TEST_EXPECT_INT(found, <=, wanted + off_by);
}

/* A wall that gives light of its own, so far from a camera. */
typedef struct wall
{
    float glow;
    float away;
    bool blended;
    bool sky; /* no wall, but a sky as bright */
} wall;

static const uint8_t *finish(screen *opened)
{
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;

    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    pixels = tb_renderer_captured(opened->renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    return pixels;
}

/* The green of the middle of a view of a wall. */
static int see(screen *opened, const tb_camera *from, wall seen)
{
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;
    tb_material *material = NULL;
    const uint8_t *pixels = NULL;
    const float sky = seen.sky ? seen.glow : 0.0f;
    const tb_vec3 at = {from->position.x, from->position.y, from->position.z - seen.away};

    desc.base_color_factor = (tb_vec4){0, 0, 0, 1};
    desc.roughness = 1.0f;
    desc.blended = seen.blended;
    desc.emissive_factor = (tb_vec3){seen.glow, seen.glow, seen.glow};
    material = tb_material_create(opened->renderer, &desc);
    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(tb_renderer_begin_frame(opened->renderer, from, (tb_vec4){sky, sky, sky, 1}));
    if (!seen.sky)
    {
        tb_renderer_draw_mesh_material(
            opened->renderer, opened->quad,
            tb_mat4_mul(tb_mat4_translation(at), tb_mat4_scaling((tb_vec3){40.0f, 40.0f, 1.0f})),
            material);
    }
    pixels = finish(opened);
    tb_material_destroy(opened->renderer, material);
    return pixels[((GOLDEN_HEIGHT / 2u) * GOLDEN_WIDTH + GOLDEN_WIDTH / 2u) * 4u + 1u];
}

/* What is seen of a wall through fog is what is seen without of one as bright as what the
 * fog leaves and gives. */
static void it_takes_and_gives_by_its_thickness_case(void)
{
    static const uint32_t slices[] = {0, 24, 48};
    /* The software renderer takes seconds for each frame, and as many slices again are
     * twice the work of the same code. */
    const size_t cuts = tb_test_backend == TB_RHI_BACKEND_SOFTWARE ? 2u : 3u;
    const tb_fog fogs[] = {
        /* Of no light: it only takes. */
        {.density = 0.1f, .reach = 30.0f},
        /* Of its own light, beginning away from the camera, and going past its reach. */
        {.density = 0.15f, .start = 2.0f, .glow = {0.4f, 0.4f, 0.4f}, .reach = 5.0f},
        /* As thick as this at the camera's height, 3 meters over its own. */
        {.density = 0.5f,
         .height = -1.0f,
         .falloff = 0.5f,
         .glow = {0.2f, 0.2f, 0.2f},
         .reach = 9.0f}};
    const float thick[] = {0.1f * 7.0f, 0.15f * 5.0f, 0.5f * expf(-1.5f) * 7.0f};
    screen opened = {0};
    tb_camera cameras[2] = {tb_camera_orthographic(VIEW), tb_camera_perspective(1.0f)};
    int plain[3][2] = {0}; /* of each fog by each camera, whatever the slices */

    open_screen(&opened);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(fogs) * cuts * 2u; index++)
    {
        const size_t fog = index / 2u % TB_TEST_COUNT_OF(fogs);
        const size_t cut = index / 2u / TB_TEST_COUNT_OF(fogs);
        tb_camera *const camera = &cameras[index % 2u];
        const float left = expf(-thick[fog]);
        const float shown = 0.3f * left + fogs[fog].glow.y * (1.0f - left);
        int *const without = &plain[fog][index % 2u];

        camera->position = (tb_vec3){1.0f, 2.0f, 3.0f};
        TB_TEST_CONTEXT("fog %d, %u slices, camera %d", (int)fog, slices[cut], (int)(index % 2u));
        ask(&opened, slices[cut], 0, false);
        if (cut == 0)
        {
            tb_renderer_set_fog(opened.renderer, NULL);
            *without = see(&opened, camera, (wall){.glow = shown, .away = 7.0f});
            TB_TEST_EXPECT_INT(*without, >, 40);
        }
        tb_renderer_set_fog(opened.renderer, &fogs[fog]);
        expect_level(see(&opened, camera, (wall){.glow = 0.3f, .away = 7.0f}), *without, NEAR);
        expect_level(see(&opened, camera, (wall){.glow = 0.3f, .away = 7.0f, .blended = true}),
                     *without, NEAR);
    }
    close_screen(&opened);
}

/* The sky is behind all the fog there is, as much of it as is asked to be before it. */
static void the_sky_has_its_share_case(void)
{
    tb_fog fog = {.density = 0.1f, .glow = {0.5f, 0.5f, 0.5f}, .reach = 20.0f};
    tb_camera camera = tb_camera_perspective(1.0f);
    screen opened = {0};
    int clear = 0;
    int whole = 0;

    open_screen(&opened);
    camera.position = (tb_vec3){0, 1, 0};
    clear = see(&opened, &camera, (wall){.glow = 0.05f, .sky = true});
    whole = see(&opened, &camera, (wall){.glow = 0.5f, .sky = true});
    for (uint32_t slices = 0; slices <= 24; slices += 24)
    {
        TB_TEST_CONTEXT("%u slices", slices);
        ask(&opened, slices, 0, false);
        fog.over_sky = 1.0f;
        tb_renderer_set_fog(opened.renderer, &fog);
        expect_level(see(&opened, &camera, (wall){.glow = 0.05f, .sky = true}), whole, NEAR);
        fog.over_sky = 0.0f;
        tb_renderer_set_fog(opened.renderer, &fog);
        expect_level(see(&opened, &camera, (wall){.glow = 0.05f, .sky = true}), clear, NEAR);
    }
    close_screen(&opened);
}

/* Draw a lamp to the left in fog, and a plank to the right of it that is as deep as the
 * fog is seen: over and under its shadow there is light, and in it none. */
static const uint8_t *draw_beam(screen *opened, const tb_camera *camera)
{
    const tb_mat4 plank = tb_mat4_mul(
        tb_mat4_translation((tb_vec3){-0.8f, 0, 0}),
        tb_mat4_mul(tb_mat4_rotation(tb_quat_from_axis_angle((tb_vec3){0, 1, 0}, TB_PI * 0.5f)),
                    tb_mat4_scaling((tb_vec3){6.0f, 0.2f, 1.0f})));

    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(tb_renderer_begin_frame(opened->renderer, camera, (tb_vec4){0, 0, 0, 1}));
    tb_renderer_draw_mesh_material(opened->renderer, opened->quad, plank, opened->black);
    return finish(opened);
}

/* The green at a place of the plane that the lamp is in, of a view VIEW high there. */
static int air_at(const uint8_t *pixels, float x, float y)
{
    const float scale = (float)GOLDEN_HEIGHT / VIEW;
    const size_t across = (size_t)((float)GOLDEN_WIDTH * 0.5f + x * scale);
    const size_t down = (size_t)((float)GOLDEN_HEIGHT * 0.5f - y * scale);

    return pixels[(down * GOLDEN_WIDTH + across) * 4u + 1u];
}

static void a_beam_has_a_shadow_in_it_case(void)
{
    const tb_fog fog = {.density = 0.1f, .color = {1, 1, 1}, .over_sky = 1.0f, .reach = 12.0f};
    tb_camera cameras[2] = {tb_camera_orthographic(VIEW),
                            tb_camera_perspective(2.0f * atanf(VIEW * 0.5f / 5.0f))};
    tb_light light = TB_LIGHT_INIT;
    screen opened = {0};
    int steady[2] = {0};

    open_screen(&opened);
    light.kind = TB_LIGHT_POINT;
    light.intensity = 30.0f;
    light.range = 20.0f;
    light.position = (tb_vec3){-1.6f, 0, 0};
    (void)tb_renderer_add_light(opened.renderer, &light);
    tb_renderer_set_fog(opened.renderer, &fog);
    for (int index = 0; index < 2; index++)
    {
        const uint8_t *pixels = NULL;
        int lit = 0;

        cameras[index].position = (tb_vec3){0, 0, 5};
        TB_TEST_CONTEXT("camera %d", index);
        ask(&opened, 24, 0, false);
        lit = air_at(draw_beam(&opened, &cameras[index]), 0.8f, 0.0f);
        TB_TEST_EXPECT_INT(lit, >, 40);
        ask(&opened, 24, 4, false);
        pixels = draw_beam(&opened, &cameras[index]);
        steady[0] = air_at(pixels, 0.8f, 0.0f);
        steady[1] = air_at(pixels, 0.8f, 1.5f);
        TB_TEST_EXPECT_INT(steady[0], <, lit / 3);
        TB_TEST_EXPECT_INT(steady[1], >, steady[0] * 3);
        TB_TEST_EXPECT_INT(air_at(pixels, 0.8f, -1.5f), >, steady[0] * 3);
    }
    /* The software renderer takes a second for each, and is near enough after fewer. */
    const int blended = tb_test_backend == TB_RHI_BACKEND_SOFTWARE ? 10 : 20;
    /* Frames blended, each of another place in the cells, come to the same; and so they do
     * after a cut, when what was kept is of another view. */
    ask(&opened, 24, 4, true);
    for (int cut = 0; cut < 2; cut++)
    {
        const uint8_t *pixels = NULL;

        TB_TEST_CONTEXT("blended, %d cuts", cut);
        tb_renderer_camera_cut(opened.renderer);
        for (int frame = 0; frame < blended; frame++)
        {
            pixels = draw_beam(&opened, &cameras[1]);
        }
        expect_level(air_at(pixels, 0.8f, 0.0f), steady[0], NEAR_IN_CELLS);
        expect_level(air_at(pixels, 0.8f, 1.5f), steady[1], NEAR_IN_CELLS);
    }
    close_screen(&opened);
}

TB_TEST(fog_frame, it_takes_and_gives_by_its_thickness_on_d3d12)
{
    tb_test_backend = TB_RHI_BACKEND_D3D12;
    golden_skip_without_backend(tb_test_backend);
    it_takes_and_gives_by_its_thickness_case();
}

TB_TEST(fog_frame, it_takes_and_gives_by_its_thickness_on_d3d11)
{
    tb_test_backend = TB_RHI_BACKEND_D3D11;
    golden_skip_without_backend(tb_test_backend);
    it_takes_and_gives_by_its_thickness_case();
}

TB_TEST(fog_frame, it_takes_and_gives_by_its_thickness_on_opengl)
{
    tb_test_backend = TB_RHI_BACKEND_OPENGL;
    golden_skip_without_backend(tb_test_backend);
    it_takes_and_gives_by_its_thickness_case();
}

TB_TEST(fog_frame, it_takes_and_gives_by_its_thickness_on_vulkan)
{
    tb_test_backend = TB_RHI_BACKEND_VULKAN;
    golden_skip_without_backend(tb_test_backend);
    it_takes_and_gives_by_its_thickness_case();
}

TB_TEST(fog_frame, it_takes_and_gives_by_its_thickness_on_metal)
{
    tb_test_backend = TB_RHI_BACKEND_METAL;
    golden_skip_without_backend(tb_test_backend);
    it_takes_and_gives_by_its_thickness_case();
}

TB_TEST(fog_frame, it_takes_and_gives_by_its_thickness_on_software)
{
    tb_test_backend = TB_RHI_BACKEND_SOFTWARE;
    it_takes_and_gives_by_its_thickness_case();
}

TB_TEST(fog_frame, the_sky_has_its_share_on_d3d12)
{
    tb_test_backend = TB_RHI_BACKEND_D3D12;
    golden_skip_without_backend(tb_test_backend);
    the_sky_has_its_share_case();
}

TB_TEST(fog_frame, the_sky_has_its_share_on_d3d11)
{
    tb_test_backend = TB_RHI_BACKEND_D3D11;
    golden_skip_without_backend(tb_test_backend);
    the_sky_has_its_share_case();
}

TB_TEST(fog_frame, the_sky_has_its_share_on_opengl)
{
    tb_test_backend = TB_RHI_BACKEND_OPENGL;
    golden_skip_without_backend(tb_test_backend);
    the_sky_has_its_share_case();
}

TB_TEST(fog_frame, the_sky_has_its_share_on_vulkan)
{
    tb_test_backend = TB_RHI_BACKEND_VULKAN;
    golden_skip_without_backend(tb_test_backend);
    the_sky_has_its_share_case();
}

TB_TEST(fog_frame, the_sky_has_its_share_on_metal)
{
    tb_test_backend = TB_RHI_BACKEND_METAL;
    golden_skip_without_backend(tb_test_backend);
    the_sky_has_its_share_case();
}

TB_TEST(fog_frame, the_sky_has_its_share_on_software)
{
    tb_test_backend = TB_RHI_BACKEND_SOFTWARE;
    the_sky_has_its_share_case();
}

TB_TEST(fog_frame, a_beam_has_a_shadow_in_it_on_d3d12)
{
    tb_test_backend = TB_RHI_BACKEND_D3D12;
    golden_skip_without_backend(tb_test_backend);
    a_beam_has_a_shadow_in_it_case();
}

TB_TEST(fog_frame, a_beam_has_a_shadow_in_it_on_d3d11)
{
    tb_test_backend = TB_RHI_BACKEND_D3D11;
    golden_skip_without_backend(tb_test_backend);
    a_beam_has_a_shadow_in_it_case();
}

TB_TEST(fog_frame, a_beam_has_a_shadow_in_it_on_opengl)
{
    tb_test_backend = TB_RHI_BACKEND_OPENGL;
    golden_skip_without_backend(tb_test_backend);
    a_beam_has_a_shadow_in_it_case();
}

TB_TEST(fog_frame, a_beam_has_a_shadow_in_it_on_vulkan)
{
    tb_test_backend = TB_RHI_BACKEND_VULKAN;
    golden_skip_without_backend(tb_test_backend);
    a_beam_has_a_shadow_in_it_case();
}

TB_TEST(fog_frame, a_beam_has_a_shadow_in_it_on_metal)
{
    tb_test_backend = TB_RHI_BACKEND_METAL;
    golden_skip_without_backend(tb_test_backend);
    a_beam_has_a_shadow_in_it_case();
}

TB_TEST(fog_frame, a_beam_has_a_shadow_in_it_on_software)
{
    tb_test_backend = TB_RHI_BACKEND_SOFTWARE;
    a_beam_has_a_shadow_in_it_case();
}
