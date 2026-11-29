/* The director: a scene's lifecycle, its time, and the fades around it. */
#include "demo_director.h"

#include "demo_context.h"

#include "badger/fmt.h"
#include "badger/memory.h"

/* Bytes of why a scene was not shown. */
#define DEMO_FAILURE_CAPACITY 256

static const char *const demo_phase_names[DEMO_PHASE_COUNT] = {"home",     "to_scene", "loading",
                                                               "scene_in", "playing",  "to_home",
                                                               "home_in",  "to_exit",  "exited"};

struct demo_director
{
    demo_director_options options;
    demo_phase phase;
    demo_fade fade;
    const demo_entry *entry; /* From open to destroy. */
    void *state;             /* The scene's. */
    bool created;            /* create was called, and destroy is owed. */
    bool entered;            /* enter was called, and leave is owed. */
    bool paused;
    float progress;
    demo_time time; /* The scene's. */
    uint32_t width;
    uint32_t height;
    char failure[DEMO_FAILURE_CAPACITY];
};

static void demo_director_trace_scene(const demo_director *director, const char *what)
{
    if (director->options.trace != NULL)
    {
        director->options.trace(director->options.user, director->entry, what);
    }
}

static void demo_director_fade_to(demo_director *director, double darkness)
{
    demo_fade_start(&director->fade, darkness, director->options.fade_seconds,
                    director->options.easing);
}

demo_director *demo_director_create(const demo_director_options *options)
{
    demo_director *const director = tb_calloc(1, sizeof(*director));
    const demo_fade clear = DEMO_FADE_CLEAR;

    director->options = *options;
    director->phase = DEMO_PHASE_HOME;
    director->fade = clear;
    return director;
}

/* Leave the scene, if it entered, and destroy it, if it was made. */
static void demo_director_end_scene(demo_director *director)
{
    demo_context *const context = director->options.context;
    const demo_scene *scene = NULL;

    if (director->entry == NULL)
    {
        return;
    }
    scene = director->entry->scene;
    if (director->entered && scene->leave != NULL)
    {
        scene->leave(context, director->state);
        demo_director_trace_scene(director, "leave");
    }
    if (director->created && scene->destroy != NULL)
    {
        scene->destroy(context, director->state);
        demo_director_trace_scene(director, "destroy");
    }
    demo_context_end(context);
    director->entry = NULL;
    director->state = NULL;
    director->created = false;
    director->entered = false;
    director->paused = false;
}

void demo_director_destroy(demo_director *director)
{
    if (director == NULL)
    {
        return;
    }
    demo_director_end_scene(director);
    tb_free(director);
}

void demo_director_set_fade(demo_director *director, double seconds, demo_easing easing)
{
    director->options.fade_seconds = seconds;
    director->options.easing = easing;
}

bool demo_director_open(demo_director *director, const demo_entry *entry)
{
    if (director->phase != DEMO_PHASE_HOME)
    {
        return false;
    }
    director->entry = entry;
    director->failure[0] = '\0';
    director->progress = 0.0f;
    director->phase = DEMO_PHASE_TO_SCENE;
    demo_director_fade_to(director, 1.0);
    return true;
}

static void demo_director_create_scene(demo_director *director);

bool demo_director_play(demo_director *director, const demo_entry *entry)
{
    if (director->phase != DEMO_PHASE_HOME)
    {
        return false;
    }
    director->entry = entry;
    director->failure[0] = '\0';
    director->progress = 0.0f;
    demo_director_create_scene(director);
    return true;
}

bool demo_director_return_home(demo_director *director)
{
    if (director->phase != DEMO_PHASE_PLAYING && director->phase != DEMO_PHASE_SCENE_IN)
    {
        return false;
    }
    director->phase = DEMO_PHASE_TO_HOME;
    demo_director_fade_to(director, 1.0);
    return true;
}

bool demo_director_exit(demo_director *director)
{
    if (director->phase == DEMO_PHASE_TO_EXIT || director->phase == DEMO_PHASE_EXITED)
    {
        return false;
    }
    director->phase = DEMO_PHASE_TO_EXIT;
    demo_director_fade_to(director, 1.0);
    return true;
}

void demo_director_set_paused(demo_director *director, bool paused)
{
    const demo_scene *scene = NULL;

    if (paused == director->paused || !director->entered)
    {
        return;
    }
    director->paused = paused;
    scene = director->entry->scene;
    if (paused && scene->pause != NULL)
    {
        scene->pause(director->options.context, director->state);
    }
    if (!paused && scene->resume != NULL)
    {
        scene->resume(director->options.context, director->state);
    }
    demo_director_trace_scene(director, paused ? "pause" : "resume");
}

bool demo_director_paused(const demo_director *director)
{
    return director->paused;
}

