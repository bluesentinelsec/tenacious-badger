/* The kinds an application's windows are made of beside its fields: a
 * separator, a labeled frame, a segmented control, a surface for the 3D
 * scene, and the bars along a window's top and bottom. */
#include "gui_values.h"

#include "badger/assert.h"
#include "badger/renderer.h"

#include <stddef.h>

#define TB_GUI_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

static const char *const tb_gui_control_orient_names[] = {"horizontal", "vertical"};

/* ---------------------------------------------------------------------------
 * Separators: a line between groups of widgets.
 * ------------------------------------------------------------------------- */

typedef struct tb_gui_separator
{
    int32_t orient;
} tb_gui_separator;

enum
{
    TB_GUI_SEPARATOR_THICKNESS, /* units its line is thick */
    TB_GUI_SEPARATOR_ELEMENTS
};

static const tb_style_element tb_gui_separator_elements[TB_GUI_SEPARATOR_ELEMENTS] = {
    TB_ENTRY(TB_GUI_SEPARATOR_THICKNESS, {"thickness", TB_STYLE_NUMBER})};

/* A separator's line is its style's background. */
static const tb_widget_style_desc tb_gui_separator_style = {.name = "Separator",
                                                            .elements = tb_gui_separator_elements,
                                                            .element_count =
                                                                TB_GUI_SEPARATOR_ELEMENTS};

static float tb_gui_separator_thickness(tb_widget widget)
{
    const float thickness = tb_style_number(tb_style_in(widget, 0), TB_GUI_SEPARATOR_THICKNESS);

    return thickness > 0.0f ? thickness : 1.0f;
}

static tb_vec2 tb_gui_separator_measure(tb_widget widget, const void *data)
{
    const tb_gui_separator *const separator = (const tb_gui_separator *)data;
    const float thickness = tb_gui_separator_thickness(widget);

    return separator->orient == TB_GUI_ORIENT_HORIZONTAL ? TB_LITERAL(tb_vec2){0.0f, thickness}
                                                         : TB_LITERAL(tb_vec2){thickness, 0.0f};
}

static void tb_gui_separator_draw(tb_widget widget, const void *data, tb_gui_paint *paint)
{
    const tb_gui_separator *const separator = (const tb_gui_separator *)data;
    const tb_style *const style = tb_style_of(widget);
    const tb_canvas_rect rect = tb_gui_paint_rect(paint);
    const float thickness = tb_gui_separator_thickness(widget);
    tb_canvas_rect line = rect;

    /* The line runs the widget's length, in the middle of what it was given
     * across. */
    if (separator->orient == TB_GUI_ORIENT_HORIZONTAL)
    {
        line.y = rect.y + (rect.height - thickness) * 0.5f;
        line.height = thickness;
    }
    else
    {
        line.x = rect.x + (rect.width - thickness) * 0.5f;
        line.width = thickness;
    }
    tb_gui_paint_fill(paint, line, 0.0f, style->background);
}

static const tb_gui_property tb_gui_separator_properties[] = {
    {.name = "orient",
     .type = TB_GUI_TYPE_ENUM,
     .offset = offsetof(tb_gui_separator, orient),
     .flags = TB_GUI_PROPERTY_LAYOUT,
     .names = tb_gui_control_orient_names,
     .name_count = TB_GUI_COUNT_OF(tb_gui_control_orient_names)},
};

static const tb_widget_class tb_gui_separator_kind = {
    .name = "separator",
    .data_size = sizeof(tb_gui_separator),
    .properties = tb_gui_separator_properties,
    .property_count = TB_GUI_COUNT_OF(tb_gui_separator_properties),
    .mouse_filter = TB_GUI_MOUSE_PASS,
    .role = TB_GUI_ROLE_SEPARATOR,
    .measure = tb_gui_separator_measure,
    .draw = tb_gui_separator_draw,
    .style = &tb_gui_separator_style};

const tb_widget_class *tb_separator_class(void)
{
    return &tb_gui_separator_kind;
}

tb_widget tb_separator(tb_widget parent, const tb_separator_desc *desc)
{
    const tb_separator_desc chosen = desc != NULL ? *desc : TB_LITERAL(tb_separator_desc) TB_ZERO;
    const tb_widget widget = tb_widget_create(parent, &tb_gui_separator_kind);
    const tb_gui_value orient = tb_gui_enum((int32_t)chosen.orient);

    (void)tb_widget_set(widget, "orient", &orient);
    return widget;
}

/* ---------------------------------------------------------------------------
 * Labeled frames: a frame under a title, Tk's `labelframe`.
 * ------------------------------------------------------------------------- */

typedef struct tb_gui_labelframe
{
    tb_gui_string text;
    float padding;
} tb_gui_labelframe;

enum
{
    TB_GUI_LABELFRAME_LABEL_COLOR, /* its title */
    TB_GUI_LABELFRAME_LABEL_GAP,   /* units between the title and the box */
    TB_GUI_LABELFRAME_LABEL_INSET, /* units the title starts right of the box's edge */
    TB_GUI_LABELFRAME_ELEMENTS
};

