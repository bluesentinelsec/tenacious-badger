/* The editor's scene: a surface the renderer draws the level in, the
 * camera the mouse turns, and what is painted over the level: the outline
 * of what is chosen, the handles that move it along an axis, a line of
 * figures, and a gizmo that shows which way the camera looks. */
#include "level_editor_internal.h"

#include <math.h>
#include <string.h>

/* The camera: how near and far it comes, how flat and steep it looks, and
 * how fast the mouse turns and the wheel zooms it. */
#define VIEW_NEAREST 4.0f
#define VIEW_FARTHEST 90.0f
#define VIEW_FLATTEST 0.12f
#define VIEW_STEEPEST 1.50f
#define VIEW_TURN 0.008f
#define VIEW_ZOOM 0.12f
/* A handle: its length as a share of the camera's distance, so that it is
 * as long on the display wherever the camera is; and how near the mouse
 * takes it, in units. */
#define VIEW_HANDLE_LENGTH EDITOR_HANDLE_LENGTH
#define VIEW_HANDLE_REACH 9.0f
#define VIEW_HANDLE_TIP 5.5f
/* The most an actor is lifted off the ground, in meters. */
#define VIEW_HIGHEST_LIFT 20.0f
/* An outline: the lines it is drawn with, and the most outlines drawn. */
#define VIEW_OUTLINE_SEGMENTS 40
#define VIEW_MOST_OUTLINES 64u
/* The gizmo: units across, and the radius of the ball at an axis' end. */
#define VIEW_GIZMO_SIZE 84.0f
#define VIEW_GIZMO_BALL 9.0f
/* The plate the scene's figures are written on, in units: with the place
 * of the ground under the mouse, and without. */
#define VIEW_FIGURES_HEIGHT 30.0f
#define VIEW_FIGURES_WIDE 330.0f
#define VIEW_FIGURES_NARROW 190.0f

static const tb_vec4 view_axis_colors[EDITOR_HANDLE_COUNT] = {{1.0f, 1.0f, 1.0f, 1.0f},
                                                              {0.93f, 0.32f, 0.30f, 1.0f},
                                                              {0.45f, 0.80f, 0.30f, 1.0f},
                                                              {0.30f, 0.55f, 0.98f, 1.0f}};
static const char *const view_axis_names[EDITOR_HANDLE_COUNT] = {"", "X", "Y", "Z"};

static float view_clamp(float value, float low, float high)
{
    if (value < low)
    {
        return low;
    }
    return value > high ? high : value;
}

static tb_vec3 view_axis(editor_handle handle)
{
    switch (handle)
    {
    case EDITOR_HANDLE_X:
        return TB_LITERAL(tb_vec3){1.0f, 0.0f, 0.0f};
    case EDITOR_HANDLE_Y:
        return TB_LITERAL(tb_vec3){0.0f, 1.0f, 0.0f};
    case EDITOR_HANDLE_Z:
        return TB_LITERAL(tb_vec3){0.0f, 0.0f, 1.0f};
    case EDITOR_HANDLE_NONE:
    case EDITOR_HANDLE_COUNT:
        break;
    }
    return TB_LITERAL(tb_vec3){0};
}

/* Place the camera by its turn, its slope and its distance from what it
 * looks at. */
void editor_place_camera(level_editor *editor)
{
    const float level = cosf(editor->pitch) * editor->distance;
    const tb_vec3 eye = {editor->target.x + sinf(editor->yaw) * level,
                         editor->target.y + sinf(editor->pitch) * editor->distance,
                         editor->target.z + cosf(editor->yaw) * level};

    (void)tb_camera_look_at(&editor->camera, eye, editor->target);
}

/* The ray the camera sees along at a point of the GUI over the surface. */
static tb_ray view_ray(const level_editor *editor, tb_vec2 position)
{
    const tb_widget surface = editor->widgets.surface;

    return tb_camera_ray(&editor->camera, tb_surface_aspect(surface), 0.0f,
                         tb_surface_point(surface, position));
}

