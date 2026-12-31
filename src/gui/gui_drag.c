/* Dragging and dropping: something carried from the widget a button was
 * pressed on to the widget it is let go over. The GUI carries it and says
 * where it is; which widget takes what is theirs to say. */
#include "gui_internal.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* The label drawn beside the mouse: how far from it, and the space around
 * its text, in units. */
#define TB_GUI_DRAG_LABEL_OFFSET 14.0f
#define TB_GUI_DRAG_LABEL_PADDING_X 8.0f
#define TB_GUI_DRAG_LABEL_PADDING_Y 4.0f
#define TB_GUI_DRAG_LABEL_RADIUS 5.0f

/* What is dragged, as the GUI keeps it: its type, its text, and its bytes,
 * each a copy. */
typedef struct tb_gui_drag_payload
{
    char *type;
    char *text;
    void *data;
    size_t size;
    tb_gui_drag_picture *picture; /* drawn in place of its text; NULL for none */
    tb_vec2 picture_size;
    void *user;
} tb_gui_drag_payload;

/* A widget that begins a drag by itself (tb_drag_source()). */
typedef struct tb_gui_drag_source
{
    tb_widget widget;
    tb_gui_drag_payload payload;
} tb_gui_drag_source;

struct tb_gui_drag_state
{
    bool active;
    bool carried;                /* by the keys: it is over the widget with the focus */
    tb_gui_drag drag;            /* what bindings are given: the payload below */
    tb_gui_drag_payload payload; /* of the drag under way */
    tb_widget over;              /* the widget it is over, or none */
    tb_gui_drag_source *sources;
    size_t source_count;
    size_t source_capacity;
};

static char *tb_gui_drag_copy_text(const tb_blocks *blocks, const char *text)
{
    return tb_blocks_copy_string(blocks, text != NULL ? text : "");
}

static void tb_gui_drag_payload_free(const tb_blocks *blocks, tb_gui_drag_payload *payload)
{
    tb_blocks_free(blocks, payload->type);
    tb_blocks_free(blocks, payload->text);
    tb_blocks_free(blocks, payload->data);
    *payload = TB_LITERAL(tb_gui_drag_payload){0};
}

static tb_gui_drag_payload tb_gui_drag_payload_copy(const tb_blocks *blocks,
                                                    const tb_gui_drag_desc *desc)
{
    tb_gui_drag_payload payload = {.type = tb_gui_drag_copy_text(blocks, desc->type),
                                   .text = tb_gui_drag_copy_text(blocks, desc->text),
                                   .picture = desc->picture,
                                   .picture_size = desc->picture_size,
                                   .user = desc->user};

    if (desc->data != NULL && desc->size > 0)
    {
        payload.data = tb_blocks_alloc(blocks, desc->size);
        memcpy(payload.data, desc->data, desc->size);
        payload.size = desc->size;
    }
    return payload;
}

/* A payload as a description, to begin a drag of it. */
static tb_gui_drag_desc tb_gui_drag_payload_desc(const tb_gui_drag_payload *payload)
{
    return TB_LITERAL(tb_gui_drag_desc){.type = payload->type,
                                        .data = payload->data,
                                        .size = payload->size,
                                        .text = payload->text,
                                        .picture = payload->picture,
                                        .picture_size = payload->picture_size,
                                        .user = payload->user};
}

static struct tb_gui_drag_state *tb_gui_drag_state_of(tb_gui *gui)
{
    if (gui->drag == NULL)
    {
        gui->drag =
            (struct tb_gui_drag_state *)tb_blocks_calloc(&gui->blocks, 1, sizeof(*gui->drag));
    }
    return gui->drag;
}

void tb_gui_drag_free(tb_gui *gui)
{
    struct tb_gui_drag_state *const state = gui->drag;

    if (state == NULL)
    {
        return;
    }
    tb_gui_drag_payload_free(&gui->blocks, &state->payload);
    for (size_t index = 0; index < state->source_count; index++)
    {
        tb_gui_drag_payload_free(&gui->blocks, &state->sources[index].payload);
    }
    tb_blocks_free(&gui->blocks, state->sources);
    tb_blocks_free(&gui->blocks, state);
    gui->drag = NULL;
}

/* Give a widget an event of the drag under way; up the tree when asked.
 * Returns whether it was used. */
