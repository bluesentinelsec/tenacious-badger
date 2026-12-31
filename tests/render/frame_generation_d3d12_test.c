/* What a frame generator is handed, read back on D3D12 on WARP: the scene
 * without the interface, how far the interface covers it, and a shown frame
 * that is the one with the other over it. */
#include "badger/canvas.h"
#include "badger/frame_generator.h"
#include "badger/renderer.h"
#include "badger/window.h"

#include "badger/test.h"

#include <stdlib.h>

/* Frames after which a window of one size has settled, and more. */
#define SETTLED 12
/* Half of the frame's light, as a canvas's color covers it. */
#define HALF_COVERED 0.5f
#define ROUNDING 2
/* A design of another shape than the window's, and fewer pixels. */
#define DESIGN_WIDTH 80u
#define DESIGN_HEIGHT 40u

/* The last frame's textures, copied where the CPU reads them. */
typedef struct copies
{
    tb_rhi_device *device;
    tb_rhi_buffer scene;
    tb_rhi_buffer opacity;
    uint32_t width;
    uint32_t height;
    uint32_t scene_pitch;
    uint32_t opacity_pitch;
    bool taken;
} copies;

static copies kept;

static uint32_t pitch_of(uint32_t bytes)
{
    const uint32_t alignment = TB_RHI_TEXTURE_COPY_PITCH_ALIGNMENT;

    return (bytes + alignment - 1u) / alignment * alignment;
}

static bool keeper_available(tb_rhi_device *device, tb_frame_generator_error *error)
{
    (void)error;
    return device != NULL;
}

static bool keeper_create(tb_rhi_device *device, struct tb_log *log, void **state,
                          tb_frame_generator_error *error)
{
    (void)log;
    (void)error;
    kept = TB_LITERAL(copies){.device = device};
    *state = &kept;
    return true;
}

static void keeper_destroy(void *state)
{
    const copies *const made = (const copies *)state;

    tb_rhi_buffer_destroy(made->device, made->scene);
    tb_rhi_buffer_destroy(made->device, made->opacity);
}

static uint32_t keeper_most(void *state, uint32_t width, uint32_t height)
{
    (void)width;
    (void)height;
    (void)state;
    return 1;
}

static void keeper_generate(void *state, uint32_t generated, bool automatic)
{
    (void)state;
    (void)generated;
    (void)automatic;
}

static void copy(const tb_frame_generator_frame *frame, tb_rhi_texture texture,
                 tb_rhi_buffer *buffer, uint32_t pitch)
{
    if (buffer->generation == 0)
    {
        TB_TEST_REQUIRE_UINT(
            tb_rhi_buffer_create(kept.device,
                                 TB_TEMPORARY(tb_rhi_buffer_desc,
                                              .size = (uint64_t)pitch * frame->output_height,
                                              .memory = TB_RHI_MEMORY_READBACK, .name = "kept"),
                                 buffer, NULL),
            ==, TB_RHI_OK);
    }
    tb_rhi_cmd_barrier(frame->list, TB_TEMPORARY(tb_rhi_barrier, .texture = texture,
                                                 .before = TB_RHI_STATE_SHADER_READ,
                                                 .after = TB_RHI_STATE_COPY_SOURCE));
    tb_rhi_cmd_copy_texture_to_buffer(frame->list,
                                      TB_TEMPORARY(tb_rhi_texture_copy, .buffer = *buffer,
                                                   .row_pitch = pitch, .texture = texture));
    tb_rhi_cmd_barrier(frame->list, TB_TEMPORARY(tb_rhi_barrier, .texture = texture,
                                                 .before = TB_RHI_STATE_COPY_SOURCE,
                                                 .after = TB_RHI_STATE_SHADER_READ));
}

static bool keeper_record(void *state, const tb_frame_generator_frame *frame,
                          tb_frame_generator_error *error)
{
    copies *const made = (copies *)state;

    (void)error;
    made->width = frame->output_width;
    made->height = frame->output_height;
    made->scene_pitch = pitch_of(frame->output_width * 4u);
    made->opacity_pitch = pitch_of(frame->output_width);
    copy(frame, frame->scene, &made->scene, made->scene_pitch);
    copy(frame, frame->interface_opacity, &made->opacity, made->opacity_pitch);
    made->taken = true;
    return true;
}

static uint32_t keeper_presented(void *state, tb_frame_generator_error *error)
{
    (void)state;
    (void)error;
    return 1;
}

static const tb_frame_generator keeper = {.name = "keeper",
                                          .title = "Keeper",
                                          .version = 1,
                                          .available = keeper_available,
                                          .create = keeper_create,
                                          .destroy = keeper_destroy,
                                          .most = keeper_most,
                                          .generate = keeper_generate,
                                          .record = keeper_record,
                                          .presented = keeper_presented};

/* The green of a pixel of a copied scene, or the opacity of one, from 0 to
 * 255. */
static int green_at(uint32_t x, uint32_t y)
{
    uint8_t pixel[4] = {0};

    tb_rhi_buffer_read(kept.device, kept.scene, (uint64_t)y * kept.scene_pitch + x * 4u, pixel,
                       sizeof(pixel));
    return pixel[1];
}

static int opacity_at(uint32_t x, uint32_t y)
{
    uint8_t pixel = 0;

    tb_rhi_buffer_read(kept.device, kept.opacity, (uint64_t)y * kept.opacity_pitch + x, &pixel,
                       sizeof(pixel));
    return pixel;
}

