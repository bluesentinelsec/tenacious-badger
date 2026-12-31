/* Copy between independent logical devices through coherent staging buffers.
 * These synchronous transfers leave the application's submission timeline alone. */
#include "vk_internal.h"

#include "badger/size.h"

#include <string.h>

typedef struct vk_transfer
{
    vk_device *device;
    VkCommandPool pool;
    VkCommandBuffer commands;
    vk_buffer *staging;
} vk_transfer;

typedef struct vk_transfer_regions
{
    VkBufferImageCopy images[2 * TB_RHI_MAX_MIPS];
    uint32_t count;
    size_t bytes;
} vk_transfer_regions;

static tb_rhi_result tb_vk_transfer_open(vk_transfer *transfer, tb_rhi_error *error)
{
    vk_device *const device = transfer->device;
    const VkCommandPoolCreateInfo pool = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                          .queueFamilyIndex = device->family};
    VkResult result = device->api.vkCreateCommandPool(device->device, &pool, NULL, &transfer->pool);
    if (result == VK_SUCCESS)
    {
        const VkCommandBufferAllocateInfo commands = {
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
            .commandPool = transfer->pool,
            .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
            .commandBufferCount = 1};
        result =
            device->api.vkAllocateCommandBuffers(device->device, &commands, &transfer->commands);
    }
    return result == VK_SUCCESS ? TB_RHI_OK : tb_vk_fail(error, result, "recreation commands");
}

static void tb_vk_transfer_close(vk_transfer *transfer)
{
    vk_device *const device = transfer->device;
    if (transfer->pool != VK_NULL_HANDLE)
    {
        device->api.vkDestroyCommandPool(device->device, transfer->pool, NULL);
    }
    if (transfer->staging != NULL)
    {
        tb_vk_buffer_destroy(device, transfer->staging);
    }
}

static tb_rhi_result tb_vk_transfer_begin(vk_transfer *transfer, size_t bytes, tb_rhi_memory memory,
                                          tb_rhi_error *error)
{
    vk_device *const device = transfer->device;
    if (transfer->staging == NULL || transfer->staging->size < bytes)
    {
        if (transfer->staging != NULL)
        {
            tb_vk_buffer_destroy(device, transfer->staging);
            transfer->staging = NULL;
        }
        void *made = NULL;
        const tb_rhi_buffer_desc desc = {
            .size = bytes, .memory = memory, .name = "device recreation staging"};
        const tb_rhi_indices indices = {.read = TB_RHI_NO_INDEX, .write = TB_RHI_NO_INDEX};
        const tb_rhi_result allocated = tb_vk_buffer_create(device, &desc, indices, &made, error);
        if (allocated != TB_RHI_OK)
        {
            return allocated;
        }
        transfer->staging = (vk_buffer *)made;
    }
    VkResult result = device->api.vkResetCommandPool(device->device, transfer->pool, 0);
    if (result == VK_SUCCESS)
    {
        const VkCommandBufferBeginInfo begin = {
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
            .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
        result = device->api.vkBeginCommandBuffer(transfer->commands, &begin);
    }
    return result == VK_SUCCESS ? TB_RHI_OK : tb_vk_fail(error, result, "begin recreation copy");
}

static tb_rhi_result tb_vk_transfer_finish(const vk_transfer *transfer, tb_rhi_error *error)
{
    vk_device *const device = transfer->device;
    VkResult result = device->api.vkEndCommandBuffer(transfer->commands);
    if (result == VK_SUCCESS)
    {
        const VkCommandBufferSubmitInfo commands = {
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO,
            .commandBuffer = transfer->commands};
        const VkSubmitInfo2 submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2,
                                      .commandBufferInfoCount = 1,
                                      .pCommandBufferInfos = &commands};
        result = device->api.vkQueueSubmit2(device->queue, 1, &submit, VK_NULL_HANDLE);
        if (result == VK_SUCCESS)
        {
            result = device->api.vkQueueWaitIdle(device->queue);
        }
    }
    return result == VK_SUCCESS ? TB_RHI_OK : tb_vk_fail(error, result, "submit recreation copy");
}

