/* The host's side of a scene's context (demo.h): what the host fills in,
 * and what it does as a scene begins and ends.
 *
 * Threading: stage-owned, on the thread that runs the game loop. */
#ifndef DEMO_CONTEXT_H
#define DEMO_CONTEXT_H

#include "demo.h"

#include <stdbool.h>

/* What the host gives every scene. Each pointer is borrowed, and NULL where
 * the host has none, as a test has no window. */
typedef struct demo_context_desc
{
    tb_renderer *renderer;
    tb_window_system *system;
    tb_window *window;
    tb_settings *settings;
    const tb_engine_settings *engine; /* Required. */
    tb_gamepad_system *gamepads;
    const tb_font_catalog *fonts;
    /* Where the demos' files are: <directory>/<name>, one directory a demo;
     * NULL for none. */
    const char *files_directory;
    demo_launch launch; /* What the command line asked of the demos. */
    bool audio;         /* Open the audio device when a scene asks for the mixer. */
    bool quiet;         /* Write nothing to the log. */
} demo_context_desc;

/* Make a context. Never NULL. */
demo_context *demo_context_create(const demo_context_desc *desc);

/* Release it, its mixer and audio device. NULL is ignored. */
void demo_context_destroy(demo_context *context);

/* A scene begins: its entry, its files mounted, the camera and clear color
 * as a scene starts with, no return asked. */
void demo_context_begin(demo_context *context, const demo_entry *entry);

/* The scene ended: its files unmounted, and no entry. */
void demo_context_end(demo_context *context);

/* Whether the scene asked to return to the host since the last call; the
 * request is taken. */
bool demo_context_take_return(demo_context *context);

/* The camera and clear color the scene set. */
const tb_camera *demo_context_camera(const demo_context *context);
tb_vec4 demo_context_clear(const demo_context *context);

/* Whether the scene asked to be laid out over the whole window. */
bool demo_context_whole_window(const demo_context *context);

/* Once a frame: release the clips no voice plays any longer; without an
 * audio device, mix a block to nothing, so that the mixer's commands are
 * taken as a device would take them. */
void demo_context_collect(demo_context *context);

/* The mixer if a scene opened it; NULL before. */
tb_mixer *demo_context_mixer_if_open(demo_context *context);

#endif