static const tb_style_element tb_gui_labelframe_elements[TB_GUI_LABELFRAME_ELEMENTS] = {
    TB_ENTRY(TB_GUI_LABELFRAME_LABEL_COLOR, {"label_color", TB_STYLE_COLOR}),
    TB_ENTRY(TB_GUI_LABELFRAME_LABEL_GAP, {"label_gap", TB_STYLE_NUMBER}),
    TB_ENTRY(TB_GUI_LABELFRAME_LABEL_INSET, {"label_inset", TB_STYLE_NUMBER})};

static const tb_widget_style_desc tb_gui_labelframe_style = {.name = "Labelframe",
                                                             .states = TB_WIDGET_DISABLED,
                                                             .elements = tb_gui_labelframe_elements,
                                                             .element_count =
                                                                 TB_GUI_LABELFRAME_ELEMENTS};

/* The height its title takes above its box: none without a title. */
static float tb_gui_labelframe_title_height(tb_widget widget, const tb_gui_labelframe *frame)
{
    const tb_style *const style = tb_style_in(widget, 0);

    if (tb_gui_string_text(&frame->text).length == 0)
    {
        return 0.0f;
    }
    return tb_gui_values_measures(widget).line_height +
           tb_style_number(style, TB_GUI_LABELFRAME_LABEL_GAP);
}

static tb_vec2 tb_gui_labelframe_measure(tb_widget widget, const void *data)
{
    const tb_gui_labelframe *const frame = (const tb_gui_labelframe *)data;
    const tb_style *const style = tb_style_in(widget, 0);
    const tb_gui_text_block block = {.text = tb_gui_string_text(&frame->text)};
    const tb_vec2 title = tb_widget_measure_text(widget, &block);
    const float inset = tb_style_number(style, TB_GUI_LABELFRAME_LABEL_INSET);

    /* Its box holds its title's width; its insets are added around this. */
    return TB_LITERAL(tb_vec2){title.x + inset, 0.0f};
}

static tb_gui_edges tb_gui_labelframe_insets(tb_widget widget, const void *data)
{
    const tb_gui_labelframe *const frame = (const tb_gui_labelframe *)data;
    const tb_style *const style = tb_style_in(widget, 0);
    const float edge = frame->padding + style->border_width;

    return TB_LITERAL(tb_gui_edges){edge + style->padding.left,
                                    edge + style->padding.top +
                                        tb_gui_labelframe_title_height(widget, frame),
                                    edge + style->padding.right, edge + style->padding.bottom};
}

static void tb_gui_labelframe_draw(tb_widget widget, const void *data, tb_gui_paint *paint)
{
    const tb_gui_labelframe *const frame = (const tb_gui_labelframe *)data;
    const tb_style *const style = tb_style_of(widget);
    const tb_canvas_rect rect = tb_gui_paint_rect(paint);
    const float title = tb_gui_labelframe_title_height(widget, frame);
    const tb_canvas_rect box = {rect.x, rect.y + title, rect.width, rect.height - title};

    tb_gui_paint_box(paint, box, style);
    if (title > 0.0f)
    {
        const float inset = tb_style_number(style, TB_GUI_LABELFRAME_LABEL_INSET);
        const tb_gui_text_block block = {.text = tb_gui_string_text(&frame->text),
                                         .anchor = TB_GUI_ANCHOR_NW};
        tb_gui_paint_text(
            paint, &block,
            TB_LITERAL(tb_canvas_rect){rect.x + inset, rect.y, rect.width - inset, title},
            tb_style_color(style, TB_GUI_LABELFRAME_LABEL_COLOR));
    }
}

static bool tb_gui_labelframe_set_padding(tb_widget widget, void *data, const tb_gui_value *value)
{
    tb_gui_labelframe *const frame = (tb_gui_labelframe *)data;

    (void)widget;
    if (value->number < 0.0f)
    {
        return false;
    }
    frame->padding = value->number;
    return true;
}

static bool tb_gui_labelframe_get_padding(tb_widget widget, const void *data, tb_gui_value *value)
{
    const tb_gui_labelframe *const frame = (const tb_gui_labelframe *)data;

    (void)widget;
    *value = tb_gui_float(frame->padding);
    return true;
}

static const tb_gui_property tb_gui_labelframe_properties[] = {
    {.name = "text",
     .type = TB_GUI_TYPE_TEXT,
     .offset = offsetof(tb_gui_labelframe, text),
     .flags = TB_GUI_PROPERTY_LAYOUT},
    {.name = "padding",
     .type = TB_GUI_TYPE_FLOAT,
     .flags = TB_GUI_PROPERTY_LAYOUT,
     .get = tb_gui_labelframe_get_padding,
     .set = tb_gui_labelframe_set_padding},
};

