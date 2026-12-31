/* The Vulkan backend's resources: buffers, textures and samplers, whose
 * descriptors are written into the bindless heap at the indices the device
 * gave them, and the pipelines made from the shader compiler's SPIR-V. */
#include "vk_internal.h"

#include "../../shader/shader_spirv.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <string.h>

/* The most a sampler filters across: the most the RHI asks for. */
#define TB_VK_MAX_ANISOTROPY 16.0f
/* No limit on the levels a sampler reads: VK_LOD_CLAMP_NONE. */
#define TB_VK_LOD_CLAMP_NONE 1000.0f

void tb_vk_name(vk_device *device, uint32_t type, uint64_t handle, const char *name)
{
    if (name == NULL || device->api.vkSetDebugUtilsObjectNameEXT == NULL || !device->debug_utils)
    {
        return;
    }
    VkDebugUtilsObjectNameInfoEXT info = {0};
    info.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT;
    info.objectType = type;
    info.objectHandle = handle;
    info.pObjectName = name;
    (void)device->api.vkSetDebugUtilsObjectNameEXT(device->device, &info);
}

/* ---------------------------------------------------------------------------
 * Buffers.
 * ------------------------------------------------------------------------- */

static VkFlags tb_vk_buffer_usage(const vk_device *device, uint32_t usage)
{
    VkFlags flags = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    flags |= (usage & TB_RHI_BUFFER_VERTEX) != 0 ? VK_BUFFER_USAGE_VERTEX_BUFFER_BIT : 0u;
    flags |= (usage & TB_RHI_BUFFER_INDEX) != 0 ? VK_BUFFER_USAGE_INDEX_BUFFER_BIT : 0u;
    flags |= (usage & TB_RHI_BUFFER_CONSTANT) != 0 ? VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT : 0u;
    flags |= (usage & (TB_RHI_BUFFER_SHADER_READ | TB_RHI_BUFFER_STORAGE)) != 0
                 ? VK_BUFFER_USAGE_STORAGE_BUFFER_BIT
                 : 0u;
    flags |= (usage & TB_RHI_BUFFER_INDIRECT) != 0 ? VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT : 0u;
    if (device->rays)
    {
        /* Any may hold what a structure is built from, or its scratch. */
        flags |= VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT |
                 VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR |
                 VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    }
    return flags;
}

tb_rhi_result tb_vk_buffer_create(void *state, const tb_rhi_buffer_desc *desc,
                                  tb_rhi_indices indices, void **object, tb_rhi_error *error)
{
    vk_device *const device = (vk_device *)state;
    vk_buffer *const buffer = TB_NEW(vk_buffer);
    VkBufferCreateInfo info = {0};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = desc->size;
    info.usage = tb_vk_buffer_usage(device, desc->usage);
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkResult result = device->api.vkCreateBuffer(device->device, &info, NULL, &buffer->buffer);
    /* coverage-off: only a device out of memory refuses memory, which no test provokes */
    if (result != VK_SUCCESS)
    {
        tb_free(buffer);
        return tb_vk_fail(error, result, "vkCreateBuffer");
    }
    /* coverage-on */
    VkMemoryRequirements requirements = {0};
    device->api.vkGetBufferMemoryRequirements(device->device, buffer->buffer, &requirements);
    const tb_rhi_result made =
        tb_vk_memory_allocate(device, &requirements, desc->memory, true, &buffer->memory, error);
    /* coverage-off: only a device out of memory refuses memory, which no test provokes */
    if (made != TB_RHI_OK)
    {
        device->api.vkDestroyBuffer(device->device, buffer->buffer, NULL);
        tb_free(buffer);
        return made;
    }
    /* coverage-on */
    result = device->api.vkBindBufferMemory(device->device, buffer->buffer, buffer->memory.memory,
                                            buffer->memory.offset);
    /* coverage-off: only a device out of memory refuses memory, which no test provokes */
    if (result != VK_SUCCESS)
    {
        tb_vk_memory_free(device, &buffer->memory);
        device->api.vkDestroyBuffer(device->device, buffer->buffer, NULL);
        tb_free(buffer);
        return tb_vk_fail(error, result, "vkBindBufferMemory");
    }
    /* coverage-on */
    buffer->where = desc->memory;
    buffer->size = desc->size;
    tb_vk_name(device, VK_OBJECT_TYPE_BUFFER, buffer->buffer, desc->name);
    const VkDeviceSize most = device->properties.limits.maxStorageBufferRange;
    const VkDescriptorBufferInfo whole = {buffer->buffer, 0, desc->size < most ? desc->size : most};
    if (indices.read != TB_RHI_NO_INDEX)
    {
        tb_vk_heap_write(device, TB_SPIRV_BUFFER_BINDING, indices.read, NULL, &whole);
    }
    if (indices.write != TB_RHI_NO_INDEX)
    {
        tb_vk_heap_write(device, TB_SPIRV_BUFFER_BINDING, indices.write, NULL, &whole);
    }
    *object = buffer;
    return TB_RHI_OK;
}

