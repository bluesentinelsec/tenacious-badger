/* The editor's timeline and its profiler: two panels the editor draws
 * itself, on canvas widgets, with the GUI's paint functions. The library
 * supplies no timeline: a ruler, tracks that fold, keys that are chosen
 * and dragged, a playhead that is scrubbed, a zoom and a pan are written
 * here over a paint view, whose arithmetic is level_timeline's. */
#include "level_editor_internal.h"

#include <math.h>
#include <string.h>

/* Units: the least between two of the ruler's labels, a key's radius, and
 * the fold mark's place in a track's name. */
#define TIMELINE_LABEL_SPACING 70.0f
#define TIMELINE_KEY_RADIUS 5.0f
#define TIMELINE_FOLD_WIDTH 22.0f
#define TIMELINE_INDENT 34.0f
/* A key dragged is put on a hundredth of a second. */
#define TIMELINE_SNAP 100.0f
/* What a notch of the wheel zooms by. */
#define TIMELINE_WHEEL_ZOOM 1.2f
/* The profiler: milliseconds its two graphs reach, the GUI's budget, and
 * how many samples pass between two changes of its figures. */
#define PROFILER_FRAME_SCALE 33.4f
#define PROFILER_GUI_SCALE 4.0f
#define PROFILER_GUI_BUDGET 2.0f
#define PROFILER_LABEL_EVERY 20u

/* ---------------------------------------------------------------------------
 * The timeline's state.
 * ------------------------------------------------------------------------- */

static void timeline_set_time(level_editor *editor, float time)
{
    if (!editor->world.playing)
    {
        level_set_time(&editor->world, time);
    }
}

/* Make the tracks again: the actors with keys, and the one chosen, whose
 * tracks are folded open when it is first chosen. */
static void timeline_tracks(level_editor *editor)
{
    const level_world *const world = &editor->world;
    const uint32_t primary = level_editor_primary(editor);

    if (editor->tracks_selection != editor->selection_version && primary != 0)
    {
        level_timeline_set_open(&editor->timeline, primary, true);
    }
    const size_t count = level_timeline_tracks(&editor->timeline, world, primary, NULL, 0);
    if (count > editor->track_capacity)
    {
        editor->track_capacity = count * 2u;
        editor->tracks = (level_track *)tb_realloc_array(editor->tracks, editor->track_capacity,
                                                         sizeof(*editor->tracks));
    }
    editor->track_count = level_timeline_tracks(&editor->timeline, world, primary, editor->tracks,
                                                editor->track_capacity);
    editor->tracks_keys = world->keys_version;
    editor->tracks_selection = editor->selection_version;
}

void editor_timeline_tick(level_editor *editor, float seconds)
{
    level_world *const world = &editor->world;
    char text[EDITOR_TEXT] = {0};

    if (editor->animating && !world->playing)
    {
        float time = world->time + seconds;
        if (time >= world->length)
        {
            /* Around again, or stopped at the end. */
            const bool loop = tb_var_get_bool(editor->loop) && world->length > 0.0f;
            time = loop ? fmodf(time, world->length) : world->length;
            editor->animating = loop;
        }
        level_set_time(world, time);
    }
    const char *const play = editor->animating ? "Pause" : "Play";
    if (!tb_text_equal(tb_widget_text(editor->widgets.timeline_play), tb_text_from_cstr(play)))
    {
        (void)tb_widget_set_text(editor->widgets.timeline_play, play);
    }
    if (editor->tracks_keys != world->keys_version ||
        editor->tracks_selection != editor->selection_version)
    {
        timeline_tracks(editor);
    }
    if (editor->key != 0 && level_find_key(world, editor->key) == NULL)
    {
        editor->key = 0;
        editor->key_dragging = false;
    }
    (void)tb_fmt_buffer(text, sizeof(text), "%.2f s of %.2f s", (double)world->time,
                        (double)world->length);
    editor_show(&editor->time_label, text);
}

