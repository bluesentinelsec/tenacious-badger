/* The Vulkan backend's acceleration structures, by VK_KHR_acceleration_structure
 * and VK_KHR_ray_query, on a device that has both. Each is a range of a buffer of
 * its own; builds and what reads them are ordered by memory barriers. */
#include "vk_internal.h"

#include "badger/assert.h"
#include "badger/memory.h"

#include <string.h>

TB_STATIC_ASSERT(sizeof(VkAccelerationStructureInstanceKHR) <= TB_RHI_RAY_INSTANCE_BYTES,
                 "an instance as Vulkan reads it");

typedef struct vk_acceleration
{
    VkBuffer buffer;
    vk_allocation memory;
    VkAccelerationStructureKHR structure;
    VkDeviceAddress address;
} vk_acceleration;

/* What a build of a structure is described by; `geometries` and `triangles` are what
 * `info` points to and how many primitives each holds. */
typedef struct vk_ray_inputs
{
    VkAccelerationStructureGeometryKHR geometries[TB_RHI_RAY_MAX_GEOMETRIES];
    uint32_t primitives[TB_RHI_RAY_MAX_GEOMETRIES];
    VkAccelerationStructureBuildGeometryInfoKHR info;
} vk_ray_inputs;

static VkDeviceAddress tb_vk_buffer_address(const vk_device *device, VkBuffer buffer)
{
    VkBufferDeviceAddressInfo info = {0};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
    info.buffer = buffer;
    return device->api.vkGetBufferDeviceAddress(device->device, &info);
}

/* Where a buffer is on the GPU; 0 for none, as when a size is asked. */
static VkDeviceAddress tb_vk_address_of(const vk_device *device, const void *object)
{
    const vk_buffer *const buffer = (const vk_buffer *)object;

    return buffer == NULL ? 0 : tb_vk_buffer_address(device, buffer->buffer);
}

static void tb_vk_ray_triangles(const vk_device *device, const tb_rhi_ray_geometry_ref *ref,
                                VkAccelerationStructureGeometryKHR *geometry)
{
    const tb_rhi_ray_geometry *const from = ref->geometry;
    VkAccelerationStructureGeometryTrianglesDataKHR *const to = &geometry->geometry.triangles;

    geometry->sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
    geometry->geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
    geometry->flags = from->opaque ? VK_GEOMETRY_OPAQUE_BIT_KHR : 0u;
    to->sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
    to->vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
    to->vertexData.deviceAddress = tb_vk_address_of(device, ref->vertices) + from->vertex_offset;
    to->vertexStride = from->vertex_stride;
    to->maxVertex = from->vertex_count == 0 ? 0u : from->vertex_count - 1u;
    to->indexType =
        from->index_format == TB_RHI_FORMAT_R16_UINT ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32;
    to->indexData.deviceAddress = tb_vk_address_of(device, ref->indices) + from->index_offset;
}

static void tb_vk_ray_describe(const vk_device *device, const tb_rhi_acceleration_ref *ref,
                               vk_ray_inputs *inputs)
{
    VkAccelerationStructureBuildGeometryInfoKHR *const info = &inputs->info;

    *inputs = TB_LITERAL(vk_ray_inputs) TB_ZERO;
    info->sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
    info->flags = (ref->flags & TB_RHI_ACCELERATION_DYNAMIC) != 0
                      ? VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR
                      : VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
    if ((ref->flags & TB_RHI_ACCELERATION_UPDATABLE) != 0)
    {
        info->flags |= VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR;
    }
    info->pGeometries = inputs->geometries;
    if (ref->top)
    {
        VkAccelerationStructureGeometryKHR *const scene = &inputs->geometries[0];
        scene->sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
        scene->geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
        scene->geometry.instances.sType =
            VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
        scene->geometry.instances.data.deviceAddress =
            tb_vk_address_of(device, ref->instances) + ref->instance_offset;
        inputs->primitives[0] = ref->instance_count;
        info->type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
        info->geometryCount = 1;
        return;
    }
    info->type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
    info->geometryCount = ref->geometry_count;
    for (uint32_t index = 0; index < ref->geometry_count; index++)
    {
        tb_vk_ray_triangles(device, &ref->geometries[index], &inputs->geometries[index]);
        inputs->primitives[index] = ref->geometries[index].geometry->index_count / 3u;
    }
}

