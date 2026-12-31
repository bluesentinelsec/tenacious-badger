/* DLSS Frame Generation on Direct3D 12, through NVIDIA Streamline
 * (streamline_session.h). Streamline makes the swap chain while it runs, and
 * at each present makes the frames between that one and the last, from the
 * textures it was told of, and shows them all in time. */
#include "badger/frame_generator.h"

#include "streamline_abi.h"
#include "streamline_frame.h"
#include "streamline_session.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/rhi_native.h"

/* A frame's camera is told once for each viewport, and the upscaler tells it
 * for the first: this is another. */
#define TB_DLSS_GENERATOR_VIEWPORT 1u

typedef struct tb_dlss_generator
{
    tb_rhi_device *device;
    tb_streamline *session;
    const tb_streamline_functions *functions; /* the session's */
    tb_sl_generation_options_function *set_options;
    tb_sl_generation_state_function *get_state;
    tb_sl_viewport viewport;
    tb_sl_generation_options options; /* as last given */
    uint32_t most;                    /* 0 before it was asked */
    uint32_t minimum_side;            /* of the swap chain, either way */
    bool dynamic;                     /* it can follow the display's rate */
    uint64_t told;                    /* the last frame it was told of; 0 for none */
} tb_dlss_generator;

static bool tb_dlss_generator_fail(tb_frame_generator_error *error, const char *what, int result)
{
    return tb_streamline_fail(error->message, sizeof(error->message), what, result);
}

static bool tb_dlss_generator_available(tb_rhi_device *device, tb_frame_generator_error *error)
{
    return tb_streamline_available(device, error->message, sizeof(error->message));
}

/* ---------------------------------------------------------------------------
 * Starting and stopping.
 * ------------------------------------------------------------------------- */

static bool tb_dlss_generator_start(tb_dlss_generator *generator, tb_frame_generator_error *error)
{
    void *set_options = NULL;
    void *get_state = NULL;
    int result = tb_streamline_supports(generator->session, TB_SL_FEATURE_FRAME_GENERATION);

    if (result != TB_SL_OK)
    {
        return tb_dlss_generator_fail(error, "slIsFeatureSupported", result);
    }
    result = tb_streamline_load_generation(generator->session, true);
    if (result != TB_SL_OK)
    {
        return tb_dlss_generator_fail(error, "slSetFeatureLoaded", result);
    }
    result = tb_streamline_find(generator->session, TB_SL_FEATURE_FRAME_GENERATION,
                                "slDLSSGSetOptions", &set_options);
    if (result != TB_SL_OK)
    {
        return tb_dlss_generator_fail(error, "slDLSSGSetOptions", result);
    }
    result = tb_streamline_find(generator->session, TB_SL_FEATURE_FRAME_GENERATION,
                                "slDLSSGGetState", &get_state);
    if (result != TB_SL_OK)
    {
        return tb_dlss_generator_fail(error, "slDLSSGGetState", result);
    }
    generator->set_options = (tb_sl_generation_options_function *)(uintptr_t)set_options;
    generator->get_state = (tb_sl_generation_state_function *)(uintptr_t)get_state;
    generator->functions = tb_streamline_functions_of(generator->session);
    return true;
}

static void tb_dlss_generator_generate(void *state, uint32_t generated, bool automatic)
{
    tb_dlss_generator *const generator = (tb_dlss_generator *)state;
    tb_sl_generation_options *const options = &generator->options;

    options->mode = TB_SL_GENERATION_OFF;
    if (generated > 0)
    {
        options->mode = TB_SL_GENERATION_ON;
        options->generated = generated;
    }
    if (generated > 0 && automatic)
    {
        options->mode = generator->dynamic ? TB_SL_GENERATION_DYNAMIC : TB_SL_GENERATION_AUTO;
    }
    (void)generator->set_options(&generator->viewport, options);
}