void editor_timeline_free(level_editor *editor)
{
    tb_free(editor->tracks);
}

bool editor_delete_key(level_editor *editor)
{
    if (editor->key == 0 || editor->world.playing)
    {
        return false;
    }
    const uint32_t key = editor->key;
    editor->key = 0;
    if (level_edit_delete_keys(&editor->edit, &key, 1) == 0)
    {
        return false;
    }
    level_editor_say(editor, LEVEL_LOG_INFO, "Deleted a key.");
    return true;
}

/* ---------------------------------------------------------------------------
 * Painting the timeline.
 * ------------------------------------------------------------------------- */

static void timeline_text(tb_gui_paint *paint, const char *text, tb_canvas_rect rect, tb_vec4 color)
{
    tb_gui_paint_text(
        paint,
        TB_TEMPORARY(tb_gui_text_block, .text = tb_text_from_cstr(text), .anchor = TB_GUI_ANCHOR_W),
        rect, color);
}

/* The ruler: a label every step, and four marks between two labels. */
static void timeline_paint_ruler(const level_editor *editor, tb_gui_paint *paint,
                                 tb_canvas_rect rect, tb_canvas_rect keys)
{
    const level_timeline *const timeline = &editor->timeline;
    const tb_vec4 dim = editor_color(editor, TB_UI_COLOR_TEXT_DIM);
    const tb_vec4 line = editor_color(editor, TB_UI_COLOR_SEPARATOR);
    const float step = level_timeline_step(timeline, TIMELINE_LABEL_SPACING);
    const float from = level_timeline_time(timeline, rect, keys.x);
    const float right = keys.x + keys.width;
    char label[32] = {0};

    tb_gui_paint_fill(paint,
                      TB_LITERAL(tb_canvas_rect){rect.x, rect.y, rect.width, keys.y - rect.y}, 0.0f,
                      editor_color(editor, TB_UI_COLOR_HEADER));
    /* From the mark at or before the left edge. */
    for (float mark = floorf(from / step) * step;; mark += step * 0.2f)
    {
        const float x = level_timeline_x(timeline, rect, mark);
        /* Every fifth mark is a step, and has a label. */
        const float steps = mark / step;
        const bool whole = fabsf(steps - roundf(steps)) < 0.01f;
        if (x > right)
        {
            break;
        }
        if (x < keys.x || mark < -0.0001f)
        {
            continue;
        }
        tb_gui_paint_line(paint, TB_LITERAL(tb_vec2){x, keys.y - (whole ? 10.0f : 5.0f)},
                          TB_LITERAL(tb_vec2){x, keys.y}, 1.0f, whole ? dim : line);
        if (whole)
        {
            (void)tb_fmt_buffer(label, sizeof(label), step < 0.1f ? "%.2f" : "%.1f", (double)mark);
            timeline_text(paint, label,
                          TB_LITERAL(tb_canvas_rect){x + 4.0f, rect.y, 60.0f, keys.y - rect.y},
                          dim);
        }
    }
}

/* A track's name, in the column at the left: an actor's with the mark
 * that folds its tracks, and a channel's under it. */
