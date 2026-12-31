/* The Vulkan backend's swap chains. The RHI draws into images of the
 * backend's own, which keep their handles while the chain lives; presenting
 * copies the current one into an image the Vulkan swap chain gives, and
 * presents that. So the RHI never waits to acquire an image, a chain that
 * Vulkan says is out of date is made again at the next present without the
 * RHI seeing it, and the window's surface may be of any format. */
#include "vk_platform.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/platform.h"
#include "badger/window.h"

#include <string.h>

/* Presents in flight at once, each with its own commands and semaphore. */
#define TB_VK_FRAMES 3u
/* Images a Vulkan swap chain may have. */
#define TB_VK_MAX_SWAP_IMAGES 8u
/* Formats a surface may have, in every color space. */
#define TB_VK_MAX_SURFACE_FORMATS 128u
/* How long what a surface offers is taken to stay so: asking may go to the compositor. */
#define TB_VK_DISPLAY_NANOSECONDS 1000000000u
/* What a surface's current extent is when the window decides it: Wayland's. */
#define TB_VK_EXTENT_UNDEFINED 0xFFFFFFFFu

struct vk_chain
{
    vk_chain *next;
    vk_device *device;
    struct tb_window *window;
    VkSurfaceKHR surface;
    VkSwapchainKHR swapchain;
    VkImage images[TB_VK_MAX_SWAP_IMAGES];
    VkSemaphore rendered[TB_VK_MAX_SWAP_IMAGES]; /* Each image's: its copy is done. */
    uint32_t image_count;
    VkSurfaceFormatKHR format;
    VkExtent2D extent;
    bool vsync;
    bool stale; /* Out of date: made again at the next present. */
    VkCommandPool pool;
    VkCommandBuffer commands[TB_VK_FRAMES];
    VkFence done[TB_VK_FRAMES];
    VkSemaphore acquired[TB_VK_FRAMES];
    uint32_t frame;
    tb_rhi_swap_chain_images targets; /* The RHI's: vk_texture. */
    uint32_t current;
};

/* The present mode of a vsync setting: FIFO with it; without it, the mode
 * that shows each frame soonest that the surface has, tearing first. */
static uint32_t tb_vk_present_mode(vk_device *device, VkSurfaceKHR surface, bool vsync)
{
    uint32_t modes[16] = {0};
    uint32_t count = sizeof(modes) / sizeof(modes[0]);
    if (vsync || device->api.vkGetPhysicalDeviceSurfacePresentModesKHR(device->physical, surface,
                                                                       &count, modes) < VK_SUCCESS)
    {
        return VK_PRESENT_MODE_FIFO_KHR;
    }
    const uint32_t wanted[] = {VK_PRESENT_MODE_IMMEDIATE_KHR, VK_PRESENT_MODE_MAILBOX_KHR};
    for (size_t i = 0; i < sizeof(wanted) / sizeof(wanted[0]); i++)
    {
        for (uint32_t j = 0; j < count; j++)
        {
            if (modes[j] == wanted[i])
            {
                return wanted[i];
            }
        }
    }
    return VK_PRESENT_MODE_FIFO_KHR;
}

/* A surface's formats; how many, up to TB_VK_MAX_SURFACE_FORMATS. */
static uint32_t tb_vk_surface_formats(const vk_device *device, VkSurfaceKHR surface,
                                      VkSurfaceFormatKHR *formats)
{
    uint32_t count = TB_VK_MAX_SURFACE_FORMATS;
    const VkResult result = device->api.vkGetPhysicalDeviceSurfaceFormatsKHR(
        device->physical, surface, &count, formats);
    return result < VK_SUCCESS ? 0u : count;
}

/* One of a surface's formats that shows HDR10, with the RHI's channels if there is
 * one; NULL for none. */
static const VkSurfaceFormatKHR *tb_vk_hdr10_format(const VkSurfaceFormatKHR *formats,
                                                    uint32_t count)
{
    const VkSurfaceFormatKHR *found = NULL;
    for (uint32_t i = 0; i < count; i++)
    {
        const bool same = formats[i].format == VK_FORMAT_A2B10G10R10_UNORM_PACK32;
        if (formats[i].colorSpace == VK_COLOR_SPACE_HDR10_ST2084_EXT &&
            (same || (found == NULL && formats[i].format == VK_FORMAT_A2R10G10B10_UNORM_PACK32)))
        {
            found = &formats[i];
        }
    }
    return found;
}

