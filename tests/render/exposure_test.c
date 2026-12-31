/* The exposure on the null backend: what is set, how fast an automatic one follows,
 * and that its passes run while it is asked for, each frame after the last. */
#include "badger/renderer.h"
#include "badger/rhi.h"
#include "badger/window.h"
#include "render/renderer_internal.h"

#include "badger/test.h"

#define ERROR 1e-5

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
} screen;

static void open_screen(screen *opened)
{
    tb_renderer_options options = {.profile = TB_RENDERER_PROFILE_FULL};

    *opened = TB_LITERAL(screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(opened->system,
                         TB_TEMPORARY(tb_window_options, .title = "exposure", .width = 160,
                                      .height = 120, .fixed_size = true),
                         &opened->window, NULL),
        ==, TB_WINDOW_OK);
    options.window = opened->window;
    options.device.backend = TB_RHI_BACKEND_NULL;
    TB_TEST_REQUIRE_UINT(tb_renderer_create(&options, &opened->renderer, NULL), ==, TB_RHI_OK);
}

static void close_screen(screen *opened)
{
    tb_renderer_destroy(opened->renderer);
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

static void draw(tb_renderer *renderer)
{
    const tb_camera camera = tb_camera_perspective(tb_radians(60.0f));

    TB_TEST_REQUIRE(tb_renderer_begin_frame(renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(renderer), ==, TB_RHI_OK);
}

/* A renderer begins with none, keeps what it is given, and each stop is twice the
 * light. */
TB_TEST(exposure, it_is_what_was_set)
{
    screen opened = {0};
    tb_renderer_exposure exposure = {0};

    open_screen(&opened);
    tb_renderer_exposure_of(opened.renderer, &exposure);
    TB_TEST_EXPECT(!exposure.automatic);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_renderer_exposure_scale(opened.renderer), 1.0, ERROR);
    exposure.stops = -2.0f;
    exposure.automatic = true;
    exposure.most = 4.0f;
    tb_renderer_set_exposure(opened.renderer, &exposure);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_renderer_exposure_scale(opened.renderer), 0.25, ERROR);
    tb_renderer_exposure_of(opened.renderer, &exposure);
    TB_TEST_EXPECT(exposure.automatic);
    TB_TEST_EXPECT_FLOAT_NEAR(exposure.most, 4.0, ERROR);
    tb_renderer_set_exposure(opened.renderer, NULL);
    tb_renderer_exposure_of(opened.renderer, &exposure);
    TB_TEST_EXPECT(!exposure.automatic);
    TB_TEST_EXPECT_FLOAT_NEAR(exposure.stops, 0.0, ERROR);
    close_screen(&opened);
}

/* It follows by the clock: two halves of a time go as far as the whole, and a speed of
 * 0 is there at once. */
TB_TEST(exposure, it_follows_as_far_however_many_frames_a_time_has)
{
    const double whole = (double)tb_exposure_share(3.0f, 0.5);
    const double half = (double)tb_exposure_share(3.0f, 0.25);

    TB_TEST_EXPECT_FLOAT_NEAR(1.0 - (1.0 - half) * (1.0 - half), whole, ERROR);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_exposure_share(1.0f, 1.0), 0.632121, ERROR);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_exposure_share(3.0f, 0.0), 0.0, ERROR);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_exposure_share(0.0f, 0.0), 1.0, ERROR);
}

/* An automatic one keeps the last frame's to follow from, by turns in two textures;
 * and has none to follow once it was off, or once its device was lost. */
TB_TEST(exposure, an_automatic_one_follows_the_last_frame)
{
    screen opened = {0};
    tb_renderer_exposure exposure = TB_RENDERER_EXPOSURE_INIT;
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    open_screen(&opened);
    draw(opened.renderer);
    TB_TEST_EXPECT(!opened.renderer->exposure_follows);
    TB_TEST_EXPECT_UINT(opened.renderer->exposure_kept[0].generation, ==, 0);
    exposure.automatic = true;
    tb_renderer_set_exposure(opened.renderer, &exposure);
    for (uint32_t frame = 0; frame < 4; frame++)
    {
        const uint32_t written = opened.renderer->exposure_written;

        TB_TEST_CONTEXT("frame %u", frame);
        TB_TEST_EXPECT(opened.renderer->exposure_follows == (frame > 0));
        draw(opened.renderer);
        TB_TEST_EXPECT(opened.renderer->exposure_follows);
        TB_TEST_EXPECT_UINT(opened.renderer->exposure_written, ==, 1u - written);
        TB_TEST_EXPECT_UINT(opened.renderer->exposure_kept[written].generation, !=, 0);
    }
    exposure.automatic = false;
    tb_renderer_set_exposure(opened.renderer, &exposure);
    draw(opened.renderer);
    TB_TEST_EXPECT(!opened.renderer->exposure_follows);
    exposure.automatic = true;
    tb_renderer_set_exposure(opened.renderer, &exposure);
    draw(opened.renderer);
    TB_TEST_REQUIRE(opened.renderer->exposure_follows);
    tb_rhi_device_report_loss(opened.renderer->device);
    TB_TEST_REQUIRE_UINT(tb_renderer_recover_device(opened.renderer, &error), ==, TB_RHI_OK);
    TB_TEST_EXPECT(!opened.renderer->exposure_follows);
    draw(opened.renderer);
    TB_TEST_EXPECT(opened.renderer->exposure_follows);
    close_screen(&opened);
}
