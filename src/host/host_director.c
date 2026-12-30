/* The director: a scene's lifecycle, its time, and the fades around it. */
#include "host_director.h"

#include "host_context.h"
#include "host_kit_scene.h"

#include "badger/fmt.h"
#include "badger/memory.h"

/* Bytes of why a scene was not shown. */
#define TB_HOST_FAILURE_CAPACITY 256

static const char *const tb_host_phase_names[TB_HOST_PHASE_COUNT] = {
    "home",    "to_scene", "loading", "scene_in", "playing",
    "to_home", "home_in",  "to_exit", "exited"};

struct tb_host_director
{
    tb_host_director_options options;
    tb_host_phase phase;
    tb_fade fade;
    const tb_host_entry *entry; /* From open to destroy. */
    void *state;                /* The scene's. */
    bool created;               /* create was called, and destroy is owed. */
    bool entered;               /* enter was called, and leave is owed. */
    bool paused;
    float progress;
    tb_host_time time; /* The scene's. */
    uint32_t width;
    uint32_t height;
    char failure[TB_HOST_FAILURE_CAPACITY];
};

static void tb_host_director_trace_scene(const tb_host_director *director, const char *what)
{
    if (director->options.trace != NULL)
    {
        director->options.trace(director->options.user, director->entry, what);
    }
}

static void tb_host_director_fade_to(tb_host_director *director, double darkness)
{
    tb_fade_start(&director->fade, darkness, director->options.fade_seconds,
                  director->options.ease);
}

tb_host_director *tb_host_director_create(const tb_host_director_options *options)
{
    tb_host_director *const director = (tb_host_director *)tb_calloc(1, sizeof(*director));
    const tb_fade clear = TB_FADE_CLEAR;

    director->options = *options;
    director->phase = TB_HOST_PHASE_HOME;
    director->fade = clear;
    return director;
}

/* Leave the scene, if it entered, and destroy it, if it was made. */
static void tb_host_director_end_scene(tb_host_director *director)
{
    tb_host_context *const context = director->options.context;
    const tb_host_scene *scene = NULL;

    if (director->entry == NULL)
    {
        return;
    }
    scene = tb_host_scene_functions(director->entry->scene);
    if (director->entered && scene->leave != NULL)
    {
        scene->leave(context, director->state);
        tb_host_director_trace_scene(director, "leave");
    }
    if (director->created && scene->destroy != NULL)
    {
        scene->destroy(context, director->state);
        tb_host_director_trace_scene(director, "destroy");
    }
    tb_host_context_end(context);
    director->entry = NULL;
    director->state = NULL;
    director->created = false;
    director->entered = false;
    director->paused = false;
}

void tb_host_director_destroy(tb_host_director *director)
{
    if (director == NULL)
    {
        return;
    }
    tb_host_director_end_scene(director);
    tb_free(director);
}

void tb_host_director_set_fade(tb_host_director *director, double seconds, tb_fade_ease ease)
{
    director->options.fade_seconds = seconds;
    director->options.ease = ease;
}

bool tb_host_director_open(tb_host_director *director, const tb_host_entry *entry)
{
    if (director->phase != TB_HOST_PHASE_HOME)
    {
        return false;
    }
    director->entry = entry;
    director->failure[0] = '\0';
    director->progress = 0.0f;
    director->phase = TB_HOST_PHASE_TO_SCENE;
    tb_host_director_fade_to(director, 1.0);
    return true;
}

static void tb_host_director_create_scene(tb_host_director *director);

bool tb_host_director_play(tb_host_director *director, const tb_host_entry *entry)
{
    if (director->phase != TB_HOST_PHASE_HOME)
    {
        return false;
    }
    director->entry = entry;
    director->failure[0] = '\0';
    director->progress = 0.0f;
    tb_host_director_create_scene(director);
    return true;
}

bool tb_host_director_return_home(tb_host_director *director)
{
    if (director->phase != TB_HOST_PHASE_PLAYING && director->phase != TB_HOST_PHASE_SCENE_IN)
    {
        return false;
    }
    director->phase = TB_HOST_PHASE_TO_HOME;
    tb_host_director_fade_to(director, 1.0);
    return true;
}

bool tb_host_director_exit(tb_host_director *director)
{
    if (director->phase == TB_HOST_PHASE_TO_EXIT || director->phase == TB_HOST_PHASE_EXITED)
    {
        return false;
    }
    director->phase = TB_HOST_PHASE_TO_EXIT;
    tb_host_director_fade_to(director, 1.0);
    return true;
}

