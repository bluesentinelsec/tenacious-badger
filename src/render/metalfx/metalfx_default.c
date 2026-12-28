/* MetalFX where Apple does not make it: an upscaler that is there to be named,
 * and says that it is unavailable. */
#include "badger/upscaler.h"

#include "badger/fmt.h"

static bool tb_metalfx_available(tb_rhi_device *device, tb_upscaler_error *error)
{
    (void)device;
    (void)tb_fmt_buffer(error->message, sizeof(error->message),
                        "Apple MetalFX runs on macOS, through Metal");
    return false;
}

static bool tb_metalfx_create(tb_rhi_device *device, struct tb_log *log, void **state,
                              tb_upscaler_error *error)
{
    (void)log;
    *state = NULL;
    return tb_metalfx_available(device, error);
}

/* coverage-off: nothing is ever made for these to be called with. */
static void tb_metalfx_destroy(void *state)
{
    (void)state;
}

static bool tb_metalfx_render_size(void *state, tb_upscaler_mode mode, uint32_t output_width,
                                   uint32_t output_height, uint32_t *width, uint32_t *height)
{
    (void)state;
    (void)mode;
    *width = output_width;
    *height = output_height;
    return false;
}

static bool tb_metalfx_record(void *state, const tb_upscaler_frame *frame, tb_upscaler_error *error)
{
    (void)state;
    (void)frame;
    return tb_metalfx_available(NULL, error);
}
/* coverage-on */

const tb_upscaler *tb_upscaler_metalfx(void)
{
    static const tb_upscaler metalfx = {.name = "metalfx",
                                        .title = "Apple MetalFX",
                                        .version = 1,
                                        .by_name_only = true,
                                        .available = tb_metalfx_available,
                                        .create = tb_metalfx_create,
                                        .destroy = tb_metalfx_destroy,
                                        .render_size = tb_metalfx_render_size,
                                        .record = tb_metalfx_record};
    return &metalfx;
}
