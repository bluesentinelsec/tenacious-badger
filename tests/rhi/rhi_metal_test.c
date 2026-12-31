#include "badger/arena.h"
#include "badger/language.h"
#include "badger/platform.h"
#include "badger/rhi_native.h"
#include "badger/shader.h"
#include "badger/str.h"
#include "badger/test.h"
#include "badger/window.h"
#include "rhi/metal/metal_internal.h"
#include "rhi/rhi_internal.h"
#include "test_data.h"

extern const tb_test_file tb_rhi_hlsl_files[];
extern const size_t tb_rhi_hlsl_files_count;

TB_TEST(rhi_metal, fixed_bindings_are_read_within_the_shader_payload)
{
    const char valid[] = "// tb_bind 1 0 4 2\n// tb_bind 6 2 64 1";
    tb_metal_bindings bindings = {0};
    tb_rhi_shader_desc shader = {.code = valid, .size = sizeof(valid) - 1};
    TB_TEST_REQUIRE(tb_metal_read_bindings(&shader, &bindings));
    TB_TEST_REQUIRE_UINT(bindings.count, ==, 2);
    TB_TEST_EXPECT_UINT(bindings.slots[0].heap, ==, TB_MSL_TEXTURES);
    TB_TEST_EXPECT_UINT(bindings.slots[0].slot, ==, 2);
    TB_TEST_EXPECT_UINT(bindings.slots[1].buffer, ==, 2);
    TB_TEST_EXPECT_UINT(bindings.slots[1].offset, ==, 64);
    const char *const invalid[] = {
        "// tb_bind 1 0 4",    "// tb_bind 1 -1 4 0", "// tb_bind 1 0 4294967296 0",
        "// tb_bind 0 0 0 16", "// tb_bind 6 0 0 16", "// tb_bind 7 0 0 1",
        "// tb_bind 1 3 0 1"};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++)
    {
        bindings = TB_LITERAL(tb_metal_bindings){0};
        shader.code = invalid[i];
        shader.size = tb_str_length(invalid[i]);
        TB_TEST_EXPECT(!tb_metal_read_bindings(&shader, &bindings));
    }
}

TB_TEST(rhi_metal, unsupported_device_requests_report_the_missing_capability)
{
    tb_rhi_device *device = NULL;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_device_options options = {.backend = TB_RHI_BACKEND_METAL,
                                     .adapter = TB_RHI_ADAPTER_SOFTWARE};
    TB_TEST_EXPECT_UINT(tb_rhi_device_create(&options, &device, &error), ==, TB_RHI_UNAVAILABLE);
    TB_TEST_EXPECT_POINTER(device, ==, NULL);
    TB_TEST_EXPECT_STRING(error.message, ==, "Metal requires a hardware GPU");
    options.adapter = TB_RHI_ADAPTER_HIGH_PERFORMANCE;
    const tb_rhi_result opened = tb_rhi_device_create(&options, &device, &error);
    if (opened == TB_RHI_UNAVAILABLE)
    {
        TB_TEST_SKIP("%s", error.message);
    }
    TB_TEST_REQUIRE_UINT(opened, ==, TB_RHI_OK);
    tb_rhi_device_destroy(device);
    options.bindless_resources = TB_MSL_RESOURCE_COUNT + 1;
    TB_TEST_EXPECT_UINT(tb_rhi_device_create(&options, &device, &error), ==, TB_RHI_UNAVAILABLE);
    TB_TEST_EXPECT_POINTER(device, ==, NULL);
    TB_TEST_EXPECT(tb_str_starts_with(error.message, "Metal argument-buffer capacities"));
}

static tb_rhi_shader compile(tb_rhi_device *device, const tb_shader_file *source, bool vertex)
{
    const tb_shader_compile_request request = {
        .source = {.path = source->path, .files = source, .file_count = 1},
        .entry_point = vertex ? "MainVS" : "MainPS",
        .stage = vertex ? TB_SHADER_STAGE_VERTEX : TB_SHADER_STAGE_PIXEL,
        .target = TB_SHADER_TARGET_MSL};
    tb_arena *const arena = tb_arena_create(0);
    tb_shader_compiled compiled = TB_ZERO;
    const tb_shader_result made = tb_shader_compile(&request, arena, &compiled);
    TB_TEST_CONTEXT("%s", compiled.diagnostic_count > 0 ? compiled.diagnostics[0].message : "");
    TB_TEST_REQUIRE_UINT(made, ==, TB_SHADER_OK);
    tb_rhi_shader shader = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    const tb_rhi_result result = tb_rhi_shader_create(
        device,
        TB_TEMPORARY(tb_rhi_shader_desc, .stage = vertex ? TB_RHI_STAGE_VERTEX : TB_RHI_STAGE_PIXEL,
                     .code = compiled.code, .size = compiled.code_size),
        &shader, &error);
    tb_arena_destroy(arena);
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_REQUIRE_UINT(result, ==, TB_RHI_OK);
    return shader;
}

