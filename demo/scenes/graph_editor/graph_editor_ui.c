/* A node graph editor's window: see graph_editor_ui.h. Everything here is
 * the GUI's side: what is painted and what the mouse and the keys do. The
 * graph and its rules are graph_model.c's. */
#include "graph_editor_ui.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/window.h"

#include <math.h>
#include <string.h>

/* The zoom the wheel comes to at each end, and what a notch multiplies by. */
#define EDITOR_LEAST_ZOOM 0.05f
#define EDITOR_MOST_ZOOM 3.0f
#define EDITOR_ZOOM_STEP 1.15f
/* Below this zoom a node is its shape alone: its text could not be read. */
#define EDITOR_DETAIL_ZOOM 0.35f
/* The grid behind the graph: a line every so many of the graph's units,
 * and no nearer to one another on the display than so many of the GUI's. */
#define EDITOR_GRID 32.0f
#define EDITOR_GRID_LEAST 14.0f
/* The room left around the graph when all of it is framed. */
#define EDITOR_FRAME_MARGIN 48.0f

/* ---------------------------------------------------------------------------
 * Colors, by the GUI's appearance.
 * ------------------------------------------------------------------------- */

typedef struct editor_colors
{
    tb_vec4 back;
    tb_vec4 grid;
    tb_vec4 body;
    tb_vec4 border;
    tb_vec4 text;
    tb_vec4 faint;
    tb_vec4 accent;
    tb_vec4 link;
    tb_vec4 group;
    tb_vec4 band;
    tb_vec4 headings[GRAPH_KIND_COUNT];
} editor_colors;

static const editor_colors editor_dark = {.back = {0.105f, 0.11f, 0.125f, 1.0f},
                                          .grid = {1.0f, 1.0f, 1.0f, 0.045f},
                                          .body = {0.17f, 0.18f, 0.20f, 1.0f},
                                          .border = {0.30f, 0.32f, 0.36f, 1.0f},
                                          .text = {0.93f, 0.94f, 0.96f, 1.0f},
                                          .faint = {0.64f, 0.67f, 0.72f, 1.0f},
                                          .accent = {0.25f, 0.56f, 0.98f, 1.0f},
                                          .link = {0.62f, 0.68f, 0.78f, 1.0f},
                                          .group = {0.30f, 0.42f, 0.62f, 0.16f},
                                          .band = {0.25f, 0.56f, 0.98f, 0.18f},
                                          .headings = {{0.22f, 0.40f, 0.30f, 1.0f},
                                                       {0.24f, 0.34f, 0.52f, 1.0f},
                                                       {0.40f, 0.30f, 0.52f, 1.0f},
                                                       {0.48f, 0.36f, 0.22f, 1.0f},
                                                       {0.52f, 0.26f, 0.28f, 1.0f}}};

static const editor_colors editor_light = {.back = {0.95f, 0.955f, 0.965f, 1.0f},
                                           .grid = {0.0f, 0.0f, 0.0f, 0.055f},
                                           .body = {1.0f, 1.0f, 1.0f, 1.0f},
                                           .border = {0.76f, 0.78f, 0.82f, 1.0f},
                                           .text = {0.11f, 0.12f, 0.14f, 1.0f},
                                           .faint = {0.40f, 0.43f, 0.48f, 1.0f},
                                           .accent = {0.0f, 0.44f, 0.92f, 1.0f},
                                           .link = {0.38f, 0.43f, 0.52f, 1.0f},
                                           .group = {0.30f, 0.50f, 0.85f, 0.10f},
                                           .band = {0.0f, 0.44f, 0.92f, 0.14f},
                                           .headings = {{0.72f, 0.88f, 0.78f, 1.0f},
                                                        {0.74f, 0.83f, 0.96f, 1.0f},
                                                        {0.86f, 0.78f, 0.96f, 1.0f},
                                                        {0.96f, 0.86f, 0.72f, 1.0f},
                                                        {0.97f, 0.78f, 0.78f, 1.0f}}};

/* ---------------------------------------------------------------------------
 * What the window says.
 * ------------------------------------------------------------------------- */

static void editor_say(graph_editor *editor, const char *message)
{
    (void)tb_widget_set_text(editor->message, message);
}

/* The inspector's fields, told apart by their `offset`. */
enum
{
    EDITOR_FIELD_TITLE,
    EDITOR_FIELD_KIND,
    EDITOR_FIELD_NUMBER,
    EDITOR_FIELD_VALUE
};

static const tb_data_member editor_fields[] = {
    {.name = "title", .label = "Title", .kind = TB_DATA_KIND_STRING, .offset = EDITOR_FIELD_TITLE},
    {.name = "kind",
     .label = "Kind",
     .kind = TB_DATA_KIND_STRING,
     .read_only = true,
     .offset = EDITOR_FIELD_KIND},
    {.name = "number",
     .label = "Number",
     .kind = TB_DATA_KIND_FLOAT,
     .minimum = -1000000.0,
     .maximum = 1000000.0,
     .step = 1.0,
     .doc = "What a Number node holds.",
     .offset = EDITOR_FIELD_NUMBER},
    {.name = "value",
     .label = "Value",
     .kind = TB_DATA_KIND_STRING,
     .read_only = true,
     .doc = "What the node comes to, from its inputs.",
     .offset = EDITOR_FIELD_VALUE},
};

