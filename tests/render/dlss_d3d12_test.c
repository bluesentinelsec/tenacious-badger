/* DLSS on the machine's own GPU, where it is a GeForce RTX and NVIDIA's
 * libraries have been fetched beside the tests (tools/fetch_streamline.py);
 * skipped elsewhere, in CI too. A yard of thin turned blocks upscaled from
 * half the size is compared with the same drawn at twice the size, which is
 * how a wrong sign of the jitter or the motion shows; and DLSS stops and
 * starts again with its renderer. */
#include "badger/light.h"
#include "badger/memory.h"
#include "badger/renderer.h"
#include "badger/str.h"
#include "badger/upscaler.h"
#include "badger/window.h"

#include "badger/test.h"

#include <math.h>
#include <string.h>

#define WIDTH 640u
#define HEIGHT 360u
/* Frames for a history to gather all of the jitter's samples, twice. */
#define SETTLED_FRAMES 64

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_mesh *cube;
} screen;

static void close_screen(screen *opened)
{
    if (opened->cube != NULL)
    {
        tb_mesh_destroy(opened->renderer, opened->cube);
    }
    tb_renderer_destroy(opened->renderer);
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

/* A window and a renderer on the GPU with DLSS, or a skipped case. */
static void open_screen(screen *opened)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_upscaler_error why = {0};
    tb_renderer_options options = {.profile = TB_RENDERER_PROFILE_FULL};

    *opened = TB_LITERAL(screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(opened->system,
                         TB_TEMPORARY(tb_window_options, .title = "dlss", .width = WIDTH,
                                      .height = HEIGHT, .fixed_size = true),
                         &opened->window, NULL),
        ==, TB_WINDOW_OK);
    options.window = opened->window;
    options.device = TB_LITERAL(tb_rhi_device_options){.backend = TB_RHI_BACKEND_D3D12,
                                                       .adapter = TB_RHI_ADAPTER_HIGH_PERFORMANCE,
                                                       .validation = true};
    if (tb_renderer_create(&options, &opened->renderer, &error) != TB_RHI_OK)
    {
        tb_window_destroy(opened->window);
        tb_window_system_close(opened->system);
        TB_TEST_SKIP("no renderer: %s", error.message);
    }
    TB_TEST_REQUIRE(tb_renderer_add_upscaler(opened->renderer, tb_upscaler_dlss()));
    if (!tb_renderer_upscaler_available(opened->renderer, "dlss", &why))
    {
        close_screen(opened);
        TB_TEST_SKIP("no DLSS: %s", why.message);
    }
    opened->cube = tb_mesh_create_shape(opened->renderer, TB_MESH_CUBE, 0);
}

/* Draw frames of a lattice of thin blocks, each turned its own way, under a
 * camera that moves aside by `pan` meters a frame, and up by half of it, and
 * ends in one place. */
static void draw_blocks(screen *opened, int frames, float pan)
{
    for (int frame = 0; frame < frames; frame++)
    {
        const float aside = pan * (float)(frame + 1 - frames);
        tb_camera camera = tb_camera_perspective(tb_radians(50.0f));

        TB_TEST_REQUIRE(tb_camera_look_at(&camera, TB_LITERAL(tb_vec3){aside, aside * 0.5f, 8},
                                          TB_LITERAL(tb_vec3){aside, aside * 0.5f, 0}));
        TB_TEST_REQUIRE(tb_renderer_begin_frame(opened->renderer, &camera,
                                                TB_LITERAL(tb_vec4){0.02f, 0.02f, 0.02f, 1}));
        for (int index = 0; index < 91; index++)
        {
            const tb_vec3 at = {(float)(index % 13 - 6), (float)(index / 13 - 3), 0.0f};
            const tb_quat turn =
                tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){0, 0, 1}, 0.35f * (float)index);
            tb_renderer_draw_mesh_shaded(
                opened->renderer, opened->cube,
                tb_mat4_from_trs(at, turn, TB_LITERAL(tb_vec3){0.8f, 0.05f, 0.05f}),
                TB_LITERAL(tb_vec4){0.6f, 0.6f, 0.6f, 1}, TB_MESH_FLAT);
        }
        if (frame + 1 == frames)
        {
            tb_renderer_capture_next_frame(opened->renderer);
        }
        TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    }
}

