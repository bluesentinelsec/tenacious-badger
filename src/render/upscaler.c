/* The upscalers a renderer is given, beside its own: the one asked for is
 * started when a frame first wants it, and takes the temporal pass's place.
 * One that cannot run leaves the frame to the engine's. */
#include "renderer_internal.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/log.h"
#include "badger/str.h"

#include <math.h>
#include <string.h>

/* The scene's light, as the temporal history keeps it. */
#define TB_UPSCALER_OUTPUT_FORMAT TB_RHI_FORMAT_R16G16B16A16_FLOAT
#define TB_UPSCALER_MOTION_FORMAT TB_RHI_FORMAT_R16G16_FLOAT

/* What the guides' pass reads, as push constants. */
typedef struct tb_upscaler_guide_indices
{
    uint32_t base_color;
    uint32_t normal;
    uint32_t surface;
    uint32_t depth;
    uint32_t reflections;
    uint32_t traced; /* 1 where there are reflections */
    uint32_t seen_through;
    uint32_t transparent; /* 1 where there is something seen through */
} tb_upscaler_guide_indices;

static const tb_rhi_format tb_upscaler_guide_formats[TB_UPSCALER_GUIDES] = {
    TB_RHI_FORMAT_R16G16B16A16_FLOAT, TB_RHI_FORMAT_R16G16B16A16_FLOAT,
    TB_RHI_FORMAT_R16G16B16A16_FLOAT, TB_RHI_FORMAT_R16_FLOAT};

/* What the motion pass reads by bindless index, as push constants. */
typedef struct tb_upscaler_motion_indices
{
    uint32_t depth;
    uint32_t motion;
} tb_upscaler_motion_indices;

/* ---------------------------------------------------------------------------
 * Which there are, and which runs.
 * ------------------------------------------------------------------------- */

static const tb_upscaler *tb_upscaler_find(const tb_renderer *renderer, const char *name)
{
    for (size_t index = 0; index < renderer->upscaler_count; index++)
    {
        if (tb_str_equal(renderer->upscalers[index]->name, name))
        {
            return renderer->upscalers[index];
        }
    }
    return NULL;
}

bool tb_renderer_add_upscaler(tb_renderer *renderer, const tb_upscaler *upscaler)
{
    TB_ASSERT(renderer != NULL && upscaler != NULL);
    TB_ASSERT(upscaler->name != NULL && upscaler->title != NULL && upscaler->available != NULL &&
              upscaler->create != NULL && upscaler->destroy != NULL &&
              upscaler->render_size != NULL && upscaler->record != NULL);
    if (renderer->upscaler_count == TB_RENDERER_MAX_UPSCALERS ||
        tb_str_equal(upscaler->name, TB_UPSCALER_AUTOMATIC) ||
        tb_upscaler_find(renderer, upscaler->name) != NULL)
    {
        return false;
    }
    renderer->upscalers[renderer->upscaler_count] = upscaler;
    renderer->upscaler_count++;
    return true;
}

size_t tb_renderer_upscalers(const tb_renderer *renderer, const tb_upscaler **upscalers,
                             size_t capacity)
{
    TB_ASSERT(renderer != NULL && (upscalers != NULL || capacity == 0));
    for (size_t index = 0; index < renderer->upscaler_count && index < capacity; index++)
    {
        upscalers[index] = renderer->upscalers[index];
    }
    return renderer->upscaler_count;
}

bool tb_renderer_upscaler_available(const tb_renderer *renderer, const char *name,
                                    tb_upscaler_error *error)
{
    tb_upscaler_error ignored = {0};
    tb_upscaler_error *const why = error != NULL ? error : &ignored;

    TB_ASSERT(renderer != NULL && name != NULL);
    *why = TB_LITERAL(tb_upscaler_error){0};
    const tb_upscaler *const upscaler = tb_upscaler_find(renderer, name);
    if (upscaler == NULL)
    {
        (void)tb_fmt_buffer(why->message, sizeof(why->message), "there is no upscaler named %s",
                            name);
        return false;
    }
    if (!renderer->deferred || !renderer->capabilities.temporal_aa)
    {
        (void)tb_fmt_buffer(why->message, sizeof(why->message), "%s needs the full profile: %s",
                            upscaler->title, renderer->capabilities.reason);
        return false;
    }
    return upscaler->available(renderer->device, why);
}

