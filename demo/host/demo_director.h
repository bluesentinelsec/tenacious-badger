/* The director: which scene runs, and the fades between it and the home
 * screen. It calls a scene's functions in the order demo.h promises, fades
 * to black before a scene is made and after it is left, loads it behind the
 * black, and keeps its time still while it is paused. It draws nothing and
 * reads no input, so that a test drives it frame by frame.
 *
 *   home -> to_scene -> loading -> scene_in -> playing -> to_home -> home_in -> home
 *
 * and from home or a scene, to_exit -> exited.
 *
 * Threading: externally synchronized; the host calls everything on the
 * thread that runs the game loop. */
#ifndef DEMO_DIRECTOR_H
#define DEMO_DIRECTOR_H

#include "demo.h"
#include "demo_fade.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Where the director is. */
typedef enum demo_phase
{
    DEMO_PHASE_HOME,     /* The home screen, clear. */
    DEMO_PHASE_TO_SCENE, /* The home screen fading to black. */
    DEMO_PHASE_LOADING,  /* Black: the scene made and loaded. */
    DEMO_PHASE_SCENE_IN, /* The scene, entered, fading in from black. */
    DEMO_PHASE_PLAYING,  /* The scene. */
    DEMO_PHASE_TO_HOME,  /* The scene fading to black. */
    DEMO_PHASE_HOME_IN,  /* The home screen fading in from black. */
    DEMO_PHASE_TO_EXIT,  /* Fading to black, to quit. */
    DEMO_PHASE_EXITED,   /* Black, the scene left: the host quits. */
    DEMO_PHASE_COUNT
} demo_phase;

/* Told what the director did to a scene, for the log and tests: "create",
 * "load", "enter", "pause", "resume", "leave", "destroy", "failed". */
typedef void demo_director_trace(void *user, const demo_entry *entry, const char *what);

/* How a director is made. */
typedef struct demo_director_options
{
    demo_context *context;      /* Required: what scenes are given; borrowed. */
    double fade_seconds;        /* Each fade's length; 0 cuts. */
    demo_easing easing;         /* Each fade's easing. */
    demo_director_trace *trace; /* Optional. */
    void *user;                 /* Given to `trace`. */
} demo_director_options;

/* A frame, as the game loop gives it. */
typedef struct demo_frame
{
    double seconds;      /* Real time since the last frame. */
    double alpha;        /* From the last tick toward the next, 0 to 1. */
    double tick_seconds; /* The length of a tick. */
    uint32_t width;      /* The frame's size in pixels; 0 when not known. */
    uint32_t height;     /* See `width`. */
} demo_frame;

typedef struct demo_director demo_director;

/* Make a director at home. Never NULL. */
demo_director *demo_director_create(const demo_director_options *options);

/* Release it, leaving and destroying the scene that runs. NULL is ignored. */
void demo_director_destroy(demo_director *director);

/* Fade from now on over another length and easing. */
void demo_director_set_fade(demo_director *director, double seconds, demo_easing easing);

/* Begin a scene, from home: the home screen fades out, then the scene is
 * made. False, changing nothing, anywhere but home. */
bool demo_director_open(demo_director *director, const demo_entry *entry);

/* Begin a scene at once, from home, with no fade: it is made now, and its
 * first load step runs in the next demo_director_frame(), so that a scene
 * that loads in one step is drawn in the frame it began, as a test or a
 * card's capture wants. False, changing nothing, anywhere but home. */
bool demo_director_play(demo_director *director, const demo_entry *entry);

/* Go home from a scene, paused or not: it fades out, then is left. False,
 * changing nothing, without a scene seen. */
bool demo_director_return_home(demo_director *director);

/* Fade to black and quit, leaving the scene first. False when already. */
bool demo_director_exit(demo_director *director);

/* Pause the scene, or resume it: ticks stop, and its time stands still. */
void demo_director_set_paused(demo_director *director, bool paused);
bool demo_director_paused(const demo_director *director);

/* A fixed tick: the scene's, while it runs and is not paused. */
void demo_director_tick(demo_director *director, double tick_seconds);

/* A frame before drawing: the fade moves on, the phase moves when it is
 * done, a load step runs, and the scene updates. */
void demo_director_frame(demo_director *director, const demo_frame *frame);

/* Draw the scene, between the renderer's begin and end, when it is seen. */
void demo_director_draw(demo_director *director, const demo_frame *frame);

/* Give the scene a window event while it plays, not paused: true when it
 * took it. */
bool demo_director_event(demo_director *director, const tb_window_event *event);

/* Tell the scene of changed settings: demo_change bits. */
void demo_director_settings_changed(demo_director *director, uint32_t changes);

demo_phase demo_director_phase(const demo_director *director);
const char *demo_phase_name(demo_phase phase);

/* How dark the frame is, 0 to 1, over everything. */
double demo_director_darkness(const demo_director *director);

/* Whether the scene is entered, and so updated and drawn. */
bool demo_director_scene_shown(const demo_director *director);

/* Whether the home screen is drawn: home, and fading to or from it. */
bool demo_director_home_shown(const demo_director *director);

/* Whether nothing is changing: home, or playing; input is for those. */
bool demo_director_settled(const demo_director *director);

/* The scene's demo, from open to destroy; NULL at home. */
const demo_entry *demo_director_entry(const demo_director *director);

/* The load's progress, 0 to 1, while loading. */
float demo_director_progress(const demo_director *director);

/* Why the last scene was not shown: "" when it was. */
const char *demo_director_failure(const demo_director *director);

#endif
