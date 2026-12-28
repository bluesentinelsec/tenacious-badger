/* The Vulkan backend, on whatever Vulkan device the machine has: a GPU's
 * driver, or in CI Mesa's lavapipe, which draws on the CPU. Targets clear,
 * buffers and textures copy through the GPU, triangles cover what they
 * should with depth and culling, shaders reach textures, samplers and
 * buffers by the heap indices their constants hold, and a compute shader
 * writes a buffer. Its shaders are the RHI tests' (tests/data/rhi), compiled
 * here to SPIR-V by the shader compiler alone. Each test reads its pixels
 * back and checks them; each skips where the machine has no Vulkan device
 * the backend can run on, saying why. */
#include "badger/arena.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/log.h"
#include "badger/rhi.h"
#include "badger/shader.h"
#include "badger/shader_library.h"
#include "badger/str.h"
#include "badger/window.h"

#include "tb_test.h"
#include "test_data.h"

#include <string.h>

extern const tb_test_file tb_rhi_hlsl_files[];
extern const size_t tb_rhi_hlsl_files_count;

#define PITCH 256u

typedef struct gpu
{
    tb_rhi_device *device;
    tb_rhi_device_info info;
    tb_log *log;
} gpu;

/* A Vulkan device with validation where its layer is installed, or a
 * skipped case where the machine has none. */
static void open_vulkan(gpu *opened)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_device_options options = {.backend = TB_RHI_BACKEND_VULKAN, .validation = true};
    *opened = (gpu){0};
    opened->log = tb_log_get("test.vulkan");
    options.log = opened->log;
    if (tb_rhi_device_create(&options, &opened->device, &error) != TB_RHI_OK)
    {
        (void)tb_log_shutdown();
        TB_TEST_SKIP("no Vulkan device: %s", error.message);
    }
    tb_rhi_device_info_of(opened->device, &opened->info);
}

static void close_vulkan(gpu *opened)
{
    tb_rhi_device_destroy(opened->device);
    (void)tb_log_shutdown();
}

static tb_shader_stage shader_stage(tb_rhi_stage stage)
{
    switch (stage)
    {
    case TB_RHI_STAGE_VERTEX:
        return TB_SHADER_STAGE_VERTEX;
    case TB_RHI_STAGE_PIXEL:
        return TB_SHADER_STAGE_PIXEL;
    case TB_RHI_STAGE_COMPUTE:
        break;
    }
    return TB_SHADER_STAGE_COMPUTE;
}

/* Compile an entry point of a shader of tests/data/rhi to SPIR-V, and make it. */
static tb_rhi_shader make_shader(gpu *opened, const char *name, const char *entry,
                                 tb_rhi_stage stage)
{
    const tb_test_file *file = NULL;
    tb_shader_compile_request request = {0};
    tb_shader_compiled compiled = {0};
    tb_arena *const arena = tb_arena_create(0);
    tb_rhi_shader shader = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    for (size_t index = 0; index < tb_rhi_hlsl_files_count; index++)
    {
        file = tb_str_equal(tb_rhi_hlsl_files[index].name, name) ? &tb_rhi_hlsl_files[index] : file;
    }
    TB_TEST_REQUIRE_POINTER(file, !=, NULL);
    const tb_shader_file source = {"/Engine/Private/Test.hlsl", (const char *)file->bytes,
                                   file->length};
    request.source.path = source.path;
    request.source.files = &source;
    request.source.file_count = 1;
    request.entry_point = entry;
    request.stage = shader_stage(stage);
    request.target = TB_SHADER_TARGET_SPIRV;
    const tb_shader_result result = tb_shader_compile(&request, arena, &compiled);
    if (compiled.diagnostic_count > 0)
    {
        TB_TEST_CONTEXT("%s: %s", name, compiled.diagnostics[0].message);
    }
    TB_TEST_REQUIRE_INT(result, ==, TB_SHADER_OK);
    const tb_rhi_result made = tb_rhi_shader_create(
        opened->device,
        &(tb_rhi_shader_desc){
            .stage = stage, .code = compiled.code, .size = compiled.code_size, .name = name},
        &shader, &error);
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_REQUIRE_UINT(made, ==, TB_RHI_OK);
    tb_arena_destroy(arena);
    return shader;
}

/* A target of RGBA8 a test draws into, and a buffer to read it back. */
typedef struct target
{
    tb_rhi_texture texture;
    tb_rhi_buffer readback;
} target;

static target make_target(tb_rhi_device *device, uint32_t width, uint32_t height)
{
    target made = {0};
    TB_TEST_REQUIRE_UINT(
        tb_rhi_texture_create(
            device,
            &(tb_rhi_texture_desc){.format = TB_RHI_FORMAT_R8G8B8A8_UNORM,
                                   .width = width,
                                   .height = height,
                                   .usage = TB_RHI_TEXTURE_RENDER_TARGET | TB_RHI_TEXTURE_SAMPLED,
                                   .name = "target"},
            &made.texture, NULL),
        ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_buffer_create(device,
                             &(tb_rhi_buffer_desc){.size = (uint64_t)PITCH * height,
                                                   .memory = TB_RHI_MEMORY_READBACK,
                                                   .name = "readback"},
                             &made.readback, NULL),
        ==, TB_RHI_OK);
    return made;
}

static void copy_back(tb_rhi_command_list *list, const target *drawn)
{
    tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.texture = drawn->texture,
                                               .before = TB_RHI_STATE_RENDER_TARGET,
                                               .after = TB_RHI_STATE_COPY_SOURCE});
    tb_rhi_cmd_copy_texture_to_buffer(list, &(tb_rhi_texture_copy){.buffer = drawn->readback,
                                                                   .row_pitch = PITCH,
                                                                   .texture = drawn->texture});
}

static void submit_and_wait(tb_rhi_device *device, tb_rhi_command_list *list)
{
    uint64_t submission = 0;
    TB_TEST_REQUIRE_UINT(tb_rhi_submit(device, &list, 1, &submission), ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_wait(device, submission), ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(tb_rhi_completed(device), >=, submission);
}

static void begin_target(tb_rhi_command_list *list, const target *drawn, const float clear[4])
{
    tb_rhi_pass pass = {.color_count = 1};
    tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.texture = drawn->texture,
                                               .before = TB_RHI_STATE_COMMON,
                                               .after = TB_RHI_STATE_RENDER_TARGET});
    pass.colors[0] = (tb_rhi_color_target){.texture = drawn->texture, .load = TB_RHI_LOAD_CLEAR};
    memcpy(pass.colors[0].clear, clear, sizeof(pass.colors[0].clear));
    tb_rhi_cmd_begin_pass(list, &pass);
}

static uint32_t pixel(tb_rhi_device *device, const target *drawn, uint32_t x, uint32_t y)
{
    uint8_t bytes[4] = {0};
    tb_rhi_buffer_read(device, drawn->readback, (uint64_t)y * PITCH + (uint64_t)x * 4u, bytes, 4);
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 |
           (uint32_t)bytes[3] << 24;
}

/* Whether each channel of two RGBA8 pixels is within one level of the
 * other's: GPUs round a clear's halves either way. */
static bool near_pixel(uint32_t a, uint32_t b)
{
    for (uint32_t shift = 0; shift < 32; shift += 8)
    {
        const int difference = (int)((a >> shift) & 0xFFu) - (int)((b >> shift) & 0xFFu);
        if (difference > 1 || difference < -1)
        {
            return false;
        }
    }
    return true;
}

static void free_target(tb_rhi_device *device, const target *drawn)
{
    tb_rhi_texture_destroy(device, drawn->texture);
    tb_rhi_buffer_destroy(device, drawn->readback);
}

/* ------------------------------------------------------------------------- */

/* The device says what it is, and that it has Shader Model 6.6's bindless
 * heaps, which every device the backend takes has. */
TB_TEST(rhi_vulkan, the_device_describes_itself)
{
    gpu opened = {0};
    open_vulkan(&opened);
    TB_TEST_EXPECT_UINT(opened.info.backend, ==, TB_RHI_BACKEND_VULKAN);
    TB_TEST_EXPECT(opened.info.adapter[0] != '\0');
    TB_TEST_EXPECT_UINT(opened.info.shader_model, ==, 66);
    TB_TEST_EXPECT_UINT(opened.info.max_texture_size, >=, 4096);
    TB_TEST_EXPECT((opened.info.features & TB_RHI_FEATURE_BINDLESS) != 0);
    TB_TEST_EXPECT((opened.info.features & TB_RHI_FEATURE_HEAP_INDICES) != 0);
    TB_TEST_EXPECT_UINT(opened.info.bindless_resources, ==, 65536);
    close_vulkan(&opened);
}

TB_TEST(rhi_vulkan, a_cleared_target_reads_back)
{
    static const float clear[4] = {0.25f, 0.5f, 0.75f, 1.0f};
    gpu opened = {0};
    open_vulkan(&opened);
    const target drawn = make_target(opened.device, 8, 4);
    tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened.device);
    tb_rhi_cmd_begin_marker(list, "clear");
    begin_target(list, &drawn, clear);
    tb_rhi_cmd_end_pass(list);
    copy_back(list, &drawn);
    tb_rhi_cmd_end_marker(list);
    submit_and_wait(opened.device, list);
    TB_TEST_EXPECT(near_pixel(pixel(opened.device, &drawn, 0, 0), 0xFFBF8040u));
    TB_TEST_EXPECT(near_pixel(pixel(opened.device, &drawn, 7, 3), 0xFFBF8040u));
    free_target(opened.device, &drawn);
    close_vulkan(&opened);
}

/* The GPU writes its clock where it is asked to, in a pass and out of one,
 * the later the greater; a list made again begins again. */