static void timeline_paint_name(const level_editor *editor, tb_gui_paint *paint,
                                const level_track *track, tb_canvas_rect cell)
{
    static const char *const channels[LEVEL_CHANNEL_COUNT] = {"", "Position X", "Position Z"};
    const level_actor *const actor = level_find_actor_const(&editor->world, track->actor);
    const tb_vec4 text = editor_color(editor, TB_UI_COLOR_TEXT);
    const tb_vec4 dim = editor_color(editor, TB_UI_COLOR_TEXT_DIM);

    if (track->channel != LEVEL_CHANNEL_ACTOR)
    {
        timeline_text(paint, channels[track->channel],
                      TB_LITERAL(tb_canvas_rect){cell.x + TIMELINE_INDENT, cell.y,
                                                 cell.width - TIMELINE_INDENT, cell.height},
                      dim);
        return;
    }
    /* The fold mark: a small triangle, pointing down when open. */
    const bool open = level_timeline_is_open(&editor->timeline, track->actor);
    const tb_vec2 middle = {cell.x + TIMELINE_FOLD_WIDTH * 0.5f, cell.y + cell.height * 0.5f};
    const tb_vec2 shut[] = {{middle.x - 2.0f, middle.y - 4.0f},
                            {middle.x + 3.0f, middle.y},
                            {middle.x - 2.0f, middle.y + 4.0f}};
    const tb_vec2 opened[] = {{middle.x - 4.0f, middle.y - 2.0f},
                              {middle.x, middle.y + 3.0f},
                              {middle.x + 4.0f, middle.y - 2.0f}};
    tb_gui_paint_polyline(paint, open ? opened : shut, 3, 1.5f, dim);
    timeline_text(paint, actor != NULL ? actor->name : "",
                  TB_LITERAL(tb_canvas_rect){cell.x + TIMELINE_FOLD_WIDTH, cell.y,
                                             cell.width - TIMELINE_FOLD_WIDTH - 4.0f, cell.height},
                  text);
}

/* A track's keys: a mark for each in view, and for a channel the line its
 * value follows between them. */
static void timeline_paint_keys(const level_editor *editor, tb_gui_paint *paint,
                                const level_track *track, tb_canvas_rect rect, tb_canvas_rect row)
{
    const level_world *const world = &editor->world;
    const level_timeline *const timeline = &editor->timeline;
    const tb_vec4 accent = editor_color(editor, TB_UI_COLOR_ACCENT);
    const tb_vec4 text = editor_color(editor, TB_UI_COLOR_TEXT);
    const tb_vec4 line = editor_color(editor, TB_UI_COLOR_TEXT_DIM);
    const float right = row.x + row.width;
    const float half = LEVEL_SIZE * 0.5f;
    size_t first = 0;
    const size_t count = level_keys_of(world, track->actor, &first);
    tb_vec2 before = {0};
    bool joined = false;

    for (size_t index = 0; index < count; index++)
    {
        const level_key *const key = &world->keys[first + index];
        const float x = level_timeline_x(timeline, rect, key->time);
        float y = row.y + row.height * 0.5f;
        if (track->channel != LEVEL_CHANNEL_ACTOR)
        {
            /* The value, from one edge of the terrain to the other, down
             * the row. */
            const float value = track->channel == LEVEL_CHANNEL_X ? key->x : key->z;
            y = row.y + row.height * (0.5f - 0.36f * value / half);
        }
        const tb_vec2 at = {x, y};
        if (track->channel != LEVEL_CHANNEL_ACTOR && joined && x >= row.x && before.x <= right)
        {
            const tb_vec2 from = {before.x < row.x ? row.x : before.x, before.y};
            tb_gui_paint_line(paint, from, at, 1.0f, line);
        }
        before = at;
        joined = true;
        /* The keys are in the order of their times: past the right edge,
         * there are no more to draw. */
        if (x > right + TIMELINE_KEY_RADIUS)
        {
            break;
        }
        if (x < row.x)
        {
            continue;
        }
        if (key->id == editor->key)
        {
            tb_gui_paint_circle(paint, at, TIMELINE_KEY_RADIUS + 2.5f, accent);
        }
        tb_gui_paint_circle(paint, at,
                            track->channel == LEVEL_CHANNEL_ACTOR ? TIMELINE_KEY_RADIUS
                                                                  : TIMELINE_KEY_RADIUS - 1.5f,
                            key->id == editor->key ? text : accent);
    }
}

