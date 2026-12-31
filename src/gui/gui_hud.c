/* What a game's heads-up display is made of beyond bars and labels: the
 * radial kind, a ring filled round as far as its value, for cooldowns and
 * charges; and the toasts kind, a place where notices come, stay a while
 * and go by themselves. */
#include "gui_internal.h"
#include "gui_values.h"

#include "badger/assert.h"

#include <math.h>
#include <stddef.h>

#define TB_GUI_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* ---------------------------------------------------------------------------
 * Radial indicators.
 * ------------------------------------------------------------------------- */

typedef struct tb_gui_radial
{
    float value; /* without a variable */
    float maximum;
    tb_var variable;
    float size;
    float thickness;
    bool drains;
} tb_gui_radial;

#define TB_GUI_RADIAL_SIZE 48.0f
#define TB_GUI_RADIAL_THICKNESS 0.1f

enum
{
    TB_GUI_RADIAL_TROUGH, /* the ring all the way round */
    TB_GUI_RADIAL_FILL,   /* as far as its value */
    TB_GUI_RADIAL_ELEMENTS
};

static const tb_style_element tb_gui_radial_elements[TB_GUI_RADIAL_ELEMENTS] = {
    TB_ENTRY(TB_GUI_RADIAL_TROUGH, {"trough_color", TB_STYLE_COLOR}),
    TB_ENTRY(TB_GUI_RADIAL_FILL, {"fill_color", TB_STYLE_COLOR})};

static const tb_widget_style_desc tb_gui_radial_style = {.name = "Radial",
                                                         .states = TB_WIDGET_DISABLED,
                                                         .elements = tb_gui_radial_elements,
                                                         .element_count = TB_GUI_RADIAL_ELEMENTS};

static float tb_gui_radial_size(const tb_gui_radial *radial)
{
    return radial->size > 0.0f ? radial->size : TB_GUI_RADIAL_SIZE;
}

static float tb_gui_radial_thickness(const tb_gui_radial *radial)
{
    return radial->thickness > 0.0f ? radial->thickness
                                    : tb_gui_radial_size(radial) * TB_GUI_RADIAL_THICKNESS;
}

/* How full it is, from 0 to 1. */
static float tb_gui_radial_fraction(const tb_gui_radial *radial)
{
    const float maximum = radial->maximum > 0.0f ? radial->maximum : 1.0f;
    const float value =
        tb_var_alive(radial->variable) ? (float)tb_var_get_float(radial->variable) : radial->value;

    return fminf(fmaxf(value / maximum, 0.0f), 1.0f);
}

static tb_vec2 tb_gui_radial_measure(tb_widget widget, const void *data)
{
    const tb_gui_radial *const radial = (const tb_gui_radial *)data;
    const float inside = tb_gui_radial_size(radial) - 2.0f * tb_gui_radial_thickness(radial);

    (void)widget;
    return TB_LITERAL(tb_vec2){fmaxf(inside, 0.0f), fmaxf(inside, 0.0f)};
}

/* What is in it is placed inside its ring. */
static tb_gui_edges tb_gui_radial_insets(tb_widget widget, const void *data)
{
    const float thick = tb_gui_radial_thickness((const tb_gui_radial *)data);

    (void)widget;
    return TB_LITERAL(tb_gui_edges){thick, thick, thick, thick};
}

static void tb_gui_radial_draw(tb_widget widget, const void *data, tb_gui_paint *paint)
{
    const tb_gui_radial *const radial = (const tb_gui_radial *)data;
    const tb_style *const style = tb_style_of(widget);
    const tb_canvas_rect rect = tb_gui_paint_rect(paint);
    const float thick = tb_gui_radial_thickness(radial);
    const float reach = fminf(rect.width, rect.height) * 0.5f - thick * 0.5f;
    const tb_vec2 center = {rect.x + rect.width * 0.5f, rect.y + rect.height * 0.5f};
    const float fraction = tb_gui_radial_fraction(radial);

    tb_gui_paint_arc(paint, center, reach, 0.0f, 1.0f, thick,
                     tb_style_color(style, TB_GUI_RADIAL_TROUGH));
    if (fraction > 0.0f)
    {
        /* What is left of a cooldown is the part of the ring not yet swept:
         * it ends at the top, and shrinks toward it. */
        const float from = radial->drains ? 1.0f - fraction : 0.0f;
        const float to = radial->drains ? 1.0f : fraction;
        tb_gui_paint_arc(paint, center, reach, from, to, thick,
                         tb_style_color(style, TB_GUI_RADIAL_FILL));
    }
}