void tb_vk_buffer_destroy(void *state, void *object)
{
    vk_device *const device = (vk_device *)state;
    vk_buffer *const buffer = (vk_buffer *)object;
    device->api.vkDestroyBuffer(device->device, buffer->buffer, NULL);
    tb_vk_memory_free(device, &buffer->memory);
    tb_free(buffer);
}

void tb_vk_buffer_write(void *state, void *object, uint64_t offset, const void *data, size_t size)
{
    (void)state;
    const vk_buffer *const buffer = (const vk_buffer *)object;
    TB_ASSERT(buffer->memory.mapped != NULL);
    memcpy(buffer->memory.mapped + offset, data, size);
}

void tb_vk_buffer_read(void *state, void *object, uint64_t offset, void *data, size_t size)
{
    (void)state;
    const vk_buffer *const buffer = (const vk_buffer *)object;
    TB_ASSERT(buffer->memory.mapped != NULL);
    memcpy(data, buffer->memory.mapped + offset, size);
}

/* ---------------------------------------------------------------------------
 * Textures.
 * ------------------------------------------------------------------------- */

static bool tb_vk_is_srgb(tb_rhi_format format)
{
    return format == TB_RHI_FORMAT_R8G8B8A8_SRGB || format == TB_RHI_FORMAT_B8G8R8A8_SRGB;
}

/* The format a texture is written in by shaders: sRGB's channels, linear. */
static VkFormat tb_vk_storage_format(tb_rhi_format format)
{
    if (format == TB_RHI_FORMAT_R8G8B8A8_SRGB)
    {
        return VK_FORMAT_R8G8B8A8_UNORM;
    }
    if (format == TB_RHI_FORMAT_B8G8R8A8_SRGB)
    {
        return VK_FORMAT_B8G8R8A8_UNORM;
    }
    return tb_vk_format(format);
}

static VkFlags tb_vk_aspects(tb_rhi_format format)
{
    if (format == TB_RHI_FORMAT_D24_UNORM_S8_UINT)
    {
        return VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    }
    return format == TB_RHI_FORMAT_D32_FLOAT ? VK_IMAGE_ASPECT_DEPTH_BIT
                                             : VK_IMAGE_ASPECT_COLOR_BIT;
}

static VkResult tb_vk_view(vk_device *device, const vk_texture *texture, uint32_t type,
                           VkFormat format, VkFlags aspect, uint32_t mip, uint32_t mips,
                           uint32_t layer, uint32_t layers, VkFlags usage, VkImageView *view)
{
    VkImageViewUsageCreateInfo restricted = {0};
    restricted.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO;
    restricted.usage = usage;
    VkImageViewCreateInfo info = {0};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    info.pNext = usage != 0 ? &restricted : NULL;
    info.image = texture->image;
    info.viewType = type;
    info.format = format;
    info.subresourceRange.aspectMask = aspect;
    info.subresourceRange.baseMipLevel = mip;
    info.subresourceRange.levelCount = mips;
    info.subresourceRange.baseArrayLayer = layer;
    info.subresourceRange.layerCount = layers;
    return device->api.vkCreateImageView(device->device, &info, NULL, view);
}

static void tb_vk_texture_free(vk_device *device, vk_texture *texture)
{
    const size_t targets = (size_t)texture->desc.mips * texture->desc.layers;
    for (size_t i = 0; texture->targets != NULL && i < targets; i++)
    {
        if (texture->targets[i] != VK_NULL_HANDLE)
        {
            device->api.vkDestroyImageView(device->device, texture->targets[i], NULL);
        }
    }
    for (uint32_t i = 0; i < TB_RHI_MAX_MIPS; i++)
    {
        if (texture->storage[i] != VK_NULL_HANDLE)
        {
            device->api.vkDestroyImageView(device->device, texture->storage[i], NULL);
        }
    }
    if (texture->sampled != VK_NULL_HANDLE)
    {
        device->api.vkDestroyImageView(device->device, texture->sampled, NULL);
    }
    if (texture->image != VK_NULL_HANDLE && !texture->foreign)
    {
        tb_vk_forget_image(device, texture->image);
        device->api.vkDestroyImage(device->device, texture->image, NULL);
    }
    tb_vk_memory_free(device, &texture->memory);
    tb_free(texture->targets);
    tb_free(texture);
}

/* The views shaders reach a texture by: one to sample, at its read index,
 * and one to write for each level, at its write indices. */
