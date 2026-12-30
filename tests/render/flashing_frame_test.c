/* The limit on flashing, on every backend: a strobe is held to what the guideline allows,
 * by a count of what is shown that knows nothing of how it is held; what is no flash, and
 * what stands still beside one, is shown as it was drawn. */
#include "badger/canvas.h"
#include "badger/picture.h"
#include "badger/renderer.h"
#include "badger/window.h"
#include "engine_test.h"

#include "badger/test.h"
#include "golden.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* The frames a second the tests say they draw at. */
#define RATE 20
#define STROBED (2 * RATE)

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
} screen;

typedef struct color
{
    int red;
    int green;
    int blue;
} color;

static const tb_vec4 black = {0, 0, 0, 1};
static const tb_vec4 white = {1, 1, 1, 1};
static const tb_vec4 red = {1, 0, 0, 1};
/* As bright as that red, to within a hundredth of white. */
static const tb_vec4 teal = {0, 0.557f, 0.557f, 1};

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
    tb_renderer_destroy(opened->renderer);
    (void)tb_log_shutdown();
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

static void open_screen(screen *opened)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_renderer_options options = {.profile = TB_RENDERER_PROFILE_FULL};

    *opened = TB_LITERAL(screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    opened->window = golden_window(opened->system, "flashing");
    options.window = opened->window;
    options.log = tb_engine_test_log("test.flashing", hear, NULL);
    options.device = TB_LITERAL(tb_rhi_device_options){
        .backend = golden_backend(), .adapter = golden_adapter(), .validation = true};
    if (tb_renderer_create(&options, &opened->renderer, &error) != TB_RHI_OK)
    {
        (void)tb_log_shutdown();
        tb_window_destroy(opened->window);
        tb_window_system_close(opened->system);
        TB_TEST_SKIP("no renderer: %s", error.message);
    }
    tb_renderer_set_frame_seconds(opened->renderer, 1.0f / (float)RATE);
}

static void reduce(screen *opened, bool reduced)
{
    tb_renderer_set_quality(opened->renderer,
                            TB_TEMPORARY(tb_renderer_quality, .render_scale = 1.0f,
                                         .reduce_flashing = reduced, .max_lights = 16));
}

/* A frame whose left half is one color and whose right is another; its pixels are the
 * renderer's until its next. */