/* The surface's format nearest the RHI's: the same channels, in the color space
 * asked for; for sRGB, else any of eight-bit channels. */
static tb_rhi_result tb_vk_surface_format(vk_device *device, VkSurfaceKHR surface,
                                          const tb_rhi_swap_chain_desc *desc,
                                          VkSurfaceFormatKHR *chosen, tb_rhi_error *error)
{
    VkSurfaceFormatKHR formats[TB_VK_MAX_SURFACE_FORMATS] = TB_ZERO;
    const uint32_t count = tb_vk_surface_formats(device, surface, formats);
    /* coverage-off: only a driver that refuses a call it takes on every device tested reaches this
     */
    if (count == 0)
    {
        return tb_rhi_fail(error, TB_RHI_SYSTEM_ERROR, "the window's Vulkan surface has no format");
    }
    /* coverage-on */
    if (desc->color_space == TB_RHI_COLOR_SPACE_HDR10)
    {
        const VkSurfaceFormatKHR *const hdr10 = tb_vk_hdr10_format(formats, count);
        if (hdr10 == NULL)
        {
            return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "vulkan: HDR10 cannot be shown here");
        }
        /* coverage-off: only a display in its HDR mode has such a format */
        *chosen = *hdr10;
        return TB_RHI_OK;
        /* coverage-on */
    }
    const VkFormat format = tb_vk_format(desc->format);
    *chosen = formats[0];
    for (uint32_t i = 0; i < count; i++)
    {
        if (formats[i].format == format &&
            formats[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
        {
            *chosen = formats[i];
            return TB_RHI_OK;
        }
    }
    for (uint32_t i = 0; i < count; i++)
    {
        if ((formats[i].format == VK_FORMAT_B8G8R8A8_UNORM ||
             formats[i].format == VK_FORMAT_R8G8B8A8_UNORM) &&
            formats[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
        {
            *chosen = formats[i];
        }
    }
    return TB_RHI_OK;
}

/* Whether a window's surface offers HDR10: its chain's, since a compositor may take
 * a second surface for the window's new one; or one made to ask, where it has none. */
static bool tb_vk_offers_hdr10(vk_device *device, struct tb_window *window)
{
    VkSurfaceFormatKHR formats[TB_VK_MAX_SURFACE_FORMATS] = TB_ZERO;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkSurfaceKHR own = VK_NULL_HANDLE;
    bool offers = false;

    tb_mutex_lock(&device->queue_lock);
    for (const vk_chain *chain = device->chains; chain != NULL; chain = chain->next)
    {
        surface = chain->window == window ? chain->surface : surface;
    }
    tb_mutex_unlock(&device->queue_lock);
    if (surface == VK_NULL_HANDLE)
    {
        if (tb_vk_platform_surface(device, window, &own, NULL) != TB_RHI_OK)
        {
            return false;
        }
        surface = own;
    }
    offers = tb_vk_hdr10_format(formats, tb_vk_surface_formats(device, surface, formats)) != NULL;
    if (own != VK_NULL_HANDLE)
    {
        device->api.vkDestroySurfaceKHR(device->instance, own, NULL);
    }
    return offers;
}

void tb_vk_display_of(void *state, struct tb_window *window, tb_rhi_display *display)
{
    vk_device *const device = (vk_device *)state;
    const uint64_t now = tb_platform_clock_nanoseconds();
    tb_rhi_display told = {0};

    *display = TB_LITERAL(tb_rhi_display){0};
    if (!device->surfaces || !device->swapchains)
    {
        return;
    }
    /* Windows' drivers may offer HDR10 whatever mode the display is in. */
    if (tb_vk_platform_display(device, window, &told) && !told.hdr)
    {
        return;
    }
    if (window != device->display_window || now - device->display_asked > TB_VK_DISPLAY_NANOSECONDS)
    {
        device->display_hdr10 = tb_vk_offers_hdr10(device, window);
        device->display_window = window;
        device->display_asked = now;
    }
    told.hdr = device->display_hdr10;
    *display = told.hdr ? told : TB_LITERAL(tb_rhi_display){0};
}

/* Make the Vulkan swap chain for the surface's size, or the window's where
 * the surface leaves it to the window, retiring the one it replaces. */
static tb_rhi_result tb_vk_chain_make(vk_chain *chain, tb_rhi_error *error)
{
    vk_device *const device = chain->device;
    VkSurfaceCapabilitiesKHR caps = {0};
    VkResult result = device->api.vkGetPhysicalDeviceSurfaceCapabilitiesKHR(device->physical,
                                                                            chain->surface, &caps);
    /* coverage-off: only a driver that refuses a call it takes on every device tested reaches this
     */
    if (result != VK_SUCCESS)
    {
        return tb_vk_fail(error, result, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
    }
    /* coverage-on */
    tb_window_state state = TB_ZERO;
    tb_window_state_of(chain->window, &state);
    VkExtent2D extent = caps.currentExtent;
    if (extent.width == TB_VK_EXTENT_UNDEFINED)
    {
        extent.width = state.pixel_width < caps.minImageExtent.width   ? caps.minImageExtent.width
                       : state.pixel_width > caps.maxImageExtent.width ? caps.maxImageExtent.width
                                                                       : state.pixel_width;
        extent.height = state.pixel_height < caps.minImageExtent.height ? caps.minImageExtent.height
                        : state.pixel_height > caps.maxImageExtent.height
                            ? caps.maxImageExtent.height
                            : state.pixel_height;
    }
    /* coverage-off: only a minimized window has no pixels, which tests do not make */
    if (extent.width == 0 || extent.height == 0)
    {
        /* A minimized window has no image to show; the next present tries again. */
        chain->stale = true;
        return TB_RHI_OK;
    }
    /* coverage-on */
    uint32_t images = caps.minImageCount + 1u;
    if (caps.maxImageCount != 0 && images > caps.maxImageCount)
    {
        images = caps.maxImageCount;
    }
    const VkFlags alphas[] = {VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
                              VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
                              VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR};
    VkFlags alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    for (size_t i = sizeof(alphas) / sizeof(alphas[0]); i > 0; i--)
    {
        alpha = (caps.supportedCompositeAlpha & alphas[i - 1]) != 0 ? alphas[i - 1] : alpha;
    }
    /* coverage-off: every surface tested takes copies to its images */
    if ((caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT) == 0)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                           "the window's Vulkan surface takes no copies to its images");
    }
    /* coverage-on */
    const VkSwapchainKHR old = chain->swapchain;
    VkSwapchainCreateInfoKHR info = {0};
    info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    info.surface = chain->surface;
    info.minImageCount = images;
    info.imageFormat = chain->format.format;
    info.imageColorSpace = chain->format.colorSpace;
    info.imageExtent = extent;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) != 0
                            ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
                            : caps.currentTransform;
    info.compositeAlpha = alpha;
    info.presentMode = tb_vk_present_mode(device, chain->surface, chain->vsync);
    info.clipped = VK_TRUE;
    info.oldSwapchain = old;
    result = device->api.vkCreateSwapchainKHR(device->device, &info, NULL, &chain->swapchain);
    if (old != VK_NULL_HANDLE)
    {
        device->api.vkDestroySwapchainKHR(device->device, old, NULL);
    }
    /* coverage-off: only a driver that refuses a call it takes on every device tested reaches this
     */
    if (result != VK_SUCCESS)
    {
        chain->swapchain = VK_NULL_HANDLE;
        return tb_vk_fail(error, result, "vkCreateSwapchainKHR");
    }
    /* coverage-on */
    chain->image_count = TB_VK_MAX_SWAP_IMAGES;
    result = device->api.vkGetSwapchainImagesKHR(device->device, chain->swapchain,
                                                 &chain->image_count, chain->images);
    /* coverage-off: only a driver that refuses a call it takes on every device tested reaches this
     */
    if (result < VK_SUCCESS)
    {
        return tb_vk_fail(error, result, "vkGetSwapchainImagesKHR");
    }
    /* coverage-on */
    for (uint32_t i = 0; i < chain->image_count; i++)
    {
        if (chain->rendered[i] == VK_NULL_HANDLE)
        {
            VkSemaphoreCreateInfo semaphore = {0};
            semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
            result = device->api.vkCreateSemaphore(device->device, &semaphore, NULL,
                                                   &chain->rendered[i]);
            /* coverage-off: only a driver that refuses a call it takes on every device tested
             * reaches this */
            if (result != VK_SUCCESS)
            {
                return tb_vk_fail(error, result, "vkCreateSemaphore");
            }
            /* coverage-on */
        }
    }
    chain->extent = extent;
    chain->stale = false;
    return TB_RHI_OK;
}

static void tb_vk_release_targets(vk_device *device, tb_rhi_swap_chain_images *targets)
{
    for (uint32_t i = 0; i < targets->count; i++)
    {
        if (targets->objects[i] != NULL)
        {
            tb_vk_texture_destroy(device, targets->objects[i]);
            targets->objects[i] = NULL;
        }
    }
}

/* The RHI's images: render targets of the window's size, which the chain
 * copies from when it presents. */
static tb_rhi_result tb_vk_make_targets(vk_device *device, tb_rhi_swap_chain_images *targets,
                                        tb_rhi_error *error)
{
    const tb_rhi_indices none = {.read = TB_RHI_NO_INDEX, .write = TB_RHI_NO_INDEX};
    const tb_rhi_texture_desc desc = {.format = targets->format,
                                      .width = targets->width,
                                      .height = targets->height,
                                      .layers = 1,
                                      .mips = 1,
                                      .samples = 1,
                                      .usage = TB_RHI_TEXTURE_RENDER_TARGET,
                                      .name = "swap chain image"};
    for (uint32_t i = 0; i < targets->count; i++)
    {
        const tb_rhi_result made =
            tb_vk_texture_create(device, &desc, none, &targets->objects[i], error);
        /* coverage-off: only a device out of memory refuses memory, which no test provokes */
        if (made != TB_RHI_OK)
        {
            tb_vk_release_targets(device, targets);
            return made;
        }
        /* coverage-on */
    }
    return TB_RHI_OK;
}

/* Release a chain whose queue has already finished using its images. */
static void tb_vk_chain_release(vk_chain *chain)
{
    vk_device *const device = chain->device;
    tb_vk_release_targets(device, &chain->targets);
    for (uint32_t i = 0; i < TB_VK_FRAMES; i++)
    {
        if (chain->done[i] != VK_NULL_HANDLE)
        {
            device->api.vkDestroyFence(device->device, chain->done[i], NULL);
        }
        if (chain->acquired[i] != VK_NULL_HANDLE)
        {
            device->api.vkDestroySemaphore(device->device, chain->acquired[i], NULL);
        }
    }
    for (uint32_t i = 0; i < TB_VK_MAX_SWAP_IMAGES; i++)
    {
        if (chain->rendered[i] != VK_NULL_HANDLE)
        {
            device->api.vkDestroySemaphore(device->device, chain->rendered[i], NULL);
        }
    }
    if (chain->pool != VK_NULL_HANDLE)
    {
        device->api.vkDestroyCommandPool(device->device, chain->pool, NULL);
    }
    if (chain->swapchain != VK_NULL_HANDLE)
    {
        device->api.vkDestroySwapchainKHR(device->device, chain->swapchain, NULL);
    }
    if (chain->surface != VK_NULL_HANDLE)
    {
        device->api.vkDestroySurfaceKHR(device->instance, chain->surface, NULL);
    }
    tb_free(chain);
}

/* The commands, fences and semaphores of the presents in flight. */
static tb_rhi_result tb_vk_chain_frames(vk_chain *chain, tb_rhi_error *error)
{
    vk_device *const device = chain->device;
    VkCommandPoolCreateInfo pool = {0};
    pool.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pool.queueFamilyIndex = device->family;
    VkResult result = device->api.vkCreateCommandPool(device->device, &pool, NULL, &chain->pool);
    VkCommandBufferAllocateInfo allocate = {0};
    allocate.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocate.commandPool = chain->pool;
    allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocate.commandBufferCount = TB_VK_FRAMES;
    if (result == VK_SUCCESS)
    {
        result = device->api.vkAllocateCommandBuffers(device->device, &allocate, chain->commands);
    }
    VkFenceCreateInfo fence = {0};
    fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    VkSemaphoreCreateInfo semaphore = {0};
    semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    for (uint32_t i = 0; i < TB_VK_FRAMES && result == VK_SUCCESS; i++)
    {
        result = device->api.vkCreateFence(device->device, &fence, NULL, &chain->done[i]);
        if (result == VK_SUCCESS)
        {
            result = device->api.vkCreateSemaphore(device->device, &semaphore, NULL,
                                                   &chain->acquired[i]);
        }
    }
    return result == VK_SUCCESS ? TB_RHI_OK : tb_vk_fail(error, result, "the presents' commands");
}

tb_rhi_result tb_vk_swap_chain_create(void *state, struct tb_window *window,
                                      const tb_rhi_swap_chain_desc *desc, void **object,
                                      tb_rhi_swap_chain_images *images, tb_rhi_error *error)
{
    vk_device *const device = (vk_device *)state;
    /* coverage-off: every device tested that presents has VK_KHR_swapchain */
    if (!device->swapchains)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                           "the Vulkan device has no VK_KHR_swapchain to present with");
    }
    /* coverage-on */
    vk_chain *const chain = TB_NEW(vk_chain);
    chain->device = device;
    chain->window = window;
    chain->vsync = desc->vsync;
    tb_rhi_result made = tb_vk_platform_surface(device, window, &chain->surface, error);
    VkBool32 supported = VK_FALSE;
    if (made == TB_RHI_OK &&
        (device->api.vkGetPhysicalDeviceSurfaceSupportKHR(
             device->physical, device->family, chain->surface, &supported) != VK_SUCCESS ||
         !supported))
    /* coverage-off: the device is chosen for a queue that presents to its window */
    {
        made = tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                           "the Vulkan device's queue cannot present to this window");
    }
    /* coverage-on */
    if (made == TB_RHI_OK)
    {
        made = tb_vk_surface_format(device, chain->surface, desc, &chain->format, error);
    }
    if (made == TB_RHI_OK)
    {
        made = tb_vk_chain_frames(chain, error);
    }
    if (made == TB_RHI_OK)
    {
        made = tb_vk_chain_make(chain, error);
    }
    tb_window_state window_state = TB_ZERO;
    tb_window_state_of(window, &window_state);
    chain->targets.count = desc->images;
    chain->targets.format = desc->format;
    chain->targets.width = window_state.pixel_width != 0 ? window_state.pixel_width : 1u;
    chain->targets.height = window_state.pixel_height != 0 ? window_state.pixel_height : 1u;
    if (made == TB_RHI_OK)
    {
        made = tb_vk_make_targets(device, &chain->targets, error);
    }
    /* coverage-off: only a driver that refuses a call it takes on every device tested reaches this
     */
    if (made != TB_RHI_OK)
    {
        tb_vk_chain_release(chain);
        return made;
    }
    /* coverage-on */
    *images = chain->targets;
    *object = chain;
    tb_mutex_lock(&device->queue_lock);
    chain->next = device->chains;
    device->chains = chain;
    tb_mutex_unlock(&device->queue_lock);
    return TB_RHI_OK;
}