void tb_host_director_set_paused(tb_host_director *director, bool paused)
{
    const tb_host_scene *scene = NULL;

    if (paused == director->paused || !director->entered)
    {
        return;
    }
    director->paused = paused;
    scene = tb_host_scene_functions(director->entry->scene);
    if (paused && scene->pause != NULL)
    {
        scene->pause(director->options.context, director->state);
    }
    if (!paused && scene->resume != NULL)
    {
        scene->resume(director->options.context, director->state);
    }
    tb_host_director_trace_scene(director, paused ? "pause" : "resume");
}

bool tb_host_director_paused(const tb_host_director *director)
{
    return director->paused;
}

void tb_host_director_tick(tb_host_director *director, double tick_seconds)
{
    const tb_host_scene *scene = NULL;

    if (!director->entered || director->paused)
    {
        return;
    }
    scene = tb_host_scene_functions(director->entry->scene);
    director->time.tick_seconds = tick_seconds;
    if (scene->tick != NULL)
    {
        scene->tick(director->options.context, director->state, &director->time);
    }
    director->time.tick++;
    director->time.seconds = (double)director->time.tick * tick_seconds;
}

/* ---------------------------------------------------------------------------
 * The phases.
 * ------------------------------------------------------------------------- */

/* The scene was not shown: say why, and fade the home screen back in. */
static void tb_host_director_fail(tb_host_director *director, const char *why)
{
    (void)tb_fmt_buffer(director->failure, sizeof(director->failure), "%s %s",
                        director->entry->title, why);
    tb_host_director_trace_scene(director, "failed");
    tb_host_director_end_scene(director);
    director->phase = TB_HOST_PHASE_HOME_IN;
    tb_host_director_fade_to(director, 0.0);
}

/* Behind the black: make the scene, and begin loading it. */
static void tb_host_director_create_scene(tb_host_director *director)
{
    tb_host_context *const context = director->options.context;
    const tb_host_scene *const scene = tb_host_scene_functions(director->entry->scene);

    tb_host_context_begin(context, director->entry);
    director->time = TB_LITERAL(tb_host_time){0};
    director->paused = false;
    director->created = true;
    director->phase = TB_HOST_PHASE_LOADING;
    tb_host_director_trace_scene(director, "create");
    if (scene->create != NULL && !scene->create(context, &director->state))
    {
        tb_host_director_fail(director, "could not be made.");
    }
}

/* One step of loading; once done, the scene enters and the black lifts. */
static void tb_host_director_load(tb_host_director *director)
{
    tb_host_context *const context = director->options.context;
    const tb_host_scene *const scene = tb_host_scene_functions(director->entry->scene);
    tb_host_load status = TB_HOST_LOAD_DONE;

    if (scene->load != NULL)
    {
        status = scene->load(context, director->state, &director->progress);
        tb_host_director_trace_scene(director, "load");
    }
    if (status == TB_HOST_LOAD_FAILED)
    {
        tb_host_director_fail(director, "could not be loaded.");
        return;
    }
    if (status == TB_HOST_LOAD_MORE)
    {
        return;
    }
    director->progress = 1.0f;
    if (scene->enter != NULL)
    {
        scene->enter(context, director->state);
    }
    director->entered = true;
    tb_host_director_trace_scene(director, "enter");
    director->phase = TB_HOST_PHASE_SCENE_IN;
    tb_host_director_fade_to(director, 0.0);
}

/* Move on from a phase whose fade is done. */
static void tb_host_director_after_fade(tb_host_director *director)
{
    switch (director->phase)
    {
    case TB_HOST_PHASE_TO_SCENE:
        tb_host_director_create_scene(director);
        return;
    case TB_HOST_PHASE_SCENE_IN:
        director->phase = TB_HOST_PHASE_PLAYING;
        return;
    case TB_HOST_PHASE_TO_HOME:
        tb_host_director_end_scene(director);
        director->phase = TB_HOST_PHASE_HOME_IN;
        tb_host_director_fade_to(director, 0.0);
        return;
    case TB_HOST_PHASE_HOME_IN:
        director->phase = TB_HOST_PHASE_HOME;
        return;
    case TB_HOST_PHASE_TO_EXIT:
        tb_host_director_end_scene(director);
        director->phase = TB_HOST_PHASE_EXITED;
        return;
    case TB_HOST_PHASE_HOME:
    case TB_HOST_PHASE_LOADING:
    case TB_HOST_PHASE_PLAYING:
    case TB_HOST_PHASE_EXITED:
    case TB_HOST_PHASE_COUNT:
        break;
    }
}

