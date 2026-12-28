/* The platform's part of the Vulkan backend: where the loader is, which
 * surface extensions the instance needs, and how a window becomes a
 * surface. The build selects one source for the platform
 * (src/rhi/win32/vk_platform.c, src/rhi/linux/vk_platform.c), as it selects
 * the platform adapter, so the shared backend holds no platform's names. */
#ifndef TB_VK_PLATFORM_H
#define TB_VK_PLATFORM_H

#include "vk_internal.h"

#include <stddef.h>

struct tb_window;

/* The system's Vulkan loader, opened from the system's libraries:
 * "vulkan-1.dll", "libvulkan.so.1". */
const char *tb_vk_platform_loader(void);

/* The absolute path TB_VULKAN_DRIVER gives, in UTF-8, of a driver to load in
 * the loader's place, for driver diagnostics and CI's software driver.
 * Returns false, with `path` empty, when the variable is not set or does not
 * fit in `capacity` bytes. */
bool tb_vk_platform_driver(char *path, size_t capacity);

/* The instance extensions that make surfaces of this platform's windows,
 * VK_KHR_surface first; returns how many there are, up to `capacity`. */
size_t tb_vk_platform_surface_extensions(const char **names, size_t capacity);

/* A surface for a window. The caller destroys it with vkDestroySurfaceKHR. */
tb_rhi_result tb_vk_platform_surface(const vk_device *device, struct tb_window *window,
                                     VkSurfaceKHR *surface, tb_rhi_error *error);

/* What the system says of the display a window is on, where it says more than the
 * window's surface does. False where it says nothing: a surface that offers HDR10 is
 * then taken to be shown so, and `display` is as it was. */
bool tb_vk_platform_display(vk_device *device, struct tb_window *window, tb_rhi_display *display);

/* Release what tb_vk_platform_display() kept in the device. */
void tb_vk_platform_forget_display(vk_device *device);

#endif
