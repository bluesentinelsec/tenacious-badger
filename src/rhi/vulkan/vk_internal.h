/* The Vulkan backend's objects, shared by its sources.
 *
 * Vulkan 1.3 is the minimum: dynamic rendering, synchronization2 and
 * timeline semaphores are core there, and a device without them, or without
 * the descriptor indexing the bindless heaps need, is unavailable. The
 * loader (vulkan-1.dll, libvulkan.so.1) is opened through the platform's
 * part of the backend (vk_platform.h) and every entry point is found at run
 * time; the backend links nothing of Vulkan's.
 *
 * Every image the RHI sees lives in VK_IMAGE_LAYOUT_GENERAL, which every
 * use accepts, so that the RHI's states become memory dependencies alone:
 * a barrier is one global memory barrier of the stages and accesses its
 * states name. Swap-chain images are the backend's own, and are copied
 * into when the chain presents. */
#ifndef TB_VK_INTERNAL_H
#define TB_VK_INTERNAL_H

#include "../rhi_backend.h"
#include "vk_types.h"

#include "badger/library.h"
#include "badger/thread.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct vk_api
{
#define TB_VK_PROC(returns, name, arguments) returns(TB_VK_CALL *name) arguments;
#define TB_VK_GLOBAL_FUNCTIONS
#define TB_VK_INSTANCE_FUNCTIONS
#define TB_VK_DEVICE_FUNCTIONS
#include "vk_functions.inc"
#undef TB_VK_GLOBAL_FUNCTIONS
#undef TB_VK_INSTANCE_FUNCTIONS
#undef TB_VK_DEVICE_FUNCTIONS
#undef TB_VK_PROC
} vk_api;

/* A block of device memory that allocations are carved from. */
typedef struct vk_block vk_block;

/* Memory a buffer or an image is bound to. */
typedef struct vk_allocation
{
    vk_block *block; /* NULL for memory of its own. */
    VkDeviceMemory memory;
    VkDeviceSize offset;
    VkDeviceSize size;
    uint8_t *mapped; /* Host-visible memory, mapped while it lives. */
} vk_allocation;

/* The sub-allocator: blocks of each memory type, guarded by one lock. */
typedef struct vk_memory
{
    tb_mutex lock;
    vk_block *blocks;
    VkDeviceSize block_size;
    VkDeviceSize granularity; /* Linear and optimal resources never share a block. */
} vk_memory;

typedef struct vk_list vk_list;
typedef struct vk_texture vk_texture;
typedef struct vk_chain vk_chain;

typedef struct vk_device
{
    tb_library *library;
    PFN_vkGetInstanceProcAddr get_instance_proc;
    vk_api api;
    struct tb_log *log;
    VkInstance instance;
    /* Devices sharing the loader and the instance: a device made again
     * after loss uses its predecessor's, and the last destroyed frees them. */
    uint32_t *instance_users;
    VkDebugUtilsMessengerEXT messenger;
    bool debug_utils;
    bool surfaces;   /* VK_KHR_surface and the platform's surface extensions. */
    bool swapchains; /* VK_KHR_swapchain on the device. */
    VkPhysicalDevice physical;
    VkPhysicalDeviceProperties properties;
    VkPhysicalDeviceMemoryProperties memory_properties;
    bool anisotropy;
    bool wireframe;
    bool independent_blend;
    bool timestamps; /* The queue writes the GPU's clock. */
    bool blocks;     /* Compressed formats, BC1 to BC7, are sampled. */
    bool rays;       /* Acceleration structures and ray queries, and buffers have addresses. */
    VkDevice device;
    VkQueue queue;
    uint32_t family;
    tb_mutex queue_lock;  /* Submissions and presents to the one queue. */
    VkSemaphore timeline; /* Signalled with each submission's number. */
    uint64_t first_value; /* The timeline's, where the device it replaces left off. */
    bool lost;
    vk_chain *chains; /* Live swap chains, guarded by queue_lock. */

    /* What was last found of a window's display, asked again after a while. */
    const struct tb_window *display_window;
    uint64_t display_asked;
    bool display_hdr10;
    void *platform_display; /* the platform's, to ask by */

    VkDescriptorSetLayout heap_layout;
    VkDescriptorSetLayout constant_layout;
    VkPipelineLayout layout;
    VkDescriptorPool heap_pool;
    VkDescriptorSet heap;
    uint32_t heap_resources;
    uint32_t heap_samplers;
    tb_mutex heap_lock; /* Writes to the heap's descriptors, and views made lazily. */

    VkBuffer empty_buffer; /* What constant buffers not bound read. */
    vk_allocation empty_memory;

    vk_memory memory;

    tb_mutex lists_lock; /* Guards the idle lists and the images still to set up. */
    vk_list **idle;
    size_t idle_count;
    size_t idle_capacity;
    VkImage *setup; /* Images made since the last submission, still undefined. */
    VkFlags *setup_aspects;
    size_t setup_count;
    size_t setup_capacity;
    VkCommandPool setup_pool;
    VkCommandBuffer setup_buffers[4];
    uint64_t setup_submissions[4];
} vk_device;