TB_TEST(rhi_vulkan, timestamps_are_written_in_order)
{
    static const float clear[4] = {0};
    gpu opened = {0};
    tb_rhi_buffer stamps = {0};
    open_vulkan(&opened);
    if ((opened.info.features & TB_RHI_FEATURE_TIMESTAMPS) == 0)
    {
        close_vulkan(&opened);
        TB_TEST_SKIP("this Vulkan device has no timestamps");
    }
    const target drawn = make_target(opened.device, 8, 4);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_buffer_create(opened.device,
                             &(tb_rhi_buffer_desc){.size = 40, .memory = TB_RHI_MEMORY_READBACK},
                             &stamps, NULL),
        ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(opened.info.timestamp_frequency, >, 0);
    for (int round = 0; round < 2; round++)
    {
        uint64_t ticks[5] = {0};
        tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened.device);
        tb_rhi_cmd_timestamp(list, stamps, 0);
        begin_target(list, &drawn, clear);
        tb_rhi_cmd_timestamp(list, stamps, 8);
        tb_rhi_cmd_end_pass(list);
        tb_rhi_cmd_timestamp(list, stamps, 32);
        submit_and_wait(opened.device, list);
        tb_rhi_buffer_read(opened.device, stamps, 0, ticks, sizeof(ticks));
        TB_TEST_CONTEXT("round %d", round);
        TB_TEST_EXPECT_UINT(ticks[0], >, 0);
        TB_TEST_EXPECT_UINT(ticks[1], >=, ticks[0]);
        TB_TEST_EXPECT_UINT(ticks[4], >=, ticks[1]);
    }
    tb_rhi_buffer_destroy(opened.device, stamps);
    free_target(opened.device, &drawn);
    close_vulkan(&opened);
}

#define MANY_LISTS ((size_t)150)

/* A submission holds as many lists as its caller gives, as D3D12's does:
 * more than a batch of the backend's own, the last of them drawing what is
 * read back. */
TB_TEST(rhi_vulkan, a_submission_of_more_lists_than_a_batch_runs_them_all)
{
    static const float clear[4] = {0.25f, 0.5f, 0.75f, 1.0f};
    tb_rhi_command_list *lists[MANY_LISTS] = {0};
    gpu opened = {0};
    open_vulkan(&opened);
    const target drawn = make_target(opened.device, 8, 4);
    for (size_t index = 0; index < MANY_LISTS; index++)
    {
        lists[index] = tb_rhi_command_list_begin(opened.device);
    }
    begin_target(lists[MANY_LISTS - 1], &drawn, clear);
    tb_rhi_cmd_end_pass(lists[MANY_LISTS - 1]);
    copy_back(lists[MANY_LISTS - 1], &drawn);
    uint64_t submission = 0;
    TB_TEST_REQUIRE_UINT(tb_rhi_submit(opened.device, lists, MANY_LISTS, &submission), ==,
                         TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_wait(opened.device, submission), ==, TB_RHI_OK);
    TB_TEST_EXPECT(near_pixel(pixel(opened.device, &drawn, 0, 0), 0xFFBF8040u));
    TB_TEST_EXPECT(near_pixel(pixel(opened.device, &drawn, 7, 3), 0xFFBF8040u));
    free_target(opened.device, &drawn);
    close_vulkan(&opened);
}

/* Copies preserve bytes through GPU memory and across device recreation. */
TB_TEST(rhi_vulkan, buffers_copy_through_the_gpu)
{
    gpu opened = {0};
    tb_rhi_buffer upload = {0};
    tb_rhi_buffer middle = {0};
    tb_rhi_buffer readback = {0};
    uint32_t written[64] = {0};
    uint32_t read[64] = {0};
    open_vulkan(&opened);
    for (uint32_t index = 0; index < 64; index++)
    {
        written[index] = index * 2654435761u;
    }
    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(opened.device,
                                              &(tb_rhi_buffer_desc){.size = sizeof(written),
                                                                    .usage = TB_RHI_BUFFER_VERTEX,
                                                                    .memory = TB_RHI_MEMORY_UPLOAD},
                                              &upload, NULL),
                         ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_buffer_create(
            opened.device,
            &(tb_rhi_buffer_desc){.size = sizeof(written),
                                  .usage = TB_RHI_BUFFER_SHADER_READ | TB_RHI_BUFFER_STORAGE},
            &middle, NULL),
        ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_buffer_create(
            opened.device,
            &(tb_rhi_buffer_desc){.size = sizeof(written), .memory = TB_RHI_MEMORY_READBACK},
            &readback, NULL),
        ==, TB_RHI_OK);
    tb_rhi_buffer_write(opened.device, upload, 0, written, sizeof(written) / 2);
    tb_rhi_buffer_write(opened.device, upload, sizeof(written) / 2, written + 32,
                        sizeof(written) / 2);
    tb_rhi_command_list_discard(tb_rhi_command_list_begin(opened.device));
    tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened.device);
    tb_rhi_cmd_copy_buffer(list, middle, 0, upload, 0, sizeof(written));
    tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.buffer = middle,
                                               .before = TB_RHI_STATE_COPY_DEST,
                                               .after = TB_RHI_STATE_COPY_SOURCE});
    tb_rhi_cmd_copy_buffer(list, readback, 0, middle, 0, sizeof(written));
    submit_and_wait(opened.device, list);
    const size_t half = sizeof(written) / 2;
    uint32_t second[32] = {0};
    memset(second, 0xAB, sizeof(second));
    tb_rhi_buffer_write(opened.device, upload, half, second, sizeof(second));
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    const tb_rhi_result recreated = tb_rhi_device_recreate(opened.device, &error);
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_REQUIRE_UINT(recreated, ==, TB_RHI_OK);
    tb_rhi_buffer_read(opened.device, readback, 0, read, sizeof(read));
    TB_TEST_EXPECT_BYTES(read, written, sizeof(read));
    tb_rhi_command_list *const copied = tb_rhi_command_list_begin(opened.device);
    tb_rhi_cmd_copy_buffer(copied, readback, 0, upload, half, half);
    tb_rhi_cmd_copy_buffer(copied, readback, half, middle, 0, half);
    submit_and_wait(opened.device, copied);
    tb_rhi_buffer_read(opened.device, readback, 0, read, sizeof(read));
    TB_TEST_EXPECT_BYTES(read, second, half);
    TB_TEST_EXPECT_BYTES(read + 32, written, half);
    tb_rhi_buffer_destroy(opened.device, upload);
    tb_rhi_buffer_destroy(opened.device, middle);
    tb_rhi_buffer_destroy(opened.device, readback);
    close_vulkan(&opened);
}

/* A multisampled image with contents cannot use Vulkan's buffer-image copy.
 * A refusal leaves the same device usable and recreation can be retried. */
TB_TEST(rhi_vulkan, recreation_with_a_multisampled_image_can_be_retried)
{
    gpu opened = {0};
    tb_rhi_texture texture = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    open_vulkan(&opened);
    const tb_rhi_texture_desc desc = {.format = TB_RHI_FORMAT_R8G8B8A8_UNORM,
                                      .width = 8,
                                      .height = 8,
                                      .samples = 4,
                                      .usage = TB_RHI_TEXTURE_RENDER_TARGET};
    TB_TEST_REQUIRE_UINT(tb_rhi_texture_create(opened.device, &desc, &texture, NULL), ==,
                         TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_device_recreate(opened.device, &error), ==, TB_RHI_OK);
    tb_rhi_command_list *const clear = tb_rhi_command_list_begin(opened.device);
    const tb_rhi_pass pass = {
        .color_count = 1,
        .colors = {{.texture = texture, .load = TB_RHI_LOAD_CLEAR, .clear = {1, 0, 0, 1}}}};
    tb_rhi_cmd_begin_pass(clear, &pass);
    tb_rhi_cmd_end_pass(clear);
    submit_and_wait(opened.device, clear);
    const uint64_t submission = tb_rhi_completed(opened.device);
    TB_TEST_EXPECT_UINT(tb_rhi_device_recreate(opened.device, &error), ==, TB_RHI_UNAVAILABLE);
    TB_TEST_EXPECT_STRING(error.message, ==, "Vulkan cannot recreate a live multisampled texture");
    TB_TEST_EXPECT_UINT(tb_rhi_wait_idle(opened.device), ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(tb_rhi_completed(opened.device), ==, submission);
    tb_rhi_texture_destroy(opened.device, texture);
    TB_TEST_REQUIRE_UINT(tb_rhi_device_recreate(opened.device, &error), ==, TB_RHI_OK);
    close_vulkan(&opened);
}

/* Texels in the second mip and array layer survive replacing the device. */
TB_TEST(rhi_vulkan, recreation_preserves_texture_levels_and_layers)
{
    gpu opened = {0};
    tb_rhi_buffer staging = {0};
    tb_rhi_buffer readback = {0};
    tb_rhi_texture texture = {0};
    uint8_t texels[PITCH * 4] = {0};
    uint8_t read[PITCH * 4] = {0};
    open_vulkan(&opened);
    for (size_t index = 0; index < sizeof(texels); index++)
    {
        texels[index] = (uint8_t)(index * 7u);
    }
    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(opened.device,
                                              &(tb_rhi_buffer_desc){.size = sizeof(texels),
                                                                    .memory = TB_RHI_MEMORY_UPLOAD},
                                              &staging, NULL),
                         ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_buffer_create(
            opened.device,
            &(tb_rhi_buffer_desc){.size = sizeof(read), .memory = TB_RHI_MEMORY_READBACK},
            &readback, NULL),
        ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_texture_create(opened.device,
                              &(tb_rhi_texture_desc){.format = TB_RHI_FORMAT_R8G8B8A8_UNORM,
                                                     .width = 8,
                                                     .height = 8,
                                                     .layers = 2,
                                                     .mips = 2,
                                                     .usage = TB_RHI_TEXTURE_SAMPLED},
                              &texture, NULL),
        ==, TB_RHI_OK);
    tb_rhi_buffer_write(opened.device, staging, 0, texels, sizeof(texels));
    tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened.device);
    tb_rhi_cmd_copy_buffer_to_texture(
        list, &(tb_rhi_texture_copy){
                  .buffer = staging, .row_pitch = PITCH, .texture = texture, .mip = 1, .layer = 1});
    submit_and_wait(opened.device, list);
    const uint64_t completed = tb_rhi_completed(opened.device);
    const uint32_t index = tb_rhi_texture_index(opened.device, texture);
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    const tb_rhi_result recreated = tb_rhi_device_recreate(opened.device, &error);
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_REQUIRE_UINT(recreated, ==, TB_RHI_OK);
    TB_TEST_EXPECT((opened.info.features & TB_RHI_FEATURE_DEVICE_RECREATE) != 0);
    TB_TEST_EXPECT_UINT(tb_rhi_completed(opened.device), ==, completed);
    TB_TEST_EXPECT_UINT(tb_rhi_texture_index(opened.device, texture), ==, index);
    tb_rhi_command_list *const download = tb_rhi_command_list_begin(opened.device);
    tb_rhi_cmd_copy_texture_to_buffer(
        download,
        &(tb_rhi_texture_copy){
            .buffer = readback, .row_pitch = PITCH, .texture = texture, .mip = 1, .layer = 1});
    submit_and_wait(opened.device, download);
    TB_TEST_EXPECT_UINT(tb_rhi_completed(opened.device), ==, completed + 1);
    tb_rhi_buffer_read(opened.device, readback, 0, read, sizeof(read));
    for (size_t row = 0; row < 4; row++)
    {
        TB_TEST_EXPECT(memcmp(&read[row * PITCH], &texels[row * PITCH], 16) == 0);
    }
    tb_rhi_texture_destroy(opened.device, texture);
    tb_rhi_buffer_destroy(opened.device, staging);
    tb_rhi_buffer_destroy(opened.device, readback);
    close_vulkan(&opened);
}

