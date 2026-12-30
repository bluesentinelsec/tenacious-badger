/* The raster lighting mode, on every backend: a light of intensity 1 lights a white,
 * matte surface facing it to 1, a point light at a meter as a directional light does, and
 * nothing past its range or outside its cone; the ambient light is the sky's; and a scene
 * of materials under every kind of light matches its golden image. */
#include "badger/canvas.h"
#include "badger/light.h"
#include "badger/log.h"
#include "badger/material.h"
#include "badger/memory.h"
#include "badger/picture.h"
#include "badger/skinning.h"
#include "badger/sky.h"
#include "badger/window.h"
#include "engine_test.h"

#include "badger/test.h"
#include "display_color.h"
#include "golden.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_mesh *quad;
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

/* A quad from -1 to 1 in X and Y, facing +Z. */
static tb_mesh *make_quad(tb_renderer *renderer)
{
    static const tb_mesh_vertex vertices[4] = {{{-1, 1, 0}, {0, 0, 1}, {0, 0}},
                                               {{1, 1, 0}, {0, 0, 1}, {1, 0}},
                                               {{-1, -1, 0}, {0, 0, 1}, {0, 1}},
                                               {{1, -1, 0}, {0, 0, 1}, {1, 1}}};
    static const uint32_t indices[6] = {0, 2, 1, 1, 2, 3};

    return tb_mesh_create(renderer, vertices, 4, indices, 6);
}

/* A window and a renderer on it of a profile, or a skipped case where
 * there is none. */
static void open_screen_with(screen *opened, tb_renderer_profile profile)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_renderer_options options = {0};
    tb_rhi_device_info info = TB_ZERO;

    *opened = TB_LITERAL(screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    opened->window = golden_window(opened->system, "lighting");
    opened->log = tb_engine_test_log("test.lighting", hear, NULL);
    options.window = opened->window;
    options.log = opened->log;
    options.device = TB_LITERAL(tb_rhi_device_options){
        .backend = golden_backend(), .adapter = golden_adapter(), .validation = true};
    options.profile = profile;
    if (tb_renderer_create(&options, &opened->renderer, &error) != TB_RHI_OK)
    {
        (void)tb_log_shutdown();
        tb_window_destroy(opened->window);
        tb_window_system_close(opened->system);
        TB_TEST_SKIP("no renderer: %s", error.message);
    }
    tb_renderer_set_quality(opened->renderer,
                            TB_TEMPORARY(tb_renderer_quality, .render_scale = 1.0f,
                                         .temporal_aa = false, .max_lights = 256,
                                         .reflections = true));
    tb_rhi_device_info_of(tb_renderer_device(opened->renderer), &info);
    if ((info.features & TB_RHI_FEATURE_HEAP_INDICES) == 0)
    {
        tb_renderer_destroy(opened->renderer);
        (void)tb_log_shutdown();
        tb_window_destroy(opened->window);
        tb_window_system_close(opened->system);
        TB_TEST_SKIP("no bindless resources on this device, so no raster lighting mode");
    }
    opened->quad = make_quad(opened->renderer);
}

/* The full path at the output's resolution, without temporal
 * anti-aliasing, so that each pixel is the scene where the camera puts it:
 * WARP would take the low profile by itself. */
static void open_screen(screen *opened)
{
    open_screen_with(opened, TB_RENDERER_PROFILE_FULL);
}

/* Ask for temporal anti-aliasing at a render scale, without the effects that would
 * change what it smooths. */
static void ask_temporal(screen *opened, float render_scale)
{
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;

    quality.render_scale = render_scale;
    quality.shadow_size = 0;
    quality.occlusion_slices = 0;
    quality.reflection_steps = 0;
    quality.seen_through_steps = 0;
    tb_renderer_set_quality(opened->renderer, &quality);
}

static void close_screen(screen *opened)
{
    tb_mesh_destroy(opened->renderer, opened->quad);
    tb_renderer_destroy(opened->renderer);
    (void)tb_log_shutdown();
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

/* The middle pixel of a frame of a white quad facing the camera, which
 * looks down -Z, as 0xRRGGBB. */
static uint32_t middle_of_white_quad(screen *opened)
{
    const tb_camera camera = tb_camera_orthographic(4.0f);
    const uint8_t *pixels = NULL;
    const uint8_t *bgra = NULL;
    uint32_t width = 0;
    uint32_t height = 0;

    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(
        tb_renderer_begin_frame(opened->renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    tb_renderer_draw_mesh(opened->renderer, opened->quad, tb_mat4_identity(),
                          TB_LITERAL(tb_vec4){1, 1, 1, 1});
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    pixels = tb_renderer_captured(opened->renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    bgra = &pixels[((size_t)(height / 2u) * width + width / 2u) * 4u];
    return (uint32_t)bgra[2] << 16 | (uint32_t)bgra[1] << 8 | (uint32_t)bgra[0];
}

/* Whether two 0xRRGGBB colors are the same, each channel within a
 * tolerance. */
static bool near_color(uint32_t actual, uint32_t expected, int tolerance)
{
    for (int shift = 0; shift < 24; shift += 8)
    {
        const int a = (int)((actual >> shift) & 0xFFu);
        const int e = (int)((expected >> shift) & 0xFFu);
        if (abs(a - e) > tolerance)
        {
            return false;
        }
    }
    return true;
}

/* A white, matte surface facing a light, looked at straight on, reflects
 * the light's intensity, plus the specular of a rough dielectric: GGX's
 * distribution 1/pi times Smith's visibility 1/4 times a Fresnel of 0.04
 * at normal incidence, times pi, about 0.01. */
#define FACING_LIGHT 1.01f

/* Directional, point and spot lights in the units light.h gives: each
 * lights the quad to 1 where it should, and to nothing past a point
 * light's range or outside a spot's cone. The ambient light is off. */
static void lights_light_a_white_surface_as_their_units_say_case(void)
{
    screen opened = {0};
    tb_light light = TB_LIGHT_INIT;
    tb_light_id id = {0};
    uint32_t color = 0;

    open_screen(&opened);
    tb_renderer_set_ambient(opened.renderer, TB_LITERAL(tb_vec3){0, 0, 0},
                            TB_LITERAL(tb_vec3){0, 0, 0});
    light.kind = TB_LIGHT_DIRECTIONAL;
    light.direction = TB_LITERAL(tb_vec3){0, 0, -1};
    id = tb_renderer_add_light(opened.renderer, &light);
    TB_TEST_REQUIRE(id.id != 0);
    color = middle_of_white_quad(&opened);
    TB_TEST_CONTEXT("directional: %06X", (unsigned)color);
    TB_TEST_EXPECT(near_color(color, display_rgb(FACING_LIGHT, FACING_LIGHT, FACING_LIGHT), 2));

    /* A point light of intensity 4 at 2 meters: 4 over 2 squared. */
    light = TB_LITERAL(tb_light) TB_LIGHT_INIT;
    light.position = TB_LITERAL(tb_vec3){0, 0, 2};
    light.intensity = 4.0f;
    light.range = 100.0f;
    TB_TEST_REQUIRE(tb_renderer_set_light(opened.renderer, id, &light));
    color = middle_of_white_quad(&opened);
    TB_TEST_CONTEXT("point: %06X", (unsigned)color);
    TB_TEST_EXPECT(near_color(color, display_rgb(FACING_LIGHT, FACING_LIGHT, FACING_LIGHT), 2));
    light.range = 1.5f;
    TB_TEST_REQUIRE(tb_renderer_set_light(opened.renderer, id, &light));
    TB_TEST_CONTEXT("point out of range");
    TB_TEST_EXPECT_HEX(middle_of_white_quad(&opened), ==, 0u);

    /* A spot light the same: lit on its axis, dark off its cone. */
    light.kind = TB_LIGHT_SPOT;
    light.range = 100.0f;
    light.direction = TB_LITERAL(tb_vec3){0, 0, -1};
    TB_TEST_REQUIRE(tb_renderer_set_light(opened.renderer, id, &light));
    color = middle_of_white_quad(&opened);
    TB_TEST_CONTEXT("spot: %06X", (unsigned)color);
    TB_TEST_EXPECT(near_color(color, display_rgb(FACING_LIGHT, FACING_LIGHT, FACING_LIGHT), 2));
    light.direction = TB_LITERAL(tb_vec3){0, 1, -1};
    TB_TEST_REQUIRE(tb_renderer_set_light(opened.renderer, id, &light));
    TB_TEST_CONTEXT("spot pointing away");
    TB_TEST_EXPECT_HEX(middle_of_white_quad(&opened), ==, 0u);
    close_screen(&opened);
}

TB_TEST(lighting_frame, lights_light_a_white_surface_as_their_units_say_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, lights_light_a_white_surface_as_their_units_say_case);
}

TB_TEST(lighting_frame, lights_light_a_white_surface_as_their_units_say_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, lights_light_a_white_surface_as_their_units_say_case);
}

TB_TEST(lighting_frame, lights_light_a_white_surface_as_their_units_say_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, lights_light_a_white_surface_as_their_units_say_case);
}

TB_TEST(lighting_frame, lights_light_a_white_surface_as_their_units_say_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, lights_light_a_white_surface_as_their_units_say_case);
}

