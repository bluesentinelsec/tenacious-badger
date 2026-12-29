/* The backends of a platform the engine does not support: the software renderer,
 * which needs no graphics API, so that a port draws before it has a backend of
 * its own; and the null backend, which every platform has. A port lists its own,
 * in its order of preference, in a source of its own beside win32/, linux/ and
 * macos/; until then, choosing any other is "not implemented". */
#include "../rhi_backend.h"

static const tb_rhi_backend_entry tb_rhi_unsupported_backends[] = {
    {TB_RHI_BACKEND_SOFTWARE, &tb_rhi_soft_backend}};

static const tb_rhi_backend_list tb_rhi_unsupported = {"this platform", tb_rhi_unsupported_backends,
                                                       1};

const tb_rhi_backend_list *tb_rhi_platform_backends(void)
{
    return &tb_rhi_unsupported;
}