static bool tb_gui_radial_get_value(tb_widget widget, const void *data, tb_gui_value *value)
{
    const tb_gui_radial *const radial = (const tb_gui_radial *)data;

    (void)widget;
    *value = tb_gui_float(tb_var_alive(radial->variable) ? (float)tb_var_get_float(radial->variable)
                                                         : radial->value);
    return true;
}

static bool tb_gui_radial_set_value(tb_widget widget, void *data, const tb_gui_value *value)
{
    tb_gui_radial *const radial = (tb_gui_radial *)data;

    (void)widget;
    if (isnan(value->number))
    {
        return false;
    }
    if (tb_var_alive(radial->variable))
    {
        return tb_var_set_float(radial->variable, (double)value->number);
    }
    radial->value = value->number;
    return true;
}

static bool tb_gui_radial_get_variable(tb_widget widget, const void *data, tb_gui_value *value)
{
    const tb_gui_radial *const radial = (const tb_gui_radial *)data;

    (void)widget;
    *value = tb_gui_variable(radial->variable);
    return true;
}

static bool tb_gui_radial_set_variable(tb_widget widget, void *data, const tb_gui_value *value)
{
    tb_gui_radial *const radial = (tb_gui_radial *)data;

    if (!tb_gui_var_of_widget(widget, value->variable))
    {
        return false;
    }
    radial->variable = value->variable;
    return true;
}

/* A length a property holds: not negative. */
static bool tb_gui_radial_set_length(float *length, const tb_gui_value *value)
{
    if (!(value->number >= 0.0f))
    {
        return false;
    }
    *length = value->number;
    return true;
}

static bool tb_gui_radial_set_maximum(tb_widget widget, void *data, const tb_gui_value *value)
{
    tb_gui_radial *const radial = (tb_gui_radial *)data;

    (void)widget;
    return tb_gui_radial_set_length(&radial->maximum, value);
}

static bool tb_gui_radial_get_maximum(tb_widget widget, const void *data, tb_gui_value *value)
{
    const tb_gui_radial *const radial = (const tb_gui_radial *)data;

    (void)widget;
    *value = tb_gui_float(radial->maximum);
    return true;
}

static bool tb_gui_radial_set_size(tb_widget widget, void *data, const tb_gui_value *value)
{
    tb_gui_radial *const radial = (tb_gui_radial *)data;

    (void)widget;
    return tb_gui_radial_set_length(&radial->size, value);
}

static bool tb_gui_radial_get_size(tb_widget widget, const void *data, tb_gui_value *value)
{
    const tb_gui_radial *const radial = (const tb_gui_radial *)data;

    (void)widget;
    *value = tb_gui_float(radial->size);
    return true;
}

static bool tb_gui_radial_set_thickness(tb_widget widget, void *data, const tb_gui_value *value)
{
    tb_gui_radial *const radial = (tb_gui_radial *)data;

    (void)widget;
    return tb_gui_radial_set_length(&radial->thickness, value);
}

static bool tb_gui_radial_get_thickness(tb_widget widget, const void *data, tb_gui_value *value)
{
    const tb_gui_radial *const radial = (const tb_gui_radial *)data;

    (void)widget;
    *value = tb_gui_float(radial->thickness);
    return true;
}

