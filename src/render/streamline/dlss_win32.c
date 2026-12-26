/* DLSS Super Resolution and Ray Reconstruction on Direct3D 12, through NVIDIA
 * Streamline (streamline_session.h). */
#include "badger/upscaler.h"

#include "streamline_abi.h"
#include "streamline_session.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/rhi_native.h"

#include <math.h>

/* The most textures a frame is told of by. */
#define TB_DLSS_TAGS 8u
/* Meters to the end of a view that has none, which Streamline must be told. */
#define TB_DLSS_NO_END 1.0e8f

typedef struct tb_dlss
{
    tb_rhi_device *device;
    tb_streamline *session;
    const tb_streamline_functions *functions; /* the session's */
    tb_sl_dlss_optimal_function *optimal;
    tb_sl_dlss_options_function *set_options;
    tb_sl_viewport viewport;
    tb_sl_dlss_options options; /* as last given; a mode of 0 for none */
    /* Ray Reconstruction, which draws in DLSS's place where rays are noisy. */
    tb_sl_reconstruction_options_function *set_reconstruction; /* NULL where it cannot run */
    bool reconstructing;                                       /* the last frame */
    /* The size last asked for, and what DLSS answered. */
    tb_upscaler_mode asked_mode;
    uint32_t asked_width;
    uint32_t asked_height;
    uint32_t render_width; /* 0 for none */
    uint32_t render_height;
} tb_dlss;

static bool tb_dlss_fail(tb_upscaler_error *error, const char *what, int result)
{
    return tb_streamline_fail(error->message, sizeof(error->message), what, result);
}

static bool tb_dlss_available(tb_rhi_device *device, tb_upscaler_error *error)
{
    return tb_streamline_available(device, error->message, sizeof(error->message));
}

/* ---------------------------------------------------------------------------
 * Starting and stopping.
 * ------------------------------------------------------------------------- */

/* Find Ray Reconstruction, which a program may ship without. */
static void tb_dlss_find_reconstruction(tb_dlss *dlss)
{
    void *set_options = NULL;

    if (tb_streamline_supports(dlss->session, TB_SL_FEATURE_RAY_RECONSTRUCTION) == TB_SL_OK &&
        tb_streamline_find(dlss->session, TB_SL_FEATURE_RAY_RECONSTRUCTION, "slDLSSDSetOptions",
                           &set_options) == TB_SL_OK)
    {
        dlss->set_reconstruction = (tb_sl_reconstruction_options_function *)(uintptr_t)set_options;
    }
}

static bool tb_dlss_start(tb_dlss *dlss, tb_upscaler_error *error)
{
    void *optimal = NULL;
    void *set_options = NULL;
    int result = tb_streamline_supports(dlss->session, TB_SL_FEATURE_DLSS);

    if (result != TB_SL_OK)
    {
        return tb_dlss_fail(error, "slIsFeatureSupported", result);
    }
    result =
        tb_streamline_find(dlss->session, TB_SL_FEATURE_DLSS, "slDLSSGetOptimalSettings", &optimal);
    if (result != TB_SL_OK)
    {
        return tb_dlss_fail(error, "slDLSSGetOptimalSettings", result);
    }
    result =
        tb_streamline_find(dlss->session, TB_SL_FEATURE_DLSS, "slDLSSSetOptions", &set_options);
    if (result != TB_SL_OK)
    {
        return tb_dlss_fail(error, "slDLSSSetOptions", result);
    }
    dlss->optimal = (tb_sl_dlss_optimal_function *)(uintptr_t)optimal;
    dlss->set_options = (tb_sl_dlss_options_function *)(uintptr_t)set_options;
    dlss->functions = tb_streamline_functions_of(dlss->session);
    tb_dlss_find_reconstruction(dlss);
    return true;
}

static uint32_t tb_dlss_running(const tb_dlss *dlss)
{
    return dlss->reconstructing ? TB_SL_FEATURE_RAY_RECONSTRUCTION : TB_SL_FEATURE_DLSS;
}

static void tb_dlss_destroy(void *state)
{
    tb_dlss *const dlss = state;

    if (dlss->functions != NULL)
    {
        (void)dlss->functions->free_resources(tb_dlss_running(dlss), &dlss->viewport);
    }
    tb_streamline_release(dlss->session);
    tb_free(dlss);
}