typedef struct vk_buffer
{
    VkBuffer buffer;
    vk_allocation memory;
    tb_rhi_memory where;
    VkDeviceSize size;
} vk_buffer;

struct vk_texture
{
    VkImage image;
    vk_allocation memory;
    VkFormat format;
    VkFormat storage_format;
    VkFlags aspect; /* All aspects of the image. */
    tb_rhi_texture_desc desc;
    VkImageView sampled;
    VkImageView storage[TB_RHI_MAX_MIPS];
    VkImageView *targets; /* By level and layer, made when a pass first draws to one. */
    bool foreign;         /* A swap chain's own image: not destroyed with the texture. */
};

typedef struct vk_sampler
{
    VkSampler sampler;
} vk_sampler;

typedef struct vk_shader
{
    uint32_t *code;
    size_t size;
    tb_rhi_stage stage;
} vk_shader;

typedef struct vk_pipeline
{
    VkPipeline pipeline;
    bool compute;
} vk_pipeline;

struct vk_list
{
    vk_device *device;
    VkCommandPool pool;
    VkCommandBuffer buffer;
    VkDescriptorPool *constants; /* Pools of its constant buffers' sets, as many as it needed. */
    uint32_t constant_pools;
    uint32_t constant_capacity;
    uint32_t constant_pool; /* The one allocating now. */
    uint64_t submission;    /* The last that ran it. */
    VkBuffer constant_buffers[TB_RHI_CONSTANT_BUFFER_SLOTS];
    VkDeviceSize constant_offsets[TB_RHI_CONSTANT_BUFFER_SLOTS];
    VkDeviceSize constant_ranges[TB_RHI_CONSTANT_BUFFER_SLOTS];
    bool constants_dirty;
    VkQueryPool timestamps; /* Of the lists of a device that has them. */
    uint32_t stamp_count;
    struct
    {
        VkBuffer dest;
        VkDeviceSize offset;
    } stamped[TB_RHI_LIST_TIMESTAMPS]; /* Where each is copied as the list ends. */
    bool failed; /* Out of memory for a descriptor set: the submission says so. */
};

/* The format Vulkan calls a format of the RHI; VK_FORMAT_UNDEFINED for none. */
VkFormat tb_vk_format(tb_rhi_format format);

/* Fill an error from a failed call; returns the RHI's result for it. */
tb_rhi_result tb_vk_fail(tb_rhi_error *error, VkResult result, const char *what);

/* Memory for a resource's requirements, in memory of a kind; `linear` for
 * buffers, false for images. */
tb_rhi_result tb_vk_memory_allocate(vk_device *device, const VkMemoryRequirements *requirements,
                                    tb_rhi_memory where, bool linear, vk_allocation *allocation,
                                    tb_rhi_error *error);
void tb_vk_memory_free(vk_device *device, vk_allocation *allocation);
void tb_vk_memory_release(vk_device *device);

/* Note an image to be moved from undefined to the general layout before the
 * next submission runs. */
void tb_vk_setup_image(vk_device *device, VkImage image, VkFlags aspect);
/* Take an image that is going away out of those still to set up. */
void tb_vk_forget_image(vk_device *device, VkImage image);
/* Write the heap's descriptor of one binding at an index. */
void tb_vk_heap_write(vk_device *device, uint32_t binding, uint32_t index,
                      const VkDescriptorImageInfo *image, const VkDescriptorBufferInfo *buffer);

/* Write the heap's acceleration structure at an index. */
void tb_vk_heap_write_acceleration(vk_device *device, uint32_t index,
                                   const VkWriteDescriptorSetAccelerationStructureKHR *structure);
/* Name an object for debuggers, where the device takes names; NULL for none. */
void tb_vk_name(vk_device *device, uint32_t type, uint64_t handle, const char *name);

/* A view of a texture's level and layer to draw to, made the first time. */
VkImageView tb_vk_target_view(vk_device *device, vk_texture *texture, uint32_t mip, uint32_t layer);

tb_rhi_result tb_vk_buffer_create(void *state, const tb_rhi_buffer_desc *desc,
                                  tb_rhi_indices indices, void **object, tb_rhi_error *error);
void tb_vk_buffer_destroy(void *state, void *object);
void tb_vk_buffer_write(void *state, void *object, uint64_t offset, const void *data, size_t size);
void tb_vk_buffer_read(void *state, void *object, uint64_t offset, void *data, size_t size);
tb_rhi_result tb_vk_texture_create(void *state, const tb_rhi_texture_desc *desc,
                                   tb_rhi_indices indices, void **object, tb_rhi_error *error);
