/* A picture's depth of field: the scene at half its size with how far each pixel is spread,
 * the light of every point spread over a disc, and the scene with what is out of focus put
 * in the place of what was sharp. LensBlur.hlsl says how. */
#include "renderer_internal.h"
#include "screen_space.h"

#define TB_LENS_FORMAT TB_RHI_FORMAT_R16G16B16A16_FLOAT
#define TB_LENS_REACH_FORMAT TB_RHI_FORMAT_R16G16_FLOAT
/* The farthest that a pixel is spread each way, as a part of the picture's height, and the
 * side of a tile: a wider disc would show the places it is made of. */
#define TB_LENS_REACH_LINES 36u
#define TB_LENS_LEAST_TILE 4u

/* As LensBlurHalf.hlsl lays it out. */
typedef struct tb_lens_half
{
    float inverse[2];
    float texel[2];
    tb_vec4 distance;
    float spread;
    float sharp;
    float most;
    float exposure;
    uint32_t scene;
    uint32_t depth;
    uint32_t sampler;
    uint32_t unused;
    float depth_size[2];
    float unused2[2];
} tb_lens_half;

/* As LensBlur.hlsl does. */
typedef struct tb_lens_blur
{
    float size[4];
    uint32_t half;
    uint32_t around;
    uint32_t count;
    float tile;
    uint32_t last_tile[2];
} tb_lens_blur;

/* As LensBlurFill.hlsl does. */
typedef struct tb_lens_fill
{
    uint32_t blurred;
    uint32_t half;
    uint32_t last[2];
} tb_lens_fill;

/* As LensBlurApply.hlsl does. */
typedef struct tb_lens_apply
{
    float inverse[2];
    float depth_size[2];
    tb_vec4 distance;
    float spread;
    float sharp;
    uint32_t scene;
    uint32_t blurred;
    uint32_t depth;
    uint32_t sampler;
} tb_lens_apply;

/* A thin lens as wide as A, sharp at S, makes of a point at d a disc across
 * A * |d - S| / d * f / (S - f) on its film. Of the film's height, which the view's angle and
 * f give, and for an S far longer than f, that is A * P / 2 * |1 / S - 1 / d|, where P is how
 * many times the view's half height a meter is, a meter away. This is half of it, a disc's
 * radius, but for the part in bars. */
float tb_lens_spread(float aperture, float projection, float height)
{
    return aperture * 0.001f * projection * 0.25f * height;
}

static uint32_t tb_lens_sampler(const tb_renderer *renderer)
{
    return tb_rhi_sampler_index(renderer->device, renderer->canvas_samplers[0]);
}

static void tb_lens_half_execute(const tb_render_graph_pass_context *pass)
{
    const tb_lens_recording *const recording = (const tb_lens_recording *)pass->context;
    const tb_renderer *const renderer = recording->renderer;
    const tb_lens_half constants = {
        .inverse = {1.0f / (float)recording->width, 1.0f / (float)recording->height},
        .texel = {1.0f / (float)renderer->scene_rect.width,
                  1.0f / (float)renderer->scene_rect.height},
        .distance = tb_screen_distance(renderer, &recording->projection),
        .spread = tb_lens_spread(renderer->picture.aperture, recording->projection.columns[1].y,
                                 (float)recording->height),
        .sharp = 1.0f / renderer->picture.focus,
        .most = (float)recording->reach.tile,
        .exposure = tb_renderer_exposure_scale(renderer),
        .scene = tb_renderer_picture_index(renderer, pass, recording->scene),
        .depth = tb_renderer_picture_index(renderer, pass, recording->depth),
        .sampler = tb_lens_sampler(renderer),
        .depth_size = {(float)renderer->render_width, (float)renderer->render_height}};

    tb_renderer_picture_draw(pass, renderer->lens_half_pipeline, &constants, sizeof(constants));
}