void demo_director_tick(demo_director *director, double tick_seconds)
{
    const demo_scene *scene = NULL;

    if (!director->entered || director->paused)
    {
        return;
    }
    scene = director->entry->scene;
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
static void demo_director_fail(demo_director *director, const char *why)
{
    (void)tb_fmt_buffer(director->failure, sizeof(director->failure), "%s %s",
                        director->entry->title, why);
    demo_director_trace_scene(director, "failed");
    demo_director_end_scene(director);
    director->phase = DEMO_PHASE_HOME_IN;
    demo_director_fade_to(director, 0.0);
}

/* Behind the black: make the scene, and begin loading it. */
static void demo_director_create_scene(demo_director *director)
{
    demo_context *const context = director->options.context;
    const demo_scene *const scene = director->entry->scene;

    demo_context_begin(context, director->entry);
    director->time = (demo_time){0};
    director->paused = false;
    director->created = true;
    director->phase = DEMO_PHASE_LOADING;
    demo_director_trace_scene(director, "create");
    if (scene->create != NULL && !scene->create(context, &director->state))
    {
        demo_director_fail(director, "could not be made.");
    }
}

/* One step of loading; once done, the scene enters and the black lifts. */
static void demo_director_load(demo_director *director)
{
    demo_context *const context = director->options.context;
    const demo_scene *const scene = director->entry->scene;
    demo_load status = DEMO_LOAD_DONE;

    if (scene->load != NULL)
    {
        status = scene->load(context, director->state, &director->progress);
        demo_director_trace_scene(director, "load");
    }
    if (status == DEMO_LOAD_FAILED)
    {
        demo_director_fail(director, "could not be loaded.");
        return;
    }
    if (status == DEMO_LOAD_MORE)
    {
        return;
    }
    director->progress = 1.0f;
    if (scene->enter != NULL)
    {
        scene->enter(context, director->state);
    }
    director->entered = true;
    demo_director_trace_scene(director, "enter");
    director->phase = DEMO_PHASE_SCENE_IN;
    demo_director_fade_to(director, 0.0);
}

/* Move on from a phase whose fade is done. */
static void demo_director_after_fade(demo_director *director)
{
    switch (director->phase)
    {
    case DEMO_PHASE_TO_SCENE:
        demo_director_create_scene(director);
        return;
    case DEMO_PHASE_SCENE_IN:
        director->phase = DEMO_PHASE_PLAYING;
        return;
    case DEMO_PHASE_TO_HOME:
        demo_director_end_scene(director);
        director->phase = DEMO_PHASE_HOME_IN;
        demo_director_fade_to(director, 0.0);
        return;
    case DEMO_PHASE_HOME_IN:
        director->phase = DEMO_PHASE_HOME;
        return;
    case DEMO_PHASE_TO_EXIT:
        demo_director_end_scene(director);
        director->phase = DEMO_PHASE_EXITED;
        return;
    case DEMO_PHASE_HOME:
    case DEMO_PHASE_LOADING:
    case DEMO_PHASE_PLAYING:
    case DEMO_PHASE_EXITED:
    case DEMO_PHASE_COUNT:
        break;
    }
}

/* The frame's size, which a scene that is seen is told of when it changes. */
static void demo_director_follow_size(demo_director *director, const demo_frame *frame)
{
    const bool changed = frame->width != director->width || frame->height != director->height;

    director->width = frame->width;
    director->height = frame->height;
    if (!changed || !director->entered || frame->width == 0 || frame->height == 0)
    {
        return;
    }
    if (director->entry->scene->resize != NULL)
    {
        director->entry->scene->resize(director->options.context, director->state, frame->width,
                                       frame->height);
    }
}

void demo_director_frame(demo_director *director, const demo_frame *frame)
{
    const demo_scene *scene = NULL;

    demo_fade_advance(&director->fade, frame->seconds);
    if (director->phase == DEMO_PHASE_PLAYING &&
        demo_context_take_return(director->options.context))
    {
        (void)demo_director_return_home(director);
    }
    if (director->phase == DEMO_PHASE_LOADING)
    {
        demo_director_load(director);
    }
    else if (demo_fade_done(&director->fade))
    {
        demo_director_after_fade(director);
    }
    demo_director_follow_size(director, frame);
    if (!director->entered)
    {
        return;
    }
    scene = director->entry->scene;
    director->time.frame_seconds = frame->seconds;
    director->time.alpha = director->paused ? 0.0 : frame->alpha;
    director->time.tick_seconds = frame->tick_seconds;
    director->time.paused = director->paused;
    if (scene->update != NULL)
    {
        scene->update(director->options.context, director->state, &director->time);
    }
}

void demo_director_draw(demo_director *director, const demo_frame *frame)
{
    (void)frame;
    if (!director->entered)
    {
        return;
    }
    if (director->entry->scene->draw != NULL)
    {
        director->entry->scene->draw(director->options.context, director->state, &director->time);
    }
    director->time.frame++;
}

bool demo_director_event(demo_director *director, const tb_window_event *event)
{
    if (!director->entered || director->paused || director->entry->scene->event == NULL)
    {
        return false;
    }
    return director->entry->scene->event(director->options.context, director->state, event);
}

void demo_director_settings_changed(demo_director *director, uint32_t changes)
{
    if (!director->entered || director->entry->scene->settings_changed == NULL)
    {
        return;
    }
    director->entry->scene->settings_changed(director->options.context, director->state, changes);
}

/* ---------------------------------------------------------------------------
 * Where the director is.
 * ------------------------------------------------------------------------- */

demo_phase demo_director_phase(const demo_director *director)
{
    return director->phase;
}

const char *demo_phase_name(demo_phase phase)
{
    if (phase >= DEMO_PHASE_COUNT)
    {
        return "";
    }
    return demo_phase_names[phase];
}

double demo_director_darkness(const demo_director *director)
{
    if (director->phase == DEMO_PHASE_LOADING || director->phase == DEMO_PHASE_EXITED)
    {
        return 1.0;
    }
    return demo_fade_darkness(&director->fade);
}

bool demo_director_scene_shown(const demo_director *director)
{
    return director->entered;
}

bool demo_director_home_shown(const demo_director *director)
{
    return director->entry == NULL || director->phase == DEMO_PHASE_TO_SCENE;
}

bool demo_director_settled(const demo_director *director)
{
    return director->phase == DEMO_PHASE_HOME || director->phase == DEMO_PHASE_PLAYING;
}

const demo_entry *demo_director_entry(const demo_director *director)
{
    return director->entry;
}

float demo_director_progress(const demo_director *director)
{
    return director->progress;
}

const char *demo_director_failure(const demo_director *director)
{
    return director->failure;
}
