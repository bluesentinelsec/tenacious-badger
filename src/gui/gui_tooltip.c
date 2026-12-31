/* Tooltips: text a widget is given, shown as a passive popup below the
 * mouse once the mouse has rested on the widget for a while, and hidden
 * when it moves to another widget, a button is pressed, or a key goes
 * down. A tooltip is a child of the widget it is for, never in its grid. */
#include "gui_internal.h"

#include "badger/assert.h"

#include <stddef.h>

#define TB_GUI_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* Units below the mouse a tooltip is shown, clear of the pointer. */
#define TB_GUI_TOOLTIP_DROP 20.0f
/* Ems a tooltip's text wraps at. */
#define TB_GUI_TOOLTIP_WRAP_EMS 24.0f

typedef struct tb_gui_tooltip
{
    tb_gui_string text;
    float delay;
    tb_gui_command command; /* called before it is shown for a widget */
} tb_gui_tooltip;

static const tb_widget_style_desc tb_gui_tooltip_style = {.name = "Tooltip"};

static tb_gui_text_block tb_gui_tooltip_block(tb_widget widget, const tb_gui_tooltip *tooltip)
{
    const float em = tb_gui_widget_font(widget, TB_LITERAL(tb_font_spec) TB_ZERO).size;

    return TB_LITERAL(tb_gui_text_block){.text = tb_gui_string_text(&tooltip->text),
                                         .wrap_length = em * TB_GUI_TOOLTIP_WRAP_EMS,
                                         .anchor = TB_GUI_ANCHOR_NW};
}

/* Whether it holds a card: widgets of the application's own, gridded in it. */
static bool tb_gui_tooltip_has_card(tb_widget widget)
{
    return tb_widget_alive(tb_widget_first_child(widget));
}

/* The height its text takes above its card, with the gap between them;
 * none without both. */
static float tb_gui_tooltip_heading(tb_widget widget, const tb_gui_tooltip *tooltip)
{
    const tb_gui_text_block block = tb_gui_tooltip_block(widget, tooltip);

    if (tooltip->text.length == 0 || !tb_gui_tooltip_has_card(widget))
    {
        return 0.0f;
    }
    return tb_gui_measure_block(widget, &block).y + tb_style_in(widget, 0)->padding.top;
}

static tb_vec2 tb_gui_tooltip_measure(tb_widget widget, const void *data)
{
    const tb_gui_text_block block = tb_gui_tooltip_block(widget, (const tb_gui_tooltip *)data);
    const tb_vec2 text = tb_gui_measure_block(widget, &block);

    /* Over a card, its text's height is part of its insets. */
    return tb_gui_tooltip_has_card(widget) ? TB_LITERAL(tb_vec2){text.x, 0.0f} : text;
}

static tb_gui_edges tb_gui_tooltip_insets(tb_widget widget, const void *data)
{
    const tb_style *const style = tb_style_in(widget, 0);
    const float border = style->border_width;

    return TB_LITERAL(tb_gui_edges){
        style->padding.left + border,
        style->padding.top + border + tb_gui_tooltip_heading(widget, (const tb_gui_tooltip *)data),
        style->padding.right + border, style->padding.bottom + border};
}

static void tb_gui_tooltip_draw(tb_widget widget, const void *data, tb_gui_paint *paint)
{
    const tb_gui_text_block block = tb_gui_tooltip_block(widget, (const tb_gui_tooltip *)data);
    const tb_style *const style = tb_style_of(widget);
    const tb_canvas_rect rect = tb_gui_paint_rect(paint);
    const float border = style->border_width;
    const tb_canvas_rect inner = {
        rect.x + style->padding.left + border, rect.y + style->padding.top + border,
        rect.width - style->padding.left - style->padding.right - 2.0f * border,
        rect.height - style->padding.top - style->padding.bottom - 2.0f * border};

    tb_gui_paint_box(paint, rect, style);
    tb_gui_paint_text(paint, &block, inner, style->text_color);
}

static bool tb_gui_tooltip_set_delay(tb_widget widget, void *data, const tb_gui_value *value)
{
    tb_gui_tooltip *const tooltip = (tb_gui_tooltip *)data;

    (void)widget;
    if (value->number < 0.0f)
    {
        return false;
    }
    tooltip->delay = value->number;
    return true;
}