static bool editor_field_get(void *object, const tb_data_member *field, tb_data_value *value)
{
    graph_editor *const editor = (graph_editor *)object;
    const graph_node *const node = graph_find(&editor->graph, editor->shown);

    if (node == NULL)
    {
        return false;
    }
    switch (field->offset)
    {
    case EDITOR_FIELD_TITLE:
        (void)tb_fmt_buffer(value->text, sizeof(value->text), "%s", node->title);
        return true;
    case EDITOR_FIELD_KIND:
        (void)tb_fmt_buffer(value->text, sizeof(value->text), "%s", graph_kind_name(node->kind));
        return true;
    case EDITOR_FIELD_NUMBER:
        value->number = (double)node->number;
        /* Only a Number holds one: the row of any other is disabled. */
        return node->kind == GRAPH_NUMBER;
    case EDITOR_FIELD_VALUE:
        graph_evaluate(&editor->graph);
        if (node->valued)
        {
            (void)tb_fmt_buffer(value->text, sizeof(value->text), "%g", (double)node->value);
        }
        else
        {
            (void)tb_fmt_buffer(value->text, sizeof(value->text), "an input is not joined");
        }
        return true;
    default:
        return false;
    }
}

static bool editor_field_set(void *object, const tb_data_member *field, const tb_data_value *value)
{
    graph_editor *const editor = (graph_editor *)object;
    graph_node *const node = graph_find(&editor->graph, editor->shown);

    if (node == NULL)
    {
        return false;
    }
    if (field->offset == EDITOR_FIELD_TITLE)
    {
        const size_t length = tb_str_length(value->text);

        if (length == 0 || length >= sizeof(node->title))
        {
            return false;
        }
        memcpy(node->title, value->text, length + 1);
        return true;
    }
    if (field->offset == EDITOR_FIELD_NUMBER && node->kind == GRAPH_NUMBER)
    {
        node->number = (float)value->number;
        editor->graph.stale = true;
        return true;
    }
    return false;
}

/* The graph or its selection changed: show the one node selected in the
 * inspector, work the values out again, and count. */
static void editor_changed(graph_editor *editor)
{
    const uint32_t one = graph_selected_one(&editor->graph);
    char text[128] = {0};

    graph_evaluate(&editor->graph);
    if (one != editor->shown)
    {
        const tb_inspector_source source = {.fields = editor_fields,
                                            .count =
                                                sizeof(editor_fields) / sizeof(editor_fields[0]),
                                            .get = editor_field_get,
                                            .set = editor_field_set,
                                            .object = editor};

        editor->shown = one;
        (void)tb_inspector_show(editor->inspector, one != 0 ? &source : NULL);
    }
    else
    {
        tb_inspector_refresh(editor->inspector);
    }
    (void)tb_fmt_buffer(text, sizeof(text), "%zu nodes, %zu links, %zu groups, %zu selected, %d%%",
                        editor->graph.count, graph_link_count(&editor->graph),
                        editor->graph.group_count, graph_selected_count(&editor->graph),
                        (int)lroundf(editor->view.zoom * 100.0f));
    (void)tb_widget_set_text(editor->status, text);
}

/* ---------------------------------------------------------------------------
 * What its tool bar, its menu and its keys do.
 * ------------------------------------------------------------------------- */

tb_vec2 graph_editor_place(const graph_editor *editor, tb_vec2 point)
{
    return tb_paint_view_place(&editor->view, tb_widget_rect(editor->canvas), point);
}

/* A point of the GUI, in the graph. */
static tb_vec2 editor_point(const graph_editor *editor, tb_vec2 position)
{
    return tb_paint_view_point(&editor->view, tb_widget_rect(editor->canvas), position);
}

/* The middle of what the canvas shows, in the graph. */
static tb_vec2 editor_middle(const graph_editor *editor)
{
    const tb_canvas_rect rect = tb_widget_rect(editor->canvas);

    return editor_point(
        editor, TB_LITERAL(tb_vec2){rect.x + rect.width * 0.5f, rect.y + rect.height * 0.5f});
}

uint32_t graph_editor_add(graph_editor *editor, graph_kind kind, tb_vec2 at)
{
    const uint32_t id = graph_add(&editor->graph, kind, at);

    graph_select_only(&editor->graph, id);
    editor_changed(editor);
    return id;
}

size_t graph_editor_delete(graph_editor *editor)
{
    const size_t removed = graph_remove_selected(&editor->graph);
    char text[64] = {0};

    (void)tb_fmt_buffer(text, sizeof(text), "Deleted %zu nodes.", removed);
    editor_say(editor, removed > 0 ? text : "Nothing is selected.");
    editor_changed(editor);
    return removed;
}

