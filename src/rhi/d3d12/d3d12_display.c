/* What the display a window is on can show, from DXGI, and how bright Windows
 * draws white on it, from the display configuration. */
#include "d3d12_internal.h"

#include "badger/memory.h"
#include "badger/window.h"

#include <string.h>

/* coverage-off: what is found depends on the display, and a machine that tests
 * run on may have none */

/* Nits to a thousand of DISPLAYCONFIG_SDR_WHITE_LEVEL's units. */
#define TB_D3D12_NITS_PER_WHITE_LEVEL (80.0f / 1000.0f)

/* The path of a display by the name GDI gives it; false for none. */
static bool tb_d3d12_display_path(const WCHAR *name, const DISPLAYCONFIG_PATH_INFO *paths,
                                  UINT32 count, DISPLAYCONFIG_PATH_INFO *found)
{
    for (UINT32 index = 0; index < count; index++)
    {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source = {0};
        source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        source.header.size = sizeof(source);
        source.header.adapterId = paths[index].sourceInfo.adapterId;
        source.header.id = paths[index].sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&source.header) == ERROR_SUCCESS &&
            wcsncmp(source.viewGdiDeviceName, name, CCHDEVICENAME) == 0)
        {
            *found = paths[index];
            return true;
        }
    }
    return false;
}

/* How many nits Windows shows a white of SDR at on a display in its HDR mode,
 * which its owner sets; 0 where it does not say. */
static float tb_d3d12_sdr_white(const WCHAR *name)
{
    DISPLAYCONFIG_SDR_WHITE_LEVEL level = {0};
    DISPLAYCONFIG_PATH_INFO found = {0};
    DISPLAYCONFIG_PATH_INFO *paths = NULL;
    DISPLAYCONFIG_MODE_INFO *modes = NULL;
    UINT32 path_count = 0;
    UINT32 mode_count = 0;
    float nits = 0.0f;

    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &path_count, &mode_count) !=
            ERROR_SUCCESS ||
        path_count == 0 || mode_count == 0)
    {
        return 0.0f;
    }
    paths = tb_calloc(path_count, sizeof(*paths));
    modes = tb_calloc(mode_count, sizeof(*modes));
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &path_count, paths, &mode_count, modes, NULL) ==
            ERROR_SUCCESS &&
        tb_d3d12_display_path(name, paths, path_count, &found))
    {
        level.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL;
        level.header.size = sizeof(level);
        level.header.adapterId = found.targetInfo.adapterId;
        level.header.id = found.targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&level.header) == ERROR_SUCCESS)
        {
            nits = (float)level.SDRWhiteLevel * TB_D3D12_NITS_PER_WHITE_LEVEL;
        }
    }
    tb_free(modes);
    tb_free(paths);
    return nits;
}

/* Read the output of a monitor, if this is it. */
static bool tb_d3d12_read_output(IDXGIOutput *output, HMONITOR monitor, tb_rhi_display *display)
{
    IDXGIOutput6 *output6 = NULL;
    DXGI_OUTPUT_DESC1 desc = {0};
    bool found = false;

    if (FAILED(IDXGIOutput_QueryInterface(output, &IID_IDXGIOutput6, (void **)&output6)))
    {
        return false;
    }
    if (SUCCEEDED(IDXGIOutput6_GetDesc1(output6, &desc)) && desc.Monitor == monitor)
    {
        found = true;
        display->hdr = desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
        display->peak = display->hdr ? desc.MaxLuminance : 0.0f;
        display->sdr_white = display->hdr ? tb_d3d12_sdr_white(desc.DeviceName) : 0.0f;
    }
    (void)IDXGIOutput6_Release(output6);
    return found;
}

/* Look for a monitor among every adapter's outputs: on a laptop with two GPUs,
 * the display may be the other's. */
static void tb_d3d12_find_display(IDXGIFactory6 *factory, HMONITOR monitor, tb_rhi_display *display)
{
    IDXGIAdapter1 *adapter = NULL;
    bool found = false;

    for (UINT which = 0; !found && SUCCEEDED(IDXGIFactory6_EnumAdapters1(factory, which, &adapter));
         which++)
    {
        IDXGIOutput *output = NULL;
        for (UINT index = 0;
             !found && SUCCEEDED(IDXGIAdapter1_EnumOutputs(adapter, index, &output)); index++)
        {
            found = tb_d3d12_read_output(output, monitor, display);
            (void)IDXGIOutput_Release(output);
        }
        (void)IDXGIAdapter1_Release(adapter);
    }
}

void tb_d3d12_display_of(void *state, struct tb_window *window, tb_rhi_display *display)
{
    tb_d3d12_device *const device = state;
    tb_window_native native = {0};
    HMONITOR monitor = NULL;

    *display = (tb_rhi_display){0};
    tb_window_native_of(window, &native);
    if (native.backend != TB_WINDOW_BACKEND_WIN32)
    {
        return;
    }
    monitor = MonitorFromWindow((HWND)native.window, MONITOR_DEFAULTTONEAREST);
    /* A factory goes stale when a display comes, goes or changes its mode. */
    if (device->display_factory != NULL && !IDXGIFactory6_IsCurrent(device->display_factory))
    {
        (void)IDXGIFactory6_Release(device->display_factory);
        device->display_factory = NULL;
    }
    if (device->display_factory == NULL)
    {
        if (FAILED(
                device->create_factory(0, &IID_IDXGIFactory6, (void **)&device->display_factory)))
        {
            device->display_factory = NULL;
            return;
        }
        device->display_monitor = NULL;
    }
    if (monitor != device->display_monitor)
    {
        device->display = (tb_rhi_display){0};
        tb_d3d12_find_display(device->display_factory, monitor, &device->display);
        device->display_monitor = monitor;
    }
    *display = device->display;
}

/* coverage-on */

void tb_d3d12_forget_display(tb_d3d12_device *device)
{
    if (device->display_factory != NULL)
    {
        (void)IDXGIFactory6_Release(device->display_factory);
        device->display_factory = NULL;
    }
}
