/* Drawing: the commands of a GUI, built from its tree in the order it is
 * drawn, through the layer the interfaces share (ui_paint.h); what kinds
 * draw with; and text measured and set in rectangles. */
#include "gui_internal.h"

#include "badger/assert.h"
#include "badger/hash.h"

#include <math.h>
#include <string.h>

/* Text whose height is less than this many lines is one line. */
#define TB_GUI_ONE_LINE 1.5f

static tb_ui_id tb_gui_id_of(tb_widget widget)
{
    return (tb_ui_id)widget.index + 1u;
}

/* ---------------------------------------------------------------------------
 * Text.
 * ------------------------------------------------------------------------- */

/* A text block's run in a widget's font. */
static bool tb_gui_run_of(tb_widget widget, const tb_gui_text_block *block, tb_ui_text_run *run)
{
    const tb_gui_resolved_font resolved = tb_gui_widget_font(widget, block->font);
    const tb_font *const font = block->face != NULL ? block->face : resolved.font;

    if (font == NULL)
    {
        return false;
    }
    *run = TB_LITERAL(tb_ui_text_run){.font = font,
                                      .size = resolved.size,
                                      .wrap_width =
                                          block->wrap_length > 0.0f ? block->wrap_length : 0.0f,
                                      .align = block->justify};
    return true;
}

