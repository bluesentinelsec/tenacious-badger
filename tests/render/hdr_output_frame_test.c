/* High dynamic range output on D3D12 and D3D11, on WARP, and on Vulkan and Metal, on the GPU, each
 * told that its display is in such a mode; a case is skipped where the system then shows none: what
 * is drawn is the same as in standard range up to the interface's white, and the scene alone goes
 * on past it, to the peak. */
#include "badger/canvas.h"
#include "badger/renderer.h"
#include "badger/str.h"
#include "badger/vfs.h"
#include "badger/window.h"
#include "render/renderer_internal.h"
#include "rhi/rhi_internal.h"

#include "badger/test.h"
#include "engine_test.h"

/* The display told of, in nits. */
#define WHITE 200.0f
#define PEAK 1000.0f
/* The interface's part of the window: its top left. */
#define COVERED 40
#define WIDTH 160u
#define HEIGHT 120u
/* Of 255: ten bits of PQ and back to eight of sRGB. */
#define ROUNDING 2.0

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_log *log;
    tb_vfs *vfs;
    const tb_rhi_backend_table *own; /* the device's */
    tb_rhi_backend_table table;      /* and the one it is given */
    float capture_white;             /* the nits a capture shows as white */
} screen;

static screen opened;

static bool hear(void *context, const tb_log_record *record, const char *text, size_t text_length)
{
    (void)text;
    (void)text_length;
    (void)context;
    /* Each case clears one texture to several colors; and a system without the
     * backend, or that shows no HDR10, skips the case. */
    if (record->level >= TB_LOG_WARNING &&
        tb_str_find(record->message, 0, record->length, "clear values") == TB_STR_NOT_FOUND &&
        tb_str_find(record->message, 0, record->length, "is unavailable") == TB_STR_NOT_FOUND &&
        tb_str_find(record->message, 0, record->length, "no high dynamic range") ==
            TB_STR_NOT_FOUND)
    {
        TB_TEST_FAIL("validation: %.*s", (int)record->length, record->message);
    }
    return true;
}

static void bright_display(void *state, struct tb_window *window, tb_rhi_display *display)
{
    (void)state;
    (void)window;
    *display = TB_LITERAL(tb_rhi_display){.hdr = true, .peak = PEAK, .sdr_white = WHITE};
}

/* The frame is recorded with the interface's white, and its capture, which is
 * read once it is submitted, may be of another: how what is brighter is seen. */
static tb_rhi_result submit_then_dim(void *state, void *const *lists, size_t count,
                                     uint64_t submission)
{
    const tb_rhi_result result = opened.own->submit(state, lists, count, submission);

    if (opened.renderer->hdr.on)
    {
        opened.renderer->hdr.white = opened.capture_white;
    }
    return result;
}

static void close_screen(void)
{
    tb_renderer_destroy(opened.renderer);
    (void)tb_log_shutdown();
    tb_vfs_destroy(opened.vfs);
    tb_window_destroy(opened.window);
    tb_window_system_close(opened.system);
}

/* Tell the renderer's device of the bright display. */
static void take_device(void)
{
    opened.own = opened.renderer->device->table;
    opened.table = *opened.own;
    opened.table.display_of = bright_display;
    opened.table.submit = submit_then_dim;
    opened.renderer->device->table = &opened.table;
}

static tb_rhi_device_options device_options(tb_rhi_backend backend)
{
    return TB_LITERAL(tb_rhi_device_options){.backend = backend,
                                             .adapter = backend == TB_RHI_BACKEND_D3D12 ||
                                                                backend == TB_RHI_BACKEND_D3D11
                                                            ? TB_RHI_ADAPTER_SOFTWARE
                                                            : TB_RHI_ADAPTER_HIGH_PERFORMANCE,
                                             .validation = true};
}

