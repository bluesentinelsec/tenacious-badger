#include "level_timeline.h"

#include "badger/assert.h"

#include <math.h>
#include <string.h>

/* How far before the animation's start a timeline pans, in units of its
 * content: a little, so that a key at 0 is not at the very edge. */
#define LEVEL_TIMELINE_LEAD 12.0f

void level_timeline_init(level_timeline *timeline)
{
    TB_ASSERT(timeline != NULL);
    *timeline =
        TB_LITERAL(level_timeline){.view = {.origin = {-LEVEL_TIMELINE_LEAD, 0.0f}, .zoom = 1.0f},
                                   .header = 150.0f,
                                   .ruler = 24.0f,
                                   .row = 24.0f};
}

tb_canvas_rect level_timeline_keys_rect(const level_timeline *timeline, tb_canvas_rect rect)
{
    const float header = timeline->header < rect.width ? timeline->header : rect.width;
    const float ruler = timeline->ruler < rect.height ? timeline->ruler : rect.height;

    return TB_LITERAL(tb_canvas_rect){rect.x + header, rect.y + ruler, rect.width - header,
                                      rect.height - ruler};
}

float level_timeline_x(const level_timeline *timeline, tb_canvas_rect rect, float time)
{
    const tb_canvas_rect keys = level_timeline_keys_rect(timeline, rect);

    return tb_paint_view_place(&timeline->view, keys,
                               TB_LITERAL(tb_vec2){time * LEVEL_TIMELINE_SECOND, 0.0f})
        .x;
}

float level_timeline_time(const level_timeline *timeline, tb_canvas_rect rect, float x)
{
    const tb_canvas_rect keys = level_timeline_keys_rect(timeline, rect);

    return tb_paint_view_point(&timeline->view, keys, TB_LITERAL(tb_vec2){x, keys.y}).x /
           LEVEL_TIMELINE_SECOND;
}

float level_timeline_step(const level_timeline *timeline, float spacing)
{
    static const float steps[] = {1.0f, 2.0f, 5.0f};
    /* Units of the GUI to a second. */
    const float second = LEVEL_TIMELINE_SECOND * timeline->view.zoom;
    float decade = 0.01f;

    for (int tries = 0; tries < 12; tries++)
    {
        for (size_t index = 0; index < sizeof(steps) / sizeof(steps[0]); index++)
        {
            if (steps[index] * decade * second >= spacing)
            {
                return steps[index] * decade;
            }
        }
        decade *= 10.0f;
    }
    return decade;
}

void level_timeline_zoom(level_timeline *timeline, tb_canvas_rect rect, float x, float factor)
{
    const tb_canvas_rect keys = level_timeline_keys_rect(timeline, rect);
    const float origin_y = timeline->view.origin.y;

    tb_paint_view_zoom_about(&timeline->view, keys, TB_LITERAL(tb_vec2){x, keys.y}, factor,
                             LEVEL_TIMELINE_LEAST_ZOOM, LEVEL_TIMELINE_MOST_ZOOM);
    /* Only time is zoomed: the tracks are as tall at any zoom. */
    timeline->view.origin.y = origin_y;
    level_timeline_pan(timeline, 0.0f);
}

void level_timeline_pan(level_timeline *timeline, float units)
{
    const float lead = -LEVEL_TIMELINE_LEAD / timeline->view.zoom;

    timeline->view.origin.x -= units / timeline->view.zoom;
    if (timeline->view.origin.x < lead)
    {
        timeline->view.origin.x = lead;
    }
}

void level_timeline_frame(level_timeline *timeline, tb_canvas_rect rect, float length)
{
    const tb_canvas_rect keys = level_timeline_keys_rect(timeline, rect);
    const float shown = length > 0.1f ? length : 0.1f;
    float zoom = (keys.width - 2.0f * LEVEL_TIMELINE_LEAD) / (shown * LEVEL_TIMELINE_SECOND);

    zoom = zoom < LEVEL_TIMELINE_LEAST_ZOOM ? LEVEL_TIMELINE_LEAST_ZOOM : zoom;
    zoom = zoom > LEVEL_TIMELINE_MOST_ZOOM ? LEVEL_TIMELINE_MOST_ZOOM : zoom;
    timeline->view.zoom = zoom;
    timeline->view.origin.x = -LEVEL_TIMELINE_LEAD / zoom;
}

