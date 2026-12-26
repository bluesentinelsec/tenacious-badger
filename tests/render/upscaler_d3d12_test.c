/* An upscaler of the test's own on D3D12, on WARP: it copies the scene to
 * the output through the command list D3D12 gives, so that the frame shows
 * what the upscaler wrote; and it reads the motion it is handed back, which
 * is the camera's where nothing was drawn. */
#include "badger/renderer.h"
#include "badger/rhi_native.h"
#include "badger/upscaler.h"
#include "badger/window.h"

#include "tb_test.h"

#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>

#include <d3d12.h>

#include <math.h>

/* The window, in units; a scaled display gives it more pixels. */
#define WIDTH 160u
#define HEIGHT 120u
#define PITCH_ALIGNMENT 256u

typedef struct copier
{
    tb_rhi_device *device;
    tb_rhi_buffer motion; /* read back */
    uint32_t pitch;       /* bytes from a row of it to the next */
    uint32_t height;
} copier;

static copier copies;

static bool copier_available(tb_rhi_device *device, tb_upscaler_error *error)
{
    (void)error;
    return tb_rhi_native_device_of(device, &(tb_rhi_native_device){0});
}

static bool copier_create(tb_rhi_device *device, struct tb_log *log, void **state,
                          tb_upscaler_error *error)
{
    (void)log;
    (void)error;
    copies.device = device;
    *state = &copies;
    return tb_rhi_buffer_create(
               device,
               &(tb_rhi_buffer_desc){.size = (uint64_t)copies.pitch * copies.height,
                                     .memory = TB_RHI_MEMORY_READBACK,
                                     .name = "motion"},
               &copies.motion, NULL) == TB_RHI_OK;
}

static void copier_destroy(void *state)
{
    copier *const made = state;
    tb_rhi_buffer_destroy(made->device, made->motion);
}

static bool copier_render_size(void *state, tb_upscaler_mode mode, uint32_t output_width,
                               uint32_t output_height, uint32_t *width, uint32_t *height)
{
    (void)state;
    (void)mode;
    *width = output_width;
    *height = output_height;
    return true;
}

static void transition(ID3D12GraphicsCommandList *commands, ID3D12Resource *resource,
                       uint32_t before, uint32_t after)
{
    D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION};

    barrier.Transition.pResource = resource;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = (D3D12_RESOURCE_STATES)before;
    barrier.Transition.StateAfter = (D3D12_RESOURCE_STATES)after;
    ID3D12GraphicsCommandList_ResourceBarrier(commands, 1, &barrier);
}

static bool copier_record(void *state, const tb_upscaler_frame *frame, tb_upscaler_error *error)
{
    const copier *const made = state;
    const uint32_t read = tb_rhi_native_state(made->device, TB_RHI_STATE_SHADER_READ);
    const uint32_t storage = tb_rhi_native_state(made->device, TB_RHI_STATE_STORAGE);
    ID3D12Resource *const color = tb_rhi_native_texture(made->device, frame->color);
    ID3D12Resource *const output = tb_rhi_native_texture(made->device, frame->output);
    ID3D12GraphicsCommandList *const commands = tb_rhi_cmd_begin_native(frame->list);

    (void)error;
    transition(commands, color, read, D3D12_RESOURCE_STATE_COPY_SOURCE);
    transition(commands, output, storage, D3D12_RESOURCE_STATE_COPY_DEST);
    ID3D12GraphicsCommandList_CopyResource(commands, output, color);
    transition(commands, color, D3D12_RESOURCE_STATE_COPY_SOURCE, read);
    transition(commands, output, D3D12_RESOURCE_STATE_COPY_DEST, storage);
    tb_rhi_cmd_end_native(frame->list);

    tb_rhi_cmd_barrier(frame->list, &(tb_rhi_barrier){.texture = frame->motion,
                                                      .before = TB_RHI_STATE_SHADER_READ,
                                                      .after = TB_RHI_STATE_COPY_SOURCE});
    tb_rhi_cmd_copy_texture_to_buffer(frame->list,
                                      &(tb_rhi_texture_copy){.buffer = made->motion,
                                                             .row_pitch = made->pitch,
                                                             .texture = frame->motion});
    tb_rhi_cmd_barrier(frame->list, &(tb_rhi_barrier){.texture = frame->motion,
                                                      .before = TB_RHI_STATE_COPY_SOURCE,
                                                      .after = TB_RHI_STATE_SHADER_READ});
    return true;
}

static const tb_upscaler copying = {.name = "copy",
                                    .title = "Copy",
                                    .version = 1,
                                    .available = copier_available,
                                    .create = copier_create,
                                    .destroy = copier_destroy,
                                    .render_size = copier_render_size,
                                    .record = copier_record};

