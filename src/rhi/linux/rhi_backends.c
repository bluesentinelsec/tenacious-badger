/* The backends of Linux and the Steam Deck, in the order `auto` tries them:
 * Vulkan, then OpenGL where a GPU or driver has no Vulkan 1.3, and the
 * software renderer where there is neither. */
#include "../opengl/gl_internal.h"
#include "../vulkan/vk_internal.h"

static const tb_rhi_backend_entry tb_rhi_linux_backends[] = {
    {TB_RHI_BACKEND_VULKAN, &tb_rhi_vulkan_backend},
    {TB_RHI_BACKEND_OPENGL, &tb_rhi_gl_backend},
    {TB_RHI_BACKEND_SOFTWARE, &tb_rhi_soft_backend}};

static const tb_rhi_backend_list tb_rhi_linux = {"Linux", tb_rhi_linux_backends,
                                                 sizeof(tb_rhi_linux_backends) /
                                                     sizeof(tb_rhi_linux_backends[0])};

const tb_rhi_backend_list *tb_rhi_platform_backends(void)
{
    return &tb_rhi_linux;
}