static void open_screen(tb_rhi_backend backend)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_renderer_options options = {.profile = TB_RENDERER_PROFILE_FULL};

    opened = TB_LITERAL(screen){0};
    if (!tb_rhi_backend_implemented(backend))
    {
        TB_TEST_SKIP("the platform has no such backend");
    }
    TB_TEST_REQUIRE_UINT(tb_window_system_open(NULL, &opened.system, NULL), ==, TB_WINDOW_OK);
    TB_TEST_REQUIRE_UINT(
        tb_window_create(opened.system,
                         TB_TEMPORARY(tb_window_options, .title = "range", .width = WIDTH,
                                      .height = HEIGHT, .fixed_size = true),
                         &opened.window, NULL),
        ==, TB_WINDOW_OK);
    opened.log = tb_engine_test_log("test.hdr", hear, NULL);
    opened.vfs = tb_vfs_create(NULL);
    TB_TEST_REQUIRE_UINT(tb_vfs_mount_directory(opened.vfs, "", 0, TB_TEST_SHADER_DIRECTORY, 0), ==,
                         TB_VFS_OK);
    options.shader_vfs = opened.vfs;
    options.shader_library_only = true;
    options.window = opened.window;
    options.log = opened.log;
    options.device = device_options(backend);
    if (tb_renderer_create(&options, &opened.renderer, &error) != TB_RHI_OK ||
        !opened.renderer->deferred)
    {
        close_screen();
        TB_TEST_SKIP("no renderer of the raster lighting mode: %s", error.message);
    }
    tb_renderer_set_quality(
        opened.renderer, TB_TEMPORARY(tb_renderer_quality, .render_scale = 1.0f, .max_lights = 16));
    take_device();
}

/* A frame of one gray of light behind an interface of another, in its top left:
 * the gray each is captured as, where `white` nits are 255. */
static void draw(bool hdr, float light, float interface_gray, float white, int *scene,
                 int *interface)
{
    const tb_camera camera = tb_camera_perspective(tb_radians(60.0f));
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;

    /* The first uploads what later frames keep, in a submission of its own. */
    for (int frame = 0; frame < 2; frame++)
    {
        opened.capture_white = frame == 0 ? WHITE : white;
        tb_renderer_set_hdr_output(opened.renderer,
                                   TB_TEMPORARY(tb_renderer_hdr_output, .enabled = hdr));
        tb_renderer_capture_next_frame(opened.renderer);
        TB_TEST_REQUIRE(tb_renderer_begin_frame(opened.renderer, &camera,
                                                TB_LITERAL(tb_vec4){light, light, light, 1.0f}));
        tb_canvas_fill_rect(
            opened.renderer, TB_LITERAL(tb_canvas_rect){0, 0, COVERED, COVERED},
            TB_LITERAL(tb_vec4){interface_gray, interface_gray, interface_gray, 1.0f});
        TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened.renderer), ==, TB_RHI_OK);
    }
    if (hdr)
    {
        if (!opened.renderer->hdr.on)
        {
            close_screen();
            TB_TEST_SKIP("this system shows no HDR10");
        }
    }
    pixels = tb_renderer_captured(opened.renderer, &width, &height);
    TB_TEST_REQUIRE_POINTER(pixels, !=, NULL);
    *interface = pixels[((size_t)width * (COVERED / 2) + COVERED / 2) * 4u];
    *scene = pixels[((size_t)width * (height / 2u) + width / 2u) * 4u];
}

/* Half of white and less is the same in both ranges, and so is the interface up
 * to its white, whatever the player's brightness and color vision. */
static void both_ranges_agree_up_to_half_of_white(tb_rhi_backend backend)
{
    static const float lights[] = {0.02f, 0.1f, 0.3f, 0.55f};
    static const float grays[] = {0.0f, 0.2f, 0.6f, 1.0f};
    static const float brightness[] = {0.0f, 0.7f, 1.0f, 1.3f};

    open_screen(backend);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(lights); index++)
    {
        int standard_scene = 0;
        int standard_interface = 0;
        int scene = 0;
        int interface = 0;

        TB_TEST_CONTEXT("light %f", (double)lights[index]);
        tb_renderer_set_quality(opened.renderer,
                                TB_TEMPORARY(tb_renderer_quality, .render_scale = 1.0f,
                                             .brightness = brightness[index],
                                             .color_vision = (tb_color_vision)index,
                                             .color_vision_strength = 1.0f, .max_lights = 16));
        draw(false, lights[index], grays[index], WHITE, &standard_scene, &standard_interface);
        draw(true, lights[index], grays[index], WHITE, &scene, &interface);
        TB_TEST_EXPECT_FLOAT_NEAR(scene, standard_scene, ROUNDING);
        TB_TEST_EXPECT_FLOAT_NEAR(interface, standard_interface, ROUNDING);
    }
    close_screen();
}

/* A light far past white reaches the peak, where the interface's white stays a
 * fifth of it: sRGB's 0.485 where the peak is 1. */
static void the_scene_goes_past_the_interfaces_white(tb_rhi_backend backend)
{
    int scene = 0;
    int interface = 0;

    open_screen(backend);
    draw(true, 100.0f, 1.0f, PEAK, &scene, &interface);
    TB_TEST_EXPECT_FLOAT_NEAR(scene, 255.0, ROUNDING);
    TB_TEST_EXPECT_FLOAT_NEAR(interface, 124.0, ROUNDING);
    close_screen();
}

