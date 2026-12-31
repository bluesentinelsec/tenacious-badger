/* The Vulkan backend's memory: blocks of device memory of each type, from
 * which buffers and images take ranges, first fit, their free ranges
 * merged as they return. Buffers and images never share a block, so that
 * no linear resource is within bufferImageGranularity of an optimal one.
 * A request as large as half a block has memory of its own. Host-visible
 * blocks stay mapped while they live. Drivers limit how many allocations
 * live at once, often to 4096; blocks keep the backend far below that. */
#include "vk_internal.h"

#include "badger/assert.h"
#include "badger/memory.h"

/* Bytes of a block of each memory type. */
#define TB_VK_BLOCK_SIZE ((VkDeviceSize)64u << 20)

typedef struct vk_range
{
    VkDeviceSize offset;
    VkDeviceSize size;
} vk_range;

struct vk_block
{
    vk_block *next;
    VkDeviceMemory memory;
    VkDeviceSize size;
    uint8_t *mapped;
    uint32_t type;
    bool linear;
    vk_range *gaps; /* Sorted by offset, none touching another. */
    size_t gap_count;
    size_t gap_capacity;
    size_t used; /* Allocations taken from it. */
};

/* The memory type a kind of memory takes among those a resource allows:
 * the first with every property wanted, then the first with those needed. */
static uint32_t tb_vk_memory_type(const vk_device *device, uint32_t allowed, tb_rhi_memory where)
{
    VkFlags wanted = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    VkFlags needed = 0;
    if (where == TB_RHI_MEMORY_UPLOAD)
    {
        wanted = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        needed = wanted;
    }
    else if (where == TB_RHI_MEMORY_READBACK)
    {
        wanted = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT |
                 VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
        needed = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    }
    const VkPhysicalDeviceMemoryProperties *const properties = &device->memory_properties;
    for (uint32_t pass = 0; pass < 2; pass++)
    {
        const VkFlags required = pass == 0 ? wanted : needed;
        for (uint32_t i = 0; i < properties->memoryTypeCount; i++)
        {
            const VkFlags flags = properties->memoryTypes[i].propertyFlags;
            if ((allowed & (1u << i)) != 0 && (flags & required) == required)
            {
                return i;
            }
        }
    }
    return UINT32_MAX;
}

static VkDeviceSize tb_vk_align(VkDeviceSize value, VkDeviceSize alignment)
{
    return alignment <= 1 ? value : (value + alignment - 1) / alignment * alignment;
}

static void tb_vk_gap_insert(vk_block *block, size_t at, vk_range range)
{
    if (block->gap_count == block->gap_capacity)
    {
        block->gap_capacity = block->gap_capacity == 0 ? 8u : block->gap_capacity * 2u;
        block->gaps =
            (vk_range *)tb_realloc_array(block->gaps, block->gap_capacity, sizeof(vk_range));
    }
    for (size_t i = block->gap_count; i > at; i--)
    {
        block->gaps[i] = block->gaps[i - 1];
    }
    block->gaps[at] = range;
    block->gap_count++;
}

static void tb_vk_gap_remove(vk_block *block, size_t at)
{
    for (size_t i = at; i + 1 < block->gap_count; i++)
    {
        block->gaps[i] = block->gaps[i + 1];
    }
    block->gap_count--;
}

/* Take an aligned range from a block's free ranges; false when none fits. */
static bool tb_vk_block_take(vk_block *block, VkDeviceSize size, VkDeviceSize alignment,
                             VkDeviceSize *offset)
{
    for (size_t i = 0; i < block->gap_count; i++)
    {
        const vk_range range = block->gaps[i];
        const VkDeviceSize start = tb_vk_align(range.offset, alignment);
        if (start < range.offset || start - range.offset > range.size ||
            range.size - (start - range.offset) < size)
        {
            continue;
        }
        const vk_range before = {range.offset, start - range.offset};
        const vk_range after = {start + size, range.offset + range.size - (start + size)};
        tb_vk_gap_remove(block, i);
        if (after.size > 0)
        {
            tb_vk_gap_insert(block, i, after);
        }
        if (before.size > 0)
        {
            tb_vk_gap_insert(block, i, before);
        }
        *offset = start;
        block->used++;
        return true;
    }
    return false;
}

/* Return a range to a block's free ranges, merged with its neighbours. */
static void tb_vk_block_give(vk_block *block, VkDeviceSize offset, VkDeviceSize size)
{
    size_t at = 0;
    while (at < block->gap_count && block->gaps[at].offset < offset)
    {
        at++;
    }
    tb_vk_gap_insert(block, at, TB_LITERAL(vk_range){offset, size});
    if (at + 1 < block->gap_count &&
        block->gaps[at].offset + block->gaps[at].size == block->gaps[at + 1].offset)
    {
        block->gaps[at].size += block->gaps[at + 1].size;
        tb_vk_gap_remove(block, at + 1);
    }
    if (at > 0 && block->gaps[at - 1].offset + block->gaps[at - 1].size == block->gaps[at].offset)
    {
        block->gaps[at - 1].size += block->gaps[at].size;
        tb_vk_gap_remove(block, at);
    }
    TB_ASSERT(block->used > 0);
    block->used--;
}

static bool tb_vk_host_visible(const vk_device *device, uint32_t type)
{
    return (device->memory_properties.memoryTypes[type].propertyFlags &
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) != 0;
}