/* A triangle that covers the target paints every pixel the color its push
 * constants give. */
TB_TEST(rhi_vulkan, a_triangle_covers_the_target)
{
    static const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    static const float green[4] = {0.0f, 1.0f, 0.0f, 1.0f};
    gpu opened = {0};
    tb_rhi_graphics_pipeline_desc desc = {0};
    tb_rhi_pipeline pipeline = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    open_vulkan(&opened);
    const target drawn = make_target(opened.device, 16, 16);
    desc.vertex = make_shader(&opened, "triangle.hlsl", "MainVS", TB_RHI_STAGE_VERTEX);
    desc.pixel = make_shader(&opened, "triangle.hlsl", "MainPS", TB_RHI_STAGE_PIXEL);
    desc.colors[0] = TB_RHI_FORMAT_R8G8B8A8_UNORM;
    desc.color_count = 1;
    desc.name = "triangle";
    const tb_rhi_result made =
        tb_rhi_graphics_pipeline_create(opened.device, &desc, &pipeline, &error);
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_REQUIRE_UINT(made, ==, TB_RHI_OK);
    tb_rhi_shader_destroy(opened.device, desc.vertex);
    tb_rhi_shader_destroy(opened.device, desc.pixel);
    tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened.device);
    begin_target(list, &drawn, black);
    tb_rhi_cmd_pipeline(list, pipeline);
    tb_rhi_cmd_push_constants(list, green, sizeof(green));
    tb_rhi_cmd_draw(list, 3, 1, 0, 0);
    tb_rhi_cmd_end_pass(list);
    copy_back(list, &drawn);
    submit_and_wait(opened.device, list);
    for (uint32_t y = 0; y < 16; y += 5)
    {
        for (uint32_t x = 0; x < 16; x += 5)
        {
            TB_TEST_EXPECT_HEX(pixel(opened.device, &drawn, x, y), ==, 0xFF00FF00u);
        }
    }
    tb_rhi_pipeline_destroy(opened.device, pipeline);
    free_target(opened.device, &drawn);
    close_vulkan(&opened);
}

/* Indexed vertices from a vertex buffer draw two quads, wound clockwise as
 * D3D sees them and culled at their backs; the nearer hides the farther
 * where they overlap, by reversed depth, and the left quad is at the left,
 * as D3D draws it. */
TB_TEST(rhi_vulkan, indexed_vertices_draw_with_depth)
{
    typedef struct vertex
    {
        float position[3];
        float color[4];
    } vertex;
    static const vertex vertices[8] = {
        {{-1, 1, 0.75f}, {1, 0, 0, 1}}, {{0, 1, 0.75f}, {1, 0, 0, 1}},
        {{0, -1, 0.75f}, {1, 0, 0, 1}}, {{-1, -1, 0.75f}, {1, 0, 0, 1}},
        {{-1, 1, 0.25f}, {0, 0, 1, 1}}, {{1, 1, 0.25f}, {0, 0, 1, 1}},
        {{1, -1, 0.25f}, {0, 0, 1, 1}}, {{-1, -1, 0.25f}, {0, 0, 1, 1}}};
    static const uint16_t indices[12] = {0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7};
    static const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    const tb_rhi_vertex_attribute attributes[2] = {
        {.semantic = "POSITION", .format = TB_RHI_FORMAT_R32G32B32_FLOAT},
        {.semantic = "COLOR", .format = TB_RHI_FORMAT_R32G32B32A32_FLOAT, .offset = 12}};
    gpu opened = {0};
    tb_rhi_texture depth = {0};
    tb_rhi_buffer geometry = {0};
    tb_rhi_buffer index_buffer = {0};
    tb_rhi_buffer depth_back = {0};
    tb_rhi_graphics_pipeline_desc desc = {0};
    tb_rhi_pipeline pipeline = {0};
    tb_rhi_pass pass = {.color_count = 1};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    float near_depth = 0.0f;
    open_vulkan(&opened);
    const target drawn = make_target(opened.device, 16, 16);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_texture_create(
            opened.device,
            &(tb_rhi_texture_desc){.format = TB_RHI_FORMAT_D32_FLOAT,
                                   .width = 16,
                                   .height = 16,
                                   .usage = TB_RHI_TEXTURE_DEPTH | TB_RHI_TEXTURE_SAMPLED},
            &depth, NULL),
        ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(opened.device,
                                              &(tb_rhi_buffer_desc){.size = sizeof(vertices),
                                                                    .usage = TB_RHI_BUFFER_VERTEX,
                                                                    .memory = TB_RHI_MEMORY_UPLOAD},
                                              &geometry, NULL),
                         ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(opened.device,
                                              &(tb_rhi_buffer_desc){.size = sizeof(indices),
                                                                    .usage = TB_RHI_BUFFER_INDEX,
                                                                    .memory = TB_RHI_MEMORY_UPLOAD},
                                              &index_buffer, NULL),
                         ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_buffer_create(
            opened.device,
            &(tb_rhi_buffer_desc){.size = (uint64_t)PITCH * 16, .memory = TB_RHI_MEMORY_READBACK},
            &depth_back, NULL),
        ==, TB_RHI_OK);
    tb_rhi_buffer_write(opened.device, geometry, 0, vertices, sizeof(vertices));
    tb_rhi_buffer_write(opened.device, index_buffer, 0, indices, sizeof(indices));
    desc.vertex = make_shader(&opened, "vertex_color.hlsl", "MainVS", TB_RHI_STAGE_VERTEX);
    desc.pixel = make_shader(&opened, "vertex_color.hlsl", "MainPS", TB_RHI_STAGE_PIXEL);
    desc.attributes = attributes;
    desc.attribute_count = 2;
    desc.buffers[0] = (tb_rhi_vertex_buffer_layout){.stride = sizeof(vertex)};
    desc.buffer_count = 1;
    desc.cull = TB_RHI_CULL_BACK;
    desc.clockwise_front = true;
    desc.depth_test = true;
    desc.depth_write = true;
    desc.depth_compare = TB_RHI_COMPARE_GREATER;
    desc.colors[0] = TB_RHI_FORMAT_R8G8B8A8_UNORM;
    desc.color_count = 1;
    desc.depth = TB_RHI_FORMAT_D32_FLOAT;
    const tb_rhi_result made =
        tb_rhi_graphics_pipeline_create(opened.device, &desc, &pipeline, &error);
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_REQUIRE_UINT(made, ==, TB_RHI_OK);
    tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened.device);
    pass.colors[0] = (tb_rhi_color_target){.texture = drawn.texture, .load = TB_RHI_LOAD_CLEAR};
    memcpy(pass.colors[0].clear, black, sizeof(black));
    pass.depth = (tb_rhi_depth_target){.texture = depth, .load = TB_RHI_LOAD_CLEAR, .clear = 0.0f};
    tb_rhi_cmd_begin_pass(list, &pass);
    tb_rhi_cmd_viewport(list, 0.0f, 0.0f, 16.0f, 16.0f, 0.0f, 1.0f);
    tb_rhi_cmd_scissor(list, (tb_rhi_rect){0, 0, 16, 16});
    tb_rhi_cmd_pipeline(list, pipeline);
    tb_rhi_cmd_vertex_buffer(list, 0, geometry, 0);
    tb_rhi_cmd_index_buffer(list, index_buffer, 0, TB_RHI_FORMAT_R16_UINT);
    tb_rhi_cmd_draw_indexed(list, 12, 1, 0, 0, 0);
    tb_rhi_cmd_end_pass(list);
    copy_back(list, &drawn);
    tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.texture = depth,
                                               .before = TB_RHI_STATE_DEPTH_WRITE,
                                               .after = TB_RHI_STATE_COPY_SOURCE});
    tb_rhi_cmd_copy_texture_to_buffer(
        list, &(tb_rhi_texture_copy){.buffer = depth_back, .row_pitch = PITCH, .texture = depth});
    submit_and_wait(opened.device, list);
    TB_TEST_EXPECT_HEX(pixel(opened.device, &drawn, 2, 8), ==, 0xFF0000FFu);
    TB_TEST_EXPECT_HEX(pixel(opened.device, &drawn, 13, 8), ==, 0xFFFF0000u);
    tb_rhi_buffer_read(opened.device, depth_back, (uint64_t)8 * PITCH + 2 * 4, &near_depth,
                       sizeof(near_depth));
    TB_TEST_EXPECT_FLOAT(near_depth, ==, 0.75f);
    tb_rhi_pipeline_destroy(opened.device, pipeline);
    tb_rhi_shader_destroy(opened.device, desc.vertex);
    tb_rhi_shader_destroy(opened.device, desc.pixel);
    tb_rhi_buffer_destroy(opened.device, geometry);
    tb_rhi_buffer_destroy(opened.device, index_buffer);
    tb_rhi_buffer_destroy(opened.device, depth_back);
    tb_rhi_texture_destroy(opened.device, depth);
    free_target(opened.device, &drawn);
    close_vulkan(&opened);
}

