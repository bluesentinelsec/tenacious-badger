/* A picture's motion blur: how far each pixel moves while the shutter is open, the farthest
 * of each square tile of pixels and of the tiles about it, and then the scene's light
 * gathered along it. MotionBlur.hlsl says how. */
#include "renderer_internal.h"
#include "screen_space.h"

#include "badger/assert.h"
#include "badger/platform.h"

/* The motion of each pixel, and its depth. */
#define TB_BLUR_PIXELS_FORMAT TB_RHI_FORMAT_R16G16B16A16_FLOAT
/* The farthest a pixel is spread each way, as a part of the scene's height, and the side of
 * a tile: longer ways would show the places they are made of apart. */
#define TB_BLUR_REACH_LINES 30u
#define TB_BLUR_LEAST_TILE 8u
/* The most frames a shutter is open for: past that, a frame's motion says little of them. */
#define TB_BLUR_MOST_FRAMES 4.0f

/* As MotionBlurPixels.hlsl lays it out. */
typedef struct tb_blur_pixels
{
    tb_mat4 to_previous;
    float size[4];
    tb_vec4 distance;
    tb_vec2 jitter;
    float shutter;
    float most;
    uint32_t depth;
    uint32_t motion;
} tb_blur_pixels;

/* As MotionBlur.hlsl does. */
typedef struct tb_blur_constants
{
    uint32_t scene;
    uint32_t pixels;
    uint32_t around;
    uint32_t sampler;
    float size[4];
    float inverse[2];
    float tile;
    uint32_t count;
    uint32_t last_tile[2];
} tb_blur_constants;

void tb_renderer_set_frame_seconds(tb_renderer *renderer, float seconds)
{
    TB_ASSERT(renderer != NULL);
    TB_ASSERT_MSG(seconds >= 0.0f, "the seconds of a frame, or 0 to measure them");
    renderer->frame_seconds = seconds;
}

float tb_motion_blur_frames(float shutter, double seconds)
{
    const double frames = seconds > 0.0 ? (double)shutter / seconds : 0.0;

    return frames < (double)TB_BLUR_MOST_FRAMES ? (float)frames : TB_BLUR_MOST_FRAMES;
}

uint32_t tb_motion_blur_tile(uint32_t height)
{
    const uint32_t tile = height / TB_BLUR_REACH_LINES;

    return tile < TB_BLUR_LEAST_TILE ? TB_BLUR_LEAST_TILE : tile;
}

static void tb_blur_pixels_execute(const tb_render_graph_pass_context *pass)
{
    const tb_motion_blur_recording *const recording = pass->context;
    const tb_renderer *const renderer = recording->renderer;
    const float width = (float)renderer->render_width;
    const float height = (float)renderer->render_height;
    const tb_blur_pixels constants = {
        .to_previous = recording->to_previous,
        .size = {width, height, 1.0f / width, 1.0f / height},
        .distance = tb_screen_distance(renderer, &recording->projection),
        .jitter = recording->jitter,
        .shutter = recording->frames,
        .most = (float)recording->reach.tile,
        .depth = tb_renderer_picture_index(renderer, pass, recording->depth),
        .motion = tb_renderer_picture_index(renderer, pass, recording->motion)};

    tb_renderer_picture_draw(pass, renderer->blur_pixels_pipeline, &constants, sizeof(constants));
}

static void tb_blur_gather_execute(const tb_render_graph_pass_context *pass)
{
    const tb_motion_blur_recording *const recording = pass->context;
    const tb_renderer *const renderer = recording->renderer;
    const float width = (float)renderer->render_width;
    const float height = (float)renderer->render_height;
    const tb_blur_constants constants = {
        .scene = tb_renderer_picture_index(renderer, pass, recording->scene),
        .pixels = tb_renderer_picture_index(renderer, pass, recording->reach.input),
        .around = tb_renderer_picture_index(renderer, pass, recording->around),
        .sampler = tb_rhi_sampler_index(renderer->device, renderer->canvas_samplers[0]),
        .size = {width, height, 1.0f / width, 1.0f / height},
        .inverse = {1.0f / (float)renderer->scene_rect.width,
                    1.0f / (float)renderer->scene_rect.height},
        .tile = (float)recording->reach.tile,
        .count = renderer->quality.motion_blur_samples,
        .last_tile = {tb_reach_tiles_along(recording->reach.width, recording->reach.tile) - 1u,
                      tb_reach_tiles_along(recording->reach.height, recording->reach.tile) - 1u}};

    tb_renderer_picture_draw(pass, renderer->blur_pipeline, &constants, sizeof(constants));
}