TB_TEST(lighting_frame, lights_light_a_white_surface_as_their_units_say_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, lights_light_a_white_surface_as_their_units_say_case);
}

TB_TEST(lighting_frame, lights_light_a_white_surface_as_their_units_say_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, lights_light_a_white_surface_as_their_units_say_case);
}

/* With a light of no intensity, the ambient light alone: a surface facing
 * the horizon takes half of the sky's and half of the ground's, plus a
 * little reflection of the horizon (0.4 of the environment BRDF's 0.016
 * for a rough dielectric seen straight on). */
static void a_surface_facing_the_horizon_takes_half_of_sky_and_ground_case(void)
{
    screen opened = {0};
    tb_light light = TB_LIGHT_INIT;
    const float expected = 0.4f + 0.4f * 0.016f;
    uint32_t color = 0;

    open_screen(&opened);
    light.intensity = 0.0f;
    TB_TEST_REQUIRE(tb_renderer_add_light(opened.renderer, &light).id != 0);
    tb_renderer_set_ambient(opened.renderer, TB_LITERAL(tb_vec3){0.6f, 0.6f, 0.6f},
                            TB_LITERAL(tb_vec3){0.2f, 0.2f, 0.2f});
    color = middle_of_white_quad(&opened);
    TB_TEST_CONTEXT("ambient: %06X", (unsigned)color);
    TB_TEST_EXPECT(near_color(color, display_rgb(expected, expected, expected), 2));
    close_screen(&opened);
}

TB_TEST(lighting_frame, a_surface_facing_the_horizon_takes_half_of_sky_and_ground_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12,
                   a_surface_facing_the_horizon_takes_half_of_sky_and_ground_case);
}

TB_TEST(lighting_frame, a_surface_facing_the_horizon_takes_half_of_sky_and_ground_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11,
                   a_surface_facing_the_horizon_takes_half_of_sky_and_ground_case);
}

TB_TEST(lighting_frame, a_surface_facing_the_horizon_takes_half_of_sky_and_ground_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL,
                   a_surface_facing_the_horizon_takes_half_of_sky_and_ground_case);
}

TB_TEST(lighting_frame, a_surface_facing_the_horizon_takes_half_of_sky_and_ground_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN,
                   a_surface_facing_the_horizon_takes_half_of_sky_and_ground_case);
}

TB_TEST(lighting_frame, a_surface_facing_the_horizon_takes_half_of_sky_and_ground_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL,
                   a_surface_facing_the_horizon_takes_half_of_sky_and_ground_case);
}

TB_TEST(lighting_frame, a_surface_facing_the_horizon_takes_half_of_sky_and_ground_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE,
                   a_surface_facing_the_horizon_takes_half_of_sky_and_ground_case);
}

/* The middle of an empty frame cleared to a gray, as its green is shown. */
static uint32_t shown_of_gray(screen *opened, float gray)
{
    const tb_camera camera = tb_camera_orthographic(4.0f);
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;

    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(tb_renderer_begin_frame(opened->renderer, &camera,
                                            TB_LITERAL(tb_vec4){gray, gray, gray, 1}));
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    pixels = tb_renderer_captured(opened->renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    return pixels[((size_t)(height / 2u) * width + width / 2u) * 4u + 1u];
}

static void expect_gray(screen *opened, float cleared, float shown)
{
    const uint32_t expected = display_rgb(shown, shown, shown) & 0xFFu;
    const uint32_t actual = shown_of_gray(opened, cleared);

    TB_TEST_CONTEXT("%.3f shown as %u, not %u", (double)cleared, actual, expected);
    TB_TEST_EXPECT(abs((int)actual - (int)expected) <= 2);
}

/* A stop is twice the light. An automatic exposure shows a bright scene and a dark one
 * alike, as a middle gray, as far as its limits let it. It follows a change by the
 * clock, and a cut at once. */
static void an_exposure_brings_the_scene_to_a_middle_gray_case(void)
{
    screen opened = {0};
    tb_renderer_exposure exposure = TB_RENDERER_EXPOSURE_INIT;
    tb_renderer_exposure kept = {0};

    open_screen(&opened);
    expect_gray(&opened, 0.2f, 0.2f);
    exposure.stops = 1.0f;
    tb_renderer_set_exposure(opened.renderer, &exposure);
    tb_renderer_exposure_of(opened.renderer, &kept);
    TB_TEST_EXPECT_FLOAT(kept.stops, ==, 1.0f);
    expect_gray(&opened, 0.2f, 0.4f);
    /* A clear wanted as it is on the screen is, whatever the stops. */
    const float wanted =
        tb_renderer_display_clear(opened.renderer, TB_LITERAL(tb_vec4){0.5f, 0, 0, 1}).x;
    TB_TEST_EXPECT(abs((int)shown_of_gray(&opened, wanted) - 128) <= 1);

    exposure.stops = 0.0f;
    exposure.automatic = true;
    exposure.to_bright = 0.0f;
    exposure.to_dark = 0.0f;
    tb_renderer_set_exposure(opened.renderer, &exposure);
    expect_gray(&opened, 0.5f, 0.18f);
    expect_gray(&opened, 0.06f, 0.18f);
    expect_gray(&opened, 0.01f, 0.04f);
    expect_gray(&opened, 2.0f, 0.5f);
    exposure.stops = 1.0f;
    tb_renderer_set_exposure(opened.renderer, &exposure);
    expect_gray(&opened, 0.5f, 0.36f);

    exposure.stops = 0.0f;
    exposure.to_dark = 1e-6f;
    tb_renderer_set_exposure(opened.renderer, &exposure);
    tb_renderer_camera_cut(opened.renderer);
    expect_gray(&opened, 0.36f, 0.18f);
    expect_gray(&opened, 0.09f, 0.045f);
    expect_gray(&opened, 0.5f, 0.18f);
    tb_renderer_camera_cut(opened.renderer);
    expect_gray(&opened, 0.09f, 0.18f);
    /* A program that draws at a pace of its own says how long a frame is. */
    tb_renderer_set_frame_seconds(opened.renderer, 1e8f);
    expect_gray(&opened, 0.06f, 0.18f);
    tb_renderer_set_frame_seconds(opened.renderer, 0.0f);

    tb_renderer_set_exposure(opened.renderer, NULL);
    expect_gray(&opened, 0.36f, 0.36f);
    close_screen(&opened);
}

TB_TEST(lighting_frame, an_exposure_brings_the_scene_to_a_middle_gray_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, an_exposure_brings_the_scene_to_a_middle_gray_case);
}

TB_TEST(lighting_frame, an_exposure_brings_the_scene_to_a_middle_gray_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, an_exposure_brings_the_scene_to_a_middle_gray_case);
}

TB_TEST(lighting_frame, an_exposure_brings_the_scene_to_a_middle_gray_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, an_exposure_brings_the_scene_to_a_middle_gray_case);
}

