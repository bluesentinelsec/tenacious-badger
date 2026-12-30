/* Rays traced by D3D12, on WARP where it traces them, and else on the GPU. */
#include "badger/log.h"
#include "badger/str.h"
#include "engine_test.h"
#include "ray_tracer.h"

#include "badger/test.h"
#include "test_data.h"

extern const tb_test_file tb_rhi_shader_files[];
extern const size_t tb_rhi_shader_files_count;

/* What validation said, which is nothing of a correct frame. */
static bool hear(void *context, const tb_log_record *record, const char *text, size_t text_length)
{
    (void)text_length;
    if (record->level <= TB_LOG_INFO)
    {
        return true;
    }
    TB_TEST_CONTEXT("validation: %s", text);
    (*(size_t *)context)++;
    return true;
}

static bool open_device(tb_rhi_device **device, tb_log *log)
{
    const tb_rhi_adapter_preference adapters[] = {TB_RHI_ADAPTER_SOFTWARE,
                                                  TB_RHI_ADAPTER_HIGH_PERFORMANCE};

    for (size_t index = 0; index < sizeof(adapters) / sizeof(adapters[0]); index++)
    {
        const tb_rhi_device_options options = {.backend = TB_RHI_BACKEND_D3D12,
                                               .adapter = adapters[index],
                                               .validation = true,
                                               .log = log};
        const uint32_t needed = TB_RHI_FEATURE_RAY_QUERY | TB_RHI_FEATURE_BINDLESS;
        tb_rhi_device_info info = TB_ZERO;
        if (tb_rhi_device_create(&options, device, NULL) != TB_RHI_OK)
        {
            continue;
        }
        tb_rhi_device_info_of(*device, &info);
        if ((info.features & needed) == needed)
        {
            return true;
        }
        tb_rhi_device_destroy(*device);
    }
    *device = NULL;
    return false;
}

TB_TEST(rhi_rays_d3d12, rays_meet_the_instances_in_their_way)
{
    const tb_test_file *file = NULL;
    tb_rhi_device *device = NULL;
    size_t messages = 0;

    for (size_t index = 0; index < tb_rhi_shader_files_count; index++)
    {
        if (tb_str_equal(tb_rhi_shader_files[index].name, "trace.cs.dxil"))
        {
            file = &tb_rhi_shader_files[index];
        }
    }
    TB_TEST_REQUIRE(file != NULL);
    if (!open_device(&device, tb_engine_test_log("test.rays", hear, &messages)))
    {
        (void)tb_log_shutdown();
        TB_TEST_SKIP("no D3D12 adapter here traces rays");
    }
    ray_tracer_check(device, file->bytes, file->length);
    tb_rhi_device_destroy(device);
    (void)tb_log_shutdown();
    TB_TEST_EXPECT_UINT(messages, ==, 0);
}
