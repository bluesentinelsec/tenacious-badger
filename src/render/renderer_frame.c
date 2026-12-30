/* A frame of the renderer: its draws and constants gathered and uploaded, and its
 * passes recorded through the render graph, into a G-buffer, lit, and tone mapped, in
 * the raster lighting mode; or, on a device without bindless resources, lit by one
 * light straight into the swap chain. */
#include "renderer_internal.h"
#include "srgb.h"

#include "badger/assert.h"
#include "badger/log.h"
#include "badger/memory.h"
#include "badger/skinning.h"
#include "badger/window.h"

#include <math.h>
#include <string.h>

/* Bytes of one draw's constants, at the alignment constant buffers need. */
#define TB_RENDERER_DRAW_BYTES 256u

/* What a line pipeline reads, as the line shaders' LineConstants lay it
 * out: the frame's clip transform and, with bindless resources, how to test
 * against the scene's depth. */
typedef struct tb_renderer_line_constants
{
    tb_mat4 clip;
    uint32_t depth;  /* the scene depth's bindless index */
    uint32_t test;   /* 1 to test against it */
    float scale[2];  /* from the viewport's pixels to the depth's */
    float origin[2]; /* the viewport's top left in the output's pixels */
} tb_renderer_line_constants;

/* Follow the window's size, and vsync as asked. */
static bool tb_renderer_follow_window(tb_renderer *renderer)
{
    tb_window_state state = TB_ZERO;
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    tb_window_state_of(renderer->window, &state);
    if (state.minimized || state.pixel_width == 0 || state.pixel_height == 0)
    {
        tb_renderer_generation_unsteady(renderer);
        return false;
    }
    if (!tb_renderer_hdr_prepare(renderer))
    {
        return false;
    }
    if (renderer->chain == NULL)
    {
        if (tb_renderer_open_chain(renderer, &error) != TB_RHI_OK)
        {
            tb_renderer_generation_chain_failed(renderer, error.message);
            return false;
        }
        return true;
    }
    if (state.pixel_width == renderer->width && state.pixel_height == renderer->height &&
        !renderer->vsync_changed)
    {
        return true;
    }
    renderer->vsync = renderer->vsync_changed ? renderer->vsync_wanted : renderer->vsync;
    renderer->vsync_changed = false;
    tb_renderer_generation_unsteady(renderer);
    if (tb_rhi_swap_chain_resize(renderer->chain, state.pixel_width, state.pixel_height,
                                 renderer->vsync, &error) != TB_RHI_OK)
    {
        if (renderer->log != NULL)
        {
            (void)tb_log_error(renderer->log, "%s", error.message);
        }
        return false;
    }
    renderer->width = state.pixel_width;
    renderer->height = state.pixel_height;
    return true;
}

/* The inverse of Tonemap.hlsl's FilmicACES on one channel: the x for which
 * Narkowicz's fit, x (2.51 x + 0.03) / (x (2.43 x + 0.59) + 0.14), of
 * 0.6 x is `shown`, the root of (2.43 y - 2.51) x^2 + (0.59 y - 0.03) x +
 * 0.14 y = 0 that is not negative. Its leading coefficient is negative for
 * every shown value up to 1, so the root is the one below. */
static double tb_renderer_inverse_aces(double shown)
{
    const double a = 2.43 * shown - 2.51;
    const double b = 0.59 * shown - 0.03;
    const double c = 0.14 * shown;
    const double discriminant = b * b - 4.0 * a * c;
    const double scaled = (b + sqrt(discriminant)) / (-2.0 * a);

    return scaled / 0.6;
}

/* The scene's value of one channel that the output transform shows as
 * `display`, an sRGB-encoded value clamped to 0 to 1, under an exposure. */
static float tb_renderer_display_channel(float display, float exposure)
{
    const float shown = tb_srgb_decode(fminf(fmaxf(display, 0.0f), 1.0f));

    return (float)(tb_renderer_inverse_aces((double)shown) / (double)exposure);
}

tb_vec4 tb_renderer_display_clear(const tb_renderer *renderer, tb_vec4 display)
{
    TB_ASSERT(renderer != NULL);
    /* coverage-off: only a device without bindless resources clears its
     * output directly, and no backend that tests run on lacks them */
    if (!renderer->deferred)
    {
        return display;
    }
    /* coverage-on */
    const float exposure = tb_renderer_exposure_scale(renderer);
    return TB_LITERAL(tb_vec4){tb_renderer_display_channel(display.x, exposure),
                               tb_renderer_display_channel(display.y, exposure),
                               tb_renderer_display_channel(display.z, exposure), display.w};
}

bool tb_renderer_begin_frame(tb_renderer *renderer, const tb_camera *camera, tb_vec4 clear)
{
    tb_renderer_frame *frame = NULL;

    TB_ASSERT(renderer != NULL && camera != NULL);
    TB_ASSERT_MSG(!renderer->in_frame, "a frame begun inside a frame");
    tb_renderer_generation_prepare(renderer);
    if (!tb_renderer_follow_window(renderer))
    {
        return false;
    }
    renderer->slot = (renderer->slot + 1) % TB_RENDERER_FRAMES;
    frame = &renderer->frames[renderer->slot];
    /* This slot's uploads were read by the frame two before; wait for it. */
    if (tb_renderer_latency_follow_gpu(renderer, renderer->slot) != TB_RHI_OK)
    {
        return false;
    }
    tb_renderer_latency_begin_frame(renderer);
    frame->used = 0;
    tb_renderer_motion_begin_frame(renderer);
    tb_renderer_skinning_begin_frame(renderer);
    renderer->camera = *camera;
    renderer->clear = clear;
    tb_renderer_update_viewport(renderer);
    tb_renderer_quality_begin_frame(renderer);
    tb_renderer_materials_begin_frame(renderer);
    renderer->draw_count = 0;
    renderer->transparent_count = 0;
    renderer->transmissive_count = 0;
    renderer->glossy_count = 0;
    renderer->custom_count = 0;
    tb_renderer_particles_begin_frame(renderer);
    renderer->decals.count = 0;
    tb_canvas_batch_begin(&renderer->canvas, renderer->width, renderer->height,
                          renderer->viewport.target_width, renderer->viewport.target_height);
    tb_renderer_text_begin_frame(renderer);
    tb_mutex_lock(&renderer->lines_lock);
    renderer->lines[0].count = 0;
    renderer->lines[1].count = 0;
    tb_mutex_unlock(&renderer->lines_lock);
    renderer->in_frame = true;
    return true;
}

uint64_t tb_renderer_upload_room(const tb_renderer *renderer, uint64_t alignment)
{
    const tb_renderer_frame *const frame = &renderer->frames[renderer->slot];
    const uint64_t offset = (frame->used + alignment - 1) / alignment * alignment;

    return offset >= TB_RENDERER_UPLOAD_BYTES ? 0 : TB_RENDERER_UPLOAD_BYTES - offset;
}

uint64_t tb_renderer_upload(tb_renderer *renderer, const void *data, size_t size,
                            uint64_t alignment)
{
    const uint64_t offset = tb_renderer_upload_reserve(renderer, size, alignment);

    if (offset != UINT64_MAX)
    {
        tb_rhi_buffer_write(renderer->device, renderer->frames[renderer->slot].upload, offset, data,
                            size);
    }
    return offset;
}

uint64_t tb_renderer_upload_reserve(tb_renderer *renderer, size_t size, uint64_t alignment)
{
    tb_renderer_frame *const frame = &renderer->frames[renderer->slot];
    const uint64_t offset = (frame->used + alignment - 1) / alignment * alignment;

    if (offset > TB_RENDERER_UPLOAD_BYTES || size > TB_RENDERER_UPLOAD_BYTES - offset)
    {
        return UINT64_MAX;
    }
    frame->used = offset + size;
    return offset;
}