/* A shader samples a texture through the heap indices of the texture and of
 * a point sampler its push constants hold, so each pixel is its texel, the
 * top row of the texture at the top of the target. */
TB_TEST(rhi_vulkan, shaders_sample_textures_by_index)
{
    static const uint32_t texels[4] = {0xFF0000FFu, 0xFF00FF00u, 0xFFFF0000u, 0xFFFFFFFFu};
    static const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    gpu opened = {0};
    tb_rhi_texture texture = {0};
    tb_rhi_sampler sampler = {0};
    tb_rhi_buffer staging = {0};
    tb_rhi_graphics_pipeline_desc desc = {0};
    tb_rhi_pipeline pipeline = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    uint32_t draw[2] = {0};
    open_vulkan(&opened);
    const target drawn = make_target(opened.device, 2, 2);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_texture_create(opened.device,
                              &(tb_rhi_texture_desc){.format = TB_RHI_FORMAT_R8G8B8A8_UNORM,
                                                     .width = 2,
                                                     .height = 2,
                                                     .usage = TB_RHI_TEXTURE_SAMPLED},
                              &texture, NULL),
        ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_sampler_create(opened.device,
                              &(tb_rhi_sampler_desc){.min_filter = TB_RHI_FILTER_NEAREST,
                                                     .mag_filter = TB_RHI_FILTER_NEAREST,
                                                     .mip_filter = TB_RHI_FILTER_NEAREST,
                                                     .address_u = TB_RHI_ADDRESS_CLAMP,
                                                     .address_v = TB_RHI_ADDRESS_CLAMP},
                              &sampler, NULL),
        ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(opened.device,
                                              &(tb_rhi_buffer_desc){.size = PITCH * 2,
                                                                    .memory = TB_RHI_MEMORY_UPLOAD},
                                              &staging, NULL),
                         ==, TB_RHI_OK);
    tb_rhi_buffer_write(opened.device, staging, 0, &texels[0], 8);
    tb_rhi_buffer_write(opened.device, staging, PITCH, &texels[2], 8);
    desc.vertex = make_shader(&opened, "textured.hlsl", "MainVS", TB_RHI_STAGE_VERTEX);
    desc.pixel = make_shader(&opened, "textured.hlsl", "MainPS", TB_RHI_STAGE_PIXEL);
    desc.colors[0] = TB_RHI_FORMAT_R8G8B8A8_UNORM;
    desc.color_count = 1;
    const tb_rhi_result made =
        tb_rhi_graphics_pipeline_create(opened.device, &desc, &pipeline, &error);
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_REQUIRE_UINT(made, ==, TB_RHI_OK);
    draw[0] = tb_rhi_texture_index(opened.device, texture);
    draw[1] = tb_rhi_sampler_index(opened.device, sampler);
    tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened.device);
    tb_rhi_cmd_copy_buffer_to_texture(
        list, &(tb_rhi_texture_copy){.buffer = staging, .row_pitch = PITCH, .texture = texture});
    tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.texture = texture,
                                               .before = TB_RHI_STATE_COPY_DEST,
                                               .after = TB_RHI_STATE_SHADER_READ});
    begin_target(list, &drawn, black);
    tb_rhi_cmd_pipeline(list, pipeline);
    tb_rhi_cmd_push_constants(list, draw, sizeof(draw));
    tb_rhi_cmd_draw(list, 3, 1, 0, 0);
    tb_rhi_cmd_end_pass(list);
    copy_back(list, &drawn);
    submit_and_wait(opened.device, list);
    TB_TEST_EXPECT_HEX(pixel(opened.device, &drawn, 0, 0), ==, texels[0]);
    TB_TEST_EXPECT_HEX(pixel(opened.device, &drawn, 1, 0), ==, texels[1]);
    TB_TEST_EXPECT_HEX(pixel(opened.device, &drawn, 0, 1), ==, texels[2]);
    TB_TEST_EXPECT_HEX(pixel(opened.device, &drawn, 1, 1), ==, texels[3]);
    tb_rhi_pipeline_destroy(opened.device, pipeline);
    tb_rhi_shader_destroy(opened.device, desc.vertex);
    tb_rhi_shader_destroy(opened.device, desc.pixel);
    tb_rhi_sampler_destroy(opened.device, sampler);
    tb_rhi_texture_destroy(opened.device, texture);
    tb_rhi_buffer_destroy(opened.device, staging);
    free_target(opened.device, &drawn);
    close_vulkan(&opened);
}

/* A compute shader writes a buffer it reaches by the index its push
 * constants hold, scaled by a value from a constant buffer bound at b1. */
TB_TEST(rhi_vulkan, compute_writes_a_buffer_by_index)
{
    enum
    {
        WORDS = 100
    };
    gpu opened = {0};
    tb_rhi_buffer output = {0};
    tb_rhi_buffer constants = {0};
    tb_rhi_buffer readback = {0};
    tb_rhi_compute_pipeline_desc desc = {0};
    tb_rhi_pipeline pipeline = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    const uint32_t scale = 3;
    uint32_t dispatch[2] = {0};
    uint32_t read[WORDS] = {0};
    open_vulkan(&opened);
    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(opened.device,
                                              &(tb_rhi_buffer_desc){.size = sizeof(read),
                                                                    .usage = TB_RHI_BUFFER_STORAGE},
                                              &output, NULL),
                         ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(opened.device,
                                              &(tb_rhi_buffer_desc){.size = 512,
                                                                    .usage = TB_RHI_BUFFER_CONSTANT,
                                                                    .memory = TB_RHI_MEMORY_UPLOAD},
                                              &constants, NULL),
                         ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_buffer_create(
            opened.device,
            &(tb_rhi_buffer_desc){.size = sizeof(read), .memory = TB_RHI_MEMORY_READBACK},
            &readback, NULL),
        ==, TB_RHI_OK);
    tb_rhi_buffer_write(opened.device, constants, 256, &scale, sizeof(scale));
    desc.compute = make_shader(&opened, "fill.hlsl", "MainCS", TB_RHI_STAGE_COMPUTE);
    desc.name = "fill";
    const tb_rhi_result made =
        tb_rhi_compute_pipeline_create(opened.device, &desc, &pipeline, &error);
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_REQUIRE_UINT(made, ==, TB_RHI_OK);
    dispatch[0] = tb_rhi_buffer_storage_index(opened.device, output);
    dispatch[1] = WORDS;
    tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened.device);
    tb_rhi_cmd_pipeline(list, pipeline);
    tb_rhi_cmd_push_constants(list, dispatch, sizeof(dispatch));
    tb_rhi_cmd_constant_buffer(list, 0, constants, 256);
    tb_rhi_cmd_dispatch(list, 2, 1, 1);
    tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.buffer = output,
                                               .before = TB_RHI_STATE_STORAGE,
                                               .after = TB_RHI_STATE_COPY_SOURCE});
    tb_rhi_cmd_copy_buffer(list, readback, 0, output, 0, sizeof(read));
    submit_and_wait(opened.device, list);
    tb_rhi_buffer_read(opened.device, readback, 0, read, sizeof(read));
    TB_TEST_EXPECT_UINT(read[0], ==, 0);
    TB_TEST_EXPECT_UINT(read[1], ==, 3);
    TB_TEST_EXPECT_UINT(read[99], ==, 297);
    tb_rhi_pipeline_destroy(opened.device, pipeline);
    tb_rhi_shader_destroy(opened.device, desc.compute);
    tb_rhi_buffer_destroy(opened.device, output);
    tb_rhi_buffer_destroy(opened.device, constants);
    tb_rhi_buffer_destroy(opened.device, readback);
    close_vulkan(&opened);
}

TB_TEST(rhi_vulkan, bytes_that_are_not_spirv_are_refused)
{
    static const uint32_t dxbc[2] = {0x43425844u, 0};
    gpu opened = {0};
    tb_rhi_shader shader = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    open_vulkan(&opened);
    TB_TEST_EXPECT_UINT(
        tb_rhi_shader_create(
            opened.device,
            &(tb_rhi_shader_desc){.stage = TB_RHI_STAGE_PIXEL, .code = dxbc, .size = sizeof(dxbc)},
            &shader, &error),
        ==, TB_RHI_SYSTEM_ERROR);
    TB_TEST_EXPECT(error.message[0] != '\0');
    close_vulkan(&opened);
}

/* A shader of the engine's manifest, compiled to SPIR-V and made. */
static tb_rhi_shader engine_shader(gpu *opened, const tb_shader_manifest_entry *entry,
                                   tb_arena *arena)
{
    const tb_shader_loader loader = tb_shader_engine_loader();
    tb_shader_compile_request request = {0};
    request.source.path = entry->path;
    request.source.loader = &loader;
    request.source.defines = entry->defines;
    request.source.define_count = entry->define_count;
    request.entry_point = entry->entry_point;
    request.stage = entry->stage;
    request.target = TB_SHADER_TARGET_SPIRV;
    tb_shader_compiled compiled = {0};
    TB_TEST_REQUIRE_UINT(tb_shader_compile(&request, arena, &compiled), ==, TB_SHADER_OK);
    const tb_rhi_stage stage = entry->stage == TB_SHADER_STAGE_VERTEX  ? TB_RHI_STAGE_VERTEX
                               : entry->stage == TB_SHADER_STAGE_PIXEL ? TB_RHI_STAGE_PIXEL
                                                                       : TB_RHI_STAGE_COMPUTE;
    tb_rhi_shader shader = {0};
    TB_TEST_REQUIRE_UINT(tb_rhi_shader_create(opened->device,
                                              &(tb_rhi_shader_desc){.stage = stage,
                                                                    .code = compiled.code,
                                                                    .size = compiled.code_size,
                                                                    .name = entry->path},
                                              &shader, NULL),
                         ==, TB_RHI_OK);
    return shader;
}