TB_TEST(lighting_frame, an_exposure_brings_the_scene_to_a_middle_gray_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, an_exposure_brings_the_scene_to_a_middle_gray_case);
}

TB_TEST(lighting_frame, an_exposure_brings_the_scene_to_a_middle_gray_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, an_exposure_brings_the_scene_to_a_middle_gray_case);
}

TB_TEST(lighting_frame, an_exposure_brings_the_scene_to_a_middle_gray_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, an_exposure_brings_the_scene_to_a_middle_gray_case);
}

/* The middle pixel of a gray quad facing the camera, with a block standing on it
 * from `beside` meters to its right, or none where that is 0, as the quality has
 * it. */
static uint32_t middle_beside_block(screen *opened, tb_mesh *cube, float beside, uint32_t slices)
{
    const tb_camera camera = tb_camera_orthographic(4.0f);
    const tb_mat4 block =
        tb_mat4_mul(tb_mat4_translation(TB_LITERAL(tb_vec3){beside + 0.5f, 0.0f, 0.2f}),
                    tb_mat4_scaling(TB_LITERAL(tb_vec3){1.0f, 2.0f, 0.4f}));
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    const uint8_t *pixels = NULL;
    const uint8_t *bgra = NULL;
    uint32_t width = 0;
    uint32_t height = 0;

    quality.render_scale = 1.0f;
    quality.temporal_aa = false;
    quality.occlusion_slices = slices;
    quality.occlusion_steps = 8;
    tb_renderer_set_quality(opened->renderer, &quality);
    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(
        tb_renderer_begin_frame(opened->renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    tb_renderer_draw_mesh(opened->renderer, opened->quad, tb_mat4_identity(),
                          TB_LITERAL(tb_vec4){0.2f, 0.2f, 0.2f, 1});
    if (beside > 0.0f)
    {
        tb_renderer_draw_mesh(opened->renderer, cube, block,
                              TB_LITERAL(tb_vec4){0.2f, 0.2f, 0.2f, 1});
    }
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    pixels = tb_renderer_captured(opened->renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    bgra = &pixels[((size_t)(height / 2u) * width + width / 2u) * 4u];
    return (uint32_t)bgra[1];
}

/* An open surface is as light with ambient occlusion as without. Beside a block it
 * is darker, the more so the nearer, but not dark, as half of the sky is open; and
 * past the radius the block is nothing to it. */
static void ambient_occlusion_darkens_what_a_block_stands_beside_case(void)
{
    screen opened = {0};
    tb_light light = TB_LIGHT_INIT;
    tb_mesh *cube = NULL;
    uint32_t open = 0;
    uint32_t near = 0;
    uint32_t farther = 0;

    open_screen(&opened);
    cube = tb_mesh_create_shape(opened.renderer, TB_MESH_CUBE, 0);
    light.intensity = 0.0f;
    TB_TEST_REQUIRE(tb_renderer_add_light(opened.renderer, &light).id != 0);
    tb_renderer_set_ambient(opened.renderer, TB_LITERAL(tb_vec3){1, 1, 1},
                            TB_LITERAL(tb_vec3){1, 1, 1});
    open = middle_beside_block(&opened, cube, 0.0f, 0);
    TB_TEST_EXPECT_UINT(middle_beside_block(&opened, cube, 0.1f, 0), ==, open);
    TB_TEST_EXPECT_UINT(middle_beside_block(&opened, cube, 0.0f, 4), ==, open);
    near = middle_beside_block(&opened, cube, 0.1f, 4);
    farther = middle_beside_block(&opened, cube, 0.4f, 4);
    TB_TEST_CONTEXT("open %u, near %u, farther %u", open, near, farther);
    TB_TEST_EXPECT_UINT(near, <, farther);
    TB_TEST_EXPECT_UINT(farther, <, open);
    TB_TEST_EXPECT_UINT(near, <, open * 9 / 10);
    TB_TEST_EXPECT_UINT(near, >, open / 2);
    TB_TEST_EXPECT_UINT(middle_beside_block(&opened, cube, 1.1f, 4), ==, open);
    tb_mesh_destroy(opened.renderer, cube);
    close_screen(&opened);
}

TB_TEST(lighting_frame, ambient_occlusion_darkens_what_a_block_stands_beside_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, ambient_occlusion_darkens_what_a_block_stands_beside_case);
}

TB_TEST(lighting_frame, ambient_occlusion_darkens_what_a_block_stands_beside_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, ambient_occlusion_darkens_what_a_block_stands_beside_case);
}

TB_TEST(lighting_frame, ambient_occlusion_darkens_what_a_block_stands_beside_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL,
                   ambient_occlusion_darkens_what_a_block_stands_beside_case);
}

TB_TEST(lighting_frame, ambient_occlusion_darkens_what_a_block_stands_beside_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN,
                   ambient_occlusion_darkens_what_a_block_stands_beside_case);
}

TB_TEST(lighting_frame, ambient_occlusion_darkens_what_a_block_stands_beside_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, ambient_occlusion_darkens_what_a_block_stands_beside_case);
}

TB_TEST(lighting_frame, ambient_occlusion_darkens_what_a_block_stands_beside_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE,
                   ambient_occlusion_darkens_what_a_block_stands_beside_case);
}

/* A mirror in the middle of the view, turned to look along X, and a red panel that
 * faces it. */
typedef struct mirror_scene
{
    tb_material *mirror;
    tb_material *red;
    bool blended; /* the mirror is drawn with what is seen through */
} mirror_scene;

/* The middle pixel, of the mirror, with the panel at a place, by so many steps for a solid
 * mirror, and none for the other kind. */
static uint32_t middle_of_mirror(screen *opened, const mirror_scene *scene, tb_vec3 panel,
                                 uint32_t steps)
{
    const tb_camera camera = tb_camera_orthographic(4.0f);
    const tb_vec3 up = {0, 1, 0};
    const tb_vec3 size = {0.4f, 0.4f, 0.4f};
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    const uint8_t *pixels = NULL;
    const uint8_t *bgra = NULL;
    uint32_t width = 0;
    uint32_t height = 0;

    quality.render_scale = 1.0f;
    quality.temporal_aa = false;
    quality.occlusion_slices = 0;
    quality.reflection_steps = scene->blended ? 0u : steps;
    quality.seen_through_steps = scene->blended ? steps : 0u;
    tb_renderer_set_quality(opened->renderer, &quality);
    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(
        tb_renderer_begin_frame(opened->renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    tb_renderer_draw_mesh_material(
        opened->renderer, opened->quad,
        tb_mat4_from_trs(TB_LITERAL(tb_vec3){0}, tb_quat_from_axis_angle(up, TB_PI / 4.0f), size),
        scene->mirror);
    tb_renderer_draw_mesh_material(
        opened->renderer, opened->quad,
        tb_mat4_from_trs(panel, tb_quat_from_axis_angle(up, -TB_PI / 4.0f), size), scene->red);
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    pixels = tb_renderer_captured(opened->renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    bgra = &pixels[((size_t)(height / 2u) * width + width / 2u) * 4u];
    return (uint32_t)bgra[2] << 16 | (uint32_t)bgra[1] << 8 | (uint32_t)bgra[0];
}

/* The mirror shows the panel in its way, solid or drawn with what is seen through.
 * Without the steps, with the panel out of the ray's way behind it, or off the screen,
 * it shows the ambient light. */
static void mirror_shows_the_screen(bool blended)
{
    const uint32_t red = display_rgb(0.8f, 0.0f, 0.0f);
    const uint32_t ambient = display_rgb(0.0f, 0.0f, 0.5f);
    screen opened = {0};
    mirror_scene scene = {0};
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;
    tb_light light = TB_LIGHT_INIT;
    uint32_t color = 0;

    open_screen(&opened);
    light.intensity = 0.0f;
    TB_TEST_REQUIRE(tb_renderer_add_light(opened.renderer, &light).id != 0);
    tb_renderer_set_ambient(opened.renderer, TB_LITERAL(tb_vec3){0, 0, 0.5f},
                            TB_LITERAL(tb_vec3){0, 0, 0.5f});
    desc.metallic = 1.0f;
    desc.roughness = 0.0f;
    desc.blended = blended;
    scene.blended = blended;
    scene.mirror = tb_material_create(opened.renderer, &desc);
    desc = TB_LITERAL(tb_material_desc) TB_MATERIAL_DESC_INIT;
    desc.unlit = true;
    desc.base_color_factor = TB_LITERAL(tb_vec4){0.8f, 0.0f, 0.0f, 1.0f};
    scene.red = tb_material_create(opened.renderer, &desc);
    color = middle_of_mirror(&opened, &scene, TB_LITERAL(tb_vec3){1.0f, 0, 0}, 24);
    TB_TEST_CONTEXT("panel in the way: %06X, not %06X", (unsigned)color, (unsigned)red);
    TB_TEST_EXPECT(near_color(color, red, 6));
    color = middle_of_mirror(&opened, &scene, TB_LITERAL(tb_vec3){1.0f, 0, 0}, 0);
    TB_TEST_CONTEXT("no steps: %06X, not %06X", (unsigned)color, (unsigned)ambient);
    TB_TEST_EXPECT(near_color(color, ambient, 6));
    TB_TEST_CONTEXT("panel behind the ray, or off the screen");
    TB_TEST_EXPECT_HEX(middle_of_mirror(&opened, &scene, TB_LITERAL(tb_vec3){1.0f, 0, -2.0f}, 24),
                       ==, color);
    TB_TEST_EXPECT_HEX(middle_of_mirror(&opened, &scene, TB_LITERAL(tb_vec3){20.0f, 0, 0}, 24), ==,
                       color);
    tb_material_destroy(opened.renderer, scene.mirror);
    tb_material_destroy(opened.renderer, scene.red);
    close_screen(&opened);
}

static void a_mirror_shows_what_is_on_the_screen_case(void)
{
    mirror_shows_the_screen(false);
    mirror_shows_the_screen(true);
}

TB_TEST(lighting_frame, a_mirror_shows_what_is_on_the_screen_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, a_mirror_shows_what_is_on_the_screen_case);
}

TB_TEST(lighting_frame, a_mirror_shows_what_is_on_the_screen_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, a_mirror_shows_what_is_on_the_screen_case);
}

TB_TEST(lighting_frame, a_mirror_shows_what_is_on_the_screen_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, a_mirror_shows_what_is_on_the_screen_case);
}