/* Find the ground under the mouse. */
static void view_point(level_editor *editor, tb_vec2 position)
{
    editor->cursor_on =
        level_ray_terrain(&editor->world, view_ray(editor, position), &editor->cursor);
}

/* The actor the handles are on: the primary one, while the level is edited
 * with the select tool. */
static level_actor *view_handled(level_editor *editor)
{
    if (editor->world.playing || tb_var_get_int(editor->tool) != EDITOR_SELECT)
    {
        return NULL;
    }
    return level_find_actor(&editor->world, level_editor_primary(editor));
}

/* Where a handle's two ends are in the GUI; false when either is behind
 * the camera. */
static bool view_handle_ends(const level_editor *editor, const level_actor *actor,
                             editor_handle handle, tb_vec2 *from, tb_vec2 *to)
{
    const tb_vec3 center = level_actor_center(&editor->world, actor);
    const tb_vec3 tip = tb_vec3_add(
        center, tb_vec3_scale(view_axis(handle), editor->distance * VIEW_HANDLE_LENGTH));
    const tb_widget surface = editor->widgets.surface;

    return tb_surface_place(surface, &editor->camera, center, from) &&
           tb_surface_place(surface, &editor->camera, tip, to);
}

/* How far a point is from a line between two others. */
static float view_segment_distance(tb_vec2 point, tb_vec2 from, tb_vec2 to)
{
    const float across = to.x - from.x;
    const float down = to.y - from.y;
    const float squared = across * across + down * down;
    float along = 0.0f;

    if (squared > 0.0f)
    {
        along = ((point.x - from.x) * across + (point.y - from.y) * down) / squared;
        along = view_clamp(along, 0.0f, 1.0f);
    }
    return hypotf(point.x - (from.x + across * along), point.y - (from.y + down * along));
}

/* The handle under a point of the GUI: the nearest within reach. */
static editor_handle view_handle_at(level_editor *editor, tb_vec2 position)
{
    const level_actor *const actor = view_handled(editor);
    editor_handle nearest = EDITOR_HANDLE_NONE;
    float nearest_distance = VIEW_HANDLE_REACH;

    for (int handle = EDITOR_HANDLE_X; actor != NULL && handle < EDITOR_HANDLE_COUNT; handle++)
    {
        tb_vec2 from = {0};
        tb_vec2 to = {0};
        if (!view_handle_ends(editor, actor, (editor_handle)handle, &from, &to))
        {
            continue;
        }
        /* The half nearer its tip: the middle of the actor is the actor's. */
        const tb_vec2 middle = {(from.x + to.x) * 0.5f, (from.y + to.y) * 0.5f};
        const float distance = view_segment_distance(position, middle, to);
        if (distance <= nearest_distance)
        {
            nearest = (editor_handle)handle;
            nearest_distance = distance;
        }
    }
    return nearest;
}

/* ---------------------------------------------------------------------------
 * The mouse and what is dragged, in the scene.
 * ------------------------------------------------------------------------- */

static void view_on_press(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;
    level_world *const world = &editor->world;

    editor->mouse = event->position;
    view_point(editor, event->position);
    if (event->button == TB_MOUSE_BUTTON_RIGHT)
    {
        editor->orbiting = true;
        return;
    }
    if (event->button == TB_MOUSE_BUTTON_MIDDLE)
    {
        editor->panning = !world->playing;
        return;
    }
    if (event->button != TB_MOUSE_BUTTON_LEFT || world->playing)
    {
        return;
    }
    if (tb_var_get_int(editor->tool) == EDITOR_SCULPT)
    {
        editor->sculpting = true;
        level_edit_stroke_begin(&editor->edit);
        return;
    }
    const tb_ray ray = view_ray(editor, event->position);
    const editor_handle handle = view_handle_at(editor, event->position);
    const level_actor *const handled = view_handled(editor);
    if (handle != EDITOR_HANDLE_NONE && handled != NULL)
    {
        editor->before = *handled;
        editor->dragged = handle;
        if (!level_axis_along(ray, level_actor_center(world, handled), view_axis(handle),
                              &editor->grabbed))
        {
            editor->dragged = EDITOR_HANDLE_NONE;
        }
        return;
    }
    const level_actor *const actor = level_pick_actor(world, ray);
    if ((event->modifiers & TB_MODIFIER_CONTROL) != 0)
    {
        /* Control adds to what is chosen, or takes from it. */
        if (actor != NULL)
        {
            editor_select_toggle(editor, actor->id);
        }
        return;
    }
    editor_select_only(editor, actor != NULL ? actor->id : 0);
    editor->moving = actor != NULL;
    if (actor != NULL)
    {
        editor->before = *actor;
    }
}

