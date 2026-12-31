/* How long a frame takes from its input, reckoned on D3D12 on WARP, whose
 * GPU's times are real: near what a frame can take, whatever the mode and
 * however many frames there were. */
#include "badger/renderer.h"
#include "badger/window.h"

#include "badger/test.h"

#define FRAMES 60
/* Longer than the two frames under way and the one being made could take. */
#define TOO_LONG_SECONDS 5.0

TB_TEST(latency_d3d12, a_frames_time_is_reckoned_whatever_the_mode)
{
    tb_window_system *system = NULL;
    tb_window *window = NULL;
    tb_renderer *renderer = NULL;
    tb_renderer_options options = {0};
    const tb_camera camera = tb_camera_perspective(tb_radians(60.0f));

    if (tb_window_system_open(NULL, &system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(system,
                         TB_TEMPORARY(tb_window_options, .title = "latency", .width = 160,
                                      .height = 120, .fixed_size = true),
                         &window, NULL),
        ==, TB_WINDOW_OK);
    options.window = window;
    options.device = TB_LITERAL(tb_rhi_device_options){.backend = TB_RHI_BACKEND_D3D12,
                                                       .adapter = TB_RHI_ADAPTER_SOFTWARE};
    TB_TEST_REQUIRE_UINT(tb_renderer_create(&options, &renderer, NULL), ==, TB_RHI_OK);
    for (int mode = TB_LATENCY_OFF; mode <= TB_LATENCY_BOOST; mode++)
    {
        tb_renderer_latency_status status = {0};

        TB_TEST_CONTEXT("mode %d", mode);
        tb_renderer_set_latency(renderer, (tb_latency_mode)mode);
        for (int frame = 0; frame < FRAMES; frame++)
        {
            tb_renderer_wait_for_input(renderer);
            TB_TEST_REQUIRE(
                tb_renderer_begin_frame(renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
            TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(renderer), ==, TB_RHI_OK);
        }
        tb_renderer_latency_status_of(renderer, &status);
        TB_TEST_EXPECT_INT(status.mode, ==, mode);
        TB_TEST_EXPECT_FLOAT(status.last.gpu_seconds, >, 0.0);
        TB_TEST_EXPECT_FLOAT(status.last.complete_seconds, >=, status.last.submit_seconds);
        TB_TEST_EXPECT_FLOAT(status.last.complete_seconds, <, TOO_LONG_SECONDS);
    }
    tb_renderer_destroy(renderer);
    tb_window_destroy(window);
    tb_window_system_close(system);
}