static bool tb_gui_drag_send(tb_gui *gui, tb_widget widget, tb_gui_event_kind kind, bool up,
                             bool dropped)
{
    const struct tb_gui_drag_state *const state = gui->drag;
    tb_gui_event event = TB_ZERO;

    if (!tb_widget_alive(widget))
    {
        return false;
    }
    event = tb_gui_event_for(widget, kind);
    event.drag = &state->drag;
    event.dropped = dropped;
    return up ? tb_gui_send_up(widget, &event) : tb_gui_send(widget, &event);
}

/* The widget the drag is over changed: the old one is left, the new one
 * entered. */
static void tb_gui_drag_set_over(tb_gui *gui, tb_widget target)
{
    struct tb_gui_drag_state *const state = gui->drag;
    const tb_widget old = state->over;

    if (tb_widget_equal(old, target))
    {
        return;
    }
    state->over = target;
    (void)tb_gui_drag_send(gui, old, TB_GUI_EVENT_DRAG_LEAVE, false, false);
    if (state->active && tb_widget_equal(state->over, target))
    {
        (void)tb_gui_drag_send(gui, target, TB_GUI_EVENT_DRAG_ENTER, false, false);
    }
}

/* End the drag: what it was over is left, and its source is told. */
static void tb_gui_drag_end(tb_gui *gui, bool dropped)
{
    struct tb_gui_drag_state *const state = gui->drag;
    const tb_widget source = state->drag.source;
    const tb_widget over = state->over;

    state->over = TB_WIDGET_NONE;
    (void)tb_gui_drag_send(gui, over, TB_GUI_EVENT_DRAG_LEAVE, false, false);
    (void)tb_gui_drag_send(gui, source, TB_GUI_EVENT_DRAG_END, false, dropped);
    state->active = false;
    state->carried = false;
    state->drag = TB_LITERAL(tb_gui_drag) TB_ZERO;
    tb_gui_drag_payload_free(&gui->blocks, &state->payload);
}

/* Begin a drag of what a description says, from a widget, over a widget. */
static bool tb_gui_drag_begin(tb_widget source, const tb_gui_drag_desc *desc, bool carried,
                              tb_widget over)
{
    tb_gui *const gui = source.gui;
    struct tb_gui_drag_state *const state = tb_gui_drag_state_of(gui);

    if (state->active)
    {
        return false;
    }
    state->payload = tb_gui_drag_payload_copy(&gui->blocks, desc);
    state->drag = TB_LITERAL(tb_gui_drag){.source = source,
                                          .type = state->payload.type,
                                          .data = state->payload.data,
                                          .size = state->payload.size,
                                          .text = state->payload.text,
                                          .carried = carried};
    state->active = true;
    state->carried = carried;
    state->over = TB_WIDGET_NONE;
    tb_gui_drag_set_over(gui, over);
    return true;
}

bool tb_widget_drag(tb_widget source, const tb_gui_drag_desc *desc)
{
    tb_gui *const gui = source.gui;

    TB_ASSERT(desc != NULL);
    if (!tb_widget_alive(source) || !tb_widget_equal(gui->pressed, source))
    {
        return false;
    }
    return tb_gui_drag_begin(source, desc, false, tb_gui_widget_under_mouse(gui));
}

bool tb_widget_carry(tb_widget source, const tb_gui_drag_desc *desc)
{
    TB_ASSERT(desc != NULL);
    if (!tb_widget_alive(source))
    {
        return false;
    }
    return tb_gui_drag_begin(source, desc, true, source.gui->focus);
}

const tb_gui_drag *tb_gui_dragging(const tb_gui *gui)
{
    TB_ASSERT(gui != NULL);
    return gui->drag != NULL && gui->drag->active ? &gui->drag->drag : NULL;
}

void tb_gui_cancel_drag(tb_gui *gui)
{
    TB_ASSERT(gui != NULL);
    if (gui->drag != NULL && gui->drag->active)
    {
        tb_gui_drag_end(gui, false);
    }
}

/* ---------------------------------------------------------------------------
 * Drag sources.
 * ------------------------------------------------------------------------- */

static tb_gui_drag_source *tb_gui_drag_source_of(tb_gui *gui, tb_widget widget)
{
    struct tb_gui_drag_state *const state = gui->drag;

    if (state == NULL)
    {
        return NULL;
    }
    for (size_t index = 0; index < state->source_count; index++)
    {
        if (tb_widget_equal(state->sources[index].widget, widget))
        {
            return &state->sources[index];
        }
    }
    return NULL;
}