/* Device memory of a type, mapped where the host sees it; `linear` for buffers. */
static VkResult tb_vk_memory_raw(vk_device *device, uint32_t type, VkDeviceSize size, bool linear,
                                 VkDeviceMemory *memory, uint8_t **mapped)
{
    VkMemoryAllocateFlagsInfo addressed = {0};
    addressed.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO;
    addressed.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
    VkMemoryAllocateInfo info = {0};
    info.pNext = linear && device->rays ? &addressed : NULL;
    info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    info.allocationSize = size;
    info.memoryTypeIndex = type;
    VkResult result = device->api.vkAllocateMemory(device->device, &info, NULL, memory);
    *mapped = NULL;
    if (result == VK_SUCCESS && tb_vk_host_visible(device, type))
    {
        void *address = NULL;
        result = device->api.vkMapMemory(device->device, *memory, 0, VK_WHOLE_SIZE, 0, &address);
        /* coverage-off: only a driver that refuses a call it takes on every device tested reaches
         * this */
        if (result != VK_SUCCESS)
        {
            device->api.vkFreeMemory(device->device, *memory, NULL);
            *memory = VK_NULL_HANDLE;
        }
        /* coverage-on */
        *mapped = (uint8_t *)address;
    }
    return result;
}

tb_rhi_result tb_vk_memory_allocate(vk_device *device, const VkMemoryRequirements *requirements,
                                    tb_rhi_memory where, bool linear, vk_allocation *allocation,
                                    tb_rhi_error *error)
{
    *allocation = TB_LITERAL(vk_allocation){0};
    const uint32_t type = tb_vk_memory_type(device, requirements->memoryTypeBits, where);
    /* coverage-off: Vulkan requires a memory type of each kind the backend asks for */
    if (type == UINT32_MAX)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                           "no Vulkan memory type suits a resource of this kind");
    }
    /* coverage-on */
    vk_memory *const memory = &device->memory;
    const VkDeviceSize block_size = memory->block_size != 0 ? memory->block_size : TB_VK_BLOCK_SIZE;
    /* Buffers and images keep to blocks of their own, so the granularity
     * between them never applies within a block. */
    const VkDeviceSize alignment = requirements->alignment == 0 ? 1u : requirements->alignment;
    if (requirements->size >= block_size / 2u)
    {
        const VkResult result = tb_vk_memory_raw(device, type, requirements->size, linear,
                                                 &allocation->memory, &allocation->mapped);
        /* coverage-off: only a device out of memory refuses memory, which no test provokes */
        if (result != VK_SUCCESS)
        {
            return tb_vk_fail(error, result, "vkAllocateMemory");
        }
        allocation->size = requirements->size;
        /* coverage-on */
        return TB_RHI_OK;
    }
    tb_mutex_lock(&memory->lock);
    VkDeviceSize offset = 0;
    vk_block *found = NULL;
    for (vk_block *block = memory->blocks; block != NULL && found == NULL; block = block->next)
    {
        if (block->type == type && block->linear == linear &&
            tb_vk_block_take(block, requirements->size, alignment, &offset))
        {
            found = block;
        }
    }
    if (found == NULL)
    {
        vk_block *const block = (vk_block *)tb_calloc(1, sizeof(*block));
        const VkResult result =
            tb_vk_memory_raw(device, type, block_size, linear, &block->memory, &block->mapped);
        /* coverage-off: only a device out of memory refuses memory, which no test provokes */
        if (result != VK_SUCCESS)
        {
            tb_mutex_unlock(&memory->lock);
            tb_free(block);
            return tb_vk_fail(error, result, "vkAllocateMemory");
        }
        /* coverage-on */
        block->size = block_size;
        block->type = type;
        block->linear = linear;
        tb_vk_gap_insert(block, 0, TB_LITERAL(vk_range){0, block_size});
        block->next = memory->blocks;
        memory->blocks = block;
        const bool taken = tb_vk_block_take(block, requirements->size, alignment, &offset);
        TB_ASSERT(taken);
        (void)taken;
        found = block;
    }
    tb_mutex_unlock(&memory->lock);
    allocation->block = found;
    allocation->memory = found->memory;
    allocation->offset = offset;
    allocation->size = requirements->size;
    allocation->mapped = found->mapped != NULL ? found->mapped + offset : NULL;
    return TB_RHI_OK;
}

void tb_vk_memory_free(vk_device *device, vk_allocation *allocation)
{
    if (allocation->memory == VK_NULL_HANDLE)
    {
        return;
    }
    if (allocation->block == NULL)
    {
        device->api.vkFreeMemory(device->device, allocation->memory, NULL);
    }
    else
    {
        tb_mutex_lock(&device->memory.lock);
        tb_vk_block_give(allocation->block, allocation->offset, allocation->size);
        tb_mutex_unlock(&device->memory.lock);
    }
    *allocation = TB_LITERAL(vk_allocation){0};
}

void tb_vk_memory_release(vk_device *device)
{
    vk_block *block = device->memory.blocks;
    while (block != NULL)
    {
        vk_block *const next = block->next;
        device->api.vkFreeMemory(device->device, block->memory, NULL);
        tb_free(block->gaps);
        tb_free(block);
        block = next;
    }
    device->memory.blocks = NULL;
}
