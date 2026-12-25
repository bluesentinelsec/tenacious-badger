/* The inspector over every kit scene, which F1 or the backquote shows and
 * hides: every engine setting, applied as it changes, and the frame's
 * times and statistics (host_kit_inspector.c). The kit's own.
 *
 * Threading: stage-owned, on the thread that runs the game loop. */
#ifndef TB_HOST_KIT_INSPECTOR_H
#define TB_HOST_KIT_INSPECTOR_H

#include "badger/host_kit.h"

#include "badger/settings.h"
#include "badger/ui.h"

#include <stdbool.h>

typedef struct tb_host_kit_inspector tb_host_kit_inspector;

/* Make the inspector over a registry's settings, shown or not. Never NULL;
 * a build that carries no fonts has one that shows nothing. */
tb_host_kit_inspector *tb_host_kit_inspector_create(tb_host_kit *box, tb_settings *settings,
                                                    const tb_engine_settings *engine, bool shown);

/* Release it. NULL is ignored. */
void tb_host_kit_inspector_destroy(tb_host_kit_inspector *inspector, tb_host_kit *box);

/* True when it takes the event: its key, or input over its windows. */
bool tb_host_kit_inspector_event(tb_host_kit_inspector *inspector, const tb_window_event *event);

/* Between the renderer's begin and end, after the scene. */
void tb_host_kit_inspector_draw(tb_host_kit_inspector *inspector, tb_host_kit *box,
                                const char *scene, double seconds);

/* The theme it draws by, borrowed until its next draw; NULL in a build
 * that carries no fonts. */
const tb_ui_theme *tb_host_kit_inspector_theme(const tb_host_kit_inspector *inspector);

/* After a frame ended: its time, and the statistics of what it drew. */
void tb_host_kit_inspector_after_frame(tb_host_kit_inspector *inspector, tb_host_kit *box,
                                       double seconds);

#endif
