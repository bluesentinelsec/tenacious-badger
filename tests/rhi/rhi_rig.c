/* See rhi_rig.h. */
#include "rhi_rig.h"

#include "badger/arena.h"
#include "badger/fmt.h"
#include "badger/rhi_shader_library.h"
#include "badger/shader.h"
#include "badger/str.h"

#include "badger/test.h"
#include "test_data.h"

#include <string.h>

extern const tb_test_file tb_rhi_hlsl_files[];
extern const size_t tb_rhi_hlsl_files_count;
extern const tb_test_file tb_rhi_shader_files[];
extern const size_t tb_rhi_shader_files_count;

/* What a stage is called: its entry point, and in the name of a compiled file. */
typedef struct stage_names
{
    tb_shader_stage stage;
    const char *entry;
    const char *file;
} stage_names;

static stage_names names_of(tb_rhi_stage stage)
{
    switch (stage)
    {
    case TB_RHI_STAGE_VERTEX:
        return TB_LITERAL(stage_names){TB_SHADER_STAGE_VERTEX, "MainVS", "vs"};
    case TB_RHI_STAGE_PIXEL:
        return TB_LITERAL(stage_names){TB_SHADER_STAGE_PIXEL, "MainPS", "ps"};
    case TB_RHI_STAGE_COMPUTE:
        break;
    }
    return TB_LITERAL(stage_names){TB_SHADER_STAGE_COMPUTE, "MainCS", "cs"};
}

void rig_open(rig *opened, tb_rhi_backend backend)
{
    const bool direct3d = backend == TB_RHI_BACKEND_D3D11 || backend == TB_RHI_BACKEND_D3D12;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_d3dcompiler_error compiler_error = TB_D3DCOMPILER_ERROR_INIT;

    *opened = TB_LITERAL(rig){0};
    if (!tb_rhi_backend_implemented(backend))
    {
        TB_TEST_SKIP("%s is not of this platform", tb_rhi_backend_name(backend));
    }
    if (backend == TB_RHI_BACKEND_D3D11 &&
        tb_d3dcompiler_open(&opened->d3dcompiler, &compiler_error) != TB_D3DCOMPILER_OK)
    {
        TB_TEST_SKIP("no D3DCompiler: %s", compiler_error.message);
    }
    opened->log = tb_log_get("test.rhi");
    const tb_rhi_device_options options = {.backend = backend,
                                           .adapter = direct3d ? TB_RHI_ADAPTER_SOFTWARE
                                                               : TB_RHI_ADAPTER_HIGH_PERFORMANCE,
                                           .validation = true,
                                           .log = opened->log};
    if (tb_rhi_device_create(&options, &opened->device, &error) != TB_RHI_OK)
    {
        (void)tb_log_shutdown();
        tb_d3dcompiler_close(opened->d3dcompiler);
        TB_TEST_SKIP("no device: %s", error.message);
    }
    tb_rhi_device_info_of(opened->device, &opened->info);
}

void rig_close(rig *opened)
{
    tb_rhi_device_destroy(opened->device);
    (void)tb_log_shutdown();
    tb_d3dcompiler_close(opened->d3dcompiler);
}

static const tb_test_file *file_named(const tb_test_file *files, size_t count, const char *name)
{
    const tb_test_file *file = NULL;

    for (size_t index = 0; index < count; index++)
    {
        file = tb_str_equal(files[index].name, name) ? &files[index] : file;
    }
    TB_TEST_CONTEXT("%s", name);
    TB_TEST_REQUIRE_POINTER(file, !=, NULL);
    return file;
}

/* A shader that was compiled beforehand: "triangle" and a vertex shader are
 * "triangle.vs.dxil". */
static tb_rhi_shader compiled_shader(const rig *opened, const char *name, tb_rhi_stage stage)
{
    char path[64] = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_shader shader = {0};

    (void)tb_fmt_buffer(path, sizeof(path), "%s.%s.dxil", name, names_of(stage).file);
    const tb_test_file *const file =
        file_named(tb_rhi_shader_files, tb_rhi_shader_files_count, path);
    const tb_rhi_result made =
        tb_rhi_shader_create(opened->device,
                             TB_TEMPORARY(tb_rhi_shader_desc, .stage = stage, .code = file->bytes,
                                          .size = file->length, .name = name),
                             &shader, &error);
    TB_TEST_CONTEXT("%s: %s", path, error.message);
    TB_TEST_REQUIRE_UINT(made, ==, TB_RHI_OK);
    return shader;
}