static tb_rhi_shader triangle(tb_rhi_device *device, bool vertex)
{
    tb_shader_file source = {.path = "/Engine/Private/triangle.hlsl"};
    for (size_t i = 0; i < tb_rhi_hlsl_files_count; i++)
    {
        if (tb_str_equal("triangle.hlsl", tb_rhi_hlsl_files[i].name))
        {
            source.text = (const char *)tb_rhi_hlsl_files[i].bytes;
            source.length = tb_rhi_hlsl_files[i].length;
        }
    }
    TB_TEST_REQUIRE_POINTER(source.text, !=, NULL);
    return compile(device, &source, vertex);
}

TB_TEST(rhi_metal, raster_triangle_reads_each_draws_constants)
{
    tb_rhi_device *device = NULL;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    const tb_rhi_result result = tb_rhi_device_create_on(
        &tb_rhi_metal_backend, NULL, TB_TEMPORARY_ZERO(tb_rhi_device_options), &device, &error);
    if (result == TB_RHI_UNAVAILABLE)
    {
        TB_TEST_SKIP("%s", error.message);
    }
    TB_TEST_REQUIRE_UINT(result, ==, TB_RHI_OK);
    tb_rhi_texture target = {0};
    tb_rhi_buffer readback = {0};
    const tb_rhi_format format = TB_RHI_FORMAT_R8G8B8A8_UNORM;
    TB_TEST_REQUIRE_UINT(
        tb_rhi_texture_create(device,
                              TB_TEMPORARY(tb_rhi_texture_desc, .format = format, .width = 16,
                                           .height = 16, .usage = TB_RHI_TEXTURE_RENDER_TARGET),
                              &target, &error),
        ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(device,
                                              TB_TEMPORARY(tb_rhi_buffer_desc, .size = 16 * 256,
                                                           .memory = TB_RHI_MEMORY_READBACK),
                                              &readback, &error),
                         ==, TB_RHI_OK);
    tb_rhi_graphics_pipeline_desc desc = {.colors = {format}, .color_count = 1};
    desc.vertex = triangle(device, true);
    desc.pixel = triangle(device, false);
    tb_rhi_pipeline pipeline = {0};
    const tb_rhi_result built = tb_rhi_graphics_pipeline_create(device, &desc, &pipeline, &error);
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_REQUIRE_UINT(built, ==, TB_RHI_OK);
    tb_rhi_shader_destroy(device, desc.vertex);
    tb_rhi_shader_destroy(device, desc.pixel);
    const float colors[][4] = {{1, 0, 0, 1}, {0, 1, 0, 1}};
    for (size_t frame = 0; frame < 2; frame++)
    {
        if (frame == 1)
        {
            uint32_t pixel = 0;
            TB_TEST_REQUIRE_UINT(tb_rhi_device_recreate(device, &error), ==, TB_RHI_OK);
            tb_rhi_buffer_read(device, readback, 0, &pixel, sizeof(pixel));
            TB_TEST_EXPECT_HEX(pixel, ==, 0xff0000ffu);
        }
        tb_rhi_command_list *const list = tb_rhi_command_list_begin(device);
        tb_rhi_cmd_barrier(list, TB_TEMPORARY(tb_rhi_barrier, .texture = target,
                                              .before = frame == 0 ? TB_RHI_STATE_COMMON
                                                                   : TB_RHI_STATE_COPY_SOURCE,
                                              .after = TB_RHI_STATE_RENDER_TARGET));
        tb_rhi_cmd_begin_pass(
            list,
            TB_TEMPORARY(tb_rhi_pass, .colors = {{.texture = target, .load = TB_RHI_LOAD_CLEAR}},
                         .color_count = 1));
        tb_rhi_cmd_viewport(list, 0, 0, 16, 16, 0, 1);
        tb_rhi_cmd_scissor(list, TB_LITERAL(tb_rhi_rect){.width = 16, .height = 16});
        tb_rhi_cmd_begin_marker(list, "triangle");
        tb_rhi_cmd_pipeline(list, pipeline);
        tb_rhi_cmd_push_constants(list, colors[frame], sizeof(colors[frame]));
        tb_rhi_cmd_draw(list, 3, 1, 0, 0);
        tb_rhi_cmd_end_marker(list);
        tb_rhi_cmd_end_pass(list);
        tb_rhi_cmd_barrier(list, TB_TEMPORARY(tb_rhi_barrier, .texture = target,
                                              .before = TB_RHI_STATE_RENDER_TARGET,
                                              .after = TB_RHI_STATE_COPY_SOURCE));
        tb_rhi_cmd_copy_texture_to_buffer(list,
                                          TB_TEMPORARY(tb_rhi_texture_copy, .buffer = readback,
                                                       .row_pitch = 256, .texture = target));
        uint64_t submission = 0;
        TB_TEST_REQUIRE_UINT(tb_rhi_submit(device, &list, 1, &submission), ==, TB_RHI_OK);
        TB_TEST_REQUIRE_UINT(tb_rhi_wait(device, submission), ==, TB_RHI_OK);
        for (size_t y = 0; y < 16; y++)
        {
            uint32_t row[16] = {0};
            tb_rhi_buffer_read(device, readback, y * 256, row, sizeof(row));
            for (size_t x = 0; x < 16; x++)
            {
                TB_TEST_EXPECT_HEX(row[x], ==, frame == 0 ? 0xff0000ffu : 0xff00ff00u);
            }
        }
    }
    tb_rhi_pipeline_destroy(device, pipeline);
    tb_rhi_texture_destroy(device, target);
    tb_rhi_buffer_destroy(device, readback);
    tb_rhi_device_destroy(device);
}