void tb_renderer_draw_mesh(tb_renderer *renderer, const tb_mesh *mesh, tb_mat4 transform,
                           tb_vec4 color)
{
    tb_renderer_draw_mesh_shaded(renderer, mesh, transform, color, TB_MESH_LIT);
}

void tb_renderer_add_draw(tb_renderer *renderer, const tb_renderer_draw *draw)
{
    TB_ASSERT(renderer != NULL && draw != NULL && draw->mesh != NULL);
    TB_ASSERT_MSG(renderer->in_frame, "a mesh drawn outside a frame");
    if (renderer->draw_count == renderer->draw_capacity)
    {
        renderer->draw_capacity = renderer->draw_capacity == 0 ? 256 : renderer->draw_capacity * 2;
        renderer->draws = (tb_renderer_draw *)tb_realloc_array(
            renderer->draws, renderer->draw_capacity, sizeof(*renderer->draws));
    }
    renderer->draws[renderer->draw_count] = *draw;
    if (!draw->skinned)
    {
        renderer->draws[renderer->draw_count].bounds = tb_sphere_transformed(
            &draw->transform, TB_LITERAL(tb_shadow_sphere){.center = draw->mesh->bound_center,
                                                           .radius = draw->mesh->bound_radius});
    }
    tb_renderer_motion_follow(renderer, &renderer->draws[renderer->draw_count]);
    renderer->draw_count++;
    renderer->transparent_count += tb_material_is_transparent(draw->material) ? 1u : 0u;
    renderer->transmissive_count += tb_material_is_transmissive(draw->material) ? 1u : 0u;
    renderer->glossy_count += tb_material_is_glossy(draw->material) ? 1u : 0u;
}

void tb_renderer_draw_mesh_shaded(tb_renderer *renderer, const tb_mesh *mesh, tb_mat4 transform,
                                  tb_vec4 color, tb_mesh_shading shading)
{
    TB_ASSERT(renderer != NULL && mesh != NULL);
    tb_renderer_add_draw(renderer,
                         TB_TEMPORARY(tb_renderer_draw, .mesh = mesh, .transform = transform,
                                      .color = color, .shading = shading));
}

void tb_renderer_draw_custom(tb_renderer *renderer, tb_renderer_draw_function *draw, void *context)
{
    TB_ASSERT(renderer != NULL && draw != NULL);
    TB_ASSERT_MSG(renderer->in_frame, "a custom draw outside a frame");
    if (renderer->custom_count == renderer->custom_capacity)
    {
        renderer->custom_capacity =
            renderer->custom_capacity == 0 ? 16 : renderer->custom_capacity * 2;
        renderer->customs = (tb_renderer_custom *)tb_realloc_array(
            renderer->customs, renderer->custom_capacity, sizeof(*renderer->customs));
    }
    renderer->customs[renderer->custom_count] = TB_LITERAL(tb_renderer_custom){draw, context};
    renderer->custom_count++;
}

void tb_renderer_target_formats(const tb_renderer *renderer, tb_rhi_format *color,
                                tb_rhi_format *depth)
{
    TB_ASSERT(renderer != NULL && color != NULL && depth != NULL);
    *color = renderer->deferred ? TB_RENDERER_SCENE_FORMAT : TB_RENDERER_COLOR_FORMAT;
    *depth = TB_RENDERER_DEPTH_FORMAT;
}

/* The constants of the frame's draws, and its lines, into its uploads, and
 * the graph's resources its passes share. */
typedef struct tb_renderer_recording
{
    tb_renderer *renderer;
    tb_mat4 view;
    tb_mat4 projection;      /* jittered, as the scene is drawn */
    tb_mat4 clip;            /* `projection * view` */
    tb_mat4 unjittered_clip; /* what the lines and temporal anti-aliasing see through */
    uint64_t sky;            /* the sky's constants in the frame's uploads; UINT64_MAX for none */
    tb_temporal_recording temporal; /* its constants are UINT64_MAX without it */
    uint64_t lighting;              /* the lighting pass's; UINT64_MAX when they did not fit */
    uint64_t lines_offset[2];
    tb_batch_view seen;             /* the draws the camera sees */
    tb_skinning_recording skinning; /* the frame's skinned vertices, and the last's */
    uint64_t cpu_previous;          /* where the last frame's skinned on the CPU are in the
                                       uploads; UINT64_MAX for none */
    tb_shadow_recording shadows;
    tb_light_shadow_recording light_shadows;
    tb_ray_recording rays;
    tb_decal_recording decals;
    tb_occlusion_recording occlusion;
    tb_reflection_recording reflection;
    tb_exposure_recording exposure;
    tb_lens_recording lens;
    tb_motion_blur_recording motion_blur;
    tb_bloom_recording bloom;
    tb_render_graph_texture pictured; /* what the output transform shows */
    tb_fog_recording fog;
    tb_render_graph_texture gbuffer[TB_RENDERER_GBUFFER_TARGETS];
    tb_render_graph_texture depth;
    tb_render_graph_texture scene;     /* the scene's light, before tone mapping */
    tb_render_graph_texture settled;   /* it, or what the last frames had of it: what is copied */
    tb_render_graph_texture behind[2]; /* a copy of it, and of depth, for what lets light through */
    tb_upscale_recording upscale;      /* in the viewport render mode */
} tb_renderer_recording;

/* coverage-off: only a device without bindless resources draws this way, and no
 * backend that tests run on lacks them */
/* The draws' constants for the pipeline of a device without bindless
 * resources: each one's color, lit by the frame's default light or flat. */
static void tb_renderer_forward_upload(tb_renderer *renderer, tb_mat4 clip)
{
    const tb_vec3 light = tb_renderer_default_light(renderer).direction;

    for (size_t index = 0; index < renderer->draw_count; index++)
    {
        tb_renderer_draw *const draw = &renderer->draws[index];
        const tb_renderer_draw_constants constants = {
            .clip = tb_mat4_mul(clip, draw->transform),
            .model = draw->transform,
            .color = draw->color,
            .light = {light.x, light.y, light.z, draw->shading == TB_MESH_LIT ? 1.0f : 0.0f}};
        draw->constants =
            tb_renderer_upload(renderer, &constants, sizeof(constants), TB_RENDERER_DRAW_BYTES);
    }
}

/* coverage-on */

/* What the camera sees of the frame's draws, and the constants of each batch of them. */
static void tb_renderer_upload_draws(tb_renderer *renderer, const tb_renderer_view *view,
                                     tb_batch_view *seen)
{
    const tb_frustum frustum = tb_frustum_from_matrix(view->clip);

    for (size_t index = 0; index < renderer->draw_count; index++)
    {
        renderer->draws[index].constants = UINT64_MAX;
    }
    tb_renderer_choose_levels(renderer);
    tb_renderer_batches_prepare(renderer);
    *seen = tb_renderer_batches_see(renderer, tb_batch_seen_through, &frustum);
    for (size_t index = 0; index < seen->run_count; index++)
    {
        const tb_batch_run *const run = tb_renderer_batch_run(renderer, seen, index);
        tb_renderer_draw *const draw = &renderer->draws[run->draw];
        draw->constants = tb_renderer_material_upload(renderer, draw, view,
                                                      seen->list + run->first * sizeof(uint32_t));
    }
}