static const tb_widget_class tb_gui_labelframe_kind = {
    .name = "labelframe",
    .data_size = sizeof(tb_gui_labelframe),
    .properties = tb_gui_labelframe_properties,
    .property_count = TB_GUI_COUNT_OF(tb_gui_labelframe_properties),
    .mouse_filter = TB_GUI_MOUSE_STOP,
    .role = TB_GUI_ROLE_GROUP,
    .measure = tb_gui_labelframe_measure,
    .insets = tb_gui_labelframe_insets,
    .draw = tb_gui_labelframe_draw,
    .style = &tb_gui_labelframe_style};

const tb_widget_class *tb_labelframe_class(void)
{
    return &tb_gui_labelframe_kind;
}

tb_widget tb_labelframe(tb_widget parent, const tb_labelframe_desc *desc)
{
    const tb_labelframe_desc chosen = desc != NULL ? *desc : TB_LITERAL(tb_labelframe_desc){0};
    const tb_widget widget = tb_widget_create(parent, &tb_gui_labelframe_kind);
    const tb_gui_value text =
        tb_gui_text(tb_text_from_cstr(chosen.text != NULL ? chosen.text : ""));
    const tb_gui_value padding = tb_gui_float(chosen.padding);

    (void)tb_widget_set(widget, "text", &text);
    (void)tb_widget_set(widget, "padding", &padding);
    return widget;
}

/* ---------------------------------------------------------------------------
 * Segmented controls: one of a few values, side by side in one track.
 * ------------------------------------------------------------------------- */

#define TB_GUI_SEGMENT_NONE (-1)

typedef struct tb_gui_segmented
{
    tb_gui_string values; /* a line each */
    int32_t current;      /* without a variable */
    tb_var variable;
    tb_gui_command command;
    int32_t hot; /* the segment under the mouse, or none */
} tb_gui_segmented;

enum
{
    TB_GUI_SEGMENTED_SELECTED_BACKGROUND, /* the chosen segment */
    TB_GUI_SEGMENTED_SELECTED_TEXT,       /* its text */
    TB_GUI_SEGMENTED_HOT,                 /* a segment under the mouse */
    TB_GUI_SEGMENTED_SEPARATOR,           /* the lines between segments */
    TB_GUI_SEGMENTED_INSET,               /* units between the track and the chosen segment */
    TB_GUI_SEGMENTED_ELEMENTS
};

static const tb_style_element tb_gui_segmented_elements[TB_GUI_SEGMENTED_ELEMENTS] = {
    TB_ENTRY(TB_GUI_SEGMENTED_SELECTED_BACKGROUND, {"selected_background", TB_STYLE_COLOR}),
    TB_ENTRY(TB_GUI_SEGMENTED_SELECTED_TEXT, {"selected_text_color", TB_STYLE_COLOR}),
    TB_ENTRY(TB_GUI_SEGMENTED_HOT, {"hot_color", TB_STYLE_COLOR}),
    TB_ENTRY(TB_GUI_SEGMENTED_SEPARATOR, {"separator_color", TB_STYLE_COLOR}),
    TB_ENTRY(TB_GUI_SEGMENTED_INSET, {"inset", TB_STYLE_NUMBER})};

static const tb_widget_style_desc tb_gui_segmented_style = {.name = "Segmented",
                                                            .states = TB_GUI_VALUES_STATES,
                                                            .elements = tb_gui_segmented_elements,
                                                            .element_count =
                                                                TB_GUI_SEGMENTED_ELEMENTS};

static int32_t tb_gui_segmented_count(const tb_gui_segmented *control)
{
    const tb_text values = tb_gui_string_text(&control->values);
    int32_t count = values.length > 0 ? 1 : 0;

    for (size_t at = 0; at < values.length; at++)
    {
        if (values.bytes[at] == '\n')
        {
            count++;
        }
    }
    return count;
}

static tb_text tb_gui_segmented_value(const tb_gui_segmented *control, int32_t index)
{
    const tb_text values = tb_gui_string_text(&control->values);
    size_t begin = 0;
    int32_t line = 0;

    for (size_t at = 0; at <= values.length; at++)
    {
        if (at == values.length || values.bytes[at] == '\n')
        {
            if (line == index)
            {
                return tb_text_make(values.bytes + begin, at - begin);
            }
            line++;
            begin = at + 1;
        }
    }
    return tb_text_make("", 0);
}

/* The segment chosen, or none: a text variable's by its value, any other's
 * by its index. */
static int32_t tb_gui_segmented_chosen(const tb_gui_segmented *control)
{
    const int32_t count = tb_gui_segmented_count(control);
    int32_t index = control->current;

    if (tb_var_alive(control->variable) && tb_var_type(control->variable) == TB_GUI_TYPE_TEXT)
    {
        const tb_text held = tb_var_get_text(control->variable);
        index = TB_GUI_SEGMENT_NONE;
        for (int32_t at = 0; at < count; at++)
        {
            if (tb_text_equal(tb_gui_segmented_value(control, at), held))
            {
                index = at;
                break;
            }
        }
    }
    else if (tb_var_alive(control->variable))
    {
        index = tb_var_get_int(control->variable);
    }
    return index >= 0 && index < count ? index : TB_GUI_SEGMENT_NONE;
}