size_t graph_editor_copy(graph_editor *editor)
{
    const size_t copied = graph_copy(&editor->graph);
    char text[64] = {0};

    (void)tb_fmt_buffer(text, sizeof(text), "Copied %zu nodes.", copied);
    editor_say(editor, copied > 0 ? text : "Nothing is selected.");
    return copied;
}

size_t graph_editor_paste(graph_editor *editor, const tb_vec2 *at)
{
    const tb_vec2 place = at != NULL ? *at : graph_paste_place(&editor->graph);
    const size_t pasted = graph_paste(&editor->graph, place);
    char text[64] = {0};

    (void)tb_fmt_buffer(text, sizeof(text), "Pasted %zu nodes.", pasted);
    editor_say(editor, pasted > 0 ? text : "Nothing was copied.");
    editor_changed(editor);
    return pasted;
}

uint32_t graph_editor_group(graph_editor *editor)
{
    char title[GRAPH_TITLE_SIZE] = {0};

    (void)tb_fmt_buffer(title, sizeof(title), "Group %zu", editor->graph.group_count + 1);
    const uint32_t group = graph_group_selected(&editor->graph, title);
    editor_say(editor,
               group != 0 ? "Grouped. Drag its heading to move it." : "Nothing is selected.");
    editor_changed(editor);
    return group;
}

size_t graph_editor_ungroup(graph_editor *editor)
{
    const size_t taken = graph_ungroup_selected(&editor->graph);

    editor_say(editor,
               taken > 0 ? "Taken out of their groups." : "Nothing selected is in a group.");
    editor_changed(editor);
    return taken;
}

void graph_editor_frame_all(graph_editor *editor)
{
    const tb_canvas_rect rect = tb_widget_rect(editor->canvas);
    const tb_canvas_rect bounds = graph_bounds(&editor->graph);
    const float wide = bounds.width + EDITOR_FRAME_MARGIN * 2.0f;
    const float tall = bounds.height + EDITOR_FRAME_MARGIN * 2.0f;
    float zoom = 1.0f;

    if (rect.width > 0.0f && rect.height > 0.0f)
    {
        const float across = rect.width / wide;
        const float down = rect.height / tall;

        zoom = across < down ? across : down;
    }
    zoom = zoom > 1.0f ? 1.0f : zoom;
    zoom = zoom < EDITOR_LEAST_ZOOM ? EDITOR_LEAST_ZOOM : zoom;
    editor->view.zoom = zoom;
    /* The graph's middle at the canvas's. */
    editor->view.origin =
        TB_LITERAL(tb_vec2){bounds.x + bounds.width * 0.5f - rect.width * 0.5f / zoom,
                            bounds.y + bounds.height * 0.5f - rect.height * 0.5f / zoom};
    editor_changed(editor);
}

/* ---------------------------------------------------------------------------
 * Painting: only what the view shows.
 * ------------------------------------------------------------------------- */

static bool editor_rects_touch(tb_canvas_rect a, tb_canvas_rect b)
{
    return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height &&
           b.y < a.y + a.height;
}

/* A line of the GUI's own width, whatever the zoom. */
static float editor_hairline(const graph_editor *editor)
{
    return 1.0f / editor->view.zoom;
}

static void editor_paint_grid(const graph_editor *editor, tb_gui_paint *paint,
                              const editor_colors *colors, tb_canvas_rect bounds)
{
    float step = EDITOR_GRID;

    while (step * editor->view.zoom < EDITOR_GRID_LEAST)
    {
        step *= 4.0f;
    }
    for (float x = floorf(bounds.x / step) * step; x < bounds.x + bounds.width; x += step)
    {
        tb_gui_paint_line(paint, TB_LITERAL(tb_vec2){x, bounds.y},
                          TB_LITERAL(tb_vec2){x, bounds.y + bounds.height}, editor_hairline(editor),
                          colors->grid);
    }
    for (float y = floorf(bounds.y / step) * step; y < bounds.y + bounds.height; y += step)
    {
        tb_gui_paint_line(paint, TB_LITERAL(tb_vec2){bounds.x, y},
                          TB_LITERAL(tb_vec2){bounds.x + bounds.width, y}, editor_hairline(editor),
                          colors->grid);
    }
}

static void editor_paint_groups(const graph_editor *editor, tb_gui_paint *paint,
                                const editor_colors *colors, tb_canvas_rect bounds)
{
    for (size_t index = 0; index < editor->graph.group_count; index++)
    {
        const graph_group *const group = &editor->graph.groups[index];
        tb_canvas_rect rect = {0};

        if (!graph_group_rect(&editor->graph, group->id, &rect) ||
            !editor_rects_touch(rect, bounds))
        {
            continue;
        }
        tb_gui_paint_fill(paint, rect, 10.0f, colors->group);
        tb_gui_paint_outline(paint, rect, 10.0f, editor_hairline(editor), colors->border);
        tb_gui_paint_text(paint,
                          TB_TEMPORARY(tb_gui_text_block, .text = tb_text_from_cstr(group->title),
                                       .anchor = TB_GUI_ANCHOR_W),
                          TB_LITERAL(tb_canvas_rect){rect.x + 12.0f, rect.y, rect.width - 24.0f,
                                                     GRAPH_GROUP_HEADING},
                          colors->faint);
    }
}