static void tb_vk_transfer_barrier(const vk_transfer *transfer, VkFlags64 source_stage,
                                   VkFlags64 source_access, VkFlags64 destination_stage,
                                   VkFlags64 destination_access)
{
    const VkMemoryBarrier2 barrier = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
                                      .srcStageMask = source_stage,
                                      .srcAccessMask = source_access,
                                      .dstStageMask = destination_stage,
                                      .dstAccessMask = destination_access};
    const VkDependencyInfo dependency = {.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
                                         .memoryBarrierCount = 1,
                                         .pMemoryBarriers = &barrier};
    transfer->device->api.vkCmdPipelineBarrier2(transfer->commands, &dependency);
}

static void tb_vk_transfer_setup_image(const vk_transfer *transfer, const vk_texture *texture)
{
    const VkImageMemoryBarrier2 barrier = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
        .dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
        .dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_GENERAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = texture->image,
        .subresourceRange = {.aspectMask = texture->aspect,
                             .levelCount = VK_REMAINING_MIP_LEVELS,
                             .layerCount = VK_REMAINING_ARRAY_LAYERS}};
    const VkDependencyInfo dependency = {.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
                                         .imageMemoryBarrierCount = 1,
                                         .pImageMemoryBarriers = &barrier};
    transfer->device->api.vkCmdPipelineBarrier2(transfer->commands, &dependency);
}

/* One tightly packed region per mip and aspect, spanning every array layer
 * or cube face. Vulkan copies depth and stencil separately. */
static bool tb_vk_transfer_regions(const vk_texture *texture, vk_transfer_regions *regions)
{
    const VkFlags aspects[] = {VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_ASPECT_DEPTH_BIT,
                               VK_IMAGE_ASPECT_STENCIL_BIT};
    const tb_rhi_texture_desc *const desc = &texture->desc;
    for (size_t i = 0; i < sizeof(aspects) / sizeof(aspects[0]); i++)
    {
        const VkFlags aspect = aspects[i];
        if ((texture->aspect & aspect) == 0)
        {
            continue;
        }
        const size_t texel =
            aspect == VK_IMAGE_ASPECT_STENCIL_BIT ? 1u : tb_rhi_format_size(desc->format);
        const size_t alignment = texel < 4u ? 4u : texel;
        const uint32_t side = tb_rhi_format_block_side(desc->format);
        for (uint32_t mip = 0; mip < desc->mips; mip++)
        {
            uint32_t width = desc->width >> mip;
            uint32_t height = desc->height >> mip;
            width = width == 0 ? 1u : width;
            height = height == 0 ? 1u : height;
            const size_t padding = (alignment - regions->bytes % alignment) % alignment;
            size_t offset = 0, size = 0;
            if (!tb_size_multiply((width + side - 1u) / side, (height + side - 1u) / side, &size) ||
                !tb_size_multiply(size, desc->layers, &size) ||
                !tb_size_multiply(size, texel, &size) ||
                !tb_size_add(regions->bytes, padding, &offset) ||
                !tb_size_add(offset, size, &regions->bytes))
            {
                return false;
            }
            regions->images[regions->count++] =
                TB_LITERAL(VkBufferImageCopy){.bufferOffset = offset,
                                              .imageSubresource = {.aspectMask = aspect,
                                                                   .mipLevel = mip,
                                                                   .layerCount = desc->layers},
                                              .imageExtent = {width, height, 1}};
        }
    }
    return true;
}

static bool tb_vk_image_is_pending(const vk_device *device, VkImage image)
{
    for (size_t i = 0; i < device->setup_count; i++)
    {
        if (device->setup[i] == image)
        {
            return true;
        }
    }
    return false;
}

static tb_rhi_result tb_vk_transfer_read(vk_transfer *download, const tb_rhi_device_copy *copy,
                                         const vk_transfer_regions *regions, tb_rhi_error *error)
{
    const tb_rhi_result begun =
        tb_vk_transfer_begin(download, regions->bytes, TB_RHI_MEMORY_READBACK, error);
    if (begun != TB_RHI_OK)
    {
        return begun;
    }
    const vk_api *const api = &download->device->api;
    tb_vk_transfer_barrier(download, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                           VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                           VK_ACCESS_2_TRANSFER_READ_BIT);
    if (copy->bytes != 0)
    {
        const vk_buffer *const source = (const vk_buffer *)copy->source;
        const VkBufferCopy region = {.size = copy->bytes};
        api->vkCmdCopyBuffer(download->commands, source->buffer, download->staging->buffer, 1,
                             &region);
    }
    else
    {
        const vk_texture *const source = (const vk_texture *)copy->source;
        api->vkCmdCopyImageToBuffer(download->commands, source->image, VK_IMAGE_LAYOUT_GENERAL,
                                    download->staging->buffer, regions->count, regions->images);
    }
    tb_vk_transfer_barrier(download, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                           VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT,
                           VK_ACCESS_2_HOST_READ_BIT);
    return tb_vk_transfer_finish(download, error);
}