static void tb_renderer_upload_frame(tb_renderer *renderer, tb_renderer_recording *recording)
{
    const tb_mat4 projection = tb_renderer_projection(renderer);
    tb_renderer_view seen = TB_ZERO;
    tb_vec2 jitter = {0};

    if (renderer->quality.temporal_aa)
    {
        jitter = tb_temporal_jitter(renderer->jitter_frame, tb_renderer_jitter_samples(renderer));
        renderer->jitter_frame++;
    }
    recording->renderer = renderer;
    recording->view = tb_camera_view(&renderer->camera);
    recording->unjittered_clip = tb_mat4_mul(projection, recording->view);
    recording->projection =
        tb_temporal_jittered(projection, jitter, renderer->render_width, renderer->render_height);
    recording->clip = tb_mat4_mul(recording->projection, recording->view);
    recording->lighting = UINT64_MAX;
    recording->temporal.constants = UINT64_MAX;
    if (renderer->deferred)
    {
        tb_renderer_temporal_upload(renderer, jitter, recording->unjittered_clip,
                                    &recording->temporal);
    }
    tb_renderer_skinning_upload(renderer, &recording->shadows.skinned.on_cpu,
                                &recording->cpu_previous);
    seen.clip = recording->clip;
    seen.previous_clip =
        renderer->previous_clip_known ? renderer->previous_clip : recording->unjittered_clip;
    seen.jitter = TB_LITERAL(tb_vec2){2.0f * jitter.x / (float)renderer->render_width,
                                      -2.0f * jitter.y / (float)renderer->render_height};
    if (renderer->deferred)
    {
        tb_renderer_upload_draws(renderer, &seen, &recording->seen);
    }
    else
    {
        tb_renderer_forward_upload(renderer, recording->clip);
    }
    tb_renderer_decals_upload(renderer, recording->projection, recording->clip);
    tb_renderer_particles_upload(renderer, &seen);
    tb_renderer_sky_light_prepare(renderer);
    recording->sky = tb_renderer_sky_upload(renderer);
    if (renderer->deferred)
    {
        tb_renderer_rays_prepare(renderer, jitter, recording->shadows.skinned.on_cpu,
                                 &recording->rays);
        tb_renderer_shadows_prepare(renderer, &recording->shadows);
        tb_renderer_light_shadows_prepare(renderer, &recording->light_shadows);
        recording->lighting = tb_renderer_lighting_upload(
            renderer, recording->clip, &recording->shadows, &recording->light_shadows);
        recording->rays.lighting = recording->lighting;
    }
    tb_mutex_lock(&renderer->lines_lock);
    for (int layer = 0; layer < 2; layer++)
    {
        recording->lines_offset[layer] =
            renderer->lines[layer].count == 0
                ? UINT64_MAX
                : tb_renderer_upload(renderer, renderer->lines[layer].vertices,
                                     renderer->lines[layer].count * sizeof(tb_renderer_line_vertex),
                                     16);
    }
    tb_mutex_unlock(&renderer->lines_lock);
}

/* Draw a layer of lines: 0 tested against depth, 1 on top. In the raster
 * lighting mode, depth is the scene's, read by the shader. */
static void tb_renderer_record_lines(tb_renderer_recording *recording,
                                     const tb_render_graph_pass_context *pass, int layer)
{
    tb_renderer *const renderer = recording->renderer;
    const tb_renderer_frame *const frame = &renderer->frames[renderer->slot];
    tb_renderer_line_constants constants = {
        .clip = recording->unjittered_clip,
        .scale = {(float)renderer->render_width / (float)renderer->scene_rect.width,
                  (float)renderer->render_height / (float)renderer->scene_rect.height},
        .origin = {(float)renderer->scene_rect.x, (float)renderer->scene_rect.y}};
    tb_rhi_pipeline pipeline = renderer->line_pipeline;

    if (recording->lines_offset[layer] == UINT64_MAX)
    {
        return;
    }
    if (renderer->deferred)
    {
        pipeline = tb_renderer_output(renderer)->lines;
        constants.test = layer == 0 ? 1u : 0u;
        constants.depth = tb_rhi_texture_index(
            renderer->device, tb_render_graph_rhi_texture(pass->graph, recording->depth));
    }
    else if (layer == 1)
    {
        pipeline = renderer->line_top_pipeline;
    }
    tb_rhi_cmd_pipeline(pass->list, pipeline);
    tb_rhi_cmd_push_constants(pass->list, &constants, sizeof(constants));
    tb_rhi_cmd_vertex_buffer(pass->list, 0, frame->upload, recording->lines_offset[layer]);
    tb_rhi_cmd_draw(pass->list, (uint32_t)renderer->lines[layer].count, 1, 0, 0);
}

/* Bind the vertices of a draw and, for the G-buffer, those of its object in
 * the last frame: whether they are there. */
static bool tb_renderer_bind_vertices(const tb_renderer_recording *recording,
                                      const tb_render_graph_pass_context *pass,
                                      const tb_renderer_draw *draw)
{
    const tb_renderer *const renderer = recording->renderer;
    tb_rhi_buffer vertices = {0};
    tb_rhi_buffer previous = {0};
    uint64_t offset = 0;
    uint64_t previous_offset = 0;

    if (!tb_renderer_draw_vertices(renderer, pass->graph, &recording->shadows.skinned, draw,
                                   &vertices, &offset))
    {
        return false; /* the frame's uploads ran out */
    }
    previous = vertices;
    previous_offset = offset;
    if (draw->previous_skinned && draw->skinned_on_cpu && recording->cpu_previous != UINT64_MAX)
    {
        previous_offset = recording->cpu_previous + draw->previous_offset;
    }
    else if (draw->previous_skinned && !draw->skinned_on_cpu &&
             recording->skinning.previous.id != 0)
    {
        previous = tb_render_graph_rhi_buffer(pass->graph, recording->skinning.previous);
        previous_offset = draw->previous_offset;
    }
    tb_rhi_cmd_vertex_buffer(pass->list, 0, vertices, offset);
    if (renderer->deferred)
    {
        tb_rhi_cmd_vertex_buffer(pass->list, 1, previous, previous_offset);
    }
    return true;
}

/* Say that a pass reads the frame's skinned vertices, and the last's. */
static void tb_renderer_access_skinned(const tb_renderer_recording *recording,
                                       tb_render_graph_pass *pass)
{
    if (recording->skinning.vertices.id != 0)
    {
        pass->accesses[pass->access_count] = TB_LITERAL(tb_render_graph_access){
            .buffer = recording->skinning.vertices, .state = TB_RHI_STATE_GEOMETRY};
        pass->access_count++;
    }
    if (recording->skinning.previous.id != 0)
    {
        pass->accesses[pass->access_count] = TB_LITERAL(tb_render_graph_access){
            .buffer = recording->skinning.previous, .state = TB_RHI_STATE_GEOMETRY};
        pass->access_count++;
    }
}

/* The shadow maps the frame draws, which a pass that lights surfaces reads. */
static void tb_renderer_access_shadows(const tb_renderer_recording *recording,
                                       tb_render_graph_pass *pass)
{
    const tb_render_graph_texture maps[2] = {recording->shadows.map,
                                             recording->light_shadows.atlas};

    for (size_t index = 0; index < 2; index++)
    {
        if (maps[index].id != 0)
        {
            pass->accesses[pass->access_count] = TB_LITERAL(tb_render_graph_access){
                .texture = maps[index], .state = TB_RHI_STATE_SHADER_READ};
            pass->access_count++;
        }
    }
}

/* Draw the meshes that the camera sees and that are solid, a batch at a time, each with the
 * pipeline its material asks for. */
static void tb_renderer_record_batches(tb_renderer_recording *recording,
                                       const tb_render_graph_pass_context *pass)
{
    tb_renderer *const renderer = recording->renderer;
    const tb_rhi_buffer uploads = renderer->frames[renderer->slot].upload;
    tb_rhi_pipeline bound = {0};

    for (size_t index = 0; index < recording->seen.run_count; index++)
    {
        const tb_batch_run *const run = tb_renderer_batch_run(renderer, &recording->seen, index);
        const tb_renderer_draw *const draw = &renderer->draws[run->draw];
        if (draw->constants == UINT64_MAX)
        {
            continue; /* the frame's uploads ran out */
        }
        if (tb_material_is_transparent(draw->material))
        {
            continue; /* the transparent pass's */
        }
        const tb_rhi_pipeline pipeline = tb_renderer_material_pipeline(renderer, draw);
        if (pipeline.index != bound.index || pipeline.generation != bound.generation)
        {
            tb_rhi_cmd_pipeline(pass->list, pipeline);
            bound = pipeline;
        }
        if (!tb_renderer_bind_vertices(recording, pass, draw))
        {
            continue;
        }
        tb_rhi_cmd_constant_buffer(pass->list, 0, uploads, draw->constants);
        tb_rhi_cmd_index_buffer(pass->list, draw->mesh->indices, 0, TB_RHI_FORMAT_R32_UINT);
        const tb_mesh_part part = tb_renderer_draw_part(draw);
        tb_rhi_cmd_draw_indexed(pass->list, part.index_count, run->count, part.first_index, 0, 0);
    }
}