bool level_timeline_is_open(const level_timeline *timeline, uint32_t actor)
{
    for (size_t index = 0; index < timeline->open_count; index++)
    {
        if (timeline->open[index] == actor)
        {
            return true;
        }
    }
    return false;
}

void level_timeline_set_open(level_timeline *timeline, uint32_t actor, bool open)
{
    size_t kept = 0;

    for (size_t index = 0; index < timeline->open_count; index++)
    {
        if (timeline->open[index] != actor)
        {
            timeline->open[kept] = timeline->open[index];
            kept++;
        }
    }
    timeline->open_count = kept;
    if (!open || actor == 0)
    {
        return;
    }
    if (timeline->open_count == LEVEL_TIMELINE_MOST_OPEN)
    {
        /* The one opened longest ago is shut. */
        memmove(timeline->open, timeline->open + 1,
                (LEVEL_TIMELINE_MOST_OPEN - 1u) * sizeof(timeline->open[0]));
        timeline->open_count--;
    }
    timeline->open[timeline->open_count] = actor;
    timeline->open_count++;
}

/* Add an actor's rows to the tracks, and count them. */
static size_t level_timeline_add(const level_timeline *timeline, uint32_t actor,
                                 level_track *tracks, size_t capacity, size_t count)
{
    const size_t rows = level_timeline_is_open(timeline, actor) ? LEVEL_CHANNEL_COUNT : 1u;

    for (size_t row = 0; row < rows; row++)
    {
        if (count + row < capacity)
        {
            tracks[count + row] =
                TB_LITERAL(level_track){.actor = actor, .channel = (level_channel)row};
        }
    }
    return count + rows;
}

size_t level_timeline_tracks(const level_timeline *timeline, const level_world *world,
                             uint32_t selected, level_track *tracks, size_t capacity)
{
    size_t count = 0;
    size_t first = 0;
    bool selected_added = level_index_of(world, selected) == SIZE_MAX;

    TB_ASSERT(timeline != NULL && world != NULL);
    TB_ASSERT(tracks != NULL || capacity == 0);
    /* The keys are in the order of their actors' ids. */
    while (first < world->key_count)
    {
        const uint32_t actor = world->keys[first].actor;
        if (!selected_added && selected < actor)
        {
            count = level_timeline_add(timeline, selected, tracks, capacity, count);
            selected_added = true;
        }
        selected_added = selected_added || actor == selected;
        count = level_timeline_add(timeline, actor, tracks, capacity, count);
        while (first < world->key_count && world->keys[first].actor == actor)
        {
            first++;
        }
    }
    if (!selected_added)
    {
        count = level_timeline_add(timeline, selected, tracks, capacity, count);
    }
    return count;
}

size_t level_timeline_row_at(const level_timeline *timeline, tb_canvas_rect rect, float y)
{
    const tb_canvas_rect keys = level_timeline_keys_rect(timeline, rect);
    const float down = y - keys.y + timeline->scroll;

    if (y < keys.y || down < 0.0f || !(timeline->row > 0.0f))
    {
        return SIZE_MAX;
    }
    return (size_t)(down / timeline->row);
}

float level_timeline_row_y(const level_timeline *timeline, tb_canvas_rect rect, size_t row)
{
    const tb_canvas_rect keys = level_timeline_keys_rect(timeline, rect);

    return keys.y + (float)row * timeline->row - timeline->scroll;
}

uint32_t level_timeline_key_at(const level_timeline *timeline, tb_canvas_rect rect,
                               const level_world *world, const level_track *tracks, size_t count,
                               tb_vec2 point)
{
    const tb_canvas_rect keys = level_timeline_keys_rect(timeline, rect);
    const size_t row = level_timeline_row_at(timeline, rect, point.y);
    uint32_t nearest = 0;
    float nearest_distance = LEVEL_TIMELINE_REACH;
    size_t first = 0;

    TB_ASSERT(timeline != NULL && world != NULL);
    TB_ASSERT(tracks != NULL || count == 0);
    if (row >= count || point.x < keys.x)
    {
        return 0;
    }
    const size_t key_count = level_keys_of(world, tracks[row].actor, &first);
    for (size_t index = 0; index < key_count; index++)
    {
        const level_key *const key = &world->keys[first + index];
        const float distance = fabsf(level_timeline_x(timeline, rect, key->time) - point.x);
        if (distance <= nearest_distance)
        {
            nearest = key->id;
            nearest_distance = distance;
        }
    }
    return nearest;
}