/* Choose a segment, as a program does: whether the choice changed. */
static bool tb_gui_segmented_set(tb_gui_segmented *control, int32_t index)
{
    const int32_t before = tb_gui_segmented_chosen(control);

    if (index < 0 || index >= tb_gui_segmented_count(control))
    {
        return false;
    }
    if (!tb_var_alive(control->variable))
    {
        control->current = index;
    }
    else if (tb_var_type(control->variable) == TB_GUI_TYPE_TEXT)
    {
        (void)tb_gui_var_set_span(control->variable, tb_gui_segmented_value(control, index));
    }
    else
    {
        (void)tb_var_set_int(control->variable, index);
    }
    return tb_gui_segmented_chosen(control) != before;
}

/* Choose a segment from input. */
static void tb_gui_segmented_choose(tb_widget widget, tb_gui_segmented *control, int32_t index)
{
    if (tb_gui_segmented_set(control, index))
    {
        tb_gui_values_changed(widget, control->command);
    }
}

/* The widest of its values' texts: every segment is as wide. */
static float tb_gui_segmented_text_width(tb_widget widget, const tb_gui_segmented *control)
{
    const int32_t count = tb_gui_segmented_count(control);
    float widest = 0.0f;

    for (int32_t index = 0; index < count; index++)
    {
        const tb_gui_text_block block = {.text = tb_gui_segmented_value(control, index)};
        const float width = tb_widget_measure_text(widget, &block).x;
        widest = width > widest ? width : widest;
    }
    return widest;
}

static tb_vec2 tb_gui_segmented_measure(tb_widget widget, const void *data)
{
    const tb_gui_segmented *const control = (const tb_gui_segmented *)data;
    const tb_style *const style = tb_style_in(widget, 0);
    const tb_gui_edges padding = style->padding;
    const float segment =
        tb_gui_segmented_text_width(widget, control) + padding.left + padding.right;

    return TB_LITERAL(tb_vec2){segment * (float)tb_gui_segmented_count(control),
                               tb_gui_values_measures(widget).line_height + padding.top +
                                   padding.bottom};
}

/* A segment's rectangle: the track shared out evenly. */
static tb_canvas_rect tb_gui_segmented_rect(const tb_gui_segmented *control, tb_canvas_rect rect,
                                            int32_t index)
{
    const int32_t count = tb_gui_segmented_count(control);
    const float width = count > 0 ? rect.width / (float)count : rect.width;

    return TB_LITERAL(tb_canvas_rect){rect.x + width * (float)index, rect.y, width, rect.height};
}

/* The segment at a point of the widget, in units from its left; none
 * outside it. */
static int32_t tb_gui_segmented_at(tb_widget widget, const tb_gui_segmented *control, float local)
{
    const tb_canvas_rect rect = tb_widget_rect(widget);
    const int32_t count = tb_gui_segmented_count(control);

    if (count == 0 || !(rect.width > 0.0f) || local < 0.0f || local >= rect.width)
    {
        return TB_GUI_SEGMENT_NONE;
    }
    const int32_t index = (int32_t)(local / (rect.width / (float)count));
    return index < count ? index : count - 1;
}

static void tb_gui_segmented_draw(tb_widget widget, const void *data, tb_gui_paint *paint)
{
    const tb_gui_segmented *const control = (const tb_gui_segmented *)data;
    const tb_style *const style = tb_style_of(widget);
    const tb_canvas_rect rect = tb_gui_paint_rect(paint);
    const int32_t count = tb_gui_segmented_count(control);
    const int32_t chosen = tb_gui_segmented_chosen(control);
    const float inset = tb_style_number(style, TB_GUI_SEGMENTED_INSET);
    const float inner_radius = style->radius > inset ? style->radius - inset : 0.0f;
    const bool disabled = (tb_widget_state(widget) & TB_WIDGET_DISABLED) != 0;

    tb_gui_paint_box(paint, rect, style);
    for (int32_t index = 0; index < count; index++)
    {
        const tb_canvas_rect segment = tb_gui_segmented_rect(control, rect, index);
        const tb_canvas_rect pill = {segment.x + inset, segment.y + inset,
                                     segment.width - 2.0f * inset, segment.height - 2.0f * inset};
        const tb_gui_text_block block = {.text = tb_gui_segmented_value(control, index),
                                         .anchor = TB_GUI_ANCHOR_CENTER};
        tb_vec4 text = style->text_color;

        if (index == chosen)
        {
            tb_gui_paint_fill(paint, pill, inner_radius,
                              tb_style_color(style, TB_GUI_SEGMENTED_SELECTED_BACKGROUND));
            text = disabled ? text : tb_style_color(style, TB_GUI_SEGMENTED_SELECTED_TEXT);
        }
        else if (index == control->hot && !disabled)
        {
            tb_gui_paint_fill(paint, pill, inner_radius,
                              tb_style_color(style, TB_GUI_SEGMENTED_HOT));
        }
        /* A line between two segments neither of which is chosen. */
        if (index > 0 && index != chosen && index - 1 != chosen)
        {
            const float quarter = segment.height * 0.25f;
            tb_gui_paint_line(paint, TB_LITERAL(tb_vec2){segment.x, segment.y + quarter},
                              TB_LITERAL(tb_vec2){segment.x, segment.y + segment.height - quarter},
                              style->border_width > 0.0f ? style->border_width : 1.0f,
                              tb_style_color(style, TB_GUI_SEGMENTED_SEPARATOR));
        }
        tb_gui_paint_text(paint, &block, segment, text);
    }
}