static tb_rhi_result tb_vk_texture_views(vk_device *device, vk_texture *texture,
                                         tb_rhi_indices indices, tb_rhi_error *error)
{
    const tb_rhi_texture_desc *const desc = &texture->desc;
    const bool cube = desc->kind == TB_RHI_TEXTURE_CUBE;
    const uint32_t layered = desc->layers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
    VkResult result = VK_SUCCESS;
    if ((desc->usage & TB_RHI_TEXTURE_SAMPLED) != 0)
    {
        const VkFlags aspect = texture->aspect & ~(VkFlags)VK_IMAGE_ASPECT_STENCIL_BIT;
        result = tb_vk_view(device, texture, cube ? VK_IMAGE_VIEW_TYPE_CUBE : layered,
                            texture->format, aspect, 0, desc->mips, 0, desc->layers,
                            VK_IMAGE_USAGE_SAMPLED_BIT, &texture->sampled);
        if (result == VK_SUCCESS && indices.read != TB_RHI_NO_INDEX)
        {
            const VkDescriptorImageInfo image = {VK_NULL_HANDLE, texture->sampled,
                                                 VK_IMAGE_LAYOUT_GENERAL};
            tb_vk_heap_write(device, TB_SPIRV_SAMPLED_IMAGE_BINDING, indices.read, &image, NULL);
        }
    }
    for (uint32_t mip = 0;
         (desc->usage & TB_RHI_TEXTURE_STORAGE) != 0 && mip < desc->mips && result == VK_SUCCESS;
         mip++)
    {
        const uint32_t index = mip == 0                             ? indices.write
                               : mip - 1u < indices.mip_write_count ? indices.mip_writes[mip - 1u]
                                                                    : TB_RHI_NO_INDEX;
        result =
            tb_vk_view(device, texture, layered, texture->storage_format, VK_IMAGE_ASPECT_COLOR_BIT,
                       mip, 1, 0, desc->layers, VK_IMAGE_USAGE_STORAGE_BIT, &texture->storage[mip]);
        if (result == VK_SUCCESS && index != TB_RHI_NO_INDEX)
        {
            const VkDescriptorImageInfo image = {VK_NULL_HANDLE, texture->storage[mip],
                                                 VK_IMAGE_LAYOUT_GENERAL};
            tb_vk_heap_write(device, TB_SPIRV_STORAGE_IMAGE_BINDING, index, &image, NULL);
        }
    }
    return result == VK_SUCCESS ? TB_RHI_OK : tb_vk_fail(error, result, "vkCreateImageView");
}

static VkFlags tb_vk_image_usage(uint32_t usage)
{
    VkFlags flags = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    flags |= (usage & TB_RHI_TEXTURE_SAMPLED) != 0 ? VK_IMAGE_USAGE_SAMPLED_BIT : 0u;
    flags |= (usage & TB_RHI_TEXTURE_STORAGE) != 0 ? VK_IMAGE_USAGE_STORAGE_BIT : 0u;
    flags |= (usage & TB_RHI_TEXTURE_RENDER_TARGET) != 0 ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT : 0u;
    flags |= (usage & TB_RHI_TEXTURE_DEPTH) != 0 ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : 0u;
    return flags;
}

tb_rhi_result tb_vk_texture_create(void *state, const tb_rhi_texture_desc *desc,
                                   tb_rhi_indices indices, void **object, tb_rhi_error *error)
{
    vk_device *const device = (vk_device *)state;
    if (desc->kind == TB_RHI_TEXTURE_CUBE && desc->layers != 6)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "Vulkan cube textures have six faces");
    }
    vk_texture *const texture = TB_NEW(vk_texture);
    texture->desc = *desc;
    texture->desc.name = NULL;
    texture->format = tb_vk_format(desc->format);
    texture->storage_format = tb_vk_storage_format(desc->format);
    texture->aspect = tb_vk_aspects(desc->format);
    VkImageCreateInfo info = {0};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    info.flags = desc->kind == TB_RHI_TEXTURE_CUBE ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0u;
    if ((desc->usage & TB_RHI_TEXTURE_STORAGE) != 0 && tb_vk_is_srgb(desc->format))
    {
        /* sRGB has no storage; its levels are written through linear views. */
        info.flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT | VK_IMAGE_CREATE_EXTENDED_USAGE_BIT;
    }
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = texture->format;
    info.extent = TB_LITERAL(VkExtent3D){desc->width, desc->height, 1};
    info.mipLevels = desc->mips;
    info.arrayLayers = desc->layers;
    info.samples = desc->samples;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = tb_vk_image_usage(desc->usage);
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkResult result = device->api.vkCreateImage(device->device, &info, NULL, &texture->image);
    /* coverage-off: only a device out of memory refuses memory, which no test provokes */
    if (result != VK_SUCCESS)
    {
        tb_vk_texture_free(device, texture);
        return tb_vk_fail(error, result, "vkCreateImage");
    }
    /* coverage-on */
    VkMemoryRequirements requirements = {0};
    device->api.vkGetImageMemoryRequirements(device->device, texture->image, &requirements);
    tb_rhi_result made = tb_vk_memory_allocate(device, &requirements, TB_RHI_MEMORY_GPU, false,
                                               &texture->memory, error);
    if (made == TB_RHI_OK)
    {
        result = device->api.vkBindImageMemory(device->device, texture->image,
                                               texture->memory.memory, texture->memory.offset);
        made = result == VK_SUCCESS ? TB_RHI_OK : tb_vk_fail(error, result, "vkBindImageMemory");
    }
    if (made == TB_RHI_OK)
    {
        made = tb_vk_texture_views(device, texture, indices, error);
    }
    /* coverage-off: only a device out of memory refuses memory, which no test provokes */
    if (made != TB_RHI_OK)
    {
        tb_vk_texture_free(device, texture);
        return made;
    }
    /* coverage-on */
    texture->targets =
        (VkImageView *)tb_calloc((size_t)desc->mips * desc->layers, sizeof(VkImageView));
    tb_vk_name(device, VK_OBJECT_TYPE_IMAGE, texture->image, desc->name);
    tb_vk_setup_image(device, texture->image, texture->aspect);
    *object = texture;
    return TB_RHI_OK;
}