const tb_upscaler *tb_renderer_upscaler_automatic(const tb_renderer *renderer)
{
    TB_ASSERT(renderer != NULL);
    for (size_t index = 0; index < renderer->upscaler_count; index++)
    {
        if (!renderer->upscalers[index]->by_name_only &&
            tb_renderer_upscaler_available(renderer, renderer->upscalers[index]->name, NULL))
        {
            return renderer->upscalers[index];
        }
    }
    return NULL;
}

void tb_renderer_upscaler_status_of(const tb_renderer *renderer,
                                    tb_renderer_upscaler_status *status)
{
    TB_ASSERT(renderer != NULL && status != NULL);
    *status = TB_LITERAL(tb_renderer_upscaler_status){0};
    status->running = renderer->upscaling ? renderer->upscaler : NULL;
    status->why_not = renderer->upscaler_why_not;
    status->denoised = renderer->reconstructing;
}

void tb_renderer_upscaler_stop(tb_renderer *renderer)
{
    if (renderer->upscaler != NULL)
    {
        renderer->upscaler->destroy(renderer->upscaler_state);
    }
    renderer->upscaler = NULL;
    renderer->upscaler_state = NULL;
    renderer->upscaler_refused = NULL;
    renderer->upscaler_automatic = false;
    renderer->upscaling = false;
    renderer->reconstructing = false;
}

/* The upscaler cannot run: say so once, and not try it again until another
 * is asked for or the device changes. */
static void tb_upscaler_refuse(tb_renderer *renderer, const tb_upscaler *upscaler,
                               const tb_upscaler_error *why)
{
    renderer->upscaler_refused = upscaler;
    renderer->upscaler_why_not = *why;
    if (renderer->log != NULL)
    {
        (void)tb_log_warning(renderer->log, "%s is unavailable, and the engine's upscaler runs: %s",
                             upscaler->title, why->message);
    }
}

/* Make the one asked for the one started: whether it is. */
static bool tb_upscaler_start(tb_renderer *renderer, const tb_upscaler *asked)
{
    tb_upscaler_error why = {0};

    if (renderer->upscaler == asked)
    {
        return true;
    }
    if (renderer->upscaler_refused == asked)
    {
        return false;
    }
    if (tb_rhi_wait_idle(renderer->device) != TB_RHI_OK)
    {
        return false;
    }
    tb_renderer_upscaler_stop(renderer);
    if (!tb_renderer_upscaler_available(renderer, asked->name, &why) ||
        !asked->create(renderer->device, renderer->log, &renderer->upscaler_state, &why))
    {
        renderer->upscaler_state = NULL;
        tb_upscaler_refuse(renderer, asked, &why);
        return false;
    }
    renderer->upscaler = asked;
    return true;
}

/* The first given that runs, started; NULL where none does. One that did not is
 * not asked again while such frames follow one another. */
static const tb_upscaler *tb_upscaler_start_any(tb_renderer *renderer)
{
    const tb_upscaler *found = NULL;

    if (!renderer->upscaler_automatic)
    {
        renderer->upscalers_passed = 0;
        renderer->upscaler_refused = NULL;
        renderer->upscaler_why_not = TB_LITERAL(tb_upscaler_error){0};
    }
    while (found == NULL && renderer->upscalers_passed < renderer->upscaler_count)
    {
        const tb_upscaler *const next = renderer->upscalers[renderer->upscalers_passed];

        if (!next->by_name_only && (renderer->upscaler == next ||
                                    (tb_renderer_upscaler_available(renderer, next->name, NULL) &&
                                     tb_upscaler_start(renderer, next))))
        {
            found = next;
        }
        else
        {
            renderer->upscalers_passed++;
        }
    }
    renderer->upscaler_automatic = true; /* starting one stops the last, and forgets it */
    return found;
}