/* Step the choice with an arrow, Home or End: whether the key was one. */
static bool tb_gui_segmented_key(tb_widget widget, tb_gui_segmented *control, tb_key key)
{
    const int32_t count = tb_gui_segmented_count(control);
    const int32_t chosen = tb_gui_segmented_chosen(control);
    int32_t next = chosen;

    if (count == 0)
    {
        return false;
    }
    if (key == TB_KEY_LEFT)
    {
        next = next > 0 ? next - 1 : 0;
    }
    else if (key == TB_KEY_RIGHT)
    {
        next = next + 1 < count ? next + 1 : count - 1;
    }
    else if (key == TB_KEY_HOME)
    {
        next = 0;
    }
    else if (key == TB_KEY_END)
    {
        next = count - 1;
    }
    else
    {
        return false;
    }
    tb_gui_segmented_choose(widget, control, next);
    return true;
}

static bool tb_gui_segmented_event(tb_widget widget, void *data, const tb_gui_event *event)
{
    tb_gui_segmented *const control = (tb_gui_segmented *)data;

    switch (event->kind)
    {
    case TB_GUI_EVENT_PRESS:
        if (event->button == TB_MOUSE_BUTTON_LEFT)
        {
            const int32_t index = tb_gui_segmented_at(widget, control, event->local.x);
            if (index != TB_GUI_SEGMENT_NONE)
            {
                tb_gui_segmented_choose(widget, control, index);
            }
        }
        return true;
    case TB_GUI_EVENT_ENTER:
    case TB_GUI_EVENT_MOTION:
        control->hot = tb_gui_segmented_at(widget, control, event->local.x);
        return true;
    case TB_GUI_EVENT_LEAVE:
        control->hot = TB_GUI_SEGMENT_NONE;
        return true;
    case TB_GUI_EVENT_KEY:
        return tb_gui_values_plain(event) && tb_gui_segmented_key(widget, control, event->key);
    case TB_GUI_EVENT_RELEASE:
    case TB_GUI_EVENT_CLICK:
    case TB_GUI_EVENT_DOUBLE_CLICK:
    case TB_GUI_EVENT_WHEEL:
    case TB_GUI_EVENT_TEXT:
    case TB_GUI_EVENT_FOCUS_IN:
    case TB_GUI_EVENT_FOCUS_OUT:
    case TB_GUI_EVENT_RESIZE:
    case TB_GUI_EVENT_COMMAND:
    case TB_GUI_EVENT_CHANGED:
    case TB_GUI_EVENT_VALIDATE:
    case TB_GUI_EVENT_POPUP_CLOSE:
    case TB_GUI_EVENT_BACK:
    case TB_GUI_EVENT_DRAG_ENTER:
    case TB_GUI_EVENT_DRAG_MOTION:
    case TB_GUI_EVENT_DRAG_LEAVE:
    case TB_GUI_EVENT_DROP:
    case TB_GUI_EVENT_DRAG_END:
    case TB_GUI_EVENT_COUNT:
        break;
    }
    return false;
}

static bool tb_gui_segmented_get_current(tb_widget widget, const void *data, tb_gui_value *value)
{
    (void)widget;
    *value = tb_gui_int(tb_gui_segmented_chosen((const tb_gui_segmented *)data));
    return true;
}

static bool tb_gui_segmented_set_current(tb_widget widget, void *data, const tb_gui_value *value)
{
    tb_gui_segmented *const control = (tb_gui_segmented *)data;

    (void)widget;
    if (value->integer == TB_GUI_SEGMENT_NONE && !tb_var_alive(control->variable))
    {
        control->current = TB_GUI_SEGMENT_NONE;
        return true;
    }
    if (value->integer < 0 || value->integer >= tb_gui_segmented_count(control))
    {
        return false;
    }
    (void)tb_gui_segmented_set(control, value->integer);
    return true;
}

static bool tb_gui_segmented_get_variable(tb_widget widget, const void *data, tb_gui_value *value)
{
    const tb_gui_segmented *const control = (const tb_gui_segmented *)data;

    (void)widget;
    *value = tb_gui_variable(control->variable);
    return true;
}

static bool tb_gui_segmented_set_variable(tb_widget widget, void *data, const tb_gui_value *value)
{
    tb_gui_segmented *const control = (tb_gui_segmented *)data;

    if (!tb_gui_var_of_widget(widget, value->variable))
    {
        return false;
    }
    control->variable = value->variable;
    return true;
}