static void timeline_paint(tb_widget widget, tb_gui_paint *paint, void *user)
{
    const level_editor *const editor = (const level_editor *)user;
    const level_world *const world = &editor->world;
    const level_timeline *const timeline = &editor->timeline;
    const tb_canvas_rect rect = tb_gui_paint_rect(paint);
    const tb_canvas_rect keys = level_timeline_keys_rect(timeline, rect);
    const tb_vec4 line = editor_color(editor, TB_UI_COLOR_SEPARATOR);
    const tb_vec4 accent = editor_color(editor, TB_UI_COLOR_ACCENT);
    const float bottom = rect.y + rect.height;
    const uint32_t primary = level_editor_primary(editor);

    (void)widget;
    for (size_t row = 0; row < editor->track_count; row++)
    {
        const level_track *const track = &editor->tracks[row];
        const float y = level_timeline_row_y(timeline, rect, row);
        if (y + timeline->row <= keys.y)
        {
            continue;
        }
        if (y >= bottom)
        {
            break;
        }
        /* Cut at the ruler, which the rows scroll under. */
        const float top = y < keys.y ? keys.y : y;
        const tb_canvas_rect whole = {rect.x, top, rect.width, y + timeline->row - top};
        if (row % 2u == 1u)
        {
            tb_gui_paint_fill(paint, whole, 0.0f,
                              editor_color(editor, TB_UI_COLOR_TABLE_ROW_ALTERNATE));
        }
        /* The chosen actor's name is marked, and its keys left to be seen. */
        if (track->actor == primary && track->channel == LEVEL_CHANNEL_ACTOR)
        {
            tb_gui_paint_fill(
                paint, TB_LITERAL(tb_canvas_rect){rect.x, top, keys.x - rect.x, whole.height}, 0.0f,
                editor_color(editor, TB_UI_COLOR_SELECTION));
        }
        if (y >= keys.y)
        {
            timeline_paint_name(
                editor, paint, track,
                TB_LITERAL(tb_canvas_rect){rect.x, y, keys.x - rect.x, timeline->row});
            timeline_paint_keys(editor, paint, track, rect,
                                TB_LITERAL(tb_canvas_rect){keys.x, y, keys.width, timeline->row});
        }
    }
    if (editor->track_count == 0)
    {
        timeline_text(paint, "Choose an actor, then Key sets where it is at this time.",
                      TB_LITERAL(tb_canvas_rect){keys.x + 12.0f, keys.y, keys.width - 12.0f, 28.0f},
                      editor_color(editor, TB_UI_COLOR_TEXT_DIM));
    }
    /* Past the animation's end is shaded. */
    const float end = level_timeline_x(timeline, rect, world->length);
    if (end < keys.x + keys.width)
    {
        const float from = end < keys.x ? keys.x : end;
        tb_gui_paint_fill(
            paint,
            TB_LITERAL(tb_canvas_rect){from, keys.y, keys.x + keys.width - from, keys.height}, 0.0f,
            TB_LITERAL(tb_vec4){0.0f, 0.0f, 0.0f, 0.22f});
    }
    timeline_paint_ruler(editor, paint, rect, keys);
    tb_gui_paint_line(paint, TB_LITERAL(tb_vec2){keys.x, rect.y},
                      TB_LITERAL(tb_vec2){keys.x, bottom}, 1.0f, line);
    tb_gui_paint_line(paint, TB_LITERAL(tb_vec2){rect.x, keys.y},
                      TB_LITERAL(tb_vec2){rect.x + rect.width, keys.y}, 1.0f, line);
    /* The playhead: the time shown. */
    const float now = level_timeline_x(timeline, rect, world->time);
    if (now >= keys.x && now <= keys.x + keys.width)
    {
        tb_gui_paint_line(paint, TB_LITERAL(tb_vec2){now, rect.y + 4.0f},
                          TB_LITERAL(tb_vec2){now, bottom}, 1.5f, accent);
        tb_gui_paint_fill(paint,
                          TB_LITERAL(tb_canvas_rect){now - 5.0f, rect.y + 2.0f, 10.0f, 12.0f}, 3.0f,
                          accent);
    }
}

/* ---------------------------------------------------------------------------
 * The mouse in the timeline.
 * ------------------------------------------------------------------------- */