/* Every shader of the engine's manifest makes a pipeline the driver takes:
 * the shader compiler's SPIR-V, compiled by the driver. Vertex and pixel
 * shaders of one file make one pipeline, with the attributes the engine's
 * meshes give and targets of each shape the renderer draws to. */
TB_TEST(rhi_vulkan, the_engine_shaders_make_pipelines)
{
    gpu opened = {0};
    tb_fs_buffer text = {0};
    tb_shader_manifest manifest = {0};
    /* Opened first: a case skipped where there is no device holds nothing. */
    open_vulkan(&opened);
    tb_arena *const arena = tb_arena_create(0);
    const tb_path_view path = {TB_TEST_SHADER_MANIFEST, sizeof(TB_TEST_SHADER_MANIFEST) - 1};
    TB_TEST_REQUIRE_INT(tb_fs_read_file(path, NULL, 1u << 20, &text), ==, TB_FS_OK);
    TB_TEST_REQUIRE_INT(tb_shader_manifest_read((const char *)text.data, text.length,
                                                "Shaders.manifest", arena, &manifest),
                        ==, TB_SHADER_OK);
    const tb_rhi_vertex_attribute attributes[] = {
        {.semantic = "POSITION", .format = TB_RHI_FORMAT_R32G32B32_FLOAT},
        {.semantic = "NORMAL", .format = TB_RHI_FORMAT_R32G32B32_FLOAT, .offset = 12},
        {.semantic = "TEXCOORD", .format = TB_RHI_FORMAT_R32G32_FLOAT, .offset = 24},
        {.semantic = "COLOR", .format = TB_RHI_FORMAT_R32G32B32A32_FLOAT, .offset = 32},
        {.semantic = "PREVIOUS", .format = TB_RHI_FORMAT_R32G32B32_FLOAT}};
    size_t made = 0;
    for (size_t i = 0; i < manifest.entry_count; i++)
    {
        const tb_shader_manifest_entry *const entry = &manifest.entries[i];
        if (!tb_shader_manifest_entry_is_for(entry, "vulkan"))
        {
            continue;
        }
        TB_TEST_CONTEXT("%s %s", entry->path, entry->entry_point);
        tb_rhi_pipeline pipeline = {0};
        tb_rhi_error error = TB_RHI_ERROR_INIT;
        tb_rhi_result result = TB_RHI_OK;
        if (entry->stage == TB_SHADER_STAGE_COMPUTE)
        {
            const tb_rhi_compute_pipeline_desc desc = {
                .compute = engine_shader(&opened, entry, arena), .name = entry->path};
            result = tb_rhi_compute_pipeline_create(opened.device, &desc, &pipeline, &error);
            tb_rhi_shader_destroy(opened.device, desc.compute);
        }
        else if (entry->stage == TB_SHADER_STAGE_VERTEX && i + 1 < manifest.entry_count &&
                 tb_str_equal(manifest.entries[i + 1].path, entry->path))
        {
            tb_rhi_graphics_pipeline_desc desc = {0};
            desc.vertex = engine_shader(&opened, entry, arena);
            desc.pixel = engine_shader(&opened, &manifest.entries[i + 1], arena);
            desc.attributes = attributes;
            desc.attribute_count = sizeof(attributes) / sizeof(attributes[0]);
            /* States of every kind, varied across the pipelines. */
            desc.buffers[0] = (tb_rhi_vertex_buffer_layout){.stride = 48};
            desc.buffers[1] =
                (tb_rhi_vertex_buffer_layout){.stride = 16, .step = TB_RHI_STEP_INSTANCE};
            desc.buffer_count = 2;
            desc.cull = made % 2 == 0 ? TB_RHI_CULL_BACK : TB_RHI_CULL_FRONT;
            desc.wireframe = made % 3 == 0;
            desc.depth_bias = made % 2 == 0 ? 1.0f : 0.0f;
            desc.depth_bias_slope = 1.0f;
            desc.depth_write = true;
            desc.topology =
                made % 4 == 1 ? TB_RHI_TOPOLOGY_TRIANGLE_STRIP : TB_RHI_TOPOLOGY_TRIANGLES;
            desc.blend[1] = (tb_rhi_blend){.enabled = true,
                                           .color_source = TB_RHI_BLEND_SOURCE_ALPHA,
                                           .color_dest = TB_RHI_BLEND_ONE_MINUS_SOURCE_ALPHA,
                                           .alpha_source = TB_RHI_BLEND_ONE,
                                           .alpha_dest = TB_RHI_BLEND_ONE_MINUS_DEST_ALPHA,
                                           .write_mask_off = 8};
            desc.colors[0] = TB_RHI_FORMAT_R8G8B8A8_UNORM;
            desc.colors[1] = TB_RHI_FORMAT_R16G16_FLOAT;
            desc.colors[2] = TB_RHI_FORMAT_R8G8B8A8_UNORM;
            desc.color_count = 3;
            desc.depth = TB_RHI_FORMAT_D32_FLOAT;
            desc.depth_test = true;
            desc.depth_compare = TB_RHI_COMPARE_GREATER;
            desc.name = entry->path;
            result = tb_rhi_graphics_pipeline_create(opened.device, &desc, &pipeline, &error);
            tb_rhi_shader_destroy(opened.device, desc.vertex);
            tb_rhi_shader_destroy(opened.device, desc.pixel);
            i++;
        }
        else
        {
            continue;
        }
        TB_TEST_CONTEXT("%s", error.message);
        TB_TEST_EXPECT_UINT(result, ==, TB_RHI_OK);
        if (result == TB_RHI_OK)
        {
            tb_rhi_pipeline_destroy(opened.device, pipeline);
            made++;
        }
    }
    TB_TEST_EXPECT_UINT(made, >=, 12);
    close_vulkan(&opened);
    tb_fs_buffer_free(&text);
    tb_arena_destroy(arena);
}

/* Each adapter preference makes a device or says why there is none: a
 * low-power one where there is any device, and a software one on a device
 * such as lavapipe, which CI has. */
TB_TEST(rhi_vulkan, adapters_are_chosen_by_preference)
{
    const tb_rhi_adapter_preference preferences[] = {TB_RHI_ADAPTER_LOW_POWER,
                                                     TB_RHI_ADAPTER_SOFTWARE};
    gpu opened = {0};
    open_vulkan(&opened);
    close_vulkan(&opened);
    for (size_t i = 0; i < sizeof(preferences) / sizeof(preferences[0]); i++)
    {
        tb_rhi_device *device = NULL;
        tb_rhi_error error = TB_RHI_ERROR_INIT;
        const tb_rhi_device_options options = {.backend = TB_RHI_BACKEND_VULKAN,
                                               .adapter = preferences[i]};
        const tb_rhi_result made = tb_rhi_device_create(&options, &device, &error);
        TB_TEST_CONTEXT("%s", error.message);
        TB_TEST_EXPECT(made == TB_RHI_OK || made == TB_RHI_UNAVAILABLE);
        if (made == TB_RHI_OK)
        {
            tb_rhi_device_info info = {0};
            tb_rhi_device_info_of(device, &info);
            TB_TEST_EXPECT(preferences[i] != TB_RHI_ADAPTER_SOFTWARE || info.software);
            tb_rhi_device_destroy(device);
        }
        else
        {
            TB_TEST_EXPECT(error.message[0] != '\0');
        }
    }
}

/* Buffers small and large share blocks of memory and take memory of their
 * own, return it in any order, and memory taken again works: bytes copied
 * through a buffer made where others were come back whole. */
TB_TEST(rhi_vulkan, memory_returns_in_any_order_and_is_taken_again)
{
    enum
    {
        SMALL = 12,
        WORDS = 256
    };
    gpu opened = {0};
    tb_rhi_buffer small[SMALL] = {0};
    tb_rhi_buffer large = {0};
    tb_rhi_buffer upload = {0};
    tb_rhi_buffer middle = {0};
    tb_rhi_buffer readback = {0};
    uint32_t written[WORDS] = {0};
    uint32_t read[WORDS] = {0};
    open_vulkan(&opened);
    for (size_t i = 0; i < SMALL; i++)
    {
        TB_TEST_REQUIRE_UINT(
            tb_rhi_buffer_create(opened.device,
                                 &(tb_rhi_buffer_desc){.size = (uint64_t)(i + 1) * (3u << 20),
                                                       .usage = TB_RHI_BUFFER_VERTEX},
                                 &small[i], NULL),
            ==, TB_RHI_OK);
    }
    TB_TEST_REQUIRE_UINT(
        tb_rhi_buffer_create(
            opened.device,
            &(tb_rhi_buffer_desc){.size = 40u << 20, .usage = TB_RHI_BUFFER_SHADER_READ}, &large,
            NULL),
        ==, TB_RHI_OK);
    /* Every other one, then the rest: ranges merge with neighbours on each side. */
    for (size_t i = 0; i < SMALL; i += 2)
    {
        tb_rhi_buffer_destroy(opened.device, small[i]);
    }
    for (size_t i = 1; i < SMALL; i += 2)
    {
        tb_rhi_buffer_destroy(opened.device, small[i]);
    }
    tb_rhi_buffer_destroy(opened.device, large);
    for (uint32_t i = 0; i < WORDS; i++)
    {
        written[i] = i * 40503u + 7u;
    }
    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(opened.device,
                                              &(tb_rhi_buffer_desc){.size = sizeof(written),
                                                                    .memory = TB_RHI_MEMORY_UPLOAD},
                                              &upload, NULL),
                         ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(opened.device,
                                              &(tb_rhi_buffer_desc){.size = sizeof(written)},
                                              &middle, NULL),
                         ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_buffer_create(
            opened.device,
            &(tb_rhi_buffer_desc){.size = sizeof(written), .memory = TB_RHI_MEMORY_READBACK},
            &readback, NULL),
        ==, TB_RHI_OK);
    tb_rhi_buffer_write(opened.device, upload, 0, written, sizeof(written));
    tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened.device);
    tb_rhi_cmd_copy_buffer(list, middle, 0, upload, 0, sizeof(written));
    tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.buffer = middle,
                                               .before = TB_RHI_STATE_COPY_DEST,
                                               .after = TB_RHI_STATE_COPY_SOURCE});
    tb_rhi_cmd_copy_buffer(list, readback, 0, middle, 0, sizeof(written));
    submit_and_wait(opened.device, list);
    tb_rhi_buffer_read(opened.device, readback, 0, read, sizeof(read));
    TB_TEST_EXPECT(memcmp(read, written, sizeof(read)) == 0);
    tb_rhi_buffer_destroy(opened.device, upload);
    tb_rhi_buffer_destroy(opened.device, middle);
    tb_rhi_buffer_destroy(opened.device, readback);
    close_vulkan(&opened);
}