static bool tb_gui_tooltip_get_delay(tb_widget widget, const void *data, tb_gui_value *value)
{
    const tb_gui_tooltip *const tooltip = (const tb_gui_tooltip *)data;

    (void)widget;
    *value = tb_gui_float(tooltip->delay);
    return true;
}

static const tb_gui_property tb_gui_tooltip_properties[] = {
    {.name = "text",
     .type = TB_GUI_TYPE_TEXT,
     .offset = offsetof(tb_gui_tooltip, text),
     .flags = TB_GUI_PROPERTY_LAYOUT},
    {.name = "delay",
     .type = TB_GUI_TYPE_FLOAT,
     .get = tb_gui_tooltip_get_delay,
     .set = tb_gui_tooltip_set_delay},
    {.name = "command", .type = TB_GUI_TYPE_COMMAND, .offset = offsetof(tb_gui_tooltip, command)},
};

static const tb_widget_class tb_gui_tooltip_kind = {.name = "tooltip",
                                                    .data_size = sizeof(tb_gui_tooltip),
                                                    .properties = tb_gui_tooltip_properties,
                                                    .property_count =
                                                        TB_GUI_COUNT_OF(tb_gui_tooltip_properties),
                                                    .mouse_filter = TB_GUI_MOUSE_IGNORE,
                                                    .role = TB_GUI_ROLE_TOOLTIP,
                                                    .measure = tb_gui_tooltip_measure,
                                                    .insets = tb_gui_tooltip_insets,
                                                    .draw = tb_gui_tooltip_draw,
                                                    .style = &tb_gui_tooltip_style};

const tb_widget_class *tb_tooltip_class(void)
{
    return &tb_gui_tooltip_kind;
}

tb_widget tb_tooltip(tb_widget widget, const tb_tooltip_desc *desc)
{
    const tb_tooltip_desc chosen = desc != NULL ? *desc : TB_LITERAL(tb_tooltip_desc){0};
    const tb_widget tooltip = tb_widget_create(widget, &tb_gui_tooltip_kind);
    const tb_gui_value text =
        tb_gui_text(tb_text_from_cstr(chosen.text != NULL ? chosen.text : ""));
    const tb_gui_value delay = tb_gui_float(chosen.delay);
    const tb_gui_value command = tb_gui_command_of(chosen.command, chosen.user);

    (void)tb_widget_set(tooltip, "text", &text);
    (void)tb_widget_set(tooltip, "delay", &delay);
    (void)tb_widget_set(tooltip, "command", &command);
    return tooltip;
}

/* The tooltip of the widget under the mouse, or of its nearest ancestor
 * that has one with text; none when there is none. */
static tb_widget tb_gui_tooltip_for(tb_gui *gui, tb_widget hovered)
{
    for (uint32_t at = hovered.index; at != TB_GUI_NO_NODE; at = tb_gui_node_at(gui, at)->parent)
    {
        for (uint32_t child = tb_gui_node_at(gui, at)->first_child; child != TB_GUI_NO_NODE;
             child = tb_gui_node_at(gui, child)->next)
        {
            const tb_gui_node *const node = tb_gui_node_at(gui, child);
            const tb_gui_tooltip *const tooltip = (const tb_gui_tooltip *)node->data;
            /* One with text, or with a card of widgets in it. */
            if (node->kind == &tb_gui_tooltip_kind && node->visible &&
                (tooltip->text.length > 0 || node->first_child != TB_GUI_NO_NODE))
            {
                return tb_gui_handle(gui, child);
            }
        }
    }
    return TB_WIDGET_NONE;
}

/* Whether a tooltip has nothing to show: no text, and no widget in it that
 * is visible. Its command hides its card for a widget that has nothing to
 * say, an empty slot. */