TB_TEST(lighting_frame, a_mirror_shows_what_is_on_the_screen_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, a_mirror_shows_what_is_on_the_screen_case);
}

TB_TEST(lighting_frame, a_mirror_shows_what_is_on_the_screen_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, a_mirror_shows_what_is_on_the_screen_case);
}

TB_TEST(lighting_frame, a_mirror_shows_what_is_on_the_screen_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, a_mirror_shows_what_is_on_the_screen_case);
}

/* ---------------------------------------------------------------------------
 * The golden image.
 * ------------------------------------------------------------------------- */

/* The scene of the golden image: a checkered floor and three spheres (red
 * and rough, gold metal, white and glossy) under a procedural sky, lit by
 * its sun, a blue point light and an orange spot; an unlit cube; and axes
 * at the origin, partly hidden by the floor. */
typedef struct golden_scene
{
    tb_mesh *plane;
    tb_mesh *sphere;
    tb_mesh *cube;
    tb_texture *checker;
    tb_material *floor;
    tb_material *spheres[3];
} golden_scene;

static void golden_scene_create(screen *opened, golden_scene *scene)
{
    static const tb_vec4 colors[3] = {
        {0.8f, 0.1f, 0.08f, 1}, {1.0f, 0.78f, 0.34f, 1}, {1, 1, 1, 1}};
    static const float roughness[3] = {0.7f, 0.3f, 0.15f};
    static const float metallic[3] = {0.0f, 1.0f, 0.0f};
    uint8_t pixels[64 * 64 * 4] = {0};
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;
    tb_light light = TB_LIGHT_INIT;
    tb_sky sky = TB_SKY_PROCEDURAL_INIT;

    scene->plane = tb_mesh_create_shape(opened->renderer, TB_MESH_PLANE, 0);
    scene->sphere = tb_mesh_create_shape(opened->renderer, TB_MESH_SPHERE, 24);
    scene->cube = tb_mesh_create_shape(opened->renderer, TB_MESH_CUBE, 0);
    tb_image_fill_checkerboard(pixels, sizeof(pixels), 64, 64, 8,
                               TB_LITERAL(tb_vec4){0.8f, 0.8f, 0.8f, 1},
                               TB_LITERAL(tb_vec4){0.35f, 0.35f, 0.35f, 1});
    scene->checker = tb_texture_create(opened->renderer,
                                       TB_TEMPORARY(tb_texture_desc, .width = 64, .height = 64),
                                       pixels, sizeof(pixels));
    desc.base_color = scene->checker;
    desc.roughness = 0.8f;
    desc.uv_scale = TB_LITERAL(tb_vec2){4, 4};
    scene->floor = tb_material_create(opened->renderer, &desc);
    for (int index = 0; index < 3; index++)
    {
        desc = TB_LITERAL(tb_material_desc) TB_MATERIAL_DESC_INIT;
        desc.base_color_factor = colors[index];
        desc.roughness = roughness[index];
        desc.metallic = metallic[index];
        scene->spheres[index] = tb_material_create(opened->renderer, &desc);
    }
    tb_renderer_set_sky(opened->renderer, &sky);
    light.kind = TB_LIGHT_DIRECTIONAL;
    light.direction = tb_vec3_negate(sky.sun_direction);
    light.color = sky.sun_color;
    light.intensity = 1.2f;
    TB_TEST_REQUIRE(tb_renderer_add_light(opened->renderer, &light).id != 0);
    light = TB_LITERAL(tb_light) TB_LIGHT_INIT;
    light.position = TB_LITERAL(tb_vec3){-1.6f, 0.8f, 0.9f};
    light.color = TB_LITERAL(tb_vec3){0.3f, 0.5f, 1.0f};
    light.intensity = 2.0f;
    light.range = 4.0f;
    TB_TEST_REQUIRE(tb_renderer_add_light(opened->renderer, &light).id != 0);
    light = TB_LITERAL(tb_light) TB_LIGHT_INIT;
    light.kind = TB_LIGHT_SPOT;
    light.position = TB_LITERAL(tb_vec3){2.5f, 3.0f, 1.5f};
    light.direction = tb_vec3_sub(TB_LITERAL(tb_vec3){1.2f, 0.0f, 0.0f}, light.position);
    light.color = TB_LITERAL(tb_vec3){1.0f, 0.6f, 0.2f};
    light.intensity = 25.0f;
    light.inner_angle = 0.2f;
    light.outer_angle = 0.35f;
    TB_TEST_REQUIRE(tb_renderer_add_light(opened->renderer, &light).id != 0);
}