static void tb_gui_segmented_init(tb_widget widget, void *data)
{
    tb_gui_segmented *const control = (tb_gui_segmented *)data;

    (void)widget;
    control->current = TB_GUI_SEGMENT_NONE;
    control->hot = TB_GUI_SEGMENT_NONE;
}

static const tb_gui_property tb_gui_segmented_properties[] = {
    {.name = "values",
     .type = TB_GUI_TYPE_TEXT,
     .offset = offsetof(tb_gui_segmented, values),
     .flags = TB_GUI_PROPERTY_LAYOUT},
    {.name = "variable",
     .type = TB_GUI_TYPE_VARIABLE,
     .get = tb_gui_segmented_get_variable,
     .set = tb_gui_segmented_set_variable},
    {.name = "current",
     .type = TB_GUI_TYPE_INT,
     .get = tb_gui_segmented_get_current,
     .set = tb_gui_segmented_set_current},
    {.name = "command", .type = TB_GUI_TYPE_COMMAND, .offset = offsetof(tb_gui_segmented, command)},
};

static const tb_widget_class tb_gui_segmented_kind = {
    .name = "segmented",
    .data_size = sizeof(tb_gui_segmented),
    .properties = tb_gui_segmented_properties,
    .property_count = TB_GUI_COUNT_OF(tb_gui_segmented_properties),
    .flags = TB_WIDGET_CLASS_FOCUSABLE,
    .mouse_filter = TB_GUI_MOUSE_STOP,
    .role = TB_GUI_ROLE_TAB_LIST,
    .init = tb_gui_segmented_init,
    .measure = tb_gui_segmented_measure,
    .draw = tb_gui_segmented_draw,
    .event = tb_gui_segmented_event,
    .style = &tb_gui_segmented_style};

const tb_widget_class *tb_segmented_class(void)
{
    return &tb_gui_segmented_kind;
}

static tb_gui_segmented *tb_gui_segmented_of(tb_widget widget)
{
    return (tb_gui_segmented *)(tb_widget_class_of(widget) == &tb_gui_segmented_kind
                                    ? tb_widget_data(widget)
                                    : NULL);
}

tb_widget tb_segmented(tb_widget parent, const tb_segmented_desc *desc)
{
    const tb_segmented_desc chosen = desc != NULL ? *desc : TB_LITERAL(tb_segmented_desc){0};
    const tb_widget widget = tb_widget_create(parent, &tb_gui_segmented_kind);
    const tb_gui_value values =
        tb_gui_text(tb_text_from_cstr(chosen.values != NULL ? chosen.values : ""));
    const tb_gui_value variable = tb_gui_variable(chosen.variable);
    const tb_gui_value command = tb_gui_command_of(chosen.command, chosen.user);

    (void)tb_widget_set(widget, "values", &values);
    (void)tb_widget_set(widget, "variable", &variable);
    if (!tb_var_alive(chosen.variable))
    {
        const tb_gui_value current = tb_gui_int((int32_t)chosen.current);
        (void)tb_widget_set(widget, "current", &current);
    }
    (void)tb_widget_set(widget, "command", &command);
    return widget;
}

size_t tb_segmented_current(tb_widget widget)
{
    const tb_gui_segmented *const control = tb_gui_segmented_of(widget);
    const int32_t chosen = control != NULL ? tb_gui_segmented_chosen(control) : TB_GUI_SEGMENT_NONE;

    return chosen == TB_GUI_SEGMENT_NONE ? SIZE_MAX : (size_t)chosen;
}

bool tb_segmented_select(tb_widget widget, size_t index)
{
    tb_gui_segmented *const control = tb_gui_segmented_of(widget);

    if (control == NULL || index >= (size_t)tb_gui_segmented_count(control))
    {
        return false;
    }
    (void)tb_gui_segmented_set(control, (int32_t)index);
    return true;
}

/* ---------------------------------------------------------------------------
 * Surfaces: a rectangle the renderer draws the 3D scene in.
 * ------------------------------------------------------------------------- */

/* How near the camera's plane a point of the scene still has a place in
 * the picture, and the units between a surface's edges and what is laid
 * out over it. */
#define TB_GUI_SURFACE_NEAREST 1.0e-5f
#define TB_GUI_SURFACE_INSET 8.0f

typedef struct tb_gui_surface
{
    float width;
    float height;
    tb_surface_draw *draw; /* paints over the scene; NULL for none */
    void *user;
    tb_widget overlay; /* the frame widgets are laid out in over the scene */
} tb_gui_surface;

/* A surface's style: its border and its focus ring, around the scene. It
 * has no fill, which would cover what it shows. */
static const tb_widget_style_desc tb_gui_surface_style = {
    .name = "Surface", .states = TB_WIDGET_FOCUSED | TB_WIDGET_DISABLED};

static tb_vec2 tb_gui_surface_measure(tb_widget widget, const void *data)
{
    const tb_gui_surface *const surface = (const tb_gui_surface *)data;

    (void)widget;
    return TB_LITERAL(tb_vec2){surface->width, surface->height};
}

