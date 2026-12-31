/* Colors in the retained GUI: a color as hue, saturation and value, and as
 * text; the colorpicker kind, a square of saturation and value with bars
 * of hue and alpha and a field of the color's text; and the colorbutton
 * kind, a swatch that opens a picker below it. */
#include "gui_internal.h"
#include "gui_values.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/str.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define TB_GUI_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* ---------------------------------------------------------------------------
 * Colors as hue, saturation and value, and as text.
 * ------------------------------------------------------------------------- */

static float tb_gui_unit(float value)
{
    return fminf(fmaxf(value, 0.0f), 1.0f);
}

tb_vec4 tb_color_from_hsv(float hue, float saturation, float value, float alpha)
{
    const float turn = tb_gui_unit(hue) * 6.0f;
    const float sector = floorf(turn);
    const float into = turn - sector;
    const float full = tb_gui_unit(value);
    const float rich = tb_gui_unit(saturation);
    const float low = full * (1.0f - rich);
    const float falling = full * (1.0f - rich * into);
    const float rising = full * (1.0f - rich * (1.0f - into));
    const tb_vec4 by_sector[6] = {{full, rising, low, alpha}, {falling, full, low, alpha},
                                  {low, full, rising, alpha}, {low, falling, full, alpha},
                                  {rising, low, full, alpha}, {full, low, falling, alpha}};

    /* A hue of 1 is a hue of 0: red again. */
    return by_sector[(int32_t)sector % 6];
}

void tb_color_to_hsv(tb_vec4 color, float *hue, float *saturation, float *value)
{
    TB_ASSERT(hue != NULL);
    TB_ASSERT(saturation != NULL);
    TB_ASSERT(value != NULL);
    const float most = fmaxf(color.x, fmaxf(color.y, color.z));
    const float least = fminf(color.x, fminf(color.y, color.z));
    const float spread = most - least;
    float turn = 0.0f;

    *value = most;
    *saturation = most > 0.0f ? spread / most : 0.0f;
    if (spread > 0.0f)
    {
        if (most == color.x)
        {
            turn = (color.y - color.z) / spread;
            turn = turn < 0.0f ? turn + 6.0f : turn;
        }
        else if (most == color.y)
        {
            turn = (color.z - color.x) / spread + 2.0f;
        }
        else
        {
            turn = (color.x - color.y) / spread + 4.0f;
        }
    }
    *hue = turn / 6.0f;
}

static uint32_t tb_gui_color_byte(float channel)
{
    return (uint32_t)(tb_gui_unit(channel) * 255.0f + 0.5f);
}

void tb_color_format(tb_vec4 color, bool alpha, char *text)
{
    TB_ASSERT(text != NULL);
    if (alpha)
    {
        (void)tb_fmt_buffer(text, TB_COLOR_TEXT_SIZE, "#%02x%02x%02x%02x",
                            tb_gui_color_byte(color.x), tb_gui_color_byte(color.y),
                            tb_gui_color_byte(color.z), tb_gui_color_byte(color.w));
        return;
    }
    (void)tb_fmt_buffer(text, TB_COLOR_TEXT_SIZE, "#%02x%02x%02x", tb_gui_color_byte(color.x),
                        tb_gui_color_byte(color.y), tb_gui_color_byte(color.z));
}

/* A hexadecimal digit's value; -1 for any other character. */
static int32_t tb_gui_hex_digit(char digit)
{
    if (digit >= '0' && digit <= '9')
    {
        return digit - '0';
    }
    if (digit >= 'a' && digit <= 'f')
    {
        return digit - 'a' + 10;
    }
    if (digit >= 'A' && digit <= 'F')
    {
        return digit - 'A' + 10;
    }
    return -1;
}

