/* The picture as it is seen, on D3D12, D3D11, OpenGL and the software renderer: bloom
 * leaves an even scene as it is, glows about what is brighter than white, by how much
 * and as widely as it is asked to, and is the quality's to turn off. */
#include "badger/material.h"
#include "badger/picture.h"
#include "badger/renderer.h"
#include "badger/window.h"
#include "engine_test.h"

#include "golden.h"
#include "tb_test.h"

#include <stdlib.h>

static tb_rhi_backend tb_test_backend = TB_RHI_BACKEND_D3D12;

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

static void close_screen(screen *opened)
{
    tb_mesh_destroy(opened->renderer, opened->quad);
    tb_renderer_destroy(opened->renderer);
    (void)tb_log_shutdown();
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

static void ask(screen *opened, bool bloom)
{
    tb_renderer_set_quality(
        opened->renderer,
        &(tb_renderer_quality){.render_scale = 1.0f, .max_lights = 16, .bloom = bloom});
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

    *opened = (screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    opened->window = golden_window(opened->system, "picture");
    opened->log = tb_engine_test_log("test.picture", hear, NULL);
    options.window = opened->window;
    options.log = opened->log;
    options.device = (tb_rhi_device_options){.backend = tb_test_backend,
                                             .adapter = tb_test_backend == TB_RHI_BACKEND_OPENGL
                                                            ? TB_RHI_ADAPTER_HIGH_PERFORMANCE
                                                            : TB_RHI_ADAPTER_SOFTWARE,
                                             .validation = true};
    if (tb_renderer_create(&options, &opened->renderer, &error) != TB_RHI_OK)
    {
        (void)tb_log_shutdown();
        tb_window_destroy(opened->window);
        tb_window_system_close(opened->system);
        TB_TEST_SKIP("no renderer: %s", error.message);
    }
    opened->quad = tb_mesh_create(opened->renderer, vertices, 4, indices, 6);
    ask(opened, true);
}

/* Draw a frame of a gray, with a lamp of a brightness in the middle, a tenth of the
 * picture's height, where that is over 0. The pixels are the renderer's until its next. */
static const uint8_t *draw(screen *opened, float gray, float lamp)
{
    const tb_camera camera = tb_camera_orthographic(2.0f);
    const uint8_t *pixels = NULL;
    tb_material *material = NULL;
    uint32_t width = 0;
    uint32_t height = 0;

    material = tb_material_create(opened->renderer,
                                  &(tb_material_desc){.base_color_factor = {0, 0, 0, 1},
                                                      .roughness = 1.0f,
                                                      .emissive_factor = {lamp, lamp, lamp}});
    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(
        tb_renderer_begin_frame(opened->renderer, &camera, (tb_vec4){gray, gray, gray, 1}));
    if (lamp > 0.0f)
    {
        tb_renderer_draw_mesh_material(opened->renderer, opened->quad,
                                       tb_mat4_scaling((tb_vec3){0.1f, 0.1f, 1.0f}), material);
    }
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    pixels = tb_renderer_captured(opened->renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    TB_TEST_REQUIRE_UINT(width, ==, GOLDEN_WIDTH);
    TB_TEST_REQUIRE_UINT(height, ==, GOLDEN_HEIGHT);
    tb_material_destroy(opened->renderer, material);
    return pixels;
}

/* The green of a pixel so far right and down of the middle. */
static int green(const uint8_t *pixels, int right, int down)
{
    const size_t x = (size_t)((int)(GOLDEN_WIDTH / 2u) + right);
    const size_t y = (size_t)((int)(GOLDEN_HEIGHT / 2u) + down);

    return pixels[(y * GOLDEN_WIDTH + x) * 4u + 1u];
}

static void bloom_glows_about_what_is_bright_case(void)
{
    screen opened = {0};
    tb_picture picture = {.bloom = 0.1f, .bloom_width = 0.5f};
    const uint8_t *pixels = NULL;
    int near = 0;
    int far = 0;

    open_screen(&opened);
    pixels = draw(&opened, 0.0f, 20.0f);
    TB_TEST_EXPECT_INT(green(pixels, 14, 0), ==, 0);
    TB_TEST_EXPECT_INT(green(pixels, 0, 0), ==, 255);
    const int even = green(draw(&opened, 0.25f, 0.0f), 0, 0);

    tb_renderer_set_picture(opened.renderer, &picture);
    pixels = draw(&opened, 0.25f, 0.0f);
    TB_TEST_EXPECT(abs(green(pixels, 0, 0) - even) <= 1);
    TB_TEST_EXPECT(abs(green(pixels, -(int)(GOLDEN_WIDTH / 2u), 0) - even) <= 1);

    /* The glow is dimmer the farther from the lamp, and alike on every side. */
    pixels = draw(&opened, 0.0f, 20.0f);
    near = green(pixels, 14, 0);
    far = green(pixels, 40, 0);
    TB_TEST_CONTEXT("near %d, far %d", near, far);
    TB_TEST_EXPECT_INT(near, >, far + 8);
    TB_TEST_EXPECT(abs(green(pixels, -15, 0) - near) <= 4);
    TB_TEST_EXPECT(abs(green(pixels, 0, 14) - near) <= 4);
    TB_TEST_EXPECT(abs(green(pixels, 0, -15) - near) <= 4);

    /* A wider one reaches farther. */
    picture.bloom_width = 0.95f;
    tb_renderer_set_picture(opened.renderer, &picture);
    pixels = draw(&opened, 0.0f, 20.0f);
    TB_TEST_CONTEXT("far %d, was %d", green(pixels, 40, 0), far);
    TB_TEST_EXPECT_INT(green(pixels, 40, 0), >, far + 8);

    /* What is dim does not glow. */
    pixels = draw(&opened, 0.0f, 0.05f);
    TB_TEST_EXPECT_INT(green(pixels, 14, 0), <=, 4);

    ask(&opened, false);
    pixels = draw(&opened, 0.0f, 20.0f);
    TB_TEST_EXPECT_INT(green(pixels, 14, 0), ==, 0);
    close_screen(&opened);
}

TB_TEST(picture_frame, bloom_glows_about_what_is_bright_on_d3d12)
{
    tb_test_backend = TB_RHI_BACKEND_D3D12;
    golden_skip_without_backend(tb_test_backend);
    bloom_glows_about_what_is_bright_case();
}

TB_TEST(picture_frame, bloom_glows_about_what_is_bright_on_d3d11)
{
    tb_test_backend = TB_RHI_BACKEND_D3D11;
    golden_skip_without_backend(tb_test_backend);
    bloom_glows_about_what_is_bright_case();
}

TB_TEST(picture_frame, bloom_glows_about_what_is_bright_on_opengl)
{
    tb_test_backend = TB_RHI_BACKEND_OPENGL;
    golden_skip_without_backend(tb_test_backend);
    bloom_glows_about_what_is_bright_case();
}

TB_TEST(picture_frame, bloom_glows_about_what_is_bright_on_software)
{
    tb_test_backend = TB_RHI_BACKEND_SOFTWARE;
    bloom_glows_about_what_is_bright_case();
}
