/* The renderer's quality: the values the engine's settings set, as
 * Unreal's scalability groups do; and on the null backend, the quality a
 * renderer takes within its profile, and the render size that follows. */
#include "badger/engine_settings.h"
#include "badger/renderer.h"
#include "badger/settings.h"
#include "badger/window.h"

#include "badger/test.h"

/* The choices of the settings, as docs/settings.md lists them. */
enum
{
    UPSCALER_NATIVE = 0,
    UPSCALER_PERFORMANCE = 3,
    UPSCALER_CUSTOM = 5,
    ANTI_ALIASING_OFF = 0,
    LIGHTING_HYBRID = 1,
    QUALITY_LOW = 0,
    QUALITY_ULTRA = 3
};

/* The defaults: the upscaler's quality mode (two thirds of the output),
 * upsampled by temporal anti-aliasing; high lights; reflections. */
TB_TEST(renderer_quality, the_default_settings_upscale_from_two_thirds)
{
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = TB_ZERO;
    tb_renderer_quality quality = {0};

    tb_engine_settings_add(settings, NULL, &engine);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT_FLOAT_NEAR(quality.render_scale, 2.0f / 3.0f, 1e-6f);
    TB_TEST_EXPECT(quality.temporal_aa);
    TB_TEST_EXPECT_UINT(quality.max_lights, ==, 256);
    TB_TEST_EXPECT(quality.reflections);
    TB_TEST_EXPECT_UINT(quality.shadow_size, ==, 2048);
    TB_TEST_EXPECT_UINT(quality.light_shadows, ==, 32);
    TB_TEST_EXPECT_UINT(quality.light_shadow_size, ==, 4096);
    TB_TEST_EXPECT_FLOAT(quality.shadow_distance, ==, 100.0f);
    TB_TEST_EXPECT_UINT(quality.occlusion_slices, ==, 2);
    TB_TEST_EXPECT_UINT(quality.reflection_steps, ==, 24);
    TB_TEST_EXPECT_UINT(quality.fog_slices, ==, 48);
    TB_TEST_EXPECT_FLOAT(quality.decal_pixels, ==, 8.0f);
    TB_TEST_EXPECT_FLOAT(quality.mesh_error, ==, 1.0f);
    TB_TEST_EXPECT_UINT(quality.motion_blur_samples, ==, 12);
    TB_TEST_EXPECT_UINT(quality.depth_of_field_samples, ==, 48);
    TB_TEST_REQUIRE_UINT(
        tb_setting_set_choice(engine.graphics.quality[TB_QUALITY_GROUP_SHADING], 0), ==,
        TB_SETTING_OK);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT_UINT(quality.depth_of_field_samples, ==, 16);
    TB_TEST_REQUIRE_UINT(tb_setting_set_boolean(engine.graphics.depth_of_field, false), ==,
                         TB_SETTING_OK);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT_UINT(quality.depth_of_field_samples, ==, 0);
    TB_TEST_REQUIRE_UINT(
        tb_setting_set_choice(engine.graphics.quality[TB_QUALITY_GROUP_GEOMETRY], 0), ==,
        TB_SETTING_OK);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT_FLOAT(quality.mesh_error, ==, 3.0f);
    TB_TEST_EXPECT(!quality.ray_shadows && !quality.ray_reflections && !quality.ray_bounce);
    tb_settings_destroy(settings);
}

/* Native renders at the output's resolution, and anti-aliasing off then
 * turns temporal anti-aliasing off; upscaling turns it on whatever
 * anti-aliasing says, as the engine's upscaler is temporal; custom takes
 * graphics.render_scale; the light and reflection groups set lights and
 * reflections; and shadows are turned off whatever their quality. */