static bool tb_dlss_create(tb_rhi_device *device, struct tb_log *log, void **state,
                           tb_upscaler_error *error)
{
    *state = NULL;
    tb_streamline *const session =
        tb_streamline_acquire(device, log, error->message, sizeof(error->message));
    if (session == NULL)
    {
        return false;
    }
    tb_dlss *const dlss = tb_calloc(1, sizeof(*dlss));
    dlss->device = device;
    dlss->session = session;
    dlss->viewport = (tb_sl_viewport){.base = TB_SL_VIEWPORT_BASE};
    if (!tb_dlss_start(dlss, error))
    {
        tb_dlss_destroy(dlss);
        return false;
    }
    *state = dlss;
    return true;
}

/* ---------------------------------------------------------------------------
 * A frame.
 * ------------------------------------------------------------------------- */

static tb_sl_dlss_options tb_dlss_options_of(tb_upscaler_mode mode, uint32_t width, uint32_t height)
{
    static const uint32_t modes[TB_UPSCALER_MODE_COUNT] = {
        [TB_UPSCALER_MODE_NATIVE] = TB_SL_DLSS_MODE_DLAA,
        [TB_UPSCALER_MODE_QUALITY] = TB_SL_DLSS_MODE_QUALITY,
        [TB_UPSCALER_MODE_BALANCED] = TB_SL_DLSS_MODE_BALANCED,
        [TB_UPSCALER_MODE_PERFORMANCE] = TB_SL_DLSS_MODE_PERFORMANCE,
        [TB_UPSCALER_MODE_ULTRA_PERFORMANCE] = TB_SL_DLSS_MODE_ULTRA_PERFORMANCE};

    /* The scene's light is linear and without an upper limit, and nothing
     * here measures its exposure: DLSS does. */
    return (tb_sl_dlss_options){.base = TB_SL_DLSS_OPTIONS_BASE,
                                .mode = modes[mode],
                                .output_width = width,
                                .output_height = height,
                                .pre_exposure = 1.0f,
                                .exposure_scale = 1.0f,
                                .hdr = TB_SL_TRUE,
                                .automatic_exposure = TB_SL_TRUE};
}

static bool tb_dlss_render_size(void *state, tb_upscaler_mode mode, uint32_t output_width,
                                uint32_t output_height, uint32_t *width, uint32_t *height)
{
    tb_dlss *const dlss = state;

    TB_ASSERT((size_t)mode < TB_UPSCALER_MODE_COUNT);
    if (mode != dlss->asked_mode || output_width != dlss->asked_width ||
        output_height != dlss->asked_height)
    {
        const tb_sl_dlss_options options = tb_dlss_options_of(mode, output_width, output_height);
        tb_sl_dlss_optimal optimal = {.base = TB_SL_DLSS_OPTIMAL_BASE};
        const bool answered = dlss->optimal(&options, &optimal) == TB_SL_OK;

        dlss->asked_mode = mode;
        dlss->asked_width = output_width;
        dlss->asked_height = output_height;
        dlss->render_width = answered ? optimal.width : 0u;
        dlss->render_height = answered ? optimal.height : 0u;
    }
    *width = dlss->render_width;
    *height = dlss->render_height;
    return dlss->render_width != 0 && dlss->render_height != 0;
}

/* A camera's matrices have inverses; one that has none is left out. */
static tb_mat4 tb_dlss_inverse(tb_mat4 matrix)
{
    tb_mat4 inverse = tb_mat4_identity();

    if (!tb_mat4_inverse(matrix, &inverse))
    {
        return tb_mat4_identity();
    }
    return inverse;
}