/* The bits of a number, as a key holds it. */
static uint64_t tb_gui_bits_of(float value)
{
    uint32_t bits = 0;

    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

/* The size of a run of text, measured once for all that decides it: the
 * font (by its serial number, since an address is given to the next font),
 * its size, the scale, the wrap width, how lines are aligned, and the
 * text. */
tb_vec2 tb_gui_measure_run(tb_gui *gui, const tb_ui_text_run *run, tb_text text)
{
    const float scale = gui->view.scale;
    uint64_t key = tb_hash_bytes(text.bytes, text.length);

    key = tb_hash_u64(key ^ tb_font_serial(run->font));
    key = tb_hash_u64(key ^ (tb_gui_bits_of(run->size) << 32) ^ tb_gui_bits_of(scale));
    key = tb_hash_u64(key ^ (tb_gui_bits_of(run->wrap_width) << 8) ^ (uint64_t)run->align);
    key = key == 0 ? 1 : key;
    tb_gui_measured *const place = &gui->measured[key % TB_GUI_MEASURE_PLACES];
    if (place->key == key && place->length == (uint32_t)text.length)
    {
        return place->size;
    }
    *place = TB_LITERAL(tb_gui_measured){
        .key = key, .length = (uint32_t)text.length, .size = tb_ui_measure_text(run, scale, text)};
    return place->size;
}

tb_vec2 tb_widget_measure_text(tb_widget widget, const tb_gui_text_block *block)
{
    tb_ui_text_run run = {0};

    TB_ASSERT(block != NULL);
    if (block->text.length == 0 || !tb_widget_alive(widget) || !tb_gui_run_of(widget, block, &run))
    {
        return TB_LITERAL(tb_vec2){0};
    }
    return tb_gui_measure_run(widget.gui, &run, block->text);
}

tb_vec2 tb_gui_measure_text(tb_gui *gui, const tb_gui_text_block *block)
{
    TB_ASSERT(gui != NULL);
    return tb_widget_measure_text(tb_gui_root(gui), block);
}

static float tb_gui_justify_fraction(tb_font_align align)
{
    switch (align)
    {
    case TB_FONT_ALIGN_CENTER:
        return 0.5f;
    case TB_FONT_ALIGN_RIGHT:
        return 1.0f;
    case TB_FONT_ALIGN_LEFT:
        break;
    }
    return 0.0f;
}

/* ---------------------------------------------------------------------------
 * A view on a widget's content.
 * ------------------------------------------------------------------------- */

static tb_vec2 tb_gui_viewed_point(const tb_gui_paint *paint, tb_vec2 point)
{
    if (!paint->viewing)
    {
        return point;
    }
    return TB_LITERAL(tb_vec2){paint->rect.x + (point.x - paint->view_origin.x) * paint->view_zoom,
                               paint->rect.y + (point.y - paint->view_origin.y) * paint->view_zoom};
}

static float tb_gui_viewed_length(const tb_gui_paint *paint, float length)
{
    return paint->viewing ? length * paint->view_zoom : length;
}

static tb_canvas_rect tb_gui_viewed_rect(const tb_gui_paint *paint, tb_canvas_rect rect)
{
    const tb_vec2 corner = tb_gui_viewed_point(paint, TB_LITERAL(tb_vec2){rect.x, rect.y});

    return TB_LITERAL(tb_canvas_rect){corner.x, corner.y, tb_gui_viewed_length(paint, rect.width),
                                      tb_gui_viewed_length(paint, rect.height)};
}

void tb_gui_paint_set_view(tb_gui_paint *paint, const tb_paint_view *view)
{
    TB_ASSERT(paint != NULL);
    paint->viewing = view != NULL;
    if (view != NULL)
    {
        paint->view_origin = view->origin;
        paint->view_zoom = view->zoom > 0.0f ? view->zoom : 1.0f;
    }
}

tb_canvas_rect tb_gui_paint_view_bounds(const tb_gui_paint *paint)
{
    TB_ASSERT(paint != NULL);
    if (!paint->viewing)
    {
        return paint->clip;
    }
    return TB_LITERAL(tb_canvas_rect){
        paint->view_origin.x + (paint->clip.x - paint->rect.x) / paint->view_zoom,
        paint->view_origin.y + (paint->clip.y - paint->rect.y) / paint->view_zoom,
        paint->clip.width / paint->view_zoom, paint->clip.height / paint->view_zoom};
}

tb_vec2 tb_paint_view_point(const tb_paint_view *view, tb_canvas_rect rect, tb_vec2 point)
{
    TB_ASSERT(view != NULL);
    const float zoom = view->zoom > 0.0f ? view->zoom : 1.0f;

    return TB_LITERAL(tb_vec2){view->origin.x + (point.x - rect.x) / zoom,
                               view->origin.y + (point.y - rect.y) / zoom};
}

tb_vec2 tb_paint_view_place(const tb_paint_view *view, tb_canvas_rect rect, tb_vec2 point)
{
    TB_ASSERT(view != NULL);
    const float zoom = view->zoom > 0.0f ? view->zoom : 1.0f;

    return TB_LITERAL(tb_vec2){rect.x + (point.x - view->origin.x) * zoom,
                               rect.y + (point.y - view->origin.y) * zoom};
}

void tb_paint_view_zoom_about(tb_paint_view *view, tb_canvas_rect rect, tb_vec2 point, float factor,
                              float least, float most)
{
    TB_ASSERT(view != NULL);
    TB_ASSERT(least > 0.0f && most >= least);
    const tb_vec2 held = tb_paint_view_point(view, rect, point);
    const float before = view->zoom > 0.0f ? view->zoom : 1.0f;
    const float zoom = fminf(fmaxf(before * factor, least), most);

    /* What was under the point is under it still. */
    view->zoom = zoom;
    view->origin =
        TB_LITERAL(tb_vec2){held.x - (point.x - rect.x) / zoom, held.y - (point.y - rect.y) / zoom};
}

void tb_gui_paint_text(tb_gui_paint *paint, const tb_gui_text_block *block, tb_canvas_rect rect,
                       tb_vec4 color)
{
    tb_gui *const gui = paint->gui;
    tb_ui_text_run run = {0};
    tb_ui_font_measures measures = {0};

    TB_ASSERT(block != NULL);
    if (block->text.length == 0 || !tb_gui_run_of(paint->widget, block, &run))
    {
        return;
    }
    /* In a view, the text is as large as the view makes it, in a rectangle
     * the view places. */
    rect = tb_gui_viewed_rect(paint, rect);
    run.size = tb_gui_viewed_length(paint, run.size);
    run.wrap_width = tb_gui_viewed_length(paint, run.wrap_width);
    const float scale = gui->view.scale;
    const tb_vec2 size = tb_gui_measure_run(gui, &run, block->text);
    /* Text wider than its rectangle starts at its left edge, where it is
     * read from, and is cut off at the right. */
    const float across =
        size.x > rect.width ? 0.0f : tb_gui_anchor_fraction((int32_t)block->anchor, TB_GUI_COLUMNS);
    const float down = tb_gui_anchor_fraction((int32_t)block->anchor, TB_GUI_ROWS);
    float left = rect.x + (rect.width - size.x) * across;
    float top = rect.y + (rect.height - size.y) * down;

    /* Wrapped lines are aligned within the wrap width: the box is moved so
     * that its widest line lands where the text is placed. */
    if (run.wrap_width > 0.0f)
    {
        left -= (run.wrap_width - size.x) * tb_gui_justify_fraction(run.align);
    }
    tb_ui_font_measures_of(run.font, run.size, scale, &measures);
    if (down == 0.5f && size.y < measures.line_height * TB_GUI_ONE_LINE)
    {
        /* Capitals are centered: they are what the eye lines up. */
        top = rect.y + rect.height * 0.5f + measures.cap_height * 0.5f - measures.ascent;
    }
    tb_ui_paint_text_sized(&gui->paint, paint->layer, tb_ui_rect_intersect(paint->clip, rect), &run,
                           block->text, TB_LITERAL(tb_vec2){left, top}, size, color,
                           tb_gui_id_of(paint->widget));
}

/* ---------------------------------------------------------------------------
 * What kinds draw with.
 * ------------------------------------------------------------------------- */

tb_canvas_rect tb_gui_paint_rect(const tb_gui_paint *paint)
{
    TB_ASSERT(paint != NULL);
    return paint->rect;
}

tb_canvas_rect tb_gui_paint_clip(const tb_gui_paint *paint)
{
    TB_ASSERT(paint != NULL);
    return paint->clip;
}

void tb_gui_paint_fill(tb_gui_paint *paint, tb_canvas_rect rect, float radius, tb_vec4 color)
{
    TB_ASSERT(paint != NULL);
    tb_ui_paint_fill(&paint->gui->paint, paint->layer, paint->clip, tb_gui_viewed_rect(paint, rect),
                     tb_gui_viewed_length(paint, radius), color, tb_gui_id_of(paint->widget));
}

void tb_gui_paint_outline(tb_gui_paint *paint, tb_canvas_rect rect, float radius, float thickness,
                          tb_vec4 color)
{
    TB_ASSERT(paint != NULL);
    tb_ui_paint_outline(&paint->gui->paint, paint->layer, paint->clip,
                        tb_gui_viewed_rect(paint, rect), tb_gui_viewed_length(paint, radius),
                        tb_gui_viewed_length(paint, thickness), color, tb_gui_id_of(paint->widget));
}

void tb_gui_paint_line(tb_gui_paint *paint, tb_vec2 from, tb_vec2 to, float thickness,
                       tb_vec4 color)
{
    TB_ASSERT(paint != NULL);
    tb_ui_paint_line(&paint->gui->paint, paint->layer, paint->clip,
                     tb_gui_viewed_point(paint, from), tb_gui_viewed_point(paint, to),
                     tb_gui_viewed_length(paint, thickness), color, tb_gui_id_of(paint->widget));
}

void tb_gui_paint_circle(tb_gui_paint *paint, tb_vec2 center, float radius, tb_vec4 color)
{
    TB_ASSERT(paint != NULL);
    const tb_vec2 at = tb_gui_viewed_point(paint, center);
    const float reach = tb_gui_viewed_length(paint, radius);
    const tb_canvas_rect around = {at.x - reach, at.y - reach, 2.0f * reach, 2.0f * reach};

    if (tb_ui_rect_empty(tb_ui_rect_intersect(around, paint->clip)))
    {
        return;
    }
    tb_ui_paint_circle(&paint->gui->paint, paint->layer, paint->clip, at, reach, color,
                       tb_gui_id_of(paint->widget));
}

/* The lines an arc is drawn as: one for about this many pixels of its
 * length, within these bounds. */
#define TB_GUI_ARC_PIXELS 4.0f
#define TB_GUI_ARC_LEAST 6
#define TB_GUI_ARC_MOST 128
#define TB_GUI_TURN 6.28318530718f

void tb_gui_paint_arc(tb_gui_paint *paint, tb_vec2 center, float radius, float from, float to,
                      float thickness, tb_vec4 color)
{
    TB_ASSERT(paint != NULL);
    const tb_vec2 at = tb_gui_viewed_point(paint, center);
    const float reach = tb_gui_viewed_length(paint, radius);
    const float wide = tb_gui_viewed_length(paint, thickness);
    const tb_canvas_rect around = {at.x - reach - wide, at.y - reach - wide, 2.0f * (reach + wide),
                                   2.0f * (reach + wide)};
    const float sweep = to - from;

    if (!(reach > 0.0f) || sweep == 0.0f ||
        tb_ui_rect_empty(tb_ui_rect_intersect(around, paint->clip)))
    {
        return;
    }
    const float pixels = fabsf(sweep) * TB_GUI_TURN * reach * paint->gui->view.scale;
    int32_t steps = (int32_t)ceilf(pixels / TB_GUI_ARC_PIXELS);
    steps = steps < TB_GUI_ARC_LEAST ? TB_GUI_ARC_LEAST : steps;
    steps = steps > TB_GUI_ARC_MOST ? TB_GUI_ARC_MOST : steps;
    /* Turns from the top, clockwise: the top is the angle of -90 degrees. */
    tb_vec2 before = {at.x + sinf(from * TB_GUI_TURN) * reach,
                      at.y - cosf(from * TB_GUI_TURN) * reach};
    for (int32_t step = 1; step <= steps; step++)
    {
        const float turn = (from + sweep * (float)step / (float)steps) * TB_GUI_TURN;
        const tb_vec2 next = {at.x + sinf(turn) * reach, at.y - cosf(turn) * reach};
        tb_ui_paint_line(&paint->gui->paint, paint->layer, paint->clip, before, next, wide, color,
                         tb_gui_id_of(paint->widget));
        before = next;
    }
}

/* Whether a line between two points of the GUI, `thickness` wide, can be
 * seen through a clip: whether the box around it meets the clip. */
static bool tb_gui_line_seen(tb_canvas_rect clip, tb_vec2 from, tb_vec2 to, float thickness)
{
    const float left = fminf(from.x, to.x) - thickness;
    const float top = fminf(from.y, to.y) - thickness;
    const float right = fmaxf(from.x, to.x) + thickness;
    const float bottom = fmaxf(from.y, to.y) + thickness;

    return right >= clip.x && left <= clip.x + clip.width && bottom >= clip.y &&
           top <= clip.y + clip.height && clip.width > 0.0f && clip.height > 0.0f;
}

void tb_gui_paint_polyline(tb_gui_paint *paint, const tb_vec2 *points, size_t count,
                           float thickness, tb_vec4 color)
{
    TB_ASSERT(paint != NULL);
    TB_ASSERT(points != NULL || count == 0);
    const float wide = tb_gui_viewed_length(paint, thickness);

    for (size_t index = 0; index + 1 < count; index++)
    {
        const tb_vec2 from = tb_gui_viewed_point(paint, points[index]);
        const tb_vec2 to = tb_gui_viewed_point(paint, points[index + 1]);
        if (tb_gui_line_seen(paint->clip, from, to, wide))
        {
            tb_ui_paint_line(&paint->gui->paint, paint->layer, paint->clip, from, to, wide, color,
                             tb_gui_id_of(paint->widget));
        }
    }
}

/* The lines a curve is drawn as: one for about this many pixels of its
 * length, within these bounds. */
#define TB_GUI_CURVE_PIXELS 6.0f
#define TB_GUI_CURVE_LEAST 4
#define TB_GUI_CURVE_MOST 64

static float tb_gui_distance(tb_vec2 a, tb_vec2 b)
{
    return hypotf(b.x - a.x, b.y - a.y);
}

void tb_gui_paint_curve(tb_gui_paint *paint, tb_vec2 from, tb_vec2 control_from, tb_vec2 control_to,
                        tb_vec2 to, float thickness, tb_vec4 color)
{
    TB_ASSERT(paint != NULL);
    const tb_vec2 a = tb_gui_viewed_point(paint, from);
    const tb_vec2 b = tb_gui_viewed_point(paint, control_from);
    const tb_vec2 c = tb_gui_viewed_point(paint, control_to);
    const tb_vec2 d = tb_gui_viewed_point(paint, to);
    const float wide = tb_gui_viewed_length(paint, thickness);
    /* A curve lies within the box of its four points. */
    const tb_vec2 low = {fminf(fminf(a.x, b.x), fminf(c.x, d.x)),
                         fminf(fminf(a.y, b.y), fminf(c.y, d.y))};
    const tb_vec2 high = {fmaxf(fmaxf(a.x, b.x), fmaxf(c.x, d.x)),
                          fmaxf(fmaxf(a.y, b.y), fmaxf(c.y, d.y))};

    if (!tb_gui_line_seen(paint->clip, low, high, wide))
    {
        return;
    }
    const float pixels = (tb_gui_distance(a, b) + tb_gui_distance(b, c) + tb_gui_distance(c, d)) *
                         paint->gui->view.scale;
    int32_t steps = (int32_t)ceilf(pixels / TB_GUI_CURVE_PIXELS);
    steps = steps < TB_GUI_CURVE_LEAST ? TB_GUI_CURVE_LEAST : steps;
    steps = steps > TB_GUI_CURVE_MOST ? TB_GUI_CURVE_MOST : steps;
    tb_vec2 before = a;
    for (int32_t step = 1; step <= steps; step++)
    {
        const float t = (float)step / (float)steps;
        const float left = 1.0f - t;
        const float wa = left * left * left;
        const float wb = 3.0f * left * left * t;
        const float wc = 3.0f * left * t * t;
        const float wd = t * t * t;
        const tb_vec2 at = {wa * a.x + wb * b.x + wc * c.x + wd * d.x,
                            wa * a.y + wb * b.y + wc * c.y + wd * d.y};
        if (tb_gui_line_seen(paint->clip, before, at, wide))
        {
            tb_ui_paint_line(&paint->gui->paint, paint->layer, paint->clip, before, at, wide, color,
                             tb_gui_id_of(paint->widget));
        }
        before = at;
    }
}

/* Placed by the paint's view, as every rectangle is; its borders keep their
 * size in texels, as a panel's do at any size. */
void tb_gui_paint_nine_slice(tb_gui_paint *paint, const tb_canvas_nine_slice *slice,
                             tb_canvas_rect rect, tb_vec4 tint)
{
    TB_ASSERT(paint != NULL);
    TB_ASSERT(slice != NULL);
    tb_ui_paint_nine_slice(&paint->gui->paint, paint->layer, paint->clip, slice,
                           tb_gui_viewed_rect(paint, rect), tint, tb_gui_id_of(paint->widget));
}

void tb_gui_paint_image(tb_gui_paint *paint, const tb_image *image, tb_canvas_rect rect,
                        tb_vec4 tint)
{
    TB_ASSERT(paint != NULL);
    TB_ASSERT(image != NULL);
    tb_ui_paint_image(&paint->gui->paint, paint->layer, paint->clip, image,
                      tb_gui_viewed_rect(paint, rect), tint, tb_gui_id_of(paint->widget));
}

/* ---------------------------------------------------------------------------
 * The tree, drawn.
 * ------------------------------------------------------------------------- */

static void tb_gui_draw_node(tb_gui *gui, uint32_t index, tb_canvas_rect clip, int32_t layer)
{
    const tb_gui_node *const node = tb_gui_node_at(gui, index);
    const tb_canvas_rect inner = tb_ui_rect_intersect(clip, node->rect);

    if (!node->shown || tb_ui_rect_empty(inner))
    {
        return;
    }
    const size_t first = gui->paint.count;
    if (node->kind->draw != NULL)
    {
        tb_gui_paint paint = {.gui = gui,
                              .widget = tb_gui_handle(gui, index),
                              .rect = node->rect,
                              .clip = inner,
                              .layer = layer};
        node->kind->draw(paint.widget, node->data, &paint);
    }
    /* Children are seen within the clip of a kind that scrolls; popups and
     * modal widgets are drawn above, on their own layers. */
    const tb_canvas_rect seen = tb_ui_rect_intersect(inner, tb_gui_node_at(gui, index)->clip);
    for (uint32_t child = tb_gui_node_at(gui, index)->first_child; child != TB_GUI_NO_NODE;
         child = tb_gui_node_at(gui, child)->next)
    {
        if (!tb_gui_modal_contains(gui, child) && !tb_gui_node_at(gui, child)->popup)
        {
            tb_gui_draw_node(gui, child, seen, layer);
        }
    }
    if (gui->transformed_count > 0)
    {
        /* What it and the widgets in it drew is moved, sized and faded as
         * one, after the fact: a widget drawn as laid out costs nothing. */
        tb_gui_transform_commands(gui, index, first, clip);
    }
}

void tb_gui_build_commands(tb_gui *gui)
{
    /* The root, over the whole viewport, which the shade behind a modal
     * widget covers; the bars beside it are the renderer's. */
    const tb_canvas_rect all = {0.0f, 0.0f, gui->view.size.x, gui->view.size.y};
    tb_vec4 shade = {0};

    tb_gui_layout(gui);
    /* The shade behind modal widgets is the root's. */
    const tb_style_value *const shaded = tb_style_find(tb_style_in(tb_gui_root(gui), 0), "shade");
    if (shaded != NULL && shaded->type == TB_STYLE_COLOR)
    {
        shade = shaded->color;
    }
    tb_arena_reset(gui->arena);
    tb_ui_paint_reset(&gui->paint, gui->view.scale);
    gui->painting = true;
    tb_gui_draw_node(gui, 0, all, gui->layer);
    for (size_t index = 0; index < gui->modal_count; index++)
    {
        const tb_widget modal = gui->modals[index];
        const int32_t layer = gui->layer + 1 + (int32_t)index;
        if (!tb_widget_alive(modal) || !tb_gui_node_at(gui, modal.index)->shown)
        {
            continue;
        }
        tb_ui_paint_fill(&gui->paint, layer, all, all, 0.0f, shade, 0);
        tb_gui_draw_node(gui, modal.index, all, layer);
    }
    for (size_t index = 0; index < gui->popup_count; index++)
    {
        const tb_widget popup = gui->popups[index].widget;
        const int32_t layer = gui->layer + 1 + (int32_t)(gui->modal_count + index);
        if (tb_widget_alive(popup))
        {
            tb_gui_draw_node(gui, popup.index, all, layer);
        }
    }
    /* What is dragged is in front of everything. */
    tb_gui_drag_draw(gui, gui->layer + 1 + (int32_t)(gui->modal_count + gui->popup_count));
    gui->painting = false;
}

const tb_ui_command *tb_gui_commands(const tb_gui *gui, size_t *count)
{
    TB_ASSERT(gui != NULL);
    TB_ASSERT(count != NULL);
    *count = gui->paint.count;
    return gui->paint.commands;
}

void tb_gui_draw(const tb_gui *gui, tb_renderer *renderer)
{
    TB_ASSERT(gui != NULL);
    TB_ASSERT(renderer != NULL);
    tb_canvas_view base = {
        .origin = gui->view.origin, .scale = gui->view.scale, .target = gui->view.target};

    if (gui->view.target == TB_CANVAS_TARGET_VIEWPORT)
    {
        base.clip =
            TB_LITERAL(tb_rhi_rect){0, 0, gui->viewport.target_width, gui->viewport.target_height};
    }
    tb_ui_paint_submit(renderer, gui->paint.commands, gui->paint.count, &base);
}
