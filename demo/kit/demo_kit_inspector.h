/* The inspector over every kit scene, which F1 or the backquote shows and
 * hides: every engine setting, applied as it changes, and the frame's
 * times and statistics (demo_kit_inspector.c). The kit's own.
 *
 * Threading: stage-owned, on the thread that runs the game loop. */
#ifndef DEMO_KIT_INSPECTOR_H
#define DEMO_KIT_INSPECTOR_H

#include "demo_kit.h"

#include "badger/settings.h"

#include <stdbool.h>

typedef struct demo_kit_inspector demo_kit_inspector;

/* Make the inspector over a registry's settings, shown or not. Never NULL;
 * a build that carries no fonts has one that shows nothing. */
demo_kit_inspector *demo_kit_inspector_create(demo_kit *box, tb_settings *settings,
                                              const tb_engine_settings *engine, bool shown);

/* Release it. NULL is ignored. */
void demo_kit_inspector_destroy(demo_kit_inspector *inspector, demo_kit *box);

/* True when it takes the event: its key, or input over its windows. */
bool demo_kit_inspector_event(demo_kit_inspector *inspector, const tb_window_event *event);

/* Between the renderer's begin and end, after the scene. */
void demo_kit_inspector_draw(demo_kit_inspector *inspector, demo_kit *box, const char *scene,
                             double seconds);

/* After a frame ended: its time, and the statistics of what it drew. */
void demo_kit_inspector_after_frame(demo_kit_inspector *inspector, demo_kit *box, double seconds);

#endif
