/* NVIDIA Reflex, where the machine has a GPU that runs it and NVIDIA's
 * libraries have been fetched beside the tests (tools/fetch_streamline.py);
 * skipped elsewhere. The driver's own measurements say that it heard of every
 * place in a frame. */
#include "badger/latency.h"
#include "badger/renderer.h"
#include "badger/window.h"

#include "badger/test.h"

#define FRAMES 150
#define TOO_LONG_SECONDS 1.0

/* Reflex, with what it reports seen on the way. */
typedef struct witness
{
    int reported;
    tb_latency_report last;
} witness;

static witness seen;

static bool report_seen(void *state, tb_latency_report *report)
{
    if (!tb_latency_reflex()->report(state, report))
    {
        return false;
    }
    seen.reported++;
    seen.last = *report;
    return true;
}

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
} screen;

static void close_screen(screen *opened)
{
    tb_renderer_destroy(opened->renderer);
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

static void draw_frames(tb_renderer *renderer, int count)
{
    const tb_camera camera = tb_camera_perspective(tb_radians(60.0f));

    for (int frame = 0; frame < count; frame++)
    {
        tb_renderer_wait_for_input(renderer);
        TB_TEST_REQUIRE(
            tb_renderer_begin_frame(renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
        TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(renderer), ==, TB_RHI_OK);
    }
}

/* A renderer on the machine's best GPU with Reflex running, or a skipped
 * case. */
static void open_screen(screen *opened, const tb_latency_reducer *reflex)
{
    tb_renderer_options options = {0};
    tb_renderer_latency_status status = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    *opened = TB_LITERAL(screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(opened->system,
                         TB_TEMPORARY(tb_window_options, .title = "reflex", .width = 320,
                                      .height = 240, .fixed_size = true),
                         &opened->window, NULL),
        ==, TB_WINDOW_OK);
    options.window = opened->window;
    options.device = TB_LITERAL(tb_rhi_device_options){.backend = TB_RHI_BACKEND_D3D12,
                                                       .adapter = TB_RHI_ADAPTER_HIGH_PERFORMANCE};
    if (tb_renderer_create(&options, &opened->renderer, &error) != TB_RHI_OK)
    {
        close_screen(opened);
        TB_TEST_SKIP("no renderer: %s", error.message);
    }
    TB_TEST_REQUIRE(tb_renderer_add_latency_reducer(opened->renderer, reflex));
    tb_renderer_set_latency(opened->renderer, TB_LATENCY_ON);
    draw_frames(opened->renderer, 1);
    tb_renderer_latency_status_of(opened->renderer, &status);
    if (status.running == NULL)
    {
        close_screen(opened);
        TB_TEST_SKIP("no Reflex: %s", status.why_not.message);
    }
}

/* The driver measures frames by the numbers the renderer gave them, in every
 * mode, from their markers. */
TB_TEST(reflex_d3d12, the_driver_measures_every_frame)
{
    tb_latency_reducer watched = *tb_latency_reflex();
    screen opened = {0};

    watched.report = report_seen;
    open_screen(&opened, &watched);
    for (int mode = TB_LATENCY_OFF; mode <= TB_LATENCY_BOOST; mode++)
    {
        tb_renderer_latency_status status = {0};

        TB_TEST_CONTEXT("mode %d", mode);
        seen = TB_LITERAL(witness){0};
        tb_renderer_set_latency(opened.renderer, (tb_latency_mode)mode);
        draw_frames(opened.renderer, FRAMES);
        tb_renderer_latency_status_of(opened.renderer, &status);
        TB_TEST_EXPECT_INT(seen.reported, ==, 1);
        /* Of a frame drawn in this mode, and not one still under way. */
        TB_TEST_EXPECT_UINT(seen.last.frame, >, (uint64_t)FRAMES * (uint64_t)mode);
        TB_TEST_EXPECT_UINT(seen.last.frame, <=, (uint64_t)FRAMES * (uint64_t)(mode + 1) + 1u);
        TB_TEST_EXPECT_FLOAT(seen.last.submit_seconds, >, 0.0);
        TB_TEST_EXPECT_FLOAT(seen.last.gpu_seconds, >, 0.0);
        TB_TEST_EXPECT_FLOAT(seen.last.complete_seconds, >, 0.0);
        TB_TEST_EXPECT_FLOAT(seen.last.complete_seconds, <, TOO_LONG_SECONDS);
        TB_TEST_EXPECT_UINT(status.last.frame, ==, seen.last.frame);
    }
    close_screen(&opened);
}

/* DLSS and Reflex share one Streamline, whichever starts or stops first, and
 * it starts again for the next renderer. */
TB_TEST(reflex_d3d12, it_shares_streamline_with_dlss)
{
    for (int dlss_first = 0; dlss_first < 2; dlss_first++)
    {
        screen opened = {0};
        void *states[2] = {0};
        tb_latency_error why = {0};
        tb_upscaler_error dlss_why = {0};

        TB_TEST_CONTEXT("DLSS first: %d", dlss_first);
        open_screen(&opened, tb_latency_reflex());
        tb_rhi_device *const device = tb_renderer_device(opened.renderer);
        const tb_upscaler *const dlss = tb_upscaler_dlss();
        TB_TEST_REQUIRE_UINT(tb_rhi_wait_idle(device), ==, TB_RHI_OK);
        if (dlss_first == 1)
        {
            TB_TEST_EXPECT(dlss->create(device, NULL, &states[0], &dlss_why));
        }
        TB_TEST_EXPECT(tb_latency_reflex()->create(device, NULL, &states[1], &why));
        if (dlss_first == 0)
        {
            TB_TEST_EXPECT(dlss->create(device, NULL, &states[0], &dlss_why));
        }
        TB_TEST_EXPECT_STRING(why.message, ==, "");
        TB_TEST_EXPECT_STRING(dlss_why.message, ==, "");
        if (states[1] != NULL)
        {
            tb_latency_reflex()->destroy(states[1]);
        }
        draw_frames(opened.renderer, 3);
        TB_TEST_REQUIRE_UINT(tb_rhi_wait_idle(device), ==, TB_RHI_OK);
        if (states[0] != NULL)
        {
            dlss->destroy(states[0]);
        }
        draw_frames(opened.renderer, 3);
        close_screen(&opened);
    }
}