/* How many frames the shutter is open for: 0 for no blur, as after a cut. */
static float tb_blur_begin(tb_renderer *renderer, tb_motion_blur_recording *recording, tb_mat4 clip)
{
    const uint64_t now = tb_platform_clock_nanoseconds();
    const uint64_t before = renderer->blur_drawn;
    const double seconds = renderer->frame_seconds > 0.0f ? (double)renderer->frame_seconds
                                                          : (double)(now - before) * 1e-9;
    tb_mat4 to_world = {0};

    renderer->blur_drawn = now;
    if (before == 0 || !renderer->previous_clip_known || !tb_mat4_inverse(clip, &to_world))
    {
        return 0.0f;
    }
    recording->to_previous = tb_mat4_mul(renderer->previous_clip, to_world);
    return tb_motion_blur_frames(renderer->picture.shutter, seconds);
}

void tb_renderer_motion_blur_record(tb_renderer *renderer, tb_mat4 clip,
                                    tb_motion_blur_recording *recording)
{
    tb_rhi_texture_desc desc = {.format = TB_BLUR_PIXELS_FORMAT,
                                .width = renderer->render_width,
                                .height = renderer->render_height};

    if (renderer->quality.motion_blur_samples == 0 || renderer->picture.shutter <= 0.0f)
    {
        renderer->blur_drawn = 0;
        return;
    }
    recording->renderer = renderer;
    recording->frames = tb_blur_begin(renderer, recording, clip);
    if (recording->frames <= 0.0f)
    {
        return;
    }
    recording->reach = (tb_reach_recording){.width = renderer->render_width,
                                            .height = renderer->render_height,
                                            .tile = tb_motion_blur_tile(renderer->render_height)};
    recording->reach.input = tb_renderer_picture_pass(
        renderer, recording, tb_blur_pixels_execute, "motion blur pixels", &desc,
        (const tb_render_graph_texture[]){recording->depth, recording->motion}, 2);
    recording->around = tb_renderer_reach_record(renderer, &recording->reach);
    desc = (tb_rhi_texture_desc){.format = TB_RENDERER_SCENE_FORMAT,
                                 .width = renderer->scene_rect.width,
                                 .height = renderer->scene_rect.height};
    recording->output =
        tb_renderer_picture_pass(renderer, recording, tb_blur_gather_execute, "motion blur", &desc,
                                 (const tb_render_graph_texture[]){
                                     recording->scene, recording->reach.input, recording->around},
                                 3);
}

/* ---------------------------------------------------------------------------
 * The renderer's part.
 * ------------------------------------------------------------------------- */

tb_rhi_result tb_renderer_motion_blur_create(tb_renderer *renderer, tb_rhi_error *error)
{
    tb_rhi_result result = TB_RHI_OK;

    if (!renderer->deferred)
    {
        return TB_RHI_OK;
    }
    result = tb_renderer_picture_pipeline(renderer, "/Engine/Private/MotionBlurPixels.hlsl",
                                          "motion blur pixels", TB_BLUR_PIXELS_FORMAT,
                                          &renderer->blur_pixels_pipeline, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    return tb_renderer_picture_pipeline(renderer, "/Engine/Private/MotionBlur.hlsl", "motion blur",
                                        TB_RENDERER_SCENE_FORMAT, &renderer->blur_pipeline, error);
}

void tb_renderer_motion_blur_destroy(tb_renderer *renderer)
{
    tb_rhi_pipeline_destroy(renderer->device, renderer->blur_pixels_pipeline);
    tb_rhi_pipeline_destroy(renderer->device, renderer->blur_pipeline);
}
