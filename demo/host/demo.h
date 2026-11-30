/* What a demo is to badger-demo: a scene, which the host invokes from its
 * home screen and returns from, and the context the host gives it. A demo
 * is a directory of sources and one line of CMake (badger_demo_add(), in
 * demo/CMakeLists.txt); the build registers it, and the host's code does not
 * change. See docs/demo.md.
 *
 * **The lifecycle.** The host calls a scene's functions in this order, as
 * Unreal calls a world's actors and Godot a scene tree's nodes:
 *
 *   create -> load* -> enter -> (tick* update draw)* -> leave -> destroy
 *
 * with pause and resume around a pause, resize when the frame's size
 * changes, and settings_changed when a setting does. `create` makes the
 * scene's state, quickly; `load`, behind the black of the fade, is called
 * once a frame until it says it is done, so that a long load keeps the
 * window answering and shows its progress; `enter` is BeginPlay and
 * _ready: the scene is about to be seen. `tick` runs at the fixed rate of
 * the simulation, `update` once a frame before drawing, and `draw` between
 * the renderer's begin and end, for the scene's meshes and its canvas.
 * `leave` is EndPlay, after the fade back to black; `destroy` releases the
 * state. Only `draw` is required.
 *
 * **What a scene must not do.** A scene creates no window and runs no game
 * loop of its own: the host has them. It removes what it adds to the
 * renderer (lights, the sky) by `destroy`, and stops the voices it plays.
 *
 * **Time.** A scene's simulated time stands still while it is paused: no
 * ticks, and `seconds` does not move; frames go on, with `paused` set.
 *
 * Threading: stage-owned. The host calls every function of a scene, and a
 * scene calls every function of its context, on the thread that runs the
 * game loop, which renders. A scene may run work on jobs of its own, and
 * waits for them by `leave`. */
#ifndef DEMO_H
#define DEMO_H

#include "badger/engine_settings.h"
#include "badger/font_catalog.h"
#include "badger/gamepad.h"
#include "badger/mixer.h"
#include "badger/renderer.h"
#include "badger/settings.h"
#include "badger/vfs.h"
#include "badger/window.h"

#include <stdbool.h>
#include <stdint.h>

/* What the host gives a scene: the renderer, the window, the settings, the
 * mixer, the gamepads, the demo's files, and a way back. The host's; valid
 * from create to destroy. */
typedef struct demo_context demo_context;

/* Where a scene's tick or frame stands in time. */
typedef struct demo_time
{
    uint64_t frame;       /* Frames the scene has drawn before this one. */
    uint64_t tick;        /* Ticks the scene has run before this one. */
    double tick_seconds;  /* The length of a tick: 1 over engine.tick_rate. */
    double frame_seconds; /* Real time since the last frame. */
    /* The scene's simulated time since it entered: ticks run times their
     * length; still while it is paused. */
    double seconds;
    /* For a frame: how far from the last tick toward the next, 0 to 1. */
    double alpha;
    bool paused; /* The host's pause menu is over the scene. */
} demo_time;

/* What a load step says. */
typedef enum demo_load
{
    DEMO_LOAD_DONE,  /* Loaded: the scene enters. */
    DEMO_LOAD_MORE,  /* Call again next frame. */
    DEMO_LOAD_FAILED /* It cannot be loaded: the host returns home and says why. */
} demo_load;

/* What changed, for settings_changed. */
typedef enum demo_change
{
    DEMO_CHANGE_SETTINGS = 1u << 0, /* A setting's value. */
    DEMO_CHANGE_RENDERER = 1u << 1  /* The renderer moved to another backend. */
} demo_change;

