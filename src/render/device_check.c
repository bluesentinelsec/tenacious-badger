/* Checks that a change of the graphics device keeps the frame: a frame
 * captured before the change and after, and compared. What the engine's
 * play tests run, on every backend, through a host or a game. */
#include "badger/renderer.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/hash.h"
#include "badger/memory.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

/* A channel's difference that a pixel may have and still be unchanged. */
#define TB_DEVICE_CHECK_CHANNEL_SLACK 4u

/* A switch's frame drawn by the destination may change one pixel in this
 * many, with an average error a pixel of at most TB_DEVICE_CHECK_SWITCH_ERROR. */
#define TB_DEVICE_CHECK_SWITCH_PIXELS 200u
#define TB_DEVICE_CHECK_SWITCH_ERROR 4u

/* A software OpenGL frame may change one pixel in this many, with an error
 * of at most a pixel in TB_DEVICE_CHECK_SOFTWARE_ERROR. */
#define TB_DEVICE_CHECK_SOFTWARE_PIXELS 10000u
#define TB_DEVICE_CHECK_SOFTWARE_ERROR 5u

/* A frame captured: its pixels, owned, and their hash. */
typedef struct tb_device_capture
{
    uint32_t width;
    uint32_t height;
    uint8_t *pixels;
    uint64_t hash;
} tb_device_capture;

/* How two frames differ. */
typedef struct tb_device_difference
{
    size_t pixels;  /* 0 when their sizes differ */
    size_t changed; /* pixels with a channel that differs by over the slack */
    uint64_t error; /* every channel's difference, summed */
} tb_device_difference;

static tb_rhi_result tb_device_check_fail(tb_rhi_error *error, tb_rhi_result result,
                                          const char *message)
{
    if (error != NULL)
    {
        error->result = result;
        (void)tb_fmt_buffer(error->message, sizeof(error->message), "%s", message);
    }
    return result;
}

/* Draw a frame and keep a copy of its pixels. */
static bool tb_device_capture_frame(tb_renderer *renderer, const tb_renderer_device_check *check,
                                    tb_device_capture *capture)
{
    tb_renderer_capture_next_frame(renderer);
    if (!check->draw(check->user))
    {
        return false;
    }
    const uint8_t *const pixels = tb_renderer_captured(renderer, &capture->width, &capture->height);
    if (pixels == NULL)
    {
        return false;
    }
    /* The renderer packs its captured rows: four bytes a pixel, no padding. */
    const size_t bytes = (size_t)capture->width * capture->height * 4u;
    capture->hash = tb_hash_bytes(pixels, bytes);
    capture->pixels = tb_malloc(bytes);
    memcpy(capture->pixels, pixels, bytes);
    return true;
}

static tb_device_difference tb_device_compare(const tb_device_capture *a,
                                              const tb_device_capture *b)
{
    tb_device_difference difference = {0};

    if (a->width != b->width || a->height != b->height)
    {
        return difference;
    }
    difference.pixels = (size_t)a->width * a->height;
    for (size_t pixel = 0; pixel < difference.pixels; pixel++)
    {
        unsigned worst = 0;
        for (size_t channel = 0; channel < 4u; channel++)
        {
            const size_t at = pixel * 4u + channel;
            const unsigned change = (unsigned)abs((int)a->pixels[at] - (int)b->pixels[at]);
            difference.error += change;
            if (change > worst)
            {
                worst = change;
            }
        }
        if (worst > TB_DEVICE_CHECK_CHANNEL_SLACK)
        {
            difference.changed++;
        }
    }
    return difference;
}

/* Switch to the check's backend, draw there, and switch back to the
 * backend the renderer had. */