/* Textures of every shape the renderer makes are made: cubes, arrays of
 * storage levels, sRGB written through linear views, depth with stencil
 * drawn to, and samplers that filter across and compare. */
TB_TEST(rhi_vulkan, textures_of_every_shape_are_made)
{
    static const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    const tb_rhi_texture_desc descs[] = {
        {.kind = TB_RHI_TEXTURE_CUBE,
         .format = TB_RHI_FORMAT_R8G8B8A8_UNORM,
         .width = 8,
         .height = 8,
         .mips = 4,
         .usage = TB_RHI_TEXTURE_SAMPLED},
        {.format = TB_RHI_FORMAT_R8G8B8A8_UNORM,
         .width = 8,
         .height = 8,
         .layers = 3,
         .mips = 4,
         .usage = TB_RHI_TEXTURE_SAMPLED | TB_RHI_TEXTURE_STORAGE},
        {.format = TB_RHI_FORMAT_R8G8B8A8_SRGB,
         .width = 16,
         .height = 4,
         .mips = 5,
         .usage = TB_RHI_TEXTURE_SAMPLED | TB_RHI_TEXTURE_STORAGE},
        {.format = TB_RHI_FORMAT_R16G16_FLOAT,
         .width = 4,
         .height = 4,
         .usage = TB_RHI_TEXTURE_SAMPLED | TB_RHI_TEXTURE_RENDER_TARGET}};
    gpu opened = {0};
    tb_rhi_texture depth = {0};
    tb_rhi_sampler samplers[2] = {0};
    open_vulkan(&opened);
    for (size_t i = 0; i < sizeof(descs) / sizeof(descs[0]); i++)
    {
        tb_rhi_texture texture = {0};
        tb_rhi_error error = TB_RHI_ERROR_INIT;
        const tb_rhi_result made =
            tb_rhi_texture_create(opened.device, &descs[i], &texture, &error);
        TB_TEST_CONTEXT("texture %zu: %s", i, error.message);
        TB_TEST_EXPECT_UINT(made, ==, TB_RHI_OK);
        if (made == TB_RHI_OK)
        {
            tb_rhi_texture_destroy(opened.device, texture);
        }
    }
    TB_TEST_REQUIRE_UINT(
        tb_rhi_sampler_create(opened.device,
                              &(tb_rhi_sampler_desc){.anisotropy = 8,
                                                     .address_u = TB_RHI_ADDRESS_MIRROR,
                                                     .address_w = TB_RHI_ADDRESS_BORDER},
                              &samplers[0], NULL),
        ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_sampler_create(
            opened.device,
            &(tb_rhi_sampler_desc){.compare = true, .compare_op = TB_RHI_COMPARE_GREATER_EQUAL},
            &samplers[1], NULL),
        ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_texture_create(
            opened.device,
            &(tb_rhi_texture_desc){.format = TB_RHI_FORMAT_D24_UNORM_S8_UINT,
                                   .width = 8,
                                   .height = 8,
                                   .usage = TB_RHI_TEXTURE_DEPTH | TB_RHI_TEXTURE_SAMPLED},
            &depth, NULL),
        ==, TB_RHI_OK);
    const target drawn = make_target(opened.device, 8, 8);
    tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened.device);
    tb_rhi_pass pass = {.color_count = 1};
    pass.colors[0] = (tb_rhi_color_target){.texture = drawn.texture, .load = TB_RHI_LOAD_ANY};
    memcpy(pass.colors[0].clear, black, sizeof(black));
    pass.depth = (tb_rhi_depth_target){
        .texture = depth, .load = TB_RHI_LOAD_CLEAR, .clear = 0.5f, .stencil_clear = 3};
    tb_rhi_cmd_begin_pass(list, &pass);
    tb_rhi_cmd_end_pass(list);
    submit_and_wait(opened.device, list);
    TB_TEST_REQUIRE_UINT(tb_rhi_device_recreate(opened.device, NULL), ==, TB_RHI_OK);
    pass.colors[0].load = TB_RHI_LOAD_KEEP;
    pass.depth.load = TB_RHI_LOAD_KEEP;
    pass.depth.read_only = true;
    tb_rhi_command_list *const loaded = tb_rhi_command_list_begin(opened.device);
    tb_rhi_cmd_begin_pass(loaded, &pass);
    tb_rhi_cmd_end_pass(loaded);
    submit_and_wait(opened.device, loaded);
    free_target(opened.device, &drawn);
    tb_rhi_texture_destroy(opened.device, depth);
    tb_rhi_sampler_destroy(opened.device, samplers[0]);
    tb_rhi_sampler_destroy(opened.device, samplers[1]);
    close_vulkan(&opened);
}

/* The engine's mip generation writes the next level of an sRGB texture
 * through the levels' storage views: a black and a white texel of each row
 * average, in linear light, to the sRGB of a half. */
TB_TEST(rhi_vulkan, mips_generate_through_storage_views)
{
    static const uint32_t texels[4] = {0xFF000000u, 0xFFFFFFFFu, 0xFF000000u, 0xFFFFFFFFu};
    const tb_shader_manifest_entry entry = {.path = "/Engine/Private/GenerateMips.hlsl",
                                            .stage = TB_SHADER_STAGE_COMPUTE,
                                            .entry_point = "MainCS"};
    gpu opened = {0};
    tb_rhi_texture texture = {0};
    tb_rhi_buffer staging = {0};
    tb_rhi_buffer readback = {0};
    tb_rhi_pipeline pipeline = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    open_vulkan(&opened);
    tb_arena *const arena = tb_arena_create(0);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_texture_create(
            opened.device,
            &(tb_rhi_texture_desc){.format = TB_RHI_FORMAT_R8G8B8A8_SRGB,
                                   .width = 2,
                                   .height = 2,
                                   .mips = 2,
                                   .usage = TB_RHI_TEXTURE_SAMPLED | TB_RHI_TEXTURE_STORAGE},
            &texture, NULL),
        ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(opened.device,
                                              &(tb_rhi_buffer_desc){.size = PITCH * 2,
                                                                    .memory = TB_RHI_MEMORY_UPLOAD},
                                              &staging, NULL),
                         ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_buffer_create(opened.device,
                             &(tb_rhi_buffer_desc){.size = PITCH, .memory = TB_RHI_MEMORY_READBACK},
                             &readback, NULL),
        ==, TB_RHI_OK);
    tb_rhi_buffer_write(opened.device, staging, 0, &texels[0], 8);
    tb_rhi_buffer_write(opened.device, staging, PITCH, &texels[2], 8);
    const tb_rhi_compute_pipeline_desc desc = {.compute = engine_shader(&opened, &entry, arena),
                                               .name = "mips"};
    const tb_rhi_result made =
        tb_rhi_compute_pipeline_create(opened.device, &desc, &pipeline, &error);
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_REQUIRE_UINT(made, ==, TB_RHI_OK);
    const uint32_t constants[8] = {tb_rhi_texture_storage_mip_index(opened.device, texture, 0),
                                   tb_rhi_texture_storage_mip_index(opened.device, texture, 1),
                                   1,
                                   1,
                                   2,
                                   2,
                                   0,
                                   0};
    tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened.device);
    tb_rhi_cmd_copy_buffer_to_texture(
        list, &(tb_rhi_texture_copy){.buffer = staging, .row_pitch = PITCH, .texture = texture});
    tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.texture = texture,
                                               .before = TB_RHI_STATE_COPY_DEST,
                                               .after = TB_RHI_STATE_STORAGE});
    tb_rhi_cmd_pipeline(list, pipeline);
    tb_rhi_cmd_push_constants(list, constants, sizeof(constants));
    tb_rhi_cmd_dispatch(list, 1, 1, 1);
    tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.texture = texture,
                                               .before = TB_RHI_STATE_STORAGE,
                                               .after = TB_RHI_STATE_COPY_SOURCE});
    tb_rhi_cmd_copy_texture_to_buffer(
        list, &(tb_rhi_texture_copy){
                  .buffer = readback, .row_pitch = PITCH, .texture = texture, .mip = 1});
    submit_and_wait(opened.device, list);
    uint8_t bytes[4] = {0};
    tb_rhi_buffer_read(opened.device, readback, 0, bytes, sizeof(bytes));
    /* The sRGB of a half in linear light is 0.7354, 188 of 255. */
    TB_TEST_EXPECT_UINT(bytes[0], >=, 187);
    TB_TEST_EXPECT_UINT(bytes[0], <=, 189);
    TB_TEST_EXPECT_UINT(bytes[3], ==, 255);
    tb_rhi_pipeline_destroy(opened.device, pipeline);
    tb_rhi_shader_destroy(opened.device, desc.compute);
    tb_rhi_texture_destroy(opened.device, texture);
    tb_rhi_buffer_destroy(opened.device, staging);
    tb_rhi_buffer_destroy(opened.device, readback);
    close_vulkan(&opened);
    tb_arena_destroy(arena);
}

/* Stages that do not link are refused, saying what is missing: a vertex
 * shader's input no attribute gives, and a pixel shader's input its vertex
 * shader does not give. */