TB_TEST(renderer_quality, settings_set_the_render_scale_lights_and_reflections)
{
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = TB_ZERO;
    tb_renderer_quality quality = {0};

    tb_engine_settings_add(settings, NULL, &engine);
    TB_TEST_REQUIRE_UINT(tb_setting_set_choice(engine.graphics.upscaler_mode, UPSCALER_NATIVE), ==,
                         TB_SETTING_OK);
    TB_TEST_REQUIRE_UINT(tb_setting_set_choice(engine.graphics.anti_aliasing, ANTI_ALIASING_OFF),
                         ==, TB_SETTING_OK);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT_FLOAT(quality.render_scale, ==, 1.0f);
    TB_TEST_EXPECT(!quality.temporal_aa);

    TB_TEST_REQUIRE_UINT(tb_setting_set_choice(engine.graphics.upscaler_mode, UPSCALER_PERFORMANCE),
                         ==, TB_SETTING_OK);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT_FLOAT(quality.render_scale, ==, 0.5f);
    TB_TEST_EXPECT(quality.temporal_aa);

    TB_TEST_REQUIRE_UINT(tb_setting_set_number(engine.graphics.sharpening, 0.25), ==,
                         TB_SETTING_OK);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT_FLOAT(quality.sharpening, ==, 0.25f);

    /* Holding a frame rate draws smaller, which wants the temporal pass. */
    TB_TEST_EXPECT_FLOAT(quality.target_frame_rate, ==, 0.0f);
    TB_TEST_REQUIRE_UINT(tb_setting_set_integer(engine.graphics.dynamic_resolution, 60), ==,
                         TB_SETTING_OK);
    TB_TEST_REQUIRE_UINT(tb_setting_set_choice(engine.graphics.upscaler_mode, UPSCALER_NATIVE), ==,
                         TB_SETTING_OK);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT_FLOAT(quality.target_frame_rate, ==, 60.0f);
    TB_TEST_EXPECT_FLOAT(quality.lowest_render_scale, ==, 0.5f);
    TB_TEST_EXPECT(quality.temporal_aa);
    TB_TEST_REQUIRE_UINT(tb_setting_set_integer(engine.graphics.dynamic_resolution, 0), ==,
                         TB_SETTING_OK);
    TB_TEST_REQUIRE_UINT(tb_setting_set_choice(engine.graphics.upscaler_mode, UPSCALER_PERFORMANCE),
                         ==, TB_SETTING_OK);

    /* A vendor's upscaler by its name and at the same mode, and the
     * engine's own where the scale is the player's. */
    TB_TEST_EXPECT_STRING(quality.upscaler, ==, TB_UPSCALER_AUTOMATIC);
    TB_TEST_REQUIRE_UINT(tb_setting_set_choice(engine.graphics.upscaler, 1), ==, TB_SETTING_OK);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT(quality.upscaler == NULL);
    TB_TEST_REQUIRE_UINT(tb_setting_set_choice(engine.graphics.upscaler, 2), ==, TB_SETTING_OK);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT_STRING(quality.upscaler, ==, "dlss");
    TB_TEST_EXPECT_INT(quality.upscaler_mode, ==, TB_UPSCALER_MODE_PERFORMANCE);

    TB_TEST_REQUIRE_UINT(tb_setting_set_choice(engine.graphics.upscaler_mode, UPSCALER_CUSTOM), ==,
                         TB_SETTING_OK);
    TB_TEST_REQUIRE_UINT(tb_setting_set_number(engine.graphics.render_scale, 0.8), ==,
                         TB_SETTING_OK);
    tb_engine_settings_set_quality(&engine, TB_GRAPHICS_QUALITY_LOW);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT_FLOAT_NEAR(quality.render_scale, 0.8f, 1e-6f);
    TB_TEST_EXPECT(quality.upscaler == NULL);
    TB_TEST_EXPECT_UINT(quality.max_lights, ==, 16);
    TB_TEST_EXPECT(!quality.reflections);
    TB_TEST_EXPECT_UINT(quality.shadow_size, ==, 1024);
    TB_TEST_EXPECT_UINT(quality.light_shadows, ==, 8);
    TB_TEST_EXPECT_UINT(quality.light_shadow_size, ==, 2048);
    TB_TEST_EXPECT_FLOAT(quality.shadow_distance, ==, 40.0f);
    TB_TEST_EXPECT_UINT(quality.occlusion_slices, ==, 0);
    TB_TEST_EXPECT_UINT(quality.reflection_steps, ==, 0);
    TB_TEST_EXPECT_UINT(quality.fog_slices, ==, 0);
    TB_TEST_REQUIRE_UINT(
        tb_setting_set_choice(engine.graphics.quality[TB_QUALITY_GROUP_LIGHTS], QUALITY_ULTRA), ==,
        TB_SETTING_OK);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT_UINT(quality.max_lights, ==, 1024);

    TB_TEST_REQUIRE_UINT(tb_setting_set_boolean(engine.graphics.shadows, false), ==, TB_SETTING_OK);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT_UINT(quality.shadow_size, ==, 0);
    TB_TEST_EXPECT_UINT(quality.light_shadows, ==, 0);
    TB_TEST_EXPECT_UINT(QUALITY_LOW, ==, (unsigned)TB_GRAPHICS_QUALITY_LOW);
    tb_settings_destroy(settings);
}

