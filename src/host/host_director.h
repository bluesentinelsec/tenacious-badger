/* The director: which scene runs, and the fades between it and the home
 * screen. It calls a scene's functions in the order badger/host.h promises, fades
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
#ifndef TB_HOST_DIRECTOR_H
#define TB_HOST_DIRECTOR_H

#include "badger/fade.h"
#include "badger/host.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Where the director is. */
typedef enum tb_host_phase
{
    TB_HOST_PHASE_HOME,     /* The home screen, clear. */
    TB_HOST_PHASE_TO_SCENE, /* The home screen fading to black. */
    TB_HOST_PHASE_LOADING,  /* Black: the scene made and loaded. */
    TB_HOST_PHASE_SCENE_IN, /* The scene, entered, fading in from black. */
    TB_HOST_PHASE_PLAYING,  /* The scene. */
    TB_HOST_PHASE_TO_HOME,  /* The scene fading to black. */
    TB_HOST_PHASE_HOME_IN,  /* The home screen fading in from black. */
    TB_HOST_PHASE_TO_EXIT,  /* Fading to black, to quit. */
    TB_HOST_PHASE_EXITED,   /* Black, the scene left: the host quits. */
    TB_HOST_PHASE_COUNT
} tb_host_phase;

/* Told what the director did to a scene, for the log and tests: "create",
 * "load", "enter", "pause", "resume", "leave", "destroy", "failed". */
typedef void tb_host_director_trace(void *user, const tb_host_entry *entry, const char *what);

/* How a director is made. */
typedef struct tb_host_director_options
{
    tb_host_context *context;      /* Required: what scenes are given; borrowed. */
    double fade_seconds;           /* Each fade's length; 0 cuts. */
    tb_fade_ease ease;             /* Each fade's ease. */
    tb_host_director_trace *trace; /* Optional. */
    void *user;                    /* Given to `trace`. */
} tb_host_director_options;

/* A frame, as the game loop gives it. */
typedef struct tb_host_frame
{
    double seconds;      /* Real time since the last frame. */
    double alpha;        /* From the last tick toward the next, 0 to 1. */
    double tick_seconds; /* The length of a tick. */
    uint32_t width;      /* The frame's size in pixels; 0 when not known. */
    uint32_t height;     /* See `width`. */
} tb_host_frame;

typedef struct tb_host_director tb_host_director;

/* Make a director at home. Never NULL. */
tb_host_director *tb_host_director_create(const tb_host_director_options *options);

/* Release it, leaving and destroying the scene that runs. NULL is ignored. */
void tb_host_director_destroy(tb_host_director *director);

/* Fade from now on over another length and easing. */
void tb_host_director_set_fade(tb_host_director *director, double seconds, tb_fade_ease ease);

/* Begin a scene, from home: the home screen fades out, then the scene is
 * made. False, changing nothing, anywhere but home. */
bool tb_host_director_open(tb_host_director *director, const tb_host_entry *entry);

/* Begin a scene at once, from home, with no fade: it is made now, and its
 * first load step runs in the next tb_host_director_frame(), so that a scene
 * that loads in one step is drawn in the frame it began, as a test or a
 * card's capture wants. False, changing nothing, anywhere but home. */
bool tb_host_director_play(tb_host_director *director, const tb_host_entry *entry);

/* Go home from a scene, paused or not: it fades out, then is left. False,
 * changing nothing, without a scene seen. */
bool tb_host_director_return_home(tb_host_director *director);

/* Fade to black and quit, leaving the scene first. False when already. */
bool tb_host_director_exit(tb_host_director *director);

/* Pause the scene, or resume it: ticks stop, and its time stands still. */
void tb_host_director_set_paused(tb_host_director *director, bool paused);
bool tb_host_director_paused(const tb_host_director *director);

/* A fixed tick: the scene's, while it runs and is not paused. */
void tb_host_director_tick(tb_host_director *director, double tick_seconds);

/* A frame before drawing: the fade moves on, the phase moves when it is
 * done, a load step runs, and the scene updates. */
void tb_host_director_frame(tb_host_director *director, const tb_host_frame *frame);

/* Draw the scene, between the renderer's begin and end, when it is seen. */
void tb_host_director_draw(tb_host_director *director, const tb_host_frame *frame);

/* Give the scene a window event while it plays, not paused: true when it
 * took it. */
bool tb_host_director_event(tb_host_director *director, const tb_window_event *event);

/* Tell the scene of changed settings: tb_host_change bits. */
void tb_host_director_settings_changed(tb_host_director *director, uint32_t changes);

tb_host_phase tb_host_director_phase(const tb_host_director *director);
const char *tb_host_phase_name(tb_host_phase phase);

/* The fade over everything, to draw (tb_fade_draw()): covering all while a
 * scene loads and once the host has exited. */
tb_fade tb_host_director_fade(const tb_host_director *director);

/* How dark the frame is, 0 to 1, over everything: that fade's cover. */
double tb_host_director_darkness(const tb_host_director *director);

/* Whether the scene is entered, and so updated and drawn. */
bool tb_host_director_scene_shown(const tb_host_director *director);

/* Whether the home screen is drawn: home, and fading to or from it. */
bool tb_host_director_home_shown(const tb_host_director *director);

/* Whether nothing is changing: home, or playing; input is for those. */
bool tb_host_director_settled(const tb_host_director *director);

/* The scene's demo, from open to destroy; NULL at home. */
const tb_host_entry *tb_host_director_entry(const tb_host_director *director);

/* The load's progress, 0 to 1, while loading. */
float tb_host_director_progress(const tb_host_director *director);

/* Why the last scene was not shown: "" when it was. */
const char *tb_host_director_failure(const tb_host_director *director);

#endif