static void tb_gui_surface_draw(tb_widget widget, const void *data, tb_gui_paint *paint)
{
    const tb_gui_surface *const surface = (const tb_gui_surface *)data;
    const tb_style *const style = tb_style_of(widget);
    const tb_canvas_rect rect = tb_gui_paint_rect(paint);

    /* Over the scene, and under the border and the widgets in it. */
    if (surface->draw != NULL)
    {
        surface->draw(widget, paint, surface->user);
    }
    if (style->border_width > 0.0f)
    {
        tb_gui_paint_outline(paint, rect, style->radius, style->border_width, style->border_color);
    }
    if (style->focus_width > 0.0f)
    {
        tb_gui_paint_outline(paint, rect, style->radius, style->focus_width, style->focus_color);
    }
}

static bool tb_gui_surface_set_size(float *slot, const tb_gui_value *value)
{
    if (value->number < 0.0f)
    {
        return false;
    }
    *slot = value->number;
    return true;
}

static bool tb_gui_surface_set_width(tb_widget widget, void *data, const tb_gui_value *value)
{
    tb_gui_surface *const surface = (tb_gui_surface *)data;

    (void)widget;
    return tb_gui_surface_set_size(&surface->width, value);
}

static bool tb_gui_surface_get_width(tb_widget widget, const void *data, tb_gui_value *value)
{
    const tb_gui_surface *const surface = (const tb_gui_surface *)data;

    (void)widget;
    *value = tb_gui_float(surface->width);
    return true;
}

static bool tb_gui_surface_set_height(tb_widget widget, void *data, const tb_gui_value *value)
{
    tb_gui_surface *const surface = (tb_gui_surface *)data;

    (void)widget;
    return tb_gui_surface_set_size(&surface->height, value);
}

static bool tb_gui_surface_get_height(tb_widget widget, const void *data, tb_gui_value *value)
{
    const tb_gui_surface *const surface = (const tb_gui_surface *)data;

    (void)widget;
    *value = tb_gui_float(surface->height);
    return true;
}

static const tb_gui_property tb_gui_surface_properties[] = {
    {.name = "width",
     .type = TB_GUI_TYPE_FLOAT,
     .flags = TB_GUI_PROPERTY_LAYOUT,
     .get = tb_gui_surface_get_width,
     .set = tb_gui_surface_set_width},
    {.name = "height",
     .type = TB_GUI_TYPE_FLOAT,
     .flags = TB_GUI_PROPERTY_LAYOUT,
     .get = tb_gui_surface_get_height,
     .set = tb_gui_surface_set_height},
};

static const tb_widget_class tb_gui_surface_kind = {
    .name = "surface",
    .data_size = sizeof(tb_gui_surface),
    .properties = tb_gui_surface_properties,
    .property_count = TB_GUI_COUNT_OF(tb_gui_surface_properties),
    .flags = TB_WIDGET_CLASS_FOCUS_ON_CLICK | TB_WIDGET_CLASS_NOT_TYPED,
    .mouse_filter = TB_GUI_MOUSE_STOP,
    .role = TB_GUI_ROLE_CANVAS,
    .measure = tb_gui_surface_measure,
    .draw = tb_gui_surface_draw,
    .style = &tb_gui_surface_style};

const tb_widget_class *tb_surface_class(void)
{
    return &tb_gui_surface_kind;
}

tb_widget tb_surface(tb_widget parent, const tb_surface_desc *desc)
{
    const tb_surface_desc chosen = desc != NULL ? *desc : TB_LITERAL(tb_surface_desc){0};
    const tb_widget widget = tb_widget_create(parent, &tb_gui_surface_kind);
    const tb_gui_value width = tb_gui_float(chosen.width);
    const tb_gui_value height = tb_gui_float(chosen.height);

    tb_gui_surface *const surface =
        (tb_gui_surface *)(tb_widget_alive(widget) ? tb_widget_data(widget) : NULL);

    (void)tb_widget_set(widget, "width", &width);
    (void)tb_widget_set(widget, "height", &height);
    if (surface != NULL)
    {
        surface->draw = chosen.draw;
        surface->user = chosen.user;
    }
    return widget;
}

static tb_gui_surface *tb_gui_surface_of(tb_widget widget)
{
    return (tb_gui_surface *)(tb_widget_class_of(widget) == &tb_gui_surface_kind
                                  ? tb_widget_data(widget)
                                  : NULL);
}

bool tb_surface_set_draw(tb_widget surface, tb_surface_draw *draw, void *user)
{
    tb_gui_surface *const data = tb_gui_surface_of(surface);

    if (data == NULL)
    {
        return false;
    }
    data->draw = draw;
    data->user = user;
    return true;
}