static void view_on_release(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;

    if (event->button == TB_MOUSE_BUTTON_RIGHT)
    {
        editor->orbiting = false;
        return;
    }
    if (event->button == TB_MOUSE_BUTTON_MIDDLE)
    {
        editor->panning = false;
        return;
    }
    if (event->button != TB_MOUSE_BUTTON_LEFT)
    {
        return;
    }
    /* What the drag did is one step, recorded when it ends. */
    if (editor->sculpting)
    {
        (void)level_edit_stroke_end(&editor->edit, "Sculpt Terrain");
    }
    if (editor->dragged == EDITOR_HANDLE_Y)
    {
        (void)level_edit_changed(&editor->edit, "Lift", &editor->before);
    }
    else if (editor->dragged != EDITOR_HANDLE_NONE || editor->moving)
    {
        (void)level_edit_moved(&editor->edit, &editor->before);
    }
    editor->sculpting = false;
    editor->moving = false;
    editor->dragged = EDITOR_HANDLE_NONE;
}

/* Move the actor a handle is on to where the mouse has dragged it along
 * the handle's axis. */
static void view_drag_handle(level_editor *editor, tb_vec2 position)
{
    level_world *const world = &editor->world;
    level_actor *const actor = level_find_actor(world, editor->before.id);
    float along = 0.0f;

    if (actor == NULL ||
        !level_axis_along(view_ray(editor, position), level_actor_center(world, &editor->before),
                          view_axis(editor->dragged), &along))
    {
        return;
    }
    const float moved = along - editor->grabbed;
    if (editor->dragged == EDITOR_HANDLE_X)
    {
        level_move_actor(world, actor, editor->before.x + moved, editor->before.z);
    }
    else if (editor->dragged == EDITOR_HANDLE_Z)
    {
        level_move_actor(world, actor, editor->before.x, editor->before.z + moved);
    }
    else
    {
        actor->lift = view_clamp(editor->before.lift + moved, 0.0f, VIEW_HIGHEST_LIFT);
    }
}

static void view_on_motion(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;
    level_world *const world = &editor->world;
    const tb_vec2 moved = {event->position.x - editor->mouse.x,
                           event->position.y - editor->mouse.y};

    editor->mouse = event->position;
    if (editor->orbiting)
    {
        editor->yaw -= moved.x * VIEW_TURN;
        editor->pitch =
            view_clamp(editor->pitch + moved.y * VIEW_TURN, VIEW_FLATTEST, VIEW_STEEPEST);
    }
    if (editor->panning)
    {
        /* The ground moves with the mouse: farther for a camera farther off. */
        const float step = editor->distance * 0.0016f;
        const float edge = LEVEL_SIZE * 0.5f;
        editor->target.x -= (moved.x * cosf(editor->yaw) + moved.y * sinf(editor->yaw)) * step;
        editor->target.z -= (moved.y * cosf(editor->yaw) - moved.x * sinf(editor->yaw)) * step;
        editor->target.x = view_clamp(editor->target.x, -edge, edge);
        editor->target.z = view_clamp(editor->target.z, -edge, edge);
        editor->target.y = level_height_at(world, editor->target.x, editor->target.z);
    }
    editor_place_camera(editor);
    view_point(editor, event->position);
    if (editor->dragged != EDITOR_HANDLE_NONE)
    {
        view_drag_handle(editor, event->position);
        return;
    }
    if (editor->moving && editor->cursor_on)
    {
        level_actor *const actor = level_find_actor(world, editor->before.id);
        if (actor != NULL)
        {
            level_move_actor(world, actor, editor->cursor.x, editor->cursor.z);
        }
        return;
    }
    editor->hot = editor->orbiting || editor->panning ? EDITOR_HANDLE_NONE
                                                      : view_handle_at(editor, event->position);
}

