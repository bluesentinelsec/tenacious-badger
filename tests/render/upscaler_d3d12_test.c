/* An upscaler of the test's own on D3D12, on WARP: it copies the scene to
 * the output through the command list D3D12 gives, so that the frame shows
 * what the upscaler wrote; and it reads the motion it is handed back, which
 * is the camera's where nothing was drawn. One that denoises is handed what
 * the engine's denoiser would have had, instead. */
#include "badger/material.h"
#include "badger/renderer.h"
#include "badger/rhi_native.h"
#include "badger/upscaler.h"
#include "badger/window.h"

#include "badger/test.h"

#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#define CINTERFACE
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
    tb_rhi_buffer motion; /* read back; or, of a noisy frame, a guide */
    uint32_t pitch;       /* bytes from a row of it to the next */
    uint32_t height;
    int guide;    /* which of the noisy frame's */
    bool noisy;   /* the last frame was */
    bool reflect; /* and had the distance of what is reflected */
} copier;

static copier copies;

static bool copier_available(tb_rhi_device *device, tb_upscaler_error *error)
{
    (void)error;
    return tb_rhi_native_device_of(device, TB_TEMPORARY_ZERO(tb_rhi_native_device));
}

static bool copier_create(tb_rhi_device *device, struct tb_log *log, void **state,
                          tb_upscaler_error *error)
{
    (void)log;
    (void)error;
    copies.device = device;
    *state = &copies;
    return tb_rhi_buffer_create(device,
                                TB_TEMPORARY(tb_rhi_buffer_desc,
                                             .size = (uint64_t)copies.pitch * copies.height,
                                             .memory = TB_RHI_MEMORY_READBACK, .name = "motion"),
                                &copies.motion, NULL) == TB_RHI_OK;
}