static const uint8_t *draw(screen *opened, tb_vec4 left, tb_vec4 right)
{
    const tb_camera camera = tb_camera_orthographic(2.0f);
    const float middle = (float)GOLDEN_WIDTH / 2.0f;
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;

    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(tb_renderer_begin_frame(opened->renderer, &camera, black));
    tb_canvas_fill_rect(opened->renderer,
                        TB_LITERAL(tb_canvas_rect){0, 0, middle, (float)GOLDEN_HEIGHT}, left);
    tb_canvas_fill_rect(opened->renderer,
                        TB_LITERAL(tb_canvas_rect){middle, 0, middle, (float)GOLDEN_HEIGHT}, right);
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    pixels = tb_renderer_captured(opened->renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    return pixels;
}

/* The middle of a half: of the left, 1 quarter across, or of the right, 3. */
static color at(const uint8_t *pixels, size_t quarters)
{
    const size_t across = (size_t)GOLDEN_WIDTH * quarters / 4u;
    const uint8_t *const pixel =
        pixels + ((size_t)GOLDEN_WIDTH * (GOLDEN_HEIGHT / 2u) + across) * 4u;

    return TB_LITERAL(color){pixel[2], pixel[1], pixel[0]};
}

static bool same(color one, color other)
{
    return abs(one.red - other.red) <= 1 && abs(one.green - other.green) <= 1 &&
           abs(one.blue - other.blue) <= 1;
}

static float linear(int encoded)
{
    const float part = (float)encoded / 255.0f;

    return part <= 0.04045f ? part / 12.92f : powf((part + 0.055f) / 1.055f, 2.4f);
}

/* WCAG 2.2's relative luminance. */
static float luminance(color shown)
{
    return 0.2126f * linear(shown.red) + 0.7152f * linear(shown.green) +
           0.0722f * linear(shown.blue);
}

static bool saturated_red(color shown)
{
    const float part = linear(shown.red);

    return part >= 0.8f * (part + linear(shown.green) + linear(shown.blue)) && part > 0.0f;
}

/* The rises of a tenth or more, each after a fall of as much. */
static int rises(const color *shown, size_t count)
{
    float extreme = luminance(shown[0]);
    bool up = false;
    int found = 0;

    for (size_t index = 1; index < count; index++)
    {
        const float now = luminance(shown[index]);
        extreme = up ? fmaxf(extreme, now) : fminf(extreme, now);
        if (up ? now <= extreme - 0.1f : now >= extreme + 0.1f)
        {
            up = !up;
            extreme = now;
            found += up ? 1 : 0;
        }
    }
    return found;
}

static int turns_red(const color *shown, size_t count)
{
    int found = 0;

    for (size_t index = 1; index < count; index++)
    {
        found += saturated_red(shown[index]) && !saturated_red(shown[index - 1]) ? 1 : 0;
    }
    return found;
}

/* The most of something in any second of what was shown. */
static int most_a_second(int (*count)(const color *, size_t), const color *shown)
{
    int most = 0;

    for (size_t first = 0; first + RATE < STROBED; first++)
    {
        const int found = count(shown + first, RATE + 1);
        most = found > most ? found : most;
    }
    return most;
}

/* Two colors turn by turn on the left, beside a white that stays. */
static void strobe(screen *opened, tb_vec4 one, tb_vec4 other, color shown[STROBED])
{
    for (int frame = 0; frame < STROBED; frame++)
    {
        const uint8_t *const pixels =
            draw(opened, frame % 4 < 2 ? one : other, white);
        TB_TEST_CONTEXT("frame %d", frame);
        shown[frame] = at(pixels, 1);
        TB_TEST_EXPECT(same(at(pixels, 3), TB_LITERAL(color){255, 255, 255}));
    }
}

/* As it is drawn the strobe flashes more than the 3 times a second that are allowed. */
static void a_strobe_is_held_and_what_is_beside_it_is_not_case(void)
{
    color shown[STROBED] = {{0}};
    screen opened = {0};

    open_screen(&opened);
    reduce(&opened, false);
    strobe(&opened, black, white, shown);
    TB_TEST_EXPECT_INT(most_a_second(rises, shown), >, 3);
    reduce(&opened, true);
    strobe(&opened, black, white, shown);
    TB_TEST_EXPECT_INT(most_a_second(rises, shown), >=, 1);
    TB_TEST_EXPECT_INT(most_a_second(rises, shown), <=, 2);
    close_screen(&opened);
}

/* A red and a teal as bright as it: only the hue flashes. */
static void a_red_strobe_is_held_case(void)
{
    color shown[STROBED] = {{0}};
    screen opened = {0};

    open_screen(&opened);
    reduce(&opened, false);
    strobe(&opened, teal, red, shown);
    TB_TEST_EXPECT_INT(most_a_second(rises, shown), ==, 0);
    TB_TEST_EXPECT_INT(most_a_second(turns_red, shown), >, 3);
    reduce(&opened, true);
    strobe(&opened, teal, red, shown);
    TB_TEST_EXPECT_INT(most_a_second(turns_red, shown), >=, 1);
    TB_TEST_EXPECT_INT(most_a_second(turns_red, shown), <=, 2);
    close_screen(&opened);
}

/* A cut to a bright scene is shown at once, and so is a cut back; the next, too soon, waits
 * for its second and is then shown whole. Less than a tenth, up and down, is no flash. */
static void a_cut_is_shown_at_once_and_small_changes_always_case(void)
{
    static const tb_vec4 dim = {0.15f, 0.15f, 0.15f, 1};
    static const tb_vec4 brighter = {0.33f, 0.33f, 0.33f, 1};
    screen opened = {0};

    open_screen(&opened);
    reduce(&opened, false);
    const color of_dim = at(draw(&opened, dim, dim), 1);
    const color of_brighter = at(draw(&opened, brighter, brighter), 1);
    TB_TEST_REQUIRE(of_brighter.green > of_dim.green + 20);
    reduce(&opened, true);
    for (int frame = 0; frame < RATE; frame++)
    {
        const bool up = frame % 2 != 0;
        TB_TEST_EXPECT(
            same(at(draw(&opened, up ? brighter : dim, dim), 1), up ? of_brighter : of_dim));
    }
    TB_TEST_EXPECT(same(at(draw(&opened, white, white), 1), TB_LITERAL(color){255, 255, 255}));
    TB_TEST_EXPECT(same(at(draw(&opened, black, black), 1), TB_LITERAL(color){0, 0, 0}));
    TB_TEST_EXPECT(luminance(at(draw(&opened, white, white), 1)) < 0.1f);
    for (int frame = 0; frame < RATE; frame++)
    {
        (void)draw(&opened, white, white);
    }
    TB_TEST_EXPECT(same(at(draw(&opened, white, white), 1), TB_LITERAL(color){255, 255, 255}));
    close_screen(&opened);
}

TB_TEST(flashing_frame, a_strobe_is_held_and_what_is_beside_it_is_not_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, a_strobe_is_held_and_what_is_beside_it_is_not_case);
}