static void tb_lens_gather_execute(const tb_render_graph_pass_context *pass)
{
    const tb_lens_recording *const recording = (const tb_lens_recording *)pass->context;
    const tb_renderer *const renderer = recording->renderer;
    const float width = (float)recording->width;
    const float height = (float)recording->height;
    const uint32_t tile = recording->reach.tile;
    const tb_lens_blur constants = {
        .size = {width, height, 1.0f / width, 1.0f / height},
        .half = tb_renderer_picture_index(renderer, pass, recording->half),
        .around = tb_renderer_picture_index(renderer, pass, recording->around),
        .count = renderer->quality.depth_of_field_samples,
        .tile = (float)tile,
        .last_tile = {tb_reach_tiles_along(recording->width, tile) - 1u,
                      tb_reach_tiles_along(recording->height, tile) - 1u}};

    tb_renderer_picture_draw(pass, renderer->lens_blur_pipeline, &constants, sizeof(constants));
}

static void tb_lens_fill_execute(const tb_render_graph_pass_context *pass)
{
    const tb_lens_recording *const recording = (const tb_lens_recording *)pass->context;
    const tb_renderer *const renderer = recording->renderer;
    const tb_lens_fill constants = {
        .blurred = tb_renderer_picture_index(renderer, pass, recording->blurred),
        .half = tb_renderer_picture_index(renderer, pass, recording->half),
        .last = {recording->width - 1u, recording->height - 1u}};

    tb_renderer_picture_draw(pass, renderer->lens_fill_pipeline, &constants, sizeof(constants));
}

static void tb_lens_apply_execute(const tb_render_graph_pass_context *pass)
{
    const tb_lens_recording *const recording = (const tb_lens_recording *)pass->context;
    const tb_renderer *const renderer = recording->renderer;
    const float width = (float)renderer->scene_rect.width;
    const float height = (float)renderer->scene_rect.height;
    const tb_lens_apply constants = {
        .inverse = {1.0f / width, 1.0f / height},
        .depth_size = {(float)renderer->render_width, (float)renderer->render_height},
        .distance = tb_screen_distance(renderer, &recording->projection),
        .spread =
            tb_lens_spread(renderer->picture.aperture, recording->projection.columns[1].y, height),
        .sharp = 1.0f / renderer->picture.focus,
        .scene = tb_renderer_picture_index(renderer, pass, recording->scene),
        .blurred = tb_renderer_picture_index(renderer, pass, recording->filled),
        .depth = tb_renderer_picture_index(renderer, pass, recording->depth),
        .sampler = tb_lens_sampler(renderer)};

    tb_renderer_picture_draw(pass, renderer->lens_apply_pipeline, &constants, sizeof(constants));
}

/* The pass with two targets: the half, and how far its pixels are spread by itself. */
static void tb_lens_add_half(tb_renderer *renderer, tb_lens_recording *recording)
{
    tb_rhi_texture_desc desc = {
        .format = TB_LENS_FORMAT, .width = recording->width, .height = recording->height};
    tb_render_graph_pass pass = {
        .name = "depth of field half", .execute = tb_lens_half_execute, .context = recording};

    recording->half = tb_render_graph_create_texture(renderer->graph, &desc, "out of focus");
    desc.format = TB_LENS_REACH_FORMAT;
    recording->reach.input =
        tb_render_graph_create_texture(renderer->graph, &desc, "out of focus reach");
    pass.accesses[0] = TB_LITERAL(tb_render_graph_access){.texture = recording->scene,
                                                          .state = TB_RHI_STATE_SHADER_READ};
    pass.accesses[1] = TB_LITERAL(tb_render_graph_access){.texture = recording->depth,
                                                          .state = TB_RHI_STATE_SHADER_READ};
    pass.access_count = 2;
    pass.colors[0] =
        TB_LITERAL(tb_render_graph_color){.texture = recording->half, .load = TB_RHI_LOAD_ANY};
    pass.colors[1] = TB_LITERAL(tb_render_graph_color){.texture = recording->reach.input,
                                                       .load = TB_RHI_LOAD_ANY};
    pass.color_count = 2;
    tb_render_graph_add_pass(renderer->graph, &pass);
}

