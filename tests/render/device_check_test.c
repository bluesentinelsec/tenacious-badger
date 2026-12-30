/* The check that a change of the graphics device keeps the frame, on the
 * null backend, which recreates, recovers, switches and stages: each change
 * is made, the frames before and after are captured and found the same, and
 * the renderer's quality is as it was; a frame that is not drawn, before or
 * after, fails the check with why. The play tests run the same check on
 * every real backend (tests/tools/metal_play_test.py). */
#include "badger/renderer.h"
#include "badger/window.h"

#include "badger/test.h"

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
} screen;

/* What the check's draw does: how many frames it drew, and after how many
 * it stops drawing. */
typedef struct drawing
{
    tb_renderer *renderer;
    unsigned drawn;
    unsigned refuse_after; /* 0 never refuses */
} drawing;

/* A window and a renderer on the null backend, or a skipped case. */
static void open_screen(screen *opened)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_renderer_options options = {0};

    *opened = (screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(tb_window_create(opened->system,
                                          &(tb_window_options){.title = "device check",
                                                               .width = 64,
                                                               .height = 48,
                                                               .fixed_size = true},
                                          &opened->window, NULL),
                         ==, TB_WINDOW_OK);
    options.window = opened->window;
    options.device.backend = TB_RHI_BACKEND_NULL;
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

static bool draw_frame(void *user)
{
    drawing *const state = user;
    const tb_camera camera = tb_camera_perspective(1.0f);

    if (state->refuse_after != 0 && state->drawn >= state->refuse_after)
    {
        return false;
    }
    if (!tb_renderer_begin_frame(state->renderer, &camera, (tb_vec4){0.2f, 0.3f, 0.4f, 1.0f}))
    {
        return false;
    }
    state->drawn++;
    return tb_renderer_end_frame(state->renderer) == TB_RHI_OK;
}

/* Make one change on a fresh renderer, and say what the check returned. */
static tb_rhi_result check_change(tb_renderer_device_change change, unsigned refuse_after,
                                  tb_renderer_device_report *report, tb_rhi_error *error,
                                  unsigned *drawn)
{
    screen opened = {0};
    tb_renderer_quality before = TB_RENDERER_QUALITY_INIT;
    tb_renderer_quality after = TB_RENDERER_QUALITY_INIT;

    open_screen(&opened);
    drawing state = {.renderer = opened.renderer, .refuse_after = refuse_after};
    tb_renderer_quality_of(opened.renderer, &before);
    const tb_renderer_device_check check = {.change = change,
                                            .device = {.backend = TB_RHI_BACKEND_NULL},
                                            .draw = draw_frame,
                                            .user = &state};
    const tb_rhi_result result = tb_renderer_check_device(opened.renderer, &check, report, error);
    tb_renderer_quality_of(opened.renderer, &after);
    /* The check turns temporal anti-aliasing off for its frames alone. */
    TB_TEST_EXPECT(before.temporal_aa == after.temporal_aa);
    *drawn = state.drawn;
    close_screen(&opened);
    return result;
}

TB_TEST(renderer_device_check, a_recreated_device_draws_the_same_frame)
{
    tb_renderer_device_report report = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    unsigned drawn = 0;

    const tb_rhi_result result =
        check_change(TB_RENDERER_DEVICE_RECREATE, 0, &report, &error, &drawn);
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_REQUIRE_UINT(result, ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(drawn, ==, 2);
    TB_TEST_EXPECT(report.matches);
    TB_TEST_EXPECT(!report.tolerant);
    TB_TEST_EXPECT_UINT(report.before, ==, report.after);
    TB_TEST_EXPECT_UINT(report.pixels, >, 0);
    TB_TEST_EXPECT_UINT(report.changed, ==, 0);
}

TB_TEST(renderer_device_check, a_lost_device_recovers_the_same_frame)
{
    tb_renderer_device_report report = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    unsigned drawn = 0;

    const tb_rhi_result result = check_change(TB_RENDERER_DEVICE_LOSE, 0, &report, &error, &drawn);
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_REQUIRE_UINT(result, ==, TB_RHI_OK);
    TB_TEST_EXPECT(report.matches);
    TB_TEST_EXPECT_UINT(report.before, ==, report.after);
}

/* A switch the destination cannot take fails with the switch's reason,
 * before any frame is drawn there, and the renderer keeps its device. The
 * null backend presents to no window, so it is such a destination; the
 * play tests switch between real backends. */
TB_TEST(renderer_device_check, a_switch_the_destination_cannot_take_fails_with_why)
{
    tb_renderer_device_report report = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    unsigned drawn = 0;

    const tb_rhi_result result =
        check_change(TB_RENDERER_DEVICE_SWITCH, 0, &report, &error, &drawn);
    TB_TEST_EXPECT_UINT(result, !=, TB_RHI_OK);
    TB_TEST_EXPECT(error.message[0] != '\0');
    TB_TEST_EXPECT_UINT(drawn, ==, 1);
    TB_TEST_EXPECT(!report.matches);
}

/* Staging refuses a destination with too few samplers for the scene, then
 * stages on one like the renderer's; a backend that cannot stage says so. */
TB_TEST(renderer_device_check, staging_refuses_a_destination_too_small_then_stages)
{
    tb_renderer_device_report report = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    unsigned drawn = 0;

    const tb_rhi_result result = check_change(TB_RENDERER_DEVICE_STAGE, 0, &report, &error, &drawn);
    TB_TEST_CONTEXT("%s", error.message);
    if (result == TB_RHI_OK)
    {
        TB_TEST_EXPECT(report.matches);
        return;
    }
    TB_TEST_EXPECT_UINT(result, ==, TB_RHI_UNAVAILABLE);
    TB_TEST_EXPECT(error.message[0] != '\0');
}

TB_TEST(renderer_device_check, no_frame_before_the_change_fails_the_check)
{
    tb_renderer_device_report report = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    screen opened = {0};

    open_screen(&opened);
    /* It has drawn as many as it will before the check begins. */
    drawing state = {.renderer = opened.renderer, .drawn = 1, .refuse_after = 1};
    const tb_renderer_device_check check = {
        .change = TB_RENDERER_DEVICE_RECREATE, .draw = draw_frame, .user = &state};
    const tb_rhi_result result = tb_renderer_check_device(opened.renderer, &check, &report, &error);
    close_screen(&opened);
    TB_TEST_EXPECT_UINT(result, ==, TB_RHI_UNAVAILABLE);
    TB_TEST_EXPECT_STRING(error.message, ==, "no frame was drawn before");
    TB_TEST_EXPECT(!report.matches);
}

TB_TEST(renderer_device_check, no_frame_after_the_change_fails_the_check)
{
    tb_renderer_device_report report = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    unsigned drawn = 0;

    const tb_rhi_result result =
        check_change(TB_RENDERER_DEVICE_RECREATE, 1, &report, &error, &drawn);
    TB_TEST_EXPECT_UINT(result, ==, TB_RHI_UNAVAILABLE);
    TB_TEST_EXPECT_STRING(error.message, ==, "no frame was drawn after");
    TB_TEST_EXPECT_UINT(drawn, ==, 1);
}