/* A link as a curve that leaves an output going right and enters an input
 * coming from the left. */
static void editor_paint_link(tb_gui_paint *paint, tb_vec2 from, tb_vec2 to, float thickness,
                              tb_vec4 color)
{
    const float across = fabsf(to.x - from.x) * 0.5f;
    const float pull = across > 48.0f ? across : 48.0f;

    tb_gui_paint_curve(paint, from, TB_LITERAL(tb_vec2){from.x + pull, from.y},
                       TB_LITERAL(tb_vec2){to.x - pull, to.y}, to, thickness, color);
}

static size_t editor_paint_links(const graph_editor *editor, tb_gui_paint *paint,
                                 const editor_colors *colors, tb_canvas_rect bounds)
{
    size_t painted = 0;

    for (size_t index = 0; index < editor->graph.count; index++)
    {
        const graph_node *const node = &editor->graph.nodes[index];

        for (size_t input = 0; input < graph_kind_inputs(node->kind); input++)
        {
            const graph_node *const source = graph_find(&editor->graph, node->inputs[input]);

            if (source == NULL)
            {
                continue;
            }
            const tb_vec2 from = graph_output_place(source);
            const tb_vec2 to = graph_input_place(node, input);
            const float pull =
                fabsf(to.x - from.x) * 0.5f > 48.0f ? fabsf(to.x - from.x) * 0.5f : 48.0f;
            const float left = (from.x < to.x ? from.x : to.x) - pull;
            const float top = from.y < to.y ? from.y : to.y;
            const tb_canvas_rect box = {left, top - 2.0f, fabsf(to.x - from.x) + pull * 2.0f,
                                        fabsf(to.y - from.y) + 4.0f};

            if (!editor_rects_touch(box, bounds))
            {
                continue;
            }
            editor_paint_link(paint, from, to, 2.0f,
                              source->selected || node->selected ? colors->accent : colors->link);
            painted++;
        }
    }
    return painted;
}

static void editor_paint_port(tb_gui_paint *paint, const editor_colors *colors, tb_vec2 at,
                              bool joined)
{
    tb_gui_paint_circle(paint, at, 5.0f, joined ? colors->accent : colors->border);
    if (!joined)
    {
        tb_gui_paint_circle(paint, at, 3.0f, colors->body);
    }
}

static void editor_paint_node(const graph_editor *editor, tb_gui_paint *paint,
                              const editor_colors *colors, const graph_node *node, bool detailed)
{
    const tb_canvas_rect rect = graph_node_rect(node);
    const tb_vec4 heading = colors->headings[node->kind];
    char value[32] = {0};

    tb_gui_paint_fill(paint, rect, 7.0f, colors->body);
    /* The heading: a band with the node's corners above and square below. */
    tb_gui_paint_fill(paint,
                      TB_LITERAL(tb_canvas_rect){rect.x, rect.y, rect.width, GRAPH_NODE_HEADING},
                      7.0f, heading);
    tb_gui_paint_fill(paint,
                      TB_LITERAL(tb_canvas_rect){rect.x, rect.y + GRAPH_NODE_HEADING * 0.5f,
                                                 rect.width, GRAPH_NODE_HEADING * 0.5f},
                      0.0f, heading);
    tb_gui_paint_outline(paint, rect, 7.0f, node->selected ? 2.0f : editor_hairline(editor),
                         node->selected ? colors->accent : colors->border);
    if (!detailed)
    {
        return;
    }
    tb_gui_paint_text(
        paint,
        TB_TEMPORARY(tb_gui_text_block, .text = tb_text_from_cstr(node->title),
                     .anchor = TB_GUI_ANCHOR_W),
        TB_LITERAL(tb_canvas_rect){rect.x + 10.0f, rect.y, rect.width - 20.0f, GRAPH_NODE_HEADING},
        colors->text);
    if (node->valued)
    {
        (void)tb_fmt_buffer(value, sizeof(value), "%g", (double)node->value);
    }
    tb_gui_paint_text(paint,
                      TB_TEMPORARY(tb_gui_text_block,
                                   .text = tb_text_from_cstr(node->valued ? value : "?"),
                                   .anchor = TB_GUI_ANCHOR_E),
                      TB_LITERAL(tb_canvas_rect){rect.x + 14.0f, rect.y + GRAPH_NODE_HEADING,
                                                 rect.width - 28.0f, GRAPH_NODE_ROW},
                      node->valued ? colors->text : colors->faint);
    for (size_t input = 0; input < graph_kind_inputs(node->kind); input++)
    {
        editor_paint_port(paint, colors, graph_input_place(node, input), node->inputs[input] != 0);
    }
    if (graph_kind_has_output(node->kind))
    {
        editor_paint_port(paint, colors, graph_output_place(node), node->feeds);
    }
}