static void tb_renderer_record_customs(tb_renderer_recording *recording,
                                       const tb_render_graph_pass_context *pass)
{
    tb_renderer *const renderer = recording->renderer;

    for (size_t index = 0; index < renderer->custom_count; index++)
    {
        const tb_renderer_draw_context context = {.device = renderer->device,
                                                  .list = pass->list,
                                                  .view = recording->view,
                                                  .projection = recording->projection,
                                                  .clip = recording->clip,
                                                  .width = renderer->render_width,
                                                  .height = renderer->render_height,
                                                  .context = renderer->customs[index].context};
        renderer->customs[index].draw(&context);
    }
}

/* coverage-off: only a device without bindless resources draws this way, and no
 * backend that tests run on lacks them */
/* Draw every mesh with one pipeline, but those whose constants did not fit in the frame's
 * uploads. */
static void tb_renderer_record_draws(tb_renderer_recording *recording,
                                     const tb_render_graph_pass_context *pass)
{
    tb_renderer *const renderer = recording->renderer;

    tb_rhi_cmd_pipeline(pass->list, renderer->mesh_pipeline);
    for (size_t index = 0; index < renderer->draw_count; index++)
    {
        const tb_renderer_draw *const draw = &renderer->draws[index];
        if (draw->constants == UINT64_MAX || !tb_renderer_bind_vertices(recording, pass, draw))
        {
            continue;
        }
        tb_rhi_cmd_constant_buffer(pass->list, 0, renderer->frames[renderer->slot].upload,
                                   draw->constants);
        tb_rhi_cmd_index_buffer(pass->list, draw->mesh->indices, 0, TB_RHI_FORMAT_R32_UINT);
        tb_rhi_cmd_draw_indexed(pass->list, draw->mesh->index_count, 1, 0, 0, 0);
    }
}

/* Without bindless resources: the meshes, the custom draws, and the lines
 * tested against depth, into the swap chain. */
static void tb_renderer_record_scene(const tb_render_graph_pass_context *pass)
{
    tb_renderer_recording *const recording = (tb_renderer_recording *)pass->context;

    tb_renderer_cmd_viewport(recording->renderer, pass->list);
    tb_renderer_record_draws(recording, pass);
    tb_renderer_record_customs(recording, pass);
    tb_renderer_record_lines(recording, pass, 0);
}

static void tb_renderer_record_overlay(const tb_render_graph_pass_context *pass)
{
    const tb_renderer_recording *const recording = (const tb_renderer_recording *)pass->context;

    tb_renderer_cmd_viewport(recording->renderer, pass->list);
    tb_renderer_record_lines((tb_renderer_recording *)pass->context, pass, 1);
}

/* coverage-on */

static void tb_renderer_record_gbuffer(const tb_render_graph_pass_context *pass)
{
    tb_renderer_recording *const recording = (tb_renderer_recording *)pass->context;

    tb_renderer_record_batches(recording, pass);
}

static uint32_t tb_renderer_graph_index(const tb_render_graph_pass_context *pass,
                                        tb_render_graph_texture texture)
{
    const tb_renderer_recording *const recording = (const tb_renderer_recording *)pass->context;

    return tb_rhi_texture_index(recording->renderer->device,
                                tb_render_graph_rhi_texture(pass->graph, texture));
}

/* One draw of what is seen through, its far faces or its near ones. */
static void tb_renderer_draw_faces(const tb_render_graph_pass_context *pass,
                                   const tb_renderer_draw *draw, tb_rhi_pipeline pipeline)
{
    const tb_mesh_part part = tb_renderer_draw_part(draw);

    tb_rhi_cmd_pipeline(pass->list, pipeline);
    tb_rhi_cmd_draw_indexed(pass->list, part.index_count, 1, part.first_index, 0, 0);
}

/* Whether what is seen through reads the scene behind it: for the light it lets through,
 * for what it reflects, or for how near it is. */
static bool tb_renderer_reads_behind(const tb_renderer *renderer)
{
    return renderer->transmissive_count > 0 || renderer->particles.soft ||
           tb_renderer_seen_through_reflects(renderer);
}

/* What is seen through, the farthest first, and of a surface with two sides
 * the faces turned away before those turned toward the camera. */
static void tb_renderer_record_transparent(const tb_render_graph_pass_context *pass)
{
    tb_renderer_recording *const recording = (tb_renderer_recording *)pass->context;
    tb_renderer *const renderer = recording->renderer;
    const tb_rhi_buffer uploads = renderer->frames[renderer->slot].upload;
    tb_transparent_order *const order = (tb_transparent_order *)tb_calloc(
        renderer->transparent_count + renderer->particles.group_count, sizeof(*order));
    const size_t count = tb_renderer_transparent_sort(renderer, order);
    tb_transparent_constants shared = {.world_to_clip = recording->clip,
                                       .frame = renderer->jitter_frame % TB_TRANSPARENT_TURNS};
    const bool traced = renderer->rays.effects != 0;
    const tb_rhi_pipeline *const pipelines =
        traced ? renderer->rays.seen_through : renderer->transparent_pipelines;

    if (traced)
    {
        memcpy(shared.scene, recording->rays.scene, sizeof(shared.scene));
        shared.scene[2] = shared.frame;
        shared.cone = recording->rays.cone;
    }
    shared.scene[3] =
        tb_renderer_seen_through_reflects(renderer) ? renderer->quality.seen_through_steps : 0u;
    if (recording->shadows.side != 0)
    {
        shared.shadows = tb_renderer_graph_index(pass, recording->shadows.map);
    }
    if (tb_renderer_reads_behind(renderer))
    {
        shared.light_behind = tb_renderer_graph_index(pass, recording->behind[0]);
        shared.depth_behind = tb_renderer_graph_index(pass, recording->behind[1]);
    }
    if (recording->fog.gathered.id != 0)
    {
        shared.fog_gathered = tb_renderer_graph_index(pass, recording->fog.gathered);
    }
    for (size_t index = 0; index < count; index++)
    {
        if (order[index].draw >= renderer->draw_count)
        {
            tb_renderer_particles_record(renderer, pass->list,
                                         order[index].draw - renderer->draw_count,
                                         recording->lighting, &shared);
            continue;
        }
        const tb_renderer_draw *const draw = &renderer->draws[order[index].draw];
        const bool mirrored = tb_transform_mirrors(&draw->transform);
        const tb_rhi_pipeline toward = pipelines[mirrored ? 1 : 0];
        const tb_rhi_pipeline away = pipelines[mirrored ? 0 : 1];
        if (draw->constants == UINT64_MAX)
        {
            continue; /* the camera does not see it, or the frame's uploads ran out */
        }
        tb_rhi_cmd_pipeline(pass->list, toward);
        if (!tb_renderer_bind_vertices(recording, pass, draw))
        {
            continue;
        }
        tb_rhi_cmd_push_constants(pass->list, &shared, sizeof(shared));
        tb_rhi_cmd_constant_buffer(pass->list, 0, uploads, draw->constants);
        tb_rhi_cmd_constant_buffer(pass->list, 1, uploads, recording->lighting);
        tb_rhi_cmd_index_buffer(pass->list, draw->mesh->indices, 0, TB_RHI_FORMAT_R32_UINT);
        if (tb_material_is_double_sided(draw->material))
        {
            tb_renderer_draw_faces(pass, draw, away);
        }
        tb_renderer_draw_faces(pass, draw, toward);
    }
    tb_free(order);
}