static void tb_dlss_generator_destroy(void *state)
{
    tb_dlss_generator *const generator = (tb_dlss_generator *)state;

    if (generator->set_options != NULL)
    {
        tb_dlss_generator_generate(generator, 0, false);
        (void)generator->functions->free_resources(TB_SL_FEATURE_FRAME_GENERATION,
                                                   &generator->viewport);
    }
    (void)tb_streamline_load_generation(generator->session, false);
    tb_streamline_release(generator->session);
    tb_free(generator);
}

static bool tb_dlss_generator_create(tb_rhi_device *device, struct tb_log *log, void **state,
                                     tb_frame_generator_error *error)
{
    *state = NULL;
    tb_streamline *const session =
        tb_streamline_acquire(device, log, error->message, sizeof(error->message));
    if (session == NULL)
    {
        return false;
    }
    tb_dlss_generator *const generator = (tb_dlss_generator *)tb_calloc(1, sizeof(*generator));
    generator->device = device;
    generator->session = session;
    generator->viewport = TB_LITERAL(tb_sl_viewport){.base = TB_SL_VIEWPORT_BASE,
                                                     .value = TB_DLSS_GENERATOR_VIEWPORT};
    generator->options =
        TB_LITERAL(tb_sl_generation_options){.base = TB_SL_GENERATION_OPTIONS_BASE,
                                             .generated = 1,
                                             .flags = TB_SL_GENERATION_KEEP_RESOURCES,
                                             .reserved = TB_SL_NOT_SET,
                                             .recompose_interface = TB_SL_TRUE};
    if (!tb_dlss_generator_start(generator, error))
    {
        tb_dlss_generator_destroy(generator);
        return false;
    }
    *state = generator;
    return true;
}

/* ---------------------------------------------------------------------------
 * A frame.
 * ------------------------------------------------------------------------- */

static uint32_t tb_dlss_generator_most(void *state, uint32_t width, uint32_t height)
{
    tb_dlss_generator *const generator = (tb_dlss_generator *)state;

    if (generator->most == 0)
    {
        tb_sl_generation_state read = {.base = TB_SL_GENERATION_STATE_BASE};

        if (generator->get_state(&generator->viewport, &read, NULL) != TB_SL_OK)
        {
            return 0;
        }
        generator->most = read.most_generated;
        generator->minimum_side = read.minimum_side;
        generator->dynamic = read.dynamic == TB_SL_TRUE;
    }
    if (width < generator->minimum_side || height < generator->minimum_side)
    {
        return 0;
    }
    return generator->most;
}