/* Each group that sizes what is made, drawn or followed sets its own number, and the
 * brightness is the display's. */
TB_TEST(renderer_quality, textures_particles_water_and_brightness_are_their_settings)
{
    static const uint32_t sides[] = {512u, 1024u, 4096u, 0u};
    static const float shares[] = {0.35f, 0.65f, 1.0f, 1.0f};
    static const uint32_t steps[] = {0u, 12u, 24u, 48u};
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = TB_ZERO;
    tb_renderer_quality quality = {0};

    tb_engine_settings_add(settings, NULL, &engine);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT_FLOAT(quality.brightness, ==, 1.0f);
    for (size_t level = 0; level < TB_TEST_COUNT_OF(sides); level++)
    {
        TB_TEST_CONTEXT("level %d", (int)level);
        TB_TEST_REQUIRE_UINT(
            tb_setting_set_choice(engine.graphics.quality[TB_QUALITY_GROUP_TEXTURES], level), ==,
            TB_SETTING_OK);
        TB_TEST_REQUIRE_UINT(
            tb_setting_set_choice(engine.graphics.quality[TB_QUALITY_GROUP_PARTICLES], level), ==,
            TB_SETTING_OK);
        TB_TEST_REQUIRE_UINT(
            tb_setting_set_choice(engine.graphics.quality[TB_QUALITY_GROUP_WATER], level), ==,
            TB_SETTING_OK);
        tb_renderer_quality_from_settings(&engine, &quality);
        TB_TEST_EXPECT_UINT(quality.texture_side, ==, sides[level]);
        TB_TEST_EXPECT_FLOAT(quality.particle_share, ==, shares[level]);
        TB_TEST_EXPECT_UINT(quality.seen_through_steps, ==, steps[level]);
        TB_TEST_EXPECT_UINT(quality.reflection_steps, ==, 24u);
    }
    TB_TEST_REQUIRE_UINT(tb_setting_set_number(engine.display.brightness, 1.5), ==, TB_SETTING_OK);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT_FLOAT(quality.brightness, ==, 1.5f);
    tb_settings_destroy(settings);
}

/* The color vision, in the order the setting lists them, its strength and the limit on
 * flashing are the player's. */
TB_TEST(renderer_quality, what_a_player_sees_is_the_settings)
{
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = TB_ZERO;
    tb_renderer_quality quality = {0};

    tb_engine_settings_add(settings, NULL, &engine);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT_UINT(quality.color_vision, ==, TB_COLOR_VISION_FULL);
    TB_TEST_EXPECT_FLOAT(quality.color_vision_strength, ==, 1.0f);
    TB_TEST_REQUIRE_UINT(tb_settings_set(settings, TB_SETTING_LAYER_RUNTIME,
                                         "accessibility.color_blind_mode", "tritanopia", NULL),
                         ==, TB_SETTING_OK);
    TB_TEST_REQUIRE_UINT(tb_setting_set_number(engine.accessibility.color_blind_strength, 0.25), ==,
                         TB_SETTING_OK);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT_UINT(quality.color_vision, ==, TB_COLOR_VISION_TRITANOPIA);
    TB_TEST_EXPECT_FLOAT(quality.color_vision_strength, ==, 0.25f);
    TB_TEST_EXPECT(!quality.reduce_flashing);
    TB_TEST_REQUIRE_UINT(tb_setting_set_boolean(engine.accessibility.reduce_flashing, true), ==,
                         TB_SETTING_OK);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT(quality.reduce_flashing);
    tb_settings_destroy(settings);
}