/* Draw still frames of a wall that a block before it shadows. */
static void draw_wall(screen *opened, int frames)
{
    tb_camera camera = tb_camera_perspective(tb_radians(50.0f));

    TB_TEST_REQUIRE(
        tb_camera_look_at(&camera, TB_LITERAL(tb_vec3){0, 0, 8}, TB_LITERAL(tb_vec3){0, 0, 0}));
    for (int frame = 0; frame < frames; frame++)
    {
        TB_TEST_REQUIRE(tb_renderer_begin_frame(opened->renderer, &camera,
                                                TB_LITERAL(tb_vec4){0.02f, 0.02f, 0.02f, 1}));
        tb_renderer_draw_mesh(opened->renderer, opened->cube,
                              tb_mat4_from_trs(TB_LITERAL(tb_vec3){0, 0, -1}, tb_quat_identity(),
                                               TB_LITERAL(tb_vec3){20.0f, 20.0f, 1.0f}),
                              TB_LITERAL(tb_vec4){0.6f, 0.4f, 0.3f, 1});
        tb_renderer_draw_mesh(opened->renderer, opened->cube,
                              tb_mat4_from_trs(TB_LITERAL(tb_vec3){0.5f, 0.5f, 1.5f},
                                               tb_quat_identity(),
                                               TB_LITERAL(tb_vec3){1.5f, 1.5f, 1.5f}),
                              TB_LITERAL(tb_vec4){0.2f, 0.5f, 0.7f, 1});
        if (frame + 1 == frames)
        {
            tb_renderer_capture_next_frame(opened->renderer);
        }
        TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    }
}

/* The root of the mean square of a capture's difference from a reference of
 * its size, in the green of 0 to 255. */
static float difference(const uint8_t *pixels, const uint8_t *reference, size_t count)
{
    double sum = 0.0;

    for (size_t index = 0; index < count; index++)
    {
        const double apart = (double)pixels[index * 4u + 1u] - (double)reference[index * 4u + 1u];
        sum += apart * apart;
    }
    return (float)sqrt(sum / (double)count);
}

/* Upscaled from half the size, a still view and a moving one are nearly the
 * picture drawn at twice the size. */
TB_TEST(dlss_d3d12, it_gathers_the_detail_of_the_frames_before)
{
    screen opened = {0};
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    tb_renderer_upscaler_status status = {0};
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t drawn_width = 0;
    uint32_t drawn_height = 0;

    open_screen(&opened);
    quality.render_scale = 2.0f;
    quality.temporal_aa = true;
    tb_renderer_set_quality(opened.renderer, &quality);
    draw_blocks(&opened, SETTLED_FRAMES, 0.0f);
    const uint8_t *captured = tb_renderer_captured(opened.renderer, &width, &height);
    TB_TEST_REQUIRE(captured != NULL);
    const size_t count = (size_t)width * height;
    uint8_t *const reference = (uint8_t *)tb_malloc(count * 4u);
    memcpy(reference, captured, count * 4u);

    quality = TB_LITERAL(tb_renderer_quality) TB_RENDERER_QUALITY_INIT;
    quality.upscaler = "dlss";
    quality.upscaler_mode = TB_UPSCALER_MODE_PERFORMANCE;
    tb_renderer_set_quality(opened.renderer, &quality);
    draw_blocks(&opened, 1, 0.0f);
    tb_renderer_upscaler_status_of(opened.renderer, &status);
    TB_TEST_EXPECT_STRING(status.why_not.message, ==, "");
    TB_TEST_REQUIRE(status.running == tb_upscaler_dlss());
    tb_renderer_render_size(opened.renderer, &drawn_width, &drawn_height);
    TB_TEST_EXPECT_UINT(drawn_width, ==, width / 2u);
    TB_TEST_EXPECT_UINT(drawn_height, ==, height / 2u);
    const float first =
        difference(tb_renderer_captured(opened.renderer, &width, &height), reference, count);

    draw_blocks(&opened, SETTLED_FRAMES, 0.0f);
    const float still =
        difference(tb_renderer_captured(opened.renderer, &width, &height), reference, count);
    draw_blocks(&opened, SETTLED_FRAMES, 0.013f);
    const float moving =
        difference(tb_renderer_captured(opened.renderer, &width, &height), reference, count);
    /* On an RTX 4090 with Streamline 2.14.16: 4.7 still and 6.2 moving.
     * With the jitter's x, its y or the motion of the other sign, one or both
     * are over 7. */
    TB_TEST_EXPECT_FLOAT(first, >, still);
    TB_TEST_EXPECT_FLOAT(still, <, 6.0f);
    TB_TEST_EXPECT_FLOAT(moving, <, 6.7f);
    tb_free(reference);
    close_screen(&opened);
}