static void view_on_wheel(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;

    editor->distance = view_clamp(editor->distance * (1.0f - event->wheel.y * VIEW_ZOOM),
                                  VIEW_NEAREST, VIEW_FARTHEST);
    tb_gui_accept_event(event);
}

static void view_on_leave(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;

    (void)event;
    editor->cursor_on = false;
    editor->dropping = false;
    editor->hot = EDITOR_HANDLE_NONE;
}

/* Something dragged is over the scene: the ground under it is marked. */
static void view_on_drag(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;

    view_point(editor, event->position);
    editor->dropping = true;
    tb_gui_accept_event(event);
}

/* An actor or a material is let go over the scene: the actor is added
 * where it lands, and the material colors the actor it lands on. */
static void view_on_drop(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;
    level_world *const world = &editor->world;
    const tb_gui_drag *const drag = event->drag;
    level_kind kind = LEVEL_CRATE;
    size_t asset = 0;

    editor->dropping = false;
    if (drag == NULL || world->playing)
    {
        return;
    }
    view_point(editor, event->position);
    if (tb_str_equal(drag->type, "actor") && drag->size == sizeof(kind))
    {
        memcpy(&kind, drag->data, sizeof(kind));
        if (editor->cursor_on)
        {
            editor_add(editor, kind, editor->cursor.x, editor->cursor.z);
        }
        tb_gui_accept_event(event);
    }
    else if (tb_str_equal(drag->type, "material") && drag->size == sizeof(asset))
    {
        const level_actor *const actor = level_pick_actor(world, view_ray(editor, event->position));
        memcpy(&asset, drag->data, sizeof(asset));
        if (actor != NULL)
        {
            editor_select_only(editor, actor->id);
            editor_paint_selection(editor, asset);
        }
        else
        {
            level_editor_say(editor, LEVEL_LOG_WARNING, "Drop a material on an actor.");
        }
        tb_gui_accept_event(event);
    }
    editor->cursor_on = false;
}

void editor_viewport_tick(level_editor *editor, float seconds)
{
    if (!editor->sculpting || !editor->cursor_on || editor->world.playing)
    {
        return;
    }
    level_sculpt(&editor->world, editor->cursor.x, editor->cursor.z,
                 (float)tb_var_get_float(editor->radius), (float)tb_var_get_float(editor->strength),
                 (level_brush)tb_var_get_int(editor->brush), seconds);
}

/* ---------------------------------------------------------------------------
 * What is painted over the scene.
 * ------------------------------------------------------------------------- */

/* A ring around an actor: the circle its bounds make as the camera sees
 * them. */
static void view_paint_outline(const level_editor *editor, tb_gui_paint *paint,
                               const level_actor *actor, float thickness, tb_vec4 color)
{
    const tb_widget surface = editor->widgets.surface;
    const tb_vec3 center = level_actor_center(&editor->world, actor);
    /* A point of its bounds to the camera's right: as far from its middle
     * on the display as its outline is. */
    const tb_vec3 right = {cosf(editor->yaw), 0.0f, -sinf(editor->yaw)};
    const tb_vec3 edge = tb_vec3_add(center, tb_vec3_scale(right, level_actor_radius(actor)));
    tb_vec2 points[VIEW_OUTLINE_SEGMENTS + 1] = TB_ZERO;
    tb_vec2 middle = {0};
    tb_vec2 rim = {0};

    if (!tb_surface_place(surface, &editor->camera, center, &middle) ||
        !tb_surface_place(surface, &editor->camera, edge, &rim))
    {
        return;
    }
    const float radius = hypotf(rim.x - middle.x, rim.y - middle.y) + 3.0f;
    for (int segment = 0; segment <= VIEW_OUTLINE_SEGMENTS; segment++)
    {
        const float angle = 2.0f * TB_PI * (float)segment / (float)VIEW_OUTLINE_SEGMENTS;
        points[segment] =
            TB_LITERAL(tb_vec2){middle.x + cosf(angle) * radius, middle.y + sinf(angle) * radius};
    }
    tb_gui_paint_polyline(paint, points, VIEW_OUTLINE_SEGMENTS + 1, thickness, color);
}