/* An encoder is told once of what shaders reach through the heaps, and not again
 * at each draw; so it must hear of what is made after its first. Each draw covers
 * the target with the color its own buffer holds, and the last is made last. */
TB_TEST(rhi_metal, a_buffer_made_during_a_pass_is_read_by_its_next_draw)
{
    static const char text[] =
        "struct Constants { uint Color; };\n"
        "ConstantBuffer<Constants> Draw : register(b0);\n"
        "struct Varyings { float4 Position : SV_Position; };\n"
        "Varyings MainVS(uint id : SV_VertexID)\n"
        "{ Varyings made;\n"
        "  made.Position = float4(id == 1 ? 3.0 : -1.0, id == 2 ? 3.0 : -1.0, 0.0, 1.0);\n"
        "  return made; }\n"
        "float4 MainPS(Varyings input) : SV_Target\n"
        "{ ByteAddressBuffer color = ResourceDescriptorHeap[Draw.Color];\n"
        "  return color.Load<float4>(0); }\n";
    const tb_shader_file source = {"/Engine/Private/Color.hlsl", text, sizeof(text) - 1};
    const float colors[][4] = {{1, 0, 0, 1}, {0, 1, 0, 1}, {0, 0, 1, 1}};
    const tb_rhi_format format = TB_RHI_FORMAT_R8G8B8A8_UNORM;
    tb_rhi_device *device = NULL;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_texture target = {0};
    tb_rhi_buffer readback = {0};
    tb_rhi_buffer buffers[TB_TEST_COUNT_OF(colors)] = TB_ZERO;
    tb_rhi_pipeline pipeline = {0};
    uint64_t submission = 0;
    uint32_t pixel = 0;
    const tb_rhi_result opened = tb_rhi_device_create_on(
        &tb_rhi_metal_backend, NULL, TB_TEMPORARY_ZERO(tb_rhi_device_options), &device, &error);
    if (opened == TB_RHI_UNAVAILABLE)
    {
        TB_TEST_SKIP("%s", error.message);
    }
    TB_TEST_REQUIRE_UINT(opened, ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_texture_create(device,
                              TB_TEMPORARY(tb_rhi_texture_desc, .format = format, .width = 4,
                                           .height = 4, .usage = TB_RHI_TEXTURE_RENDER_TARGET),
                              &target, &error),
        ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(device,
                                              TB_TEMPORARY(tb_rhi_buffer_desc, .size = 4 * 256,
                                                           .memory = TB_RHI_MEMORY_READBACK),
                                              &readback, &error),
                         ==, TB_RHI_OK);
    tb_rhi_graphics_pipeline_desc desc = {.colors = {format}, .color_count = 1};
    desc.vertex = compile(device, &source, true);
    desc.pixel = compile(device, &source, false);
    TB_TEST_REQUIRE_UINT(tb_rhi_graphics_pipeline_create(device, &desc, &pipeline, &error), ==,
                         TB_RHI_OK);
    tb_rhi_shader_destroy(device, desc.vertex);
    tb_rhi_shader_destroy(device, desc.pixel);

    tb_rhi_command_list *const list = tb_rhi_command_list_begin(device);
    tb_rhi_cmd_barrier(list, TB_TEMPORARY(tb_rhi_barrier, .texture = target,
                                          .before = TB_RHI_STATE_COMMON,
                                          .after = TB_RHI_STATE_RENDER_TARGET));
    tb_rhi_cmd_begin_pass(
        list, TB_TEMPORARY(tb_rhi_pass, .colors = {{.texture = target, .load = TB_RHI_LOAD_CLEAR}},
                           .color_count = 1));
    tb_rhi_cmd_viewport(list, 0, 0, 4, 4, 0, 1);
    tb_rhi_cmd_scissor(list, TB_LITERAL(tb_rhi_rect){.width = 4, .height = 4});
    tb_rhi_cmd_pipeline(list, pipeline);
    for (size_t i = 0; i < TB_TEST_COUNT_OF(colors); i++)
    {
        TB_TEST_REQUIRE_UINT(
            tb_rhi_buffer_create(device,
                                 TB_TEMPORARY(tb_rhi_buffer_desc, .size = sizeof(colors[i]),
                                              .usage = TB_RHI_BUFFER_SHADER_READ,
                                              .memory = TB_RHI_MEMORY_UPLOAD),
                                 &buffers[i], &error),
            ==, TB_RHI_OK);
        tb_rhi_buffer_write(device, buffers[i], 0, colors[i], sizeof(colors[i]));
        const uint32_t index = tb_rhi_buffer_index(device, buffers[i]);
        tb_rhi_cmd_push_constants(list, &index, sizeof(index));
        tb_rhi_cmd_draw(list, 3, 1, 0, 0);
    }
    tb_rhi_cmd_end_pass(list);
    tb_rhi_cmd_barrier(list, TB_TEMPORARY(tb_rhi_barrier, .texture = target,
                                          .before = TB_RHI_STATE_RENDER_TARGET,
                                          .after = TB_RHI_STATE_COPY_SOURCE));
    tb_rhi_cmd_copy_texture_to_buffer(list, TB_TEMPORARY(tb_rhi_texture_copy, .buffer = readback,
                                                         .row_pitch = 256, .texture = target));
    TB_TEST_REQUIRE_UINT(tb_rhi_submit(device, &list, 1, &submission), ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_wait(device, submission), ==, TB_RHI_OK);
    tb_rhi_buffer_read(device, readback, 0, &pixel, sizeof(pixel));
    TB_TEST_EXPECT_HEX(pixel, ==, 0xffff0000u);
    tb_rhi_device_destroy(device);
}

