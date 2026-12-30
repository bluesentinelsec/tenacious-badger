/* DLSS Frame Generation, where the machine has a GPU that runs it and NVIDIA's
 * libraries have been fetched beside the tests (tools/fetch_streamline.py);
 * skipped elsewhere. NVIDIA's own count of the frames it showed says that it
 * made some, and Streamline's log that it was used as it asks. */
#include "badger/canvas.h"
#include "badger/fmt.h"
#include "badger/frame_generator.h"
#include "badger/latency.h"
#include "badger/log.h"
#include "badger/platform.h"
#include "badger/renderer.h"
#include "badger/str.h"
#include "badger/upscaler.h"
#include "badger/window.h"

#include "badger/test.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

/* Frames after which a window has settled and the generator has begun, which
 * takes it about a third of a second. */
#define SETTLED 45
#define FRAME_NANOSECONDS 14000000u
#define FRAMES 60
#define WIDTH 1280
#define HEIGHT 720
#define RESIZES 40
#define TOO_SMALL 50u
/* Shown, of a hundred rendered. */
#define MOST_OF_THEM 180
#define LOGGER "generated"

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_log_handler *handler;
} screen;

/* The most frames it says it makes in a window that is too small. */
static uint32_t most_of_too_small;

static uint32_t watched_most(void *state, uint32_t width, uint32_t height)
{
    const uint32_t most = tb_frame_generator_dlss()->most(state, width, height);

    most_of_too_small = tb_frame_generator_dlss()->most(state, width, TOO_SMALL);
    return most;
}

static tb_frame_generator watched;

/* What NVIDIA's pacer may say, once, when it hears that a frame was shown which
 * was presented before the swap chain changed. Nothing is lost by it. */
#define LATE_FLIP "Flip queue is empty"

/* The first other error logged, by Streamline above all; empty for none. */
static char first_error[512];

static bool hear(void *context, const tb_log_record *record, const char *text, size_t length)
{
    (void)context;
    if (record->level >= TB_LOG_ERROR && first_error[0] == '\0' &&
        tb_str_find(text, 0, length, LATE_FLIP) == TB_STR_NOT_FOUND)
    {
        (void)tb_fmt_buffer(first_error, sizeof(first_error), "%.*s", (int)length, text);
    }
    return true;
}

static void close_screen(screen *opened)
{
    tb_renderer_destroy(opened->renderer);
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
    (void)tb_log_remove_handler(tb_log_get(LOGGER), opened->handler);
    tb_log_handler_release(opened->handler);
    tb_log_shutdown();
}

static tb_renderer_generation_status status_of(const tb_renderer *renderer)
{
    tb_renderer_generation_status status = {0};

    tb_renderer_generation_status_of(renderer, &status);
    return status;
}

/* A camera that goes aside, so that there is motion to make frames by, over
 * an interface that stays. */
static void draw_frames(const screen *opened, int count, bool hold)
{
    tb_camera camera = tb_camera_perspective(tb_radians(60.0f));
    tb_renderer *const renderer = opened->renderer;

    for (int frame = 0; frame < count; frame++)
    {
        tb_window_event event = TB_ZERO;

        while (tb_window_system_poll(opened->system, &event))
        {
            continue;
        }
        camera.position.x = 0.01f * (float)frame;
        if (hold)
        {
            tb_renderer_hold_frame_generation(renderer);
        }
        /* Frames that come faster than the display shows them leave no place
         * for one between. */
        tb_platform_sleep(FRAME_NANOSECONDS);
        tb_renderer_wait_for_input(renderer);
        if (!tb_renderer_begin_frame(renderer, &camera, TB_LITERAL(tb_vec4){0, 0.2f, 0, 1}))
        {
            continue;
        }
        tb_canvas_fill_rect(renderer, TB_LITERAL(tb_canvas_rect){20, 20, 100, 40},
                            TB_LITERAL(tb_vec4){1, 1, 1, 1});
        TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(renderer), ==, TB_RHI_OK);
    }
}

