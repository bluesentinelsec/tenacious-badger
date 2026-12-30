/* The Vulkan backend's command lists: a command pool and buffer each, reused
 * once the GPU has finished with them, recorded on any thread; the RHI's
 * states turned into memory barriers; passes into dynamic rendering; and
 * constant buffers into descriptor sets of the list's own pools. */
#include "vk_internal.h"

#include "../../shader/shader_spirv.h"

#include "badger/assert.h"
#include "badger/fatal.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <string.h>

/* Constant-buffer sets in each of a list's descriptor pools. */
#define TB_VK_SETS_PER_POOL 256u
/* VK_ERROR_OUT_OF_POOL_MEMORY: a pool has no more sets. */
#define TB_VK_OUT_OF_POOL_MEMORY (-1000069000)

static void tb_vk_list_free(vk_device *device, vk_list *list)
{
    for (uint32_t i = 0; i < list->constant_pools; i++)
    {
        device->api.vkDestroyDescriptorPool(device->device, list->constants[i], NULL);
    }
    if (list->timestamps != VK_NULL_HANDLE)
    {
        device->api.vkDestroyQueryPool(device->device, list->timestamps, NULL);
    }
    if (list->pool != VK_NULL_HANDLE)
    {
        device->api.vkDestroyCommandPool(device->device, list->pool, NULL);
    }
    tb_free(list->constants);
    tb_free(list);
}

static VkResult tb_vk_add_pool(vk_device *device, vk_list *list)
{
    if (list->constant_pools == list->constant_capacity)
    {
        list->constant_capacity = list->constant_capacity == 0 ? 4u : list->constant_capacity * 2u;
        list->constants = (VkDescriptorPool *)tb_realloc_array(
            list->constants, list->constant_capacity, sizeof(*list->constants));
    }
    const VkDescriptorPoolSize size = {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
                                       TB_VK_SETS_PER_POOL * TB_RHI_CONSTANT_BUFFER_SLOTS};
    VkDescriptorPoolCreateInfo info = {0};
    info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    info.maxSets = TB_VK_SETS_PER_POOL;
    info.poolSizeCount = 1;
    info.pPoolSizes = &size;
    const VkResult result = device->api.vkCreateDescriptorPool(
        device->device, &info, NULL, &list->constants[list->constant_pools]);
    if (result == VK_SUCCESS)
    {
        list->constant_pools++;
    }
    return result;
}

static vk_list *tb_vk_list_make(vk_device *device)
{
    vk_list *const list = TB_NEW(vk_list);
    list->device = device;
    VkCommandPoolCreateInfo pool = {0};
    pool.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    pool.queueFamilyIndex = device->family;
    VkResult result = device->api.vkCreateCommandPool(device->device, &pool, NULL, &list->pool);
    VkCommandBufferAllocateInfo allocate = {0};
    allocate.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocate.commandPool = list->pool;
    allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocate.commandBufferCount = 1;
    if (result == VK_SUCCESS)
    {
        result = device->api.vkAllocateCommandBuffers(device->device, &allocate, &list->buffer);
    }
    if (result == VK_SUCCESS)
    {
        result = tb_vk_add_pool(device, list);
    }
    if (result == VK_SUCCESS && device->timestamps)
    {
        VkQueryPoolCreateInfo queries = {0};
        queries.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        queries.queryType = VK_QUERY_TYPE_TIMESTAMP;
        queries.queryCount = TB_RHI_LIST_TIMESTAMPS;
        result = device->api.vkCreateQueryPool(device->device, &queries, NULL, &list->timestamps);
    }
    /* coverage-off: only a driver that refuses a call it takes on every device tested reaches this
     */
    if (result != VK_SUCCESS)
    {
        tb_vk_list_free(device, list);
        return NULL;
    }
    return list;
    /* coverage-on */
}

