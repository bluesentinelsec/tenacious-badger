/* What the display a window is on can show, as DXGI knows it: the same for every
 * graphics API that shows a frame there. */
#ifndef TB_RHI_DXGI_DISPLAY_H
#define TB_RHI_DXGI_DISPLAY_H

#include "../rhi_backend.h"

#define WIN32_LEAN_AND_MEAN
#include "../../platform/win32/com.h"
#include <windows.h>

#include <dxgi1_6.h>

/* dxgi.dll's CreateDXGIFactory2. */
typedef HRESULT(WINAPI *tb_dxgi_create_factory)(UINT, REFIID, void **);

/* What was found of a display, kept until it may have changed. Zero is one that
 * was not asked yet. */
typedef struct tb_dxgi_display
{
    IDXGIFactory6 *factory; /* what is asked of displays; NULL until asked */
    HMONITOR monitor;       /* the one `found` tells of */
    tb_rhi_display found;
} tb_dxgi_display;

/* Tell of the display a window is mostly on; all zero where DXGI does not know it. */
void tb_dxgi_display_of(tb_dxgi_display *asked, tb_dxgi_create_factory create_factory,
                        struct tb_window *window, tb_rhi_display *display);

/* Release what was kept, to be asked anew. */
void tb_dxgi_display_forget(tb_dxgi_display *asked);

#endif