/* Give the frame's camera and textures: what a result says went wrong. */
static int tb_dlss_generator_describe(const tb_dlss_generator *generator,
                                      const tb_frame_generator_frame *frame, const void *token,
                                      void *commands, const char **what)
{
    const tb_sl_constants constants = tb_streamline_constants_of(
        TB_TEMPORARY(tb_streamline_view, .view = frame->view, .projection = frame->projection,
                     .clip_to_previous = frame->clip_to_previous, .jitter = frame->jitter,
                     .near_plane = frame->near_plane, .far_plane = frame->far_plane,
                     .output_width = frame->rect.width, .output_height = frame->rect.height,
                     .orthographic = frame->orthographic, .reset = frame->reset));
    const struct
    {
        tb_rhi_texture texture;
        uint32_t buffer;
        bool drawn; /* of the size drawn at, and not of the swap chain's */
    } given[] = {{frame->depth, TB_SL_BUFFER_DEPTH, true},
                 {frame->motion, TB_SL_BUFFER_MOTION, true},
                 {frame->scene, TB_SL_BUFFER_SCENE, false},
                 {frame->interface_opacity, TB_SL_BUFFER_INTERFACE_OPACITY, false}};
    enum
    {
        GIVEN = sizeof(given) / sizeof(given[0])
    };
    tb_sl_resource resources[GIVEN] = {{.base = TB_SL_RESOURCE_BASE}};
    /* The last is the swap chain's own image, told of for the part of it that
     * the camera sees. */
    tb_sl_tag tags[GIVEN + 1] = {{.base = TB_SL_TAG_BASE}};

    for (uint32_t index = 0; index < GIVEN; index++)
    {
        const bool drawn = given[index].drawn;

        resources[index] = tb_streamline_resource(
            generator->device, given[index].texture, TB_RHI_STATE_SHADER_READ,
            drawn ? frame->render_width : frame->output_width,
            drawn ? frame->render_height : frame->output_height);
        tags[index] =
            TB_LITERAL(tb_sl_tag){.base = TB_SL_TAG_BASE,
                                  .resource = &resources[index],
                                  .buffer = given[index].buffer,
                                  .lifecycle = TB_SL_UNTIL_PRESENTED,
                                  .top = drawn ? 0u : (uint32_t)frame->rect.y,
                                  .left = drawn ? 0u : (uint32_t)frame->rect.x,
                                  .width = drawn ? frame->render_width : frame->rect.width,
                                  .height = drawn ? frame->render_height : frame->rect.height};
    }
    tags[GIVEN] = TB_LITERAL(tb_sl_tag){.base = TB_SL_TAG_BASE,
                                        .buffer = TB_SL_BUFFER_SHOWN,
                                        .lifecycle = TB_SL_UNTIL_PRESENTED,
                                        .top = (uint32_t)frame->rect.y,
                                        .left = (uint32_t)frame->rect.x,
                                        .width = frame->rect.width,
                                        .height = frame->rect.height};
    *what = "slSetConstants";
    const int result = generator->functions->set_constants(&constants, token, &generator->viewport);
    if (result != TB_SL_OK)
    {
        return result;
    }
    *what = "slSetTagForFrame";
    return generator->functions->set_tags(token, &generator->viewport, tags, GIVEN + 1, commands);
}

static bool tb_dlss_generator_record(void *state, const tb_frame_generator_frame *frame,
                                     tb_frame_generator_error *error)
{
    tb_dlss_generator *const generator = (tb_dlss_generator *)state;
    const char *what = "slGetNewFrameToken";
    void *token = NULL;

    /* Without Reflex's places in each frame it cannot tell which is presented. */
    if (!tb_streamline_paced(generator->session))
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message),
                            "NVIDIA Reflex, which it needs, is not running");
        return false;
    }
    int result = tb_streamline_token(generator->session, frame->frame, &token);
    if (result != TB_SL_OK)
    {
        return tb_dlss_generator_fail(error, what, result);
    }
    void *const commands = tb_rhi_cmd_begin_native(frame->list);
    result = tb_dlss_generator_describe(generator, frame, token, commands, &what);
    tb_rhi_cmd_end_native(frame->list);
    return result == TB_SL_OK || tb_dlss_generator_fail(error, what, result);
}

static uint32_t tb_dlss_generator_presented(void *state, tb_frame_generator_error *error)
{
    tb_dlss_generator *const generator = (tb_dlss_generator *)state;
    tb_sl_generation_state read = {.base = TB_SL_GENERATION_STATE_BASE};
    const int result = generator->get_state(&generator->viewport, &read, NULL);

    if (result != TB_SL_OK)
    {
        (void)tb_dlss_generator_fail(error, "slDLSSGGetState", result);
        return 0;
    }
    if (generator->options.mode == TB_SL_GENERATION_OFF)
    {
        return 1;
    }
    /* A window that is too small is no fault: `most` says that nothing is made
     * there. */
    if ((read.status & ~TB_SL_GENERATION_TOO_SMALL) != 0)
    {
        /* coverage-off: only a mistake of the engine's reaches it */
        (void)tb_fmt_buffer(error->message, sizeof(error->message),
                            "it cannot work by what it was given (status %u)", read.status);
        return 0;
        /* coverage-on */
    }
    return read.shown > 0 ? read.shown : 1u;
}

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