static void golden_scene_draw(screen *opened, const golden_scene *scene)
{
    tb_camera camera = tb_camera_perspective(tb_radians(60.0f));

    TB_TEST_REQUIRE(tb_camera_look_at(&camera, TB_LITERAL(tb_vec3){0, 1.6f, 4.5f},
                                      TB_LITERAL(tb_vec3){0, 0.4f, 0}));
    TB_TEST_REQUIRE(
        tb_renderer_begin_frame(opened->renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    tb_renderer_draw_mesh_material(opened->renderer, scene->plane,
                                   tb_mat4_scaling(TB_LITERAL(tb_vec3){8, 1, 8}), scene->floor);
    for (int index = 0; index < 3; index++)
    {
        tb_renderer_draw_mesh_material(
            opened->renderer, scene->sphere,
            tb_mat4_translation(TB_LITERAL(tb_vec3){(float)(index - 1) * 1.2f, 0.5f, 0}),
            scene->spheres[index]);
    }
    tb_renderer_draw_mesh_shaded(opened->renderer, scene->cube,
                                 tb_mat4_from_trs(TB_LITERAL(tb_vec3){2.3f, 0.25f, -0.6f},
                                                  tb_quat_identity(),
                                                  TB_LITERAL(tb_vec3){0.5f, 0.5f, 0.5f}),
                                 TB_LITERAL(tb_vec4){0.1f, 0.9f, 0.4f, 1}, TB_MESH_FLAT);
    tb_debug_axes(opened->renderer, tb_mat4_translation(TB_LITERAL(tb_vec3){0, -0.2f, 1.5f}), 0.6f,
                  0);
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
}

static void golden_scene_destroy(screen *opened, golden_scene *scene)
{
    for (int index = 0; index < 3; index++)
    {
        tb_material_destroy(opened->renderer, scene->spheres[index]);
    }
    tb_material_destroy(opened->renderer, scene->floor);
    tb_texture_destroy(opened->renderer, scene->checker);
    tb_mesh_destroy(opened->renderer, scene->cube);
    tb_mesh_destroy(opened->renderer, scene->sphere);
    tb_mesh_destroy(opened->renderer, scene->plane);
}

/* The whole raster lighting mode at once, against an image of it taken on
 * WARP and looked at by eye: the G-buffer, every kind of light, the sky's
 * ambient light and reflections, tone mapping, the sky behind, an unlit
 * mesh, and lines over it all, hidden where the scene is nearer. */
static void a_lit_scene_matches_its_golden_image_case(void)
{
    screen opened = {0};
    golden_scene scene = {0};
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;

    open_screen(&opened);
    golden_scene_create(&opened, &scene);
    tb_renderer_capture_next_frame(opened.renderer);
    golden_scene_draw(&opened, &scene);
    pixels = tb_renderer_captured(opened.renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    /* The software renderer filters far textures more simply, and is held to a picture
     * of its own. */
    expect_golden(golden_backend() == TB_RHI_BACKEND_SOFTWARE ? "lighting_software" : "lighting",
                  pixels, width, height);
    golden_scene_destroy(&opened, &scene);
    close_screen(&opened);
}

TB_TEST(lighting_frame, a_lit_scene_matches_its_golden_image_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, a_lit_scene_matches_its_golden_image_case);
}

TB_TEST(lighting_frame, a_lit_scene_matches_its_golden_image_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, a_lit_scene_matches_its_golden_image_case);
}

TB_TEST(lighting_frame, a_lit_scene_matches_its_golden_image_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, a_lit_scene_matches_its_golden_image_case);
}

TB_TEST(lighting_frame, a_lit_scene_matches_its_golden_image_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, a_lit_scene_matches_its_golden_image_case);
}

TB_TEST(lighting_frame, a_lit_scene_matches_its_golden_image_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, a_lit_scene_matches_its_golden_image_case);
}

TB_TEST(lighting_frame, a_lit_scene_matches_its_golden_image_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, a_lit_scene_matches_its_golden_image_case);
}

/* Draw the golden scene for some frames, the camera still, and give the
 * last. */
static const uint8_t *golden_frames(screen *opened, const golden_scene *scene, int frames,
                                    uint32_t *width, uint32_t *height)
{
    const uint8_t *pixels = NULL;

    for (int frame = 0; frame < frames; frame++)
    {
        if (frame == frames - 1)
        {
            tb_renderer_capture_next_frame(opened->renderer);
        }
        golden_scene_draw(opened, scene);
    }
    pixels = tb_renderer_captured(opened->renderer, width, height);
    TB_TEST_REQUIRE(pixels != NULL);
    return pixels;
}

/* Temporal anti-aliasing, a cycle of its jitter blended: the edges smooth,
 * the rest as without it. */
static void temporal_anti_aliasing_matches_its_golden_image_case(void)
{
    screen opened = {0};
    golden_scene scene = {0};
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;

    open_screen(&opened);
    ask_temporal(&opened, 1.0f);
    golden_scene_create(&opened, &scene);
    pixels = golden_frames(&opened, &scene, 16, &width, &height);
    expect_golden("lighting_taa", pixels, width, height);
    golden_scene_destroy(&opened, &scene);
    close_screen(&opened);
}

TB_TEST(lighting_frame, temporal_anti_aliasing_matches_its_golden_image_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, temporal_anti_aliasing_matches_its_golden_image_case);
}

TB_TEST(lighting_frame, temporal_anti_aliasing_matches_its_golden_image_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, temporal_anti_aliasing_matches_its_golden_image_case);
}

TB_TEST(lighting_frame, temporal_anti_aliasing_matches_its_golden_image_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, temporal_anti_aliasing_matches_its_golden_image_case);
}

TB_TEST(lighting_frame, temporal_anti_aliasing_matches_its_golden_image_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, temporal_anti_aliasing_matches_its_golden_image_case);
}

TB_TEST(lighting_frame, temporal_anti_aliasing_matches_its_golden_image_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, temporal_anti_aliasing_matches_its_golden_image_case);
}

TB_TEST(lighting_frame, temporal_anti_aliasing_matches_its_golden_image_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, temporal_anti_aliasing_matches_its_golden_image_case);
}

/* At half the output's resolution, temporal anti-aliasing upsamples the
 * scene to the output's: the frame is the output's size, and the
 * accumulated jitter gives back detail a bilinear filter would not. */
static void temporal_anti_aliasing_upsamples_half_resolution_case(void)
{
    screen opened = {0};
    golden_scene scene = {0};
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t render_width = 0;
    uint32_t render_height = 0;

    open_screen(&opened);
    ask_temporal(&opened, 0.5f);
    golden_scene_create(&opened, &scene);
    pixels = golden_frames(&opened, &scene, 16, &width, &height);
    tb_renderer_render_size(opened.renderer, &render_width, &render_height);
    TB_TEST_EXPECT_UINT(render_width, ==, GOLDEN_WIDTH / 2u);
    TB_TEST_EXPECT_UINT(render_height, ==, GOLDEN_HEIGHT / 2u);
    TB_TEST_EXPECT_UINT(width, ==, GOLDEN_WIDTH);
    expect_golden("lighting_taa_half", pixels, width, height);
    golden_scene_destroy(&opened, &scene);
    close_screen(&opened);
}

TB_TEST(lighting_frame, temporal_anti_aliasing_upsamples_half_resolution_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, temporal_anti_aliasing_upsamples_half_resolution_case);
}

TB_TEST(lighting_frame, temporal_anti_aliasing_upsamples_half_resolution_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, temporal_anti_aliasing_upsamples_half_resolution_case);
}

TB_TEST(lighting_frame, temporal_anti_aliasing_upsamples_half_resolution_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, temporal_anti_aliasing_upsamples_half_resolution_case);
}

TB_TEST(lighting_frame, temporal_anti_aliasing_upsamples_half_resolution_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, temporal_anti_aliasing_upsamples_half_resolution_case);
}

TB_TEST(lighting_frame, temporal_anti_aliasing_upsamples_half_resolution_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, temporal_anti_aliasing_upsamples_half_resolution_case);
}

TB_TEST(lighting_frame, temporal_anti_aliasing_upsamples_half_resolution_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, temporal_anti_aliasing_upsamples_half_resolution_case);
}

/* WARP runs on the CPU, so a renderer left to choose takes the low profile:
 * half the output's resolution, filtered up, with neither temporal
 * anti-aliasing nor reflections, and says why. The frame is still the
 * output's size. */
static void warp_takes_the_low_profile_by_itself_case(void)
{
    screen opened = {0};
    golden_scene scene = {0};
    tb_renderer_capabilities capabilities = TB_ZERO;
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t render_width = 0;
    uint32_t render_height = 0;

    open_screen_with(&opened, TB_RENDERER_PROFILE_AUTOMATIC);
    tb_renderer_capabilities_of(opened.renderer, &capabilities);
    TB_TEST_EXPECT_UINT(capabilities.profile, ==, TB_RENDERER_PROFILE_LOW);
    TB_TEST_EXPECT(!capabilities.temporal_aa);
    TB_TEST_EXPECT(capabilities.reason[0] != '\0');
    ask_temporal(&opened, 1.0f);
    golden_scene_create(&opened, &scene);
    pixels = golden_frames(&opened, &scene, 1, &width, &height);
    tb_renderer_render_size(opened.renderer, &render_width, &render_height);
    TB_TEST_EXPECT_UINT(render_width, ==, GOLDEN_WIDTH / 2u);
    TB_TEST_EXPECT_UINT(width, ==, GOLDEN_WIDTH);
    TB_TEST_EXPECT_UINT(height, ==, GOLDEN_HEIGHT);
    expect_golden("lighting_low", pixels, width, height);
    golden_scene_destroy(&opened, &scene);
    close_screen(&opened);
}