/* The rectangle between two points, whichever way it was dragged. */
static tb_canvas_rect editor_band(tb_vec2 from, tb_vec2 to)
{
    return TB_LITERAL(tb_canvas_rect){from.x < to.x ? from.x : to.x, from.y < to.y ? from.y : to.y,
                                      fabsf(to.x - from.x), fabsf(to.y - from.y)};
}

static void editor_draw(tb_widget widget, tb_gui_paint *paint, void *user)
{
    graph_editor *const editor = (graph_editor *)user;
    const editor_colors *const colors =
        tb_gui_appearance_of(editor->gui) == TB_GUI_APPEARANCE_DARK ? &editor_dark : &editor_light;
    const bool detailed = editor->view.zoom >= EDITOR_DETAIL_ZOOM;
    size_t painted = 0;

    (void)widget;
    tb_gui_paint_fill(paint, tb_gui_paint_rect(paint), 0.0f, colors->back);
    tb_gui_paint_set_view(paint, &editor->view);
    const tb_canvas_rect bounds = tb_gui_paint_view_bounds(paint);
    editor_paint_grid(editor, paint, colors, bounds);
    editor_paint_groups(editor, paint, colors, bounds);
    editor->painted_links = editor_paint_links(editor, paint, colors, bounds);
    for (size_t index = 0; index < editor->graph.count; index++)
    {
        const graph_node *const node = &editor->graph.nodes[index];

        if (editor_rects_touch(graph_node_rect(node), bounds))
        {
            editor_paint_node(editor, paint, colors, node, detailed);
            painted++;
        }
    }
    editor->painted_nodes = painted;
    if (editor->drag == GRAPH_DRAG_LINK)
    {
        const graph_node *const source = graph_find(&editor->graph, editor->link_from);

        if (source != NULL)
        {
            editor_paint_link(paint, graph_output_place(source), editor->drag_at, 2.0f,
                              colors->accent);
        }
    }
    if (editor->drag == GRAPH_DRAG_BAND)
    {
        const tb_canvas_rect band = editor_band(editor->band_from, editor->drag_at);

        tb_gui_paint_fill(paint, band, 0.0f, colors->band);
        tb_gui_paint_outline(paint, band, 0.0f, editor_hairline(editor), colors->accent);
    }
    tb_gui_paint_set_view(paint, NULL);
}

/* ---------------------------------------------------------------------------
 * The mouse.
 * ------------------------------------------------------------------------- */

/* The left button went down at a point of the graph: on a port a link is
 * dragged, on a node or a group's heading the selection, and on nothing a
 * band. */
static void editor_press_left(graph_editor *editor, tb_vec2 point, uint32_t modifiers)
{
    const bool adds = (modifiers & (TB_MODIFIER_SHIFT | TB_MODIFIER_CONTROL)) != 0;
    uint32_t joined = 0;
    size_t input = 0;

    editor->drag_at = point;
    if (graph_input_at(&editor->graph, point, &joined, &input))
    {
        /* A joined input lets go of its link, which is dragged again. */
        const uint32_t source = graph_disconnect(&editor->graph, joined, input);

        if (source != 0)
        {
            editor->drag = GRAPH_DRAG_LINK;
            editor->link_from = source;
        }
        return;
    }
    const uint32_t output = graph_output_at(&editor->graph, point);
    if (output != 0)
    {
        editor->drag = GRAPH_DRAG_LINK;
        editor->link_from = output;
        return;
    }
    const uint32_t node = graph_node_at(&editor->graph, point);
    if (node != 0)
    {
        const bool selected = graph_find(&editor->graph, node)->selected;

        if ((modifiers & TB_MODIFIER_CONTROL) != 0)
        {
            graph_select(&editor->graph, node, !selected);
            return;
        }
        if (adds)
        {
            graph_select(&editor->graph, node, true);
        }
        else if (!selected)
        {
            graph_select_only(&editor->graph, node);
        }
        editor->drag = GRAPH_DRAG_MOVE;
        return;
    }
    const uint32_t group = graph_group_at(&editor->graph, point);
    if (group != 0)
    {
        (void)graph_select_group(&editor->graph, group, adds);
        editor->drag = GRAPH_DRAG_MOVE;
        return;
    }
    if (!adds)
    {
        graph_select_all(&editor->graph, false);
    }
    editor->drag = GRAPH_DRAG_BAND;
    editor->band_from = point;
    editor->band_adds = adds;
}

