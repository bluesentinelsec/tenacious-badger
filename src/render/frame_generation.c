/* Frame generation: the generators a renderer is given, which runs, when it
 * rests, and what it is handed of each frame. */
#include "renderer_internal.h"

#include "badger/assert.h"
#include "badger/engine_settings.h"
#include "badger/fmt.h"
#include "badger/log.h"
#include "badger/str.h"

/* Frames of one size drawn before generating between them: while a window is
 * dragged by its border none are made, as each size stops the generator. */
#define TB_GENERATION_STEADY_FRAMES 8u

/* ---------------------------------------------------------------------------
 * Which there are, and which runs.
 * ------------------------------------------------------------------------- */

bool tb_renderer_add_frame_generator(tb_renderer *renderer, const tb_frame_generator *generator)
{
    TB_ASSERT(renderer != NULL && generator != NULL);
    TB_ASSERT(generator->name != NULL && generator->title != NULL && generator->available != NULL &&
              generator->create != NULL && generator->destroy != NULL && generator->most != NULL &&
              generator->generate != NULL && generator->record != NULL &&
              generator->presented != NULL);
    tb_renderer_generation *const generation = &renderer->generation;

    if (generation->generator_count == TB_RENDERER_MAX_FRAME_GENERATORS)
    {
        return false;
    }
    for (size_t index = 0; index < generation->generator_count; index++)
    {
        if (tb_str_equal(generation->generators[index]->name, generator->name))
        {
            return false;
        }
    }
    generation->generators[generation->generator_count] = generator;
    generation->generator_count++;
    return true;
}

void tb_renderer_set_frame_generation(tb_renderer *renderer, tb_frame_generation mode)
{
    TB_ASSERT(renderer != NULL);
    TB_ASSERT(mode >= TB_FRAME_GENERATION_OFF && mode < TB_FRAME_GENERATION_COUNT);
    renderer->generation.mode = mode;
}

tb_frame_generation tb_renderer_frame_generation_from_settings(
    const struct tb_engine_settings *engine)
{
    TB_ASSERT(engine != NULL);
    return (tb_frame_generation)tb_setting_choice(engine->graphics.frame_generation);
}

uint32_t tb_renderer_frame_generation_most(const tb_renderer *renderer,
                                           tb_frame_generator_error *error)
{
    tb_frame_generator_error ignored = {0};
    tb_frame_generator_error *const why = error != NULL ? error : &ignored;

    TB_ASSERT(renderer != NULL);
    const tb_renderer_generation *const generation = &renderer->generation;
    *why = TB_LITERAL(tb_frame_generator_error){0};
    if (generation->most > 0)
    {
        return generation->most;
    }
    if (!renderer->deferred || !renderer->capabilities.temporal_aa)
    {
        (void)tb_fmt_buffer(why->message, sizeof(why->message),
                            "frame generation needs the full profile: %s",
                            renderer->capabilities.reason);
        return 0;
    }
    if (generation->generator_count == 0)
    {
        (void)tb_fmt_buffer(why->message, sizeof(why->message), "there is no frame generator");
    }
    for (size_t index = 0; index < generation->generator_count; index++)
    {
        if (generation->generators[index]->available(renderer->device, why))
        {
            *why = TB_LITERAL(tb_frame_generator_error){0};
            return 1;
        }
    }
    return 0;
}

void tb_renderer_hold_frame_generation(tb_renderer *renderer)
{
    TB_ASSERT(renderer != NULL);
    renderer->generation.held = true;
}

void tb_renderer_generation_status_of(const tb_renderer *renderer,
                                      tb_renderer_generation_status *status)
{
    TB_ASSERT(renderer != NULL && status != NULL);
    const tb_renderer_generation *const generation = &renderer->generation;

    *status = TB_LITERAL(tb_renderer_generation_status){.running = generation->generator,
                                                        .why_not = generation->why_not,
                                                        .generated = generation->generated,
                                                        .resting = generation->resting,
                                                        .rendered = generation->rendered,
                                                        .shown = generation->shown};
}

void tb_renderer_generation_stop(tb_renderer *renderer)
{
    tb_renderer_generation *const generation = &renderer->generation;

    TB_ASSERT_MSG(renderer->chain == NULL, "a generator goes after the chain it shows through");
    if (generation->generator != NULL)
    {
        generation->generator->destroy(generation->state);
    }
    generation->generator = NULL;
    generation->state = NULL;
    generation->sought = false;
    generation->generated = 0;
    generation->automatic = false;
    generation->steady = 0;
    generation->resting = NULL;
}

