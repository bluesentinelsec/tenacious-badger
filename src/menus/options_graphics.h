/* The rows of the options menu's Graphics tab that depend on the machine: each
 * list offers what can run here and no more, a row with one choice is hidden,
 * and a note says why what the player asked for does not run. */
#ifndef TB_OPTIONS_GRAPHICS_H
#define TB_OPTIONS_GRAPHICS_H

#include "badger/engine_settings.h"
#include "badger/gui.h"
#include "badger/renderer.h"

/* The lists filled so, and the most choices one has. */
#define TB_OPTIONS_LIST_COUNT 4u
#define TB_OPTIONS_LIST_CAPACITY 16u

struct tb_options_graphics;

typedef struct tb_options_list
{
    struct tb_options_graphics *graphics;
    size_t index;    /* in the table of them */
    char *texts;     /* the layout file's, a choice a line; NULL for no such row */
    tb_var chosen;   /* the setting's: its choice */
    tb_var position; /* the widget's: a line of what is offered */
    size_t offered[TB_OPTIONS_LIST_CAPACITY];
    size_t offered_count;
} tb_options_list;

typedef struct tb_options_graphics
{
    tb_gui *gui;
    tb_widget screen;
    const tb_engine_settings *engine;
    tb_renderer *renderer; /* NULL for none, which offers nothing */
    tb_options_list lists[TB_OPTIONS_LIST_COUNT];
    /* What the lists were filled for. */
    tb_rhi_backend backend;
    uint32_t most_generated;
    bool shows_hdr;
} tb_options_graphics;

/* Take a screen, loaded or loaded again, and fill its rows. `graphics` is zeroed
 * before the first, and stays where it is until it is released. */
void tb_options_graphics_open(tb_options_graphics *graphics, tb_gui *gui, tb_widget screen,
                              const tb_engine_settings *engine, tb_renderer *renderer);

/* Let the screen go. Harmless before the first. */
void tb_options_graphics_close(tb_options_graphics *graphics);

/* Once a frame: fill the rows again where the renderer has changed, and write
 * the note. */
void tb_options_graphics_update(tb_options_graphics *graphics);

#endif