/* NVIDIA makes frames for the window in front alone. */
static void skip_if_behind(screen *opened)
{
    tb_window_native native = TB_ZERO;

    tb_window_native_of(opened->window, &native);
    if (GetForegroundWindow() != (HWND)native.window)
    {
        close_screen(opened);
        TB_TEST_SKIP("another window is in front");
    }
}

/* A renderer on the machine's best GPU with the generator running, or a
 * skipped case. */
static void open_screen(screen *opened, bool with_reflex)
{
    tb_renderer_options options = {.log = tb_log_get(LOGGER), .profile = TB_RENDERER_PROFILE_FULL};
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    first_error[0] = '\0';
    watched = *tb_frame_generator_dlss();
    watched.most = watched_most;
    most_of_too_small = UINT32_MAX;
    *opened = TB_LITERAL(screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(tb_window_create(opened->system,
                                          TB_TEMPORARY(tb_window_options, .title = "generated",
                                                       .width = WIDTH, .height = HEIGHT),
                                          &opened->window, NULL),
                         ==, TB_WINDOW_OK);
    opened->handler = tb_log_handler_create(hear, NULL, NULL);
    TB_TEST_REQUIRE_INT(tb_log_add_handler(tb_log_get(LOGGER), opened->handler), ==, TB_LOG_OK);
    options.window = opened->window;
    options.device = TB_LITERAL(tb_rhi_device_options){.backend = TB_RHI_BACKEND_D3D12,
                                                       .adapter = TB_RHI_ADAPTER_HIGH_PERFORMANCE,
                                                       .validation = true};
    if (tb_renderer_create(&options, &opened->renderer, &error) != TB_RHI_OK)
    {
        close_screen(opened);
        TB_TEST_SKIP("no renderer: %s", error.message);
    }
    quality.temporal_aa = true;
    tb_renderer_set_quality(opened->renderer, &quality);
    TB_TEST_REQUIRE(tb_renderer_add_upscaler(opened->renderer, tb_upscaler_dlss()));
    if (with_reflex)
    {
        TB_TEST_REQUIRE(tb_renderer_add_latency_reducer(opened->renderer, tb_latency_reflex()));
    }
    TB_TEST_REQUIRE(tb_renderer_add_frame_generator(opened->renderer, &watched));
    tb_renderer_set_frame_generation(opened->renderer, TB_FRAME_GENERATION_2X);
    draw_frames(opened, 2, false);
    const tb_renderer_generation_status status = status_of(opened->renderer);
    if (status.running == NULL)
    {
        close_screen(opened);
        TB_TEST_SKIP("no frame generation: %s", status.why_not.message);
    }
}

/* Draw frames, and find how many were shown for each hundred rendered. */
static int shown_of_hundred(screen *opened, int count, bool hold)
{
    const tb_renderer_generation_status before = status_of(opened->renderer);

    draw_frames(opened, count, hold);
    skip_if_behind(opened);
    const tb_renderer_generation_status after = status_of(opened->renderer);
    TB_TEST_EXPECT_STRING(after.why_not.message, ==, "");
    TB_TEST_EXPECT(after.running != NULL);
    return (int)((after.shown - before.shown) * 100u / (after.rendered - before.rendered));
}

/* Between two rendered frames one is shown that was not, but for a few that
 * would have come too late; and none in a pause, after which it goes on. */
TB_TEST(dlss_generator_d3d12, it_shows_a_frame_between_two)
{
    screen opened = {0};

    open_screen(&opened, true);
    draw_frames(&opened, SETTLED, false);
    TB_TEST_EXPECT_INT(shown_of_hundred(&opened, FRAMES, false), >=, MOST_OF_THEM);
    TB_TEST_EXPECT_UINT(most_of_too_small, ==, 0u);
    /* The first held frame's count may still have one of before it. */
    draw_frames(&opened, 1, true);
    TB_TEST_EXPECT_INT(shown_of_hundred(&opened, FRAMES, true), ==, 100);
    draw_frames(&opened, 2, false);
    TB_TEST_EXPECT_INT(shown_of_hundred(&opened, FRAMES, false), >=, MOST_OF_THEM);
    close_screen(&opened);
    TB_TEST_EXPECT_STRING(first_error, ==, "");
}

/* It is turned off and on while the game runs, the swap chain made again each
 * time, with DLSS upscaling and without, and with low latency asked for or
 * turned on for it alone. */
TB_TEST(dlss_generator_d3d12, it_is_turned_off_and_on)
{
    screen opened = {0};

    open_screen(&opened, true);
    for (int round = 0; round < 4; round++)
    {
        tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;

        TB_TEST_CONTEXT("round %d", round);
        tb_renderer_set_latency(opened.renderer, round % 2 == 0 ? TB_LATENCY_ON : TB_LATENCY_OFF);
        quality.temporal_aa = true;
        quality.upscaler = round % 2 == 0 ? "dlss" : NULL;
        quality.upscaler_mode = TB_UPSCALER_MODE_PERFORMANCE;
        tb_renderer_set_quality(opened.renderer, &quality);
        tb_renderer_set_frame_generation(opened.renderer, TB_FRAME_GENERATION_OFF);
        draw_frames(&opened, SETTLED, false);
        TB_TEST_EXPECT(status_of(opened.renderer).running == NULL);
        tb_renderer_set_frame_generation(opened.renderer, round < 2 ? TB_FRAME_GENERATION_2X
                                                                    : TB_FRAME_GENERATION_AUTO);
        draw_frames(&opened, SETTLED, false);
        /* In automatic it makes none where it finds they would not help. */
        TB_TEST_EXPECT_INT(shown_of_hundred(&opened, FRAMES, false), >=,
                           round < 2 ? MOST_OF_THEM : 100);
    }
    close_screen(&opened);
    TB_TEST_EXPECT_STRING(first_error, ==, "");
}

/* A window dragged by its border, one frame a size, then large again, with
 * vertical sync and without. */
TB_TEST(dlss_generator_d3d12, it_outlives_a_window_that_changes)
{
    tb_window_native native = TB_ZERO;
    screen opened = {0};

    open_screen(&opened, true);
    draw_frames(&opened, SETTLED, false);
    tb_window_native_of(opened.window, &native);
    for (int step = 0; step < RESIZES; step++)
    {
        /* Every size a few frames long enough, at times, to begin again. */
        TB_TEST_REQUIRE(SetWindowPos((HWND)native.window, NULL, 0, 0, WIDTH - step * 8,
                                     HEIGHT + step * 4, SWP_NOMOVE | SWP_NOZORDER) != 0);
        draw_frames(&opened, step % 10 == 9 ? SETTLED : 1, false);
    }
    TB_TEST_EXPECT_INT(shown_of_hundred(&opened, FRAMES, false), >=, MOST_OF_THEM);
    for (int vsync = 0; vsync < 2; vsync++)
    {
        tb_renderer_set_vsync(opened.renderer, vsync == 0);
        TB_TEST_REQUIRE(SetWindowPos((HWND)native.window, NULL, 0, 0, WIDTH, HEIGHT,
                                     SWP_NOMOVE | SWP_NOZORDER) != 0);
        draw_frames(&opened, SETTLED, false);
        TB_TEST_EXPECT_INT(shown_of_hundred(&opened, FRAMES, false), >=, MOST_OF_THEM);
    }
    close_screen(&opened);
    TB_TEST_EXPECT_STRING(first_error, ==, "");
}

/* Without Reflex, which it needs, it stops and says so, and the rendered
 * frames go on. */
TB_TEST(dlss_generator_d3d12, it_says_that_reflex_is_missing)
{
    screen opened = {0};

    open_screen(&opened, false);
    draw_frames(&opened, SETTLED, false);
    const tb_renderer_generation_status status = status_of(opened.renderer);
    TB_TEST_EXPECT(status.running == NULL);
    TB_TEST_EXPECT(tb_str_find(status.why_not.message, 0, TB_STR_END, "Reflex") !=
                   TB_STR_NOT_FOUND);
    close_screen(&opened);
}