static const tb_gui_property tb_gui_radial_properties[] = {
    {.name = "variable",
     .type = TB_GUI_TYPE_VARIABLE,
     .get = tb_gui_radial_get_variable,
     .set = tb_gui_radial_set_variable},
    {.name = "value",
     .type = TB_GUI_TYPE_FLOAT,
     .get = tb_gui_radial_get_value,
     .set = tb_gui_radial_set_value},
    {.name = "maximum",
     .type = TB_GUI_TYPE_FLOAT,
     .get = tb_gui_radial_get_maximum,
     .set = tb_gui_radial_set_maximum},
    {.name = "size",
     .type = TB_GUI_TYPE_FLOAT,
     .flags = TB_GUI_PROPERTY_LAYOUT,
     .get = tb_gui_radial_get_size,
     .set = tb_gui_radial_set_size},
    {.name = "thickness",
     .type = TB_GUI_TYPE_FLOAT,
     .flags = TB_GUI_PROPERTY_LAYOUT,
     .get = tb_gui_radial_get_thickness,
     .set = tb_gui_radial_set_thickness},
    {.name = "drains", .type = TB_GUI_TYPE_BOOL, .offset = offsetof(tb_gui_radial, drains)},
};

static const tb_widget_class tb_gui_radial_kind = {.name = "radial",
                                                   .data_size = sizeof(tb_gui_radial),
                                                   .properties = tb_gui_radial_properties,
                                                   .property_count =
                                                       TB_GUI_COUNT_OF(tb_gui_radial_properties),
                                                   .mouse_filter = TB_GUI_MOUSE_IGNORE,
                                                   .role = TB_GUI_ROLE_PROGRESS,
                                                   .measure = tb_gui_radial_measure,
                                                   .insets = tb_gui_radial_insets,
                                                   .draw = tb_gui_radial_draw,
                                                   .style = &tb_gui_radial_style};

const tb_widget_class *tb_radial_class(void)
{
    return &tb_gui_radial_kind;
}

