/* Vulkan on Windows: the loader is vulkan-1.dll from System32, which GPU
 * drivers install, and windows are Win32 surfaces. */
#include "../vulkan/vk_platform.h"
#include "dxgi_display.h"

#include "badger/library.h"
#include "badger/memory.h"
#include "badger/utf8.h"
#include "badger/window.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

const char *tb_vk_platform_loader(void)
{
    return "vulkan-1.dll";
}

bool tb_vk_platform_driver(char *path, size_t capacity)
{
    const wchar_t variable[] = L"TB_VULKAN_DRIVER";
    const DWORD length = GetEnvironmentVariableW(variable, NULL, 0);
    path[0] = '\0';
    if (length == 0)
    {
        return false;
    }
    wchar_t *const wide = (wchar_t *)tb_calloc(length, sizeof(*wide));
    const DWORD read = GetEnvironmentVariableW(variable, wide, length);
    size_t bytes = 0;
    bool found = false;
    if (read > 0 && read < length &&
        tb_utf8_from_utf16((const uint16_t *)wide, read, NULL, 0, &bytes) && bytes < capacity)
    {
        found = tb_utf8_from_utf16((const uint16_t *)wide, read, path, capacity - 1, &bytes);
        path[found ? bytes : 0] = '\0';
    }
    tb_free(wide);
    return found;
}

size_t tb_vk_platform_surface_extensions(const char **names, size_t capacity)
{
    static const char *const extensions[] = {"VK_KHR_surface", "VK_KHR_win32_surface"};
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
    tb_window_native native = TB_ZERO;
    tb_window_native_of(window, &native);
    *surface = VK_NULL_HANDLE;
    /* coverage-off: every Windows driver tested makes Win32 surfaces */
    if (device->api.vkCreateWin32SurfaceKHR == NULL || native.window == NULL)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                           "Vulkan cannot present to Win32 windows: VK_KHR_win32_surface is "
                           "missing");
    }
    /* coverage-on */
    VkWin32SurfaceCreateInfoKHR info = {0};
    info.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
    info.hinstance = native.system;
    info.hwnd = native.window;
    const VkResult result =
        device->api.vkCreateWin32SurfaceKHR(device->instance, &info, NULL, surface);
    /* coverage-off: every Windows driver tested makes Win32 surfaces */
    if (result != VK_SUCCESS)
    {
        return tb_vk_fail(error, result, "vkCreateWin32SurfaceKHR");
    }
    /* coverage-on */
    return TB_RHI_OK;
}

/* What asks DXGI of a display. */
typedef struct vk_dxgi
{
    tb_library *library;
    tb_dxgi_create_factory create_factory;
    tb_dxgi_display display;
} vk_dxgi;

bool tb_vk_platform_display(vk_device *device, struct tb_window *window, tb_rhi_display *display)
{
    vk_dxgi *dxgi = (vk_dxgi *)device->platform_display;

    if (dxgi == NULL)
    {
        dxgi = TB_NEW(vk_dxgi);
        tb_library_binding binding[] = {
            {"CreateDXGIFactory2", (tb_library_function *)&dxgi->create_factory, true}};
        device->platform_display = dxgi;
        if (tb_library_open("dxgi.dll", TB_LIBRARY_SEARCH_SYSTEM, &dxgi->library, NULL) ==
            TB_LIBRARY_OK)
        {
            (void)tb_library_bind(dxgi->library, binding, 1, NULL);
        }
    }
    *display = TB_LITERAL(tb_rhi_display){0};
    if (dxgi->create_factory != NULL)
    {
        tb_dxgi_display_of(&dxgi->display, dxgi->create_factory, window, display);
    }
    return true;
}

void tb_vk_platform_forget_display(vk_device *device)
{
    vk_dxgi *const dxgi = (vk_dxgi *)device->platform_display;

    if (dxgi == NULL)
    {
        return;
    }
    tb_dxgi_display_forget(&dxgi->display);
    if (dxgi->library != NULL)
    {
        tb_library_close(dxgi->library);
    }
    tb_free(dxgi);
    device->platform_display = NULL;
}
