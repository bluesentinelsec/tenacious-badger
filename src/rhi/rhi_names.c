/* The RHI's names and formats: what a backend is called, what a result is
 * called, and the arithmetic of formats and mip chains. None of it needs a
 * device, and it is apart from the device (rhi.c) so that a program that
 * only names a backend, as one that reads `--renderer` does, links no
 * backend for it. */
#include "badger/rhi.h"

#include "badger/assert.h"

#include <stdbool.h>
#include <stdint.h>

const char *tb_rhi_backend_name(tb_rhi_backend backend)
{
    static const char *const names[TB_RHI_BACKEND_COUNT] = {"auto",   "d3d12", "d3d11",    "vulkan",
                                                            "opengl", "metal", "software", "null"};

    if ((unsigned)backend >= TB_RHI_BACKEND_COUNT)
    {
        return "unknown";
    }
    return names[backend];
}

const char *tb_rhi_result_name(tb_rhi_result result)
{
    static const char *const names[] = {"TB_RHI_OK", "TB_RHI_UNAVAILABLE", "TB_RHI_OUT_OF_MEMORY",
                                        "TB_RHI_DEVICE_LOST", "TB_RHI_SYSTEM_ERROR"};

    if ((unsigned)result >= sizeof(names) / sizeof(names[0]))
    {
        return "unknown";
    }
    return names[result];
}

uint32_t tb_rhi_format_size(tb_rhi_format format)
{
    static const uint8_t sizes[TB_RHI_FORMAT_COUNT] = {[TB_RHI_FORMAT_R8_UNORM] = 1,
                                                       [TB_RHI_FORMAT_R8G8_UNORM] = 2,
                                                       [TB_RHI_FORMAT_R8G8B8A8_UNORM] = 4,
                                                       [TB_RHI_FORMAT_R8G8B8A8_SRGB] = 4,
                                                       [TB_RHI_FORMAT_B8G8R8A8_UNORM] = 4,
                                                       [TB_RHI_FORMAT_B8G8R8A8_SRGB] = 4,
                                                       [TB_RHI_FORMAT_R10G10B10A2_UNORM] = 4,
                                                       [TB_RHI_FORMAT_R11G11B10_FLOAT] = 4,
                                                       [TB_RHI_FORMAT_R16_FLOAT] = 2,
                                                       [TB_RHI_FORMAT_R16G16_FLOAT] = 4,
                                                       [TB_RHI_FORMAT_R16G16B16A16_FLOAT] = 8,
                                                       [TB_RHI_FORMAT_R16_UINT] = 2,
                                                       [TB_RHI_FORMAT_R32_UINT] = 4,
                                                       [TB_RHI_FORMAT_R32_FLOAT] = 4,
                                                       [TB_RHI_FORMAT_R32G32_FLOAT] = 8,
                                                       [TB_RHI_FORMAT_R32G32B32_FLOAT] = 12,
                                                       [TB_RHI_FORMAT_R32G32B32A32_FLOAT] = 16,
                                                       [TB_RHI_FORMAT_D32_FLOAT] = 4,
                                                       [TB_RHI_FORMAT_D24_UNORM_S8_UINT] = 4,
                                                       [TB_RHI_FORMAT_BC5_UNORM] = 16,
                                                       [TB_RHI_FORMAT_BC7_UNORM] = 16,
                                                       [TB_RHI_FORMAT_BC7_SRGB] = 16};

    if ((unsigned)format >= TB_RHI_FORMAT_COUNT)
    {
        return 0;
    }
    return sizes[format];
}

uint32_t tb_rhi_format_block_side(tb_rhi_format format)
{
    const bool blocks = format == TB_RHI_FORMAT_BC5_UNORM || format == TB_RHI_FORMAT_BC7_UNORM ||
                        format == TB_RHI_FORMAT_BC7_SRGB;

    return blocks ? 4u : 1u;
}

bool tb_rhi_format_is_depth(tb_rhi_format format)
{
    return format == TB_RHI_FORMAT_D32_FLOAT || format == TB_RHI_FORMAT_D24_UNORM_S8_UINT;
}

uint32_t tb_rhi_mip_count(uint32_t width, uint32_t height)
{
    uint32_t larger = width > height ? width : height;
    uint32_t count = 1;

    TB_ASSERT_MSG(width > 0 && height > 0, "a size of some texels");
    while (larger > 1)
    {
        larger >>= 1;
        count++;
    }
    return count;
}

uint32_t tb_rhi_mip_size(uint32_t size, uint32_t mip)
{
    const uint32_t halved = mip >= 32 ? 0u : size >> mip;

    return halved > 0 ? halved : 1u;
}