static void timeline_on_press(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;
    level_timeline *const timeline = &editor->timeline;
    const tb_canvas_rect rect = tb_widget_rect(event->widget);
    const tb_canvas_rect keys = level_timeline_keys_rect(timeline, rect);
    const tb_vec2 at = event->position;

    editor->timeline_mouse = at;
    if (event->button == TB_MOUSE_BUTTON_MIDDLE)
    {
        editor->timeline_panning = true;
        return;
    }
    if (event->button != TB_MOUSE_BUTTON_LEFT)
    {
        return;
    }
    const size_t row = level_timeline_row_at(timeline, rect, at.y);
    if (at.x < keys.x)
    {
        /* A track's name: its fold mark folds it, and the rest chooses
         * its actor. */
        if (row >= editor->track_count)
        {
            return;
        }
        const level_track track = editor->tracks[row];
        if (track.channel == LEVEL_CHANNEL_ACTOR && at.x < rect.x + TIMELINE_FOLD_WIDTH)
        {
            level_timeline_set_open(timeline, track.actor,
                                    !level_timeline_is_open(timeline, track.actor));
            /* The tracks are made again at the next update. */
            editor->tracks_keys = editor->world.keys_version - 1u;
            return;
        }
        editor_select_only(editor, track.actor);
        /* Choosing it must not fold its tracks open again. */
        editor->tracks_selection = editor->selection_version;
        editor->tracks_keys = editor->world.keys_version - 1u;
        return;
    }
    const uint32_t key = level_timeline_key_at(timeline, rect, &editor->world, editor->tracks,
                                               editor->track_count, at);
    const level_key *const found = level_find_key(&editor->world, key);
    editor->key = key;
    if (found != NULL && !editor->world.playing)
    {
        editor->key_dragging = true;
        editor->key_before = *found;
        return;
    }
    /* Anywhere else in the ruler or the tracks moves the time there. */
    editor->scrubbing = true;
    timeline_set_time(editor, level_timeline_time(timeline, rect, at.x));
}

static void timeline_on_motion(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;
    level_timeline *const timeline = &editor->timeline;
    level_world *const world = &editor->world;
    const tb_canvas_rect rect = tb_widget_rect(event->widget);
    const float moved = event->position.x - editor->timeline_mouse.x;

    editor->timeline_mouse = event->position;
    if (editor->timeline_panning)
    {
        level_timeline_pan(timeline, moved);
    }
    if (editor->scrubbing)
    {
        timeline_set_time(editor, level_timeline_time(timeline, rect, event->position.x));
    }
    if (editor->key_dragging)
    {
        const level_key *const found = level_find_key(world, editor->key);
        if (found == NULL)
        {
            editor->key_dragging = false;
            return;
        }
        level_key key = *found;
        const float time = level_timeline_time(timeline, rect, event->position.x);
        key.time = roundf((time > 0.0f ? time : 0.0f) * TIMELINE_SNAP) / TIMELINE_SNAP;
        (void)level_put_key(world, &key);
        level_set_time(world, world->time);
    }
}

static void timeline_on_release(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;

    if (event->button == TB_MOUSE_BUTTON_MIDDLE)
    {
        editor->timeline_panning = false;
        return;
    }
    if (event->button != TB_MOUSE_BUTTON_LEFT)
    {
        return;
    }
    if (editor->key_dragging)
    {
        /* The drag is one step. */
        (void)level_edit_key_changed(&editor->edit, &editor->key_before);
    }
    editor->key_dragging = false;
    editor->scrubbing = false;
}

/* The wheel zooms about the mouse over the keys, and scrolls the tracks
 * over their names. */