/* The number 16 bits of floating point hold, of one that is not too small. */
static float from_half(uint16_t half)
{
    const float sign = (half & 0x8000u) != 0 ? -1.0f : 1.0f;
    const int exponent = (half >> 10) & 0x1F;

    if (exponent == 0)
    {
        return 0.0f;
    }
    return sign * ldexpf(1.0f + (float)(half & 0x3FFu) / 1024.0f, exponent - 15);
}

/* A cube in the middle through a camera turned a little, a frame at a time:
 * the picture is the scene the upscaler copied, and the motion of the empty
 * corner is the turn. */
TB_TEST(upscaler_d3d12, the_frame_shows_what_the_upscaler_wrote)
{
    const float turn = 0.02f; /* radians to the left, each frame */
    const float fov = tb_radians(60.0f);
    tb_window_system *system = NULL;
    tb_window *window = NULL;
    tb_renderer *renderer = NULL;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_renderer_options options = {.profile = TB_RENDERER_PROFILE_FULL};
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    tb_renderer_upscaler_status status = {0};
    uint32_t width = 0;
    uint32_t height = 0;
    uint16_t halves[2] = {0};

    if (tb_window_system_open(NULL, &system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(tb_window_create(system,
                                          &(tb_window_options){.title = "upscaler",
                                                               .width = WIDTH,
                                                               .height = HEIGHT,
                                                               .fixed_size = true},
                                          &window, NULL),
                         ==, TB_WINDOW_OK);
    options.window = window;
    options.device = (tb_rhi_device_options){
        .backend = TB_RHI_BACKEND_D3D12, .adapter = TB_RHI_ADAPTER_SOFTWARE, .validation = true};
    if (tb_renderer_create(&options, &renderer, &error) != TB_RHI_OK)
    {
        tb_window_destroy(window);
        tb_window_system_close(system);
        TB_TEST_SKIP("no renderer: %s", error.message);
    }
    tb_renderer_size(renderer, &width, &height);
    /* Two halves a texel, its rows aligned as a copy wants them. */
    copies.pitch = (width * 4u + PITCH_ALIGNMENT - 1u) / PITCH_ALIGNMENT * PITCH_ALIGNMENT;
    copies.height = height;
    TB_TEST_REQUIRE(tb_renderer_add_upscaler(renderer, &copying));
    quality.upscaler = "copy";
    tb_renderer_set_quality(renderer, &quality);
    tb_mesh *const cube = tb_mesh_create_shape(renderer, TB_MESH_CUBE, 1);
    for (int frame = 0; frame < 3; frame++)
    {
        tb_camera camera = tb_camera_perspective(fov);
        camera.position = (tb_vec3){0, 0, 3};
        camera.orientation = tb_quat_from_axis_angle((tb_vec3){0, 1, 0}, turn * (float)(frame - 2));
        TB_TEST_REQUIRE(tb_renderer_begin_frame(renderer, &camera, (tb_vec4){0, 0, 0, 1}));
        tb_renderer_draw_mesh_shaded(renderer, cube, tb_mat4_identity(), (tb_vec4){1, 0, 0, 1},
                                     TB_MESH_FLAT);
        tb_renderer_capture_next_frame(renderer);
        TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(renderer), ==, TB_RHI_OK);
    }
    tb_renderer_upscaler_status_of(renderer, &status);
    TB_TEST_EXPECT_STRING(status.why_not.message, ==, "");
    TB_TEST_EXPECT(status.running == &copying);

    const uint8_t *const pixels = tb_renderer_captured(renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    const uint8_t *const middle = &pixels[((size_t)height / 2u * width + width / 2u) * 4u];
    /* Red, whichever end of the texel blue is at; and black in the corner. */
    TB_TEST_EXPECT_INT(middle[0] > middle[2] ? middle[0] : middle[2], >, 150);
    TB_TEST_EXPECT_INT(middle[1], <, 100);
    TB_TEST_EXPECT_INT(pixels[0] + pixels[1] + pixels[2], <, 12);

    /* Turned left, what the middle of the view's top shows was to its left:
     * by the tangent of the turn over the view's width, there. */
    TB_TEST_REQUIRE_UINT(tb_rhi_wait_idle(tb_renderer_device(renderer)), ==, TB_RHI_OK);
    tb_rhi_buffer_read(tb_renderer_device(renderer), copies.motion, (uint64_t)width / 2u * 4u,
                       halves, sizeof(halves));
    const float across = tanf(fov * 0.5f) * (float)width / (float)height * 2.0f;
    TB_TEST_EXPECT_FLOAT_NEAR(from_half(halves[0]), -tanf(turn) / across, 1e-3f);
    TB_TEST_EXPECT_FLOAT_NEAR(from_half(halves[1]), 0.0f, 1e-3f);
    tb_mesh_destroy(renderer, cube);
    tb_renderer_destroy(renderer);
    tb_window_destroy(window);
    tb_window_system_close(system);
}
