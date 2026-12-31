/* High dynamic range output on the null backend, whose display shows it: what is
 * asked for, what is told of it, the passes of its frames, and what a capture
 * makes of HDR10. */
#include "badger/canvas.h"
#include "badger/engine_settings.h"
#include "badger/render_graph.h"
#include "badger/renderer.h"
#include "badger/rhi.h"
#include "badger/str.h"
#include "badger/window.h"
#include "render/renderer_internal.h"
#include "rhi/rhi_internal.h"

#include "badger/test.h"

/* The null backend's display. */
#define DISPLAY_WHITE 200.0
#define DISPLAY_PEAK 1000.0
#define NITS_ERROR 0.01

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
                         TB_TEMPORARY(tb_window_options, .title = "range", .width = 160,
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
    tb_canvas_fill_rect(renderer, TB_LITERAL(tb_canvas_rect){0, 0, 8, 8},
                        TB_LITERAL(tb_vec4){1, 1, 1, 1});
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(renderer), ==, TB_RHI_OK);
}

static void ask(tb_renderer *renderer, bool enabled, float white, float peak)
{
    tb_renderer_set_hdr_output(renderer, TB_TEMPORARY(tb_renderer_hdr_output, .enabled = enabled,
                                                      .white = white, .peak = peak));
}

static tb_renderer_hdr_output_status status_of(const tb_renderer *renderer)
{
    tb_renderer_hdr_output_status status = {0};

    tb_renderer_hdr_output_status_of(renderer, &status);
    return status;
}

/* It begins off, goes on from the frame after it is asked for with the
 * display's own levels, and off again as easily. */
TB_TEST(hdr_output, it_runs_while_it_is_asked_for)
{
    screen opened = {0};

    open_screen(&opened);
    draw(opened.renderer);
    TB_TEST_EXPECT(!status_of(opened.renderer).running);
    TB_TEST_EXPECT(status_of(opened.renderer).why_not == NULL);
    TB_TEST_EXPECT(tb_renderer_hdr_output_available(opened.renderer));
    for (int turn = 0; turn < 2; turn++)
    {
        TB_TEST_CONTEXT("turn %d", turn);
        ask(opened.renderer, true, 0.0f, 0.0f);
        draw(opened.renderer);
        draw(opened.renderer);
        const tb_renderer_hdr_output_status on = status_of(opened.renderer);
        TB_TEST_EXPECT(on.running);
        TB_TEST_EXPECT(on.why_not == NULL);
        TB_TEST_EXPECT_FLOAT_NEAR(on.white, DISPLAY_WHITE, NITS_ERROR);
        TB_TEST_EXPECT_FLOAT_NEAR(on.peak, DISPLAY_PEAK, NITS_ERROR);
        ask(opened.renderer, false, 0.0f, 0.0f);
        draw(opened.renderer);
        TB_TEST_EXPECT(!status_of(opened.renderer).running);
        TB_TEST_EXPECT_FLOAT_NEAR(status_of(opened.renderer).white, 0.0, NITS_ERROR);
    }
    close_screen(&opened);
}

/* A caller's levels stand in for the display's, and the peak is no darker than
 * white nor brighter than PQ holds. */
TB_TEST(hdr_output, levels_are_the_callers_where_given)
{
    static const struct
    {
        float white;
        float peak;
        double shown_white;
        double shown_peak;
    } cases[] = {{100.0f, 600.0f, 100.0, 600.0},
                 {0.0f, 600.0f, DISPLAY_WHITE, 600.0},
                 {300.0f, 80.0f, 300.0, 300.0},
                 {0.0f, 20000.0f, DISPLAY_WHITE, 10000.0}};
    screen opened = {0};

    open_screen(&opened);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(cases); index++)
    {
        TB_TEST_CONTEXT("case %zu", index);
        ask(opened.renderer, true, cases[index].white, cases[index].peak);
        draw(opened.renderer);
        TB_TEST_EXPECT_FLOAT_NEAR(status_of(opened.renderer).white, cases[index].shown_white,
                                  NITS_ERROR);
        TB_TEST_EXPECT_FLOAT_NEAR(status_of(opened.renderer).peak, cases[index].shown_peak,
                                  NITS_ERROR);
    }
    close_screen(&opened);
}

/* A display that leaves its HDR mode while it is shown. */
static void plain_display(void *state, struct tb_window *window, tb_rhi_display *display)
{
    (void)state;
    (void)window;
    *display = TB_LITERAL(tb_rhi_display){0};
}

/* A display out of its mode, and a backend that shows none, are drawn for in
 * standard range, each with its reason; it goes on once the display is back. */