static void tb_vk_acceleration_sizes(void *state, const tb_rhi_acceleration_ref *ref,
                                     tb_rhi_ray_sizes *sizes)
{
    const vk_device *const device = (const vk_device *)state;
    vk_ray_inputs inputs = TB_ZERO;
    VkAccelerationStructureBuildSizesInfoKHR found = {0};

    tb_vk_ray_describe(device, ref, &inputs);
    found.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
    device->api.vkGetAccelerationStructureBuildSizesKHR(
        device->device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &inputs.info,
        inputs.primitives, &found);
    sizes->bytes = found.accelerationStructureSize;
    sizes->build_scratch = found.buildScratchSize;
    sizes->update_scratch =
        (ref->flags & TB_RHI_ACCELERATION_UPDATABLE) != 0 ? found.updateScratchSize : 0;
}

static void tb_vk_acceleration_destroy(void *state, void *object)
{
    vk_device *const device = (vk_device *)state;
    vk_acceleration *const acceleration = (vk_acceleration *)object;

    if (acceleration->structure != VK_NULL_HANDLE)
    {
        device->api.vkDestroyAccelerationStructureKHR(device->device, acceleration->structure,
                                                      NULL);
    }
    if (acceleration->buffer != VK_NULL_HANDLE)
    {
        device->api.vkDestroyBuffer(device->device, acceleration->buffer, NULL);
    }
    tb_vk_memory_free(device, &acceleration->memory);
    tb_free(acceleration);
}

/* The buffer a structure is a range of, bound to memory of its own. */
static tb_rhi_result tb_vk_acceleration_store(vk_device *device, VkDeviceSize bytes,
                                              vk_acceleration *made, tb_rhi_error *error)
{
    VkBufferCreateInfo info = {0};
    VkMemoryRequirements requirements = {0};

    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = bytes;
    info.usage = VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR |
                 VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    VkResult result = device->api.vkCreateBuffer(device->device, &info, NULL, &made->buffer);
    /* coverage-off: only a device out of memory refuses memory, which no test provokes */
    if (result != VK_SUCCESS)
    {
        return tb_vk_fail(error, result, "an acceleration structure's buffer");
    }
    /* coverage-on */
    device->api.vkGetBufferMemoryRequirements(device->device, made->buffer, &requirements);
    const tb_rhi_result allocated =
        tb_vk_memory_allocate(device, &requirements, TB_RHI_MEMORY_GPU, true, &made->memory, error);
    /* coverage-off: only a device out of memory refuses memory, which no test provokes */
    if (allocated != TB_RHI_OK)
    {
        return allocated;
    }
    /* coverage-on */
    result = device->api.vkBindBufferMemory(device->device, made->buffer, made->memory.memory,
                                            made->memory.offset);
    return result == VK_SUCCESS ? TB_RHI_OK : tb_vk_fail(error, result, "vkBindBufferMemory");
}

static tb_rhi_result tb_vk_acceleration_create(void *state, const tb_rhi_acceleration_kept *kept,
                                               const char *name, tb_rhi_indices indices,
                                               void **object, tb_rhi_error *error)
{
    vk_device *const device = (vk_device *)state;
    vk_acceleration *const made = TB_NEW(vk_acceleration);
    VkAccelerationStructureCreateInfoKHR info = {0};
    VkAccelerationStructureDeviceAddressInfoKHR where = {0};

    const tb_rhi_result stored = tb_vk_acceleration_store(device, kept->bytes, made, error);
    /* coverage-off: only a device out of memory refuses memory, which no test provokes */
    if (stored != TB_RHI_OK)
    {
        tb_vk_acceleration_destroy(device, made);
        return stored;
    }
    /* coverage-on */
    info.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR;
    info.buffer = made->buffer;
    info.size = kept->bytes;
    info.type = kept->max_instances != 0 ? VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR
                                         : VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
    const VkResult result =
        device->api.vkCreateAccelerationStructureKHR(device->device, &info, NULL, &made->structure);
    /* coverage-off: only a device out of memory refuses one, which no test provokes */
    if (result != VK_SUCCESS)
    {
        tb_vk_acceleration_destroy(device, made);
        return tb_vk_fail(error, result, "an acceleration structure");
    }
    /* coverage-on */
    where.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR;
    where.accelerationStructure = made->structure;
    made->address = device->api.vkGetAccelerationStructureDeviceAddressKHR(device->device, &where);
    tb_vk_name(device, VK_OBJECT_TYPE_ACCELERATION_STRUCTURE_KHR, made->structure, name);
    if (indices.read != TB_RHI_NO_INDEX)
    {
        VkWriteDescriptorSetAccelerationStructureKHR written = {0};
        written.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR;
        written.accelerationStructureCount = 1;
        written.pAccelerationStructures = &made->structure;
        tb_vk_heap_write_acceleration(device, indices.read, &written);
    }
    *object = made;
    return TB_RHI_OK;
}