TB_TEST(rhi_vulkan, pipelines_whose_stages_do_not_link_are_refused)
{
    gpu opened = {0};
    tb_rhi_pipeline pipeline = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    open_vulkan(&opened);
    tb_rhi_graphics_pipeline_desc desc = {0};
    desc.vertex = make_shader(&opened, "vertex_color.hlsl", "MainVS", TB_RHI_STAGE_VERTEX);
    desc.pixel = make_shader(&opened, "vertex_color.hlsl", "MainPS", TB_RHI_STAGE_PIXEL);
    desc.colors[0] = TB_RHI_FORMAT_R8G8B8A8_UNORM;
    desc.color_count = 1;
    TB_TEST_EXPECT_UINT(tb_rhi_graphics_pipeline_create(opened.device, &desc, &pipeline, &error),
                        ==, TB_RHI_UNAVAILABLE);
    TB_TEST_EXPECT(tb_str_find(error.message, 0, tb_str_length(error.message), "POSITION") !=
                   TB_STR_NOT_FOUND);
    tb_rhi_shader_destroy(opened.device, desc.vertex);
    tb_rhi_shader_destroy(opened.device, desc.pixel);
    desc.vertex = make_shader(&opened, "triangle.hlsl", "MainVS", TB_RHI_STAGE_VERTEX);
    desc.pixel = make_shader(&opened, "textured.hlsl", "MainPS", TB_RHI_STAGE_PIXEL);
    error = (tb_rhi_error)TB_RHI_ERROR_INIT;
    TB_TEST_EXPECT_UINT(tb_rhi_graphics_pipeline_create(opened.device, &desc, &pipeline, &error),
                        ==, TB_RHI_UNAVAILABLE);
    TB_TEST_EXPECT(tb_str_find(error.message, 0, tb_str_length(error.message), "TEXCOORD0") !=
                   TB_STR_NOT_FOUND);
    tb_rhi_shader_destroy(opened.device, desc.vertex);
    tb_rhi_shader_destroy(opened.device, desc.pixel);
    close_vulkan(&opened);
}

/* A list binds more constant buffers than one descriptor pool of its own
 * holds sets for; each dispatch reads the one bound for it. */
TB_TEST(rhi_vulkan, a_list_binds_many_constant_buffers)
{
    enum
    {
        DISPATCHES = 300
    };
    gpu opened = {0};
    tb_rhi_buffer output = {0};
    tb_rhi_buffer constants = {0};
    tb_rhi_buffer readback = {0};
    tb_rhi_pipeline pipeline = {0};
    open_vulkan(&opened);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_buffer_create(opened.device,
                             &(tb_rhi_buffer_desc){.size = 256, .usage = TB_RHI_BUFFER_STORAGE},
                             &output, NULL),
        ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(opened.device,
                                              &(tb_rhi_buffer_desc){.size = 256u * DISPATCHES,
                                                                    .usage = TB_RHI_BUFFER_CONSTANT,
                                                                    .memory = TB_RHI_MEMORY_UPLOAD},
                                              &constants, NULL),
                         ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_buffer_create(opened.device,
                             &(tb_rhi_buffer_desc){.size = 256, .memory = TB_RHI_MEMORY_READBACK},
                             &readback, NULL),
        ==, TB_RHI_OK);
    for (uint32_t i = 0; i < DISPATCHES; i++)
    {
        const uint32_t scale = i + 1;
        tb_rhi_buffer_write(opened.device, constants, 256u * i, &scale, sizeof(scale));
    }
    const tb_rhi_compute_pipeline_desc desc = {
        .compute = make_shader(&opened, "fill.hlsl", "MainCS", TB_RHI_STAGE_COMPUTE)};
    TB_TEST_REQUIRE_UINT(tb_rhi_compute_pipeline_create(opened.device, &desc, &pipeline, NULL), ==,
                         TB_RHI_OK);
    const uint32_t dispatch[2] = {tb_rhi_buffer_storage_index(opened.device, output), 2};
    tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened.device);
    tb_rhi_cmd_pipeline(list, pipeline);
    tb_rhi_cmd_push_constants(list, dispatch, sizeof(dispatch));
    for (uint32_t i = 0; i < DISPATCHES; i++)
    {
        tb_rhi_cmd_constant_buffer(list, 0, constants, 256u * i);
        tb_rhi_cmd_dispatch(list, 1, 1, 1);
        tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.buffer = output,
                                                   .before = TB_RHI_STATE_STORAGE,
                                                   .after = TB_RHI_STATE_STORAGE});
    }
    tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.buffer = output,
                                               .before = TB_RHI_STATE_STORAGE,
                                               .after = TB_RHI_STATE_COPY_SOURCE});
    tb_rhi_cmd_copy_buffer(list, readback, 0, output, 0, 8);
    submit_and_wait(opened.device, list);
    uint32_t read[2] = {0};
    tb_rhi_buffer_read(opened.device, readback, 0, read, sizeof(read));
    TB_TEST_EXPECT_UINT(read[1], ==, DISPATCHES);
    tb_rhi_pipeline_destroy(opened.device, pipeline);
    tb_rhi_shader_destroy(opened.device, desc.compute);
    tb_rhi_buffer_destroy(opened.device, output);
    tb_rhi_buffer_destroy(opened.device, constants);
    tb_rhi_buffer_destroy(opened.device, readback);
    close_vulkan(&opened);
}

/* A buffer passes through every state a barrier names, and a triangle
 * drawn by 32-bit indices under a scissor that starts off the target's edge
 * paints only what the scissor keeps. */
TB_TEST(rhi_vulkan, barriers_scissors_and_wide_indices)
{
    static const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    static const float green[4] = {0.0f, 1.0f, 0.0f, 1.0f};
    static const uint32_t indices[3] = {0, 1, 2};
    const tb_rhi_state states[] = {
        TB_RHI_STATE_COMMON,      TB_RHI_STATE_VERTEX_INDEX, TB_RHI_STATE_CONSTANT,
        TB_RHI_STATE_SHADER_READ, TB_RHI_STATE_STORAGE,      TB_RHI_STATE_RENDER_TARGET,
        TB_RHI_STATE_DEPTH_WRITE, TB_RHI_STATE_DEPTH_READ,   TB_RHI_STATE_COPY_SOURCE,
        TB_RHI_STATE_COPY_DEST,   TB_RHI_STATE_INDIRECT,     TB_RHI_STATE_PRESENT,
        TB_RHI_STATE_GEOMETRY,    TB_RHI_STATE_COMMON};
    gpu opened = {0};
    tb_rhi_buffer index_buffer = {0};
    tb_rhi_graphics_pipeline_desc desc = {0};
    tb_rhi_pipeline pipeline = {0};
    open_vulkan(&opened);
    const target drawn = make_target(opened.device, 16, 16);
    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(opened.device,
                                              &(tb_rhi_buffer_desc){.size = sizeof(indices),
                                                                    .usage = TB_RHI_BUFFER_INDEX |
                                                                             TB_RHI_BUFFER_INDIRECT,
                                                                    .memory = TB_RHI_MEMORY_UPLOAD},
                                              &index_buffer, NULL),
                         ==, TB_RHI_OK);
    tb_rhi_buffer_write(opened.device, index_buffer, 0, indices, sizeof(indices));
    desc.vertex = make_shader(&opened, "triangle.hlsl", "MainVS", TB_RHI_STAGE_VERTEX);
    desc.pixel = make_shader(&opened, "triangle.hlsl", "MainPS", TB_RHI_STAGE_PIXEL);
    desc.colors[0] = TB_RHI_FORMAT_R8G8B8A8_UNORM;
    desc.color_count = 1;
    desc.blend[0] = (tb_rhi_blend){.enabled = true,
                                   .color_source = TB_RHI_BLEND_ONE,
                                   .color_dest = TB_RHI_BLEND_ZERO,
                                   .alpha_source = TB_RHI_BLEND_ONE,
                                   .alpha_dest = TB_RHI_BLEND_ZERO};
    TB_TEST_REQUIRE_UINT(tb_rhi_graphics_pipeline_create(opened.device, &desc, &pipeline, NULL), ==,
                         TB_RHI_OK);
    tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened.device);
    for (size_t i = 0; i + 1 < sizeof(states) / sizeof(states[0]); i++)
    {
        tb_rhi_cmd_barrier(
            list,
            &(tb_rhi_barrier){.buffer = index_buffer, .before = states[i], .after = states[i + 1]});
    }
    tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.buffer = index_buffer,
                                               .before = TB_RHI_STATE_COMMON,
                                               .after = TB_RHI_STATE_VERTEX_INDEX});
    begin_target(list, &drawn, black);
    tb_rhi_cmd_scissor(list, (tb_rhi_rect){-4, -4, 12, 12});
    tb_rhi_cmd_pipeline(list, pipeline);
    tb_rhi_cmd_push_constants(list, green, sizeof(green));
    tb_rhi_cmd_index_buffer(list, index_buffer, 0, TB_RHI_FORMAT_R32_UINT);
    tb_rhi_cmd_draw_indexed(list, 3, 1, 0, 0, 0);
    tb_rhi_cmd_end_pass(list);
    copy_back(list, &drawn);
    submit_and_wait(opened.device, list);
    TB_TEST_EXPECT_HEX(pixel(opened.device, &drawn, 0, 0), ==, 0xFF00FF00u);
    TB_TEST_EXPECT_HEX(pixel(opened.device, &drawn, 7, 7), ==, 0xFF00FF00u);
    TB_TEST_EXPECT_HEX(pixel(opened.device, &drawn, 8, 8), ==, 0xFF000000u);
    TB_TEST_EXPECT_HEX(pixel(opened.device, &drawn, 15, 0), ==, 0xFF000000u);
    tb_rhi_pipeline_destroy(opened.device, pipeline);
    tb_rhi_shader_destroy(opened.device, desc.vertex);
    tb_rhi_shader_destroy(opened.device, desc.pixel);
    tb_rhi_buffer_destroy(opened.device, index_buffer);
    free_target(opened.device, &drawn);
    close_vulkan(&opened);
}

/* The shader of most of HLSL's intrinsics, operators and control flow makes
 * a graphics and a compute pipeline the driver takes. */