void tb_vk_swap_chain_destroy(void *state, void *object)
{
    vk_device *const device = (vk_device *)state;
    vk_chain *const chain = (vk_chain *)object;
    tb_mutex_lock(&device->queue_lock);
    vk_chain **link = &device->chains;
    while (*link != chain)
    {
        TB_ASSERT(*link != NULL);
        link = &(*link)->next;
    }
    *link = chain->next;
    (void)device->api.vkQueueWaitIdle(device->queue);
    tb_mutex_unlock(&device->queue_lock);
    tb_vk_chain_release(chain);
}

typedef struct vk_chain_replacement
{
    vk_chain *source;
    vk_chain *destination;
} vk_chain_replacement;

/* Keep the chain pointer and the wrappers that the RHI's image handles name.
 * The surface belongs to the shared instance. The first present opens a
 * native swap chain after the old device has released its claim on the window. */
static void tb_vk_adopt_chain(vk_chain *chain, vk_chain *staged)
{
    const tb_rhi_swap_chain_images fresh_targets = staged->targets;
    for (uint32_t i = 0; i < chain->targets.count; i++)
    {
        vk_texture *const source = (vk_texture *)chain->targets.objects[i];
        vk_texture *const destination = (vk_texture *)fresh_targets.objects[i];
        const vk_texture previous = *source;
        *source = *destination;
        *destination = previous;
    }
    staged->targets = chain->targets;
    staged->surface = chain->surface;
    staged->next = chain->next;
    staged->stale = true;
    const vk_chain previous = *chain;
    *chain = *staged;
    *staged = previous;
    staged->surface = VK_NULL_HANDLE;
    staged->targets = fresh_targets;
}

