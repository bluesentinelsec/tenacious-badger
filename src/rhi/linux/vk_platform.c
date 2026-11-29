/* Vulkan on Linux and the Steam Deck: the loader is libvulkan.so.1, named by
 * its major version, and windows are Wayland or Xlib surfaces, as the window
 * system the window belongs to connected to. */
#include "../vulkan/vk_platform.h"

#include "badger/str.h"
#include "badger/window.h"

#include <stdlib.h>
#include <string.h>

const char *tb_vk_platform_loader(void)
{
    return "libvulkan.so.1";
}

bool tb_vk_platform_driver(char *path, size_t capacity)
{
    const char *const driver = getenv("TB_VULKAN_DRIVER");
    path[0] = '\0';
    if (driver == NULL || driver[0] == '\0' || tb_str_length(driver) >= capacity)
    {
        return false;
    }
    memcpy(path, driver, tb_str_length(driver) + 1);
    return true;
}

size_t tb_vk_platform_surface_extensions(const char **names, size_t capacity)
{
    static const char *const extensions[] = {"VK_KHR_surface", "VK_KHR_wayland_surface",
                                             "VK_KHR_xlib_surface"};
    const size_t count = sizeof(extensions) / sizeof(extensions[0]);
    for (size_t i = 0; i < count && i < capacity; i++)
    {
        names[i] = extensions[i];
    }
    return count < capacity ? count : capacity;
}

tb_rhi_result tb_vk_platform_surface(const vk_device *device, struct tb_window *window,
                                     VkSurfaceKHR *surface, tb_rhi_error *error)
{
    tb_window_native native = {0};
    tb_window_native_of(window, &native);
    *surface = VK_NULL_HANDLE;
    VkResult result = VK_ERROR_EXTENSION_NOT_PRESENT;
    if (native.backend == TB_WINDOW_BACKEND_WAYLAND)
    {
        if (device->api.vkCreateWaylandSurfaceKHR == NULL)
        {
            return tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                               "Vulkan cannot present to Wayland: VK_KHR_wayland_surface is "
                               "missing");
        }
        VkWaylandSurfaceCreateInfoKHR info = {0};
        info.sType = VK_STRUCTURE_TYPE_WAYLAND_SURFACE_CREATE_INFO_KHR;
        info.display = native.system;
        info.surface = native.window;
        result = device->api.vkCreateWaylandSurfaceKHR(device->instance, &info, NULL, surface);
    }
    else if (native.backend == TB_WINDOW_BACKEND_X11)
    {
        if (device->api.vkCreateXlibSurfaceKHR == NULL)
        {
            return tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                               "Vulkan cannot present to X11: VK_KHR_xlib_surface is missing");
        }
        VkXlibSurfaceCreateInfoKHR info = {0};
        info.sType = VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR;
        info.dpy = native.system;
        info.window = (unsigned long)native.x11_window;
        result = device->api.vkCreateXlibSurfaceKHR(device->instance, &info, NULL, surface);
    }
    else
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                           "Vulkan presents to Wayland and X11 windows only");
    }
    if (result != VK_SUCCESS)
    {
        return tb_vk_fail(error, result, "creating a Vulkan surface");
    }
    return TB_RHI_OK;
}