static void editor_on_press(const tb_gui_event *event, void *user)
{
    graph_editor *const editor = (graph_editor *)user;
    const tb_vec2 point = editor_point(editor, event->position);

    (void)tb_widget_focus(editor->canvas);
    if (editor->drag != GRAPH_DRAG_NONE)
    {
        return;
    }
    if (event->button == TB_MOUSE_BUTTON_MIDDLE ||
        (event->button == TB_MOUSE_BUTTON_LEFT && (event->modifiers & TB_MODIFIER_ALT) != 0))
    {
        editor->drag = GRAPH_DRAG_PAN;
        editor->drag_at = event->position;
        return;
    }
    if (event->button == TB_MOUSE_BUTTON_LEFT)
    {
        editor_press_left(editor, point, event->modifiers);
        editor_changed(editor);
    }
}

static void editor_on_motion(const tb_gui_event *event, void *user)
{
    graph_editor *const editor = (graph_editor *)user;
    const tb_vec2 point = editor_point(editor, event->position);

    switch (editor->drag)
    {
    case GRAPH_DRAG_PAN:
        editor->view.origin.x -= (event->position.x - editor->drag_at.x) / editor->view.zoom;
        editor->view.origin.y -= (event->position.y - editor->drag_at.y) / editor->view.zoom;
        editor->drag_at = event->position;
        break;
    case GRAPH_DRAG_MOVE:
        graph_move_selected(&editor->graph, TB_LITERAL(tb_vec2){point.x - editor->drag_at.x,
                                                                point.y - editor->drag_at.y});
        editor->drag_at = point;
        break;
    case GRAPH_DRAG_LINK:
    case GRAPH_DRAG_BAND:
        editor->drag_at = point;
        break;
    case GRAPH_DRAG_NONE:
        break;
    }
}

/* A dragged link was let go: on an input it is joined to it, and on a
 * node, to its first input that is free. */
static void editor_drop_link(graph_editor *editor, tb_vec2 point)
{
    uint32_t target = 0;
    size_t input = 0;
    const char *reason = "";

    if (!graph_input_at(&editor->graph, point, &target, &input))
    {
        const graph_node *const node =
            graph_find(&editor->graph, graph_node_at(&editor->graph, point));

        if (node == NULL)
        {
            return;
        }
        target = node->id;
        while (input + 1 < graph_kind_inputs(node->kind) && node->inputs[input] != 0)
        {
            input++;
        }
    }
    editor_say(editor, graph_connect(&editor->graph, editor->link_from, target, input, &reason)
                           ? "Joined."
                           : reason);
}

static void editor_on_release(const tb_gui_event *event, void *user)
{
    graph_editor *const editor = (graph_editor *)user;
    const tb_vec2 point = editor_point(editor, event->position);
    const graph_drag drag = editor->drag;

    if (drag == GRAPH_DRAG_NONE)
    {
        return;
    }
    editor->drag = GRAPH_DRAG_NONE;
    if (drag == GRAPH_DRAG_LINK)
    {
        editor_drop_link(editor, point);
    }
    if (drag == GRAPH_DRAG_BAND)
    {
        (void)graph_select_in(&editor->graph, editor_band(editor->band_from, point),
                              editor->band_adds);
    }
    editor_changed(editor);
}

/* The right button, clicked: the menu, for the node under it. */
static void editor_on_click(const tb_gui_event *event, void *user)
{
    graph_editor *const editor = (graph_editor *)user;

    if (event->button != TB_MOUSE_BUTTON_RIGHT)
    {
        return;
    }
    editor->menu_at = editor_point(editor, event->position);
    const graph_node *const node =
        graph_find(&editor->graph, graph_node_at(&editor->graph, editor->menu_at));
    if (node != NULL && !node->selected)
    {
        graph_select_only(&editor->graph, node->id);
        editor_changed(editor);
    }
    (void)tb_menu_popup(editor->menu, event->position);
}

static void editor_on_wheel(const tb_gui_event *event, void *user)
{
    graph_editor *const editor = (graph_editor *)user;

    tb_paint_view_zoom_about(&editor->view, tb_widget_rect(editor->canvas), event->position,
                             powf(EDITOR_ZOOM_STEP, event->wheel.y), EDITOR_LEAST_ZOOM,
                             EDITOR_MOST_ZOOM);
    editor_changed(editor);
}

static void editor_on_key(const tb_gui_event *event, void *user)
{
    graph_editor *const editor = (graph_editor *)user;
    const bool control = (event->modifiers & TB_MODIFIER_CONTROL) != 0;
    const bool shift = (event->modifiers & TB_MODIFIER_SHIFT) != 0;

    if (event->key == TB_KEY_DELETE || event->key == TB_KEY_BACKSPACE)
    {
        (void)graph_editor_delete(editor);
    }
    else if (control && event->key == TB_KEY_C)
    {
        (void)graph_editor_copy(editor);
    }
    else if (control && event->key == TB_KEY_V)
    {
        (void)graph_editor_paste(editor, NULL);
    }
    else if (control && event->key == TB_KEY_D)
    {
        if (graph_editor_copy(editor) > 0)
        {
            (void)graph_editor_paste(editor, NULL);
        }
    }
    else if (control && event->key == TB_KEY_A)
    {
        graph_select_all(&editor->graph, true);
        editor_changed(editor);
    }
    else if (control && event->key == TB_KEY_G)
    {
        if (shift)
        {
            (void)graph_editor_ungroup(editor);
        }
        else
        {
            (void)graph_editor_group(editor);
        }
    }
    else if (event->key == TB_KEY_F || event->key == TB_KEY_HOME)
    {
        graph_editor_frame_all(editor);
    }
}

