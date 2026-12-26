/* Courtyard: a yard of animated characters, blocks, shapes and moving lamps
 * under a sky, to compare what the renderer's settings look like and cost.
 *
 * - courtyard.c is the host's scene: the camera, the options applied to the
 *   renderer, and the keys.
 * - courtyard_world.c is what stands in the yard.
 * - courtyard_panel.c is the panel over it. */
#ifndef COURTYARD_H
#define COURTYARD_H

#include "badger/gui.h"
#include "badger/host.h"
#include "badger/renderer.h"

#include <stdbool.h>
#include <stdint.h>

/* How much of a feature: off, then the levels a player knows. */
typedef enum courtyard_level
{
    COURTYARD_OFF,
    COURTYARD_LOW,
    COURTYARD_MEDIUM,
    COURTYARD_HIGH,
    COURTYARD_ULTRA,
    COURTYARD_LEVEL_COUNT
} courtyard_level;

typedef enum courtyard_sky
{
    COURTYARD_SKY_DAY,
    COURTYARD_SKY_SUNSET,
    COURTYARD_SKY_NIGHT,
    COURTYARD_SKY_COUNT
} courtyard_sky;

/* What the panel and the keys choose. */
typedef struct courtyard_options
{
    courtyard_level shadows; /* the shadow map's, where no rays trace them */
    /* Low traces shadows; medium, reflections too; high, bounced light too;
     * ultra follows paths of light. */
    courtyard_level ray_tracing;
    courtyard_level upscaling; /* low draws the fewest pixels; off draws them all */
    courtyard_level dlss;      /* the same, by NVIDIA's; off leaves it to `upscaling` */
    bool reconstruction;       /* DLSS denoises the rays, not the engine */
    courtyard_sky sky;
    bool output_4k; /* 3840 by 2160, scaled to the window; else the window's own pixels */
    bool moving;
    bool tour; /* the camera moves by itself */
} courtyard_options;

/* A named choice of the levels, which one key goes round. */
typedef struct courtyard_preset
{
    const char *name;
    courtyard_level shadows;
    courtyard_level ray_tracing;
    courtyard_level upscaling;
    courtyard_level dlss;
} courtyard_preset;

#define COURTYARD_PRESET_COUNT 5u
extern const courtyard_preset courtyard_presets[COURTYARD_PRESET_COUNT];

/* The render scale of an upscaling level, as upscalers' modes have them. */
float courtyard_render_scale(courtyard_level level);

/* ---------------------------------------------------------------------------
 * The world.
 * ------------------------------------------------------------------------- */

typedef struct courtyard_world courtyard_world;

/* Make what stands in the yard; NULL, having logged why, when a file of the
 * demo's own is missing. */
courtyard_world *courtyard_world_create(tb_host_context *context);
void courtyard_world_destroy(courtyard_world *world);

/* Set the sky and its sun; a photograph where it has been fetched. */
void courtyard_world_set_sky(courtyard_world *world, courtyard_sky sky);

/* Move the lamps to where they are at a time, before the frame begins. */
void courtyard_world_place_lights(courtyard_world *world, double seconds);

/* Draw everything as it is at a time, inside a frame. */
void courtyard_world_draw(const courtyard_world *world, double seconds);

/* ---------------------------------------------------------------------------
 * The panel.
 * ------------------------------------------------------------------------- */

typedef struct courtyard_panel courtyard_panel;

/* Make the panel over options that outlive it, which it reads and changes.
 * NULL, having logged why, where the build carries no fonts. */
courtyard_panel *courtyard_panel_create(tb_host_context *context, courtyard_options *options);
void courtyard_panel_destroy(tb_host_context *context, courtyard_panel *panel);

/* Take the next preset. */
void courtyard_panel_next_preset(courtyard_panel *panel);

/* Show what the options are, after a key changed them. */
void courtyard_panel_refresh(courtyard_panel *panel);

/* A window event: true when the panel took it. */
bool courtyard_panel_event(courtyard_panel *panel, const tb_window_event *event);

/* Lay the panel out and draw it, and measure the frame for its readout. */
void courtyard_panel_draw(tb_host_context *context, courtyard_panel *panel,
                          const tb_host_time *time, bool shown);

#endif