/* A list the GPU is done with, or a new one. */
static vk_list *tb_vk_list_take(vk_device *device)
{
    const uint64_t completed = tb_vk_completed(device);
    vk_list *list = NULL;
    tb_mutex_lock(&device->lists_lock);
    for (size_t i = 0; i < device->idle_count; i++)
    {
        if (device->idle[i]->submission <= completed)
        {
            list = device->idle[i];
            device->idle[i] = device->idle[device->idle_count - 1];
            device->idle_count--;
            break;
        }
    }
    tb_mutex_unlock(&device->lists_lock);
    if (list == NULL)
    {
        list = tb_vk_list_make(device);
    }
    /* coverage-off: only a driver that refuses a call it takes on every device tested reaches this
     */
    if (list == NULL)
    {
        tb_fatal("vulkan: no command list can be made; the device is out of memory or lost");
    }
    /* coverage-on */
    return list;
}

void tb_vk_release_lists(vk_device *device)
{
    for (size_t i = 0; i < device->idle_count; i++)
    {
        tb_vk_list_free(device, device->idle[i]);
    }
    tb_free(device->idle);
    device->idle = NULL;
    device->idle_count = 0;
    device->idle_capacity = 0;
}

void *tb_vk_list_begin(void *state)
{
    vk_device *const device = (vk_device *)state;
    vk_list *const list = tb_vk_list_take(device);
    (void)device->api.vkResetCommandPool(device->device, list->pool, 0);
    for (uint32_t i = 0; i < list->constant_pools; i++)
    {
        (void)device->api.vkResetDescriptorPool(device->device, list->constants[i], 0);
    }
    list->constant_pool = 0;
    list->failed = false;
    for (uint32_t slot = 0; slot < TB_RHI_CONSTANT_BUFFER_SLOTS; slot++)
    {
        list->constant_buffers[slot] = device->empty_buffer;
        list->constant_offsets[slot] = 0;
        list->constant_ranges[slot] = TB_RHI_CONSTANT_ALIGNMENT;
    }
    list->constants_dirty = true;
    VkCommandBufferBeginInfo begin = {0};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    (void)device->api.vkBeginCommandBuffer(list->buffer, &begin);
    list->stamp_count = 0;
    if (list->timestamps != VK_NULL_HANDLE)
    {
        /* Here, since a pass may hold the first timestamp and cannot reset. */
        device->api.vkCmdResetQueryPool(list->buffer, list->timestamps, 0, TB_RHI_LIST_TIMESTAMPS);
    }
    const uint32_t points[] = {VK_PIPELINE_BIND_POINT_GRAPHICS, VK_PIPELINE_BIND_POINT_COMPUTE};
    for (size_t i = 0; i < sizeof(points) / sizeof(points[0]); i++)
    {
        device->api.vkCmdBindDescriptorSets(list->buffer, points[i], device->layout,
                                            TB_SPIRV_HEAP_SET, 1, &device->heap, 0, NULL);
    }
    return list;
}

void tb_vk_list_discard(void *state, void *object)
{
    vk_device *const device = (vk_device *)state;
    vk_list *const list = (vk_list *)object;
    tb_mutex_lock(&device->lists_lock);
    if (device->idle_count == device->idle_capacity)
    {
        device->idle_capacity = device->idle_capacity == 0 ? 8u : device->idle_capacity * 2u;
        device->idle = (vk_list **)tb_realloc_array(device->idle, device->idle_capacity,
                                                    sizeof(*device->idle));
    }
    device->idle[device->idle_count++] = list;
    tb_mutex_unlock(&device->lists_lock);
}

/* ---------------------------------------------------------------------------
 * Barriers.
 * ------------------------------------------------------------------------- */

typedef struct tb_vk_scope
{
    VkFlags64 stages;
    VkFlags64 access;
} tb_vk_scope;