static void tb_gui_drag_remove_source(tb_gui *gui, tb_gui_drag_source *source)
{
    struct tb_gui_drag_state *const state = gui->drag;

    tb_gui_drag_payload_free(&gui->blocks, &source->payload);
    *source = state->sources[state->source_count - 1];
    state->source_count--;
}

bool tb_drag_source(tb_widget widget, const tb_gui_drag_desc *desc)
{
    tb_gui *const gui = widget.gui;

    if (!tb_widget_alive(widget))
    {
        return false;
    }
    struct tb_gui_drag_state *const state = tb_gui_drag_state_of(gui);
    tb_gui_drag_source *source = tb_gui_drag_source_of(gui, widget);
    if (source != NULL)
    {
        tb_gui_drag_remove_source(gui, source);
    }
    if (desc == NULL)
    {
        return true;
    }
    if (state->source_count == state->source_capacity)
    {
        state->source_capacity = state->source_capacity > 0 ? state->source_capacity * 2 : 8;
        state->sources = (tb_gui_drag_source *)tb_blocks_realloc(
            &gui->blocks, state->sources, state->source_capacity * sizeof(*state->sources));
    }
    source = &state->sources[state->source_count];
    state->source_count++;
    source->widget = widget;
    source->payload = tb_gui_drag_payload_copy(&gui->blocks, desc);
    return true;
}

/* ---------------------------------------------------------------------------
 * What the input tells a drag.
 * ------------------------------------------------------------------------- */

void tb_gui_drag_moved(tb_gui *gui)
{
    struct tb_gui_drag_state *const state = gui->drag;

    if (state == NULL || state->carried)
    {
        /* What the keys carry stays with the focus, wherever the mouse is. */
        return;
    }
    if (!state->active)
    {
        /* A source held by the left button, moved far enough, begins. */
        const tb_gui_drag_source *const source = tb_gui_drag_source_of(gui, gui->pressed);
        const float moved = hypotf(gui->mouse.x - gui->last_press_position.x,
                                   gui->mouse.y - gui->last_press_position.y);
        if (source == NULL || gui->press_button != TB_MOUSE_BUTTON_LEFT ||
            moved < TB_GUI_DRAG_DISTANCE)
        {
            return;
        }
        const tb_gui_drag_desc desc = tb_gui_drag_payload_desc(&source->payload);
        if (!tb_widget_drag(gui->pressed, &desc))
        {
            return;
        }
    }
    tb_gui_drag_set_over(gui, tb_gui_widget_under_mouse(gui));
    if (state->active)
    {
        (void)tb_gui_drag_send(gui, state->over, TB_GUI_EVENT_DRAG_MOTION, true, false);
    }
}

bool tb_gui_drag_released(tb_gui *gui)
{
    struct tb_gui_drag_state *const state = gui->drag;
    bool dropped = false;

    if (state == NULL || !state->active || state->carried)
    {
        return false;
    }
    tb_gui_drag_set_over(gui, tb_gui_widget_under_mouse(gui));
    if (state->active)
    {
        dropped = tb_gui_drag_send(gui, state->over, TB_GUI_EVENT_DROP, true, false);
    }
    if (state->active)
    {
        tb_gui_drag_end(gui, dropped);
    }
    return true;
}

void tb_gui_drag_focus_moved(tb_gui *gui)
{
    struct tb_gui_drag_state *const state = gui->drag;

    if (state == NULL || !state->active || !state->carried)
    {
        return;
    }
    tb_gui_drag_set_over(gui, gui->focus);
    if (state->active)
    {
        (void)tb_gui_drag_send(gui, state->over, TB_GUI_EVENT_DRAG_MOTION, true, false);
    }
}

bool tb_gui_drag_navigate(tb_gui *gui, tb_gui_nav action)
{
    struct tb_gui_drag_state *const state = gui->drag;
    bool dropped = false;

    if (state == NULL || !state->active || !state->carried ||
        (action != TB_GUI_NAV_ACCEPT && action != TB_GUI_NAV_BACK))
    {
        return false;
    }
    if (action == TB_GUI_NAV_ACCEPT)
    {
        tb_gui_drag_set_over(gui, gui->focus);
        if (state->active)
        {
            dropped = tb_gui_drag_send(gui, state->over, TB_GUI_EVENT_DROP, true, false);
        }
    }
    if (state->active)
    {
        tb_gui_drag_end(gui, dropped);
    }
    return true;
}