TB_TEST(lighting_frame, warp_takes_the_low_profile_by_itself_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, warp_takes_the_low_profile_by_itself_case);
}

TB_TEST(lighting_frame, warp_takes_the_low_profile_by_itself_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, warp_takes_the_low_profile_by_itself_case);
}

/* Pixels of a row neither the quad's nor the background's: those an edge
 * covers in part. */
static uint32_t partial_pixels(screen *opened, int frames)
{
    const tb_camera camera = tb_camera_orthographic(4.0f);
    const tb_mat4 turned =
        tb_mat4_rotation(tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){0, 0, 1}, tb_radians(10.0f)));
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t partial = 0;

    for (int frame = 0; frame < frames; frame++)
    {
        if (frame == frames - 1)
        {
            tb_renderer_capture_next_frame(opened->renderer);
        }
        TB_TEST_REQUIRE(
            tb_renderer_begin_frame(opened->renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
        tb_renderer_draw_mesh_shaded(opened->renderer, opened->quad, turned,
                                     TB_LITERAL(tb_vec4){1, 1, 1, 1}, TB_MESH_FLAT);
        TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    }
    pixels = tb_renderer_captured(opened->renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    for (uint32_t y = 0; y < height; y++)
    {
        for (uint32_t x = 0; x < width; x++)
        {
            const uint8_t green = pixels[((size_t)y * width + x) * 4u + 1u];
            partial += green > 16 && green < display_channel(1.0f) - 16 ? 1u : 0u;
        }
    }
    return partial;
}

/* The edges of a turned quad are steps of whole pixels without temporal
 * anti-aliasing; with it, after two cycles of its jitter, the pixels the
 * edges cross take shares of both sides, as many as the edges are long. */
static void temporal_anti_aliasing_smooths_edges_case(void)
{
    screen opened = {0};
    uint32_t stepped = 0;
    uint32_t smoothed = 0;

    open_screen(&opened);
    stepped = partial_pixels(&opened, 1);
    ask_temporal(&opened, 1.0f);
    smoothed = partial_pixels(&opened, 16);
    TB_TEST_CONTEXT("partly covered: %u without, %u with", stepped, smoothed);
    TB_TEST_EXPECT_UINT(stepped, ==, 0);
    TB_TEST_EXPECT_UINT(smoothed, >, GOLDEN_HEIGHT);
    close_screen(&opened);
}

TB_TEST(lighting_frame, temporal_anti_aliasing_smooths_edges_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, temporal_anti_aliasing_smooths_edges_case);
}

TB_TEST(lighting_frame, temporal_anti_aliasing_smooths_edges_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, temporal_anti_aliasing_smooths_edges_case);
}

TB_TEST(lighting_frame, temporal_anti_aliasing_smooths_edges_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, temporal_anti_aliasing_smooths_edges_case);
}

TB_TEST(lighting_frame, temporal_anti_aliasing_smooths_edges_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, temporal_anti_aliasing_smooths_edges_case);
}

TB_TEST(lighting_frame, temporal_anti_aliasing_smooths_edges_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, temporal_anti_aliasing_smooths_edges_case);
}

TB_TEST(lighting_frame, temporal_anti_aliasing_smooths_edges_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, temporal_anti_aliasing_smooths_edges_case);
}

/* What moves the board of the cases below: its transform, or its joint. */
typedef enum board_mover
{
    BOARD_TRANSFORM,
    BOARD_JOINT,
    BOARD_JOINT_ON_CPU
} board_mover;

typedef struct board
{
    tb_texture *checks;
    tb_material *material;
    tb_skinned_mesh *skinned; /* the quad, on one joint */
} board;

#define BOARD_SIDE 32u
#define BOARD_FRAMES 32
/* As many as settle most of the picture, for a processor that draws each slowly. */
#define BOARD_FRAMES_SOFTWARE 10
/* Pixels of the output the board moves each frame. */
#define BOARD_STEP 5

static void make_board(screen *opened, board *made)
{
    static const uint32_t indices[6] = {0, 2, 1, 1, 2, 3};
    tb_skinned_vertex vertices[4] = TB_ZERO;
    uint8_t *const texels = (uint8_t *)tb_calloc((size_t)BOARD_SIDE * BOARD_SIDE, 4u);
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;

    for (uint32_t y = 0; y < BOARD_SIDE; y++)
    {
        for (uint32_t x = 0; x < BOARD_SIDE; x++)
        {
            const uint8_t shade = ((x ^ y) & 1u) != 0 ? 255u : 0u;
            uint8_t *const texel = &texels[((size_t)y * BOARD_SIDE + x) * 4u];
            texel[0] = shade;
            texel[1] = shade;
            texel[2] = shade;
            texel[3] = 255u;
        }
    }
    for (uint32_t corner = 0; corner < 4; corner++)
    {
        const float x = (corner & 1u) != 0 ? 1.0f : 0.0f;
        const float y = (corner & 2u) != 0 ? 1.0f : 0.0f;
        vertices[corner].position = TB_LITERAL(tb_vec3){2.0f * x - 1.0f, 1.0f - 2.0f * y, 0.0f};
        vertices[corner].normal = TB_LITERAL(tb_vec3){0, 0, 1};
        vertices[corner].uv = TB_LITERAL(tb_vec2){x, y};
        vertices[corner].weights[0] = 1.0f;
    }
    made->skinned = tb_skinned_mesh_create(opened->renderer, vertices, 4, indices, 6);
    made->checks = tb_texture_create(
        opened->renderer, TB_TEMPORARY(tb_texture_desc, .width = BOARD_SIDE, .height = BOARD_SIDE),
        texels, (size_t)BOARD_SIDE * BOARD_SIDE * 4u);
    desc.base_color = made->checks;
    desc.unlit = true;
    made->material = tb_material_create(opened->renderer, &desc);
    tb_free(texels);
}

/* Draw a board, of an object or of none, that has moved by `step` pixels a
 * frame to the middle of the view: the last frame's pixels, for the caller
 * to free. */
