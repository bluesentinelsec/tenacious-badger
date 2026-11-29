/* Vulkan on Linux and the Steam Deck: the loader is libvulkan.so.1, named by
 * its major version, and windows are Wayland or Xlib surfaces, as the window
 * system the window belongs to connected to. */
#include "../vulkan/vk_platform.h"

#include "badger/str.h"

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