/* The one a frame asks for by its name, started; NULL where it does not run. */
static const tb_upscaler *tb_upscaler_start_named(tb_renderer *renderer, const char *name)
{
    const tb_upscaler *const asked = tb_upscaler_find(renderer, name);

    if (renderer->upscaler_automatic)
    {
        renderer->upscaler_automatic = false;
        renderer->upscaler_refused = NULL;
    }
    if (asked == NULL)
    {
        (void)tb_renderer_upscaler_available(renderer, name, &renderer->upscaler_why_not);
        return NULL;
    }
    return tb_upscaler_start(renderer, asked) ? asked : NULL;
}

bool tb_renderer_upscaler_begin_frame(tb_renderer *renderer)
{
    const tb_renderer_quality *const quality = &renderer->quality;
    const uint32_t width = renderer->scene_rect.width;
    const uint32_t height = renderer->scene_rect.height;

    renderer->upscaling = false;
    renderer->reconstructing = false;
    if (quality->upscaler == NULL)
    {
        renderer->upscaler_automatic = false;
        renderer->upscaler_refused = NULL;
        renderer->upscaler_why_not = TB_LITERAL(tb_upscaler_error){0};
        return false;
    }
    const tb_upscaler *const asked = tb_str_equal(quality->upscaler, TB_UPSCALER_AUTOMATIC)
                                         ? tb_upscaler_start_any(renderer)
                                         : tb_upscaler_start_named(renderer, quality->upscaler);
    if (asked == NULL)
    {
        return false;
    }
    if (!asked->render_size(renderer->upscaler_state, quality->upscaler_mode, width, height,
                            &renderer->render_width, &renderer->render_height))
    {
        (void)tb_fmt_buffer(renderer->upscaler_why_not.message,
                            sizeof(renderer->upscaler_why_not.message),
                            "%s cannot make an output of %u by %u", asked->title, width, height);
        return false;
    }
    renderer->upscaler_why_not = TB_LITERAL(tb_upscaler_error){0};
    renderer->upscaling = true;
    renderer->reconstructing =
        quality->ray_reconstruction &&
        (quality->ray_shadows || quality->ray_reflections || quality->ray_bounce) &&
        asked->denoises != NULL && asked->denoises(renderer->upscaler_state);
    return true;
}

uint32_t tb_renderer_jitter_samples(const tb_renderer *renderer)
{
    const float ratio = (float)renderer->scene_rect.width / (float)renderer->render_width;

    if (ratio <= 1.0f)
    {
        return TB_TEMPORAL_SAMPLES;
    }
    /* As many samples of each of the output's pixels as without upscaling. */
    return (uint32_t)ceilf((float)TB_TEMPORAL_SAMPLES * ratio * ratio);
}

float tb_renderer_mip_bias(const tb_renderer *renderer)
{
    const float level = log2f((float)renderer->render_width / (float)renderer->scene_rect.width);

    if (renderer->upscaling)
    {
        /* Textures as sharp as the output's resolution wants them, and a
         * level more, which the upscaler's many samples smooth: what NVIDIA's
         * and AMD's guides ask for. */
        return level - 1.0f;
    }
    /* The engine's own gathers fewer samples of what moves, where that level
     * more would shimmer. */
    return renderer->quality.temporal_aa ? fminf(level, 0.0f) : 0.0f;
}

/* ---------------------------------------------------------------------------
 * A frame's passes.
 * ------------------------------------------------------------------------- */

/* The motion of every pixel: the G-buffer's where a mesh was drawn, and the
 * camera's elsewhere. */