/* It goes on after a move to another device, whose pipelines are its own. */
static void it_goes_on_after_a_switch_of_device(tb_rhi_backend backend)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    const tb_rhi_device_options options = device_options(backend);
    int scene = 0;
    int interface = 0;

    open_screen(backend);
    draw(true, 100.0f, 1.0f, WHITE, &scene, &interface);
    TB_TEST_REQUIRE_UINT(tb_renderer_switch_device(opened.renderer, &options, opened.vfs, &error),
                         ==, TB_RHI_OK);
    TB_TEST_EXPECT(!opened.renderer->hdr.on);
    take_device();
    draw(true, 100.0f, 1.0f, PEAK, &scene, &interface);
    TB_TEST_EXPECT_FLOAT_NEAR(scene, 255.0, ROUNDING);
    TB_TEST_EXPECT_FLOAT_NEAR(interface, 124.0, ROUNDING);
    close_screen();
}

/* A display's own answer, whatever it is, agrees with itself. */
static void a_display_is_asked(tb_rhi_backend backend)
{
    tb_rhi_display first = {0};
    tb_rhi_display second = {0};

    open_screen(backend);
    opened.table.display_of = opened.own->display_of;
    TB_TEST_EXPECT(tb_rhi_display_of(opened.renderer->device, opened.window, &first));
    TB_TEST_EXPECT(tb_rhi_display_of(opened.renderer->device, opened.window, &second));
    TB_TEST_EXPECT(first.hdr == second.hdr);
    TB_TEST_EXPECT(first.hdr || first.peak == 0.0f);
    close_screen();
}

TB_TEST(hdr_output_d3d12, both_ranges_agree_up_to_half_of_white)
{
    both_ranges_agree_up_to_half_of_white(TB_RHI_BACKEND_D3D12);
}

TB_TEST(hdr_output_d3d11, both_ranges_agree_up_to_half_of_white)
{
    both_ranges_agree_up_to_half_of_white(TB_RHI_BACKEND_D3D11);
}

TB_TEST(hdr_output_vulkan, both_ranges_agree_up_to_half_of_white)
{
    both_ranges_agree_up_to_half_of_white(TB_RHI_BACKEND_VULKAN);
}

TB_TEST(hdr_output_metal, both_ranges_agree_up_to_half_of_white)
{
    both_ranges_agree_up_to_half_of_white(TB_RHI_BACKEND_METAL);
}

TB_TEST(hdr_output_d3d12, the_scene_goes_past_the_interfaces_white)
{
    the_scene_goes_past_the_interfaces_white(TB_RHI_BACKEND_D3D12);
}

TB_TEST(hdr_output_d3d11, the_scene_goes_past_the_interfaces_white)
{
    the_scene_goes_past_the_interfaces_white(TB_RHI_BACKEND_D3D11);
}

TB_TEST(hdr_output_vulkan, the_scene_goes_past_the_interfaces_white)
{
    the_scene_goes_past_the_interfaces_white(TB_RHI_BACKEND_VULKAN);
}

TB_TEST(hdr_output_metal, the_scene_goes_past_the_interfaces_white)
{
    the_scene_goes_past_the_interfaces_white(TB_RHI_BACKEND_METAL);
}

TB_TEST(hdr_output_d3d12, it_goes_on_after_a_switch_of_device)
{
    it_goes_on_after_a_switch_of_device(TB_RHI_BACKEND_D3D12);
}

TB_TEST(hdr_output_d3d11, it_goes_on_after_a_switch_of_device)
{
    it_goes_on_after_a_switch_of_device(TB_RHI_BACKEND_D3D11);
}

TB_TEST(hdr_output_vulkan, it_goes_on_after_a_switch_of_device)
{
    it_goes_on_after_a_switch_of_device(TB_RHI_BACKEND_VULKAN);
}

TB_TEST(hdr_output_metal, it_goes_on_after_a_switch_of_device)
{
    it_goes_on_after_a_switch_of_device(TB_RHI_BACKEND_METAL);
}

TB_TEST(hdr_output_d3d12, a_display_is_asked)
{
    a_display_is_asked(TB_RHI_BACKEND_D3D12);
}

TB_TEST(hdr_output_d3d11, a_display_is_asked)
{
    a_display_is_asked(TB_RHI_BACKEND_D3D11);
}

TB_TEST(hdr_output_vulkan, a_display_is_asked)
{
    a_display_is_asked(TB_RHI_BACKEND_VULKAN);
}

TB_TEST(hdr_output_metal, a_display_is_asked)
{
    a_display_is_asked(TB_RHI_BACKEND_METAL);
}