tb_widget tb_radial(tb_widget parent, const tb_radial_desc *desc)
{
    const tb_radial_desc chosen = desc != NULL ? *desc : TB_LITERAL(tb_radial_desc) TB_ZERO;
    const tb_widget widget = tb_widget_create(parent, &tb_gui_radial_kind);
    tb_gui_radial *const radial = (tb_gui_radial *)tb_widget_data(widget);

    if (radial == NULL)
    {
        return TB_WIDGET_NONE;
    }
    radial->maximum = chosen.maximum > 0.0f ? chosen.maximum : 1.0f;
    radial->value = chosen.value;
    radial->size = chosen.size > 0.0f ? chosen.size : 0.0f;
    radial->thickness = chosen.thickness > 0.0f ? chosen.thickness : 0.0f;
    radial->drains = chosen.drains;
    if (tb_var_alive(chosen.variable))
    {
        const tb_gui_value variable = tb_gui_variable(chosen.variable);
        (void)tb_widget_set(widget, "variable", &variable);
    }
    /* What is in it sits at its middle. */
    (void)tb_grid_row_configure(widget, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_column_configure(widget, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    return widget;
}

/* ---------------------------------------------------------------------------
 * Toasts.
 * ------------------------------------------------------------------------- */

typedef struct tb_gui_toasts
{
    double seconds;
    int32_t most;
    float width;
} tb_gui_toasts;

#define TB_GUI_TOAST_SECONDS 3.0
#define TB_GUI_TOAST_MOST 5
#define TB_GUI_TOAST_WIDTH 320.0f
/* How a toast comes and goes: seconds each way, and units it slides. */
#define TB_GUI_TOAST_IN 0.2
#define TB_GUI_TOAST_OUT 0.3
#define TB_GUI_TOAST_SLIDE 24.0f
#define TB_GUI_TOAST_GAP 6.0f

static const tb_gui_property tb_gui_toasts_properties[] = {
    {.name = "width", .type = TB_GUI_TYPE_FLOAT, .offset = offsetof(tb_gui_toasts, width)},
    {.name = "most", .type = TB_GUI_TYPE_INT, .offset = offsetof(tb_gui_toasts, most)},
};

static const tb_widget_class tb_gui_toasts_kind = {.name = "toasts",
                                                   .data_size = sizeof(tb_gui_toasts),
                                                   .properties = tb_gui_toasts_properties,
                                                   .property_count =
                                                       TB_GUI_COUNT_OF(tb_gui_toasts_properties),
                                                   .mouse_filter = TB_GUI_MOUSE_IGNORE,
                                                   .role = TB_GUI_ROLE_GROUP};

static tb_gui_toasts *tb_gui_toasts_of(tb_widget widget)
{
    return (tb_gui_toasts *)(tb_widget_class_of(widget) == &tb_gui_toasts_kind
                                 ? tb_widget_data(widget)
                                 : NULL);
}

const tb_widget_class *tb_toasts_class(void)
{
    return &tb_gui_toasts_kind;
}

tb_widget tb_toasts(tb_widget parent, const tb_toasts_desc *desc)
{
    const tb_toasts_desc chosen = desc != NULL ? *desc : TB_LITERAL(tb_toasts_desc){0};
    const tb_widget widget = tb_widget_create(parent, &tb_gui_toasts_kind);
    tb_gui_toasts *const toasts = tb_gui_toasts_of(widget);

    if (toasts == NULL)
    {
        return TB_WIDGET_NONE;
    }
    toasts->seconds = chosen.seconds > 0.0 ? chosen.seconds : TB_GUI_TOAST_SECONDS;
    toasts->most = chosen.most > 0 ? chosen.most : TB_GUI_TOAST_MOST;
    toasts->width = chosen.width > 0.0f ? chosen.width : TB_GUI_TOAST_WIDTH;
    return widget;
}

/* A toast: a small card, and whether it is on its way out. */
typedef struct tb_gui_toast
{
    bool leaving;
} tb_gui_toast;

static const tb_widget_style_desc tb_gui_toast_style = {.name = "Toast"};

static tb_gui_edges tb_gui_toast_insets(tb_widget widget, const void *data)
{
    const tb_style *const style = tb_style_in(widget, 0);
    const float border = style->border_width;

    (void)data;
    return TB_LITERAL(tb_gui_edges){style->padding.left + border, style->padding.top + border,
                                    style->padding.right + border, style->padding.bottom + border};
}

static void tb_gui_toast_draw(tb_widget widget, const void *data, tb_gui_paint *paint)
{
    (void)data;
    tb_gui_paint_box(paint, tb_gui_paint_rect(paint), tb_style_of(widget));
}

static const tb_widget_class tb_gui_toast_kind = {.name = "toast",
                                                  .data_size = sizeof(tb_gui_toast),
                                                  .mouse_filter = TB_GUI_MOUSE_IGNORE,
                                                  .role = TB_GUI_ROLE_LABEL,
                                                  .insets = tb_gui_toast_insets,
                                                  .draw = tb_gui_toast_draw,
                                                  .style = &tb_gui_toast_style};

static tb_gui_toast *tb_gui_toast_of(tb_widget widget)
{
    return (tb_gui_toast *)(tb_widget_class_of(widget) == &tb_gui_toast_kind
                                ? tb_widget_data(widget)
                                : NULL);
}

size_t tb_toasts_count(tb_widget widget)
{
    size_t count = 0;

    if (tb_gui_toasts_of(widget) == NULL)
    {
        return 0;
    }
    /* Only its toasts: a widget the application put in the place is none. */
    for (tb_widget child = tb_widget_first_child(widget); tb_widget_alive(child);
         child = tb_widget_next_sibling(child))
    {
        count += tb_gui_toast_of(child) != NULL ? 1u : 0u;
    }
    return count;
}

/* A toast has gone: it is destroyed, and its row is empty. */
static void tb_gui_toast_gone(tb_widget widget, bool finished, void *user)
{
    (void)user;
    if (finished)
    {
        tb_widget_destroy(widget);
    }
}

bool tb_toast_dismiss(tb_widget toast)
{
    tb_gui_toast *const data = tb_gui_toast_of(toast);

    if (data == NULL)
    {
        return false;
    }
    data->leaving = true;
    /* In place of the fade it was waiting for, or the one bringing it in. */
    (void)tb_widget_stop_animations(toast, false);
    return tb_animation_running(tb_widget_animate(
        toast, TB_TEMPORARY(tb_animation_desc, .property = "opacity", .to = tb_gui_float(0.0f),
                            .duration = TB_GUI_TOAST_OUT, .ease = TB_GUI_EASE_IN,
                            .done = tb_gui_toast_gone)));
}

/* A toast on its way out, sent away before its time. */
static bool tb_gui_toast_leaving(tb_widget toast)
{
    const tb_gui_toast *const data = tb_gui_toast_of(toast);

    return data == NULL || data->leaving;
}

tb_widget tb_toast(tb_widget widget, const char *text)
{
    tb_gui_toasts *const toasts = tb_gui_toasts_of(widget);
    size_t staying = 0;

    TB_ASSERT(text != NULL);
    if (toasts == NULL)
    {
        return TB_WIDGET_NONE;
    }
    /* Room for this one: the oldest that is still staying goes. */
    for (tb_widget child = tb_widget_first_child(widget); tb_widget_alive(child);
         child = tb_widget_next_sibling(child))
    {
        staying += tb_gui_toast_leaving(child) ? 0u : 1u;
    }
    for (tb_widget child = tb_widget_first_child(widget);
         tb_widget_alive(child) && staying >= (size_t)toasts->most;
         child = tb_widget_next_sibling(child))
    {
        if (!tb_gui_toast_leaving(child))
        {
            (void)tb_toast_dismiss(child);
            staying--;
        }
    }
    /* Those shown keep their order in the first rows, so that a place that
     * is never empty does not grow a row for every toast it ever showed. */
    int32_t row = 0;
    for (tb_widget child = tb_widget_first_child(widget); tb_widget_alive(child);
         child = tb_widget_next_sibling(child))
    {
        tb_grid_options placed = {0};
        if (tb_grid_info(child, &placed) && placed.row != row)
        {
            placed.row = row;
            (void)tb_grid(child, &placed);
        }
        row++;
    }
    const tb_widget toast = tb_widget_create(widget, &tb_gui_toast_kind);
    const tb_widget label =
        tb_label(toast, TB_TEMPORARY(tb_label_desc, .text = text, .wrap_length = toasts->width));

    tb_widget_set_mouse_filter(label, TB_GUI_MOUSE_IGNORE);
    (void)tb_grid(label, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_W));
    (void)tb_grid(toast, TB_TEMPORARY(tb_grid_options, .row = row, .sticky = TB_STICKY_EW,
                                      .pady = {0.0f, TB_GUI_TOAST_GAP}));
    /* In from the side as it fades in; out again once it has stayed. */
    (void)tb_widget_set_opacity(toast, 0.0f);
    const tb_animation in = tb_widget_animate(
        toast, TB_TEMPORARY(tb_animation_desc, .property = "opacity", .to = tb_gui_float(1.0f),
                            .duration = TB_GUI_TOAST_IN));
    (void)tb_widget_slide_in(toast, TB_LITERAL(tb_vec2){TB_GUI_TOAST_SLIDE, 0.0f}, TB_GUI_TOAST_IN);
    (void)tb_widget_animate(
        toast, TB_TEMPORARY(tb_animation_desc, .property = "opacity", .to = tb_gui_float(0.0f),
                            .duration = TB_GUI_TOAST_OUT, .delay = toasts->seconds,
                            .ease = TB_GUI_EASE_IN, .after = in, .done = tb_gui_toast_gone));
    return toast;
}

void tb_gui_register_hud(tb_gui *gui)
{
    (void)tb_gui_register_class(gui, &tb_gui_radial_kind);
    (void)tb_gui_register_class(gui, &tb_gui_toasts_kind);
    (void)tb_gui_register_class(gui, &tb_gui_toast_kind);
}
