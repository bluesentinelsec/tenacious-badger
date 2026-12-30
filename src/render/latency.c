/* Low latency: when a renderer's frames begin, by the engine's own pacing or a
 * vendor's reducer, and how long their input took to be drawn. */
#include "renderer_internal.h"

#include "badger/assert.h"
#include "badger/engine_settings.h"
#include "badger/fmt.h"
#include "badger/log.h"
#include "badger/platform.h"
#include "badger/str.h"

#include <string.h>

#define TB_LATENCY_NANOSECONDS 1e9

bool tb_renderer_add_latency_reducer(tb_renderer *renderer, const tb_latency_reducer *reducer)
{
    tb_renderer_latency *latency = NULL;

    TB_ASSERT(renderer != NULL && reducer != NULL);
    TB_ASSERT(reducer->name != NULL && reducer->title != NULL && reducer->available != NULL &&
              reducer->create != NULL && reducer->destroy != NULL && reducer->set_mode != NULL &&
              reducer->sleep != NULL && reducer->mark != NULL && reducer->report != NULL);
    latency = &renderer->latency;
    if (latency->reducer_count == TB_RENDERER_MAX_LATENCY_REDUCERS)
    {
        return false;
    }
    for (size_t index = 0; index < latency->reducer_count; index++)
    {
        if (tb_str_equal(latency->reducers[index]->name, reducer->name))
        {
            return false;
        }
    }
    latency->reducers[latency->reducer_count] = reducer;
    latency->reducer_count++;
    return true;
}

bool tb_renderer_latency_reducer_available(const tb_renderer *renderer, tb_latency_error *error)
{
    tb_latency_error ignored = {0};
    tb_latency_error *const why = error != NULL ? error : &ignored;

    TB_ASSERT(renderer != NULL);
    *why = TB_LITERAL(tb_latency_error){0};
    if (renderer->latency.reducer_count == 0)
    {
        (void)tb_fmt_buffer(why->message, sizeof(why->message), "there is no latency reducer");
    }
    for (size_t index = 0; index < renderer->latency.reducer_count; index++)
    {
        if (renderer->latency.reducers[index]->available(renderer->device, why))
        {
            *why = TB_LITERAL(tb_latency_error){0};
            return true;
        }
    }
    return false;
}

void tb_renderer_set_latency(tb_renderer *renderer, tb_latency_mode mode)
{
    TB_ASSERT(renderer != NULL);
    TB_ASSERT(mode >= TB_LATENCY_OFF && mode <= TB_LATENCY_BOOST);
    renderer->latency.mode_asked = mode;
}

tb_latency_mode tb_renderer_latency_from_settings(const struct tb_engine_settings *engine)
{
    TB_ASSERT(engine != NULL);
    return (tb_latency_mode)tb_setting_choice(engine->graphics.low_latency);
}

void tb_renderer_latency_status_of(const tb_renderer *renderer, tb_renderer_latency_status *status)
{
    TB_ASSERT(renderer != NULL && status != NULL);
    const tb_renderer_latency *const latency = &renderer->latency;

    *status = TB_LITERAL(tb_renderer_latency_status){.running = latency->reducer,
                                                     .why_not = latency->why_not,
                                                     .mode = latency->mode,
                                                     .last = latency->last};
    if (latency->reducer != NULL && !latency->reducer->report(latency->state, &status->last))
    {
        status->last = latency->last;
    }
}

void tb_renderer_latency_stop(tb_renderer *renderer)
{
    tb_renderer_latency *const latency = &renderer->latency;

    if (latency->reducer != NULL)
    {
        latency->reducer->destroy(latency->state);
    }
    latency->reducer = NULL;
    latency->state = NULL;
    latency->sought = false;
    latency->submission = 0;
    latency->pacer = TB_LITERAL(tb_frame_pacer){0};
}

/* Start the first reducer that runs here, or none, once for each device. */
static void tb_latency_seek(tb_renderer *renderer)
{
    tb_renderer_latency *const latency = &renderer->latency;

    if (latency->reducer_count > 0 && tb_rhi_wait_idle(renderer->device) != TB_RHI_OK)
    {
        return;
    }
    latency->sought = true;
    latency->why_not = TB_LITERAL(tb_latency_error){0};
    for (size_t index = 0; index < latency->reducer_count; index++)
    {
        const tb_latency_reducer *const reducer = latency->reducers[index];
        tb_latency_error why = {0};

        if (reducer->available(renderer->device, &why) &&
            reducer->create(renderer->device, renderer->log, &latency->state, &why))
        {
            latency->reducer = reducer;
            latency->why_not = TB_LITERAL(tb_latency_error){0};
            return;
        }
        latency->state = NULL;
        (void)tb_fmt_buffer(latency->why_not.message, sizeof(latency->why_not.message), "%s: %s",
                            reducer->title, why.message);
        if (renderer->log != NULL)
        {
            (void)tb_log_info(renderer->log, "%s does not run, and the engine paces frames: %s",
                              reducer->title, why.message);
        }
    }
}

