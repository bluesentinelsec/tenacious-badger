/* Rays traced by Vulkan, on the GPU, through the shader compiler's SPIR-V. */
#include "badger/arena.h"
#include "badger/fmt.h"
#include "badger/log.h"
#include "badger/shader.h"
#include "badger/str.h"
#include "engine_test.h"
#include "ray_tracer.h"

#include "tb_test.h"
#include "test_data.h"

extern const tb_test_file tb_rhi_hlsl_files[];
extern const size_t tb_rhi_hlsl_files_count;

/* What was said of a frame, which is nothing of a correct one. */
typedef struct said
{
    size_t messages;
    char first[512];
} said;

static bool hear(void *context, const tb_log_record *record, const char *text, size_t text_length)
{
    (void)text_length;
    if (record->level <= TB_LOG_INFO)
    {
        return true;
    }
    said *const heard = context;
    if (heard->messages == 0)
    {
        (void)tb_fmt_buffer(heard->first, sizeof(heard->first), "%s", text);
    }
    heard->messages++;
    return true;
}

static tb_shader_compiled compile_tracer(tb_arena *arena)
{
    tb_shader_compile_request request = {0};
    tb_shader_compiled compiled = {0};
    const tb_test_file *file = NULL;

    for (size_t index = 0; index < tb_rhi_hlsl_files_count; index++)
    {
        file = tb_str_equal(tb_rhi_hlsl_files[index].name, "trace.hlsl") ? &tb_rhi_hlsl_files[index]
                                                                         : file;
    }
    TB_TEST_REQUIRE_POINTER(file, !=, NULL);
    const tb_shader_file source = {"/Engine/Private/Trace.hlsl", (const char *)file->bytes,
                                   file->length};
    request.source.path = source.path;
    request.source.files = &source;
    request.source.file_count = 1;
    request.entry_point = "MainCS";
    request.stage = TB_SHADER_STAGE_COMPUTE;
    request.target = TB_SHADER_TARGET_SPIRV;
    const tb_shader_result result = tb_shader_compile(&request, arena, &compiled);
    TB_TEST_CONTEXT("%s",
                    compiled.diagnostic_count > 0 ? compiled.diagnostics[0].message : "compiled");
    TB_TEST_REQUIRE_INT(result, ==, TB_SHADER_OK);
    return compiled;
}

TB_TEST(rhi_rays_vulkan, rays_meet_the_instances_in_their_way)
{
    const uint32_t needed = TB_RHI_FEATURE_RAY_QUERY | TB_RHI_FEATURE_BINDLESS;
    tb_rhi_device_options options = {.backend = TB_RHI_BACKEND_VULKAN, .validation = true};
    tb_rhi_device *device = NULL;
    tb_rhi_device_info info = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    said heard = {0};

    options.log = tb_engine_test_log("test.rays", hear, &heard);
    if (tb_rhi_device_create(&options, &device, &error) != TB_RHI_OK)
    {
        (void)tb_log_shutdown();
        TB_TEST_SKIP("no Vulkan device: %s", error.message);
    }
    /* While devices are looked for, the driver of a GPU the machine lacks may
     * warn that it finds none. */
    heard = (said){0};
    tb_rhi_device_info_of(device, &info);
    if ((info.features & needed) != needed)
    {
        tb_rhi_device_destroy(device);
        (void)tb_log_shutdown();
        TB_TEST_SKIP("%s traces no rays by Vulkan", info.adapter);
    }
    tb_arena *const arena = tb_arena_create(0);
    const tb_shader_compiled compiled = compile_tracer(arena);
    ray_tracer_check(device, compiled.code, compiled.code_size);
    tb_arena_destroy(arena);
    tb_rhi_device_destroy(device);
    (void)tb_log_shutdown();
    TB_TEST_CONTEXT("validation: %s", heard.first);
    TB_TEST_EXPECT_UINT(heard.messages, ==, 0);
}
