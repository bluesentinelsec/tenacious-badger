/* A GPU buffer is made with no scene, no renderer and no window: the RHI
 * is all this program names. The device is the null backend's, which every
 * build has and which needs no GPU: it keeps a buffer's bytes in memory,
 * so the same calls run on a machine with no graphics at all. */
#include "badger/fmt.h"
#include "badger/rhi.h"

#include <stddef.h>
#include <stdlib.h>

/* A triangle's corners: what a vertex buffer holds. */
static const float triangle[] = {0.0f, 0.5f, 0.0f, -0.5f, -0.5f, 0.0f, 0.5f, -0.5f, 0.0f};

int main(void)
{
    tb_rhi_device *device = NULL;
    tb_rhi_buffer buffer = {0};
    tb_rhi_buffer_desc made = {0};
    tb_rhi_device_info info = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    int status = EXIT_FAILURE;

    if (tb_rhi_device_create(&(tb_rhi_device_options){.backend = TB_RHI_BACKEND_NULL}, &device,
                             &error) != TB_RHI_OK)
    {
        (void)tb_fmt_print_error("isolation_gpu_buffer: no device: %s\n", error.message);
        return EXIT_FAILURE;
    }
    if (tb_rhi_buffer_create(device,
                             &(tb_rhi_buffer_desc){.size = sizeof(triangle),
                                                   .usage = TB_RHI_BUFFER_VERTEX,
                                                   .memory = TB_RHI_MEMORY_UPLOAD,
                                                   .name = "triangle"},
                             &buffer, &error) != TB_RHI_OK)
    {
        (void)tb_fmt_print_error("isolation_gpu_buffer: no buffer: %s\n", error.message);
        goto cleanup;
    }
    tb_rhi_buffer_write(device, buffer, 0, triangle, sizeof(triangle));
    tb_rhi_buffer_desc_of(device, buffer, &made);
    tb_rhi_device_info_of(device, &info);
    if (made.size != sizeof(triangle) || made.usage != TB_RHI_BUFFER_VERTEX ||
        info.backend != TB_RHI_BACKEND_NULL)
    {
        (void)tb_fmt_print_error("isolation_gpu_buffer: the buffer is not as it was made\n");
        goto cleanup;
    }
    (void)tb_fmt_print("isolation_gpu_buffer: a vertex buffer of %llu bytes on the %s backend\n",
                       (unsigned long long)made.size, tb_rhi_backend_name(info.backend));
    status = EXIT_SUCCESS;

cleanup:
    tb_rhi_buffer_destroy(device, buffer);
    tb_rhi_device_destroy(device);
    return status;
}