bool tb_gui_drag_escape(tb_gui *gui)
{
    if (gui->drag == NULL || !gui->drag->active)
    {
        return false;
    }
    tb_gui_drag_end(gui, false);
    return true;
}

void tb_gui_drag_forget(tb_gui *gui, tb_widget widget)
{
    struct tb_gui_drag_state *const state = gui->drag;

    if (state == NULL)
    {
        return;
    }
    tb_gui_drag_source *const source = tb_gui_drag_source_of(gui, widget);
    if (source != NULL)
    {
        tb_gui_drag_remove_source(gui, source);
    }
    if (tb_widget_equal(state->over, widget))
    {
        state->over = TB_WIDGET_NONE;
    }
    if (state->active && tb_widget_equal(state->drag.source, widget))
    {
        /* Its source is gone: nothing is left to tell, nor to carry. */
        state->drag.source = TB_WIDGET_NONE;
        tb_gui_drag_end(gui, false);
    }
}

/* ---------------------------------------------------------------------------
 * The label beside the mouse.
 * ------------------------------------------------------------------------- */

/* Where what is dragged is drawn from: the mouse, or the far corner of the
 * widget a carried drag is over. */
static tb_vec2 tb_gui_drag_anchor(tb_gui *gui, const struct tb_gui_drag_state *state)
{
    const tb_gui_node *const over = state->carried ? tb_gui_node_of(state->over) : NULL;

    if (over != NULL && over->shown)
    {
        return TB_LITERAL(tb_vec2){over->rect.x + over->rect.width * 0.5f,
                                   over->rect.y + over->rect.height * 0.5f};
    }
    return gui->mouse;
}

void tb_gui_drag_draw(tb_gui *gui, int32_t layer)
{
    const struct tb_gui_drag_state *const state = gui->drag;

    if (state == NULL || !state->active ||
        (state->payload.picture == NULL && state->payload.text[0] == '\0'))
    {
        return;
    }
    const tb_widget root = tb_gui_root(gui);
    const tb_canvas_rect all = {0.0f, 0.0f, gui->view.size.x, gui->view.size.y};
    const tb_ui_theme *const palette = &gui->theme;
    const tb_vec2 anchor = tb_gui_drag_anchor(gui, state);
    const tb_gui_text_block block = {.text = tb_text_from_cstr(state->payload.text),
                                     .anchor = TB_GUI_ANCHOR_CENTER};
    const tb_vec2 text = tb_gui_measure_text(gui, &block);
    const bool pictured = state->payload.picture != NULL;
    tb_canvas_rect label = {
        anchor.x + TB_GUI_DRAG_LABEL_OFFSET, anchor.y + TB_GUI_DRAG_LABEL_OFFSET,
        pictured ? state->payload.picture_size.x : text.x + 2.0f * TB_GUI_DRAG_LABEL_PADDING_X,
        pictured ? state->payload.picture_size.y : text.y + 2.0f * TB_GUI_DRAG_LABEL_PADDING_Y};
    tb_gui_paint paint = {.gui = gui, .widget = root, .rect = all, .clip = all, .layer = layer};

    /* Kept inside the GUI, as a tooltip is. */
    if (label.x + label.width > all.width)
    {
        label.x = anchor.x - TB_GUI_DRAG_LABEL_OFFSET - label.width;
    }
    if (label.y + label.height > all.height)
    {
        label.y = anchor.y - TB_GUI_DRAG_LABEL_OFFSET - label.height;
    }
    if (pictured)
    {
        state->payload.picture(&paint, label, &state->drag, state->payload.user);
        return;
    }
    tb_gui_paint_fill(&paint, label, TB_GUI_DRAG_LABEL_RADIUS, palette->colors[TB_UI_COLOR_POPUP]);
    tb_gui_paint_outline(&paint, label, TB_GUI_DRAG_LABEL_RADIUS, palette->border,
                         palette->colors[TB_UI_COLOR_ACCENT]);
    tb_gui_paint_text(&paint, &block, label, palette->colors[TB_UI_COLOR_TEXT]);
}