/* The frame's size, which a scene that is seen is told of when it changes. */
static void tb_host_director_follow_size(tb_host_director *director, const tb_host_frame *frame)
{
    const bool changed = frame->width != director->width || frame->height != director->height;

    director->width = frame->width;
    director->height = frame->height;
    if (!changed || !director->entered || frame->width == 0 || frame->height == 0)
    {
        return;
    }
    if (tb_host_scene_functions(director->entry->scene)->resize != NULL)
    {
        tb_host_scene_functions(director->entry->scene)
            ->resize(director->options.context, director->state, frame->width, frame->height);
    }
}

void tb_host_director_frame(tb_host_director *director, const tb_host_frame *frame)
{
    const tb_host_scene *scene = NULL;

    tb_fade_advance(&director->fade, frame->seconds);
    if (director->phase == TB_HOST_PHASE_PLAYING &&
        tb_host_context_take_return(director->options.context))
    {
        (void)tb_host_director_return_home(director);
    }
    if (director->phase == TB_HOST_PHASE_LOADING)
    {
        tb_host_director_load(director);
    }
    else if (tb_fade_done(&director->fade))
    {
        tb_host_director_after_fade(director);
    }
    tb_host_director_follow_size(director, frame);
    if (!director->entered)
    {
        return;
    }
    scene = tb_host_scene_functions(director->entry->scene);
    director->time.frame_seconds = frame->seconds;
    director->time.alpha = director->paused ? 0.0 : frame->alpha;
    director->time.tick_seconds = frame->tick_seconds;
    director->time.paused = director->paused;
    if (scene->update != NULL)
    {
        scene->update(director->options.context, director->state, &director->time);
    }
}

void tb_host_director_draw(tb_host_director *director, const tb_host_frame *frame)
{
    (void)frame;
    if (!director->entered)
    {
        return;
    }
    if (tb_host_scene_functions(director->entry->scene)->draw != NULL)
    {
        tb_host_scene_functions(director->entry->scene)
            ->draw(director->options.context, director->state, &director->time);
    }
    director->time.frame++;
}

bool tb_host_director_event(tb_host_director *director, const tb_window_event *event)
{
    if (!director->entered || director->paused ||
        tb_host_scene_functions(director->entry->scene)->event == NULL)
    {
        return false;
    }
    return tb_host_scene_functions(director->entry->scene)
        ->event(director->options.context, director->state, event);
}

void tb_host_director_settings_changed(tb_host_director *director, uint32_t changes)
{
    if (!director->entered ||
        tb_host_scene_functions(director->entry->scene)->settings_changed == NULL)
    {
        return;
    }
    tb_host_scene_functions(director->entry->scene)
        ->settings_changed(director->options.context, director->state, changes);
}

/* ---------------------------------------------------------------------------
 * Where the director is.
 * ------------------------------------------------------------------------- */

tb_host_phase tb_host_director_phase(const tb_host_director *director)
{
    return director->phase;
}

const char *tb_host_phase_name(tb_host_phase phase)
{
    if (phase >= TB_HOST_PHASE_COUNT)
    {
        return "";
    }
    return tb_host_phase_names[phase];
}

tb_fade tb_host_director_fade(const tb_host_director *director)
{
    if (director->phase == TB_HOST_PHASE_LOADING || director->phase == TB_HOST_PHASE_EXITED)
    {
        const tb_fade covered = TB_FADE_COVERED;

        return covered;
    }
    return director->fade;
}

double tb_host_director_darkness(const tb_host_director *director)
{
    const tb_fade fade = tb_host_director_fade(director);

    return tb_fade_cover(&fade);
}

bool tb_host_director_scene_shown(const tb_host_director *director)
{
    return director->entered;
}

bool tb_host_director_home_shown(const tb_host_director *director)
{
    return director->entry == NULL || director->phase == TB_HOST_PHASE_TO_SCENE;
}

bool tb_host_director_settled(const tb_host_director *director)
{
    return director->phase == TB_HOST_PHASE_HOME || director->phase == TB_HOST_PHASE_PLAYING;
}

const tb_host_entry *tb_host_director_entry(const tb_host_director *director)
{
    return director->entry;
}

float tb_host_director_progress(const tb_host_director *director)
{
    return director->progress;
}

const char *tb_host_director_failure(const tb_host_director *director)
{
    return director->failure;
}