static tb_vk_scope tb_vk_scope_of(tb_rhi_state state)
{
    const VkFlags64 shaders = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT |
                              VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT |
                              VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    const VkFlags64 tests =
        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    switch (state)
    {
    case TB_RHI_STATE_VERTEX_INDEX:
        return TB_LITERAL(tb_vk_scope){
            VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT | VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT,
            VK_ACCESS_2_INDEX_READ_BIT | VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT};
    case TB_RHI_STATE_CONSTANT:
        return TB_LITERAL(tb_vk_scope){shaders, VK_ACCESS_2_UNIFORM_READ_BIT};
    case TB_RHI_STATE_SHADER_READ:
        return TB_LITERAL(tb_vk_scope){shaders, VK_ACCESS_2_SHADER_READ_BIT};
    case TB_RHI_STATE_STORAGE:
        return TB_LITERAL(tb_vk_scope){shaders,
                                       VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT};
    case TB_RHI_STATE_RENDER_TARGET:
        return TB_LITERAL(tb_vk_scope){VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                                       VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT |
                                           VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT};
    case TB_RHI_STATE_DEPTH_WRITE:
        return TB_LITERAL(tb_vk_scope){tests, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                                                  VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};
    case TB_RHI_STATE_DEPTH_READ:
        return TB_LITERAL(tb_vk_scope){tests | shaders,
                                       VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                                           VK_ACCESS_2_SHADER_READ_BIT};
    case TB_RHI_STATE_COPY_SOURCE:
        return TB_LITERAL(tb_vk_scope){VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                       VK_ACCESS_2_TRANSFER_READ_BIT};
    case TB_RHI_STATE_COPY_DEST:
        return TB_LITERAL(tb_vk_scope){VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                       VK_ACCESS_2_TRANSFER_WRITE_BIT};
    case TB_RHI_STATE_INDIRECT:
        return TB_LITERAL(tb_vk_scope){VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT,
                                       VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT};
    case TB_RHI_STATE_PRESENT:
        /* A swap chain's images are copied from when it presents. */
        return TB_LITERAL(tb_vk_scope){VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                       VK_ACCESS_2_TRANSFER_READ_BIT};
    case TB_RHI_STATE_GEOMETRY:
        return TB_LITERAL(tb_vk_scope){VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT |
                                           VK_PIPELINE_STAGE_2_VERTEX_ATTRIBUTE_INPUT_BIT | shaders,
                                       VK_ACCESS_2_INDEX_READ_BIT |
                                           VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT |
                                           VK_ACCESS_2_SHADER_READ_BIT};
    case TB_RHI_STATE_COMMON:
    default:
        return TB_LITERAL(tb_vk_scope){VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                                       VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT};
    }
}

/* The same on a device that traces rays, whose builds read geometry and instances as
 * shaders read buffers, and write their scratch. */
static tb_vk_scope tb_vk_scope_with_rays(tb_rhi_state state)
{
    tb_vk_scope scope = tb_vk_scope_of(state);
    if (state == TB_RHI_STATE_SHADER_READ || state == TB_RHI_STATE_GEOMETRY ||
        state == TB_RHI_STATE_STORAGE)
    {
        scope.stages |= VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
    }
    if (state == TB_RHI_STATE_STORAGE)
    {
        scope.access |= VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR |
                        VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
    }
    return scope;
}

/* Every image is in the general layout, so a barrier is a memory dependency
 * of what the states before and after name, one for the whole batch. */