/* The hybrid lighting traces every effect whose setting is on; the shadows,
 * only where shadows are drawn. */
TB_TEST(renderer_quality, hybrid_lighting_asks_for_the_effects_that_are_on)
{
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = TB_ZERO;
    tb_renderer_quality quality = {0};

    tb_engine_settings_add(settings, NULL, &engine);
    TB_TEST_REQUIRE_UINT(tb_setting_set_choice(engine.graphics.lighting, LIGHTING_HYBRID), ==,
                         TB_SETTING_OK);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT(quality.ray_shadows && quality.ray_reflections && quality.ray_bounce);
    TB_TEST_REQUIRE_UINT(tb_setting_set_boolean(engine.graphics.ray_traced_reflections, false), ==,
                         TB_SETTING_OK);
    TB_TEST_REQUIRE_UINT(tb_setting_set_boolean(engine.graphics.ray_traced_bounce, false), ==,
                         TB_SETTING_OK);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT(quality.ray_shadows && !quality.ray_reflections && !quality.ray_bounce);
    TB_TEST_REQUIRE_UINT(tb_setting_set_boolean(engine.graphics.shadows, false), ==, TB_SETTING_OK);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT(!quality.ray_shadows && !quality.path_tracing);

    /* Path tracing is every effect, whichever the hybrid mode has. */
    TB_TEST_REQUIRE_UINT(tb_setting_set_choice(engine.graphics.lighting, LIGHTING_HYBRID + 1u), ==,
                         TB_SETTING_OK);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT(quality.path_tracing && quality.ray_reflections && quality.ray_bounce);
    TB_TEST_EXPECT(quality.ray_reconstruction);
    TB_TEST_REQUIRE_UINT(tb_setting_set_boolean(engine.graphics.ray_reconstruction, false), ==,
                         TB_SETTING_OK);
    tb_renderer_quality_from_settings(&engine, &quality);
    TB_TEST_EXPECT(!quality.ray_reconstruction);
    tb_settings_destroy(settings);
}

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
} screen;

/* A window and a renderer on the null backend, or a skipped case. */
static void open_screen(screen *opened, tb_renderer_profile profile)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_renderer_options options = {0};

    *opened = TB_LITERAL(screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(opened->system,
                         TB_TEMPORARY(tb_window_options, .title = "quality", .width = 200,
                                      .height = 100, .fixed_size = true),
                         &opened->window, NULL),
        ==, TB_WINDOW_OK);
    options.window = opened->window;
    options.device.backend = TB_RHI_BACKEND_NULL;
    options.profile = profile;
    if (tb_renderer_create(&options, &opened->renderer, &error) != TB_RHI_OK)
    {
        tb_window_destroy(opened->window);
        tb_window_system_close(opened->system);
        TB_TEST_SKIP("no renderer: %s", error.message);
    }
}