tb_rhi_shader rig_shader(const rig *opened, const char *name, tb_rhi_stage stage)
{
    const stage_names names = names_of(stage);
    char path[64] = {0};
    tb_shader_compiled compiled = TB_ZERO;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_shader shader = {0};

    if (opened->info.backend == TB_RHI_BACKEND_D3D12)
    {
        return compiled_shader(opened, name, stage);
    }
    (void)tb_fmt_buffer(path, sizeof(path), "%s.hlsl", name);
    const tb_test_file *const file = file_named(tb_rhi_hlsl_files, tb_rhi_hlsl_files_count, path);
    const tb_shader_file source = {"/Engine/Private/Test.hlsl", (const char *)file->bytes,
                                   file->length};
    const tb_shader_compile_request request = {
        .source = {.path = source.path, .files = &source, .file_count = 1},
        .entry_point = names.entry,
        .stage = names.stage,
        .target = tb_rhi_backend_shader_target(opened->info.backend),
        .d3dcompiler = opened->d3dcompiler};
    tb_arena *const arena = tb_arena_create(0);
    const tb_shader_result result = tb_shader_compile(&request, arena, &compiled);
    TB_TEST_CONTEXT("%s: %s", path,
                    compiled.diagnostic_count > 0 ? compiled.diagnostics[0].message : "");
    TB_TEST_REQUIRE_INT(result, ==, TB_SHADER_OK);
    const tb_rhi_result made = tb_rhi_shader_create_compiled(
        opened->device, &request, compiled.code, compiled.code_size, &shader, &error);
    TB_TEST_CONTEXT("%s: %s", path, error.message);
    TB_TEST_REQUIRE_UINT(made, ==, TB_RHI_OK);
    tb_arena_destroy(arena);
    return shader;
}

tb_rhi_buffer rig_buffer(const rig *opened, uint64_t size, uint32_t usage, tb_rhi_memory memory)
{
    const tb_rhi_buffer_desc desc = {.size = size, .usage = usage, .memory = memory};
    tb_rhi_buffer made = {0};

    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(opened->device, &desc, &made, NULL), ==, TB_RHI_OK);
    return made;
}

rig_target rig_target_make(const rig *opened, uint32_t width, uint32_t height)
{
    rig_target made = TB_ZERO;

    TB_TEST_REQUIRE_UINT(
        tb_rhi_texture_create(
            opened->device,
            TB_TEMPORARY(tb_rhi_texture_desc, .format = TB_RHI_FORMAT_R8G8B8A8_UNORM,
                         .width = width, .height = height,
                         .usage = TB_RHI_TEXTURE_RENDER_TARGET | TB_RHI_TEXTURE_SAMPLED,
                         .name = "target"),
            &made.texture, NULL),
        ==, TB_RHI_OK);
    made.readback = rig_buffer(opened, (uint64_t)RIG_PITCH * height, 0, TB_RHI_MEMORY_READBACK);
    return made;
}

void rig_target_free(const rig *opened, const rig_target *target)
{
    tb_rhi_texture_destroy(opened->device, target->texture);
    tb_rhi_buffer_destroy(opened->device, target->readback);
}

void rig_target_begin(tb_rhi_command_list *list, const rig_target *target, const float clear[4])
{
    tb_rhi_pass pass = {.color_count = 1};

    tb_rhi_cmd_barrier(list, TB_TEMPORARY(tb_rhi_barrier, .texture = target->texture,
                                          .before = TB_RHI_STATE_COMMON,
                                          .after = TB_RHI_STATE_RENDER_TARGET));
    pass.colors[0] =
        TB_LITERAL(tb_rhi_color_target){.texture = target->texture, .load = TB_RHI_LOAD_CLEAR};
    memcpy(pass.colors[0].clear, clear, sizeof(pass.colors[0].clear));
    tb_rhi_cmd_begin_pass(list, &pass);
}

void rig_target_copy_back(tb_rhi_command_list *list, const rig_target *target)
{
    tb_rhi_cmd_barrier(list, TB_TEMPORARY(tb_rhi_barrier, .texture = target->texture,
                                          .before = TB_RHI_STATE_RENDER_TARGET,
                                          .after = TB_RHI_STATE_COPY_SOURCE));
    tb_rhi_cmd_copy_texture_to_buffer(
        list, TB_TEMPORARY(tb_rhi_texture_copy, .buffer = target->readback, .row_pitch = RIG_PITCH,
                           .texture = target->texture));
}

uint32_t rig_target_pixel(const rig *opened, const rig_target *target, uint32_t x, uint32_t y)
{
    uint8_t bytes[4] = {0};

    tb_rhi_buffer_read(opened->device, target->readback, (uint64_t)y * RIG_PITCH + (uint64_t)x * 4u,
                       bytes, sizeof(bytes));
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 |
           (uint32_t)bytes[3] << 24;
}

bool rig_near_pixel(uint32_t a, uint32_t b)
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

void rig_run(const rig *opened, tb_rhi_command_list *list)
{
    uint64_t submission = 0;

    TB_TEST_REQUIRE_UINT(tb_rhi_submit(opened->device, &list, 1, &submission), ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_wait(opened->device, submission), ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(tb_rhi_completed(opened->device), >=, submission);
}