/* ---------------------------------------------------------------------------
 * The commands of its tool bar and its menu.
 * ------------------------------------------------------------------------- */

static void editor_on_add(const tb_gui_event *event, void *user)
{
    const graph_adder *const adder = (const graph_adder *)user;
    tb_vec2 at = adder->at_menu ? adder->editor->menu_at : editor_middle(adder->editor);

    (void)event;
    if (!adder->at_menu)
    {
        /* Its middle at the view's. */
        at.x -= GRAPH_NODE_WIDTH * 0.5f;
        at.y -= GRAPH_NODE_HEADING;
    }
    (void)graph_editor_add(adder->editor, adder->kind, at);
}

static void editor_on_delete(const tb_gui_event *event, void *user)
{
    (void)event;
    (void)graph_editor_delete((graph_editor *)user);
}

static void editor_on_copy(const tb_gui_event *event, void *user)
{
    (void)event;
    (void)graph_editor_copy((graph_editor *)user);
}

static void editor_on_paste_here(const tb_gui_event *event, void *user)
{
    graph_editor *const editor = (graph_editor *)user;

    (void)event;
    (void)graph_editor_paste(editor, &editor->menu_at);
}

static void editor_on_group(const tb_gui_event *event, void *user)
{
    (void)event;
    (void)graph_editor_group((graph_editor *)user);
}

static void editor_on_ungroup(const tb_gui_event *event, void *user)
{
    (void)event;
    (void)graph_editor_ungroup((graph_editor *)user);
}

static void editor_on_frame(const tb_gui_event *event, void *user)
{
    (void)event;
    graph_editor_frame_all((graph_editor *)user);
}

static void editor_on_select_all(const tb_gui_event *event, void *user)
{
    graph_editor *const editor = (graph_editor *)user;

    (void)event;
    graph_select_all(&editor->graph, true);
    editor_changed(editor);
}

/* A field of the inspector was edited. */
static void editor_on_inspect(const tb_gui_event *event, void *user)
{
    (void)event;
    editor_changed((graph_editor *)user);
}

/* ---------------------------------------------------------------------------
 * The window.
 * ------------------------------------------------------------------------- */

static void editor_build_bar(graph_editor *editor, tb_widget bar)
{
    int32_t column = 0;

    for (int32_t kind = 0; kind < GRAPH_KIND_COUNT; kind++)
    {
        editor->adders[0][kind] =
            TB_LITERAL(graph_adder){.editor = editor, .kind = (graph_kind)kind};
        (void)tb_grid(
            tb_button(bar,
                      TB_TEMPORARY(tb_button_desc, .text = graph_kind_name((graph_kind)kind),
                                   .command = editor_on_add, .user = &editor->adders[0][kind])),
            TB_TEMPORARY(tb_grid_options, .column = column, .padx = {0.0f, 6.0f}));
        column++;
    }
    static const struct
    {
        const char *text;
        tb_gui_callback *command;
    } actions[] = {{"Group", editor_on_group},
                   {"Ungroup", editor_on_ungroup},
                   {"Delete", editor_on_delete},
                   {"Frame all", editor_on_frame}};
    (void)tb_grid(
        tb_separator(bar, TB_TEMPORARY(tb_separator_desc, .orient = TB_GUI_ORIENT_VERTICAL)),
        TB_TEMPORARY(tb_grid_options, .column = column, .sticky = TB_STICKY_NS,
                     .padx = {6.0f, 12.0f}));
    column++;
    for (size_t action = 0; action < sizeof(actions) / sizeof(actions[0]); action++)
    {
        (void)tb_grid(
            tb_button(bar, TB_TEMPORARY(tb_button_desc, .text = actions[action].text,
                                        .command = actions[action].command, .user = editor)),
            TB_TEMPORARY(tb_grid_options, .column = column, .padx = {0.0f, 6.0f}));
        column++;
    }
}