TB_TEST(rhi_vulkan, the_intrinsics_shader_makes_pipelines)
{
    const tb_rhi_vertex_attribute attributes[] = {
        {.semantic = "POSITION", .format = TB_RHI_FORMAT_R32G32B32_FLOAT},
        {.semantic = "TEXCOORD", .format = TB_RHI_FORMAT_R32G32_FLOAT, .offset = 12},
        {.semantic = "TEXCOORD",
         .semantic_index = 1,
         .format = TB_RHI_FORMAT_R32_UINT,
         .offset = 20}};
    gpu opened = {0};
    tb_rhi_pipeline pipeline = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    open_vulkan(&opened);
    tb_rhi_graphics_pipeline_desc desc = {0};
    desc.vertex = make_shader(&opened, "intrinsics.hlsl", "MainVS", TB_RHI_STAGE_VERTEX);
    desc.pixel = make_shader(&opened, "intrinsics.hlsl", "MainPS", TB_RHI_STAGE_PIXEL);
    desc.attributes = attributes;
    desc.attribute_count = sizeof(attributes) / sizeof(attributes[0]);
    desc.buffers[0] = (tb_rhi_vertex_buffer_layout){.stride = 24};
    desc.buffer_count = 1;
    desc.colors[0] = TB_RHI_FORMAT_R8G8B8A8_UNORM;
    desc.color_count = 1;
    desc.depth = TB_RHI_FORMAT_D32_FLOAT;
    desc.depth_test = true;
    desc.depth_write = true;
    desc.depth_compare = TB_RHI_COMPARE_GREATER;
    tb_rhi_result made = tb_rhi_graphics_pipeline_create(opened.device, &desc, &pipeline, &error);
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_EXPECT_UINT(made, ==, TB_RHI_OK);
    if (made == TB_RHI_OK)
    {
        tb_rhi_pipeline_destroy(opened.device, pipeline);
    }
    tb_rhi_shader_destroy(opened.device, desc.vertex);
    tb_rhi_shader_destroy(opened.device, desc.pixel);
    const tb_rhi_compute_pipeline_desc compute = {
        .compute = make_shader(&opened, "intrinsics.hlsl", "MainCS", TB_RHI_STAGE_COMPUTE)};
    made = tb_rhi_compute_pipeline_create(opened.device, &compute, &pipeline, &error);
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_EXPECT_UINT(made, ==, TB_RHI_OK);
    if (made == TB_RHI_OK)
    {
        tb_rhi_pipeline_destroy(opened.device, pipeline);
    }
    tb_rhi_shader_destroy(opened.device, compute.compute);
    close_vulkan(&opened);
}

/* Clear and present a chain's images, through changes of its vsync, its size, the
 * window's size and the device. */
static void present_rounds(tb_window_system *system, tb_window *window, tb_rhi_device *device,
                           tb_rhi_swap_chain *chain)
{
    static const float colors[3][4] = {{1, 0, 0, 1}, {0, 1, 0, 1}, {0, 0, 1, 1}};
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    for (uint32_t round = 0; round < 4; round++)
    {
        for (uint32_t frame = 0; frame < 3; frame++)
        {
            tb_window_event event = {0};
            while (tb_window_system_poll(system, &event))
            {
            }
            const tb_rhi_texture image = tb_rhi_swap_chain_current(chain);
            if (frame == 1 && (round == 0 || round == 2))
            {
                const tb_rhi_result recreated = tb_rhi_device_recreate(device, &error);
                TB_TEST_CONTEXT("%s", error.message);
                TB_TEST_REQUIRE_UINT(recreated, ==, TB_RHI_OK);
                const tb_rhi_texture current = tb_rhi_swap_chain_current(chain);
                TB_TEST_EXPECT_UINT(current.index, ==, image.index);
                TB_TEST_EXPECT_UINT(current.generation, ==, image.generation);
            }
            tb_rhi_command_list *const list = tb_rhi_command_list_begin(device);
            tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.texture = image,
                                                       .before = TB_RHI_STATE_PRESENT,
                                                       .after = TB_RHI_STATE_RENDER_TARGET});
            tb_rhi_pass pass = {.color_count = 1};
            pass.colors[0] = (tb_rhi_color_target){.texture = image, .load = TB_RHI_LOAD_CLEAR};
            memcpy(pass.colors[0].clear, colors[frame], sizeof(colors[frame]));
            tb_rhi_cmd_begin_pass(list, &pass);
            tb_rhi_cmd_end_pass(list);
            tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.texture = image,
                                                       .before = TB_RHI_STATE_RENDER_TARGET,
                                                       .after = TB_RHI_STATE_PRESENT});
            TB_TEST_EXPECT_UINT(tb_rhi_submit(device, &list, 1, &(uint64_t){0}), ==, TB_RHI_OK);
            TB_TEST_EXPECT_UINT(tb_rhi_swap_chain_present(chain), ==, TB_RHI_OK);
        }
        /* Without vsync; at a size of its own; then the window's again. */
        const uint32_t width = round == 1 ? 200u : 0u;
        const uint32_t height = round == 1 ? 120u : 0u;
        TB_TEST_EXPECT_UINT(tb_rhi_swap_chain_resize(chain, width, height, round % 2 == 0, &error),
                            ==, TB_RHI_OK);
        if (round == 2)
        {
            (void)tb_window_configure(
                window, &(tb_window_options){.title = "vulkan", .width = 400, .height = 240}, NULL);
        }
    }
    TB_TEST_EXPECT_UINT(tb_rhi_wait_idle(device), ==, TB_RHI_OK);
}

/* What is told of the display holds: where it is in an HDR mode, frames are presented
 * in HDR10; and where they cannot be, a chain is refused with a reason. True where
 * they were. */
static bool present_hdr10(tb_window_system *system, tb_window *window, tb_rhi_device *device)
{
    tb_rhi_display display = {0};
    tb_rhi_swap_chain *chain = NULL;
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    TB_TEST_REQUIRE(tb_rhi_display_of(device, window, &display));
    TB_TEST_EXPECT(display.hdr || (display.peak == 0.0f && display.sdr_white == 0.0f));
    const tb_rhi_result made = tb_rhi_swap_chain_create(
        device, window,
        &(tb_rhi_swap_chain_desc){.vsync = true, .color_space = TB_RHI_COLOR_SPACE_HDR10}, &chain,
        &error);
    TB_TEST_CONTEXT("%s", error.message);
    if (made != TB_RHI_OK)
    {
        TB_TEST_EXPECT(!display.hdr);
        TB_TEST_EXPECT_UINT(made, ==, TB_RHI_UNAVAILABLE);
        TB_TEST_EXPECT(error.message[0] != '\0');
        return false;
    }
    present_rounds(system, window, device, chain);
    /* The same is told while a chain has the window. */
    tb_rhi_display again = {0};
    TB_TEST_EXPECT(tb_rhi_display_of(device, window, &again));
    TB_TEST_EXPECT(again.hdr == display.hdr);
    tb_rhi_swap_chain_destroy(chain);
    return true;
}

/* Present on one window system's window; false where Vulkan cannot. */
static bool present_on(tb_window_system *system)
{
    tb_window *window = NULL;
    tb_rhi_device *device = NULL;
    tb_rhi_swap_chain *chain = NULL;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    TB_TEST_REQUIRE_UINT(
        tb_window_create(system,
                         &(tb_window_options){.title = "vulkan", .width = 320, .height = 180},
                         &window, NULL),
        ==, TB_WINDOW_OK);
    tb_log *const log = tb_log_get("test.vulkan");
    const tb_rhi_device_options options = {
        .backend = TB_RHI_BACKEND_VULKAN, .validation = true, .log = log};
    if (tb_rhi_device_create_for_window(window, &options, &device, &error) != TB_RHI_OK)
    {
        (void)tb_log_shutdown();
        tb_window_destroy(window);
        return false;
    }
    const tb_rhi_result made = tb_rhi_swap_chain_create(
        device, window, &(tb_rhi_swap_chain_desc){.vsync = true}, &chain, &error);
    if (made == TB_RHI_UNAVAILABLE)
    {
        tb_rhi_device_destroy(device);
        (void)tb_log_shutdown();
        tb_window_destroy(window);
        return false;
    }
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_REQUIRE_UINT(made, ==, TB_RHI_OK);
    present_rounds(system, window, device, chain);
    tb_rhi_swap_chain_destroy(chain);
    chain = NULL;
    TB_TEST_REQUIRE_UINT(tb_rhi_swap_chain_create(device, window,
                                                  &(tb_rhi_swap_chain_desc){.images = 2}, &chain,
                                                  &error),
                         ==, TB_RHI_OK);
    tb_rhi_swap_chain_destroy(chain);
    (void)tb_fmt_print("HDR10 presented: %s\n",
                       present_hdr10(system, window, device) ? "yes" : "no");
    tb_rhi_device_destroy(device);
    (void)tb_log_shutdown();
    tb_window_destroy(window);
    return true;
}

/* A device made for a window presents to it, on each window system that
 * opens here: a swap chain clears and presents its images, which it turns
 * through, with and without vsync, resizes to the window and to a size of
 * its own, and is made again; and in HDR10 too, where the display shows it. */
TB_TEST(rhi_vulkan, a_swap_chain_presents)
{
    const tb_window_backend backends[] = {TB_WINDOW_BACKEND_WIN32, TB_WINDOW_BACKEND_WAYLAND,
                                          TB_WINDOW_BACKEND_X11};
    size_t presented = 0;
    for (size_t i = 0; i < sizeof(backends) / sizeof(backends[0]); i++)
    {
        tb_window_system *system = NULL;
        const tb_window_system_options options = {.backend = backends[i]};
        if (tb_window_system_open(&options, &system, NULL) != TB_WINDOW_OK)
        {
            continue;
        }
        TB_TEST_CONTEXT("%s", tb_window_backend_name(backends[i]));
        presented += present_on(system) ? 1u : 0u;
        tb_window_system_close(system);
    }
    if (presented == 0)
    {
        TB_TEST_SKIP("no window system here that Vulkan presents to");
    }
}