/* The CPU goes on while the GPU works. The first of three submissions waits for
 * the test's own event, so that how far the GPU is does not depend on its speed. */
TB_TEST(rhi_metal, a_submission_returns_before_the_gpu_is_done_with_it)
{
    void *state = NULL;
    tb_rhi_device_info info = TB_ZERO;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    const tb_rhi_result opened = tb_metal_device_create(
        NULL, TB_TEMPORARY_ZERO(tb_rhi_device_options), &state, &info, &error);
    if (opened == TB_RHI_UNAVAILABLE)
    {
        TB_TEST_SKIP("%s", error.message);
    }
    TB_TEST_REQUIRE_UINT(opened, ==, TB_RHI_OK);
    tb_metal_device *const d = (tb_metal_device *)state;
    void *const pool = d->pool_push();
    void *const event = tb_metal_get(d, d->gpu, "newSharedEvent");
    TB_TEST_REQUIRE_POINTER(event, !=, NULL);
    void *const held = tb_metal_get(d, d->queue, "commandBuffer");
    TB_METAL_METHOD(d, void, void *, uint64_t)(held, d->selector("encodeWaitForEvent:value:"),
                                               event, (uint64_t)1);
    tb_metal_queue_commit(d, held, NULL, 1);
    void *const list = tb_metal_list_begin(d);
    TB_TEST_EXPECT_UINT(tb_metal_submit(d, &list, 1, 2), ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(tb_metal_submit(d, NULL, 0, 3), ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(tb_metal_completed(d), ==, 0);

    TB_METAL_METHOD(d, void, uint64_t)(event, d->selector("setSignaledValue:"), (uint64_t)1);
    TB_TEST_EXPECT_UINT(tb_metal_wait(d, 2), ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(tb_metal_completed(d), ==, 3);
    TB_TEST_EXPECT_UINT(tb_metal_wait(d, 3), ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(tb_array_length(d->running), ==, 0);
    tb_metal_release(d, event);
    d->pool_pop(pool);
    tb_metal_device_destroy(d);
}

/* The size of what the timing cases clear: enough for the GPU to take time. */
#define TIMED_SIZE 2048u
#define TIMED_STAMPS ((size_t)5)

typedef struct timed_gpu
{
    tb_rhi_device *device;
    tb_rhi_device_info info;
    tb_rhi_texture target;
    tb_rhi_buffer copied; /* the target's pixels */
    tb_rhi_buffer stamps;
} timed_gpu;

static void open_timed(timed_gpu *gpu)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    const tb_rhi_result opened =
        tb_rhi_device_create_on(&tb_rhi_metal_backend, NULL,
                                TB_TEMPORARY_ZERO(tb_rhi_device_options), &gpu->device, &error);
    if (opened == TB_RHI_UNAVAILABLE)
    {
        TB_TEST_SKIP("%s", error.message);
    }
    TB_TEST_REQUIRE_UINT(opened, ==, TB_RHI_OK);
    tb_rhi_device_info_of(gpu->device, &gpu->info);
    if ((gpu->info.features & TB_RHI_FEATURE_TIMESTAMPS) == 0)
    {
        tb_rhi_device_destroy(gpu->device);
        TB_TEST_SKIP("this Metal device has no timestamps");
    }
    TB_TEST_REQUIRE_UINT(gpu->info.timestamp_frequency, >, 0);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_texture_create(gpu->device,
                              TB_TEMPORARY(tb_rhi_texture_desc,
                                           .format = TB_RHI_FORMAT_R8G8B8A8_UNORM,
                                           .width = TIMED_SIZE, .height = TIMED_SIZE,
                                           .usage = TB_RHI_TEXTURE_RENDER_TARGET),
                              &gpu->target, &error),
        ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_buffer_create(gpu->device,
                             TB_TEMPORARY(tb_rhi_buffer_desc,
                                          .size = (uint64_t)TIMED_SIZE * TIMED_SIZE * 4u,
                                          .memory = TB_RHI_MEMORY_READBACK),
                             &gpu->copied, &error),
        ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(gpu->device,
                                              TB_TEMPORARY(tb_rhi_buffer_desc,
                                                           .size = TIMED_STAMPS * sizeof(uint64_t),
                                                           .memory = TB_RHI_MEMORY_READBACK),
                                              &gpu->stamps, &error),
                         ==, TB_RHI_OK);
}

static void clear_timed(tb_rhi_command_list *list, const timed_gpu *gpu)
{
    const tb_rhi_pass pass = {.colors = {{.texture = gpu->target, .load = TB_RHI_LOAD_CLEAR}},
                              .color_count = 1};
    tb_rhi_cmd_begin_pass(list, &pass);
}

/* Each timestamp is when the GPU has finished what comes before it, whatever
 * kind of work that is, so they never go back; and by the device's frequency
 * they are no longer than the wait for them. */
TB_TEST(rhi_metal, timestamps_are_written_in_order_and_in_the_devices_ticks)
{
    timed_gpu gpu = {0};
    open_timed(&gpu);
    for (int round = 0; round < 3; round++)
    {
        uint64_t ticks[TIMED_STAMPS] = {0};
        uint64_t submission = 0;
        tb_rhi_command_list *const list = tb_rhi_command_list_begin(gpu.device);
        tb_rhi_cmd_timestamp(list, gpu.stamps, 0);
        clear_timed(list, &gpu);
        tb_rhi_cmd_timestamp(list, gpu.stamps, 8);
        tb_rhi_cmd_end_pass(list);
        tb_rhi_cmd_timestamp(list, gpu.stamps, 16);
        tb_rhi_cmd_copy_texture_to_buffer(
            list, TB_TEMPORARY(tb_rhi_texture_copy, .buffer = gpu.copied,
                               .row_pitch = TIMED_SIZE * 4u, .texture = gpu.target));
        tb_rhi_cmd_timestamp(list, gpu.stamps, 32);
        const uint64_t begun = tb_platform_clock_nanoseconds();
        TB_TEST_REQUIRE_UINT(tb_rhi_submit(gpu.device, &list, 1, &submission), ==, TB_RHI_OK);
        TB_TEST_REQUIRE_UINT(tb_rhi_wait(gpu.device, submission), ==, TB_RHI_OK);
        const double waited = (double)(tb_platform_clock_nanoseconds() - begun) / 1e9;
        tb_rhi_buffer_read(gpu.device, gpu.stamps, 0, ticks, sizeof(ticks));
        const double spent = (double)(ticks[4] - ticks[0]) / (double)gpu.info.timestamp_frequency;
        TB_TEST_CONTEXT("round %d: %.6f s of %.6f", round, spent, waited);
        TB_TEST_EXPECT_UINT(ticks[0], >, 0);
        TB_TEST_EXPECT_UINT(ticks[1], >, ticks[0]);
        TB_TEST_EXPECT_UINT(ticks[2], ==, ticks[1]);
        TB_TEST_EXPECT_UINT(ticks[3], ==, 0);
        TB_TEST_EXPECT_UINT(ticks[4], >, ticks[2]);
        TB_TEST_EXPECT(spent <= waited);
        TB_TEST_EXPECT(spent > 1e-6);
    }
    tb_rhi_device_destroy(gpu.device);
}

#define TIMED_LISTS ((size_t)150)

/* More lists at once than the device's sample buffers hold are still timed as
 * far as there is room, and none of their time goes back; once they are done,
 * as many again are. */
TB_TEST(rhi_metal, more_lists_than_can_be_sampled_still_run_and_never_go_back)
{
    timed_gpu gpu = {0};
    tb_rhi_buffer stamps = {0};
    open_timed(&gpu);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_buffer_create(gpu.device,
                             TB_TEMPORARY(tb_rhi_buffer_desc,
                                          .size = TIMED_LISTS * 2u * sizeof(uint64_t),
                                          .memory = TB_RHI_MEMORY_READBACK),
                             &stamps, NULL),
        ==, TB_RHI_OK);
    uint64_t before = 0;
    for (int round = 0; round < 3; round++)
    {
        tb_rhi_command_list *lists[TIMED_LISTS] = {0};
        uint64_t ticks[TIMED_LISTS * 2u] = {0};
        uint64_t submission = 0;
        for (size_t index = 0; index < TIMED_LISTS; index++)
        {
            lists[index] = tb_rhi_command_list_begin(gpu.device);
            tb_rhi_cmd_timestamp(lists[index], stamps, index * 16u);
            clear_timed(lists[index], &gpu);
            tb_rhi_cmd_end_pass(lists[index]);
            tb_rhi_cmd_timestamp(lists[index], stamps, index * 16u + 8u);
        }
        TB_TEST_REQUIRE_UINT(tb_rhi_submit(gpu.device, lists, TIMED_LISTS, &submission), ==,
                             TB_RHI_OK);
        TB_TEST_REQUIRE_UINT(tb_rhi_wait(gpu.device, submission), ==, TB_RHI_OK);
        tb_rhi_buffer_read(gpu.device, stamps, 0, ticks, sizeof(ticks));
        TB_TEST_CONTEXT("round %d", round);
        TB_TEST_EXPECT_UINT(ticks[1], >, ticks[0]);
        for (size_t index = 0; index < TIMED_LISTS * 2u; index++)
        {
            TB_TEST_REQUIRE_UINT(ticks[index], >=, before);
            before = ticks[index];
        }
    }
    tb_rhi_device_destroy(gpu.device);
}

/* Metal gives its own objects: a device, a queue, a texture, and a list's
 * command buffer between passes, after which the list records on. It has no
 * states, and nothing stands in front of its swap chains. */
TB_TEST(rhi_metal, its_own_objects_are_given)
{
    tb_rhi_device *device = NULL;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_native_device native = {0};
    tb_rhi_texture texture = {0};
    uint64_t submission = 0;
    const tb_rhi_result opened = tb_rhi_device_create_on(
        &tb_rhi_metal_backend, NULL, TB_TEMPORARY_ZERO(tb_rhi_device_options), &device, &error);
    if (opened == TB_RHI_UNAVAILABLE)
    {
        TB_TEST_SKIP("%s", error.message);
    }
    TB_TEST_REQUIRE_UINT(opened, ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_texture_create(device,
                              TB_TEMPORARY(tb_rhi_texture_desc,
                                           .format = TB_RHI_FORMAT_R8G8B8A8_UNORM, .width = 4,
                                           .height = 4, .usage = TB_RHI_TEXTURE_SAMPLED),
                              &texture, &error),
        ==, TB_RHI_OK);
    TB_TEST_REQUIRE(tb_rhi_native_device_of(device, &native));
    TB_TEST_EXPECT(native.device != NULL);
    TB_TEST_EXPECT(native.queue != NULL);
    TB_TEST_EXPECT(tb_rhi_native_texture(device, texture) != NULL);
    TB_TEST_EXPECT_UINT(tb_rhi_native_state(device, TB_RHI_STATE_STORAGE), ==, 0u);
    TB_TEST_EXPECT(!tb_rhi_device_hook_swap_chains(device, NULL));
    tb_rhi_command_list *list = tb_rhi_command_list_begin(device);
    TB_TEST_EXPECT(tb_rhi_cmd_begin_native(list) != NULL);
    tb_rhi_cmd_end_native(list);
    TB_TEST_REQUIRE_UINT(tb_rhi_submit(device, &list, 1, &submission), ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(tb_rhi_wait(device, submission), ==, TB_RHI_OK);
    tb_rhi_texture_destroy(device, texture);
    tb_rhi_device_destroy(device);
}

TB_TEST(rhi_metal, recreation_copies_nonzero_texture_levels_and_slices)
{
    tb_rhi_device *device = NULL;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    const tb_rhi_result opened = tb_rhi_device_create_on(
        &tb_rhi_metal_backend, NULL, TB_TEMPORARY_ZERO(tb_rhi_device_options), &device, &error);
    if (opened == TB_RHI_UNAVAILABLE)
    {
        TB_TEST_SKIP("%s", error.message);
    }
    TB_TEST_REQUIRE_UINT(opened, ==, TB_RHI_OK);
    tb_rhi_texture texture = {0};
    tb_rhi_buffer upload = {0}, readback = {0};
    const tb_rhi_texture_desc desc = {.format = TB_RHI_FORMAT_R8G8B8A8_UNORM,
                                      .width = 2,
                                      .height = 2,
                                      .layers = 2,
                                      .mips = 2,
                                      .usage = TB_RHI_TEXTURE_STORAGE};
    TB_TEST_REQUIRE_UINT(tb_rhi_texture_create(device, &desc, &texture, &error), ==, TB_RHI_OK);
    tb_rhi_buffer_desc staging = {.size = TB_RHI_TEXTURE_COPY_PITCH_ALIGNMENT,
                                  .memory = TB_RHI_MEMORY_UPLOAD};
    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(device, &staging, &upload, &error), ==, TB_RHI_OK);
    staging.memory = TB_RHI_MEMORY_READBACK;
    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(device, &staging, &readback, &error), ==, TB_RHI_OK);
    const uint32_t color = 0xffe37b14u;
    tb_rhi_buffer_write(device, upload, 0, &color, sizeof(color));
    tb_rhi_texture_copy copy = {.buffer = upload,
                                .row_pitch = TB_RHI_TEXTURE_COPY_PITCH_ALIGNMENT,
                                .texture = texture,
                                .mip = 1,
                                .layer = 1};
    const uint32_t index = tb_rhi_texture_storage_mip_index(device, texture, 1);
    tb_rhi_command_list *list = tb_rhi_command_list_begin(device);
    tb_rhi_cmd_copy_buffer_to_texture(list, &copy);
    TB_TEST_EXPECT_UINT(tb_rhi_submit(device, &list, 1, TB_TEMPORARY_ZERO(uint64_t)), ==,
                        TB_RHI_OK);
    tb_rhi_buffer_destroy(device, upload);
    TB_TEST_REQUIRE_UINT(tb_rhi_device_recreate(device, &error), ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(tb_rhi_texture_storage_mip_index(device, texture, 1), ==, index);
    copy.buffer = readback;
    list = tb_rhi_command_list_begin(device);
    tb_rhi_cmd_copy_texture_to_buffer(list, &copy);
    uint64_t submission = 0;
    TB_TEST_REQUIRE_UINT(tb_rhi_submit(device, &list, 1, &submission), ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_wait(device, submission), ==, TB_RHI_OK);
    uint32_t observed = 0;
    tb_rhi_buffer_read(device, readback, 0, &observed, sizeof(observed));
    TB_TEST_EXPECT_HEX(observed, ==, color);
    tb_rhi_device_destroy(device);
}

/* A display with room above white is shown HDR10, its white the 100 nits that macOS
 * shows as standard range's; one without is refused it, with a reason. */
TB_TEST(rhi_metal, hdr10_is_shown_where_the_display_has_room_above_white)
{
    tb_rhi_device *device = NULL;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_window_system *system = NULL;
    tb_window *window = NULL;
    tb_window_native native = TB_ZERO;
    tb_rhi_display display = {0};
    tb_rhi_swap_chain *chain = NULL;

    if (tb_rhi_device_create_on(&tb_rhi_metal_backend, NULL,
                                TB_TEMPORARY_ZERO(tb_rhi_device_options), &device,
                                &error) != TB_RHI_OK)
    {
        TB_TEST_SKIP("%s", error.message);
    }
    if (tb_window_system_open(NULL, &system, NULL) != TB_WINDOW_OK)
    {
        tb_rhi_device_destroy(device);
        TB_TEST_SKIP("no window system");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(system, TB_TEMPORARY(tb_window_options, .width = 160, .height = 90),
                         &window, NULL),
        ==, TB_WINDOW_OK);
    tb_window_native_of(window, &native);
    TB_TEST_REQUIRE(tb_rhi_display_of(device, window, &display));
    const tb_rhi_result made = tb_rhi_swap_chain_create(
        device, window,
        TB_TEMPORARY(tb_rhi_swap_chain_desc, .color_space = TB_RHI_COLOR_SPACE_HDR10), &chain,
        &error);
    if (display.hdr)
    {
        tb_metal_device *const d = (tb_metal_device *)device->state;
        void *const layer = tb_metal_get(d, native.system, "layer");

        TB_TEST_REQUIRE_UINT(made, ==, TB_RHI_OK);
        TB_TEST_EXPECT_FLOAT_NEAR(display.sdr_white, 100.0, 0.0);
        TB_TEST_EXPECT(display.peak > display.sdr_white);
        TB_TEST_EXPECT(((bool (*)(void *, void *))d->send)(
            layer, d->selector("wantsExtendedDynamicRangeContent")));
        TB_TEST_EXPECT_POINTER(tb_metal_get(d, layer, "colorspace"), !=, NULL);
        for (size_t frame = 0; frame < 3; frame++)
        {
            tb_rhi_command_list *const list = tb_rhi_command_list_begin(device);
            tb_rhi_cmd_begin_pass(
                list, TB_TEMPORARY(tb_rhi_pass,
                                   .colors = {{.texture = tb_rhi_swap_chain_current(chain),
                                               .load = TB_RHI_LOAD_CLEAR,
                                               .clear = {0.5f, 0.5f, 0.5f, 1}}},
                                   .color_count = 1));
            tb_rhi_cmd_end_pass(list);
            TB_TEST_EXPECT_UINT(tb_rhi_submit(device, &list, 1, TB_TEMPORARY_ZERO(uint64_t)), ==,
                                TB_RHI_OK);
            TB_TEST_EXPECT_UINT(tb_rhi_swap_chain_present(chain), ==, TB_RHI_OK);
        }
        tb_rhi_swap_chain_destroy(chain);
    }
    else
    {
        TB_TEST_EXPECT_UINT(made, ==, TB_RHI_UNAVAILABLE);
        TB_TEST_EXPECT(error.message[0] != '\0');
        TB_TEST_EXPECT(display.peak == 0.0f && display.sdr_white == 0.0f);
    }
    tb_window_destroy(window);
    tb_window_system_close(system);
    tb_rhi_device_destroy(device);
}

TB_TEST(rhi_metal, swap_chain_tracks_backing_pixels_and_presents_after_resize)
{
    tb_rhi_device *device = NULL;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    const tb_rhi_result opened = tb_rhi_device_create_on(
        &tb_rhi_metal_backend, NULL, TB_TEMPORARY_ZERO(tb_rhi_device_options), &device, &error);
    if (opened == TB_RHI_UNAVAILABLE)
    {
        TB_TEST_SKIP("%s", error.message);
    }
    TB_TEST_REQUIRE_UINT(opened, ==, TB_RHI_OK);
    tb_window_system *system = NULL;
    tb_window_error window_error = TB_WINDOW_ERROR_INIT;
    if (tb_window_system_open(NULL, &system, &window_error) != TB_WINDOW_OK)
    {
        tb_rhi_device_destroy(device);
        TB_TEST_SKIP("%s", window_error.message);
    }
    tb_window *window = NULL;
    TB_TEST_REQUIRE_UINT(
        tb_window_create(system, TB_TEMPORARY(tb_window_options, .width = 160, .height = 90),
                         &window, &window_error),
        ==, TB_WINDOW_OK);
    tb_window_state size = TB_ZERO;
    tb_window_state_of(window, &size);
    tb_rhi_swap_chain *chain = NULL;
    TB_TEST_REQUIRE_UINT(tb_rhi_swap_chain_create(device, window,
                                                  TB_TEMPORARY(tb_rhi_swap_chain_desc, .images = 2),
                                                  &chain, &error),
                         ==, TB_RHI_OK);
    for (size_t frame = 0; frame < 3; frame++)
    {
        const uint32_t width = frame == 1 ? 96 : size.pixel_width;
        const uint32_t height = frame == 1 ? 64 : size.pixel_height;
        if (frame > 0)
        {
            TB_TEST_REQUIRE_UINT(tb_rhi_swap_chain_resize(chain, frame == 1 ? width : 0,
                                                          frame == 1 ? height : 0, frame == 1,
                                                          &error),
                                 ==, TB_RHI_OK);
        }
        tb_rhi_texture target = tb_rhi_swap_chain_current(chain);
        tb_rhi_texture_desc desc = TB_ZERO;
        tb_rhi_texture_desc_of(device, target, &desc);
        TB_TEST_EXPECT_UINT(desc.width, ==, width);
        TB_TEST_EXPECT_UINT(desc.height, ==, height);
        tb_rhi_command_list *const list = tb_rhi_command_list_begin(device);
        tb_rhi_cmd_begin_pass(list, TB_TEMPORARY(tb_rhi_pass,
                                                 .colors = {{.texture = target,
                                                             .load = TB_RHI_LOAD_CLEAR,
                                                             .clear = {0, 1, 0, 1}}},
                                                 .color_count = 1));
        tb_rhi_cmd_end_pass(list);
        TB_TEST_EXPECT_UINT(tb_rhi_submit(device, &list, 1, TB_TEMPORARY_ZERO(uint64_t)), ==,
                            TB_RHI_OK);
        TB_TEST_REQUIRE_UINT(tb_rhi_swap_chain_present(chain), ==, TB_RHI_OK);
        TB_TEST_EXPECT_UINT(tb_rhi_swap_chain_current(chain).index, !=, target.index);
    }
    tb_rhi_swap_chain_destroy(chain);
    tb_window_destroy(window);
    tb_window_system_close(system);
    tb_rhi_device_destroy(device);
}
