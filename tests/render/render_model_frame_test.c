/* Models, on every backend: a part its node places and a part a joint places land where
 * the file says, and a clip moves the second alone. */
#include "badger/log.h"
#include "badger/render_model.h"
#include "badger/window.h"
#include "engine_test.h"

#include "badger/test.h"
#include "golden.h"
#include "render_model_sample.h"

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_log *log;
} screen;

/* What validation warns of fails the case: uploads, mip levels and draws
 * that break D3D12's rules show here even where the pixels come out right. */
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

/* A window and a renderer on it, or a skipped case where there is none. */
static void open_screen(screen *opened)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_renderer_options options = {0};
    tb_rhi_device_info info = {0};

    *opened = (screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(opened->system,
                         &(tb_window_options){
                             .title = "models", .width = 160, .height = 120, .fixed_size = true},
                         &opened->window, NULL),
        ==, TB_WINDOW_OK);
    opened->log = tb_engine_test_log("test.render_model", hear, NULL);
    options.window = opened->window;
    options.log = opened->log;
    options.device = (tb_rhi_device_options){
        .backend = golden_backend(), .adapter = golden_adapter(), .validation = true};
    /* The full path at the output's resolution, without temporal
     * anti-aliasing, so that each pixel is the scene where the camera puts
     * it: WARP would take the low profile by itself. */
    options.profile = TB_RENDERER_PROFILE_FULL;
    if (tb_renderer_create(&options, &opened->renderer, &error) != TB_RHI_OK)
    {
        (void)tb_log_shutdown();
        tb_window_destroy(opened->window);
        tb_window_system_close(opened->system);
        TB_TEST_SKIP("no renderer: %s", error.message);
    }
    tb_renderer_set_quality(opened->renderer, &(tb_renderer_quality){.render_scale = 1.0f,
                                                                     .temporal_aa = false,
                                                                     .max_lights = 256,
                                                                     .reflections = true});
    tb_rhi_device_info_of(tb_renderer_device(opened->renderer), &info);
    if ((info.features & TB_RHI_FEATURE_HEAP_INDICES) == 0)
    {
        tb_renderer_destroy(opened->renderer);
        (void)tb_log_shutdown();
        tb_window_destroy(opened->window);
        tb_window_system_close(opened->system);
        TB_TEST_SKIP("no bindless resources on this device");
    }
}

static void close_screen(screen *opened)
{
    tb_renderer_destroy(opened->renderer);
    (void)tb_log_shutdown();
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

/* A channel of a square's own color is over the one, and any other under the other: the
 * green one is seen through by a quarter, and shown at about 200. */
#define FULL 150
#define NONE 50

/* Draw the sample some seconds into its clip; which of its squares are
 * seen where they stand at rest. */
static void draw_sample(screen *opened, const tb_render_model *model, float time, bool *red,
                        bool *green)
{
    const tb_camera camera = tb_camera_orthographic(2.0f);
    uint32_t width = 0;
    uint32_t height = 0;

    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(tb_renderer_begin_frame(opened->renderer, &camera, (tb_vec4){0, 0, 0, 1}));
    tb_renderer_draw_model(opened->renderer,
                           &(tb_render_model_draw){.model = model,
                                                   .transform = tb_mat4_identity(),
                                                   .clip = tb_render_model_clip(model, "go"),
                                                   .time = time});
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    const uint8_t *const pixels = tb_renderer_captured(opened->renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    const uint32_t offset = (uint32_t)(RENDER_MODEL_SAMPLE_X * (float)height * 0.5f);
    const uint8_t *const row = &pixels[(size_t)(height / 2u) * width * 4u];
    const uint8_t *const left = &row[(size_t)(width / 2u - offset) * 4u];
    const uint8_t *const right = &row[(size_t)(width / 2u + offset) * 4u];
    TB_TEST_CONTEXT("left %d %d %d, right %d %d %d", left[2], left[1], left[0], right[2], right[1],
                    right[0]);
    *red = left[2] > FULL && left[1] < NONE;
    *green = right[1] > FULL && right[2] < NONE;
}

static void nodes_and_joints_place_parts_case(void)
{
    screen opened = {0};
    tb_render_model *model = NULL;
    bool red = false;
    bool green = false;

    open_screen(&opened);
    tb_model *const source = render_model_sample();
    TB_TEST_REQUIRE_UINT(tb_render_model_create(opened.renderer, source, NULL, &model, NULL), ==,
                         TB_MODEL_OK);
    draw_sample(&opened, model, 0.0f, &red, &green);
    TB_TEST_EXPECT(red);
    TB_TEST_EXPECT(green);
    draw_sample(&opened, model, RENDER_MODEL_SAMPLE_GONE, &red, &green);
    TB_TEST_EXPECT(red);
    TB_TEST_EXPECT(!green);
    tb_render_model_destroy(opened.renderer, model);
    tb_model_destroy(source);
    close_screen(&opened);
}

TB_TEST(render_model_frame, nodes_and_joints_place_parts_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, nodes_and_joints_place_parts_case);
}

TB_TEST(render_model_frame, nodes_and_joints_place_parts_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, nodes_and_joints_place_parts_case);
}

TB_TEST(render_model_frame, nodes_and_joints_place_parts_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, nodes_and_joints_place_parts_case);
}

TB_TEST(render_model_frame, nodes_and_joints_place_parts_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, nodes_and_joints_place_parts_case);
}

TB_TEST(render_model_frame, nodes_and_joints_place_parts_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, nodes_and_joints_place_parts_case);
}

TB_TEST(render_model_frame, nodes_and_joints_place_parts_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, nodes_and_joints_place_parts_case);
}
