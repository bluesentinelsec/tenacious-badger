/* The host's side of a scene's context (badger/host.h): what the host fills in,
 * and what it does as a scene begins and ends.
 *
 * Threading: stage-owned, on the thread that runs the game loop. */
#ifndef TB_HOST_CONTEXT_H
#define TB_HOST_CONTEXT_H

#include "badger/host.h"

#include <stdbool.h>

/* What the host gives every scene. Each pointer is borrowed, and NULL where
 * the host has none, as a test has no window. */
typedef struct tb_host_context_desc
{
    const char *name; /* Required: the host's, which its messages begin with. */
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
    const tb_vfs_archive *archive; /* What the program carries, over them; NULL for none. */
    tb_host_launch launch;         /* What the command line asked of the demos. */
    bool audio;                    /* Open the audio device when a scene asks for the mixer. */
    bool quiet;                    /* Write nothing to the log. */
} tb_host_context_desc;

/* Make a context. Never NULL. */
tb_host_context *tb_host_context_create(const tb_host_context_desc *desc);

/* The factor text is drawn larger by, from the player's
 * accessibility.text_size: 1, 1.25 or 1.5. The shell's and every plugin's
 * GUI are drawn by it. */
float tb_host_text_scale(const tb_engine_settings *engine);

/* Release it, its mixer and audio device. NULL is ignored. */
void tb_host_context_destroy(tb_host_context *context);

/* A scene begins: its entry, its files mounted, the camera and clear color
 * as a scene starts with, no return asked. */
void tb_host_context_begin(tb_host_context *context, const tb_host_entry *entry);

/* The scene ended: its files unmounted, and no entry. */
void tb_host_context_end(tb_host_context *context);

/* Whether the scene asked to return to the host since the last call; the
 * request is taken. */
bool tb_host_context_take_return(tb_host_context *context);

/* The camera and clear color the scene set. */
const tb_camera *tb_host_context_camera(const tb_host_context *context);
tb_vec4 tb_host_context_clear(const tb_host_context *context);

/* Whether the scene asked to be laid out over the whole window. */
bool tb_host_context_whole_window(const tb_host_context *context);

/* Once a frame: release the clips no voice plays any longer; without an
 * audio device, mix a block to nothing, so that the mixer's commands are
 * taken as a device would take them. */
void tb_host_context_collect(tb_host_context *context);

/* The mixer if a scene opened it; NULL before. */
tb_mixer *tb_host_context_mixer_if_open(tb_host_context *context);

#endif