tb_rhi_result tb_vk_device_copy(void *source, void *destination, const tb_rhi_device_copy *copies,
                                size_t count, tb_rhi_error *error)
{
    VkResult idle = TB_ZERO;
    vk_device *const old = (vk_device *)source;
    vk_device *const fresh = (vk_device *)destination;
    if (old->chains == NULL)
    {
        return tb_vk_copy_resources(old, fresh, copies, count, error);
    }
    tb_array *const pending = TB_ARRAY_CREATE(NULL, vk_chain_replacement);
    tb_array *const all = TB_ARRAY_CREATE(NULL, tb_rhi_device_copy);
    tb_array_append(all, copies, count);
    tb_rhi_result result = TB_RHI_OK;
    for (vk_chain *chain = old->chains; chain != NULL; chain = chain->next)
    {
        vk_chain *const staged = TB_NEW(vk_chain);
        const vk_chain_replacement replacement = {chain, staged};
        (void)tb_array_push(pending, &replacement);
        staged->device = fresh;
        staged->window = chain->window;
        staged->format = chain->format;
        staged->vsync = chain->vsync;
        staged->current = chain->current;
        staged->targets = TB_LITERAL(tb_rhi_swap_chain_images){.count = chain->targets.count,
                                                               .width = chain->targets.width,
                                                               .height = chain->targets.height,
                                                               .format = chain->targets.format};
        result = tb_vk_chain_frames(staged, error);
        if (result == TB_RHI_OK)
        {
            result = tb_vk_make_targets(fresh, &staged->targets, error);
        }
        if (result != TB_RHI_OK)
        {
            if (result == TB_RHI_DEVICE_LOST)
            {
                result = tb_rhi_fail(error, TB_RHI_SYSTEM_ERROR,
                                     "The replacement Vulkan device was lost");
            }
            goto done;
        }
        for (uint32_t i = 0; i < staged->targets.count; i++)
        {
            const tb_rhi_device_copy copy = {chain->targets.objects[i], staged->targets.objects[i],
                                             0};
            (void)tb_array_push(all, &copy);
        }
    }
    result = tb_vk_copy_resources(old, fresh, (const tb_rhi_device_copy *)tb_array_data(all),
                                  tb_array_length(all), error);
    if (result != TB_RHI_OK)
    {
        goto done;
    }
    /* Present submissions are independent of the RHI timeline and there
     * may be no initialized targets to copy. */
    idle = old->api.vkQueueWaitIdle(old->queue);
    if (idle != VK_SUCCESS)
    {
        result = tb_vk_fail(error, idle, "wait for the old Vulkan swap chains");
        goto done;
    }
    for (size_t i = 0; i < tb_array_length(pending); i++)
    {
        const vk_chain_replacement *const pair = TB_ARRAY_AT(pending, vk_chain_replacement, i);
        tb_vk_adopt_chain(pair->source, pair->destination);
    }
    fresh->chains = old->chains;
    old->chains = NULL;
done:
    for (size_t i = 0; i < tb_array_length(pending); i++)
    {
        const vk_chain_replacement *const pair = TB_ARRAY_AT(pending, vk_chain_replacement, i);
        tb_vk_chain_release(pair->destination);
    }
    tb_array_destroy(all);
    tb_array_destroy(pending);
    return result;
}