static uint8_t *draw_board(screen *opened, const board *made, board_mover mover, uint64_t object,
                           int step)
{
    const tb_camera camera = tb_camera_orthographic(2.5f);
    const int frames =
        golden_backend() == TB_RHI_BACKEND_SOFTWARE ? BOARD_FRAMES_SOFTWARE : BOARD_FRAMES;
    const uint8_t *pixels = NULL;
    uint8_t *kept = NULL;
    uint32_t width = 0;
    uint32_t height = 0;

    tb_renderer_force_cpu_skinning(opened->renderer, mover == BOARD_JOINT_ON_CPU);
    tb_renderer_camera_cut(opened->renderer);
    for (int frame = frames - 1; frame >= 0; frame--)
    {
        const float away = -(float)(frame * step) * 2.5f / (float)GOLDEN_HEIGHT;
        const tb_mat4 moved = tb_mat4_translation(TB_LITERAL(tb_vec3){away, 0, 0});
        if (frame == 0)
        {
            tb_renderer_capture_next_frame(opened->renderer);
        }
        TB_TEST_REQUIRE(
            tb_renderer_begin_frame(opened->renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
        tb_renderer_set_object(opened->renderer, object);
        if (mover == BOARD_TRANSFORM)
        {
            tb_renderer_draw_mesh_material(opened->renderer, opened->quad, moved, made->material);
        }
        else
        {
            tb_renderer_draw_skinned(opened->renderer,
                                     TB_TEMPORARY(tb_skinned_draw, .mesh = made->skinned,
                                                  .transform = tb_mat4_identity(), .joints = &moved,
                                                  .joint_count = 1, .material = made->material));
        }
        TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    }
    pixels = tb_renderer_captured(opened->renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    TB_TEST_REQUIRE_UINT(width, ==, GOLDEN_WIDTH);
    TB_TEST_REQUIRE_UINT(height, ==, GOLDEN_HEIGHT);
    kept = (uint8_t *)tb_calloc((size_t)width * height, 4u);
    memcpy(kept, pixels, (size_t)width * height * 4u);
    return kept;
}

/* How far the middles of two pictures differ, of 255, on average. */
static double board_difference(const uint8_t *left, const uint8_t *right)
{
    double sum = 0.0;
    size_t count = 0;

    for (uint32_t y = GOLDEN_HEIGHT * 3u / 8u; y < GOLDEN_HEIGHT * 5u / 8u; y++)
    {
        for (uint32_t x = GOLDEN_WIDTH * 3u / 8u; x < GOLDEN_WIDTH * 5u / 8u; x++)
        {
            const size_t green = ((size_t)y * GOLDEN_WIDTH + x) * 4u + 1u;
            sum += fabs((double)left[green] - (double)right[green]);
            count++;
        }
    }
    return sum / (double)count;
}

/* A board of checks too fine for one frame at half the resolution, moving
 * across the view, is as sharp as one that stands still when its draws are
 * an object's: each pixel finds its history where the object was, whether a
 * transform moved it or a joint did, on the GPU or the CPU. Without an
 * object, its history is another part of it, and the checks blur. */
static void a_moving_object_keeps_its_detail_case(void)
{
    static const board_mover movers[3] = {BOARD_TRANSFORM, BOARD_JOINT, BOARD_JOINT_ON_CPU};
    size_t count = TB_TEST_COUNT_OF(movers);
    tb_rhi_device_info info = TB_ZERO;
    screen opened = {0};
    board made = {0};

    open_screen(&opened);
    ask_temporal(&opened, 0.5f);
    make_board(&opened, &made);
    tb_rhi_device_info_of(tb_renderer_device(opened.renderer), &info);
    if ((info.features & TB_RHI_FEATURE_RASTER_ONLY) != 0)
    {
        /* It moves every joint on the processor, so the last two are the same. */
        count--;
    }
    for (size_t index = 0; index < count; index++)
    {
        const uint64_t object = index + 1u;
        uint8_t *const still = draw_board(&opened, &made, movers[index], object, 0);
        uint8_t *const followed = draw_board(&opened, &made, movers[index], object, BOARD_STEP);
        uint8_t *const unknown = draw_board(&opened, &made, movers[index], 0, BOARD_STEP);
        const double near = board_difference(still, followed);
        const double far = board_difference(still, unknown);
        TB_TEST_CONTEXT("mover %zu: %.1f of an object, %.1f of none", index, near, far);
        TB_TEST_EXPECT(near * 3.0 < far);
        tb_free(still);
        tb_free(followed);
        tb_free(unknown);
    }
    tb_material_destroy(opened.renderer, made.material);
    tb_texture_destroy(opened.renderer, made.checks);
    tb_skinned_mesh_destroy(opened.renderer, made.skinned);
    close_screen(&opened);
}

TB_TEST(lighting_frame, a_moving_object_keeps_its_detail_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, a_moving_object_keeps_its_detail_case);
}

TB_TEST(lighting_frame, a_moving_object_keeps_its_detail_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, a_moving_object_keeps_its_detail_case);
}

TB_TEST(lighting_frame, a_moving_object_keeps_its_detail_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, a_moving_object_keeps_its_detail_case);
}

TB_TEST(lighting_frame, a_moving_object_keeps_its_detail_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, a_moving_object_keeps_its_detail_case);
}

TB_TEST(lighting_frame, a_moving_object_keeps_its_detail_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, a_moving_object_keeps_its_detail_case);
}

TB_TEST(lighting_frame, a_moving_object_keeps_its_detail_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, a_moving_object_keeps_its_detail_case);
}

/* The light of a pixel of the floor of the case below, at a place on it. */
static uint8_t floor_light(const uint8_t *pixels, const tb_camera *camera, tb_vec3 place)
{
    const float aspect = (float)GOLDEN_WIDTH / (float)GOLDEN_HEIGHT;
    const tb_mat4 clip =
        tb_mat4_mul(tb_camera_projection_of(camera, aspect), tb_camera_view(camera));
    const tb_vec4 seen =
        tb_mat4_transform(clip, TB_LITERAL(tb_vec4){place.x, place.y, place.z, 1.0f});
    const uint32_t x = (uint32_t)((seen.x / seen.w * 0.5f + 0.5f) * (float)GOLDEN_WIDTH);
    const uint32_t y = (uint32_t)((0.5f - seen.y / seen.w * 0.5f) * (float)GOLDEN_HEIGHT);

    TB_TEST_REQUIRE(x < GOLDEN_WIDTH && y < GOLDEN_HEIGHT);
    return pixels[((size_t)y * GOLDEN_WIDTH + x) * 4u + 1u];
}

/* What stands over the floor of the case below. */
typedef enum floor_caster
{
    CASTER_NONE,
    CASTER_QUAD,
    CASTER_SKINNED,
    CASTER_HALF_CUT /* the quad, its left half cut out by its texture */
} floor_caster;