TB_TEST(hdr_output, what_cannot_show_it_says_why)
{
    screen opened = {0};
    tb_rhi_backend_table table = TB_ZERO;

    open_screen(&opened);
    tb_rhi_device *const device = opened.renderer->device;
    const tb_rhi_backend_table *const own = device->table;
    table = *own;
    ask(opened.renderer, true, 0.0f, 0.0f);
    draw(opened.renderer);
    TB_TEST_EXPECT(status_of(opened.renderer).running);
    device->table = &table;
    for (int none = 0; none < 2; none++)
    {
        TB_TEST_CONTEXT("no display of it at all: %d", none);
        table.display_of = none == 0 ? plain_display : NULL;
        TB_TEST_EXPECT(!tb_renderer_hdr_output_available(opened.renderer));
        draw(opened.renderer);
        TB_TEST_EXPECT(!status_of(opened.renderer).running);
        TB_TEST_REQUIRE(status_of(opened.renderer).why_not != NULL);
        TB_TEST_EXPECT(tb_str_find(status_of(opened.renderer).why_not, 0, TB_STR_END,
                                   none == 0 ? "display settings" : "backend") != TB_STR_NOT_FOUND);
    }
    device->table = own;
    draw(opened.renderer);
    TB_TEST_EXPECT(status_of(opened.renderer).running);
    ask(opened.renderer, false, 0.0f, 0.0f);
    draw(opened.renderer);
    TB_TEST_EXPECT(status_of(opened.renderer).why_not == NULL);
    close_screen(&opened);
}

/* A swap chain of HDR10 is refused, with a reason, by a backend that shows
 * none, and takes its own format where it is shown. */
TB_TEST(hdr_output, a_swap_chain_of_it_needs_a_backend_that_shows_it)
{
    screen opened = {0};
    tb_rhi_backend_table table = TB_ZERO;
    tb_rhi_swap_chain *chain = NULL;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_device *device = NULL;
    const tb_rhi_swap_chain_desc desc = {.color_space = TB_RHI_COLOR_SPACE_HDR10};

    open_screen(&opened);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_device_create(TB_TEMPORARY(tb_rhi_device_options, .backend = TB_RHI_BACKEND_NULL),
                             &device, NULL),
        ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_swap_chain_create(device, opened.window, &desc, &chain, &error), ==,
                         TB_RHI_OK);
    tb_rhi_swap_chain_destroy(chain);
    chain = NULL;
    const tb_rhi_backend_table *const own = device->table;
    table = *own;
    table.display_of = NULL;
    device->table = &table;
    TB_TEST_EXPECT_UINT(tb_rhi_swap_chain_create(device, opened.window, &desc, &chain, &error), ==,
                        TB_RHI_UNAVAILABLE);
    TB_TEST_EXPECT(error.message[0] != '\0');
    device->table = own;
    tb_rhi_device_destroy(device);
    close_screen(&opened);
}

/* The settings are off, and leave the levels to the display. */
TB_TEST(hdr_output, settings_say_what_to_show)
{
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = TB_ZERO;
    tb_renderer_hdr_output output = {.enabled = true, .white = 1.0f, .peak = 1.0f};

    tb_engine_settings_add(settings, NULL, &engine);
    tb_renderer_hdr_output_from_settings(&engine, &output);
    TB_TEST_EXPECT(!output.enabled);
    TB_TEST_EXPECT_FLOAT_NEAR(output.white, 0.0, NITS_ERROR);
    TB_TEST_EXPECT_FLOAT_NEAR(output.peak, 0.0, NITS_ERROR);
    TB_TEST_REQUIRE_INT(tb_setting_set_boolean(engine.display.hdr, true), ==, TB_SETTING_OK);
    TB_TEST_REQUIRE_INT(tb_setting_set_number(engine.display.hdr_peak, 800.0), ==, TB_SETTING_OK);
    tb_renderer_hdr_output_from_settings(&engine, &output);
    TB_TEST_EXPECT(output.enabled);
    TB_TEST_EXPECT_FLOAT_NEAR(output.peak, 800.0, NITS_ERROR);
    tb_settings_destroy(settings);
}

/* Ten bits a channel, red lowest, as DXGI packs them. */
static void pack(uint8_t *pixel, uint32_t red, uint32_t green, uint32_t blue)
{
    const uint32_t packed = red | green << 10 | blue << 20;

    for (uint32_t byte = 0; byte < 4u; byte++)
    {
        pixel[byte] = (uint8_t)(packed >> (byte * 8u));
    }
}

/* PQ's published values: 100 nits is 0.5081, 203 is 0.5807 and 1,000 is 0.7518,
 * of 1023. Black is black, white is white, and a highlight is no more than it;
 * 100 nits beside a white of 203 is sRGB's 0.7306. */
TB_TEST(hdr_output, a_capture_is_in_standard_range)
{
    uint8_t pixels[4 * 4] = {0};

    pack(&pixels[0], 0, 0, 0);
    pack(&pixels[4], 594, 594, 594);
    pack(&pixels[8], 769, 769, 769);
    pack(&pixels[12], 520, 520, 520);
    tb_hdr_to_standard(pixels, 4, 203.0f);
    for (size_t channel = 0; channel < 3u; channel++)
    {
        TB_TEST_CONTEXT("channel %zu", channel);
        TB_TEST_EXPECT_INT(pixels[channel], ==, 0);
        TB_TEST_EXPECT_INT(pixels[4 + channel], >=, 253);
        TB_TEST_EXPECT_INT(pixels[8 + channel], ==, 255);
        TB_TEST_EXPECT_FLOAT_NEAR(pixels[12 + channel], 186.0, 2.0);
    }
    TB_TEST_EXPECT_INT(pixels[3], ==, 255);
}