static void tb_renderer_record_lighting(const tb_render_graph_pass_context *pass)
{
    tb_renderer_recording *const recording = (tb_renderer_recording *)pass->context;
    tb_renderer_gbuffer_indices indices = {
        .base_color = tb_renderer_graph_index(pass, recording->gbuffer[0]),
        .normal = tb_renderer_graph_index(pass, recording->gbuffer[1]),
        .surface = tb_renderer_graph_index(pass, recording->gbuffer[2]),
        .depth = tb_renderer_graph_index(pass, recording->depth),
        .emissive = tb_renderer_graph_index(pass, recording->gbuffer[3]),
        .shadows = recording->shadows.side != 0
                       ? tb_renderer_graph_index(pass, recording->shadows.map)
                       : 0u};

    for (size_t effect = 0; effect < TB_RAY_EFFECT_COUNT; effect++)
    {
        if (recording->rays.signals[effect].output.id != 0)
        {
            indices.traced[effect] =
                tb_renderer_graph_index(pass, recording->rays.signals[effect].output);
        }
    }
    if (recording->occlusion.output.id != 0)
    {
        indices.occlusion = tb_renderer_graph_index(pass, recording->occlusion.output);
    }
    tb_renderer_lighting_record(recording->renderer, pass->list, recording->lighting, &indices,
                                recording->shadows.side != 0 ||
                                    recording->light_shadows.map_count > 0);
}

/* After lighting, what is drawn into the scene's light as it is: the
 * custom draws, then the sky behind everything, so that it shades only the
 * pixels left. */
static void tb_renderer_record_forward(const tb_render_graph_pass_context *pass)
{
    tb_renderer_recording *const recording = (tb_renderer_recording *)pass->context;

    tb_renderer_record_customs(recording, pass);
    tb_renderer_sky_record(recording->renderer, pass->list, recording->sky);
}

static void tb_renderer_record_tonemap(const tb_render_graph_pass_context *pass)
{
    tb_renderer_recording *const recording = (tb_renderer_recording *)pass->context;

    const bool metered = recording->exposure.output.id != 0;
    const uint32_t stops = metered ? tb_renderer_graph_index(pass, recording->exposure.output) : 0u;
    const bool blooms = recording->bloom.output.id != 0;
    const uint32_t bloom = blooms ? tb_renderer_graph_index(pass, recording->bloom.output) : 0u;

    tb_renderer_tonemap_record(recording->renderer, pass->list,
                               tb_renderer_graph_index(pass, recording->pictured),
                               metered ? &stops : NULL, blooms ? &bloom : NULL);
}

/* Both layers of lines over the tone-mapped output, in the viewport. */
static void tb_renderer_record_output_lines(const tb_render_graph_pass_context *pass)
{
    const tb_renderer_recording *const recording = (const tb_renderer_recording *)pass->context;

    tb_renderer_cmd_viewport(recording->renderer, pass->list);
    tb_renderer_record_lines((tb_renderer_recording *)pass->context, pass, 0);
    tb_renderer_record_lines((tb_renderer_recording *)pass->context, pass, 1);
}

static tb_render_graph_texture tb_renderer_target(tb_renderer *renderer, tb_rhi_format format,
                                                  const char *name)
{
    return tb_render_graph_create_texture(renderer->graph,
                                          TB_TEMPORARY(tb_rhi_texture_desc, .format = format,
                                                       .width = renderer->render_width,
                                                       .height = renderer->render_height),
                                          name);
}

/* coverage-off: only a device without bindless resources draws this way, and no
 * backend that tests run on lacks them */
/* Without bindless resources: the scene pass straight into the swap
 * chain's image, in the viewport, and the lines on top. Its depth is the
 * image's size, as a pass's targets are one size; its clear covers the
 * bars too, as nothing without bindless resources draws them apart. */
static void tb_renderer_add_forward_passes(tb_renderer *renderer, tb_renderer_recording *recording,
                                           tb_render_graph_texture image)
{
    tb_render_graph_pass pass = {
        .name = "scene", .execute = tb_renderer_record_scene, .context = recording};

    tb_renderer_access_skinned(recording, &pass);
    pass.colors[0] = TB_LITERAL(tb_render_graph_color){.texture = image, .load = TB_RHI_LOAD_CLEAR};
    memcpy(pass.colors[0].clear, &renderer->clear, sizeof(pass.colors[0].clear));
    pass.color_count = 1;
    recording->depth = tb_render_graph_create_texture(
        renderer->graph,
        TB_TEMPORARY(tb_rhi_texture_desc, .format = TB_RENDERER_DEPTH_FORMAT,
                     .width = renderer->width, .height = renderer->height),
        "depth");
    pass.depth =
        TB_LITERAL(tb_render_graph_depth){.texture = recording->depth, .load = TB_RHI_LOAD_CLEAR};
    tb_render_graph_add_pass(renderer->graph, &pass);
    if (recording->lines_offset[1] != UINT64_MAX)
    {
        pass = TB_LITERAL(tb_render_graph_pass){
            .name = "debug on top", .execute = tb_renderer_record_overlay, .context = recording};
        pass.colors[0] =
            TB_LITERAL(tb_render_graph_color){.texture = image, .load = TB_RHI_LOAD_KEEP};
        pass.color_count = 1;
        tb_render_graph_add_pass(renderer->graph, &pass);
    }
}

/* coverage-on */

/* The G-buffer: each mesh's surface, and depth. */
static void tb_renderer_add_gbuffer_pass(tb_renderer *renderer, tb_renderer_recording *recording)
{
    static const tb_rhi_format formats[TB_RENDERER_GBUFFER_MOTION] = {
        TB_RENDERER_BASE_COLOR_FORMAT, TB_RENDERER_NORMAL_FORMAT, TB_RENDERER_SURFACE_FORMAT,
        TB_RENDERER_EMISSIVE_FORMAT};
    static const char *const names[TB_RENDERER_GBUFFER_MOTION] = {"base color", "normal", "surface",
                                                                  "emissive"};
    tb_render_graph_pass pass = {
        .name = "gbuffer", .execute = tb_renderer_record_gbuffer, .context = recording};

    tb_renderer_access_skinned(recording, &pass);
    for (uint32_t target = 0; target < TB_RENDERER_GBUFFER_MOTION; target++)
    {
        recording->gbuffer[target] = tb_renderer_target(renderer, formats[target], names[target]);
        /* The lighting pass reads the G-buffer only where depth says a
         * mesh was drawn, so what was there before need not be cleared. */
        pass.colors[target] = TB_LITERAL(tb_render_graph_color){
            .texture = recording->gbuffer[target], .load = TB_RHI_LOAD_ANY};
    }
    /* Motion is read everywhere. */
    recording->gbuffer[TB_RENDERER_GBUFFER_MOTION] = tb_render_graph_create_texture(
        renderer->graph,
        TB_TEMPORARY(tb_rhi_texture_desc, .format = TB_RENDERER_MOTION_FORMAT,
                     .width = renderer->render_width, .height = renderer->render_height,
                     .clear = {TB_RENDERER_NO_MOTION, TB_RENDERER_NO_MOTION}),
        "motion");
    pass.colors[TB_RENDERER_GBUFFER_MOTION] =
        TB_LITERAL(tb_render_graph_color){.texture = recording->gbuffer[TB_RENDERER_GBUFFER_MOTION],
                                          .load = TB_RHI_LOAD_CLEAR,
                                          .clear = {TB_RENDERER_NO_MOTION, TB_RENDERER_NO_MOTION}};
    pass.color_count = TB_RENDERER_GBUFFER_TARGETS;
    recording->depth = tb_renderer_target(renderer, TB_RENDERER_DEPTH_FORMAT, "depth");
    pass.depth =
        TB_LITERAL(tb_render_graph_depth){.texture = recording->depth, .load = TB_RHI_LOAD_CLEAR};
    tb_render_graph_add_pass(renderer->graph, &pass);
}

