/* The editor's timeline, as arithmetic: where a time is across a widget at
 * a zoom and a pan, which tracks it shows, and which key is under the
 * mouse. Its view is a paint view (tb_paint_view), whose content is the
 * animation with LEVEL_TIMELINE_SECOND units to a second; the widget that
 * draws it and takes its mouse is the editor's. */
#ifndef LEVEL_TIMELINE_H
#define LEVEL_TIMELINE_H

#include "level_world.h"

#include "badger/gui.h"

/* Units of the view's content to a second. */
#define LEVEL_TIMELINE_SECOND 100.0f
/* The least and the most a timeline zooms. */
#define LEVEL_TIMELINE_LEAST_ZOOM 0.05f
#define LEVEL_TIMELINE_MOST_ZOOM 40.0f
/* Units from a key's middle that the mouse still finds it. */
#define LEVEL_TIMELINE_REACH 6.0f
/* Actors whose tracks are folded open at once. */
#define LEVEL_TIMELINE_MOST_OPEN 32u

/* What a track shows of its actor's keys. */
typedef enum level_channel
{
    LEVEL_CHANNEL_ACTOR, /* every key: the row the X and Z tracks fold into */
    LEVEL_CHANNEL_X,
    LEVEL_CHANNEL_Z,
    LEVEL_CHANNEL_COUNT
} level_channel;

/* A row of the timeline. */
typedef struct level_track
{
    uint32_t actor;
    level_channel channel;
} level_track;

typedef struct level_timeline
{
    tb_paint_view view; /* its origin's x is panned, and its zoom zoomed */
    float header;       /* units the tracks' names take at the left */
    float ruler;        /* units the ruler is tall */
    float row;          /* units a track is tall */
    float scroll;       /* units the tracks are scrolled down by */
    /* The actors whose X and Z tracks are shown. */
    uint32_t open[LEVEL_TIMELINE_MOST_OPEN];
    size_t open_count;
} level_timeline;

/* A timeline that shows the first seconds at a zoom of 1. */
void level_timeline_init(level_timeline *timeline);

/* The part of the widget the keys are in: right of the names, under the
 * ruler. */
tb_canvas_rect level_timeline_keys_rect(const level_timeline *timeline, tb_canvas_rect rect);
/* Where a time is across the widget, in units of the GUI, and the time at
 * a place across it: each the inverse of the other at any zoom and pan. */
float level_timeline_x(const level_timeline *timeline, tb_canvas_rect rect, float time);
float level_timeline_time(const level_timeline *timeline, tb_canvas_rect rect, float x);
/* The seconds between the ruler's labels: 1, 2 or 5 times a power of ten,
 * the least that keeps them `spacing` units apart. */
float level_timeline_step(const level_timeline *timeline, float spacing);
/* Zoom about a place across the widget, which stays at its time. */
void level_timeline_zoom(level_timeline *timeline, tb_canvas_rect rect, float x, float factor);
/* Pan by units of the GUI: what is shown moves with the mouse. */
void level_timeline_pan(level_timeline *timeline, float units);
/* Show an animation of a length from end to end. */
void level_timeline_frame(level_timeline *timeline, tb_canvas_rect rect, float length);

/* Whether an actor's X and Z tracks are shown; and fold them open or
 * shut. */
bool level_timeline_is_open(const level_timeline *timeline, uint32_t actor);
void level_timeline_set_open(level_timeline *timeline, uint32_t actor, bool open);
/* The tracks: a row for each actor with keys, in the order of their ids,
 * and for the selected actor when it has none, each followed by its X and
 * Z tracks when it is open. Returns how many there are, which may be more
 * than `capacity`. */
size_t level_timeline_tracks(const level_timeline *timeline, const level_world *world,
                             uint32_t selected, level_track *tracks, size_t capacity);
/* The row at a height of the widget; SIZE_MAX above the first, or in the
 * ruler. It may be past the last track. */
size_t level_timeline_row_at(const level_timeline *timeline, tb_canvas_rect rect, float y);
/* Where a row is down the widget: its top. */
float level_timeline_row_y(const level_timeline *timeline, tb_canvas_rect rect, size_t row);
/* The key under a point of the widget: the nearest in time of the keys of
 * the track there, within LEVEL_TIMELINE_REACH; 0 for none. */
uint32_t level_timeline_key_at(const level_timeline *timeline, tb_canvas_rect rect,
                               const level_world *world, const level_track *tracks, size_t count,
                               tb_vec2 point);

#endif
