/* What DXGI calls the formats of the RHI, the same for Direct3D 11 and 12. */
#ifndef TB_RHI_DXGI_FORMAT_H
#define TB_RHI_DXGI_FORMAT_H

#include "badger/rhi.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <dxgiformat.h>

/* DXGI's name of a format; DXGI_FORMAT_UNKNOWN for a value that is none. */
DXGI_FORMAT tb_dxgi_format(tb_rhi_format format);

#endif