/* Say why a generator does not run, in the status and in the log. */
static void tb_generation_refuse(tb_renderer *renderer, const tb_frame_generator *generator,
                                 const char *why)
{
    tb_frame_generator_error *const why_not = &renderer->generation.why_not;

    (void)tb_fmt_buffer(why_not->message, sizeof(why_not->message), "%s: %s", generator->title,
                        why);
    if (renderer->log != NULL)
    {
        (void)tb_log_warning(renderer->log,
                             "%s does not run, and rendered frames alone are shown: %s",
                             generator->title, why);
    }
}

/* Let the swap chain go, so that the next is made with or without a generator
 * before it: false where the device is lost, which the frame then finds. */
static bool tb_generation_drop_chain(tb_renderer *renderer)
{
    if (tb_rhi_wait_idle(renderer->device) != TB_RHI_OK)
    {
        return false;
    }
    tb_rhi_swap_chain_destroy(renderer->chain);
    renderer->chain = NULL;
    return true;
}

/* Start the first generator that runs here, or none, once for each device. */
static void tb_generation_seek(tb_renderer *renderer)
{
    tb_renderer_generation *const generation = &renderer->generation;

    generation->why_not = TB_LITERAL(tb_frame_generator_error){0};
    for (size_t index = 0; index < generation->generator_count; index++)
    {
        const tb_frame_generator *const generator = generation->generators[index];
        tb_frame_generator_error why = {0};

        /* The window keeps its chain unless there is something to gain. */
        if (generator->available(renderer->device, &why))
        {
            if (!tb_generation_drop_chain(renderer))
            {
                return;
            }
            if (generator->create(renderer->device, renderer->log, &generation->state, &why))
            {
                generation->generator = generator;
                /* Its swap chain is new, and low latency, which it may need, is
                 * turned on for it from the next frame on. */
                generation->steady = 0;
                generation->why_not = TB_LITERAL(tb_frame_generator_error){0};
                break;
            }
            generation->state = NULL;
        }
        tb_generation_refuse(renderer, generator, why.message);
    }
    generation->sought = true;
}

/* Stop the one that failed, and look for no other on this device until
 * generation is turned off and on again. */
static void tb_generation_fail(tb_renderer *renderer)
{
    tb_renderer_generation *const generation = &renderer->generation;
    const tb_frame_generator *const generator = generation->generator;

    if (!tb_generation_drop_chain(renderer))
    {
        return;
    }
    tb_renderer_generation_stop(renderer);
    generation->sought = true;
    tb_generation_refuse(renderer, generator, generation->failure.message);
    generation->failure = TB_LITERAL(tb_frame_generator_error){0};
}

void tb_renderer_generation_prepare(tb_renderer *renderer)
{
    tb_renderer_generation *const generation = &renderer->generation;

    if (generation->failure.message[0] != '\0')
    {
        tb_generation_fail(renderer);
    }
    if (generation->mode != TB_FRAME_GENERATION_OFF)
    {
        if (!generation->sought && renderer->deferred)
        {
            tb_generation_seek(renderer);
        }
        return;
    }
    generation->why_not = TB_LITERAL(tb_frame_generator_error){0};
    generation->sought = false;
    if (generation->generator != NULL && tb_generation_drop_chain(renderer))
    {
        tb_renderer_generation_stop(renderer);
    }
}

/* A generator that says it failed and not why is stopped all the same. */
static void tb_generation_failed(tb_renderer *renderer, const char *why)
{
    tb_frame_generator_error *const failure = &renderer->generation.failure;

    (void)tb_fmt_buffer(failure->message, sizeof(failure->message), "%s",
                        why[0] != '\0' ? why : "it failed");
}

void tb_renderer_generation_chain_failed(tb_renderer *renderer, const char *why)
{
    if (renderer->generation.generator != NULL)
    {
        tb_generation_failed(renderer, why);
    }
}

/* ---------------------------------------------------------------------------
 * When it rests.
 * ------------------------------------------------------------------------- */

static void tb_generation_tell(tb_renderer *renderer, uint32_t generated, bool automatic)
{
    tb_renderer_generation *const generation = &renderer->generation;

    if (generation->generator == NULL ||
        (generation->generated == generated && generation->automatic == automatic))
    {
        return;
    }
    generation->generated = generated;
    generation->automatic = automatic;
    generation->generator->generate(generation->state, generated, automatic);
}

void tb_renderer_generation_unsteady(tb_renderer *renderer)
{
    renderer->generation.steady = 0;
    tb_generation_tell(renderer, 0, false);
}

