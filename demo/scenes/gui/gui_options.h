/* The gui demo's options panel: a form of every widget that edits a value,
 * bound to the engine's settings, in a column of a grid (gui_options.c). */
#ifndef GUI_OPTIONS_H
#define GUI_OPTIONS_H

#include "badger/engine_settings.h"
#include "badger/gui.h"

#include <stdint.h>

typedef struct gui_options gui_options;

/* Make the panel in a column of the parent's grid. Never NULL. */
gui_options *gui_options_create(tb_widget parent, int32_t column, const tb_engine_settings *engine);

/* Release it. NULL is ignored. */
void gui_options_destroy(gui_options *options);

#endif