static void view_paint_handles(const level_editor *editor, tb_gui_paint *paint,
                               const level_actor *actor)
{
    for (int handle = EDITOR_HANDLE_X; handle < EDITOR_HANDLE_COUNT; handle++)
    {
        const bool held = editor->dragged == (editor_handle)handle;
        const bool hot =
            held || (editor->dragged == EDITOR_HANDLE_NONE && editor->hot == (editor_handle)handle);
        const tb_vec4 color = view_axis_colors[handle];
        tb_vec2 from = {0};
        tb_vec2 to = {0};
        if (!view_handle_ends(editor, actor, (editor_handle)handle, &from, &to))
        {
            continue;
        }
        tb_gui_paint_line(paint, from, to, hot ? 4.0f : 2.5f, color);
        tb_gui_paint_circle(paint, to, hot ? VIEW_HANDLE_TIP + 2.0f : VIEW_HANDLE_TIP, color);
        tb_gui_paint_text(
            paint,
            TB_TEMPORARY(tb_gui_text_block, .text = tb_text_from_cstr(view_axis_names[handle]),
                         .anchor = TB_GUI_ANCHOR_W),
            TB_LITERAL(tb_canvas_rect){to.x + VIEW_HANDLE_TIP + 4.0f, to.y - 10.0f, 24.0f, 20.0f},
            color);
    }
}

/* A line of figures in the scene's bottom left: what a debug overlay says. */
static void view_paint_figures(level_editor *editor, tb_widget surface, tb_gui_paint *paint)
{
    const tb_canvas_rect rect = tb_gui_paint_rect(paint);
    const size_t last = (editor->sample_at + EDITOR_SAMPLES - 1u) % EDITOR_SAMPLES;
    const float frame = editor->sample_count > 0 ? editor->frame_ms[last] : 0.0f;
    char text[EDITOR_TEXT] = {0};

    if (editor->cursor_on)
    {
        (void)tb_fmt_buffer(text, sizeof(text), "%.1f ms   camera %.1f m   ground %.1f, %.1f",
                            (double)frame, (double)editor->distance, (double)editor->cursor.x,
                            (double)editor->cursor.z);
    }
    else
    {
        (void)tb_fmt_buffer(text, sizeof(text), "%.1f ms   camera %.1f m", (double)frame,
                            (double)editor->distance);
    }
    /* A plate of one size, whatever the figures: wide enough for them all. */
    const tb_gui_text_block block = {.text = tb_text_from_cstr(text), .anchor = TB_GUI_ANCHOR_W};
    const tb_canvas_rect plate = {
        rect.x + EDITOR_GAP, rect.y + rect.height - VIEW_FIGURES_HEIGHT - EDITOR_GAP,
        editor->cursor_on ? VIEW_FIGURES_WIDE : VIEW_FIGURES_NARROW, VIEW_FIGURES_HEIGHT};
    (void)surface;
    if (plate.width > rect.width || plate.height > rect.height)
    {
        return;
    }
    tb_gui_paint_fill(paint, plate, 6.0f, TB_LITERAL(tb_vec4){0.0f, 0.0f, 0.0f, 0.45f});
    tb_gui_paint_text(
        paint, &block,
        TB_LITERAL(tb_canvas_rect){plate.x + 10.0f, plate.y, plate.width - 20.0f, plate.height},
        TB_LITERAL(tb_vec4){1.0f, 1.0f, 1.0f, 0.92f});
}