void tb_vk_texture_destroy(void *state, void *object);
tb_rhi_result tb_vk_sampler_create(void *state, const tb_rhi_sampler_desc *desc,
                                   tb_rhi_indices indices, void **object, tb_rhi_error *error);
void tb_vk_sampler_destroy(void *state, void *object);
tb_rhi_result tb_vk_shader_create(void *state, const tb_rhi_shader_desc *desc, void **object,
                                  tb_rhi_error *error);
void tb_vk_shader_destroy(void *state, void *object);
tb_rhi_result tb_vk_graphics_pipeline_create(void *state,
                                             const tb_rhi_graphics_pipeline_ref *pipeline,
                                             void **object, tb_rhi_error *error);
tb_rhi_result tb_vk_compute_pipeline_create(void *state, const tb_rhi_compute_pipeline_desc *desc,
                                            void *shader, const tb_rhi_shader_desc *shader_desc,
                                            void **object, tb_rhi_error *error);
void tb_vk_pipeline_destroy(void *state, void *object);

/* Transfer initialized buffers and images through mapped host memory. */
tb_rhi_result tb_vk_copy_resources(vk_device *old, vk_device *fresh,
                                   const tb_rhi_device_copy *copies, size_t count,
                                   tb_rhi_error *error);
tb_rhi_result tb_vk_device_copy(void *old, void *fresh, const tb_rhi_device_copy *copies,
                                size_t count, tb_rhi_error *error);

void tb_vk_display_of(void *state, struct tb_window *window, tb_rhi_display *display);
tb_rhi_result tb_vk_swap_chain_create(void *state, struct tb_window *window,
                                      const tb_rhi_swap_chain_desc *desc, void **chain,
                                      tb_rhi_swap_chain_images *images, tb_rhi_error *error);
void tb_vk_swap_chain_destroy(void *state, void *chain);
uint32_t tb_vk_swap_chain_current(void *state, void *chain);
tb_rhi_result tb_vk_swap_chain_present(void *state, void *chain);
tb_rhi_result tb_vk_swap_chain_resize(void *state, void *chain, uint32_t width, uint32_t height,
                                      bool vsync, tb_rhi_swap_chain_images *images,
                                      tb_rhi_error *error);

void *tb_vk_list_begin(void *state);
void tb_vk_list_discard(void *state, void *list);
tb_rhi_result tb_vk_submit(void *state, void *const *lists, size_t count, uint64_t submission);
uint64_t tb_vk_completed(void *state);
tb_rhi_result tb_vk_wait(void *state, uint64_t submission);
void tb_vk_release_lists(vk_device *device);

void tb_vk_cmd_barriers(void *list, const tb_rhi_barrier_ref *barriers, size_t count);
void tb_vk_cmd_begin_pass(void *list, const tb_rhi_pass_ref *pass);
void tb_vk_cmd_end_pass(void *list);
void tb_vk_cmd_viewport(void *list, float x, float y, float width, float height, float near_depth,
                        float far_depth);
void tb_vk_cmd_scissor(void *list, tb_rhi_rect rect);
void tb_vk_cmd_pipeline(void *list, void *pipeline, bool compute);
void tb_vk_cmd_push_constants(void *list, const void *data, size_t size);
void tb_vk_cmd_constant_buffer(void *list, uint32_t slot, void *buffer, uint64_t offset);
void tb_vk_cmd_vertex_buffer(void *list, uint32_t slot, void *buffer, uint64_t offset,
                             uint64_t size, uint32_t stride);
void tb_vk_cmd_index_buffer(void *list, void *buffer, uint64_t offset, uint64_t size,
                            tb_rhi_format format);
void tb_vk_cmd_draw(void *list, uint32_t vertices, uint32_t instances, uint32_t first_vertex,
                    uint32_t first_instance);
void tb_vk_cmd_draw_indexed(void *list, uint32_t indices, uint32_t instances, uint32_t first_index,
                            int32_t vertex_offset, uint32_t first_instance);
void tb_vk_cmd_dispatch(void *list, uint32_t x, uint32_t y, uint32_t z);
void tb_vk_cmd_copy_buffer(void *list, void *dest, uint64_t dest_offset, void *source,
                           uint64_t source_offset, uint64_t size);
void tb_vk_cmd_copy_buffer_to_texture(void *list, const tb_rhi_texture_copy_ref *copy);
void tb_vk_cmd_copy_texture_to_buffer(void *list, const tb_rhi_texture_copy_ref *copy);
void tb_vk_cmd_timestamp(void *list, void *dest, uint64_t dest_offset);
/* Copy a list's timestamps, as it ends, to where each was asked for. */
void tb_vk_resolve_timestamps(const vk_list *list);
void tb_vk_cmd_begin_marker(void *list, const char *name);
void tb_vk_cmd_end_marker(void *list);

extern const tb_rhi_ray_table tb_vk_rays;
extern const tb_rhi_backend_table tb_rhi_vulkan_backend;

#endif
