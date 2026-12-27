/* DLSS Frame Generation where NVIDIA does not make it: a generator that is
 * there to be named, and says that it is unavailable. */
#include "badger/frame_generator.h"

#include "badger/fmt.h"

static bool tb_dlss_generator_available(tb_rhi_device *device, tb_frame_generator_error *error)
{
    (void)device;
    (void)tb_fmt_buffer(error->message, sizeof(error->message),
                        "NVIDIA DLSS Frame Generation runs on Windows, through Direct3D 12");
    return false;
}

static bool tb_dlss_generator_create(tb_rhi_device *device, struct tb_log *log, void **state,
                                     tb_frame_generator_error *error)
{
    (void)log;
    *state = NULL;
    return tb_dlss_generator_available(device, error);
}

/* coverage-off: nothing is ever made for these to be called with. */
static void tb_dlss_generator_destroy(void *state)
{
    (void)state;
}

static uint32_t tb_dlss_generator_most(void *state, uint32_t width, uint32_t height)
{
    (void)state;
    (void)width;
    (void)height;
    return 0;
}

static void tb_dlss_generator_generate(void *state, uint32_t generated, bool automatic)
{
    (void)state;
    (void)generated;
    (void)automatic;
}

static bool tb_dlss_generator_record(void *state, const tb_frame_generator_frame *frame,
                                     tb_frame_generator_error *error)
{
    (void)state;
    (void)frame;
    return tb_dlss_generator_available(NULL, error);
}

static uint32_t tb_dlss_generator_presented(void *state, tb_frame_generator_error *error)
{
    (void)state;
    (void)tb_dlss_generator_available(NULL, error);
    return 0;
}
/* coverage-on */

const tb_frame_generator *tb_frame_generator_dlss(void)
{
    static const tb_frame_generator dlss = {.name = "dlss",
                                            .title = "NVIDIA DLSS Frame Generation",
                                            .version = 1,
                                            .available = tb_dlss_generator_available,
                                            .create = tb_dlss_generator_create,
                                            .destroy = tb_dlss_generator_destroy,
                                            .most = tb_dlss_generator_most,
                                            .generate = tb_dlss_generator_generate,
                                            .record = tb_dlss_generator_record,
                                            .presented = tb_dlss_generator_presented};
    return &dlss;
}