static void editor_build_menu(graph_editor *editor, tb_widget root)
{
    editor->menu = tb_menu(root);
    for (int32_t kind = 0; kind < GRAPH_KIND_COUNT; kind++)
    {
        char label[48] = {0};

        editor->adders[1][kind] =
            TB_LITERAL(graph_adder){.editor = editor, .kind = (graph_kind)kind, .at_menu = true};
        (void)tb_fmt_buffer(label, sizeof(label), "Add %s", graph_kind_name((graph_kind)kind));
        (void)tb_menu_add(editor->menu,
                          TB_TEMPORARY(tb_menu_item_desc, .label = label, .command = editor_on_add,
                                       .user = &editor->adders[1][kind]));
    }
    static const struct
    {
        const char *label;
        const char *accelerator;
        tb_gui_callback *command;
    } items[] = {{NULL, NULL, NULL},
                 {"Copy", "Ctrl+C", editor_on_copy},
                 {"Paste here", "Ctrl+V", editor_on_paste_here},
                 {"Delete", "Del", editor_on_delete},
                 {NULL, NULL, NULL},
                 {"Group", "Ctrl+G", editor_on_group},
                 {"Ungroup", "Ctrl+Shift+G", editor_on_ungroup},
                 {NULL, NULL, NULL},
                 {"Select all", "Ctrl+A", editor_on_select_all},
                 {"Frame all", "F", editor_on_frame}};
    for (size_t item = 0; item < sizeof(items) / sizeof(items[0]); item++)
    {
        (void)tb_menu_add(editor->menu,
                          TB_TEMPORARY(tb_menu_item_desc,
                                       .kind = items[item].label != NULL ? TB_MENU_ITEM_COMMAND
                                                                         : TB_MENU_ITEM_SEPARATOR,
                                       .label = items[item].label,
                                       .accelerator = items[item].accelerator,
                                       .command = items[item].command, .user = editor));
    }
}

void graph_editor_open(graph_editor *editor, tb_gui *gui, size_t count)
{
    const tb_widget root = tb_gui_root(gui);
    const tb_widget bar = tb_toolbar(root);
    const tb_widget side =
        tb_frame(root, TB_TEMPORARY(tb_frame_desc, .padding = 10.0f, .background = true));
    const tb_widget status = tb_statusbar(root);

    editor->gui = gui;
    editor->view = TB_LITERAL(tb_paint_view){.origin = {-48.0f, -48.0f}, .zoom = 1.0f};
    graph_init(&editor->graph);
    graph_generate(&editor->graph, count, 20261217u);

    (void)tb_grid_column_configure(root, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_row_configure(root, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid(
        bar, TB_TEMPORARY(tb_grid_options, .row = 0, .column_span = 2, .sticky = TB_STICKY_EW));
    (void)tb_grid(
        status, TB_TEMPORARY(tb_grid_options, .row = 2, .column_span = 2, .sticky = TB_STICKY_EW));
    editor_build_bar(editor, bar);

    editor->canvas =
        tb_canvas_widget(root, TB_TEMPORARY(tb_canvas_widget_desc, .width = 640.0f,
                                            .height = 400.0f, .draw = editor_draw, .user = editor));
    (void)tb_grid(editor->canvas,
                  TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_NSEW));
    (void)tb_widget_set_accessible_name(editor->canvas, "Node graph");
    (void)tb_bind(editor->canvas, TB_GUI_EVENT_PRESS, editor_on_press, editor);
    (void)tb_bind(editor->canvas, TB_GUI_EVENT_MOTION, editor_on_motion, editor);
    (void)tb_bind(editor->canvas, TB_GUI_EVENT_RELEASE, editor_on_release, editor);
    (void)tb_bind(editor->canvas, TB_GUI_EVENT_CLICK, editor_on_click, editor);
    (void)tb_bind(editor->canvas, TB_GUI_EVENT_WHEEL, editor_on_wheel, editor);
    (void)tb_bind(editor->canvas, TB_GUI_EVENT_KEY, editor_on_key, editor);
    editor_build_menu(editor, root);

    (void)tb_grid(side,
                  TB_TEMPORARY(tb_grid_options, .row = 1, .column = 1, .sticky = TB_STICKY_NS));
    (void)tb_grid(
        tb_label(side, TB_TEMPORARY(tb_label_desc, .text = "Node")),
        TB_TEMPORARY(tb_grid_options, .row = 0, .sticky = TB_STICKY_W, .pady = {0.0f, 8.0f}));
    editor->inspector =
        tb_inspector(side, TB_TEMPORARY(tb_inspector_desc, .label_width = 70.0f,
                                        .command = editor_on_inspect, .user = editor));
    (void)tb_grid(editor->inspector,
                  TB_TEMPORARY(tb_grid_options, .row = 1, .sticky = TB_STICKY_NSEW));
    (void)tb_grid_column_configure(side, 0, TB_TEMPORARY(tb_grid_track, .minsize = 260.0f));

    editor->status = tb_label(status, TB_TEMPORARY(tb_label_desc, .text = ""));
    editor->message = tb_label(
        status,
        TB_TEMPORARY(tb_label_desc, .text = "Drag from a port to join. The wheel zooms; the middle "
                                            "button pans. A right click has more."));
    (void)tb_grid_column_configure(status, 1, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid(editor->status,
                  TB_TEMPORARY(tb_grid_options, .column = 0, .sticky = TB_STICKY_W));
    (void)tb_grid(editor->message,
                  TB_TEMPORARY(tb_grid_options, .column = 1, .sticky = TB_STICKY_E));
    editor_changed(editor);
}

void graph_editor_close(graph_editor *editor)
{
    graph_free(&editor->graph);
}