/* A camera with no perspective has no lens, and nothing in it is nearer. */
static bool tb_lens_blurs(const tb_renderer *renderer)
{
    return renderer->quality.depth_of_field_samples > 0 && renderer->picture.aperture > 0.0f &&
           renderer->camera.projection == TB_CAMERA_PERSPECTIVE &&
           renderer->scene_rect.width >= 2u * TB_LENS_LEAST_TILE &&
           renderer->scene_rect.height >= 2u * TB_LENS_LEAST_TILE;
}

void tb_renderer_lens_record(tb_renderer *renderer, tb_lens_recording *recording)
{
    if (!tb_lens_blurs(renderer))
    {
        return;
    }
    const uint32_t width = renderer->scene_rect.width / 2u;
    const uint32_t height = renderer->scene_rect.height / 2u;
    const uint32_t lines = height / TB_LENS_REACH_LINES;
    tb_rhi_texture_desc desc = {.format = TB_LENS_FORMAT, .width = width, .height = height};

    recording->renderer = renderer;
    recording->width = width;
    recording->height = height;
    recording->reach = TB_LITERAL(tb_reach_recording){
        .width = width,
        .height = height,
        .tile = lines < TB_LENS_LEAST_TILE ? TB_LENS_LEAST_TILE : lines};
    tb_lens_add_half(renderer, recording);
    recording->around = tb_renderer_reach_record(renderer, &recording->reach);
    const tb_render_graph_texture gathered[] = {recording->half, recording->around};
    recording->blurred = tb_renderer_picture_pass(renderer, recording, tb_lens_gather_execute,
                                                  "depth of field", &desc, gathered, 2);
    const tb_render_graph_texture filled[] = {recording->blurred, recording->half};
    recording->filled = tb_renderer_picture_pass(renderer, recording, tb_lens_fill_execute,
                                                 "depth of field fill", &desc, filled, 2);
    const tb_render_graph_texture applied[] = {recording->scene, recording->filled,
                                               recording->depth};
    desc = TB_LITERAL(tb_rhi_texture_desc){.format = TB_RENDERER_SCENE_FORMAT,
                                           .width = renderer->scene_rect.width,
                                           .height = renderer->scene_rect.height};
    recording->output = tb_renderer_picture_pass(renderer, recording, tb_lens_apply_execute,
                                                 "depth of field apply", &desc, applied, 3);
}

/* ---------------------------------------------------------------------------
 * The renderer's part.
 * ------------------------------------------------------------------------- */

tb_rhi_result tb_renderer_lens_create(tb_renderer *renderer, tb_rhi_error *error)
{
    tb_rhi_graphics_pipeline_desc desc = {.colors = {TB_LENS_FORMAT, TB_LENS_REACH_FORMAT},
                                          .color_count = 2,
                                          .name = "depth of field half"};
    tb_rhi_result result = TB_RHI_OK;

    if (!renderer->deferred)
    {
        return TB_RHI_OK;
    }
    result = tb_renderer_pipeline(renderer, "/Engine/Private/LensBlurHalf.hlsl", NULL, &desc,
                                  &renderer->lens_half_pipeline, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    result =
        tb_renderer_picture_pipeline(renderer, "/Engine/Private/LensBlur.hlsl", "depth of field",
                                     TB_LENS_FORMAT, &renderer->lens_blur_pipeline, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    result = tb_renderer_picture_pipeline(renderer, "/Engine/Private/LensBlurFill.hlsl",
                                          "depth of field fill", TB_LENS_FORMAT,
                                          &renderer->lens_fill_pipeline, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    return tb_renderer_picture_pipeline(renderer, "/Engine/Private/LensBlurApply.hlsl",
                                        "depth of field apply", TB_RENDERER_SCENE_FORMAT,
                                        &renderer->lens_apply_pipeline, error);
}

void tb_renderer_lens_destroy(tb_renderer *renderer)
{
    tb_rhi_pipeline_destroy(renderer->device, renderer->lens_half_pipeline);
    tb_rhi_pipeline_destroy(renderer->device, renderer->lens_blur_pipeline);
    tb_rhi_pipeline_destroy(renderer->device, renderer->lens_fill_pipeline);
    tb_rhi_pipeline_destroy(renderer->device, renderer->lens_apply_pipeline);
}