uint32_t tb_vk_swap_chain_current(void *state, void *object)
{
    (void)state;
    return ((const vk_chain *)object)->current;
}

static void tb_vk_image_barrier(vk_device *device, VkCommandBuffer buffer, VkImage image,
                                VkImageLayout from, VkImageLayout to, VkFlags64 source,
                                VkFlags64 source_access, VkFlags64 destination,
                                VkFlags64 destination_access)
{
    VkImageMemoryBarrier2 barrier = {0};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    barrier.srcStageMask = source;
    barrier.srcAccessMask = source_access;
    barrier.dstStageMask = destination;
    barrier.dstAccessMask = destination_access;
    barrier.oldLayout = from;
    barrier.newLayout = to;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.levelCount = 1;
    barrier.subresourceRange.layerCount = 1;
    VkDependencyInfo dependency = {0};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    device->api.vkCmdPipelineBarrier2(buffer, &dependency);
}

/* Copy the RHI's current image into the swap chain's, scaled to its size. */
static void tb_vk_record_present(vk_chain *chain, VkCommandBuffer buffer, uint32_t index)
{
    vk_device *const device = chain->device;
    const vk_texture *const source = (const vk_texture *)chain->targets.objects[chain->current];
    VkCommandBufferBeginInfo begin = {0};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    (void)device->api.vkBeginCommandBuffer(buffer, &begin);
    tb_vk_image_barrier(device, buffer, chain->images[index], VK_IMAGE_LAYOUT_UNDEFINED,
                        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                        VK_ACCESS_2_NONE, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                        VK_ACCESS_2_TRANSFER_WRITE_BIT);
    VkImageBlit blit = TB_ZERO;
    blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    blit.srcSubresource.layerCount = 1;
    blit.srcOffsets[1] =
        TB_LITERAL(VkOffset3D){(int32_t)chain->targets.width, (int32_t)chain->targets.height, 1};
    blit.dstSubresource = blit.srcSubresource;
    blit.dstOffsets[1] =
        TB_LITERAL(VkOffset3D){(int32_t)chain->extent.width, (int32_t)chain->extent.height, 1};
    device->api.vkCmdBlitImage(buffer, source->image, VK_IMAGE_LAYOUT_GENERAL, chain->images[index],
                               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_NEAREST);
    tb_vk_image_barrier(device, buffer, chain->images[index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                        VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE);
    (void)device->api.vkEndCommandBuffer(buffer);
}

tb_rhi_result tb_vk_swap_chain_present(void *state, void *object)
{
    vk_device *const device = (vk_device *)state;
    vk_chain *const chain = (vk_chain *)object;
    const uint32_t frame = chain->frame % TB_VK_FRAMES;
    VkResult result =
        device->api.vkWaitForFences(device->device, 1, &chain->done[frame], VK_TRUE, UINT64_MAX);
    /* coverage-off: only a lost device fails a wait */
    if (result == VK_ERROR_DEVICE_LOST)
    {
        return TB_RHI_DEVICE_LOST;
    }
    /* coverage-on */
    if (chain->stale)
    {
        tb_mutex_lock(&device->queue_lock);
        (void)device->api.vkQueueWaitIdle(device->queue);
        tb_mutex_unlock(&device->queue_lock);
        const bool needs_swapchain = chain->swapchain == VK_NULL_HANDLE;
        const tb_rhi_result made = tb_vk_chain_make(chain, NULL);
        if (needs_swapchain && made != TB_RHI_OK)
        {
            return made;
        }
        if (made != TB_RHI_OK || chain->stale)
        {
            /* Nothing to show to yet: the frame is dropped, as a hidden window's is. */
            chain->current = (chain->current + 1) % chain->targets.count;
            return TB_RHI_OK;
        }
    }
    uint32_t index = 0;
    result = device->api.vkAcquireNextImageKHR(device->device, chain->swapchain, UINT64_MAX,
                                               chain->acquired[frame], VK_NULL_HANDLE, &index);
    /* coverage-off: only a surface changed between presents is out of date when acquired */
    if (result == VK_ERROR_OUT_OF_DATE_KHR)
    {
        chain->stale = true;
        chain->current = (chain->current + 1) % chain->targets.count;
        return TB_RHI_OK;
    }
    if (result == VK_ERROR_DEVICE_LOST)
    {
        return TB_RHI_DEVICE_LOST;
    }
    if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)
    {
        return TB_RHI_SYSTEM_ERROR;
    }
    /* coverage-on */
    chain->stale = result == VK_SUBOPTIMAL_KHR;
    (void)device->api.vkResetFences(device->device, 1, &chain->done[frame]);
    tb_vk_record_present(chain, chain->commands[frame], index);
    VkSemaphoreSubmitInfo wait = {0};
    wait.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    wait.semaphore = chain->acquired[frame];
    wait.stageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    VkSemaphoreSubmitInfo signal = {0};
    signal.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    signal.semaphore = chain->rendered[index];
    signal.stageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    VkCommandBufferSubmitInfo commands = {0};
    commands.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
    commands.commandBuffer = chain->commands[frame];
    VkSubmitInfo2 submit = {0};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
    submit.waitSemaphoreInfoCount = 1;
    submit.pWaitSemaphoreInfos = &wait;
    submit.commandBufferInfoCount = 1;
    submit.pCommandBufferInfos = &commands;
    submit.signalSemaphoreInfoCount = 1;
    submit.pSignalSemaphoreInfos = &signal;
    VkPresentInfoKHR present = {0};
    present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &chain->rendered[index];
    present.swapchainCount = 1;
    present.pSwapchains = &chain->swapchain;
    present.pImageIndices = &index;
    tb_mutex_lock(&device->queue_lock);
    result = device->api.vkQueueSubmit2(device->queue, 1, &submit, chain->done[frame]);
    VkResult shown = VK_ERROR_DEVICE_LOST;
    if (result == VK_SUCCESS)
    {
        shown = device->api.vkQueuePresentKHR(device->queue, &present);
    }
    tb_mutex_unlock(&device->queue_lock);
    chain->frame++;
    chain->current = (chain->current + 1) % chain->targets.count;
    /* coverage-off: only a lost device fails a present */
    if (result == VK_ERROR_DEVICE_LOST || shown == VK_ERROR_DEVICE_LOST)
    {
        device->lost = true;
        return TB_RHI_DEVICE_LOST;
    }
    /* coverage-on */
    if (shown == VK_ERROR_OUT_OF_DATE_KHR || shown == VK_SUBOPTIMAL_KHR)
    {
        chain->stale = true;
    }
    return result == VK_SUCCESS ? TB_RHI_OK : TB_RHI_SYSTEM_ERROR;
}