static void close_screen(screen *opened)
{
    tb_renderer_destroy(opened->renderer);
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

static void draw_frame(screen *opened)
{
    const tb_camera camera = tb_camera_perspective(1.0f);

    TB_TEST_REQUIRE(
        tb_renderer_begin_frame(opened->renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
}

/* The null backend has what the full profile needs: the quality asked for
 * is the quality drawn with, and the scene renders at its scale of the
 * output from the next frame, through the temporal pass. */
TB_TEST(renderer_quality, the_full_profile_takes_the_quality_asked_for)
{
    screen opened = {0};
    tb_renderer_capabilities capabilities = TB_ZERO;
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t output_width = 0;
    uint32_t output_height = 0;

    open_screen(&opened, TB_RENDERER_PROFILE_AUTOMATIC);
    tb_renderer_capabilities_of(opened.renderer, &capabilities);
    TB_TEST_EXPECT_UINT(capabilities.profile, ==, TB_RENDERER_PROFILE_FULL);
    TB_TEST_EXPECT(capabilities.raster_lighting);
    TB_TEST_EXPECT(capabilities.reason[0] == '\0');
    quality.render_scale = 0.5f;
    quality.max_lights = 8;
    tb_renderer_set_quality(opened.renderer, &quality);
    quality = TB_LITERAL(tb_renderer_quality){0};
    tb_renderer_quality_of(opened.renderer, &quality);
    TB_TEST_EXPECT_FLOAT(quality.render_scale, ==, 0.5f);
    TB_TEST_EXPECT(quality.temporal_aa);
    TB_TEST_EXPECT_UINT(quality.max_lights, ==, 8);
    for (int frame = 0; frame < 3; frame++)
    {
        draw_frame(&opened);
    }
    tb_renderer_camera_cut(opened.renderer);
    draw_frame(&opened);
    tb_renderer_size(opened.renderer, &output_width, &output_height);
    tb_renderer_render_size(opened.renderer, &width, &height);
    TB_TEST_EXPECT_UINT(width, ==, (output_width + 1) / 2);
    TB_TEST_EXPECT_UINT(height, ==, (output_height + 1) / 2);
    close_screen(&opened);
}

/* The null device's clock ticks a thousandth of a second a timestamp, so each
 * frame takes it a few: a rate that leaves less is held by drawing smaller, down
 * to the least allowed, and one that leaves more by nothing. */
TB_TEST(renderer_quality, a_frame_rate_is_held_by_drawing_smaller)
{
    screen opened = {0};
    tb_renderer_capabilities capabilities = TB_ZERO;
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t output_width = 0;
    uint32_t output_height = 0;

    open_screen(&opened, TB_RENDERER_PROFILE_AUTOMATIC);
    tb_renderer_capabilities_of(opened.renderer, &capabilities);
    TB_TEST_EXPECT(capabilities.dynamic_resolution);
    tb_renderer_size(opened.renderer, &output_width, &output_height);
    quality.target_frame_rate = 1000.0f;
    tb_renderer_set_quality(opened.renderer, &quality);
    for (int frame = 0; frame < 60; frame++)
    {
        draw_frame(&opened);
    }
    tb_renderer_render_size(opened.renderer, &width, &height);
    TB_TEST_EXPECT_UINT(width, ==, (output_width + 1) / 2);
    TB_TEST_EXPECT_UINT(height, ==, (output_height + 1) / 2);

    quality.target_frame_rate = 5.0f;
    tb_renderer_set_quality(opened.renderer, &quality);
    for (int frame = 0; frame < 600; frame++)
    {
        draw_frame(&opened);
    }
    tb_renderer_render_size(opened.renderer, &width, &height);
    TB_TEST_EXPECT_UINT(width, ==, output_width);
    TB_TEST_EXPECT_UINT(height, ==, output_height);
    close_screen(&opened);
}

/* The scene renders at the viewport's size, not the window's: a design of
 * 16:9 kept in the 2:1 window is pillarboxed to 178 by 100 pixels, and the
 * render scale is of that. A renderer begins with the whole frame. */
TB_TEST(renderer_quality, the_render_size_is_the_viewports)
{
    screen opened = {0};
    tb_viewport_policy policy = TB_VIEWPORT_POLICY_INIT;
    tb_viewport_policy kept = {0};
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t output_width = 0;
    uint32_t output_height = 0;

    open_screen(&opened, TB_RENDERER_PROFILE_FULL);
    tb_renderer_size(opened.renderer, &output_width, &output_height);
    tb_viewport viewport = tb_renderer_viewport(opened.renderer);
    TB_TEST_EXPECT_UINT(viewport.width, ==, output_width);
    TB_TEST_EXPECT_UINT(viewport.height, ==, output_height);
    quality.temporal_aa = false;
    tb_renderer_set_quality(opened.renderer, &quality);
    policy.aspect = TB_VIEWPORT_ASPECT_KEEP;
    policy.bar_color = TB_LITERAL(tb_vec4){0.2f, 0.4f, 0.6f, 1.0f};
    tb_renderer_set_viewport_policy(opened.renderer, &policy, 0.0f);
    tb_renderer_viewport_policy(opened.renderer, &kept);
    TB_TEST_EXPECT_FLOAT(kept.bar_color.y, ==, 0.4f);
    draw_frame(&opened);
    viewport = tb_renderer_viewport(opened.renderer);
    TB_TEST_EXPECT_UINT(viewport.height, ==, output_height);
    TB_TEST_EXPECT_UINT(viewport.width, <, output_width);
    TB_TEST_EXPECT_UINT(viewport.x, ==, (output_width - viewport.width) / 2u);
    tb_renderer_render_size(opened.renderer, &width, &height);
    TB_TEST_EXPECT_UINT(width, ==, viewport.width);
    TB_TEST_EXPECT_UINT(height, ==, viewport.height);
    /* In the viewport render mode, the scene is drawn into the viewport's
     * target, a pixel a unit: the render size is the design's, whatever the
     * window's. */
    policy.render_mode = TB_VIEWPORT_RENDER_VIEWPORT;
    tb_renderer_set_viewport_policy(opened.renderer, &policy, 0.0f);
    draw_frame(&opened);
    viewport = tb_renderer_viewport(opened.renderer);
    TB_TEST_EXPECT_UINT(viewport.target_width, ==, 1920u);
    TB_TEST_EXPECT_UINT(viewport.target_height, ==, 1080u);
    tb_renderer_render_size(opened.renderer, &width, &height);
    TB_TEST_EXPECT_UINT(width, ==, 1920u);
    TB_TEST_EXPECT_UINT(height, ==, 1080u);
    /* The player's 4:3 narrows the window first. */
    tb_renderer_set_viewport_policy(opened.renderer, &policy, 4.0f / 3.0f);
    draw_frame(&opened);
    viewport = tb_renderer_viewport(opened.renderer);
    TB_TEST_EXPECT_UINT(viewport.width, <=, (output_height * 4u + 2u) / 3u);
    close_screen(&opened);
}

/* The low profile, asked for, caps the quality: half the output's
 * resolution, no temporal anti-aliasing, 16 lights, no reflections; and
 * says why. */
TB_TEST(renderer_quality, the_low_profile_caps_the_quality)
{
    screen opened = {0};
    tb_renderer_capabilities capabilities = TB_ZERO;
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;

    open_screen(&opened, TB_RENDERER_PROFILE_LOW);
    tb_renderer_capabilities_of(opened.renderer, &capabilities);
    TB_TEST_EXPECT_UINT(capabilities.profile, ==, TB_RENDERER_PROFILE_LOW);
    TB_TEST_EXPECT(capabilities.reason[0] != '\0');
    tb_renderer_set_quality(opened.renderer, &quality);
    tb_renderer_quality_of(opened.renderer, &quality);
    TB_TEST_EXPECT_FLOAT(quality.render_scale, ==, TB_RENDERER_LOW_RENDER_SCALE);
    TB_TEST_EXPECT(!quality.temporal_aa);
    TB_TEST_EXPECT_UINT(quality.max_lights, ==, TB_RENDERER_LOW_LIGHTS);
    TB_TEST_EXPECT(!quality.reflections);
    TB_TEST_EXPECT(!capabilities.shadows);
    TB_TEST_EXPECT_UINT(quality.shadow_size, ==, 0);
    TB_TEST_EXPECT_UINT(quality.light_shadows, ==, 0);
    TB_TEST_EXPECT_UINT(quality.occlusion_slices, ==, 0);
    TB_TEST_EXPECT_UINT(quality.reflection_steps, ==, 0);
    TB_TEST_EXPECT_UINT(quality.fog_slices, ==, 0);
    TB_TEST_EXPECT(!capabilities.ray_tracing);
    TB_TEST_EXPECT(capabilities.ray_tracing_reason[0] != '\0');
    draw_frame(&opened);
    close_screen(&opened);
}