static void view_paint(tb_widget surface, tb_gui_paint *paint, void *user)
{
    level_editor *const editor = (level_editor *)user;
    const level_world *const world = &editor->world;
    const tb_vec4 accent = editor_color(editor, TB_UI_COLOR_ACCENT);
    const uint32_t primary = level_editor_primary(editor);
    const size_t first = editor->selected_count > VIEW_MOST_OUTLINES
                             ? editor->selected_count - VIEW_MOST_OUTLINES
                             : 0;

    view_paint_figures(editor, surface, paint);
    if (world->playing)
    {
        return;
    }
    for (size_t index = first; index < editor->selected_count; index++)
    {
        const level_actor *const actor = level_find_actor_const(world, editor->selected[index]);
        if (actor != NULL && level_actor_shown(world, actor))
        {
            view_paint_outline(editor, paint, actor, actor->id == primary ? 2.5f : 1.5f, accent);
        }
    }
    const level_actor *const handled = view_handled(editor);
    if (handled != NULL)
    {
        view_paint_handles(editor, paint, handled);
    }
}

/* ---------------------------------------------------------------------------
 * The gizmo: the world's axes as the camera sees them, in a corner of the
 * scene. A click on an axis looks along it.
 * ------------------------------------------------------------------------- */

/* Where an axis' ball is in the gizmo, and how near the camera. */
static tb_vec2 view_gizmo_end(const level_editor *editor, tb_canvas_rect rect, editor_handle handle,
                              float *depth)
{
    const tb_vec3 seen =
        tb_mat4_transform_direction(tb_camera_view(&editor->camera), view_axis(handle));
    const float reach = rect.width * 0.5f - VIEW_GIZMO_BALL - 2.0f;

    *depth = seen.z;
    return TB_LITERAL(tb_vec2){rect.x + rect.width * 0.5f + seen.x * reach,
                               rect.y + rect.height * 0.5f - seen.y * reach};
}

static void view_gizmo_paint(tb_widget widget, tb_gui_paint *paint, void *user)
{
    const level_editor *const editor = (const level_editor *)user;
    const tb_canvas_rect rect = tb_gui_paint_rect(paint);
    const tb_vec2 middle = {rect.x + rect.width * 0.5f, rect.y + rect.height * 0.5f};
    editor_handle order[] = {EDITOR_HANDLE_X, EDITOR_HANDLE_Y, EDITOR_HANDLE_Z};
    float depths[EDITOR_COUNT_OF(order)] = {0};
    tb_vec2 ends[EDITOR_COUNT_OF(order)] = TB_ZERO;

    (void)widget;
    tb_gui_paint_circle(paint, middle, rect.width * 0.5f,
                        TB_LITERAL(tb_vec4){0.0f, 0.0f, 0.0f, 0.32f});
    for (size_t index = 0; index < EDITOR_COUNT_OF(order); index++)
    {
        ends[index] = view_gizmo_end(editor, rect, order[index], &depths[index]);
    }
    /* The farthest first, so that the nearest is drawn over the others. */
    for (size_t pass = 0; pass + 1 < EDITOR_COUNT_OF(order); pass++)
    {
        for (size_t index = 0; index + 1 < EDITOR_COUNT_OF(order) - pass; index++)
        {
            if (depths[index] > depths[index + 1])
            {
                const editor_handle handle = order[index];
                const float depth = depths[index];
                const tb_vec2 end = ends[index];
                order[index] = order[index + 1];
                depths[index] = depths[index + 1];
                ends[index] = ends[index + 1];
                order[index + 1] = handle;
                depths[index + 1] = depth;
                ends[index + 1] = end;
            }
        }
    }
    for (size_t index = 0; index < EDITOR_COUNT_OF(order); index++)
    {
        const tb_vec4 color = view_axis_colors[order[index]];
        tb_gui_paint_line(paint, middle, ends[index], 2.5f, color);
        tb_gui_paint_circle(paint, ends[index], VIEW_GIZMO_BALL, color);
        tb_gui_paint_text(paint,
                          TB_TEMPORARY(tb_gui_text_block,
                                       .text = tb_text_from_cstr(view_axis_names[order[index]]),
                                       .anchor = TB_GUI_ANCHOR_CENTER),
                          TB_LITERAL(tb_canvas_rect){
                              ends[index].x - VIEW_GIZMO_BALL, ends[index].y - VIEW_GIZMO_BALL,
                              2.0f * VIEW_GIZMO_BALL, 2.0f * VIEW_GIZMO_BALL},
                          TB_LITERAL(tb_vec4){0.05f, 0.05f, 0.07f, 1.0f});
    }
}

