/* DLSS where NVIDIA does not make it: an upscaler that is there to be named,
 * and says that it is unavailable. */
#include "badger/upscaler.h"

#include "badger/fmt.h"

static bool tb_dlss_available(tb_rhi_device *device, tb_upscaler_error *error)
{
    (void)device;
    (void)tb_fmt_buffer(error->message, sizeof(error->message),
                        "NVIDIA DLSS runs on Windows, through Direct3D 12");
    return false;
}

static bool tb_dlss_create(tb_rhi_device *device, struct tb_log *log, void **state,
                           tb_upscaler_error *error)
{
    (void)log;
    *state = NULL;
    return tb_dlss_available(device, error);
}

/* coverage-off: nothing is ever made for these to be called with. */
static void tb_dlss_destroy(void *state)
{
    (void)state;
}

static bool tb_dlss_render_size(void *state, tb_upscaler_mode mode, uint32_t output_width,
                                uint32_t output_height, uint32_t *width, uint32_t *height)
{
    (void)state;
    (void)mode;
    *width = output_width;
    *height = output_height;
    return false;
}

static bool tb_dlss_record(void *state, const tb_upscaler_frame *frame, tb_upscaler_error *error)
{
    (void)state;
    (void)frame;
    return tb_dlss_available(NULL, error);
}
/* coverage-on */

const tb_upscaler *tb_upscaler_dlss(void)
{
    static const tb_upscaler dlss = {.name = "dlss",
                                     .title = "NVIDIA DLSS",
                                     .version = 1,
                                     .available = tb_dlss_available,
                                     .create = tb_dlss_create,
                                     .destroy = tb_dlss_destroy,
                                     .render_size = tb_dlss_render_size,
                                     .record = tb_dlss_record};
    return &dlss;
}