/* Take the mode asked for, and start a reducer when one is first wanted. */
static void tb_latency_apply_mode(tb_renderer *renderer)
{
    tb_renderer_latency *const latency = &renderer->latency;
    /* A generated frame holds the rendered one back, which low latency makes
     * up for, and which vendors ask for with their own. */
    const tb_latency_mode asked =
        latency->mode_asked == TB_LATENCY_OFF && renderer->generation.generator != NULL
            ? TB_LATENCY_ON
            : latency->mode_asked;
    const bool seek = asked != TB_LATENCY_OFF && !latency->sought;

    if (seek)
    {
        tb_latency_seek(renderer);
    }
    if (latency->mode == asked && !seek)
    {
        return;
    }
    latency->mode = asked;
    latency->pacer = TB_LITERAL(tb_frame_pacer){0};
    if (latency->reducer != NULL)
    {
        latency->reducer->set_mode(latency->state, latency->mode);
    }
}

tb_rhi_result tb_renderer_latency_follow_gpu(tb_renderer *renderer, uint32_t slot)
{
    tb_renderer_latency *const latency = &renderer->latency;
    const uint64_t before = renderer->frames[slot].submission;
    const uint64_t completed = tb_rhi_completed(renderer->device);
    const tb_rhi_result result = tb_rhi_wait(renderer->device, before);

    if (completed >= latency->submission)
    {
        tb_frame_pacer_idle(&latency->pacer, tb_platform_clock_nanoseconds());
    }
    else if (completed < before && result == TB_RHI_OK)
    {
        tb_frame_pacer_turned(&latency->pacer, tb_platform_clock_nanoseconds());
    }
    return result;
}

/* The engine's own wait. It ends early where the device is lost, which the
 * frame then finds. */
static void tb_latency_pace(tb_renderer *renderer)
{
    if (tb_renderer_latency_follow_gpu(renderer, (renderer->slot + 1) % TB_RENDERER_FRAMES) !=
        TB_RHI_OK)
    {
        return;
    }
    const uint64_t now = tb_platform_clock_nanoseconds();
    const uint64_t begin = tb_frame_pacer_begin(&renderer->latency.pacer, now);
    if (begin > now)
    {
        tb_platform_wait_until(begin);
    }
}

void tb_renderer_latency_mark(tb_renderer *renderer, tb_latency_marker marker)
{
    const tb_renderer_latency *const latency = &renderer->latency;

    if (latency->reducer != NULL)
    {
        latency->reducer->mark(latency->state, latency->frame, marker);
    }
}

/* Begin the next frame, holding it back first where `may_wait`. */
static void tb_latency_begin(tb_renderer *renderer, bool may_wait)
{
    tb_renderer_latency *const latency = &renderer->latency;

    tb_latency_apply_mode(renderer);
    latency->frame++;
    if (latency->reducer != NULL)
    {
        latency->reducer->sleep(latency->state, latency->frame);
    }
    else if (may_wait && latency->mode != TB_LATENCY_OFF)
    {
        tb_latency_pace(renderer);
    }
    latency->begun = true;
    latency->began = tb_platform_clock_nanoseconds();
    tb_renderer_latency_mark(renderer, TB_LATENCY_SIMULATION_START);
}

void tb_renderer_wait_for_input(tb_renderer *renderer)
{
    TB_ASSERT(renderer != NULL);
    TB_ASSERT_MSG(!renderer->in_frame, "input is waited for outside a frame");
    tb_latency_begin(renderer, true);
}

void tb_renderer_latency_begin_frame(tb_renderer *renderer)
{
    if (!renderer->latency.begun)
    {
        /* The input this frame shows was read already: a wait of the
         * engine's own would only make it older. */
        tb_latency_begin(renderer, false);
    }
    tb_renderer_latency_mark(renderer, TB_LATENCY_SIMULATION_END);
}

void tb_renderer_latency_submitting(tb_renderer *renderer)
{
    renderer->latency.starved = tb_rhi_completed(renderer->device) >= renderer->latency.submission;
}

void tb_renderer_latency_submitted(tb_renderer *renderer, uint64_t submission)
{
    tb_renderer_latency *const latency = &renderer->latency;
    const uint64_t now = tb_platform_clock_nanoseconds();
    const double gpu = tb_render_graph_gpu_seconds(renderer->graph);
    const uint64_t complete =
        tb_frame_pacer_submitted(&latency->pacer, latency->began, now,
                                 (uint64_t)(gpu * TB_LATENCY_NANOSECONDS), latency->starved);

    latency->begun = false;
    latency->submission = submission;
    latency->last = TB_LITERAL(tb_latency_report){
        .frame = latency->frame,
        .submit_seconds = (double)(now - latency->began) / TB_LATENCY_NANOSECONDS,
        .gpu_seconds = gpu,
        .complete_seconds = (double)(complete - latency->began) / TB_LATENCY_NANOSECONDS};
    tb_renderer_latency_mark(renderer, TB_LATENCY_SUBMIT_END);
}