static void timeline_on_wheel(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;
    level_timeline *const timeline = &editor->timeline;
    const tb_canvas_rect rect = tb_widget_rect(event->widget);
    const tb_canvas_rect keys = level_timeline_keys_rect(timeline, rect);

    if (event->position.x >= keys.x)
    {
        level_timeline_zoom(timeline, rect, event->position.x,
                            powf(TIMELINE_WHEEL_ZOOM, event->wheel.y));
    }
    else
    {
        const float tall = (float)editor->track_count * timeline->row;
        const float most = tall > keys.height ? tall - keys.height : 0.0f;
        timeline->scroll -= event->wheel.y * timeline->row;
        timeline->scroll = timeline->scroll < 0.0f ? 0.0f : timeline->scroll;
        timeline->scroll = timeline->scroll > most ? most : timeline->scroll;
    }
    tb_gui_accept_event(event);
}

/* ---------------------------------------------------------------------------
 * The timeline's buttons.
 * ------------------------------------------------------------------------- */

static void timeline_on_start(const tb_gui_event *event, void *user)
{
    (void)event;
    timeline_set_time((level_editor *)user, 0.0f);
}

static void timeline_on_play(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;

    (void)event;
    if (editor->world.playing)
    {
        return;
    }
    editor->animating = !editor->animating;
    if (editor->animating && editor->world.time >= editor->world.length)
    {
        level_set_time(&editor->world, 0.0f);
    }
}

/* Set a key for the chosen actor where it is, at the time shown. */
static void timeline_on_key(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;
    const level_actor *const actor = level_find_actor(&editor->world, level_editor_primary(editor));

    (void)event;
    if (actor == NULL || editor->world.playing)
    {
        level_editor_say(editor, LEVEL_LOG_WARNING, "Choose an actor to set a key for.");
        return;
    }
    editor->key =
        level_edit_set_key(&editor->edit, actor->id, editor->world.time, actor->x, actor->z);
    (void)tb_fmt_buffer(editor->text, sizeof(editor->text), "Set a key for %s at %.2f s.",
                        actor->name, (double)editor->world.time);
    level_editor_say(editor, LEVEL_LOG_INFO, editor->text);
}

static void timeline_on_delete_key(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;

    (void)event;
    if (!editor_delete_key(editor))
    {
        level_editor_say(editor, LEVEL_LOG_WARNING, "Choose a key in the timeline to delete.");
    }
}

static void timeline_on_fit(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;

    (void)event;
    level_timeline_frame(&editor->timeline, tb_widget_rect(editor->widgets.timeline),
                         editor->world.length);
}