void tb_vk_texture_destroy(void *state, void *object)
{
    tb_vk_texture_free((vk_device *)state, (vk_texture *)object);
}

VkImageView tb_vk_target_view(vk_device *device, vk_texture *texture, uint32_t mip, uint32_t layer)
{
    const size_t at = (size_t)mip * texture->desc.layers + layer;
    TB_ASSERT(mip < texture->desc.mips && layer < texture->desc.layers);
    tb_mutex_lock(&device->heap_lock);
    if (texture->targets[at] == VK_NULL_HANDLE)
    {
        const VkResult result =
            tb_vk_view(device, texture, VK_IMAGE_VIEW_TYPE_2D, texture->format, texture->aspect,
                       mip, 1, layer, 1, 0, &texture->targets[at]);
        TB_ASSERT_MSG(result == VK_SUCCESS, "Vulkan could not make a view to draw to");
        (void)result;
    }
    const VkImageView view = texture->targets[at];
    tb_mutex_unlock(&device->heap_lock);
    return view;
}

/* ---------------------------------------------------------------------------
 * Samplers.
 * ------------------------------------------------------------------------- */

static uint32_t tb_vk_address(tb_rhi_address address)
{
    static const uint32_t modes[] = {
        TB_ENTRY(TB_RHI_ADDRESS_REPEAT, VK_SAMPLER_ADDRESS_MODE_REPEAT),
        TB_ENTRY(TB_RHI_ADDRESS_MIRROR, VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT),
        TB_ENTRY(TB_RHI_ADDRESS_CLAMP, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE),
        TB_ENTRY(TB_RHI_ADDRESS_BORDER, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER)};
    return modes[address];
}

tb_rhi_result tb_vk_sampler_create(void *state, const tb_rhi_sampler_desc *desc,
                                   tb_rhi_indices indices, void **object, tb_rhi_error *error)
{
    vk_device *const device = (vk_device *)state;
    VkSamplerCreateInfo info = {0};
    info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    info.magFilter =
        desc->mag_filter == TB_RHI_FILTER_NEAREST ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    info.minFilter =
        desc->min_filter == TB_RHI_FILTER_NEAREST ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    info.mipmapMode = desc->mip_filter == TB_RHI_FILTER_NEAREST ? VK_SAMPLER_MIPMAP_MODE_NEAREST
                                                                : VK_SAMPLER_MIPMAP_MODE_LINEAR;
    info.addressModeU = tb_vk_address(desc->address_u);
    info.addressModeV = tb_vk_address(desc->address_v);
    info.addressModeW = tb_vk_address(desc->address_w);
    info.mipLodBias = desc->mip_bias;
    const float most = device->properties.limits.maxSamplerAnisotropy < TB_VK_MAX_ANISOTROPY
                           ? device->properties.limits.maxSamplerAnisotropy
                           : TB_VK_MAX_ANISOTROPY;
    info.anisotropyEnable = desc->anisotropy > 1 && device->anisotropy ? VK_TRUE : VK_FALSE;
    info.maxAnisotropy = info.anisotropyEnable
                             ? ((float)desc->anisotropy < most ? (float)desc->anisotropy : most)
                             : 1.0f;
    info.compareEnable = desc->compare ? VK_TRUE : VK_FALSE;
    info.compareOp = (uint32_t)desc->compare_op;
    info.minLod = 0.0f;
    info.maxLod = TB_VK_LOD_CLAMP_NONE;
    info.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    vk_sampler *const sampler = TB_NEW(vk_sampler);
    const VkResult result =
        device->api.vkCreateSampler(device->device, &info, NULL, &sampler->sampler);
    /* coverage-off: only a driver that refuses a call it takes on every device tested reaches this
     */
    if (result != VK_SUCCESS)
    {
        tb_free(sampler);
        return tb_vk_fail(error, result, "vkCreateSampler");
    }
    /* coverage-on */
    if (indices.read != TB_RHI_NO_INDEX)
    {
        const VkDescriptorImageInfo image = {sampler->sampler, VK_NULL_HANDLE,
                                             VK_IMAGE_LAYOUT_UNDEFINED};
        tb_vk_heap_write(device, TB_SPIRV_SAMPLER_BINDING, indices.read, &image, NULL);
    }
    *object = sampler;
    return TB_RHI_OK;
}

void tb_vk_sampler_destroy(void *state, void *object)
{
    vk_device *const device = (vk_device *)state;
    vk_sampler *const sampler = (vk_sampler *)object;
    device->api.vkDestroySampler(device->device, sampler->sampler, NULL);
    tb_free(sampler);
}

/* ---------------------------------------------------------------------------
 * Shaders: SPIR-V kept, and read for its stage variables.
 * ------------------------------------------------------------------------- */