bool tb_surface_place(tb_widget surface, const tb_camera *camera, tb_vec3 point, tb_vec2 *position)
{
    const tb_canvas_rect rect = tb_widget_rect(surface);

    TB_ASSERT(camera != NULL);
    TB_ASSERT(position != NULL);
    *position = TB_LITERAL(tb_vec2){0};
    if (tb_gui_surface_of(surface) == NULL || !(rect.width > 0.0f) || !(rect.height > 0.0f))
    {
        return false;
    }
    const tb_mat4 projection = tb_camera_projection_of(camera, rect.width / rect.height);
    const tb_vec4 seen = tb_mat4_transform(tb_mat4_mul(projection, tb_camera_view(camera)),
                                           tb_vec4_from_vec3(point, 1.0f));
    /* Behind the camera, or in its plane: it has no place in the picture. */
    if (!(seen.w > TB_GUI_SURFACE_NEAREST))
    {
        return false;
    }
    position->x = rect.x + (seen.x / seen.w * 0.5f + 0.5f) * rect.width;
    position->y = rect.y + (0.5f - seen.y / seen.w * 0.5f) * rect.height;
    return true;
}

tb_widget tb_surface_overlay(tb_widget surface)
{
    tb_gui_surface *const data = tb_gui_surface_of(surface);

    if (data == NULL)
    {
        return TB_WIDGET_NONE;
    }
    if (tb_widget_alive(data->overlay))
    {
        return data->overlay;
    }
    const tb_widget overlay =
        tb_frame(surface, TB_TEMPORARY(tb_frame_desc, .padding = TB_GUI_SURFACE_INSET));
    /* Seen through by the eye, a frame without a background, and by the
     * mouse: only the widgets in it are found. */
    tb_widget_set_mouse_filter(overlay, TB_GUI_MOUSE_IGNORE);
    (void)tb_grid(overlay, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_NSEW));
    (void)tb_grid_column_configure(surface, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_row_configure(surface, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    data->overlay = overlay;
    return overlay;
}

bool tb_surface_show(tb_widget surface, tb_renderer *renderer)
{
    TB_ASSERT(renderer != NULL);
    if (tb_widget_class_of(surface) != &tb_gui_surface_kind || !tb_widget_visible(surface))
    {
        tb_renderer_set_camera_rect(renderer, 0.0f, 0.0f, 0.0f, 0.0f);
        return false;
    }
    const tb_gui *const gui = surface.gui;
    const tb_canvas_rect rect = tb_widget_rect(surface);
    /* The GUI's units to the viewport's: by the pixels a unit of each. In
     * the viewport's target, a pixel is a unit of the viewport's already. */
    tb_vec2 scale = {gui->view.scale, gui->view.scale};

    if (gui->view.target != TB_CANVAS_TARGET_VIEWPORT && gui->viewport.scale.x > 0.0f &&
        gui->viewport.scale.y > 0.0f)
    {
        scale.x = gui->view.scale / gui->viewport.scale.x;
        scale.y = gui->view.scale / gui->viewport.scale.y;
    }
    tb_renderer_set_camera_rect(renderer, rect.x * scale.x, rect.y * scale.y, rect.width * scale.x,
                                rect.height * scale.y);
    return rect.width > 0.0f && rect.height > 0.0f;
}

tb_vec2 tb_surface_point(tb_widget surface, tb_vec2 position)
{
    const tb_canvas_rect rect = tb_widget_rect(surface);

    if (!(rect.width > 0.0f) || !(rect.height > 0.0f))
    {
        return TB_LITERAL(tb_vec2){0.0f, 0.0f};
    }
    return TB_LITERAL(tb_vec2){(position.x - rect.x) / rect.width * 2.0f - 1.0f,
                               1.0f - (position.y - rect.y) / rect.height * 2.0f};
}

float tb_surface_aspect(tb_widget surface)
{
    const tb_canvas_rect rect = tb_widget_rect(surface);

    return rect.width > 0.0f && rect.height > 0.0f ? rect.width / rect.height : 1.0f;
}

/* ---------------------------------------------------------------------------
 * Bars: frames along a window's top and bottom, by their styles.
 * ------------------------------------------------------------------------- */

static tb_widget tb_gui_make_bar(tb_widget parent, const char *style)
{
    const tb_widget bar = tb_frame(parent, TB_TEMPORARY(tb_frame_desc, .background = true));

    tb_widget_set_style(bar, style);
    return bar;
}

tb_widget tb_toolbar(tb_widget parent)
{
    const tb_widget bar = tb_gui_make_bar(parent, "Toolbar.Frame");

    (void)tb_widget_set_role(bar, TB_GUI_ROLE_TOOL_BAR);
    return bar;
}

tb_widget tb_statusbar(tb_widget parent)
{
    const tb_widget bar = tb_gui_make_bar(parent, "Statusbar.Frame");

    (void)tb_widget_set_role(bar, TB_GUI_ROLE_STATUS_BAR);
    return bar;
}

void tb_gui_register_controls(tb_gui *gui)
{
    (void)tb_gui_register_class(gui, &tb_gui_separator_kind);
    (void)tb_gui_register_class(gui, &tb_gui_labelframe_kind);
    (void)tb_gui_register_class(gui, &tb_gui_segmented_kind);
    (void)tb_gui_register_class(gui, &tb_gui_surface_kind);
}