/* The lit scene and its depth, copied, since what lets light through, or reflects the
 * screen, reads both while it is drawn over them. */
static void tb_renderer_record_scene_behind(const tb_render_graph_pass_context *pass)
{
    const tb_renderer_recording *const recording = (const tb_renderer_recording *)pass->context;
    const uint32_t indices[2] = {tb_renderer_graph_index(pass, recording->settled),
                                 tb_renderer_graph_index(pass, recording->depth)};

    tb_rhi_cmd_pipeline(pass->list, recording->renderer->scene_behind_pipeline);
    tb_rhi_cmd_push_constants(pass->list, indices, sizeof(indices));
    tb_rhi_cmd_draw(pass->list, 3, 1, 0, 0);
}

static void tb_renderer_add_scene_behind_pass(tb_renderer *renderer,
                                              tb_renderer_recording *recording)
{
    tb_render_graph_pass pass = {
        .name = "scene behind", .execute = tb_renderer_record_scene_behind, .context = recording};

    recording->settled = tb_renderer_rays_settle(renderer, &recording->rays, recording->scene);
    recording->behind[0] = tb_renderer_target(renderer, TB_RENDERER_SCENE_FORMAT, "light behind");
    recording->behind[1] = tb_renderer_target(renderer, TB_RENDERER_BEHIND_FORMAT, "depth behind");
    pass.accesses[0] = TB_LITERAL(tb_render_graph_access){.texture = recording->settled,
                                                          .state = TB_RHI_STATE_SHADER_READ};
    pass.accesses[1] = TB_LITERAL(tb_render_graph_access){.texture = recording->depth,
                                                          .state = TB_RHI_STATE_SHADER_READ};
    pass.access_count = 2;
    pass.colors[0] =
        TB_LITERAL(tb_render_graph_color){.texture = recording->behind[0], .load = TB_RHI_LOAD_ANY};
    pass.colors[1] =
        TB_LITERAL(tb_render_graph_color){.texture = recording->behind[1], .load = TB_RHI_LOAD_ANY};
    pass.color_count = 2;
    tb_render_graph_add_pass(renderer->graph, &pass);
}

/* What is seen through, over the scene's light and into its motion. */
static void tb_renderer_add_transparent_pass(tb_renderer *renderer,
                                             tb_renderer_recording *recording)
{
    tb_render_graph_pass pass = {
        .name = "transparent", .execute = tb_renderer_record_transparent, .context = recording};

    if (renderer->transparent_count + renderer->particles.group_count == 0 ||
        recording->lighting == UINT64_MAX)
    {
        return;
    }
    if (tb_renderer_reads_behind(renderer))
    {
        tb_renderer_add_scene_behind_pass(renderer, recording);
    }
    tb_renderer_access_skinned(recording, &pass);
    tb_renderer_access_shadows(recording, &pass);
    for (size_t copy = 0; copy < 2 && tb_renderer_reads_behind(renderer); copy++)
    {
        pass.accesses[pass.access_count] = TB_LITERAL(tb_render_graph_access){
            .texture = recording->behind[copy], .state = TB_RHI_STATE_SHADER_READ};
        pass.access_count++;
    }
    if (recording->fog.gathered.id != 0)
    {
        pass.accesses[pass.access_count] = TB_LITERAL(tb_render_graph_access){
            .texture = recording->fog.gathered, .state = TB_RHI_STATE_SHADER_READ};
        pass.access_count++;
    }
    pass.colors[0] =
        TB_LITERAL(tb_render_graph_color){.texture = recording->scene, .load = TB_RHI_LOAD_KEEP};
    pass.colors[1] = TB_LITERAL(tb_render_graph_color){
        .texture = recording->gbuffer[TB_RENDERER_GBUFFER_MOTION], .load = TB_RHI_LOAD_KEEP};
    recording->temporal.seen_through =
        tb_renderer_target(renderer, TB_RENDERER_SEEN_THROUGH_FORMAT, "surfaces seen through");
    pass.colors[2] = TB_LITERAL(tb_render_graph_color){.texture = recording->temporal.seen_through,
                                                       .load = TB_RHI_LOAD_CLEAR};
    pass.color_count = 3;
    pass.depth =
        TB_LITERAL(tb_render_graph_depth){.texture = recording->depth, .load = TB_RHI_LOAD_KEEP};
    tb_render_graph_add_pass(renderer->graph, &pass);
}

/* The raster lighting mode: the G-buffer, lit into the scene's light, the
 * custom draws and the sky over it, tone mapped into `image`, the swap
 * chain's or the viewport's target, and the lines over that. */