static void tb_upscaler_motion_execute(const tb_render_graph_pass_context *pass)
{
    const tb_temporal_recording *const recording = (const tb_temporal_recording *)pass->context;
    tb_renderer *const renderer = recording->renderer;
    const tb_upscaler_motion_indices indices = {
        .depth = tb_rhi_texture_index(renderer->device,
                                      tb_render_graph_rhi_texture(pass->graph, recording->depth)),
        .motion = tb_rhi_texture_index(
            renderer->device, tb_render_graph_rhi_texture(pass->graph, recording->motion))};

    tb_rhi_cmd_pipeline(pass->list, renderer->upscaler_motion_pipeline);
    tb_rhi_cmd_push_constants(pass->list, &indices, sizeof(indices));
    tb_rhi_cmd_constant_buffer(pass->list, 0, renderer->frames[renderer->slot].upload,
                               recording->constants);
    tb_rhi_cmd_draw(pass->list, 3, 1, 0, 0);
}

static uint32_t tb_upscaler_index(const tb_render_graph_pass_context *pass,
                                  const tb_renderer *renderer, tb_render_graph_texture texture)
{
    return texture.id == 0
               ? 0u
               : tb_rhi_texture_index(renderer->device,
                                      tb_render_graph_rhi_texture(pass->graph, texture));
}

static void tb_upscaler_guides_execute(const tb_render_graph_pass_context *pass)
{
    const tb_temporal_recording *const recording = (const tb_temporal_recording *)pass->context;
    const tb_renderer *const renderer = recording->renderer;
    const tb_upscaler_guide_indices indices = {
        .base_color = tb_upscaler_index(pass, renderer, recording->base_color),
        .normal = tb_upscaler_index(pass, renderer, recording->normal),
        .surface = tb_upscaler_index(pass, renderer, recording->surface),
        .depth = tb_upscaler_index(pass, renderer, recording->depth),
        .reflections = tb_upscaler_index(pass, renderer, recording->reflections),
        .traced = recording->reflections.id != 0 ? 1u : 0u,
        .seen_through = tb_upscaler_index(pass, renderer, recording->seen_through),
        .transparent = recording->seen_through.id != 0 ? 1u : 0u};

    tb_rhi_cmd_pipeline(pass->list, renderer->upscaler_guides_pipeline);
    tb_rhi_cmd_push_constants(pass->list, &indices, sizeof(indices));
    tb_rhi_cmd_constant_buffer(pass->list, 0, renderer->frames[renderer->slot].upload,
                               recording->lighting);
    tb_rhi_cmd_draw(pass->list, 3, 1, 0, 0);
}

/* The texture a guide is, or none. */
static tb_rhi_texture tb_upscaler_guide(const tb_render_graph_pass_context *pass,
                                        const tb_temporal_recording *recording, uint32_t guide)
{
    return recording->guides[guide].id == 0
               ? TB_LITERAL(tb_rhi_texture){0}
               : tb_render_graph_rhi_texture(pass->graph, recording->guides[guide]);
}

static void tb_upscaler_execute(const tb_render_graph_pass_context *pass)
{
    const tb_temporal_recording *const recording = (const tb_temporal_recording *)pass->context;
    tb_renderer *const renderer = recording->renderer;
    const tb_camera *const camera = &renderer->camera;
    tb_upscaler_error why = {0};
    const tb_upscaler_frame frame = {
        .list = pass->list,
        .frame = renderer->latency.frame,
        .color = tb_render_graph_rhi_texture(pass->graph, recording->scene),
        .depth = tb_render_graph_rhi_texture(pass->graph, recording->depth),
        .motion = tb_render_graph_rhi_texture(pass->graph, recording->full_motion),
        .output = tb_render_graph_rhi_texture(pass->graph, recording->output),
        .mode = renderer->quality.upscaler_mode,
        .render_width = renderer->render_width,
        .render_height = renderer->render_height,
        .output_width = renderer->scene_rect.width,
        .output_height = renderer->scene_rect.height,
        .jitter = recording->jitter,
        .view = tb_camera_view(camera),
        .projection = tb_renderer_projection(renderer),
        .clip_to_previous = recording->clip_to_previous,
        .noisy = recording->guides[0].id != 0,
        .diffuse_albedo = tb_upscaler_guide(pass, recording, 0),
        .specular_albedo = tb_upscaler_guide(pass, recording, 1),
        .normal_roughness = tb_upscaler_guide(pass, recording, 2),
        .specular_distance = recording->reflections.id != 0 ? tb_upscaler_guide(pass, recording, 3)
                                                            : TB_LITERAL(tb_rhi_texture){0},
        .near_plane = camera->near_plane,
        .far_plane = camera->far_plane,
        .orthographic = camera->projection == TB_CAMERA_ORTHOGRAPHIC,
        .reset = !recording->follows};

    if (!renderer->upscaler->record(renderer->upscaler_state, &frame, &why))
    {
        tb_upscaler_refuse(renderer, renderer->upscaler, &why);
        renderer->upscaler_failed = true;
    }
}