tb_rhi_result tb_vk_shader_create(void *state, const tb_rhi_shader_desc *desc, void **object,
                                  tb_rhi_error *error)
{
    (void)state;
    const uint32_t *const words = (const uint32_t *)desc->code;
    if (desc->size < TB_SPIRV_HEADER_WORDS * 4u || desc->size % 4u != 0 ||
        ((uintptr_t)desc->code) % 4u != 0 || words[0] != TB_SPIRV_MAGIC)
    {
        return tb_rhi_fail(error, TB_RHI_SYSTEM_ERROR, "Vulkan takes SPIR-V shaders only");
    }
    vk_shader *const shader = TB_NEW(vk_shader);
    shader->code = (uint32_t *)tb_calloc(desc->size / 4u, sizeof(uint32_t));
    memcpy(shader->code, desc->code, desc->size);
    shader->size = desc->size;
    shader->stage = desc->stage;
    *object = shader;
    return TB_RHI_OK;
}

void tb_vk_shader_destroy(void *state, void *object)
{
    (void)state;
    vk_shader *const shader = (vk_shader *)object;
    tb_free(shader->code);
    tb_free(shader);
}

/* A stage variable named after its semantic, and where its location is. */
#define TB_VK_MAX_VARIABLES 32u
typedef struct vk_variable
{
    const char *semantic; /* Within the module's words. */
    bool input;
    uint32_t id;
    size_t location; /* The word of its Location decoration; 0 for none. */
} vk_variable;

typedef struct vk_variables
{
    vk_variable items[TB_VK_MAX_VARIABLES];
    size_t count;
} vk_variables;

static bool tb_vk_starts(const char *text, size_t length, const char *prefix)
{
    const size_t size = tb_str_length(prefix);
    return length >= size && memcmp(text, prefix, size) == 0;
}

/* The stage variables a module names, and the words of their locations. */
static void tb_vk_read_variables(const uint32_t *words, size_t count, vk_variables *out)
{
    *out = TB_LITERAL(vk_variables) TB_ZERO;
    for (size_t at = TB_SPIRV_HEADER_WORDS; at < count && (words[at] >> 16) != 0;
         at += words[at] >> 16)
    {
        const uint32_t length = words[at] >> 16;
        if ((words[at] & 0xFFFFu) != TB_SPV_OP_NAME || length < 3 || at + length > count)
        {
            continue;
        }
        const char *const text = (const char *)(words + at + 2);
        const size_t bytes = (length - 2u) * 4u;
        const bool input = tb_vk_starts(text, bytes, TB_SPIRV_INPUT_PREFIX);
        const bool output = tb_vk_starts(text, bytes, TB_SPIRV_OUTPUT_PREFIX);
        if ((input || output) && out->count < TB_VK_MAX_VARIABLES && text[bytes - 1] == '\0')
        {
            vk_variable *const variable = &out->items[out->count++];
            variable->semantic =
                text + tb_str_length(input ? TB_SPIRV_INPUT_PREFIX : TB_SPIRV_OUTPUT_PREFIX);
            variable->input = input;
            variable->id = words[at + 1];
        }
    }
    for (size_t at = TB_SPIRV_HEADER_WORDS; at < count && (words[at] >> 16) != 0;
         at += words[at] >> 16)
    {
        if ((words[at] & 0xFFFFu) != TB_SPV_OP_DECORATE || (words[at] >> 16) != 4 ||
            at + 4 > count || words[at + 2] != TB_SPV_DECORATION_LOCATION)
        {
            continue;
        }
        for (size_t i = 0; i < out->count; i++)
        {
            if (out->items[i].id == words[at + 1])
            {
                out->items[i].location = at + 3;
            }
        }
    }
}

static char tb_vk_lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

/* A semantic's name without its index, and its index: `TEXCOORD1` is
 * `TEXCOORD` and 1; `POSITION` is `POSITION` and 0. */
static size_t tb_vk_semantic_split(const char *semantic, uint32_t *index)
{
    size_t length = tb_str_length(semantic);
    size_t digits = length;
    while (digits > 0 && semantic[digits - 1] >= '0' && semantic[digits - 1] <= '9')
    {
        digits--;
    }
    *index = 0;
    for (size_t i = digits; i < length && i < digits + 9u; i++)
    {
        *index = *index * 10u + (uint32_t)(semantic[i] - '0');
    }
    return digits;
}

/* Whether two semantics are the same, without case, `X` as `X0`. */
static bool tb_vk_semantic_equal(const char *a, const char *b, uint32_t b_index)
{
    uint32_t a_index = 0;
    const size_t a_length = tb_vk_semantic_split(a, &a_index);
    if (a_length != tb_str_length(b) || a_index != b_index)
    {
        return false;
    }
    for (size_t i = 0; i < a_length; i++)
    {
        if (tb_vk_lower(a[i]) != tb_vk_lower(b[i]))
        {
            return false;
        }
    }
    return true;
}

static bool tb_vk_same_semantic(const char *a, const char *b)
{
    uint32_t index = 0;
    const size_t length = tb_vk_semantic_split(b, &index);
    char name[64] = {0};
    if (length >= sizeof(name))
    {
        return false;
    }
    memcpy(name, b, length);
    return tb_vk_semantic_equal(a, name, index);
}

static VkResult tb_vk_module(vk_device *device, const uint32_t *code, size_t size,
                             VkShaderModule *module)
{
    VkShaderModuleCreateInfo info = {0};
    info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = size;
    info.pCode = code;
    return device->api.vkCreateShaderModule(device->device, &info, NULL, module);
}