/* White, half covering the left half of the frame twice over at its top. */
static void draw_interface(tb_renderer *renderer, float width, float height)
{
    const tb_vec4 veil = {HALF_COVERED, HALF_COVERED, HALF_COVERED, HALF_COVERED};

    tb_canvas_fill_rect(renderer, TB_LITERAL(tb_canvas_rect){0, 0, width / 2.0f, height}, veil);
    tb_canvas_fill_rect(renderer, TB_LITERAL(tb_canvas_rect){0, 0, width / 2.0f, height / 2.0f},
                        veil);
}

/* Draws frames until one is generated, and reads it back: in the design's own
 * target, scaled up into the window with bars above and below it, or in the
 * window's pixels. */
static void take_apart(bool scaled)
{
    tb_window_system *system = NULL;
    tb_window *window = NULL;
    tb_renderer *renderer = NULL;
    tb_renderer_options options = {.profile = TB_RENDERER_PROFILE_FULL};
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    const tb_camera camera = tb_camera_perspective(tb_radians(60.0f));
    tb_viewport_policy policy = TB_VIEWPORT_POLICY_INIT;
    tb_viewport viewport = {0};
    uint32_t width = 0;
    uint32_t height = 0;

    if (tb_window_system_open(NULL, &system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(system,
                         TB_TEMPORARY(tb_window_options, .title = "generated", .width = 160,
                                      .height = 120, .fixed_size = true),
                         &window, NULL),
        ==, TB_WINDOW_OK);
    options.window = window;
    options.device = TB_LITERAL(tb_rhi_device_options){
        .backend = TB_RHI_BACKEND_D3D12, .adapter = TB_RHI_ADAPTER_SOFTWARE, .validation = true};
    TB_TEST_REQUIRE_UINT(tb_renderer_create(&options, &renderer, NULL), ==, TB_RHI_OK);
    quality.temporal_aa = true;
    tb_renderer_set_quality(renderer, &quality);
    if (scaled)
    {
        policy.design_width = DESIGN_WIDTH;
        policy.design_height = DESIGN_HEIGHT;
        policy.aspect = TB_VIEWPORT_ASPECT_KEEP;
        policy.render_mode = TB_VIEWPORT_RENDER_VIEWPORT;
        tb_renderer_set_viewport_policy(renderer, &policy, 0.0f);
    }
    TB_TEST_REQUIRE(tb_renderer_add_frame_generator(renderer, &keeper));
    tb_renderer_set_frame_generation(renderer, TB_FRAME_GENERATION_2X);
    for (int frame = 0; frame < SETTLED; frame++)
    {
        TB_TEST_REQUIRE(
            tb_renderer_begin_frame(renderer, &camera, TB_LITERAL(tb_vec4){0, 0.2f, 0, 1}));
        tb_renderer_size(renderer, &width, &height);
        viewport = tb_renderer_viewport(renderer);
        const tb_canvas_view view = tb_canvas_view_viewport(&viewport);
        tb_canvas_set_view(renderer, &view);
        draw_interface(renderer, viewport.size.x, viewport.size.y);
        if (frame + 1 == SETTLED)
        {
            tb_renderer_capture_next_frame(renderer);
        }
        TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(renderer), ==, TB_RHI_OK);
    }
    TB_TEST_REQUIRE_UINT(tb_rhi_wait_idle(tb_renderer_device(renderer)), ==, TB_RHI_OK);
    TB_TEST_REQUIRE(kept.taken);
    TB_TEST_REQUIRE_UINT(kept.width, ==, width);
    TB_TEST_REQUIRE_UINT(kept.height, ==, height);

    TB_TEST_REQUIRE(viewport.target_width == (scaled ? DESIGN_WIDTH : 0u));
    const uint32_t left = viewport.x + viewport.width / 4;
    const uint32_t right = viewport.x + viewport.width * 3 / 4;
    const uint32_t top = viewport.y + viewport.height / 4;
    const uint32_t bottom = viewport.y + viewport.height * 3 / 4;
    /* The scene is one color wherever the interface is. */
    const int scene = green_at(right, top);
    TB_TEST_EXPECT_INT(scene, >, 0);
    TB_TEST_EXPECT_INT(green_at(left, top), ==, scene);
    TB_TEST_EXPECT_INT(green_at(left, bottom), ==, scene);
    /* Half, half over half, and nothing. */
    TB_TEST_EXPECT_INT(abs(opacity_at(left, bottom) - 128), <=, ROUNDING);
    TB_TEST_EXPECT_INT(abs(opacity_at(left, top) - 191), <=, ROUNDING);
    TB_TEST_EXPECT_INT(opacity_at(right, top), ==, 0);
    if (scaled)
    {
        /* The bars are the scene's, and nothing covers them. */
        TB_TEST_REQUIRE_UINT(viewport.y, >, 1u);
        TB_TEST_EXPECT_INT(opacity_at(left, 0), ==, 0);
        TB_TEST_EXPECT_INT(green_at(left, 0), ==, 0);
    }

    /* What is shown has both. */
    const uint8_t *const shown = tb_renderer_captured(renderer, &width, &height);
    TB_TEST_REQUIRE(shown != NULL);
    TB_TEST_EXPECT_INT(shown[(top * width + right) * 4u + 1u], ==, scene);
    TB_TEST_EXPECT_INT(shown[(bottom * width + left) * 4u + 1u], >, scene);
    TB_TEST_EXPECT_INT(shown[(top * width + left) * 4u + 1u], >,
                       shown[(bottom * width + left) * 4u + 1u]);
    tb_renderer_destroy(renderer);
    tb_window_destroy(window);
    tb_window_system_close(system);
}

TB_TEST(frame_generation_d3d12, the_scene_and_the_interface_come_apart)
{
    take_apart(false);
}

/* A design drawn at its own resolution has its canvas in the picture that is
 * scaled up: the scene is kept without it all the same. */
TB_TEST(frame_generation_d3d12, they_come_apart_at_a_design_resolution)
{
    take_apart(true);
}