tb_rhi_result tb_vk_swap_chain_resize(void *state, void *object, uint32_t width, uint32_t height,
                                      bool vsync, tb_rhi_swap_chain_images *images,
                                      tb_rhi_error *error)
{
    vk_device *const device = (vk_device *)state;
    vk_chain *const chain = (vk_chain *)object;
    tb_window_state window = TB_ZERO;
    tb_window_state_of(chain->window, &window);
    tb_rhi_swap_chain_images next = {.count = chain->targets.count,
                                     .width = width != 0 ? width : window.pixel_width,
                                     .height = height != 0 ? height : window.pixel_height,
                                     .format = chain->targets.format};
    /* coverage-off: only a minimized window has no pixels, which tests do not make */
    if (next.width == 0 || next.height == 0)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "the window has no pixels to present to");
    }
    /* coverage-on */
    tb_mutex_lock(&device->queue_lock);
    (void)device->api.vkQueueWaitIdle(device->queue);
    tb_mutex_unlock(&device->queue_lock);
    tb_rhi_result made = tb_vk_make_targets(device, &next, error);
    /* coverage-off: only a device out of memory refuses memory, which no test provokes */
    if (made != TB_RHI_OK)
    {
        return made;
    }
    /* coverage-on */
    chain->vsync = vsync;
    made = tb_vk_chain_make(chain, error);
    /* coverage-off: only a driver that refuses a call it takes on every device tested reaches this
     */
    if (made != TB_RHI_OK)
    {
        tb_vk_release_targets(device, &next);
        return made;
    }
    /* coverage-on */
    tb_vk_release_targets(device, &chain->targets);
    chain->targets = next;
    chain->current = 0;
    *images = next;
    return TB_RHI_OK;
}