static void tb_renderer_add_deferred_passes(tb_renderer *renderer, tb_renderer_recording *recording,
                                            tb_render_graph_texture image)
{
    tb_render_graph_pass pass = {0};

    tb_renderer_shadows_record(renderer, &recording->shadows);
    recording->light_shadows.skinned = recording->shadows.skinned;
    tb_renderer_light_shadows_record(renderer, &recording->light_shadows);
    tb_renderer_add_gbuffer_pass(renderer, recording);
    memcpy(recording->decals.gbuffer, recording->gbuffer, sizeof(recording->decals.gbuffer));
    recording->decals.depth = recording->depth;
    recording->decals.lighting = recording->lighting;
    tb_renderer_decals_record(renderer, &recording->decals);
    recording->rays.skinned = recording->skinning.vertices;
    recording->rays.base_color = recording->gbuffer[0];
    recording->rays.normal = recording->gbuffer[1];
    recording->rays.surface = recording->gbuffer[2];
    recording->rays.depth = recording->depth;
    recording->rays.motion = recording->gbuffer[TB_RENDERER_GBUFFER_MOTION];
    tb_renderer_rays_record(renderer, &recording->rays);
    recording->occlusion.projection = recording->projection;
    recording->occlusion.depth = recording->depth;
    recording->occlusion.normal = recording->gbuffer[1];
    tb_renderer_occlusion_record(renderer, &recording->occlusion);
    recording->scene = tb_renderer_target(renderer, TB_RENDERER_SCENE_FORMAT, "scene color");
    pass = TB_LITERAL(tb_render_graph_pass){
        .name = "lighting", .execute = tb_renderer_record_lighting, .context = recording};
    for (uint32_t target = 0; target < TB_RENDERER_GBUFFER_MOTION; target++)
    {
        pass.accesses[target] = TB_LITERAL(tb_render_graph_access){
            .texture = recording->gbuffer[target], .state = TB_RHI_STATE_SHADER_READ};
    }
    pass.accesses[TB_RENDERER_GBUFFER_MOTION] = TB_LITERAL(tb_render_graph_access){
        .texture = recording->depth, .state = TB_RHI_STATE_SHADER_READ};
    pass.access_count = TB_RENDERER_GBUFFER_MOTION + 1u;
    tb_renderer_access_shadows(recording, &pass);
    for (size_t effect = 0; effect < TB_RAY_EFFECT_COUNT; effect++)
    {
        if (recording->rays.signals[effect].output.id != 0)
        {
            pass.accesses[pass.access_count] = TB_LITERAL(tb_render_graph_access){
                .texture = recording->rays.signals[effect].output,
                .state = TB_RHI_STATE_SHADER_READ};
            pass.access_count++;
        }
    }
    if (recording->occlusion.output.id != 0)
    {
        pass.accesses[pass.access_count] = TB_LITERAL(tb_render_graph_access){
            .texture = recording->occlusion.output, .state = TB_RHI_STATE_SHADER_READ};
        pass.access_count++;
    }
    pass.colors[0] =
        TB_LITERAL(tb_render_graph_color){.texture = recording->scene, .load = TB_RHI_LOAD_ANY};
    if (recording->lighting == UINT64_MAX)
    {
        /* The frame's uploads had no room for the lighting: the clear color. */
        pass.colors[0].load = TB_RHI_LOAD_CLEAR;
        memcpy(pass.colors[0].clear, &renderer->clear, sizeof(pass.colors[0].clear));
    }
    pass.color_count = 1;
    tb_render_graph_add_pass(renderer->graph, &pass);
    recording->reflection =
        TB_LITERAL(tb_reflection_recording){.projection = recording->projection,
                                            .lighting = recording->lighting,
                                            .base_color = recording->gbuffer[0],
                                            .normal = recording->gbuffer[1],
                                            .surface = recording->gbuffer[2],
                                            .depth = recording->depth,
                                            .occlusion = recording->occlusion.output,
                                            .scene = recording->scene};
    tb_renderer_reflection_record(renderer, &recording->reflection);
    if (renderer->custom_count > 0 || recording->sky != UINT64_MAX)
    {
        pass = TB_LITERAL(tb_render_graph_pass){
            .name = "forward", .execute = tb_renderer_record_forward, .context = recording};
        pass.colors[0] = TB_LITERAL(tb_render_graph_color){.texture = recording->scene,
                                                           .load = TB_RHI_LOAD_KEEP};
        pass.color_count = 1;
        pass.depth = TB_LITERAL(tb_render_graph_depth){.texture = recording->depth,
                                                       .load = TB_RHI_LOAD_KEEP};
        tb_render_graph_add_pass(renderer->graph, &pass);
    }
    recording->fog = TB_LITERAL(tb_fog_recording){.lighting = recording->lighting,
                                                  .depth = recording->depth,
                                                  .shadows = recording->shadows.map,
                                                  .light_shadows = recording->light_shadows.atlas,
                                                  .scene = recording->scene,
                                                  .clip = recording->unjittered_clip};
    tb_renderer_fog_record(renderer, &recording->fog);
    tb_renderer_add_transparent_pass(renderer, recording);
    if (recording->temporal.constants != UINT64_MAX)
    {
        recording->temporal.scene = recording->scene;
        recording->temporal.depth = recording->depth;
        recording->temporal.motion = recording->gbuffer[TB_RENDERER_GBUFFER_MOTION];
        recording->temporal.lighting = recording->lighting;
        recording->temporal.base_color = recording->gbuffer[0];
        recording->temporal.normal = recording->gbuffer[1];
        recording->temporal.surface = recording->gbuffer[2];
        recording->temporal.reflections = recording->rays.signals[TB_RAY_REFLECTIONS].output;
        if (renderer->upscaling)
        {
            tb_renderer_upscaler_record(renderer, &recording->temporal);
        }
        else
        {
            tb_renderer_temporal_record(renderer, &recording->temporal);
        }
    }
    recording->exposure = TB_LITERAL(tb_exposure_recording){
        .scene = recording->temporal.constants != UINT64_MAX ? recording->temporal.output
                                                             : recording->scene};
    tb_renderer_exposure_record(renderer, &recording->exposure);
    recording->pictured = recording->exposure.scene;
    recording->lens = TB_LITERAL(tb_lens_recording){.projection = recording->projection,
                                                    .scene = recording->pictured,
                                                    .depth = recording->depth};
    tb_renderer_lens_record(renderer, &recording->lens);
    if (recording->lens.output.id != 0)
    {
        recording->pictured = recording->lens.output;
    }
    recording->motion_blur = TB_LITERAL(tb_motion_blur_recording){
        .jitter = recording->temporal.jitter,
        .scene = recording->pictured,
        .depth = recording->depth,
        .motion = recording->gbuffer[TB_RENDERER_GBUFFER_MOTION],
        .projection = recording->projection};
    tb_renderer_motion_blur_record(renderer, recording->unjittered_clip, &recording->motion_blur);
    if (recording->motion_blur.output.id != 0)
    {
        recording->pictured = recording->motion_blur.output;
    }
    recording->bloom = TB_LITERAL(tb_bloom_recording){.scene = recording->pictured};
    tb_renderer_bloom_record(renderer, &recording->bloom);
    pass = TB_LITERAL(tb_render_graph_pass){
        .name = "tonemap", .execute = tb_renderer_record_tonemap, .context = recording};
    pass.accesses[0] = TB_LITERAL(tb_render_graph_access){.texture = recording->pictured,
                                                          .state = TB_RHI_STATE_SHADER_READ};
    pass.access_count = 1;
    if (recording->exposure.output.id != 0)
    {
        pass.accesses[1] = TB_LITERAL(tb_render_graph_access){.texture = recording->exposure.output,
                                                              .state = TB_RHI_STATE_SHADER_READ};
        pass.access_count = 2;
    }
    if (recording->bloom.output.id != 0)
    {
        pass.accesses[pass.access_count] = TB_LITERAL(tb_render_graph_access){
            .texture = recording->bloom.output, .state = TB_RHI_STATE_SHADER_READ};
        pass.access_count++;
    }
    /* The bars beside the viewport are cleared to the policy's color; the
     * scene covers the whole of the viewport's target. */
    pass.colors[0] = TB_LITERAL(tb_render_graph_color){.texture = image, .load = TB_RHI_LOAD_CLEAR};
    memcpy(pass.colors[0].clear, &renderer->viewport_policy.bar_color,
           sizeof(pass.colors[0].clear));
    pass.color_count = 1;
    tb_render_graph_add_pass(renderer->graph, &pass);
    if (recording->lines_offset[0] != UINT64_MAX || recording->lines_offset[1] != UINT64_MAX)
    {
        pass = TB_LITERAL(tb_render_graph_pass){.name = "debug lines",
                                                .execute = tb_renderer_record_output_lines,
                                                .context = recording};
        pass.accesses[0] = TB_LITERAL(tb_render_graph_access){.texture = recording->depth,
                                                              .state = TB_RHI_STATE_SHADER_READ};
        pass.access_count = 1;
        pass.colors[0] =
            TB_LITERAL(tb_render_graph_color){.texture = image, .load = TB_RHI_LOAD_KEEP};
        pass.color_count = 1;
        tb_render_graph_add_pass(renderer->graph, &pass);
    }
}

/* The viewport render mode: the raster lighting mode and the design's
 * canvas into the viewport's target, at a pixel a unit, then the target
 * upscaled into the viewport's rectangle of the swap chain's image, with
 * the bars cleared around it. A frame that generates others keeps the scene
 * without the canvas too: `generation` is NULL for any other. */
static void tb_renderer_add_viewport_passes(tb_renderer *renderer, tb_renderer_recording *recording,
                                            tb_canvas_recording *canvas,
                                            tb_generation_recording *generation,
                                            tb_render_graph_texture image)
{
    const uint32_t width = renderer->viewport.target_width;
    const uint32_t height = renderer->viewport.target_height;
    const tb_render_graph_texture target = tb_render_graph_create_texture(
        renderer->graph,
        TB_TEMPORARY(tb_rhi_texture_desc, .format = tb_renderer_output_format(renderer),
                     .width = width, .height = height),
        "viewport target");

    tb_renderer_add_deferred_passes(renderer, recording, target);
    if (generation != NULL)
    {
        tb_renderer_generation_target(renderer, generation, target);
    }
    tb_renderer_canvas_record(renderer, canvas, TB_CANVAS_TARGET_VIEWPORT, target, width, height);
    tb_renderer_upscale_record(renderer, &recording->upscale, target, image);
}

typedef struct tb_renderer_capturing
{
    tb_renderer *renderer;
    tb_render_graph_texture image;
    uint32_t pitch;
} tb_renderer_capturing;