static bool tb_gui_tooltip_blank(tb_gui *gui, tb_widget widget)
{
    const tb_gui_node *const node = tb_gui_node_at(gui, widget.index);
    const tb_gui_tooltip *const tooltip = (const tb_gui_tooltip *)node->data;

    if (tooltip->text.length > 0)
    {
        return false;
    }
    for (uint32_t child = node->first_child; child != TB_GUI_NO_NODE;
         child = tb_gui_node_at(gui, child)->next)
    {
        if (tb_gui_node_at(gui, child)->visible)
        {
            return false;
        }
    }
    return true;
}

void tb_gui_update_tooltips(tb_gui *gui)
{
    const bool resting = gui->mouse_inside && !gui->tooltip_spent &&
                         tb_widget_alive(gui->hovered) && !tb_widget_alive(gui->pressed);
    tb_widget found = resting ? tb_gui_tooltip_for(gui, gui->hovered) : TB_WIDGET_NONE;
    /* Without a mouse resting on one, the widget the keyboard or a gamepad
     * moved the focus to shows its own, so that no tooltip needs a mouse. */
    const bool focused = !tb_widget_alive(found) && gui->focus_visible && !gui->focus_tip_spent &&
                         tb_widget_alive(gui->focus) && !tb_widget_alive(gui->pressed) &&
                         tb_gui_node_at(gui, gui->focus.index)->shown;
    if (focused)
    {
        found = tb_gui_tooltip_for(gui, gui->focus);
    }

    const tb_widget owner = focused ? gui->focus : gui->hovered;

    if (tb_widget_alive(gui->tooltip) && !tb_widget_equal(found, gui->tooltip))
    {
        const tb_widget shown = gui->tooltip;
        gui->tooltip = TB_WIDGET_NONE;
        gui->tooltip_owner = TB_WIDGET_NONE;
        tb_widget_close_popup(shown);
    }
    if (!tb_widget_alive(found))
    {
        gui->tooltip_owner = TB_WIDGET_NONE;
        return;
    }
    /* Asked already for this very widget, and shown, or with nothing to
     * show: nothing to do. Shown for another widget it is also the tooltip
     * of, a slot beside the last, it moves there at once and says what that
     * one has. */
    if (tb_widget_equal(owner, gui->tooltip_owner))
    {
        return;
    }
    const tb_gui_tooltip *const tooltip = (const tb_gui_tooltip *)tb_widget_data(found);
    const double delay =
        (double)(tooltip->delay > 0.0f ? tooltip->delay : gui->theme.tooltip_delay);
    if (!tb_widget_alive(gui->tooltip) &&
        gui->time - (focused ? gui->focus_time : gui->hover_time) < delay)
    {
        return;
    }
    const bool shown = tb_widget_alive(gui->tooltip);
    gui->tooltip = found;
    gui->tooltip_owner = owner;
    if (tooltip->command.callback != NULL)
    {
        tb_gui_event event = tb_gui_event_for(found, TB_GUI_EVENT_COMMAND);
        event.target = owner;
        tooltip->command.callback(&event, tooltip->command.user);
        if (!tb_widget_alive(found) || !tb_widget_alive(owner))
        {
            gui->tooltip = TB_WIDGET_NONE;
            gui->tooltip_owner = TB_WIDGET_NONE;
            return;
        }
    }
    if (tb_gui_tooltip_blank(gui, found))
    {
        /* Nothing to say of this widget: it is not asked again until the
         * mouse or the focus is on another. */
        gui->tooltip = TB_WIDGET_NONE;
        if (shown)
        {
            tb_widget_close_popup(found);
        }
        return;
    }
    if (focused)
    {
        /* Below the widget itself: there is no mouse to hang it from. */
        (void)tb_widget_popup(found,
                              TB_TEMPORARY(tb_gui_popup_options,
                                           .anchor = tb_gui_node_at(gui, gui->focus.index)->rect,
                                           .placement = TB_GUI_POPUP_BELOW, .passive = true));
        return;
    }
    (void)tb_widget_popup(
        found, TB_TEMPORARY(tb_gui_popup_options,
                            .anchor = {.x = gui->mouse.x, .y = gui->mouse.y + TB_GUI_TOOLTIP_DROP},
                            .placement = TB_GUI_POPUP_AT, .passive = true));
}

void tb_gui_register_tooltip(tb_gui *gui)
{
    (void)tb_gui_register_class(gui, &tb_gui_tooltip_kind);
}
