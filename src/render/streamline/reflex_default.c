/* Reflex where NVIDIA does not make it: a reducer that is there to be named,
 * and says that it is unavailable. */
#include "badger/latency.h"

#include "badger/fmt.h"

static bool tb_reflex_available(tb_rhi_device *device, tb_latency_error *error)
{
    (void)device;
    (void)tb_fmt_buffer(error->message, sizeof(error->message),
                        "NVIDIA Reflex runs on Windows, through Direct3D 12");
    return false;
}

static bool tb_reflex_create(tb_rhi_device *device, struct tb_log *log, void **state,
                             tb_latency_error *error)
{
    (void)log;
    *state = NULL;
    return tb_reflex_available(device, error);
}

/* coverage-off: nothing is ever made for these to be called with. */
static void tb_reflex_destroy(void *state)
{
    (void)state;
}

static void tb_reflex_set_mode(void *state, tb_latency_mode mode)
{
    (void)state;
    (void)mode;
}

static void tb_reflex_sleep(void *state, uint64_t frame)
{
    (void)state;
    (void)frame;
}

static void tb_reflex_mark(void *state, uint64_t frame, tb_latency_marker marker)
{
    (void)state;
    (void)frame;
    (void)marker;
}

static bool tb_reflex_report(void *state, tb_latency_report *report)
{
    (void)state;
    *report = TB_LITERAL(tb_latency_report){0};
    return false;
}
/* coverage-on */

const tb_latency_reducer *tb_latency_reflex(void)
{
    static const tb_latency_reducer reflex = {.name = "reflex",
                                              .title = "NVIDIA Reflex",
                                              .version = 1,
                                              .available = tb_reflex_available,
                                              .create = tb_reflex_create,
                                              .destroy = tb_reflex_destroy,
                                              .set_mode = tb_reflex_set_mode,
                                              .sleep = tb_reflex_sleep,
                                              .mark = tb_reflex_mark,
                                              .report = tb_reflex_report};
    return &reflex;
}