/* Where rays are traced, Ray Reconstruction makes nearly the picture that the
 * engine's denoiser does of a lit wall with a shadow on it, at every mode, and
 * gives way to DLSS alone and comes back. */
TB_TEST(dlss_d3d12, it_denoises_what_rays_trace)
{
    screen opened = {0};
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    tb_renderer_capabilities capabilities = TB_ZERO;
    tb_renderer_upscaler_status status = {0};
    tb_light sun = TB_LIGHT_INIT;
    uint32_t width = 0;
    uint32_t height = 0;
    uint8_t *reference = NULL;

    open_screen(&opened);
    tb_renderer_capabilities_of(opened.renderer, &capabilities);
    if (!capabilities.ray_tracing)
    {
        close_screen(&opened);
        TB_TEST_SKIP("no rays here: %s", capabilities.ray_tracing_reason);
    }
    sun.kind = TB_LIGHT_DIRECTIONAL;
    sun.direction = TB_LITERAL(tb_vec3){-0.5f, -0.5f, -1.0f};
    TB_TEST_REQUIRE(tb_renderer_add_light(opened.renderer, &sun).id != 0);
    quality.upscaler = "dlss";
    quality.ray_shadows = true;
    quality.ray_reflections = true;
    quality.ray_bounce = true;
    quality.path_tracing = true;
    for (int mode = -1; mode < (int)TB_UPSCALER_MODE_COUNT; mode++)
    {
        const bool engine = mode < 0;
        quality.ray_reconstruction = !engine;
        quality.upscaler_mode = engine ? TB_UPSCALER_MODE_NATIVE : (tb_upscaler_mode)mode;
        tb_renderer_set_quality(opened.renderer, &quality);
        draw_wall(&opened, SETTLED_FRAMES);
        tb_renderer_upscaler_status_of(opened.renderer, &status);
        TB_TEST_EXPECT_STRING(status.why_not.message, ==, "");
        TB_TEST_REQUIRE(status.running != NULL);
        const uint8_t *const pixels = tb_renderer_captured(opened.renderer, &width, &height);
        const size_t count = (size_t)width * height;
        TB_TEST_REQUIRE(pixels != NULL);
        if (engine)
        {
            TB_TEST_EXPECT(!status.denoised);
            reference = (uint8_t *)tb_malloc(count * 4u);
            memcpy(reference, pixels, count * 4u);
            continue;
        }
        if (!status.denoised)
        {
            tb_free(reference);
            close_screen(&opened);
            TB_TEST_SKIP("no Ray Reconstruction here");
        }
        TB_TEST_CONTEXT("mode %d", mode);
        TB_TEST_EXPECT_FLOAT(difference(pixels, reference, count), <, 12.0f);
    }
    tb_free(reference);
    close_screen(&opened);
}

/* Every mode draws, with frames of the engine's own between them; and it stops
 * and starts again in a renderer after another, even when its size changed in
 * the last frames, which is when Streamline's own shutdown faults. */
TB_TEST(dlss_d3d12, it_draws_every_mode_and_starts_again)
{
    for (int round = 0; round < 2; round++)
    {
        screen opened = {0};
        tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
        tb_renderer_upscaler_status status = {0};

        open_screen(&opened);
        for (int mode = 0; mode < (int)TB_UPSCALER_MODE_COUNT; mode++)
        {
            quality.upscaler = "dlss";
            quality.upscaler_mode = (tb_upscaler_mode)mode;
            tb_renderer_set_quality(opened.renderer, &quality);
            draw_blocks(&opened, 2, 0.0f);
            tb_renderer_upscaler_status_of(opened.renderer, &status);
            TB_TEST_EXPECT_STRING(status.why_not.message, ==, "");
            TB_TEST_EXPECT(status.running != NULL);
            quality.upscaler = NULL;
            tb_renderer_set_quality(opened.renderer, &quality);
            if (mode + 1 < (int)TB_UPSCALER_MODE_COUNT)
            {
                draw_blocks(&opened, 1, 0.0f);
            }
        }
        close_screen(&opened);
    }
}