static const uint8_t *draw_shadowed_floor(screen *opened, const board *made, const tb_material *cut,
                                          floor_caster caster, const tb_camera *camera)
{
    /* The quad, facing up, a meter over the floor and a meter a side. */
    const tb_mat4 over =
        tb_mat4_from_trs(TB_LITERAL(tb_vec3){0, 1, 0},
                         tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){1, 0, 0}, -TB_PI * 0.5f),
                         TB_LITERAL(tb_vec3){0.5f, 0.5f, 0.5f});
    const tb_mat4 floor =
        tb_mat4_from_trs(TB_LITERAL(tb_vec3){0, 0, 0},
                         tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){1, 0, 0}, -TB_PI * 0.5f),
                         TB_LITERAL(tb_vec3){20, 20, 20});
    const tb_mat4 joint = tb_mat4_identity();
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;

    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(
        tb_renderer_begin_frame(opened->renderer, camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    tb_renderer_draw_mesh(opened->renderer, opened->quad, floor, TB_LITERAL(tb_vec4){1, 1, 1, 1});
    if (caster == CASTER_QUAD)
    {
        tb_renderer_draw_mesh(opened->renderer, opened->quad, over,
                              TB_LITERAL(tb_vec4){1, 1, 1, 1});
    }
    if (caster == CASTER_SKINNED)
    {
        tb_renderer_draw_skinned(opened->renderer,
                                 TB_TEMPORARY(tb_skinned_draw, .mesh = made->skinned,
                                              .transform = over, .joints = &joint, .joint_count = 1,
                                              .color = {1, 1, 1, 1}));
    }
    if (caster == CASTER_HALF_CUT)
    {
        tb_renderer_draw_mesh_material(opened->renderer, opened->quad, over, cut);
    }
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    pixels = tb_renderer_captured(opened->renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    return pixels;
}

/* A quad between a floor and a sun that leans takes the sun's light, and no
 * more, from the floor where the sun's way says its shadow falls, whether it
 * is a mesh, skinned on the GPU or the CPU, or in part cut out by its
 * texture; the floor shadows itself nowhere. Without shadows, or of a light
 * that casts none, the floor is as bright there as beside. */
static void the_suns_shadow_falls_along_its_light_case(void)
{
    const uint8_t halves[8] = {255, 255, 255, 0, 255, 255, 255, 255};
    /* The sun leans half a meter toward +X for each meter down. */
    const tb_vec3 middle = {0.5f, 0, 0};
    const tb_vec3 left = {0.25f, 0, 0};
    const tb_vec3 right = {0.75f, 0, 0};
    const tb_vec3 beside[4] = {{-0.3f, 0, 0}, {1.3f, 0, 0}, {0.5f, 0, 1.0f}, {-3.0f, 0, -3.0f}};
    screen opened = {0};
    board made = {0};
    tb_texture *half = NULL;
    tb_material *cut = NULL;
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    tb_light sun = TB_LIGHT_INIT;
    tb_light_id sun_id = {0};
    tb_camera camera = tb_camera_perspective(tb_radians(60.0f));
    const uint8_t *pixels = NULL;
    uint8_t lit = 0;

    open_screen(&opened);
    quality.temporal_aa = false;
    tb_renderer_set_quality(opened.renderer, &quality);
    make_board(&opened, &made);
    half =
        tb_texture_create(opened.renderer, TB_TEMPORARY(tb_texture_desc, .width = 2, .height = 1),
                          halves, sizeof(halves));
    desc.base_color = half;
    desc.alpha_cutoff = 0.5f;
    cut = tb_material_create(opened.renderer, &desc);
    tb_renderer_set_ambient(opened.renderer, TB_LITERAL(tb_vec3){0}, TB_LITERAL(tb_vec3){0});
    sun.kind = TB_LIGHT_DIRECTIONAL;
    sun.direction = TB_LITERAL(tb_vec3){0.5f, -1, 0};
    sun.intensity = 0.5f;
    sun_id = tb_renderer_add_light(opened.renderer, &sun);
    TB_TEST_REQUIRE(
        tb_camera_look_at(&camera, TB_LITERAL(tb_vec3){0.5f, 3, 6}, TB_LITERAL(tb_vec3){0, 0, 0}));

    pixels = draw_shadowed_floor(&opened, &made, cut, CASTER_NONE, &camera);
    lit = floor_light(pixels, &camera, middle);
    TB_TEST_EXPECT_UINT(lit, >, 100);
    for (int pass = 0; pass < 4; pass++)
    {
        static const floor_caster casters[4] = {CASTER_QUAD, CASTER_SKINNED, CASTER_SKINNED,
                                                CASTER_HALF_CUT};
        TB_TEST_CONTEXT("pass %d", pass);
        tb_renderer_force_cpu_skinning(opened.renderer, pass == 2);
        pixels = draw_shadowed_floor(&opened, &made, cut, casters[pass], &camera);
        TB_TEST_EXPECT_UINT(floor_light(pixels, &camera, right), <, 10);
        if (casters[pass] == CASTER_HALF_CUT)
        {
            TB_TEST_EXPECT_UINT(floor_light(pixels, &camera, left), >=, lit - 3u);
        }
        else
        {
            TB_TEST_EXPECT_UINT(floor_light(pixels, &camera, left), <, 10);
            TB_TEST_EXPECT_UINT(floor_light(pixels, &camera, middle), <, 10);
        }
        for (size_t index = 0; index < TB_TEST_COUNT_OF(beside); index++)
        {
            TB_TEST_CONTEXT("pass %d, beside %zu", pass, index);
            TB_TEST_EXPECT_UINT(floor_light(pixels, &camera, beside[index]), >=, lit - 3u);
        }
    }

    sun.casts_shadow = false;
    TB_TEST_REQUIRE(tb_renderer_set_light(opened.renderer, sun_id, &sun));
    pixels = draw_shadowed_floor(&opened, &made, cut, CASTER_QUAD, &camera);
    TB_TEST_EXPECT_UINT(floor_light(pixels, &camera, right), >=, lit - 3u);
    sun.casts_shadow = true;
    TB_TEST_REQUIRE(tb_renderer_set_light(opened.renderer, sun_id, &sun));
    quality.shadow_size = 0;
    tb_renderer_set_quality(opened.renderer, &quality);
    pixels = draw_shadowed_floor(&opened, &made, cut, CASTER_QUAD, &camera);
    TB_TEST_EXPECT_UINT(floor_light(pixels, &camera, right), >=, lit - 3u);

    tb_material_destroy(opened.renderer, cut);
    tb_texture_destroy(opened.renderer, half);
    tb_material_destroy(opened.renderer, made.material);
    tb_texture_destroy(opened.renderer, made.checks);
    tb_skinned_mesh_destroy(opened.renderer, made.skinned);
    close_screen(&opened);
}

/* A floor with nothing over it is lit everywhere, wherever the camera looks
 * from: also where it lies under a cascade but deeper than its map reaches,
 * as the floor under the near part of a view does. */
static void a_floor_under_the_open_sky_is_lit_case(void)
{
    static const float heights[] = {1.5f, 3.0f, 4.5f, 8.0f};
    static const tb_vec3 ways[] = {{0.1f, -1.0f, 0.0f}, {0.6f, -0.7f, -0.6f}, {-0.6f, -0.5f, 0.5f}};
    screen opened = {0};
    board made = {0};
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    tb_light sun = TB_LIGHT_INIT;
    tb_light_id sun_id = {0};

    open_screen(&opened);
    quality.temporal_aa = false;
    tb_renderer_set_quality(opened.renderer, &quality);
    make_board(&opened, &made);
    tb_renderer_set_ambient(opened.renderer, TB_LITERAL(tb_vec3){0}, TB_LITERAL(tb_vec3){0});
    sun.kind = TB_LIGHT_DIRECTIONAL;
    sun_id = tb_renderer_add_light(opened.renderer, &sun);
    for (size_t way = 0; way < TB_TEST_COUNT_OF(ways); way++)
    {
        sun.direction = ways[way];
        TB_TEST_REQUIRE(tb_renderer_set_light(opened.renderer, sun_id, &sun));
        for (size_t height = 0; height < TB_TEST_COUNT_OF(heights); height++)
        {
            tb_camera camera = tb_camera_perspective(tb_radians(60.0f));
            TB_TEST_REQUIRE(tb_camera_look_at(&camera, TB_LITERAL(tb_vec3){0, heights[height], 9},
                                              TB_LITERAL(tb_vec3){0, heights[height] * 0.3f, -1}));
            const uint8_t *const pixels =
                draw_shadowed_floor(&opened, &made, NULL, CASTER_NONE, &camera);
            for (int across = -2; across <= 2; across++)
            {
                for (int away = -8; away <= 0; away++)
                {
                    TB_TEST_CONTEXT("way %zu, height %zu, floor %d %d", way, height, across, away);
                    TB_TEST_EXPECT_UINT(
                        floor_light(pixels, &camera,
                                    TB_LITERAL(tb_vec3){(float)across, 0, (float)away}),
                        >, 60);
                }
            }
        }
    }
    tb_material_destroy(opened.renderer, made.material);
    tb_texture_destroy(opened.renderer, made.checks);
    tb_skinned_mesh_destroy(opened.renderer, made.skinned);
    close_screen(&opened);
}

TB_TEST(lighting_frame, a_floor_under_the_open_sky_is_lit_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, a_floor_under_the_open_sky_is_lit_case);
}

TB_TEST(lighting_frame, a_floor_under_the_open_sky_is_lit_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, a_floor_under_the_open_sky_is_lit_case);
}

TB_TEST(lighting_frame, a_floor_under_the_open_sky_is_lit_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, a_floor_under_the_open_sky_is_lit_case);
}

TB_TEST(lighting_frame, a_floor_under_the_open_sky_is_lit_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, a_floor_under_the_open_sky_is_lit_case);
}

TB_TEST(lighting_frame, a_floor_under_the_open_sky_is_lit_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, a_floor_under_the_open_sky_is_lit_case);
}

TB_TEST(lighting_frame, a_floor_under_the_open_sky_is_lit_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, a_floor_under_the_open_sky_is_lit_case);
}

TB_TEST(lighting_frame, the_suns_shadow_falls_along_its_light_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, the_suns_shadow_falls_along_its_light_case);
}

TB_TEST(lighting_frame, the_suns_shadow_falls_along_its_light_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, the_suns_shadow_falls_along_its_light_case);
}

TB_TEST(lighting_frame, the_suns_shadow_falls_along_its_light_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, the_suns_shadow_falls_along_its_light_case);
}

TB_TEST(lighting_frame, the_suns_shadow_falls_along_its_light_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, the_suns_shadow_falls_along_its_light_case);
}

TB_TEST(lighting_frame, the_suns_shadow_falls_along_its_light_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, the_suns_shadow_falls_along_its_light_case);
}

TB_TEST(lighting_frame, the_suns_shadow_falls_along_its_light_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, the_suns_shadow_falls_along_its_light_case);
}