static void tb_renderer_record_capture(const tb_render_graph_pass_context *pass)
{
    const tb_renderer_capturing *const capturing = (const tb_renderer_capturing *)pass->context;

    tb_rhi_cmd_copy_texture_to_buffer(
        pass->list,
        TB_TEMPORARY(tb_rhi_texture_copy, .buffer = capturing->renderer->capture,
                     .row_pitch = capturing->pitch,
                     .texture = tb_render_graph_rhi_texture(pass->graph, capturing->image)));
}

/* Copy the captured frame out of its readback buffer, rows packed. */
static void tb_renderer_keep_capture(tb_renderer *renderer, uint64_t submission, uint32_t pitch)
{
    const size_t row = (size_t)renderer->width * 4u;
    uint8_t *padded = NULL;

    if (tb_rhi_wait(renderer->device, submission) != TB_RHI_OK)
    {
        return;
    }
    padded = (uint8_t *)tb_malloc((size_t)pitch * renderer->height);
    tb_rhi_buffer_read(renderer->device, renderer->capture, 0, padded,
                       (size_t)pitch * renderer->height);
    renderer->captured = (uint8_t *)tb_malloc(row * renderer->height);
    for (uint32_t y = 0; y < renderer->height; y++)
    {
        memcpy(&renderer->captured[row * y], &padded[(size_t)pitch * y], row);
    }
    if (renderer->hdr.on)
    {
        tb_hdr_to_standard(renderer->captured, (size_t)renderer->width * renderer->height,
                           renderer->hdr.white);
    }
    renderer->captured_width = renderer->width;
    renderer->captured_height = renderer->height;
    tb_free(padded);
    tb_rhi_buffer_destroy(renderer->device, renderer->capture);
    renderer->capture = TB_LITERAL(tb_rhi_buffer){0};
}

tb_rhi_result tb_renderer_end_frame(tb_renderer *renderer)
{
    tb_renderer_recording recording = {0};
    tb_renderer_capturing capturing = {0};
    tb_canvas_recording canvas = TB_ZERO;
    tb_generation_recording generation = {0};
    tb_finish_recording finish = {0};
    tb_flashing_recording flashing = {0};
    tb_render_graph_texture chain = {0};
    tb_render_graph_texture image = {0};
    tb_render_graph_texture scene = {0};
    tb_render_graph_pass pass = {0};
    uint64_t submission = 0;
    tb_rhi_result result = TB_RHI_OK;

    TB_ASSERT(renderer != NULL);
    TB_ASSERT_MSG(renderer->in_frame, "a frame ended that was not begun");
    tb_renderer_text_end_frame(renderer);
    renderer->in_frame = false;
    tb_renderer_latency_mark(renderer, TB_LATENCY_SUBMIT_START);
    tb_renderer_upload_frame(renderer, &recording);

    tb_render_graph_begin(renderer->graph);
    chain =
        tb_render_graph_import_texture(renderer->graph, tb_rhi_swap_chain_current(renderer->chain),
                                       TB_RHI_STATE_PRESENT, TB_RHI_STATE_PRESENT, "back buffer");
    image = chain;
    renderer->finishing = renderer->hdr.on || tb_renderer_brightens(renderer);
    const bool limited = tb_renderer_limits_flashing(renderer) && renderer->finishing;
    if (renderer->finishing)
    {
        /* Made for the color its first pass clears it to, which D3D12 asks for. */
        const tb_vec4 bars = renderer->viewport_policy.bar_color;
        image = tb_render_graph_create_texture(
            renderer->graph,
            TB_TEMPORARY(tb_rhi_texture_desc, .format = tb_renderer_output_format(renderer),
                         .width = renderer->width, .height = renderer->height,
                         .clear = {bars.x, bars.y, bars.z, bars.w}),
            "output to finish");
    }
    tb_renderer_skinning_record(renderer, &recording.skinning);
    recording.shadows.skinned.vertices = recording.skinning.vertices;
    tb_renderer_canvas_upload(renderer, &canvas);
    const bool generating =
        tb_renderer_generation_begin(renderer) && recording.temporal.constants != UINT64_MAX;
    scene = generating ? tb_renderer_generation_scene(renderer, &generation) : image;
    if (renderer->viewport.target_width > 0)
    {
        tb_renderer_add_viewport_passes(renderer, &recording, &canvas,
                                        generating ? &generation : NULL, image);
    }
    else if (renderer->deferred)
    {
        tb_renderer_add_deferred_passes(renderer, &recording, scene);
    }
    else
    {
        tb_renderer_add_forward_passes(renderer, &recording, image);
    }
    if (generating)
    {
        tb_renderer_generation_interface(renderer, &generation, &canvas, image);
    }
    tb_renderer_canvas_record(renderer, &canvas, TB_CANVAS_TARGET_FRAME, image, renderer->width,
                              renderer->height);
    if (renderer->finishing)
    {
        const tb_render_graph_texture shown =
            limited ? tb_renderer_flashing_record(renderer, &flashing, image) : image;
        tb_renderer_finish_record(renderer, &finish, shown, limited, chain);
    }
    if (generating)
    {
        tb_renderer_generation_record(renderer, &generation, &recording.temporal);
    }
    if (renderer->capture_next)
    {
        tb_free(renderer->captured);
        renderer->captured = NULL;
        renderer->captured_width = 0;
        renderer->captured_height = 0;
        capturing = TB_LITERAL(tb_renderer_capturing){renderer, chain,
                                                      (renderer->width * 4u + 255u) & ~255u};
        if (tb_rhi_buffer_create(renderer->device,
                                 TB_TEMPORARY(tb_rhi_buffer_desc,
                                              .size = (uint64_t)capturing.pitch * renderer->height,
                                              .memory = TB_RHI_MEMORY_READBACK, .name = "capture"),
                                 &renderer->capture, NULL) == TB_RHI_OK)
        {
            pass = TB_LITERAL(tb_render_graph_pass){.name = "capture",
                                                    .never_cull = true,
                                                    .execute = tb_renderer_record_capture,
                                                    .context = &capturing};
            pass.accesses[0] = TB_LITERAL(tb_render_graph_access){
                .texture = chain, .state = TB_RHI_STATE_COPY_SOURCE};
            pass.access_count = 1;
            tb_render_graph_add_pass(renderer->graph, &pass);
        }
    }
    tb_renderer_latency_submitting(renderer);
    result = tb_render_graph_execute(renderer->graph, &submission);
    tb_renderer_latency_submitted(renderer, submission);
    renderer->frames[renderer->slot].submission = submission;
    tb_renderer_temporal_end_frame(renderer, recording.unjittered_clip);
    tb_renderer_upscaler_end_frame(renderer);
    tb_renderer_rays_end_frame(renderer);
    if (renderer->capture.generation != 0 && result == TB_RHI_OK)
    {
        tb_renderer_keep_capture(renderer, submission, capturing.pitch);
    }
    else if (renderer->capture.generation != 0)
    {
        /* The frame ran none of its work: there is nothing to keep. */
        tb_rhi_buffer_destroy(renderer->device, renderer->capture);
        renderer->capture = TB_LITERAL(tb_rhi_buffer){0};
    }
    renderer->capture_next = false;
    if (result != TB_RHI_OK)
    {
        return result;
    }
    tb_renderer_latency_mark(renderer, TB_LATENCY_PRESENT_START);
    result = tb_rhi_swap_chain_present(renderer->chain);
    tb_renderer_latency_mark(renderer, TB_LATENCY_PRESENT_END);
    tb_renderer_generation_presented(renderer);
    return result;
}

void tb_renderer_capture_next_frame(tb_renderer *renderer)
{
    TB_ASSERT(renderer != NULL);
    renderer->capture_next = true;
}

const uint8_t *tb_renderer_captured(const tb_renderer *renderer, uint32_t *width, uint32_t *height)
{
    TB_ASSERT(renderer != NULL && width != NULL && height != NULL);
    *width = renderer->captured_width;
    *height = renderer->captured_height;
    return renderer->captured;
}
