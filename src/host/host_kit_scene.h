/* A kit scene as a scene of the host: the functions the host calls for a
 * scene whose `kit` is set (badger/host.h), in place of its own. They are
 * the host's, so that a scene's table never holds the address of a function
 * of the engine's shared library, which a constant cannot.
 *
 * Threading: stage-owned, on the thread that runs the game loop. */
#ifndef TB_HOST_KIT_SCENE_H
#define TB_HOST_KIT_SCENE_H

#include "badger/host.h"
#include "badger/host_kit.h"

#include <stdbool.h>
#include <stdint.h>

/* The functions to call for a scene: the kit's, for a scene with a kit;
 * its own otherwise. Never NULL. */
const tb_host_scene *tb_host_scene_functions(const tb_host_scene *scene);

/* Make the kit, its fonts and compiler, the inspector, and the kit scene.
 * `state` receives the kit's state, also when this fails; false when the
 * kit scene could not be made, with why logged. */
bool tb_host_kit_create(tb_host_context *context, const tb_host_kit_scene *scene, void **state);

/* The kit scene's clear color, layout and camera. */
void tb_host_kit_enter(tb_host_context *context, void *state);

/* The fly camera, while not paused, and the frame's statistics. */
void tb_host_kit_update(tb_host_context *context, void *state, const tb_host_time *time);

/* The kit scene at its simulated time, then the inspector and the frame time. */
void tb_host_kit_draw(tb_host_context *context, void *state, const tb_host_time *time);

/* The kit scene's function keys, the inspector, the kit scene, then the fly
 * camera: true when one took the event. */
bool tb_host_kit_event(tb_host_context *context, void *state, const tb_window_event *event);

/* Every key and the mouse let go of. */
void tb_host_kit_pause(tb_host_context *context, void *state);

/* After a move to another backend: the new device and its compiler, and a
 * scene with `forget` made again. */
void tb_host_kit_settings_changed(tb_host_context *context, void *state, uint32_t changes);

/* The kit scene, the inspector, the fonts and the compiler released, once
 * the device is idle. NULL is ignored. */
void tb_host_kit_destroy(tb_host_context *context, void *state);

#endif