TB_TEST(flashing_frame, a_strobe_is_held_and_what_is_beside_it_is_not_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, a_strobe_is_held_and_what_is_beside_it_is_not_case);
}

TB_TEST(flashing_frame, a_strobe_is_held_and_what_is_beside_it_is_not_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, a_strobe_is_held_and_what_is_beside_it_is_not_case);
}

TB_TEST(flashing_frame, a_strobe_is_held_and_what_is_beside_it_is_not_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, a_strobe_is_held_and_what_is_beside_it_is_not_case);
}

TB_TEST(flashing_frame, a_strobe_is_held_and_what_is_beside_it_is_not_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, a_strobe_is_held_and_what_is_beside_it_is_not_case);
}

TB_TEST(flashing_frame, a_strobe_is_held_and_what_is_beside_it_is_not_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, a_strobe_is_held_and_what_is_beside_it_is_not_case);
}

TB_TEST(flashing_frame, a_red_strobe_is_held_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, a_red_strobe_is_held_case);
}

TB_TEST(flashing_frame, a_red_strobe_is_held_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, a_red_strobe_is_held_case);
}

TB_TEST(flashing_frame, a_red_strobe_is_held_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, a_red_strobe_is_held_case);
}

TB_TEST(flashing_frame, a_red_strobe_is_held_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, a_red_strobe_is_held_case);
}

TB_TEST(flashing_frame, a_red_strobe_is_held_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, a_red_strobe_is_held_case);
}

TB_TEST(flashing_frame, a_red_strobe_is_held_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, a_red_strobe_is_held_case);
}

TB_TEST(flashing_frame, a_cut_is_shown_at_once_and_small_changes_always_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, a_cut_is_shown_at_once_and_small_changes_always_case);
}

TB_TEST(flashing_frame, a_cut_is_shown_at_once_and_small_changes_always_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, a_cut_is_shown_at_once_and_small_changes_always_case);
}

TB_TEST(flashing_frame, a_cut_is_shown_at_once_and_small_changes_always_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, a_cut_is_shown_at_once_and_small_changes_always_case);
}

TB_TEST(flashing_frame, a_cut_is_shown_at_once_and_small_changes_always_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, a_cut_is_shown_at_once_and_small_changes_always_case);
}

TB_TEST(flashing_frame, a_cut_is_shown_at_once_and_small_changes_always_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, a_cut_is_shown_at_once_and_small_changes_always_case);
}

TB_TEST(flashing_frame, a_cut_is_shown_at_once_and_small_changes_always_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, a_cut_is_shown_at_once_and_small_changes_always_case);
}