/* Why this frame is shown without generated ones before it; NULL where they
 * are made. */
static const char *tb_generation_rests(const tb_renderer *renderer)
{
    const tb_renderer_generation *const generation = &renderer->generation;

    if (generation->held)
    {
        return "it is held off, as in a menu or a pause";
    }
    if (!renderer->quality.temporal_aa)
    {
        return "it needs temporal anti-aliasing or an upscaler";
    }
    if (generation->steady < TB_GENERATION_STEADY_FRAMES)
    {
        return "the window is changing";
    }
    if (renderer->quality.reduce_flashing)
    {
        return "flashing is reduced, which made frames would undo";
    }
    return NULL;
}

bool tb_renderer_generation_begin(tb_renderer *renderer)
{
    tb_renderer_generation *const generation = &renderer->generation;
    const bool automatic = generation->mode == TB_FRAME_GENERATION_AUTO;

    if (generation->steady < TB_GENERATION_STEADY_FRAMES)
    {
        generation->steady++;
    }
    generation->resting = generation->generator == NULL ? NULL : tb_generation_rests(renderer);
    generation->held = false;
    if (generation->generator == NULL)
    {
        return false;
    }
    if (generation->resting != NULL)
    {
        tb_generation_tell(renderer, 0, false);
        return false;
    }
    const uint32_t most =
        generation->generator->most(generation->state, renderer->width, renderer->height);
    if (most == 0)
    {
        generation->resting = "the window is too small for it";
        tb_generation_tell(renderer, 0, false);
        return false;
    }
    generation->most = most;
    const uint32_t asked = automatic ? most : (uint32_t)generation->mode;
    tb_generation_tell(renderer, asked < most ? asked : most, automatic);
    return true;
}

/* ---------------------------------------------------------------------------
 * A frame's passes.
 * ------------------------------------------------------------------------- */

tb_render_graph_texture tb_renderer_generation_scene(tb_renderer *renderer,
                                                     tb_generation_recording *recording)
{
    tb_rhi_texture_desc desc = {.format = tb_renderer_output_format(renderer),
                                .width = renderer->width,
                                .height = renderer->height};

    recording->renderer = renderer;
    recording->scene =
        tb_render_graph_create_texture(renderer->graph, &desc, "scene without the interface");
    desc.format = TB_CANVAS_OPACITY_FORMAT;
    recording->opacity =
        tb_render_graph_create_texture(renderer->graph, &desc, "interface opacity");
    return recording->scene;
}

/* The pass's load clears its target, and nothing is drawn. */
static void tb_generation_clear_execute(const tb_render_graph_pass_context *pass)
{
    (void)pass;
}

/* Clear a texture of opacity: nothing covers it yet. */
static void tb_generation_clear(tb_renderer *renderer, tb_generation_recording *recording,
                                tb_render_graph_texture opacity)
{
    tb_render_graph_pass pass = {.name = "clear interface opacity",
                                 .execute = tb_generation_clear_execute,
                                 .context = recording};

    pass.colors[0] =
        TB_LITERAL(tb_render_graph_color){.texture = opacity, .load = TB_RHI_LOAD_CLEAR};
    pass.color_count = 1;
    tb_render_graph_add_pass(renderer->graph, &pass);
}

void tb_renderer_generation_target(tb_renderer *renderer, tb_generation_recording *recording,
                                   tb_render_graph_texture target)
{
    tb_renderer_upscale_record(renderer, &recording->scene_upscale, target, recording->scene);
}

void tb_renderer_generation_interface(tb_renderer *renderer, tb_generation_recording *recording,
                                      tb_canvas_recording *canvas, tb_render_graph_texture image)
{
    const tb_viewport *const viewport = &renderer->viewport;

    if (viewport->target_width > 0)
    {
        /* The design's canvas is part of the target, which is shown already. */
        recording->target_opacity = tb_render_graph_create_texture(
            renderer->graph,
            TB_TEMPORARY(tb_rhi_texture_desc, .format = TB_CANVAS_OPACITY_FORMAT,
                         .width = viewport->target_width, .height = viewport->target_height),
            "interface opacity in the viewport");
        tb_generation_clear(renderer, recording, recording->target_opacity);
        tb_renderer_canvas_record_opacity(renderer, canvas, TB_CANVAS_TARGET_VIEWPORT,
                                          recording->target_opacity, viewport->target_width,
                                          viewport->target_height);
        tb_renderer_upscale_record_opacity(renderer, &recording->opacity_upscale,
                                           recording->target_opacity, recording->opacity);
    }
    else
    {
        tb_renderer_copy_record(renderer, &recording->copy, recording->scene, image);
        tb_generation_clear(renderer, recording, recording->opacity);
    }
    tb_renderer_canvas_record_opacity(renderer, canvas, TB_CANVAS_TARGET_FRAME, recording->opacity,
                                      renderer->width, renderer->height);
}