static void tb_vk_ray_instance(void *state, const tb_rhi_ray_instance *instance, const void *bottom,
                               uint8_t *bytes)
{
    VkAccelerationStructureInstanceKHR written = TB_ZERO;
    uint32_t flags = 0;

    (void)state;
    flags |= instance->two_sided ? VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR : 0u;
    /* The API sees a triangle in left-handed coordinates, where it is wound the other way. */
    flags |= !instance->counter_clockwise
                 ? VK_GEOMETRY_INSTANCE_TRIANGLE_FRONT_COUNTERCLOCKWISE_BIT_KHR
                 : 0u;
    flags |= instance->cut_out ? VK_GEOMETRY_INSTANCE_FORCE_NO_OPAQUE_BIT_KHR : 0u;
    memcpy(written.transform, instance->transform, sizeof(written.transform));
    written.id_and_mask = (instance->id & TB_RHI_RAY_MAX_ID) | ((uint32_t)instance->mask << 24);
    written.offset_and_flags = flags << 24;
    written.accelerationStructureReference = ((const vk_acceleration *)bottom)->address;
    memcpy(bytes, &written, sizeof(written));
}

static void tb_vk_cmd_build(void *object, const tb_rhi_acceleration_ref *ref, void *target,
                            void *scratch, uint64_t scratch_offset, bool update)
{
    const vk_list *const list = (const vk_list *)object;
    const vk_acceleration *const acceleration = (const vk_acceleration *)target;
    vk_ray_inputs inputs = TB_ZERO;
    VkAccelerationStructureBuildRangeInfoKHR ranges[TB_RHI_RAY_MAX_GEOMETRIES] = TB_ZERO;
    const VkAccelerationStructureBuildRangeInfoKHR *const range = ranges;

    tb_vk_ray_describe(list->device, ref, &inputs);
    for (uint32_t index = 0; index < inputs.info.geometryCount; index++)
    {
        ranges[index].primitiveCount = inputs.primitives[index];
    }
    inputs.info.mode = update ? VK_BUILD_ACCELERATION_STRUCTURE_MODE_UPDATE_KHR
                              : VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    inputs.info.srcAccelerationStructure = update ? acceleration->structure : VK_NULL_HANDLE;
    inputs.info.dstAccelerationStructure = acceleration->structure;
    inputs.info.scratchData.deviceAddress =
        tb_vk_address_of(list->device, scratch) + scratch_offset;
    list->device->api.vkCmdBuildAccelerationStructuresKHR(list->buffer, 1, &inputs.info, &range);
}

static void tb_vk_cmd_ray_barrier(void *object)
{
    const vk_list *const list = (const vk_list *)object;
    VkMemoryBarrier2 barrier = {0};
    VkDependencyInfo dependency = {0};

    /* Every write of a build before is over, its scratch's too, for builds and shaders. */
    barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
    barrier.srcAccessMask = VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR |
                            VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR |
                           VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT |
                           VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT |
                           VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    barrier.dstAccessMask = barrier.srcAccessMask;
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &barrier;
    list->device->api.vkCmdPipelineBarrier2(list->buffer, &dependency);
}

const tb_rhi_ray_table tb_vk_rays = {.instance_bytes = sizeof(VkAccelerationStructureInstanceKHR),
                                     .sizes = tb_vk_acceleration_sizes,
                                     .create = tb_vk_acceleration_create,
                                     .destroy = tb_vk_acceleration_destroy,
                                     .instance = tb_vk_ray_instance,
                                     .cmd_build = tb_vk_cmd_build,
                                     .cmd_barrier = tb_vk_cmd_ray_barrier};