void tb_vk_cmd_barriers(void *object, const tb_rhi_barrier_ref *barriers, size_t count)
{
    vk_list *const list = (vk_list *)object;
    VkMemoryBarrier2 barrier = {0};
    barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    for (size_t i = 0; i < count; i++)
    {
        if (barriers[i].before == barriers[i].after && barriers[i].after != TB_RHI_STATE_STORAGE)
        {
            continue;
        }
        const tb_vk_scope before = list->device->rays ? tb_vk_scope_with_rays(barriers[i].before)
                                                      : tb_vk_scope_of(barriers[i].before);
        const tb_vk_scope after = list->device->rays ? tb_vk_scope_with_rays(barriers[i].after)
                                                     : tb_vk_scope_of(barriers[i].after);
        barrier.srcStageMask |= before.stages;
        barrier.srcAccessMask |= before.access;
        barrier.dstStageMask |= after.stages;
        barrier.dstAccessMask |= after.access;
    }
    if (barrier.srcStageMask == 0)
    {
        return;
    }
    VkDependencyInfo dependency = {0};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &barrier;
    list->device->api.vkCmdPipelineBarrier2(list->buffer, &dependency);
}

/* ---------------------------------------------------------------------------
 * Passes.
 * ------------------------------------------------------------------------- */

static uint32_t tb_vk_load(tb_rhi_load load)
{
    if (load == TB_RHI_LOAD_CLEAR)
    {
        return VK_ATTACHMENT_LOAD_OP_CLEAR;
    }
    return load == TB_RHI_LOAD_KEEP ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
}

