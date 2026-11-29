/* Vulkan on Windows: the loader is vulkan-1.dll from System32, which GPU
 * drivers install, and windows are Win32 surfaces. */
#include "../vulkan/vk_platform.h"

#include "badger/memory.h"
#include "badger/utf8.h"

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
    wchar_t *const wide = tb_calloc(length, sizeof(*wide));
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