/* A scene: the functions the host calls. Each but draw is optional. */
typedef struct demo_scene
{
    /* Make the scene's state: false when it cannot be, with the reason
     * logged. `state` is the scene's, given to every function after. */
    bool (*create)(demo_context *context, void **state);
    /* One step of loading, behind the black; `progress`, 0 to 1, is shown. */
    demo_load (*load)(demo_context *context, void *state, float *progress);
    void (*enter)(demo_context *context, void *state);
    void (*tick)(demo_context *context, void *state, const demo_time *time);
    void (*update)(demo_context *context, void *state, const demo_time *time);
    void (*draw)(demo_context *context, void *state, const demo_time *time);
    /* A window event, while the scene plays: true to take it. Escape, a
     * gamepad's Start, and the loss of the focus pause, and go to the host. */
    bool (*event)(demo_context *context, void *state, const tb_window_event *event);
    void (*pause)(demo_context *context, void *state);
    void (*resume)(demo_context *context, void *state);
    /* The frame's size in pixels changed. */
    void (*resize)(demo_context *context, void *state, uint32_t width, uint32_t height);
    /* Settings changed: demo_change bits. */
    void (*settings_changed)(demo_context *context, void *state, uint32_t changes);
    void (*leave)(demo_context *context, void *state);
    /* Release the state, which may be NULL, or half made by a failed
     * create or load. */
    void (*destroy)(demo_context *context, void *state);
} demo_scene;

/* A demo as the build registered it: badger_demo_add()'s arguments. */
typedef struct demo_entry
{
    const char *name;        /* NAME: a word, unique: "spinning_shapes". */
    const char *title;       /* TITLE: "Spinning Shapes". */
    const char *category;    /* CATEGORY: nested by '/': "Rendering/Lighting". */
    const char *description; /* DESCRIPTION: a sentence or two. */
    /* BACKENDS: the backends it draws with, by graphics.renderer's names,
     * separated by spaces; "" for all. */
    const char *backends;
    const demo_scene *scene;
    /* RESOURCES where they are in the source tree, which a developer build
     * mounts over their copy beside the executable, so that a file an
     * author saves is read again; NULL in a release build, or for none. */
    const char *source_files;
} demo_entry;

/* What the host's command line asked of the demos: what a developer's demo
 * reads, such as one that draws an inspector over itself. */
typedef struct demo_launch
{
    /* The interface's zoom over the display's scale, from --ui-scale: 1 is
     * 100%. */
    float ui_scale;
    bool inspector;    /* --inspector: a demo's inspector starts shown. */
    bool cpu_skinning; /* --cpu-skinning: the renderer skins meshes on the CPU. */
    /* The host is capturing the demo's card: it draws what it shows, and
     * none of a developer's overlays, such as the frame time. */
    bool card;
} demo_launch;

/* The renderer, for meshes, lights and the canvas. */
tb_renderer *demo_renderer(demo_context *context);

/* The window, and its system. */
tb_window *demo_window(demo_context *context);
tb_window_system *demo_window_system(demo_context *context);

/* The settings, and the engine's by field. */
tb_settings *demo_settings(demo_context *context);
const tb_engine_settings *demo_engine_settings(demo_context *context);

/* The mixer the host plays to the audio device, opened at the first call;
 * its voices are silent where the machine has no output, or the host was
 * told --no-audio. A scene stops its voices by destroy. */
tb_mixer *demo_mixer(demo_context *context);

/* Give the host a clip of the mixer to destroy once no voice plays it:
 * what a scene does with its clips by destroy, as a voice it stopped may
 * still be fading. NULL is ignored. */
void demo_release_clip(demo_context *context, tb_mixer_clip *clip);

/* The gamepads, polled by the host once a frame; NULL without them. */
tb_gamepad_system *demo_gamepads(demo_context *context);

/* The fonts of the engine's catalog. */
const tb_font_catalog *demo_fonts(demo_context *context);

/* The demo's files: its RESOURCES directory, mounted at the root. */
tb_vfs *demo_files(demo_context *context);

/* The demo, as registered. */
const demo_entry *demo_entry_of(demo_context *context);

/* What the host's command line asked of the demos. */
const demo_launch *demo_launch_of(demo_context *context);

/* The camera the frame is drawn from; a perspective one until set. */
void demo_set_camera(demo_context *context, const tb_camera *camera);
/* The color behind everything; dark gray until set. */
void demo_set_clear(demo_context *context, tb_vec4 color);

/* Lay the scene out as a tool is, in logical pixels over the whole window,
 * with no design size, whatever the display policy says; or as the policy
 * says, as every scene begins. */
void demo_set_whole_window(demo_context *context, bool whole);

/* Write a line to the log, after "badger-demo: <name>: ". */
void demo_log(demo_context *context, const char *format, ...);

/* Go back to the home screen, after this frame: the host fades out. */
void demo_return_to_host(demo_context *context);

#endif