/* The pass that writes what an upscaler that denoises is told. */
static void tb_upscaler_record_guides(tb_renderer *renderer, tb_temporal_recording *recording)
{
    static const char *const names[TB_UPSCALER_GUIDES] = {
        "diffuse albedo", "specular albedo", "normal and roughness", "reflected distance"};
    const tb_render_graph_texture read[] = {recording->base_color,  recording->normal,
                                            recording->surface,     recording->depth,
                                            recording->reflections, recording->seen_through};
    tb_render_graph_pass pass = {
        .name = "upscaler guides", .execute = tb_upscaler_guides_execute, .context = recording};

    for (size_t index = 0; index < sizeof(read) / sizeof(read[0]); index++)
    {
        if (read[index].id != 0)
        {
            pass.accesses[pass.access_count] = TB_LITERAL(tb_render_graph_access){
                .texture = read[index], .state = TB_RHI_STATE_SHADER_READ};
            pass.access_count++;
        }
    }
    for (uint32_t guide = 0; guide < TB_UPSCALER_GUIDES; guide++)
    {
        recording->guides[guide] = tb_render_graph_create_texture(
            renderer->graph,
            TB_TEMPORARY(tb_rhi_texture_desc, .format = tb_upscaler_guide_formats[guide],
                         .width = renderer->render_width, .height = renderer->render_height),
            names[guide]);
        pass.colors[guide] = TB_LITERAL(tb_render_graph_color){.texture = recording->guides[guide],
                                                               .load = TB_RHI_LOAD_ANY};
    }
    pass.color_count = TB_UPSCALER_GUIDES;
    tb_render_graph_add_pass(renderer->graph, &pass);
}

void tb_renderer_full_motion_record(tb_renderer *renderer, tb_temporal_recording *recording)
{
    tb_render_graph_pass pass = {.name = "motion of every pixel",
                                 .execute = tb_upscaler_motion_execute,
                                 .context = recording};

    recording->renderer = renderer;
    recording->full_motion = tb_render_graph_create_texture(
        renderer->graph,
        TB_TEMPORARY(tb_rhi_texture_desc, .format = TB_UPSCALER_MOTION_FORMAT,
                     .width = renderer->render_width, .height = renderer->render_height),
        "motion of every pixel");
    pass.accesses[0] = TB_LITERAL(tb_render_graph_access){.texture = recording->depth,
                                                          .state = TB_RHI_STATE_SHADER_READ};
    pass.accesses[1] = TB_LITERAL(tb_render_graph_access){.texture = recording->motion,
                                                          .state = TB_RHI_STATE_SHADER_READ};
    pass.access_count = 2;
    pass.colors[0] = TB_LITERAL(tb_render_graph_color){.texture = recording->full_motion,
                                                       .load = TB_RHI_LOAD_ANY};
    pass.color_count = 1;
    tb_render_graph_add_pass(renderer->graph, &pass);
}