static bool tb_gui_color_of(tb_text text, tb_vec4 *color)
{
    int32_t digits[8] = {0};
    float channels[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    size_t start = 0;

    while (start < text.length && (text.bytes[start] == ' ' || text.bytes[start] == '#'))
    {
        start++;
    }
    size_t count = text.length - start;
    while (count > 0 && text.bytes[start + count - 1] == ' ')
    {
        count--;
    }
    if (count != 3 && count != 6 && count != 8)
    {
        return false;
    }
    for (size_t index = 0; index < count; index++)
    {
        digits[index] = tb_gui_hex_digit(text.bytes[start + index]);
        if (digits[index] < 0)
        {
            return false;
        }
    }
    if (count == 3)
    {
        /* One digit a channel: #f80 is #ff8800. */
        for (size_t channel = 0; channel < 3; channel++)
        {
            channels[channel] = (float)(digits[channel] * 17) / 255.0f;
        }
    }
    else
    {
        for (size_t channel = 0; channel < count / 2; channel++)
        {
            channels[channel] =
                (float)(digits[channel * 2] * 16 + digits[channel * 2 + 1]) / 255.0f;
        }
    }
    *color = TB_LITERAL(tb_vec4){channels[0], channels[1], channels[2], channels[3]};
    return true;
}

bool tb_color_parse(const char *text, tb_vec4 *color)
{
    TB_ASSERT(text != NULL);
    TB_ASSERT(color != NULL);
    return tb_gui_color_of(tb_text_from_cstr(text), color);
}

/* ---------------------------------------------------------------------------
 * What a picker and a button share: a color, kept as hue, saturation and
 * value so that a gray keeps its hue, and a variable that holds its text.
 * ------------------------------------------------------------------------- */

typedef struct tb_gui_color_state
{
    tb_vec4 color;
    float hue;
    float saturation;
    float value;
    bool alpha;
    tb_var variable;
    tb_gui_command command;
} tb_gui_color_state;

static void tb_gui_color_take(tb_gui_color_state *held, tb_vec4 color)
{
    float hue = 0.0f;
    float saturation = 0.0f;
    float value = 0.0f;

    tb_color_to_hsv(color, &hue, &saturation, &value);
    held->color =
        TB_LITERAL(tb_vec4){tb_gui_unit(color.x), tb_gui_unit(color.y), tb_gui_unit(color.z),
                            held->alpha ? tb_gui_unit(color.w) : 1.0f};
    /* A gray has no hue, and black no saturation: what they were is kept,
     * so that a color dragged through gray comes out the hue it went in. */
    held->value = value;
    if (value > 0.0f)
    {
        held->saturation = saturation;
    }
    if (saturation > 0.0f && value > 0.0f)
    {
        held->hue = hue;
    }
}

/* The color its variable holds, when that is another than the one it has. */
static void tb_gui_color_sync(tb_gui_color_state *held)
{
    tb_vec4 color = {0};
    char text[TB_COLOR_TEXT_SIZE] = {0};

    if (!tb_var_alive(held->variable))
    {
        return;
    }
    tb_color_format(held->color, held->alpha, text);
    const tb_text in_variable = tb_var_get_text(held->variable);
    if (!tb_text_equal(in_variable, tb_text_from_cstr(text)) &&
        tb_gui_color_of(in_variable, &color))
    {
        tb_gui_color_take(held, color);
    }
}

/* Set the color, and its variable; whether it changed. */
static bool tb_gui_color_store(tb_gui_color_state *held, tb_vec4 color)
{
    const tb_vec4 before = held->color;
    char text[TB_COLOR_TEXT_SIZE] = {0};

    tb_gui_color_take(held, color);
    if (tb_var_alive(held->variable))
    {
        tb_color_format(held->color, held->alpha, text);
        (void)tb_gui_var_set_span(held->variable, tb_text_from_cstr(text));
    }
    return before.x != held->color.x || before.y != held->color.y || before.z != held->color.z ||
           before.w != held->color.w;
}

static bool tb_gui_color_get_color(tb_widget widget, const void *data, tb_gui_value *value)
{
    (void)data;
    *value = tb_gui_color(tb_color_widget_get(widget));
    return true;
}

static bool tb_gui_color_set_color(tb_widget widget, void *data, const tb_gui_value *value)
{
    (void)data;
    return tb_color_widget_set(widget, value->color);
}

static bool tb_gui_color_get_variable(tb_widget widget, const void *data, tb_gui_value *value)
{
    const tb_gui_color_state *const held = (const tb_gui_color_state *)data;

    (void)widget;
    *value = tb_gui_variable(held->variable);
    return true;
}

static bool tb_gui_color_set_variable(tb_widget widget, void *data, const tb_gui_value *value)
{
    tb_gui_color_state *const held = (tb_gui_color_state *)data;

    if (!tb_gui_var_of_widget(widget, value->variable) ||
        (tb_var_alive(value->variable) && tb_var_type(value->variable) != TB_GUI_TYPE_TEXT))
    {
        return false;
    }
    held->variable = value->variable;
    /* The variable's color is taken; one that holds no color is given the
     * widget's, so that the two never differ. */
    tb_gui_color_sync(held);
    (void)tb_gui_color_store(held, held->color);
    return true;
}

static bool tb_gui_color_get_alpha(tb_widget widget, const void *data, tb_gui_value *value)
{
    const tb_gui_color_state *const held = (const tb_gui_color_state *)data;

    (void)widget;
    *value = tb_gui_bool(held->alpha);
    return true;
}

/* With or without alpha, its color and its variable's text are as that
 * asks: opaque, and six digits, without. */
static bool tb_gui_color_set_alpha(tb_widget widget, void *data, const tb_gui_value *value)
{
    tb_gui_color_state *const held = (tb_gui_color_state *)data;

    (void)widget;
    held->alpha = value->boolean;
    (void)tb_gui_color_store(held, held->color);
    return true;
}

/* Both kinds have a tb_gui_color_state first in their data, so one table of
 * properties serves both. */
static const tb_gui_property tb_gui_color_properties[] = {
    /* Whether it has an alpha comes first: a layout file sets them in this
     * order, and a color set without one is made opaque. */
    {.name = "alpha",
     .type = TB_GUI_TYPE_BOOL,
     .get = tb_gui_color_get_alpha,
     .set = tb_gui_color_set_alpha},
    {.name = "color",
     .type = TB_GUI_TYPE_COLOR,
     .get = tb_gui_color_get_color,
     .set = tb_gui_color_set_color},
    {.name = "variable",
     .type = TB_GUI_TYPE_VARIABLE,
     .get = tb_gui_color_get_variable,
     .set = tb_gui_color_set_variable},
    {.name = "command",
     .type = TB_GUI_TYPE_COMMAND,
     .offset = offsetof(tb_gui_color_state, command)},
};

static void tb_gui_color_init(tb_widget widget, void *data)
{
    tb_gui_color_state *const held = (tb_gui_color_state *)data;

    (void)widget;
    held->color = TB_LITERAL(tb_vec4){1.0f, 1.0f, 1.0f, 1.0f};
    held->value = 1.0f;
}

/* ---------------------------------------------------------------------------
 * Color pickers.
 * ------------------------------------------------------------------------- */

/* The parts of a picker the mouse drags. */
typedef enum tb_gui_picker_part
{
    TB_GUI_PICKER_NONE,
    TB_GUI_PICKER_SQUARE,
    TB_GUI_PICKER_HUE,
    TB_GUI_PICKER_ALPHA
} tb_gui_picker_part;

typedef struct tb_gui_colorpicker
{
    tb_gui_color_state held; /* first: the properties' offsets are its own */
    tb_gui_picker_part dragging;
    tb_widget field; /* the entry of its text */
    bool typing;     /* its field is being set by the picker, not typed in */
} tb_gui_colorpicker;

/* Units of a picker's parts. */
#define TB_GUI_PICKER_SQUARE_SIZE 168.0f
#define TB_GUI_PICKER_BAR 14.0f
#define TB_GUI_PICKER_GAP 8.0f
/* Cells a side its square is drawn in, and strips of each bar: enough that
 * the steps between them are not seen. */
#define TB_GUI_PICKER_CELLS 24
#define TB_GUI_PICKER_STRIPS 36
#define TB_GUI_PICKER_MARK 5.0f

static const tb_widget_style_desc tb_gui_colorpicker_style = {.name = "Colorpicker",
                                                              .states = TB_WIDGET_DISABLED};

static tb_gui_colorpicker *tb_gui_colorpicker_of(tb_widget widget);

/* Where its parts are, within its rectangle less its padding. */
typedef struct tb_gui_picker_parts
{
    tb_canvas_rect square;
    tb_canvas_rect hue;
    tb_canvas_rect alpha;
} tb_gui_picker_parts;

static tb_gui_picker_parts tb_gui_picker_parts_of(tb_widget widget,
                                                  const tb_gui_colorpicker *picker)
{
    const tb_style *const style = tb_style_in(widget, 0);
    const tb_canvas_rect rect = tb_widget_rect(widget);
    const float left = rect.x + style->padding.left + style->border_width;
    const float top = rect.y + style->padding.top + style->border_width;
    tb_gui_picker_parts parts = TB_ZERO;

    parts.square =
        TB_LITERAL(tb_canvas_rect){left, top, TB_GUI_PICKER_SQUARE_SIZE, TB_GUI_PICKER_SQUARE_SIZE};
    parts.hue = TB_LITERAL(tb_canvas_rect){left + TB_GUI_PICKER_SQUARE_SIZE + TB_GUI_PICKER_GAP,
                                           top, TB_GUI_PICKER_BAR, TB_GUI_PICKER_SQUARE_SIZE};
    if (picker->held.alpha)
    {
        parts.alpha =
            TB_LITERAL(tb_canvas_rect){parts.hue.x + TB_GUI_PICKER_BAR + TB_GUI_PICKER_GAP, top,
                                       TB_GUI_PICKER_BAR, TB_GUI_PICKER_SQUARE_SIZE};
    }
    return parts;
}

static tb_vec2 tb_gui_colorpicker_measure(tb_widget widget, const void *data)
{
    const tb_gui_colorpicker *const picker = (const tb_gui_colorpicker *)data;
    const float bars = picker->held.alpha ? 2.0f : 1.0f;

    (void)widget;
    /* As wide as its square and its bars. Their height is its top inset,
     * above its field, and is not counted again here: a picker measured as
     * tall as its square too was a square taller than it draws. */
    return TB_LITERAL(tb_vec2){
        TB_GUI_PICKER_SQUARE_SIZE + bars * (TB_GUI_PICKER_BAR + TB_GUI_PICKER_GAP), 0.0f};
}

/* Its field sits under its square: the square and the gap are its top
 * inset, and its grid holds the field alone. */
static tb_gui_edges tb_gui_colorpicker_insets(tb_widget widget, const void *data)
{
    const tb_style *const style = tb_style_in(widget, 0);
    const float edge = style->border_width;

    (void)data;
    return TB_LITERAL(tb_gui_edges){edge + style->padding.left,
                                    edge + style->padding.top + TB_GUI_PICKER_SQUARE_SIZE +
                                        TB_GUI_PICKER_GAP,
                                    edge + style->padding.right, edge + style->padding.bottom};
}

/* Show the color's text in the field, without that counting as typing. */
static void tb_gui_colorpicker_show_text(tb_gui_colorpicker *picker)
{
    char text[TB_COLOR_TEXT_SIZE] = {0};

    if (!tb_widget_alive(picker->field))
    {
        return;
    }
    tb_color_format(picker->held.color, picker->held.alpha, text);
    if (!tb_text_equal(tb_widget_text(picker->field), tb_text_from_cstr(text)))
    {
        picker->typing = true;
        (void)tb_widget_set_text(picker->field, text);
        picker->typing = false;
    }
}

/* The picker's color changed by input: tell whoever listens. */
static void tb_gui_colorpicker_changed(tb_widget widget, tb_gui_colorpicker *picker)
{
    tb_gui_colorpicker_show_text(picker);
    tb_gui_values_changed(widget, picker->held.command);
}

static void tb_gui_colorpicker_draw(tb_widget widget, const void *data, tb_gui_paint *paint)
{
    const tb_gui_colorpicker *const picker = (const tb_gui_colorpicker *)data;
    const tb_gui_color_state *const held = &picker->held;
    const tb_style *const style = tb_style_of(widget);
    const tb_gui_picker_parts parts = tb_gui_picker_parts_of(widget, picker);
    const float cell = parts.square.width / (float)TB_GUI_PICKER_CELLS;
    const float strip = parts.hue.height / (float)TB_GUI_PICKER_STRIPS;
    const tb_vec4 white = {1.0f, 1.0f, 1.0f, 1.0f};
    const tb_vec4 black = {0.0f, 0.0f, 0.0f, 1.0f};

    tb_gui_paint_box(paint, tb_gui_paint_rect(paint), style);
    /* Saturation across, value down from full to none, in the hue. */
    for (int32_t row = 0; row < TB_GUI_PICKER_CELLS; row++)
    {
        for (int32_t column = 0; column < TB_GUI_PICKER_CELLS; column++)
        {
            const float saturation = ((float)column + 0.5f) / (float)TB_GUI_PICKER_CELLS;
            const float value = 1.0f - ((float)row + 0.5f) / (float)TB_GUI_PICKER_CELLS;
            tb_gui_paint_fill(paint,
                              TB_LITERAL(tb_canvas_rect){parts.square.x + (float)column * cell,
                                                         parts.square.y + (float)row * cell, cell,
                                                         cell},
                              0.0f, tb_color_from_hsv(held->hue, saturation, value, 1.0f));
        }
    }
    for (int32_t index = 0; index < TB_GUI_PICKER_STRIPS; index++)
    {
        const float along = ((float)index + 0.5f) / (float)TB_GUI_PICKER_STRIPS;
        tb_gui_paint_fill(paint,
                          TB_LITERAL(tb_canvas_rect){parts.hue.x,
                                                     parts.hue.y + (float)index * strip,
                                                     parts.hue.width, strip},
                          0.0f, tb_color_from_hsv(along, 1.0f, 1.0f, 1.0f));
        if (held->alpha)
        {
            tb_gui_paint_fill(
                paint,
                TB_LITERAL(tb_canvas_rect){parts.alpha.x, parts.alpha.y + (float)index * strip,
                                           parts.alpha.width, strip},
                0.0f,
                TB_LITERAL(tb_vec4){held->color.x, held->color.y, held->color.z, 1.0f - along});
        }
    }
    /* Where the color is: a ring in the square, a line across each bar. */
    const tb_vec2 at = {parts.square.x + held->saturation * parts.square.width,
                        parts.square.y + (1.0f - held->value) * parts.square.height};
    const tb_canvas_rect ring = {at.x - TB_GUI_PICKER_MARK, at.y - TB_GUI_PICKER_MARK,
                                 2.0f * TB_GUI_PICKER_MARK, 2.0f * TB_GUI_PICKER_MARK};
    tb_gui_paint_outline(paint, ring, TB_GUI_PICKER_MARK, 2.0f, held->value > 0.5f ? black : white);
    const float hue_at = parts.hue.y + held->hue * parts.hue.height;
    tb_gui_paint_outline(
        paint,
        TB_LITERAL(tb_canvas_rect){parts.hue.x - 1.0f, hue_at - 2.0f, parts.hue.width + 2.0f, 4.0f},
        1.0f, 1.0f, style->text_color);
    if (held->alpha)
    {
        const float alpha_at = parts.alpha.y + (1.0f - held->color.w) * parts.alpha.height;
        tb_gui_paint_outline(paint,
                             TB_LITERAL(tb_canvas_rect){parts.alpha.x - 1.0f, alpha_at - 2.0f,
                                                        parts.alpha.width + 2.0f, 4.0f},
                             1.0f, 1.0f, style->text_color);
    }
}

/* How far a point is along a length that starts at `start`, from 0 to 1. */
static float tb_gui_along(float point, float start, float length)
{
    return length > 0.0f ? tb_gui_unit((point - start) / length) : 0.0f;
}

/* Take the color the mouse points at in the part being dragged. */
static void tb_gui_colorpicker_drag(tb_widget widget, tb_gui_colorpicker *picker, tb_vec2 point)
{
    const tb_gui_picker_parts parts = tb_gui_picker_parts_of(widget, picker);
    tb_gui_color_state *const held = &picker->held;
    float hue = held->hue;
    float saturation = held->saturation;
    float value = held->value;
    float alpha = held->color.w;

    if (picker->dragging == TB_GUI_PICKER_SQUARE)
    {
        saturation = tb_gui_along(point.x, parts.square.x, parts.square.width);
        value = 1.0f - tb_gui_along(point.y, parts.square.y, parts.square.height);
    }
    else if (picker->dragging == TB_GUI_PICKER_HUE)
    {
        hue = tb_gui_along(point.y, parts.hue.y, parts.hue.height);
    }
    else if (picker->dragging == TB_GUI_PICKER_ALPHA)
    {
        alpha = 1.0f - tb_gui_along(point.y, parts.alpha.y, parts.alpha.height);
    }
    else
    {
        return;
    }
    /* The three are kept as dragged: a color of no saturation, or no
     * value, would lose the others on its way through red, green and blue. */
    held->hue = hue;
    held->saturation = saturation;
    held->value = value;
    const tb_vec4 before = held->color;
    char text[TB_COLOR_TEXT_SIZE] = {0};
    held->color = tb_color_from_hsv(hue, saturation, value, held->alpha ? alpha : 1.0f);
    if (tb_var_alive(held->variable))
    {
        tb_color_format(held->color, held->alpha, text);
        (void)tb_gui_var_set_span(held->variable, tb_text_from_cstr(text));
    }
    if (before.x != held->color.x || before.y != held->color.y || before.z != held->color.z ||
        before.w != held->color.w)
    {
        tb_gui_colorpicker_changed(widget, picker);
    }
}

static tb_gui_picker_part tb_gui_colorpicker_part_at(tb_widget widget,
                                                     const tb_gui_colorpicker *picker,
                                                     tb_vec2 point)
{
    const tb_gui_picker_parts parts = tb_gui_picker_parts_of(widget, picker);

    if (tb_ui_rect_contains(parts.square, point))
    {
        return TB_GUI_PICKER_SQUARE;
    }
    if (tb_ui_rect_contains(parts.hue, point))
    {
        return TB_GUI_PICKER_HUE;
    }
    if (picker->held.alpha && tb_ui_rect_contains(parts.alpha, point))
    {
        return TB_GUI_PICKER_ALPHA;
    }
    return TB_GUI_PICKER_NONE;
}

static bool tb_gui_colorpicker_event(tb_widget widget, void *data, const tb_gui_event *event)
{
    tb_gui_colorpicker *const picker = (tb_gui_colorpicker *)data;

    switch (event->kind)
    {
    case TB_GUI_EVENT_PRESS:
        if (event->button != TB_MOUSE_BUTTON_LEFT || !tb_widget_equal(event->target, widget))
        {
            return false;
        }
        picker->dragging = tb_gui_colorpicker_part_at(widget, picker, event->position);
        tb_gui_colorpicker_drag(widget, picker, event->position);
        return true;
    case TB_GUI_EVENT_MOTION:
        if (picker->dragging != TB_GUI_PICKER_NONE && tb_widget_equal(widget.gui->pressed, widget))
        {
            tb_gui_colorpicker_drag(widget, picker, event->position);
        }
        return true;
    case TB_GUI_EVENT_RELEASE:
        picker->dragging = TB_GUI_PICKER_NONE;
        return true;
    case TB_GUI_EVENT_ENTER:
    case TB_GUI_EVENT_LEAVE:
    case TB_GUI_EVENT_CLICK:
    case TB_GUI_EVENT_DOUBLE_CLICK:
    case TB_GUI_EVENT_WHEEL:
    case TB_GUI_EVENT_KEY:
    case TB_GUI_EVENT_TEXT:
    case TB_GUI_EVENT_FOCUS_IN:
    case TB_GUI_EVENT_FOCUS_OUT:
    case TB_GUI_EVENT_RESIZE:
    case TB_GUI_EVENT_COMMAND:
    case TB_GUI_EVENT_POPUP_CLOSE:
    case TB_GUI_EVENT_CHANGED:
    case TB_GUI_EVENT_VALIDATE:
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

/* Its field was typed in: a color's text is taken, and any other left for
 * the user to finish. */
static void tb_gui_colorpicker_typed(const tb_gui_event *event, void *user)
{
    const tb_widget widget = tb_widget_parent(event->widget);
    tb_gui_colorpicker *const picker = tb_gui_colorpicker_of(widget);
    tb_vec4 typed = {0};

    (void)user;
    if (picker == NULL || picker->typing || !tb_gui_color_of(tb_widget_text(event->widget), &typed))
    {
        return;
    }
    if (tb_gui_color_store(&picker->held, typed))
    {
        tb_gui_values_changed(widget, picker->held.command);
    }
}

static const tb_widget_class tb_gui_colorpicker_kind = {
    .name = "colorpicker",
    .data_size = sizeof(tb_gui_colorpicker),
    .properties = tb_gui_color_properties,
    .property_count = TB_GUI_COUNT_OF(tb_gui_color_properties),
    .mouse_filter = TB_GUI_MOUSE_STOP,
    .role = TB_GUI_ROLE_COLOR_WELL,
    .init = tb_gui_color_init,
    .measure = tb_gui_colorpicker_measure,
    .insets = tb_gui_colorpicker_insets,
    .draw = tb_gui_colorpicker_draw,
    .event = tb_gui_colorpicker_event,
    .style = &tb_gui_colorpicker_style};

static tb_gui_colorpicker *tb_gui_colorpicker_of(tb_widget widget)
{
    return (tb_gui_colorpicker *)(tb_widget_class_of(widget) == &tb_gui_colorpicker_kind
                                      ? tb_widget_data(widget)
                                      : NULL);
}

const tb_widget_class *tb_colorpicker_class(void)
{
    return &tb_gui_colorpicker_kind;
}

/* Give a picker or a button what its options ask. */
static void tb_gui_color_apply(tb_widget widget, const tb_color_desc *desc)
{
    const tb_color_desc chosen = desc != NULL ? *desc : TB_LITERAL(tb_color_desc) TB_ZERO;
    const tb_gui_value alpha = tb_gui_bool(chosen.alpha);
    const tb_gui_value command = tb_gui_command_of(chosen.command, chosen.user);
    const bool unset = chosen.color.x == 0.0f && chosen.color.y == 0.0f && chosen.color.z == 0.0f &&
                       chosen.color.w == 0.0f;

    (void)tb_widget_set(widget, "alpha", &alpha);
    (void)tb_widget_set(widget, "command", &command);
    if (!unset)
    {
        (void)tb_color_widget_set(widget, chosen.color);
    }
    if (tb_var_alive(chosen.variable))
    {
        const tb_gui_value variable = tb_gui_variable(chosen.variable);
        (void)tb_widget_set(widget, "variable", &variable);
    }
}

tb_widget tb_colorpicker(tb_widget parent, const tb_color_desc *desc)
{
    const tb_widget widget = tb_widget_create(parent, &tb_gui_colorpicker_kind);
    tb_gui_colorpicker *const picker = tb_gui_colorpicker_of(widget);

    if (picker == NULL)
    {
        return TB_WIDGET_NONE;
    }
    picker->field = tb_entry(widget, TB_TEMPORARY(tb_entry_desc, .width = 10, .max_length = 9));
    (void)tb_grid(picker->field, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_W));
    (void)tb_bind(picker->field, TB_GUI_EVENT_CHANGED, tb_gui_colorpicker_typed, NULL);
    tb_gui_color_apply(widget, desc);
    tb_gui_colorpicker_show_text(picker);
    return widget;
}

/* ---------------------------------------------------------------------------
 * Color buttons.
 * ------------------------------------------------------------------------- */

typedef struct tb_gui_colorbutton
{
    tb_gui_color_state held; /* first: the properties' offsets are its own */
    tb_widget picker;        /* its popup, made when it is first opened */
} tb_gui_colorbutton;

/* Units of a swatch, in lines of the font. */
#define TB_GUI_SWATCH_LINES 2.2f

static const tb_widget_style_desc tb_gui_colorbutton_style = {.name = "Colorbutton",
                                                              .states = TB_GUI_VALUES_STATES};

static tb_gui_colorbutton *tb_gui_colorbutton_of(tb_widget widget);

static tb_vec2 tb_gui_colorbutton_measure(tb_widget widget, const void *data)
{
    const tb_style *const style = tb_style_in(widget, 0);
    const float line = tb_gui_values_measures(widget).line_height;

    (void)data;
    return TB_LITERAL(tb_vec2){line * TB_GUI_SWATCH_LINES + style->padding.left +
                                   style->padding.right,
                               line + style->padding.top + style->padding.bottom};
}

static void tb_gui_colorbutton_draw(tb_widget widget, const void *data, tb_gui_paint *paint)
{
    const tb_gui_colorbutton *const button = (const tb_gui_colorbutton *)data;
    const tb_style *const style = tb_style_of(widget);
    const tb_canvas_rect rect = tb_gui_paint_rect(paint);
    const float edge = style->border_width + 2.0f;
    const tb_canvas_rect swatch = {rect.x + edge, rect.y + edge, rect.width - 2.0f * edge,
                                   rect.height - 2.0f * edge};
    tb_gui_color_state shown = button->held;

    /* The color its variable holds now, as another widget may have set it. */
    tb_gui_color_sync(&shown);
    tb_gui_paint_box(paint, rect, style);
    tb_gui_paint_fill(paint, swatch, fmaxf(style->radius - edge, 0.0f), shown.color);
}

/* Its picker's color changed: it is the button's, and the button says so. */
static void tb_gui_colorbutton_picked(const tb_gui_event *event, void *user)
{
    const tb_widget widget = tb_widget_parent(event->widget);
    tb_gui_colorbutton *const button = tb_gui_colorbutton_of(widget);

    (void)user;
    if (button != NULL && tb_gui_color_store(&button->held, tb_color_widget_get(event->widget)))
    {
        tb_gui_values_changed(widget, button->held.command);
    }
}

static void tb_gui_colorbutton_open(tb_widget widget, tb_gui_colorbutton *button)
{
    tb_gui_color_sync(&button->held);
    if (!tb_widget_alive(button->picker))
    {
        const tb_widget picker =
            tb_colorpicker(widget, TB_TEMPORARY(tb_color_desc, .alpha = button->held.alpha,
                                                .command = tb_gui_colorbutton_picked));
        button->picker = picker;
    }
    (void)tb_color_widget_set(button->picker, button->held.color);
    (void)tb_widget_popup(button->picker,
                          TB_TEMPORARY(tb_gui_popup_options, .anchor = tb_widget_rect(widget),
                                       .placement = TB_GUI_POPUP_BELOW));
}

static bool tb_gui_colorbutton_event(tb_widget widget, void *data, const tb_gui_event *event)
{
    tb_gui_colorbutton *const button = (tb_gui_colorbutton *)data;

    if (!tb_widget_equal(event->target, widget))
    {
        return false;
    }
    switch (event->kind)
    {
    case TB_GUI_EVENT_CLICK:
        if (event->button == TB_MOUSE_BUTTON_LEFT)
        {
            tb_gui_colorbutton_open(widget, button);
        }
        return true;
    case TB_GUI_EVENT_KEY:
        if (tb_gui_values_plain(event) &&
            (event->key == TB_KEY_SPACE || event->key == TB_KEY_ENTER))
        {
            tb_gui_colorbutton_open(widget, button);
            return true;
        }
        return false;
    case TB_GUI_EVENT_PRESS:
    case TB_GUI_EVENT_RELEASE:
        return true;
    case TB_GUI_EVENT_ENTER:
    case TB_GUI_EVENT_LEAVE:
    case TB_GUI_EVENT_MOTION:
    case TB_GUI_EVENT_DOUBLE_CLICK:
    case TB_GUI_EVENT_WHEEL:
    case TB_GUI_EVENT_TEXT:
    case TB_GUI_EVENT_FOCUS_IN:
    case TB_GUI_EVENT_FOCUS_OUT:
    case TB_GUI_EVENT_RESIZE:
    case TB_GUI_EVENT_COMMAND:
    case TB_GUI_EVENT_POPUP_CLOSE:
    case TB_GUI_EVENT_CHANGED:
    case TB_GUI_EVENT_VALIDATE:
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

static const tb_widget_class tb_gui_colorbutton_kind = {
    .name = "colorbutton",
    .data_size = sizeof(tb_gui_colorbutton),
    .properties = tb_gui_color_properties,
    .property_count = TB_GUI_COUNT_OF(tb_gui_color_properties),
    .flags = TB_WIDGET_CLASS_FOCUSABLE,
    .mouse_filter = TB_GUI_MOUSE_STOP,
    .role = TB_GUI_ROLE_COLOR_WELL,
    .init = tb_gui_color_init,
    .measure = tb_gui_colorbutton_measure,
    .draw = tb_gui_colorbutton_draw,
    .event = tb_gui_colorbutton_event,
    .style = &tb_gui_colorbutton_style};

static tb_gui_colorbutton *tb_gui_colorbutton_of(tb_widget widget)
{
    return (tb_gui_colorbutton *)(tb_widget_class_of(widget) == &tb_gui_colorbutton_kind
                                      ? tb_widget_data(widget)
                                      : NULL);
}

const tb_widget_class *tb_colorbutton_class(void)
{
    return &tb_gui_colorbutton_kind;
}

tb_widget tb_colorbutton(tb_widget parent, const tb_color_desc *desc)
{
    const tb_widget widget = tb_widget_create(parent, &tb_gui_colorbutton_kind);

    if (tb_widget_alive(widget))
    {
        tb_gui_color_apply(widget, desc);
    }
    return widget;
}

/* ---------------------------------------------------------------------------
 * Both kinds' color.
 * ------------------------------------------------------------------------- */

/* A widget's color, when it is of either kind. */
static tb_gui_color_state *tb_gui_color_in(tb_widget widget)
{
    const tb_widget_class *const kind = tb_widget_class_of(widget);

    if (kind == &tb_gui_colorpicker_kind || kind == &tb_gui_colorbutton_kind)
    {
        return (tb_gui_color_state *)tb_widget_data(widget);
    }
    return NULL;
}

tb_vec4 tb_color_widget_get(tb_widget widget)
{
    tb_gui_color_state *const held = tb_gui_color_in(widget);

    if (held == NULL)
    {
        return TB_LITERAL(tb_vec4){1.0f, 1.0f, 1.0f, 1.0f};
    }
    tb_gui_color_sync(held);
    return held->color;
}

bool tb_color_widget_set(tb_widget widget, tb_vec4 color)
{
    tb_gui_color_state *const held = tb_gui_color_in(widget);
    tb_gui_colorpicker *const picker = tb_gui_colorpicker_of(widget);

    if (held == NULL || isnan(color.x) || isnan(color.y) || isnan(color.z) || isnan(color.w))
    {
        return false;
    }
    (void)tb_gui_color_store(held, color);
    if (picker != NULL)
    {
        tb_gui_colorpicker_show_text(picker);
    }
    return true;
}

void tb_gui_register_color(tb_gui *gui)
{
    (void)tb_gui_register_class(gui, &tb_gui_colorpicker_kind);
    (void)tb_gui_register_class(gui, &tb_gui_colorbutton_kind);
}