/* ---------------------------------------------------------------------------
 * Pipelines.
 * ------------------------------------------------------------------------- */

static uint32_t tb_vk_topology(tb_rhi_topology topology)
{
    static const uint32_t topologies[] = {
        TB_ENTRY(TB_RHI_TOPOLOGY_TRIANGLES, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST),
        TB_ENTRY(TB_RHI_TOPOLOGY_TRIANGLE_STRIP, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP),
        TB_ENTRY(TB_RHI_TOPOLOGY_LINES, VK_PRIMITIVE_TOPOLOGY_LINE_LIST),
        TB_ENTRY(TB_RHI_TOPOLOGY_LINE_STRIP, VK_PRIMITIVE_TOPOLOGY_LINE_STRIP),
        TB_ENTRY(TB_RHI_TOPOLOGY_POINTS, VK_PRIMITIVE_TOPOLOGY_POINT_LIST)};
    return topologies[topology];
}

static uint32_t tb_vk_blend_factor(tb_rhi_blend_factor factor)
{
    static const uint32_t factors[] = {
        TB_ENTRY(TB_RHI_BLEND_ZERO, VK_BLEND_FACTOR_ZERO),
        TB_ENTRY(TB_RHI_BLEND_ONE, VK_BLEND_FACTOR_ONE),
        TB_ENTRY(TB_RHI_BLEND_SOURCE_COLOR, VK_BLEND_FACTOR_SRC_COLOR),
        TB_ENTRY(TB_RHI_BLEND_ONE_MINUS_SOURCE_COLOR, VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR),
        TB_ENTRY(TB_RHI_BLEND_SOURCE_ALPHA, VK_BLEND_FACTOR_SRC_ALPHA),
        TB_ENTRY(TB_RHI_BLEND_ONE_MINUS_SOURCE_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA),
        TB_ENTRY(TB_RHI_BLEND_DEST_COLOR, VK_BLEND_FACTOR_DST_COLOR),
        TB_ENTRY(TB_RHI_BLEND_ONE_MINUS_DEST_COLOR, VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR),
        TB_ENTRY(TB_RHI_BLEND_DEST_ALPHA, VK_BLEND_FACTOR_DST_ALPHA),
        TB_ENTRY(TB_RHI_BLEND_ONE_MINUS_DEST_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA)};
    return factors[factor];
}

static VkPipelineColorBlendAttachmentState tb_vk_blend(const tb_rhi_blend *blend)
{
    VkPipelineColorBlendAttachmentState state = {0};
    state.blendEnable = blend->enabled ? VK_TRUE : VK_FALSE;
    state.srcColorBlendFactor = tb_vk_blend_factor(blend->color_source);
    state.dstColorBlendFactor = tb_vk_blend_factor(blend->color_dest);
    state.colorBlendOp = (uint32_t)blend->color_op;
    state.srcAlphaBlendFactor = tb_vk_blend_factor(blend->alpha_source);
    state.dstAlphaBlendFactor = tb_vk_blend_factor(blend->alpha_dest);
    state.alphaBlendOp = (uint32_t)blend->alpha_op;
    state.colorWriteMask = (VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                            VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT) &
                           ~blend->write_mask_off;
    return state;
}

/* The vertex attributes, each at the location of the vertex shader's input
 * of its semantic. An attribute no input takes is left out, as D3D12 leaves
 * it; an input no attribute gives is refused. */
static tb_rhi_result tb_vk_attributes(const tb_rhi_graphics_pipeline_desc *desc,
                                      const vk_variables *vertex, const uint32_t *code,
                                      VkVertexInputAttributeDescription *attributes,
                                      uint32_t *count, tb_rhi_error *error)
{
    *count = 0;
    for (size_t i = 0; i < vertex->count; i++)
    {
        const vk_variable *const input = &vertex->items[i];
        if (!input->input)
        {
            continue;
        }
        bool found = false;
        for (uint32_t j = 0; j < desc->attribute_count && !found; j++)
        {
            const tb_rhi_vertex_attribute *const attribute = &desc->attributes[j];
            if (attribute->semantic == NULL ||
                !tb_vk_semantic_equal(input->semantic, attribute->semantic,
                                      attribute->semantic_index) ||
                input->location == 0)
            {
                continue;
            }
            VkVertexInputAttributeDescription *const made = &attributes[(*count)++];
            made->location = code[input->location];
            made->binding = attribute->buffer;
            made->format = tb_vk_format(attribute->format);
            made->offset = attribute->offset;
            found = true;
        }
        if (!found)
        {
            return tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                               "the vertex shader takes %s, which no vertex attribute gives",
                               input->semantic);
        }
    }
    return TB_RHI_OK;
}

/* Give each input of the pixel shader the location of the vertex shader's
 * output of its semantic, in a copy of the pixel shader's words. */
