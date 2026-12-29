/* Courtyard: a yard of animated characters, blocks, shapes and moving lamps
 * under a sky, to compare what the renderer's settings look like and cost.
 *
 * - courtyard.c is the host's scene: the camera, the options applied to the
 *   renderer, and the keys.
 * - courtyard_world.c is what stands in the yard, and courtyard_fair.c where the
 *   fair's things are, when it is on.
 * - courtyard_fire.c is its brazier's fire, and the dust in its air.
 * - courtyard_panel.c is the panel over it. */
#ifndef COURTYARD_H
#define COURTYARD_H

#include "badger/gui.h"
#include "badger/host.h"
#include "badger/material.h"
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
    courtyard_level upscaling;      /* low draws the fewest pixels; off draws them all */
    courtyard_level dlss;           /* the same, by NVIDIA's; off leaves it to `upscaling` */
    bool reconstruction;            /* DLSS denoises the rays, not the engine */
    tb_frame_generation generation; /* frames shown between the rendered ones */
    tb_latency_mode latency;
    bool occlusion;          /* ambient occlusion, where no rays trace bounced light */
    bool screen_reflections; /* of what is on the screen, where no rays trace them */
    bool exposure;           /* found from the scene, as a camera does */
    bool film;               /* pictured as by a film camera: bloom, grading, grain */
    bool mist;               /* on the ground, with the lights' beams in it */
    bool fire;               /* the brazier's flames, sparks and smoke, and dust in the air */
    bool lens;               /* only what stands in the middle is sharp */
    bool marks;              /* scorches, puddles, chips and footprints */
    bool hdr;                /* shown in high dynamic range, where the display is */
    courtyard_sky sky;
    bool fair;        /* lanterns, visitors, hills and glass: many times the work */
    bool by_settings; /* as the player's settings have it, not by the levels above */
    bool output_4k;   /* 3840 by 2160, scaled to the window; else the window's own pixels */
    bool moving;
    bool tour;      /* the camera moves by itself */
    bool measuring; /* every setting in turn, by itself */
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

/* The output the settings are compared at, scaled to the window. */
#define COURTYARD_WIDTH 3840u
#define COURTYARD_HEIGHT 2160u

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

/* Move the lamps and the fire to where they are at a time, and the fair's lanterns
 * when it is on, before the frame begins. */
void courtyard_world_place_lights(courtyard_world *world, double seconds,
                                  const courtyard_options *options);

/* Draw everything as it is at a time, inside a frame; the fair and the fire when they are on. */
void courtyard_world_draw(const courtyard_world *world, double seconds,
                          const courtyard_options *options);

/* Those who walk round the yard; how fast, in meters a second, so that their feet do not
 * slide; and where one is at a time. */
#define COURTYARD_WALKERS 4
#define COURTYARD_WALK_SPEED 1.15f
tb_vec3 courtyard_walker_place(int walker, double seconds);

/* A texture of an image among the demo's files; NULL, having logged why, when it is
 * missing. */
tb_texture *courtyard_load_texture(tb_host_context *context, const char *path,
                                   tb_texture_content content);

/* ---------------------------------------------------------------------------
 * The fire.
 * ------------------------------------------------------------------------- */

typedef struct courtyard_fire courtyard_fire;

/* Make the brazier's fire, under way; NULL, having logged why, when a file of the
 * demo's own is missing. */
courtyard_fire *courtyard_fire_create(tb_host_context *context);
void courtyard_fire_destroy(courtyard_fire *fire);

/* Where its coals are. */
tb_vec3 courtyard_fire_place(void);

/* Move it, and its light, on to a time; put its light out where it is not burning. */
void courtyard_fire_update(courtyard_fire *fire, double seconds, bool burning);

/* Draw it, inside a frame. */
void courtyard_fire_draw(courtyard_fire *fire);

/* ---------------------------------------------------------------------------
 * The marks.
 * ------------------------------------------------------------------------- */

typedef struct courtyard_marks courtyard_marks;

/* Make what has marked the yard; NULL, having logged why, when a file of the demo's own is
 * missing. */
courtyard_marks *courtyard_marks_create(tb_host_context *context);
void courtyard_marks_destroy(courtyard_marks *marks);

/* Move the footprints on to a time: new ones are made, and old ones dry. */
void courtyard_marks_update(courtyard_marks *marks, double seconds);

/* Draw them, inside a frame. */
void courtyard_marks_draw(const courtyard_marks *marks);

/* ---------------------------------------------------------------------------
 * The panel.
 * ------------------------------------------------------------------------- */

typedef struct courtyard_panel courtyard_panel;

/* Say something in the place of the preset's name; NULL to name it again. */
void courtyard_panel_say(courtyard_panel *panel, const char *text);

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

/* ---------------------------------------------------------------------------
 * The measurement.
 * ------------------------------------------------------------------------- */

typedef struct courtyard_measure courtyard_measure;

/* Begin to draw every setting in turn, over the options as they are. */
courtyard_measure *courtyard_measure_start(tb_host_context *context,
                                           const courtyard_options *options);

/* End, done or not, and give the options back as they were. */
void courtyard_measure_stop(courtyard_measure *measure, courtyard_options *options);

/* Before each frame: the options to draw it with, and the moment of the yard
 * and of the tour it is of. False once every setting is done, and the report
 * and the pictures are written; the caller then stops it. */
bool courtyard_measure_update(tb_host_context *context, courtyard_measure *measure,
                              courtyard_options *options, double *seconds);

/* Whether the panel may be drawn over the frame, which no picture is of. */
bool courtyard_measure_shows_panel(const courtyard_measure *measure);

/* How far it is; lent until the next call. */
const char *courtyard_measure_text(courtyard_measure *measure);

#endif