static tb_sl_constants tb_dlss_constants_of(const tb_upscaler_frame *frame)
{
    const tb_mat4 camera = tb_dlss_inverse(frame->view);
    /* A projection's second diagonal is the cotangent of half its angle. */
    const float cotangent = frame->projection.columns[1].y;
    const char reset = frame->reset ? TB_SL_TRUE : TB_SL_FALSE;
    const char orthographic = frame->orthographic ? TB_SL_TRUE : TB_SL_FALSE;

    return (tb_sl_constants){
        .base = TB_SL_CONSTANTS_BASE,
        .view_to_clip = frame->projection,
        .clip_to_view = tb_dlss_inverse(frame->projection),
        .clip_to_lens = tb_mat4_identity(),
        .clip_to_previous = frame->clip_to_previous,
        .previous_to_clip = tb_dlss_inverse(frame->clip_to_previous),
        /* As the engine's: how far the picture was moved, y down. A wrong
         * sign is a softer picture and no error: tests/render/dlss_d3d12_test.c
         * measures it. */
        .jitter = frame->jitter,
        .motion_scale = {1.0f, 1.0f},
        .camera_position = {camera.columns[3].x, camera.columns[3].y, camera.columns[3].z},
        .camera_up = {camera.columns[1].x, camera.columns[1].y, camera.columns[1].z},
        .camera_right = {camera.columns[0].x, camera.columns[0].y, camera.columns[0].z},
        .camera_forward = {-camera.columns[2].x, -camera.columns[2].y, -camera.columns[2].z},
        .near_plane = frame->near_plane,
        .far_plane = frame->far_plane > 0.0f ? frame->far_plane : TB_DLSS_NO_END,
        .field_of_view = frame->orthographic ? 0.0f : 2.0f * atanf(1.0f / cotangent),
        .aspect_ratio = (float)frame->output_width / (float)frame->output_height,
        .motion_invalid = TB_SL_INVALID_FLOAT,
        .depth_inverted = TB_SL_TRUE,
        .camera_motion_included = TB_SL_TRUE,
        .motion_3d = TB_SL_FALSE,
        .reset = reset,
        .orthographic = orthographic,
        .motion_dilated = TB_SL_FALSE,
        .motion_jittered = TB_SL_FALSE,
        .minimum_relative_depth = 40.0f};
}

/* A texture as Streamline is told of it. */
static tb_sl_resource tb_dlss_resource(const tb_dlss *dlss, tb_rhi_texture texture,
                                       tb_rhi_state state, uint32_t width, uint32_t height)
{
    return (tb_sl_resource){.base = TB_SL_RESOURCE_BASE,
                            .native = tb_rhi_native_texture(dlss->device, texture),
                            .state = tb_rhi_native_state(dlss->device, state),
                            .width = width,
                            .height = height};
}

/* Give the frame's constants and textures: what a result says went wrong. */
static int tb_dlss_describe(const tb_dlss *dlss, const tb_upscaler_frame *frame, const void *token,
                            void *commands, const char **what)
{
    const uint32_t width = frame->render_width;
    const uint32_t height = frame->render_height;
    const tb_sl_constants constants = tb_dlss_constants_of(frame);
    tb_sl_resource color =
        tb_dlss_resource(dlss, frame->color, TB_RHI_STATE_SHADER_READ, width, height);
    tb_sl_resource depth =
        tb_dlss_resource(dlss, frame->depth, TB_RHI_STATE_SHADER_READ, width, height);
    tb_sl_resource motion =
        tb_dlss_resource(dlss, frame->motion, TB_RHI_STATE_SHADER_READ, width, height);
    tb_sl_resource output = tb_dlss_resource(dlss, frame->output, TB_RHI_STATE_STORAGE,
                                             frame->output_width, frame->output_height);
    tb_sl_resource guides[4] = {{.base = TB_SL_RESOURCE_BASE}};
    tb_sl_tag tags[TB_DLSS_TAGS] = {
        {.resource = &color, .buffer = TB_SL_BUFFER_INPUT_COLOR},
        {.resource = &depth, .buffer = TB_SL_BUFFER_DEPTH},
        {.resource = &motion, .buffer = TB_SL_BUFFER_MOTION},
        {.resource = &output, .buffer = TB_SL_BUFFER_OUTPUT_COLOR},
        {.resource = &guides[0], .buffer = TB_SL_BUFFER_ALBEDO},
        {.resource = &guides[1], .buffer = TB_SL_BUFFER_SPECULAR_ALBEDO},
        {.resource = &guides[2], .buffer = TB_SL_BUFFER_NORMAL_ROUGHNESS},
        {.resource = &guides[3], .buffer = TB_SL_BUFFER_SPECULAR_DISTANCE}};
    uint32_t count = 4;

    if (frame->noisy)
    {
        const tb_rhi_texture textures[4] = {frame->diffuse_albedo, frame->specular_albedo,
                                            frame->normal_roughness, frame->specular_distance};
        const uint32_t given = frame->specular_distance.generation != 0 ? 4u : 3u;
        for (uint32_t guide = 0; guide < given; guide++)
        {
            guides[guide] =
                tb_dlss_resource(dlss, textures[guide], TB_RHI_STATE_SHADER_READ, width, height);
        }
        count += given;
    }
    for (uint32_t index = 0; index < count; index++)
    {
        tags[index].base = (tb_sl_base)TB_SL_TAG_BASE;
        tags[index].lifecycle = TB_SL_UNTIL_EVALUATED;
        tags[index].width = tags[index].resource->width;
        tags[index].height = tags[index].resource->height;
    }
    *what = "slSetConstants";
    const int result = dlss->functions->set_constants(&constants, token, &dlss->viewport);
    if (result != TB_SL_OK)
    {
        return result;
    }
    *what = "slSetTagForFrame";
    return dlss->functions->set_tags(token, &dlss->viewport, tags, count, commands);
}