static tb_rhi_result tb_vk_link(const vk_variables *vertex, const uint32_t *vertex_code,
                                uint32_t *pixel_code, size_t pixel_words, tb_rhi_error *error)
{
    vk_variables pixel = TB_ZERO;
    tb_vk_read_variables(pixel_code, pixel_words, &pixel);
    for (size_t i = 0; i < pixel.count; i++)
    {
        const vk_variable *const input = &pixel.items[i];
        if (!input->input || input->location == 0)
        {
            continue;
        }
        bool found = false;
        for (size_t j = 0; j < vertex->count && !found; j++)
        {
            const vk_variable *const output = &vertex->items[j];
            if (!output->input && output->location != 0 &&
                tb_vk_same_semantic(output->semantic, input->semantic))
            {
                pixel_code[input->location] = vertex_code[output->location];
                found = true;
            }
        }
        if (!found)
        {
            return tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                               "the pixel shader takes %s, which the vertex shader does not give",
                               input->semantic);
        }
    }
    return TB_RHI_OK;
}

tb_rhi_result tb_vk_graphics_pipeline_create(void *state,
                                             const tb_rhi_graphics_pipeline_ref *pipeline,
                                             void **object, tb_rhi_error *error)
{
    vk_device *const device = (vk_device *)state;
    const tb_rhi_graphics_pipeline_desc *const desc = pipeline->desc;
    const vk_shader *const vertex = (const vk_shader *)pipeline->vertex;
    const vk_shader *const pixel = (const vk_shader *)pipeline->pixel;
    vk_variables vertex_variables = TB_ZERO;
    tb_vk_read_variables(vertex->code, vertex->size / 4u, &vertex_variables);
    VkVertexInputAttributeDescription attributes[TB_RHI_VERTEX_ATTRIBUTES] = TB_ZERO;
    uint32_t attribute_count = 0;
    tb_rhi_result made = tb_vk_attributes(desc, &vertex_variables, vertex->code, attributes,
                                          &attribute_count, error);
    uint32_t *pixel_code = NULL;
    if (made == TB_RHI_OK && pixel != NULL)
    {
        pixel_code = (uint32_t *)tb_calloc(pixel->size / 4u, sizeof(uint32_t));
        memcpy(pixel_code, pixel->code, pixel->size);
        made = tb_vk_link(&vertex_variables, vertex->code, pixel_code, pixel->size / 4u, error);
    }
    VkShaderModule modules[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
    VkResult result = VK_SUCCESS;
    if (made == TB_RHI_OK)
    {
        result = tb_vk_module(device, vertex->code, vertex->size, &modules[0]);
    }
    if (made == TB_RHI_OK && result == VK_SUCCESS && pixel_code != NULL)
    {
        result = tb_vk_module(device, pixel_code, pixel->size, &modules[1]);
    }
    /* coverage-off: only a driver that refuses a call it takes on every device tested reaches this
     */
    if (made == TB_RHI_OK && result != VK_SUCCESS)
    {
        made = tb_vk_fail(error, result, "vkCreateShaderModule");
    }
    /* coverage-on */
    VkPipelineShaderStageCreateInfo stages[2] = TB_ZERO;
    for (uint32_t i = 0; i < 2; i++)
    {
        stages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[i].stage = i == 0 ? VK_SHADER_STAGE_VERTEX_BIT : VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[i].module = modules[i];
        stages[i].pName = "main";
    }
    VkVertexInputBindingDescription bindings[TB_RHI_VERTEX_BUFFERS] = TB_ZERO;
    for (uint32_t i = 0; i < desc->buffer_count; i++)
    {
        bindings[i].binding = i;
        bindings[i].stride = desc->buffers[i].stride;
        bindings[i].inputRate = desc->buffers[i].step == TB_RHI_STEP_INSTANCE
                                    ? VK_VERTEX_INPUT_RATE_INSTANCE
                                    : VK_VERTEX_INPUT_RATE_VERTEX;
    }
    VkPipelineVertexInputStateCreateInfo input = {0};
    input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    input.vertexBindingDescriptionCount = desc->buffer_count;
    input.pVertexBindingDescriptions = bindings;
    input.vertexAttributeDescriptionCount = attribute_count;
    input.pVertexAttributeDescriptions = attributes;
    VkPipelineInputAssemblyStateCreateInfo assembly = {0};
    assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    assembly.topology = tb_vk_topology(desc->topology);
    VkPipelineViewportStateCreateInfo viewport = {0};
    viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster = {0};
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.polygonMode =
        desc->wireframe && device->wireframe ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL;
    raster.cullMode = desc->cull == TB_RHI_CULL_BACK    ? VK_CULL_MODE_BACK_BIT
                      : desc->cull == TB_RHI_CULL_FRONT ? VK_CULL_MODE_FRONT_BIT
                                                        : VK_CULL_MODE_NONE;
    /* The viewport is flipped (tb_vk_cmd_viewport), so the winding D3D sees
     * in its window is the winding Vulkan sees in the framebuffer. */
    raster.frontFace =
        desc->clockwise_front ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.depthBiasEnable =
        desc->depth_bias != 0.0f || desc->depth_bias_slope != 0.0f ? VK_TRUE : VK_FALSE;
    raster.depthBiasConstantFactor = desc->depth_bias;
    raster.depthBiasSlopeFactor = desc->depth_bias_slope;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample = {0};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = desc->samples == 0 ? 1u : desc->samples;
    VkPipelineDepthStencilStateCreateInfo depth = {0};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth.depthTestEnable = desc->depth_test ? VK_TRUE : VK_FALSE;
    depth.depthWriteEnable = desc->depth_write ? VK_TRUE : VK_FALSE;
    depth.depthCompareOp = (uint32_t)desc->depth_compare;
    VkPipelineColorBlendAttachmentState blends[TB_RHI_COLOR_TARGETS] = TB_ZERO;
    VkFormat colors[TB_RHI_COLOR_TARGETS] = {0};
    for (uint32_t i = 0; i < desc->color_count; i++)
    {
        blends[i] = tb_vk_blend(device->independent_blend ? &desc->blend[i] : &desc->blend[0]);
        colors[i] = tb_vk_format(desc->colors[i]);
    }
    VkPipelineColorBlendStateCreateInfo blend = {0};
    blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blend.attachmentCount = desc->color_count;
    blend.pAttachments = blends;
    const uint32_t dynamic_states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic = {0};
    dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = dynamic_states;
    VkPipelineRenderingCreateInfo rendering = {0};
    rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rendering.colorAttachmentCount = desc->color_count;
    rendering.pColorAttachmentFormats = colors;
    rendering.depthAttachmentFormat = tb_vk_format(desc->depth);
    rendering.stencilAttachmentFormat = desc->depth == TB_RHI_FORMAT_D24_UNORM_S8_UINT
                                            ? rendering.depthAttachmentFormat
                                            : VK_FORMAT_UNDEFINED;
    VkGraphicsPipelineCreateInfo info = {0};
    info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    info.pNext = &rendering;
    info.stageCount = pixel != NULL ? 2u : 1u;
    info.pStages = stages;
    info.pVertexInputState = &input;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pDepthStencilState = &depth;
    info.pColorBlendState = &blend;
    info.pDynamicState = &dynamic;
    info.layout = device->layout;
    info.basePipelineIndex = -1;
    vk_pipeline *made_pipeline = NULL;
    if (made == TB_RHI_OK)
    {
        made_pipeline = TB_NEW(vk_pipeline);
        result = device->api.vkCreateGraphicsPipelines(device->device, VK_NULL_HANDLE, 1, &info,
                                                       NULL, &made_pipeline->pipeline);
        /* coverage-off: only a driver that refuses a call it takes on every device tested reaches
         * this */
        if (result != VK_SUCCESS)
        {
            made = tb_vk_fail(error, result, "vkCreateGraphicsPipelines");
            tb_free(made_pipeline);
            made_pipeline = NULL;
        }
        /* coverage-on */
    }
    for (uint32_t i = 0; i < 2; i++)
    {
        if (modules[i] != VK_NULL_HANDLE)
        {
            device->api.vkDestroyShaderModule(device->device, modules[i], NULL);
        }
    }
    tb_free(pixel_code);
    if (made != TB_RHI_OK)
    {
        return made;
    }
    TB_ASSERT(made_pipeline != NULL);
    tb_vk_name(device, VK_OBJECT_TYPE_PIPELINE, made_pipeline->pipeline, desc->name);
    *object = made_pipeline;
    return TB_RHI_OK;
}

tb_rhi_result tb_vk_compute_pipeline_create(void *state, const tb_rhi_compute_pipeline_desc *desc,
                                            void *shader, const tb_rhi_shader_desc *shader_desc,
                                            void **object, tb_rhi_error *error)
{
    (void)shader_desc;
    vk_device *const device = (vk_device *)state;
    const vk_shader *const compute = (const vk_shader *)shader;
    VkShaderModule module = VK_NULL_HANDLE;
    VkResult result = tb_vk_module(device, compute->code, compute->size, &module);
    /* coverage-off: only a driver that refuses a call it takes on every device tested reaches this
     */
    if (result != VK_SUCCESS)
    {
        return tb_vk_fail(error, result, "vkCreateShaderModule");
    }
    /* coverage-on */
    VkComputePipelineCreateInfo info = {0};
    info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    info.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    info.stage.module = module;
    info.stage.pName = "main";
    info.layout = device->layout;
    info.basePipelineIndex = -1;
    vk_pipeline *const pipeline = TB_NEW(vk_pipeline);
    pipeline->compute = true;
    result = device->api.vkCreateComputePipelines(device->device, VK_NULL_HANDLE, 1, &info, NULL,
                                                  &pipeline->pipeline);
    device->api.vkDestroyShaderModule(device->device, module, NULL);
    /* coverage-off: only a driver that refuses a call it takes on every device tested reaches this
     */
    if (result != VK_SUCCESS)
    {
        tb_free(pipeline);
        return tb_vk_fail(error, result, "vkCreateComputePipelines");
    }
    /* coverage-on */
    tb_vk_name(device, VK_OBJECT_TYPE_PIPELINE, pipeline->pipeline, desc->name);
    *object = pipeline;
    return TB_RHI_OK;
}

void tb_vk_pipeline_destroy(void *state, void *object)
{
    vk_device *const device = (vk_device *)state;
    vk_pipeline *const pipeline = (vk_pipeline *)object;
    device->api.vkDestroyPipeline(device->device, pipeline->pipeline, NULL);
    tb_free(pipeline);
}