/* A click on an axis' ball looks along that axis; anywhere else in the
 * gizmo, at the whole level. */
static void view_gizmo_click(const tb_gui_event *event, void *user)
{
    level_editor *const editor = (level_editor *)user;
    const tb_canvas_rect rect = tb_widget_rect(event->widget);

    for (int handle = EDITOR_HANDLE_X; handle < EDITOR_HANDLE_COUNT; handle++)
    {
        float depth = 0.0f;
        const tb_vec2 end = view_gizmo_end(editor, rect, (editor_handle)handle, &depth);
        if (hypotf(event->position.x - end.x, event->position.y - end.y) > VIEW_GIZMO_BALL + 2.0f)
        {
            continue;
        }
        if (handle == EDITOR_HANDLE_Y)
        {
            editor->pitch = VIEW_STEEPEST;
        }
        else
        {
            editor->yaw = handle == EDITOR_HANDLE_X ? TB_PI * 0.5f : 0.0f;
            editor->pitch = 0.45f;
        }
        editor_place_camera(editor);
        return;
    }
    editor_frame_level(editor);
}

tb_widget editor_build_viewport(level_editor *editor, tb_widget parent)
{
    const tb_widget surface =
        tb_surface(parent, TB_TEMPORARY(tb_surface_desc, .draw = view_paint, .user = editor));
    /* Over the scene: the gizmo in its top right corner, and nothing in
     * the rest of the overlay, where the mouse is the scene's. */
    const tb_widget overlay = tb_surface_overlay(surface);
    const tb_widget gizmo = tb_canvas_widget(
        overlay, TB_TEMPORARY(tb_canvas_widget_desc, .width = VIEW_GIZMO_SIZE,
                              .height = VIEW_GIZMO_SIZE, .draw = view_gizmo_paint, .user = editor));

    editor->widgets.surface = surface;
    editor->widgets.gizmo = gizmo;
    /* What draws itself says what it is. */
    (void)tb_widget_set_accessible_name(surface, "Scene");
    (void)tb_widget_set_accessible_name(gizmo, "View gizmo");
    (void)tb_tooltip(gizmo,
                     TB_TEMPORARY(tb_tooltip_desc, .text = "Click an axis to look along it"));
    (void)tb_grid(gizmo,
                  TB_TEMPORARY(tb_grid_options, .column = 1, .sticky = TB_STICKY_N | TB_STICKY_E));
    (void)tb_grid_column_configure(overlay, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_row_configure(overlay, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_bind(gizmo, TB_GUI_EVENT_CLICK, view_gizmo_click, editor);
    (void)tb_bind(surface, TB_GUI_EVENT_PRESS, view_on_press, editor);
    (void)tb_bind(surface, TB_GUI_EVENT_RELEASE, view_on_release, editor);
    (void)tb_bind(surface, TB_GUI_EVENT_MOTION, view_on_motion, editor);
    (void)tb_bind(surface, TB_GUI_EVENT_WHEEL, view_on_wheel, editor);
    (void)tb_bind(surface, TB_GUI_EVENT_LEAVE, view_on_leave, editor);
    (void)tb_bind(surface, TB_GUI_EVENT_DRAG_MOTION, view_on_drag, editor);
    (void)tb_bind(surface, TB_GUI_EVENT_DRAG_LEAVE, view_on_leave, editor);
    (void)tb_bind(surface, TB_GUI_EVENT_DROP, view_on_drop, editor);
    return surface;
}