static tb_rhi_result tb_vk_transfer_write(vk_transfer *upload, const vk_transfer *download,
                                          const tb_rhi_device_copy *copy,
                                          const vk_transfer_regions *regions, tb_rhi_error *error)
{
    const tb_rhi_result result =
        tb_vk_transfer_begin(upload, regions->bytes, TB_RHI_MEMORY_UPLOAD, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    memcpy(upload->staging->memory.mapped, download->staging->memory.mapped, regions->bytes);
    const vk_api *const api = &upload->device->api;
    if (copy->bytes != 0)
    {
        const vk_buffer *const destination = (const vk_buffer *)copy->destination;
        const VkBufferCopy region = {.size = copy->bytes};
        api->vkCmdCopyBuffer(upload->commands, upload->staging->buffer, destination->buffer, 1,
                             &region);
    }
    else
    {
        const vk_texture *const destination = (const vk_texture *)copy->destination;
        tb_vk_transfer_setup_image(upload, destination);
        api->vkCmdCopyBufferToImage(upload->commands, upload->staging->buffer, destination->image,
                                    VK_IMAGE_LAYOUT_GENERAL, regions->count, regions->images);
        tb_vk_forget_image(upload->device, destination->image);
    }
    tb_vk_transfer_barrier(
        upload, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_2_HOST_BIT,
        VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT | VK_ACCESS_2_HOST_READ_BIT);
    return tb_vk_transfer_finish(upload, error);
}

tb_rhi_result tb_vk_copy_resources(vk_device *old, vk_device *fresh,
                                   const tb_rhi_device_copy *copies, size_t count,
                                   tb_rhi_error *error)
{
    if (count == 0)
    {
        return TB_RHI_OK;
    }
    vk_transfer download = {.device = old};
    vk_transfer upload = {.device = fresh};
    tb_rhi_result result = tb_vk_transfer_open(&download, error);
    if (result != TB_RHI_OK)
    {
        goto done;
    }
    result = tb_vk_transfer_open(&upload, error);
    for (size_t i = 0; i < count && result == TB_RHI_OK; i++)
    {
        const tb_rhi_device_copy *const copy = &copies[i];
        vk_transfer_regions regions = TB_ZERO;
        if (copy->bytes != 0)
        {
            if (copy->bytes > PTRDIFF_MAX)
            {
                result =
                    tb_rhi_fail(error, TB_RHI_OUT_OF_MEMORY, "Vulkan staging buffer too large");
                break;
            }
            regions.bytes = (size_t)copy->bytes;
        }
        else
        {
            const vk_texture *const texture = (const vk_texture *)copy->source;
            /* An image that never made it into a submission has no contents. */
            if (tb_vk_image_is_pending(old, texture->image))
            {
                continue;
            }
            if (texture->desc.samples != 1)
            {
                result = tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                                     "Vulkan cannot recreate a live multisampled texture");
                break;
            }
            if (!tb_vk_transfer_regions(texture, &regions) || regions.bytes > PTRDIFF_MAX)
            {
                result =
                    tb_rhi_fail(error, TB_RHI_OUT_OF_MEMORY, "Vulkan staging texture too large");
                break;
            }
        }
        result = tb_vk_transfer_read(&download, copy, &regions, error);
        if (result != TB_RHI_OK)
        {
            goto done;
        }
        result = tb_vk_transfer_write(&upload, &download, copy, &regions, error);
    }
    if (result == TB_RHI_DEVICE_LOST)
    {
        result = tb_rhi_fail(error, TB_RHI_SYSTEM_ERROR, "The replacement Vulkan device was lost");
    }
done:
    tb_vk_transfer_close(&upload);
    tb_vk_transfer_close(&download);
    return result;
}