static tb_rhi_result tb_device_switch(tb_renderer *renderer, const tb_renderer_device_check *check,
                                      const tb_device_capture *before,
                                      tb_renderer_device_report *report, tb_rhi_error *error)
{
    tb_rhi_device_info original = {0};
    tb_rhi_device_options options = check->device;
    tb_renderer_capabilities source = {0};
    tb_renderer_capabilities destination = {0};
    tb_device_capture middle = {0};
    tb_rhi_result result = TB_RHI_OK;

    tb_rhi_device_info_of(tb_renderer_device(renderer), &original);
    tb_renderer_capabilities_of(renderer, &source);
    result = tb_renderer_switch_device(renderer, &options, check->shaders, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    tb_renderer_capabilities_of(renderer, &destination);
    /* A device without the raster lighting mode draws the scene another way
     * (a forward pass, one light, no sky): its frame proves it draws, and
     * is not held to the first. */
    report->switched_compared = source.raster_lighting == destination.raster_lighting;
    if (tb_device_capture_frame(renderer, check, &middle))
    {
        const tb_device_difference difference = tb_device_compare(before, &middle);
        report->switched = middle.hash;
        report->switched_changed = difference.changed;
        const bool near =
            difference.pixels > 0 &&
            difference.changed <= difference.pixels / TB_DEVICE_CHECK_SWITCH_PIXELS &&
            difference.error <= (uint64_t)difference.pixels * TB_DEVICE_CHECK_SWITCH_ERROR;
        const bool close = near || !report->switched_compared;
        if (!close && error != NULL)
        {
            error->result = TB_RHI_UNAVAILABLE;
            (void)tb_fmt_buffer(error->message, sizeof(error->message),
                                "the destination's frame differs from the first: %zu of %zu "
                                "pixels differ by over 4, total channel error %" PRIu64,
                                difference.changed, difference.pixels, difference.error);
        }
        if (!close)
        {
            result = TB_RHI_UNAVAILABLE;
        }
    }
    else
    {
        result = tb_device_check_fail(error, TB_RHI_UNAVAILABLE,
                                      "the destination drew no frame to compare");
    }
    tb_free(middle.pixels);
    options.backend = original.backend;
    tb_rhi_error back = TB_RHI_ERROR_INIT;
    const tb_rhi_result returned =
        tb_renderer_switch_device(renderer, &options, check->shaders, &back);
    if (returned != TB_RHI_OK)
    {
        if (error != NULL)
        {
            *error = back;
        }
        return returned;
    }
    return result;
}

/* Stage the scene's resources on a second device: one with too few
 * sampler slots must be refused, then one like the renderer's taken. */
static tb_rhi_result tb_device_stage(tb_renderer *renderer, const tb_renderer_device_check *check,
                                     tb_rhi_error *error)
{
    tb_rhi_device_info info = {0};
    tb_rhi_device_options options = check->device;
    tb_rhi_device *staged = NULL;

    tb_rhi_device_info_of(tb_renderer_device(renderer), &info);
    options.backend = info.backend;
    options.bindless_resources = info.bindless_resources;
    options.bindless_samplers = 1;
    const tb_rhi_result small =
        tb_renderer_stage_resources(renderer, &options, NULL, &staged, NULL);
    tb_rhi_device_destroy(staged);
    staged = NULL;
    if (small != TB_RHI_UNAVAILABLE)
    {
        return tb_device_check_fail(error, TB_RHI_UNAVAILABLE,
                                    "a destination too small for the scene was not refused");
    }
    options.bindless_samplers = info.bindless_samplers;
    const tb_rhi_result result =
        tb_renderer_stage_resources(renderer, &options, NULL, &staged, error);
    tb_rhi_device_destroy(staged);
    return result;
}

/* Make the check's change. */
static tb_rhi_result tb_device_change(tb_renderer *renderer, const tb_renderer_device_check *check,
                                      const tb_device_capture *before,
                                      tb_renderer_device_report *report, tb_rhi_error *error)
{
    switch (check->change)
    {
    case TB_RENDERER_DEVICE_RECREATE:
        return tb_rhi_device_recreate(tb_renderer_device(renderer), error);
    case TB_RENDERER_DEVICE_SWITCH:
        return tb_device_switch(renderer, check, before, report, error);
    case TB_RENDERER_DEVICE_STAGE:
        return tb_device_stage(renderer, check, error);
    case TB_RENDERER_DEVICE_LOSE:
        tb_rhi_device_report_loss(tb_renderer_device(renderer));
        return tb_renderer_recover_device(renderer, error);
    }
    /* coverage-off: every change is one of the above */
    return tb_device_check_fail(error, TB_RHI_SYSTEM_ERROR, "no such change of the device");
    /* coverage-on */
}

/* Whether the frames before and after match: exactly, or within a software
 * OpenGL rasterizer's variance after a switch back to it. */
static void tb_device_judge(tb_renderer *renderer, const tb_renderer_device_check *check,
                            const tb_device_capture *before, const tb_device_capture *after,
                            tb_renderer_device_report *report)
{
    const tb_device_difference difference = tb_device_compare(before, after);
    tb_rhi_device_info info = {0};

    tb_rhi_device_info_of(tb_renderer_device(renderer), &info);
    report->before = before->hash;
    report->after = after->hash;
    report->pixels = difference.pixels;
    report->changed = difference.changed;
    report->error = difference.error;
    report->tolerant = check->change == TB_RENDERER_DEVICE_SWITCH &&
                       info.backend == TB_RHI_BACKEND_OPENGL && info.software;
    if (report->tolerant)
    {
        report->matches =
            difference.pixels > 0 &&
            difference.changed <= difference.pixels / TB_DEVICE_CHECK_SOFTWARE_PIXELS &&
            difference.error <= (uint64_t)difference.pixels / TB_DEVICE_CHECK_SOFTWARE_ERROR;
        return;
    }
    report->matches = difference.pixels > 0 && difference.error == 0;
}

tb_rhi_result tb_renderer_check_device(tb_renderer *renderer, const tb_renderer_device_check *check,
                                       tb_renderer_device_report *report, tb_rhi_error *error)
{
    tb_renderer_quality saved = TB_RENDERER_QUALITY_INIT;
    tb_device_capture before = {0};
    tb_device_capture after = {0};
    tb_rhi_result result = TB_RHI_OK;

    TB_ASSERT(renderer != NULL && check != NULL && check->draw != NULL && report != NULL);
    *report = (tb_renderer_device_report){0};
    /* Frames drawn one after another are the same only without blending
     * across them. */
    tb_renderer_quality_of(renderer, &saved);
    tb_renderer_quality still = saved;
    still.temporal_aa = false;
    tb_renderer_set_quality(renderer, &still);
    if (!tb_device_capture_frame(renderer, check, &before))
    {
        result = tb_device_check_fail(error, TB_RHI_UNAVAILABLE, "no frame was drawn before");
        goto cleanup;
    }
    result = tb_device_change(renderer, check, &before, report, error);
    if (result != TB_RHI_OK)
    {
        goto cleanup;
    }
    if (!tb_device_capture_frame(renderer, check, &after))
    {
        result = tb_device_check_fail(error, TB_RHI_UNAVAILABLE, "no frame was drawn after");
        goto cleanup;
    }
    tb_device_judge(renderer, check, &before, &after, report);

cleanup:
    tb_free(after.pixels);
    tb_free(before.pixels);
    tb_renderer_set_quality(renderer, &saved);
    return result;
}