/* Where in the swap chain's image the camera's picture is. */
static tb_rhi_rect tb_generation_rect(const tb_renderer *renderer)
{
    const tb_viewport *const viewport = &renderer->viewport;

    if (viewport->target_width > 0)
    {
        return TB_LITERAL(tb_rhi_rect){(int32_t)viewport->x, (int32_t)viewport->y, viewport->width,
                                       viewport->height};
    }
    return renderer->scene_rect;
}

static void tb_generation_execute(const tb_render_graph_pass_context *pass)
{
    const tb_generation_recording *const recording = (const tb_generation_recording *)pass->context;
    tb_renderer *const renderer = recording->renderer;
    tb_renderer_generation *const generation = &renderer->generation;
    const tb_temporal_recording *const temporal = recording->temporal;
    const tb_camera *const camera = &renderer->camera;
    tb_frame_generator_error why = {0};
    const tb_frame_generator_frame frame = {
        .list = pass->list,
        .frame = renderer->latency.frame,
        .depth = tb_render_graph_rhi_texture(pass->graph, temporal->depth),
        .motion = tb_render_graph_rhi_texture(pass->graph, temporal->full_motion),
        .scene = tb_render_graph_rhi_texture(pass->graph, recording->scene),
        .interface_opacity = tb_render_graph_rhi_texture(pass->graph, recording->opacity),
        .render_width = renderer->render_width,
        .render_height = renderer->render_height,
        .output_width = renderer->width,
        .output_height = renderer->height,
        .rect = tb_generation_rect(renderer),
        .jitter = temporal->jitter,
        .view = tb_camera_view(camera),
        .projection = tb_renderer_projection(renderer),
        .clip_to_previous = temporal->clip_to_previous,
        .near_plane = camera->near_plane,
        .far_plane = camera->far_plane,
        .orthographic = camera->projection == TB_CAMERA_ORTHOGRAPHIC,
        .reset = !temporal->follows};

    if (!generation->generator->record(generation->state, &frame, &why))
    {
        tb_generation_failed(renderer, why.message);
        tb_generation_tell(renderer, 0, false);
    }
}

void tb_renderer_generation_record(tb_renderer *renderer, tb_generation_recording *recording,
                                   tb_temporal_recording *temporal)
{
    tb_render_graph_pass pass = {.name = renderer->generation.generator->title,
                                 .never_cull = true,
                                 .execute = tb_generation_execute,
                                 .context = recording};

    recording->temporal = temporal;
    if (renderer->finishing)
    {
        /* A generator takes the scene as the swap chain holds it. */
        const tb_render_graph_texture encoded = tb_render_graph_create_texture(
            renderer->graph,
            TB_TEMPORARY(tb_rhi_texture_desc,
                         .format =
                             renderer->hdr.on ? TB_RENDERER_HDR10_FORMAT : TB_RENDERER_COLOR_FORMAT,
                         .width = renderer->width, .height = renderer->height),
            "scene without the interface, finished");
        tb_renderer_finish_record(renderer, &recording->finish, recording->scene, false, encoded);
        recording->scene = encoded;
    }
    if (temporal->full_motion.id == 0)
    {
        tb_renderer_full_motion_record(renderer, temporal);
    }
    const tb_render_graph_texture read[] = {temporal->depth, temporal->full_motion,
                                            recording->scene, recording->opacity};
    for (uint32_t index = 0; index < sizeof(read) / sizeof(read[0]); index++)
    {
        pass.accesses[index] = TB_LITERAL(tb_render_graph_access){
            .texture = read[index], .state = TB_RHI_STATE_SHADER_READ};
        pass.access_count++;
    }
    tb_render_graph_add_pass(renderer->graph, &pass);
}

void tb_renderer_generation_presented(tb_renderer *renderer)
{
    tb_renderer_generation *const generation = &renderer->generation;
    uint32_t shown = 1;

    if (generation->generator != NULL)
    {
        tb_frame_generator_error why = {0};
        shown = generation->generator->presented(generation->state, &why);
        if (shown == 0)
        {
            tb_generation_failed(renderer, why.message);
            shown = 1;
        }
    }
    generation->rendered++;
    generation->shown += shown;
}