static void copier_destroy(void *state)
{
    copier *const made = (copier *)state;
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

static bool copier_denoises(void *state)
{
    (void)state;
    return true;
}

static bool copier_record(void *state, const tb_upscaler_frame *frame, tb_upscaler_error *error)
{
    copier *const made = (copier *)state;
    const tb_rhi_texture guides[] = {frame->diffuse_albedo, frame->specular_albedo,
                                     frame->normal_roughness};
    const tb_rhi_texture read_back = frame->noisy ? guides[made->guide] : frame->motion;
    const uint32_t read = tb_rhi_native_state(made->device, TB_RHI_STATE_SHADER_READ);
    const uint32_t storage = tb_rhi_native_state(made->device, TB_RHI_STATE_STORAGE);
    ID3D12Resource *const color =
        (ID3D12Resource *)tb_rhi_native_texture(made->device, frame->color);
    ID3D12Resource *const output =
        (ID3D12Resource *)tb_rhi_native_texture(made->device, frame->output);
    ID3D12GraphicsCommandList *const commands =
        (ID3D12GraphicsCommandList *)tb_rhi_cmd_begin_native(frame->list);

    (void)error;
    made->noisy = frame->noisy;
    made->reflect = frame->specular_distance.generation != 0;
    transition(commands, color, read, D3D12_RESOURCE_STATE_COPY_SOURCE);
    transition(commands, output, storage, D3D12_RESOURCE_STATE_COPY_DEST);
    ID3D12GraphicsCommandList_CopyResource(commands, output, color);
    transition(commands, color, D3D12_RESOURCE_STATE_COPY_SOURCE, read);
    transition(commands, output, D3D12_RESOURCE_STATE_COPY_DEST, storage);
    tb_rhi_cmd_end_native(frame->list);

    tb_rhi_cmd_barrier(frame->list, TB_TEMPORARY(tb_rhi_barrier, .texture = read_back,
                                                 .before = TB_RHI_STATE_SHADER_READ,
                                                 .after = TB_RHI_STATE_COPY_SOURCE));
    tb_rhi_cmd_copy_texture_to_buffer(frame->list,
                                      TB_TEMPORARY(tb_rhi_texture_copy, .buffer = made->motion,
                                                   .row_pitch = made->pitch, .texture = read_back));
    tb_rhi_cmd_barrier(frame->list, TB_TEMPORARY(tb_rhi_barrier, .texture = read_back,
                                                 .before = TB_RHI_STATE_COPY_SOURCE,
                                                 .after = TB_RHI_STATE_SHADER_READ));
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

static const tb_upscaler denoising = {.name = "denoise",
                                      .title = "Denoise",
                                      .version = 1,
                                      .available = copier_available,
                                      .create = copier_create,
                                      .destroy = copier_destroy,
                                      .render_size = copier_render_size,
                                      .record = copier_record,
                                      .denoises = copier_denoises};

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

/* A window and a renderer on WARP, or a skipped case. */
static tb_renderer *open_renderer(tb_window_system **system, tb_window **window)
{
    tb_renderer *renderer = NULL;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_renderer_options options = {.profile = TB_RENDERER_PROFILE_FULL};

    if (tb_window_system_open(NULL, system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(*system,
                         TB_TEMPORARY(tb_window_options, .title = "upscaler", .width = WIDTH,
                                      .height = HEIGHT, .fixed_size = true),
                         window, NULL),
        ==, TB_WINDOW_OK);
    options.window = *window;
    options.device = TB_LITERAL(tb_rhi_device_options){
        .backend = TB_RHI_BACKEND_D3D12, .adapter = TB_RHI_ADAPTER_SOFTWARE, .validation = true};
    if (tb_renderer_create(&options, &renderer, &error) != TB_RHI_OK)
    {
        tb_window_destroy(*window);
        tb_window_system_close(*system);
        TB_TEST_SKIP("no renderer: %s", error.message);
    }
    return renderer;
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
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    tb_renderer_upscaler_status status = {0};
    uint32_t width = 0;
    uint32_t height = 0;
    uint16_t halves[2] = {0};

    tb_renderer *const renderer = open_renderer(&system, &window);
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
        camera.position = TB_LITERAL(tb_vec3){0, 0, 3};
        camera.orientation =
            tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){0, 1, 0}, turn * (float)(frame - 2));
        TB_TEST_REQUIRE(
            tb_renderer_begin_frame(renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
        tb_renderer_draw_mesh_shaded(renderer, cube, tb_mat4_identity(),
                                     TB_LITERAL(tb_vec4){1, 0, 0, 1}, TB_MESH_FLAT);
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

/* The guide's four numbers in the middle of the picture, of a cube of a
 * metal and one that is matte, lit by a lamp whose shadows are traced. */
static void read_guide(tb_renderer *renderer, const tb_mesh *cube, const tb_material *material,
                       int guide, float numbers[4])
{
    tb_camera camera = tb_camera_perspective(tb_radians(60.0f));
    uint16_t halves[4] = {0};
    uint32_t width = 0;
    uint32_t height = 0;

    copies.guide = guide;
    camera.position = TB_LITERAL(tb_vec3){0, 0, 3};
    TB_TEST_REQUIRE(tb_renderer_begin_frame(renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    tb_renderer_draw_mesh_material(renderer, cube, tb_mat4_identity(), material);
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(renderer), ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_wait_idle(tb_renderer_device(renderer)), ==, TB_RHI_OK);
    tb_renderer_size(renderer, &width, &height);
    tb_rhi_buffer_read(tb_renderer_device(renderer), copies.motion,
                       (uint64_t)height / 2u * copies.pitch + (uint64_t)width / 2u * 8u, halves,
                       sizeof(halves));
    for (int index = 0; index < 4; index++)
    {
        numbers[index] = from_half(halves[index]);
    }
}

/* One that denoises is given the rays' light as it was traced, and what each
 * surface is; and the engine denoises where it is not to, or no rays are. */
TB_TEST(upscaler_d3d12, one_that_denoises_is_told_what_each_surface_is)
{
    tb_window_system *system = NULL;
    tb_window *window = NULL;
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    tb_renderer_capabilities capabilities = TB_ZERO;
    tb_renderer_upscaler_status status = {0};
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;
    uint32_t width = 0;
    float numbers[4] = {0};
    tb_renderer *const renderer = open_renderer(&system, &window);

    tb_renderer_capabilities_of(renderer, &capabilities);
    if (!capabilities.ray_tracing)
    {
        tb_renderer_destroy(renderer);
        tb_window_destroy(window);
        tb_window_system_close(system);
        TB_TEST_SKIP("no rays here: %s", capabilities.ray_tracing_reason);
    }
    tb_renderer_size(renderer, &width, &copies.height);
    /* Four halves a texel. */
    copies.pitch = (width * 8u + PITCH_ALIGNMENT - 1u) / PITCH_ALIGNMENT * PITCH_ALIGNMENT;
    TB_TEST_REQUIRE(tb_renderer_add_upscaler(renderer, &denoising));
    quality.upscaler = "denoise";
    quality.ray_shadows = true;
    quality.ray_reflections = true;
    tb_renderer_set_quality(renderer, &quality);
    tb_mesh *const cube = tb_mesh_create_shape(renderer, TB_MESH_CUBE, 1);
    desc.base_color_factor = TB_LITERAL(tb_vec4){0.5f, 0.25f, 0.125f, 1.0f};
    desc.roughness = 0.75f;
    tb_material *const matte = tb_material_create(renderer, &desc);
    desc.metallic = 1.0f;
    tb_material *const metal = tb_material_create(renderer, &desc);
    desc.metallic = 0.0f;
    desc.transmission = 1.0f;
    desc.roughness = 0.25f;
    tb_material *const glass = tb_material_create(renderer, &desc);

    read_guide(renderer, cube, matte, 0, numbers);
    TB_TEST_EXPECT(copies.noisy && copies.reflect);
    TB_TEST_EXPECT_FLOAT_NEAR(numbers[0], 0.5f, 0.01f);
    TB_TEST_EXPECT_FLOAT_NEAR(numbers[1], 0.25f, 0.01f);
    TB_TEST_EXPECT_FLOAT_NEAR(numbers[2], 0.125f, 0.01f);
    tb_renderer_upscaler_status_of(renderer, &status);
    TB_TEST_EXPECT(status.running == &denoising && status.denoised);
    read_guide(renderer, cube, metal, 0, numbers);
    TB_TEST_EXPECT_FLOAT_NEAR(numbers[0], 0.0f, 0.01f);
    read_guide(renderer, cube, metal, 1, numbers);
    TB_TEST_EXPECT_FLOAT(numbers[0], >, 1.5f * numbers[1]);
    TB_TEST_EXPECT_FLOAT(numbers[1], >, 0.1f);
    read_guide(renderer, cube, matte, 2, numbers);
    TB_TEST_EXPECT_FLOAT_NEAR(numbers[2], 1.0f, 0.01f);
    TB_TEST_EXPECT_FLOAT_NEAR(numbers[3], 0.75f, 0.01f);
    /* Glass is told of by its own shape, and by no albedo to divide by. */
    read_guide(renderer, cube, glass, 2, numbers);
    TB_TEST_EXPECT_FLOAT_NEAR(numbers[2], 1.0f, 0.01f);
    TB_TEST_EXPECT_FLOAT_NEAR(numbers[3], 0.25f, 0.01f);
    read_guide(renderer, cube, glass, 0, numbers);
    TB_TEST_EXPECT_FLOAT_NEAR(numbers[1], 1.0f, 0.01f);

    quality.ray_reflections = false;
    tb_renderer_set_quality(renderer, &quality);
    read_guide(renderer, cube, matte, 0, numbers);
    TB_TEST_EXPECT(copies.noisy && !copies.reflect);
    quality.ray_shadows = false;
    tb_renderer_set_quality(renderer, &quality);
    copies.guide = 0;
    {
        tb_camera camera = tb_camera_perspective(1.0f);
        TB_TEST_REQUIRE(
            tb_renderer_begin_frame(renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
        TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(renderer), ==, TB_RHI_OK);
    }
    TB_TEST_EXPECT(!copies.noisy);
    quality.ray_shadows = true;
    quality.ray_reconstruction = false;
    tb_renderer_set_quality(renderer, &quality);
    {
        tb_camera camera = tb_camera_perspective(1.0f);
        TB_TEST_REQUIRE(
            tb_renderer_begin_frame(renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
        tb_renderer_draw_mesh_material(renderer, cube, tb_mat4_identity(), matte);
        TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(renderer), ==, TB_RHI_OK);
    }
    TB_TEST_EXPECT(!copies.noisy);
    tb_renderer_upscaler_status_of(renderer, &status);
    TB_TEST_EXPECT(!status.denoised);
    tb_material_destroy(renderer, glass);
    tb_material_destroy(renderer, metal);
    tb_material_destroy(renderer, matte);
    tb_mesh_destroy(renderer, cube);
    tb_renderer_destroy(renderer);
    tb_window_destroy(window);
    tb_window_system_close(system);
}