tb_widget editor_build_timeline(level_editor *editor, tb_widget parent)
{
    const tb_widget page = tb_frame(parent, TB_TEMPORARY_ZERO(tb_frame_desc));
    const tb_widget bar = tb_frame(page, TB_TEMPORARY_ZERO(tb_frame_desc));
    const struct
    {
        const char *text;
        const char *tip;
        tb_gui_callback *command;
    } buttons[] = {
        {"Start", "Go to the animation's start", timeline_on_start},
        {"Play", "Play the animation, or pause it", timeline_on_play},
        {"Key", "Set a key for the chosen actor where it is, at this time", timeline_on_key},
        {"Delete Key", "Delete the key chosen in the timeline", timeline_on_delete_key},
        {"Fit", "Show the whole animation", timeline_on_fit},
    };
    const tb_widget loop = tb_checkbutton(
        bar, TB_TEMPORARY(tb_checkbutton_desc, .text = "Loop", .variable = editor->loop));
    const tb_widget time = tb_label(bar, TB_TEMPORARY(tb_label_desc, .text = ""));
    const tb_widget canvas =
        tb_canvas_widget(page, TB_TEMPORARY(tb_canvas_widget_desc, .width = 240.0f, .height = 72.0f,
                                            .draw = timeline_paint, .user = editor));

    editor->widgets.timeline = canvas;
    (void)tb_widget_set_accessible_name(canvas, "Timeline");
    editor->widgets.timeline_time = time;
    editor->time_label.widget = time;
    for (size_t index = 0; index < EDITOR_COUNT_OF(buttons); index++)
    {
        const tb_widget button =
            tb_button(bar, TB_TEMPORARY(tb_button_desc, .text = buttons[index].text,
                                        .command = buttons[index].command, .user = editor));
        tb_widget_set_style(button, index == 1 ? "Accent.Button" : "Tool.Button");
        (void)tb_tooltip(button, TB_TEMPORARY(tb_tooltip_desc, .text = buttons[index].tip));
        (void)tb_grid(button, TB_TEMPORARY(tb_grid_options, .column = (int32_t)index,
                                           .padx = {0.0f, EDITOR_GAP}));
        if (index == 1)
        {
            editor->widgets.timeline_play = button;
        }
    }
    tb_widget_set_style(time, "Secondary.Label");
    (void)tb_grid(loop, TB_TEMPORARY(tb_grid_options, .column = (int32_t)EDITOR_COUNT_OF(buttons)));
    (void)tb_grid(time,
                  TB_TEMPORARY(tb_grid_options, .column = (int32_t)EDITOR_COUNT_OF(buttons) + 2,
                               .sticky = TB_STICKY_E));
    (void)tb_grid_column_configure(bar, EDITOR_COUNT_OF(buttons) + 1u,
                                   TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid(bar,
                  TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_EW,
                               .padx = {EDITOR_GAP, EDITOR_GAP}, .pady = {EDITOR_GAP, EDITOR_GAP}));
    (void)tb_grid(canvas, TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_NSEW));
    (void)tb_grid_column_configure(page, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_row_configure(page, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_bind(canvas, TB_GUI_EVENT_PRESS, timeline_on_press, editor);
    (void)tb_bind(canvas, TB_GUI_EVENT_MOTION, timeline_on_motion, editor);
    (void)tb_bind(canvas, TB_GUI_EVENT_RELEASE, timeline_on_release, editor);
    (void)tb_bind(canvas, TB_GUI_EVENT_WHEEL, timeline_on_wheel, editor);
    return page;
}

/* ---------------------------------------------------------------------------
 * The profiler: the last frames' times, as lines.
 * ------------------------------------------------------------------------- */

void editor_profiler_tick(level_editor *editor, float seconds)
{
    tb_gui_stats stats = {0};
    char text[EDITOR_TEXT] = {0};

    /* The GUI's figures are of its last update: the one before this. */
    tb_gui_stats_of(editor->gui, &stats);
    editor->frame_ms[editor->sample_at] = seconds * 1000.0f;
    editor->update_ms[editor->sample_at] = (float)stats.update_nanoseconds / 1.0e6f;
    editor->paint_ms[editor->sample_at] = (float)stats.paint_nanoseconds / 1.0e6f;
    editor->sample_at = (editor->sample_at + 1u) % EDITOR_SAMPLES;
    editor->sample_count += editor->sample_count < EDITOR_SAMPLES ? 1u : 0u;
    /* Figures that changed every frame could not be read. */
    if (editor->sample_at % PROFILER_LABEL_EVERY != 0)
    {
        return;
    }
    (void)tb_fmt_buffer(text, sizeof(text),
                        "Frame %.1f ms     GUI update %.2f ms, of which paint %.2f ms     "
                        "%u widgets, %u commands",
                        (double)(seconds * 1000.0f), (double)stats.update_nanoseconds / 1.0e6,
                        (double)stats.paint_nanoseconds / 1.0e6, (unsigned)stats.widgets,
                        (unsigned)stats.commands);
    editor_show(&editor->profiler_label, text);
}

/* A line through the samples, the oldest at the left, a value of `scale`
 * at the graph's top. */
static void profiler_line(const level_editor *editor, tb_gui_paint *paint, const float *samples,
                          tb_canvas_rect graph, float scale, tb_vec4 color)
{
    tb_vec2 points[EDITOR_SAMPLES] = TB_ZERO;
    const size_t count = editor->sample_count;
    const size_t first = (editor->sample_at + EDITOR_SAMPLES - count) % EDITOR_SAMPLES;

    for (size_t index = 0; index < count; index++)
    {
        const float value = samples[(first + index) % EDITOR_SAMPLES];
        const float part = value < scale ? value / scale : 1.0f;
        points[index] =
            TB_LITERAL(tb_vec2){graph.x + graph.width * (float)index / (float)(EDITOR_SAMPLES - 1u),
                                graph.y + graph.height * (1.0f - part)};
    }
    tb_gui_paint_polyline(paint, points, count, 1.5f, color);
}

static void profiler_paint(tb_widget widget, tb_gui_paint *paint, void *user)
{
    const level_editor *const editor = (const level_editor *)user;
    const tb_canvas_rect rect = tb_gui_paint_rect(paint);
    const tb_vec4 dim = editor_color(editor, TB_UI_COLOR_TEXT_DIM);
    const tb_vec4 line = editor_color(editor, TB_UI_COLOR_SEPARATOR);
    const tb_vec4 accent = editor_color(editor, TB_UI_COLOR_ACCENT);
    const tb_vec4 green = {0.30f, 0.78f, 0.45f, 1.0f};
    const tb_vec4 amber = {0.95f, 0.70f, 0.20f, 1.0f};
    const float inset = 10.0f;
    const float half = (rect.height - 3.0f * inset) * 0.5f;
    const tb_canvas_rect frame = {rect.x + inset, rect.y + inset, rect.width - 2.0f * inset, half};
    const tb_canvas_rect gui = {frame.x, frame.y + half + inset, frame.width, half};
    /* The GUI's budget, across its graph. */
    const float budget = gui.y + gui.height * (1.0f - PROFILER_GUI_BUDGET / PROFILER_GUI_SCALE);

    (void)widget;
    if (half < 12.0f)
    {
        return;
    }
    tb_gui_paint_outline(paint, frame, 4.0f, 1.0f, line);
    tb_gui_paint_outline(paint, gui, 4.0f, 1.0f, line);
    tb_gui_paint_line(paint, TB_LITERAL(tb_vec2){gui.x, budget},
                      TB_LITERAL(tb_vec2){gui.x + gui.width, budget}, 1.0f, amber);
    profiler_line(editor, paint, editor->frame_ms, frame, PROFILER_FRAME_SCALE, accent);
    profiler_line(editor, paint, editor->update_ms, gui, PROFILER_GUI_SCALE, green);
    profiler_line(editor, paint, editor->paint_ms, gui, PROFILER_GUI_SCALE, dim);
    timeline_text(
        paint, "Frame, to 33 ms",
        TB_LITERAL(tb_canvas_rect){frame.x + 8.0f, frame.y + 2.0f, frame.width - 16.0f, 18.0f},
        dim);
    timeline_text(paint, "GUI update and paint, to 4 ms; the line is the 2 ms budget",
                  TB_LITERAL(tb_canvas_rect){gui.x + 8.0f, gui.y + 2.0f, gui.width - 16.0f, 18.0f},
                  dim);
}

tb_widget editor_build_profiler(level_editor *editor, tb_widget parent)
{
    const tb_widget page = tb_frame(parent, TB_TEMPORARY_ZERO(tb_frame_desc));
    const tb_widget label = tb_label(page, TB_TEMPORARY(tb_label_desc, .text = ""));
    const tb_widget canvas =
        tb_canvas_widget(page, TB_TEMPORARY(tb_canvas_widget_desc, .width = 240.0f, .height = 72.0f,
                                            .draw = profiler_paint, .user = editor));

    editor->widgets.profiler = canvas;
    (void)tb_widget_set_accessible_name(canvas, "Frame times");
    editor->profiler_label.widget = label;
    tb_widget_set_style(label, "Secondary.Label");
    (void)tb_grid(label,
                  TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_W,
                               .padx = {EDITOR_PAD, EDITOR_PAD}, .pady = {EDITOR_GAP, 0.0f}));
    (void)tb_grid(canvas, TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_NSEW));
    (void)tb_grid_column_configure(page, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_row_configure(page, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    return page;
}