/* Free what DLSS made for a size, once the GPU has done with it. DLSS would
 * replace it by itself, and destroy it frames later; Streamline 2.14.16 faults
 * when it is shut down in between. */
static void tb_dlss_free_feature(tb_dlss *dlss)
{
    if (dlss->options.mode == 0)
    {
        return;
    }
    (void)tb_rhi_wait_idle(dlss->device);
    (void)dlss->functions->free_resources(tb_dlss_running(dlss), &dlss->viewport);
}

static bool tb_dlss_denoises(void *state)
{
    const tb_dlss *const dlss = state;

    return dlss->set_reconstruction != NULL;
}

/* Ray Reconstruction's options, which hold the camera, and so are given each
 * frame. */
static int tb_dlss_give_camera(const tb_dlss *dlss, const tb_upscaler_frame *frame)
{
    const tb_sl_dlss_options *const like = &dlss->options;
    const tb_sl_reconstruction_options options = {.base = TB_SL_RECONSTRUCTION_OPTIONS_BASE,
                                                  .mode = like->mode,
                                                  .output_width = like->output_width,
                                                  .output_height = like->output_height,
                                                  .pre_exposure = like->pre_exposure,
                                                  .exposure_scale = like->exposure_scale,
                                                  .hdr = like->hdr,
                                                  .normal_roughness_mode = TB_SL_ROUGHNESS_PACKED,
                                                  .world_to_camera = frame->view,
                                                  .camera_to_world = tb_dlss_inverse(frame->view)};

    return dlss->set_reconstruction(&dlss->viewport, &options);
}

static bool tb_dlss_record(void *state, const tb_upscaler_frame *frame, tb_upscaler_error *error)
{
    tb_dlss *const dlss = state;
    const tb_sl_dlss_options options =
        tb_dlss_options_of(frame->mode, frame->output_width, frame->output_height);
    const tb_sl_base *const inputs[] = {&dlss->viewport.base};
    void *token = NULL;
    const char *what = "slDLSSSetOptions";
    int result = TB_SL_OK;

    if (options.mode != dlss->options.mode || options.output_width != dlss->options.output_width ||
        options.output_height != dlss->options.output_height ||
        frame->noisy != dlss->reconstructing)
    {
        tb_dlss_free_feature(dlss);
        dlss->reconstructing = frame->noisy;
        result = dlss->set_options(&dlss->viewport, &options);
        if (result != TB_SL_OK)
        {
            return tb_dlss_fail(error, what, result);
        }
        dlss->options = options;
    }
    if (dlss->reconstructing)
    {
        result = tb_dlss_give_camera(dlss, frame);
        if (result != TB_SL_OK)
        {
            return tb_dlss_fail(error, "slDLSSDSetOptions", result);
        }
    }
    result = tb_streamline_token(dlss->session, frame->frame, &token);
    if (result != TB_SL_OK)
    {
        return tb_dlss_fail(error, "slGetNewFrameToken", result);
    }
    void *const commands = tb_rhi_cmd_begin_native(frame->list);
    result = tb_dlss_describe(dlss, frame, token, commands, &what);
    if (result == TB_SL_OK)
    {
        what = "slEvaluateFeature";
        result = dlss->functions->evaluate(tb_dlss_running(dlss), token,
                                           (const tb_sl_base **)(uintptr_t)inputs, 1, commands);
    }
    tb_rhi_cmd_end_native(frame->list);
    /* Out of video memory is a warning: it ran, slowly. */
    return result == TB_SL_OK || result == TB_SL_WARN_OUT_OF_VIDEO_MEMORY ||
           tb_dlss_fail(error, what, result);
}

const tb_upscaler *tb_upscaler_dlss(void)
{
    static const tb_upscaler dlss = {.name = "dlss",
                                     .title = "NVIDIA DLSS",
                                     .version = 1,
                                     .available = tb_dlss_available,
                                     .create = tb_dlss_create,
                                     .destroy = tb_dlss_destroy,
                                     .render_size = tb_dlss_render_size,
                                     .record = tb_dlss_record,
                                     .denoises = tb_dlss_denoises};
    return &dlss;
}