void tb_renderer_upscaler_record(tb_renderer *renderer, tb_temporal_recording *recording)
{
    tb_render_graph_pass pass = {0};

    tb_renderer_full_motion_record(renderer, recording);
    recording->output = tb_render_graph_create_texture(
        renderer->graph,
        TB_TEMPORARY(tb_rhi_texture_desc, .format = TB_UPSCALER_OUTPUT_FORMAT,
                     .width = renderer->scene_rect.width, .height = renderer->scene_rect.height,
                     .usage = TB_RHI_TEXTURE_RENDER_TARGET),
        "upscaled scene");
    if (renderer->reconstructing && recording->lighting != UINT64_MAX)
    {
        tb_upscaler_record_guides(renderer, recording);
    }

    pass = TB_LITERAL(tb_render_graph_pass){
        .name = renderer->upscaler->title, .execute = tb_upscaler_execute, .context = recording};
    pass.accesses[0] = TB_LITERAL(tb_render_graph_access){.texture = recording->scene,
                                                          .state = TB_RHI_STATE_SHADER_READ};
    pass.accesses[1] = TB_LITERAL(tb_render_graph_access){.texture = recording->depth,
                                                          .state = TB_RHI_STATE_SHADER_READ};
    pass.accesses[2] = TB_LITERAL(tb_render_graph_access){.texture = recording->full_motion,
                                                          .state = TB_RHI_STATE_SHADER_READ};
    pass.accesses[3] = TB_LITERAL(tb_render_graph_access){.texture = recording->output,
                                                          .state = TB_RHI_STATE_STORAGE};
    pass.access_count = 4;
    for (uint32_t guide = 0; guide < TB_UPSCALER_GUIDES && recording->guides[0].id != 0; guide++)
    {
        pass.accesses[pass.access_count] = TB_LITERAL(tb_render_graph_access){
            .texture = recording->guides[guide], .state = TB_RHI_STATE_SHADER_READ};
        pass.access_count++;
    }
    tb_render_graph_add_pass(renderer->graph, &pass);
}

void tb_renderer_upscaler_end_frame(tb_renderer *renderer)
{
    if (!renderer->upscaler_failed)
    {
        return;
    }
    /* What failed is stopped once the GPU has done with what it recorded,
     * and stays refused. */
    const tb_upscaler *const refused = renderer->upscaler_refused;
    const bool automatic = renderer->upscaler_automatic;
    renderer->upscaler_failed = false;
    (void)tb_rhi_wait_idle(renderer->device);
    tb_renderer_upscaler_stop(renderer);
    renderer->upscaler_refused = refused;
    renderer->upscaler_automatic = automatic;
    renderer->history_valid = false;
}

/* ---------------------------------------------------------------------------
 * The renderer's part.
 * ------------------------------------------------------------------------- */

tb_rhi_result tb_renderer_upscaler_create(tb_renderer *renderer, tb_rhi_error *error)
{
    tb_rhi_graphics_pipeline_desc desc = TB_ZERO;
    tb_rhi_result result = TB_RHI_OK;

    if (!renderer->deferred)
    {
        return TB_RHI_OK;
    }
    desc.colors[0] = TB_UPSCALER_MOTION_FORMAT;
    desc.color_count = 1;
    desc.name = "upscaler motion";
    result = tb_renderer_pipeline(renderer, "/Engine/Private/UpscalerMotion.hlsl", NULL, &desc,
                                  &renderer->upscaler_motion_pipeline, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    for (uint32_t guide = 0; guide < TB_UPSCALER_GUIDES; guide++)
    {
        desc.colors[guide] = tb_upscaler_guide_formats[guide];
    }
    desc.color_count = TB_UPSCALER_GUIDES;
    desc.name = "upscaler guides";
    return tb_renderer_pipeline(renderer, "/Engine/Private/UpscalerGuides.hlsl", NULL, &desc,
                                &renderer->upscaler_guides_pipeline, error);
}

void tb_renderer_upscaler_destroy(tb_renderer *renderer)
{
    tb_renderer_upscaler_stop(renderer);
    tb_rhi_pipeline_destroy(renderer->device, renderer->upscaler_motion_pipeline);
    tb_rhi_pipeline_destroy(renderer->device, renderer->upscaler_guides_pipeline);
}