void tb_vk_cmd_begin_pass(void *object, const tb_rhi_pass_ref *pass)
{
    vk_list *const list = (vk_list *)object;
    vk_device *const device = list->device;
    VkRenderingAttachmentInfo colors[TB_RHI_COLOR_TARGETS] = TB_ZERO;
    for (uint32_t i = 0; i < pass->color_count; i++)
    {
        vk_texture *const texture = (vk_texture *)pass->color_textures[i].object;
        colors[i].sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        colors[i].imageView =
            tb_vk_target_view(device, texture, pass->colors[i].mip, pass->colors[i].layer);
        colors[i].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
        colors[i].loadOp = tb_vk_load(pass->colors[i].load);
        colors[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        memcpy(colors[i].clearValue.color.float32, pass->colors[i].clear,
               sizeof(colors[i].clearValue.color.float32));
    }
    VkRenderingAttachmentInfo depth = {0};
    vk_texture *const depth_texture = (vk_texture *)pass->depth_texture.object;
    if (depth_texture != NULL)
    {
        depth.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        depth.imageView = tb_vk_target_view(device, depth_texture, 0, 0);
        depth.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
        depth.loadOp = tb_vk_load(pass->depth.load);
        depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        depth.clearValue.depthStencil.depth = pass->depth.clear;
        depth.clearValue.depthStencil.stencil = pass->depth.stencil_clear;
    }
    const bool stencil =
        depth_texture != NULL && (depth_texture->aspect & VK_IMAGE_ASPECT_STENCIL_BIT) != 0;
    VkRenderingInfo info = {0};
    info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    info.renderArea.extent = TB_LITERAL(VkExtent2D){pass->width, pass->height};
    info.layerCount = 1;
    info.colorAttachmentCount = pass->color_count;
    info.pColorAttachments = colors;
    info.pDepthAttachment = depth_texture != NULL ? &depth : NULL;
    info.pStencilAttachment = stencil ? &depth : NULL;
    device->api.vkCmdBeginRendering(list->buffer, &info);
    tb_vk_cmd_viewport(list, 0.0f, 0.0f, (float)pass->width, (float)pass->height, 0.0f, 1.0f);
    tb_vk_cmd_scissor(list, TB_LITERAL(tb_rhi_rect){0, 0, pass->width, pass->height});
}

void tb_vk_cmd_end_pass(void *object)
{
    vk_list *const list = (vk_list *)object;
    list->device->api.vkCmdEndRendering(list->buffer);
}

/* D3D's viewport runs down from the target's top; Vulkan's clip space runs
 * up the other way. A viewport of negative height, from the bottom, draws
 * what D3D draws where D3D draws it. */
void tb_vk_cmd_viewport(void *object, float x, float y, float width, float height, float near_depth,
                        float far_depth)
{
    vk_list *const list = (vk_list *)object;
    const VkViewport viewport = {x, y + height, width, -height, near_depth, far_depth};
    list->device->api.vkCmdSetViewport(list->buffer, 0, 1, &viewport);
}

void tb_vk_cmd_scissor(void *object, tb_rhi_rect rect)
{
    vk_list *const list = (vk_list *)object;
    const int32_t x = rect.x < 0 ? 0 : rect.x;
    const int32_t y = rect.y < 0 ? 0 : rect.y;
    const uint32_t cut_x = (uint32_t)(x - rect.x);
    const uint32_t cut_y = (uint32_t)(y - rect.y);
    const VkRect2D scissor = {{x, y},
                              {rect.width > cut_x ? rect.width - cut_x : 0u,
                               rect.height > cut_y ? rect.height - cut_y : 0u}};
    list->device->api.vkCmdSetScissor(list->buffer, 0, 1, &scissor);
}

/* ---------------------------------------------------------------------------
 * Drawing.
 * ------------------------------------------------------------------------- */

void tb_vk_cmd_pipeline(void *object, void *pipeline, bool compute)
{
    vk_list *const list = (vk_list *)object;
    const vk_pipeline *const vk = (const vk_pipeline *)pipeline;
    list->device->api.vkCmdBindPipeline(
        list->buffer, compute ? VK_PIPELINE_BIND_POINT_COMPUTE : VK_PIPELINE_BIND_POINT_GRAPHICS,
        vk->pipeline);
}

void tb_vk_cmd_push_constants(void *object, const void *data, size_t size)
{
    vk_list *const list = (vk_list *)object;
    list->device->api.vkCmdPushConstants(list->buffer, list->device->layout, VK_SHADER_STAGE_ALL, 0,
                                         (uint32_t)size, data);
}

void tb_vk_cmd_constant_buffer(void *object, uint32_t slot, void *buffer, uint64_t offset)
{
    vk_list *const list = (vk_list *)object;
    const vk_buffer *const vk = (const vk_buffer *)buffer;
    const VkDeviceSize most = list->device->properties.limits.maxUniformBufferRange;
    const VkDeviceSize left = vk->size - offset;
    list->constant_buffers[slot] = vk->buffer;
    list->constant_offsets[slot] = offset;
    list->constant_ranges[slot] = left < most ? left : most;
    list->constants_dirty = true;
}

/* Bind the constant buffers as they are now, in a set of the list's own,
 * before a draw or a dispatch reads them. */
static void tb_vk_bind_constants(vk_list *list)
{
    vk_device *const device = list->device;
    if (!list->constants_dirty)
    {
        return;
    }
    VkDescriptorSet set = VK_NULL_HANDLE;
    VkDescriptorSetAllocateInfo allocate = {0};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &device->constant_layout;
    VkResult result = VK_ERROR_OUT_OF_DEVICE_MEMORY;
    while (list->constant_pool < list->constant_pools)
    {
        allocate.descriptorPool = list->constants[list->constant_pool];
        result = device->api.vkAllocateDescriptorSets(device->device, &allocate, &set);
        if (result == VK_SUCCESS)
        {
            break;
        }
        list->constant_pool++;
        if (list->constant_pool == list->constant_pools &&
            tb_vk_add_pool(device, list) != VK_SUCCESS)
        {
            break;
        }
    }
    /* coverage-off: only a device out of memory refuses memory, which no test provokes */
    if (result != VK_SUCCESS)
    {
        list->failed = true;
        return;
    }
    /* coverage-on */
    VkDescriptorBufferInfo buffers[TB_RHI_CONSTANT_BUFFER_SLOTS] = TB_ZERO;
    VkWriteDescriptorSet writes[TB_RHI_CONSTANT_BUFFER_SLOTS] = TB_ZERO;
    for (uint32_t slot = 0; slot < TB_RHI_CONSTANT_BUFFER_SLOTS; slot++)
    {
        buffers[slot] = TB_LITERAL(VkDescriptorBufferInfo){list->constant_buffers[slot],
                                                           list->constant_offsets[slot],
                                                           list->constant_ranges[slot]};
        writes[slot].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[slot].dstSet = set;
        writes[slot].dstBinding = slot;
        writes[slot].descriptorCount = 1;
        writes[slot].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        writes[slot].pBufferInfo = &buffers[slot];
    }
    device->api.vkUpdateDescriptorSets(device->device, TB_RHI_CONSTANT_BUFFER_SLOTS, writes, 0,
                                       NULL);
    const uint32_t points[] = {VK_PIPELINE_BIND_POINT_GRAPHICS, VK_PIPELINE_BIND_POINT_COMPUTE};
    for (size_t i = 0; i < sizeof(points) / sizeof(points[0]); i++)
    {
        device->api.vkCmdBindDescriptorSets(list->buffer, points[i], device->layout,
                                            TB_SPIRV_CONSTANT_SET, 1, &set, 0, NULL);
    }
    list->constants_dirty = false;
}

void tb_vk_cmd_vertex_buffer(void *object, uint32_t slot, void *buffer, uint64_t offset,
                             uint64_t size, uint32_t stride)
{
    (void)size;
    (void)stride;
    vk_list *const list = (vk_list *)object;
    const vk_buffer *const vk = (const vk_buffer *)buffer;
    const VkDeviceSize at = offset;
    list->device->api.vkCmdBindVertexBuffers(list->buffer, slot, 1, &vk->buffer, &at);
}

void tb_vk_cmd_index_buffer(void *object, void *buffer, uint64_t offset, uint64_t size,
                            tb_rhi_format format)
{
    (void)size;
    vk_list *const list = (vk_list *)object;
    const vk_buffer *const vk = (const vk_buffer *)buffer;
    list->device->api.vkCmdBindIndexBuffer(list->buffer, vk->buffer, offset,
                                           format == TB_RHI_FORMAT_R16_UINT ? VK_INDEX_TYPE_UINT16
                                                                            : VK_INDEX_TYPE_UINT32);
}

void tb_vk_cmd_draw(void *object, uint32_t vertices, uint32_t instances, uint32_t first_vertex,
                    uint32_t first_instance)
{
    vk_list *const list = (vk_list *)object;
    tb_vk_bind_constants(list);
    list->device->api.vkCmdDraw(list->buffer, vertices, instances, first_vertex, first_instance);
}

void tb_vk_cmd_draw_indexed(void *object, uint32_t indices, uint32_t instances,
                            uint32_t first_index, int32_t vertex_offset, uint32_t first_instance)
{
    vk_list *const list = (vk_list *)object;
    tb_vk_bind_constants(list);
    list->device->api.vkCmdDrawIndexed(list->buffer, indices, instances, first_index, vertex_offset,
                                       first_instance);
}

void tb_vk_cmd_dispatch(void *object, uint32_t x, uint32_t y, uint32_t z)
{
    vk_list *const list = (vk_list *)object;
    tb_vk_bind_constants(list);
    list->device->api.vkCmdDispatch(list->buffer, x, y, z);
}

/* ---------------------------------------------------------------------------
 * Copies and markers.
 * ------------------------------------------------------------------------- */

void tb_vk_cmd_copy_buffer(void *object, void *dest, uint64_t dest_offset, void *source,
                           uint64_t source_offset, uint64_t size)
{
    vk_list *const list = (vk_list *)object;
    const VkBufferCopy region = {source_offset, dest_offset, size};
    list->device->api.vkCmdCopyBuffer(list->buffer, ((const vk_buffer *)source)->buffer,
                                      ((const vk_buffer *)dest)->buffer, 1, &region);
}

/* The region of a copy between a buffer and a texture's image. */
static VkBufferImageCopy tb_vk_copy_region(const tb_rhi_texture_copy_ref *copy)
{
    const vk_texture *const texture = (const vk_texture *)copy->texture.object;
    const uint32_t texel = tb_rhi_format_size(copy->texture.desc->format);
    VkBufferImageCopy region = {0};
    region.bufferOffset = copy->offset;
    region.bufferRowLength =
        texel == 0 ? 0u
                   : copy->row_pitch / texel * tb_rhi_format_block_side(copy->texture.desc->format);
    region.imageSubresource.aspectMask = texture->aspect & ~(VkFlags)VK_IMAGE_ASPECT_STENCIL_BIT;
    region.imageSubresource.mipLevel = copy->mip;
    region.imageSubresource.baseArrayLayer = copy->layer;
    region.imageSubresource.layerCount = 1;
    region.imageOffset = TB_LITERAL(VkOffset3D){copy->region.x, copy->region.y, 0};
    region.imageExtent = TB_LITERAL(VkExtent3D){copy->region.width, copy->region.height, 1};
    return region;
}

void tb_vk_cmd_copy_buffer_to_texture(void *object, const tb_rhi_texture_copy_ref *copy)
{
    vk_list *const list = (vk_list *)object;
    const VkBufferImageCopy region = tb_vk_copy_region(copy);
    list->device->api.vkCmdCopyBufferToImage(
        list->buffer, ((const vk_buffer *)copy->buffer)->buffer,
        ((const vk_texture *)copy->texture.object)->image, VK_IMAGE_LAYOUT_GENERAL, 1, &region);
}

void tb_vk_cmd_copy_texture_to_buffer(void *object, const tb_rhi_texture_copy_ref *copy)
{
    vk_list *const list = (vk_list *)object;
    const VkBufferImageCopy region = tb_vk_copy_region(copy);
    list->device->api.vkCmdCopyImageToBuffer(
        list->buffer, ((const vk_texture *)copy->texture.object)->image, VK_IMAGE_LAYOUT_GENERAL,
        ((const vk_buffer *)copy->buffer)->buffer, 1, &region);
}

void tb_vk_cmd_timestamp(void *object, void *dest, uint64_t dest_offset)
{
    vk_list *const list = (vk_list *)object;
    list->device->api.vkCmdWriteTimestamp2(list->buffer, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                                           list->timestamps, list->stamp_count);
    list->stamped[list->stamp_count].dest = ((const vk_buffer *)dest)->buffer;
    list->stamped[list->stamp_count].offset = dest_offset;
    list->stamp_count++;
}

/* Together where they lie together. */
void tb_vk_resolve_timestamps(const vk_list *list)
{
    uint32_t first = 0;
    while (first < list->stamp_count)
    {
        uint32_t count = 1;
        while (first + count < list->stamp_count &&
               list->stamped[first + count].dest == list->stamped[first].dest &&
               list->stamped[first + count].offset ==
                   list->stamped[first].offset + count * sizeof(uint64_t))
        {
            count++;
        }
        list->device->api.vkCmdCopyQueryPoolResults(
            list->buffer, list->timestamps, first, count, list->stamped[first].dest,
            list->stamped[first].offset, sizeof(uint64_t),
            VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
        first += count;
    }
}

void tb_vk_cmd_begin_marker(void *object, const char *name)
{
    vk_list *const list = (vk_list *)object;
    if (list->device->api.vkCmdBeginDebugUtilsLabelEXT == NULL || !list->device->debug_utils)
    {
        return;
    }
    VkDebugUtilsLabelEXT label = {0};
    label.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT;
    label.pLabelName = name;
    list->device->api.vkCmdBeginDebugUtilsLabelEXT(list->buffer, &label);
}

void tb_vk_cmd_end_marker(void *object)
{
    vk_list *const list = (vk_list *)object;
    if (list->device->api.vkCmdEndDebugUtilsLabelEXT == NULL || !list->device->debug_utils)
    {
        return;
    }
    list->device->api.vkCmdEndDebugUtilsLabelEXT(list->buffer);
}
