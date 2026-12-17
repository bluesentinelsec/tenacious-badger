/* What a tool's panel of properties is made of: the expander kind, a
 * heading that shows and hides what is under it; the vector kind, a row of
 * named numbers; and the inspector kind, which builds a row for each field
 * of a table, reads an object through it, and writes the user's edits
 * back, into a history when it has one. */
#include "gui_internal.h"
#include "gui_values.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/history.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <float.h>
#include <math.h>
#include <stddef.h>
#include <string.h>

#define TB_GUI_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* ---------------------------------------------------------------------------
 * Expanders.
 * ------------------------------------------------------------------------- */

typedef struct tb_gui_expander
{
    tb_gui_string text;
    bool open;
    tb_gui_command command;
    tb_widget content; /* the frame it shows and hides */
    bool hot;          /* the mouse is over its heading */
} tb_gui_expander;

enum
{
    TB_GUI_EXPANDER_MARK_COLOR, /* the mark before its heading */
    TB_GUI_EXPANDER_HOT_COLOR,  /* its heading under the mouse */
    TB_GUI_EXPANDER_INDENT,     /* units its content starts right of its edge */
    TB_GUI_EXPANDER_ELEMENTS
};

static const tb_style_element tb_gui_expander_elements[TB_GUI_EXPANDER_ELEMENTS] = {
    [TB_GUI_EXPANDER_MARK_COLOR] = {"mark_color", TB_STYLE_COLOR},
    [TB_GUI_EXPANDER_HOT_COLOR] = {"hot_color", TB_STYLE_COLOR},
    [TB_GUI_EXPANDER_INDENT] = {"indent", TB_STYLE_NUMBER}};

static const tb_widget_style_desc tb_gui_expander_style = {.name = "Expander",
                                                           .states = TB_GUI_VALUES_STATES,
                                                           .elements = tb_gui_expander_elements,
                                                           .element_count =
                                                               TB_GUI_EXPANDER_ELEMENTS};

static tb_gui_expander *tb_gui_expander_of(tb_widget widget);

/* The height of its heading: a line, with its style's padding. */
static float tb_gui_expander_heading(tb_widget widget)
{
    const tb_style *const style = tb_style_in(widget, 0);

    return tb_gui_values_measures(widget).line_height + style->padding.top + style->padding.bottom;
}

static tb_vec2 tb_gui_expander_measure(tb_widget widget, const void *data)
{
    const tb_gui_expander *const expander = data;
    const tb_style *const style = tb_style_in(widget, 0);
    const tb_gui_text_block block = {.text = tb_gui_string_text(&expander->text)};
    const float line = tb_gui_values_measures(widget).line_height;

    /* The mark, as wide as a line is high, then the heading. */
    return (tb_vec2){line + tb_widget_measure_text(widget, &block).x + style->padding.right, 0.0f};
}

static tb_gui_edges tb_gui_expander_insets(tb_widget widget, const void *data)
{
    const tb_style *const style = tb_style_in(widget, 0);

    (void)data;
    return (tb_gui_edges){tb_style_number(style, TB_GUI_EXPANDER_INDENT),
                          tb_gui_expander_heading(widget), 0.0f, 0.0f};
}

static void tb_gui_expander_draw(tb_widget widget, const void *data, tb_gui_paint *paint)
{
    const tb_gui_expander *const expander = data;
    const tb_style *const style = tb_style_of(widget);
    const tb_canvas_rect rect = tb_gui_paint_rect(paint);
    const float height = tb_gui_expander_heading(widget);
    const float line = tb_gui_values_measures(widget).line_height;
    const tb_canvas_rect heading = {rect.x, rect.y, rect.width, height};
    const tb_vec4 mark = tb_style_color(style, TB_GUI_EXPANDER_MARK_COLOR);
    const tb_vec2 middle = {rect.x + line * 0.5f, rect.y + height * 0.5f};
    const float reach = line * 0.2f;
    const tb_gui_text_block block = {.text = tb_gui_string_text(&expander->text),
                                     .anchor = TB_GUI_ANCHOR_W};

    tb_gui_paint_box(paint, heading, style);
    if (expander->hot)
    {
        tb_gui_paint_fill(paint, heading, style->radius,
                          tb_style_color(style, TB_GUI_EXPANDER_HOT_COLOR));
    }
    /* A mark that points down when it is open, and right when it is not. */
    if (expander->open)
    {
        tb_gui_paint_line(paint, (tb_vec2){middle.x - reach, middle.y - reach * 0.5f},
                          (tb_vec2){middle.x, middle.y + reach * 0.5f}, 1.5f, mark);
        tb_gui_paint_line(paint, (tb_vec2){middle.x, middle.y + reach * 0.5f},
                          (tb_vec2){middle.x + reach, middle.y - reach * 0.5f}, 1.5f, mark);
    }
    else
    {
        tb_gui_paint_line(paint, (tb_vec2){middle.x - reach * 0.5f, middle.y - reach},
                          (tb_vec2){middle.x + reach * 0.5f, middle.y}, 1.5f, mark);
        tb_gui_paint_line(paint, (tb_vec2){middle.x + reach * 0.5f, middle.y},
                          (tb_vec2){middle.x - reach * 0.5f, middle.y + reach}, 1.5f, mark);
    }
    tb_gui_paint_text(paint, &block,
                      (tb_canvas_rect){rect.x + line, rect.y, rect.width - line, height},
                      style->text_color);
}

/* Fold or unfold it; whether that was a change. */
static bool tb_gui_expander_fold(tb_widget widget, tb_gui_expander *expander, bool open)
{
    if (expander->open == open)
    {
        return false;
    }
    expander->open = open;
    if (tb_widget_alive(expander->content))
    {
        tb_widget_set_visible(expander->content, open);
    }
    tb_gui_mark_widget_layout(widget.gui, widget.index);
    return true;
}

static void tb_gui_expander_toggle(tb_widget widget, tb_gui_expander *expander, bool open)
{
    if (tb_gui_expander_fold(widget, expander, open))
    {
        tb_gui_values_changed(widget, expander->command);
    }
}

static bool tb_gui_expander_on_heading(tb_widget widget, tb_vec2 point)
{
    const tb_canvas_rect rect = tb_widget_rect(widget);

    return point.y >= rect.y && point.y < rect.y + tb_gui_expander_heading(widget);
}

static bool tb_gui_expander_key(tb_widget widget, tb_gui_expander *expander,
                                const tb_gui_event *event)
{
    if (!tb_gui_values_plain(event) || !tb_widget_equal(event->target, widget))
    {
        return false;
    }
    if (event->key == TB_KEY_SPACE || event->key == TB_KEY_ENTER)
    {
        tb_gui_expander_toggle(widget, expander, !expander->open);
        return true;
    }
    if (event->key == TB_KEY_LEFT && expander->open)
    {
        tb_gui_expander_toggle(widget, expander, false);
        return true;
    }
    if (event->key == TB_KEY_RIGHT && !expander->open)
    {
        tb_gui_expander_toggle(widget, expander, true);
        return true;
    }
    return false;
}

static bool tb_gui_expander_event(tb_widget widget, void *data, const tb_gui_event *event)
{
    tb_gui_expander *const expander = data;

    switch (event->kind)
    {
    case TB_GUI_EVENT_PRESS:
        if (event->button == TB_MOUSE_BUTTON_LEFT && tb_widget_equal(event->target, widget) &&
            tb_gui_expander_on_heading(widget, event->position))
        {
            tb_gui_expander_toggle(widget, expander, !expander->open);
            return true;
        }
        return false;
    case TB_GUI_EVENT_MOTION:
        expander->hot = tb_widget_equal(event->target, widget) &&
                        tb_gui_expander_on_heading(widget, event->position);
        return false;
    case TB_GUI_EVENT_LEAVE:
        expander->hot = false;
        return false;
    case TB_GUI_EVENT_KEY:
        return tb_gui_expander_key(widget, expander, event);
    case TB_GUI_EVENT_ENTER:
    case TB_GUI_EVENT_RELEASE:
    case TB_GUI_EVENT_CLICK:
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

static bool tb_gui_expander_get_open(tb_widget widget, const void *data, tb_gui_value *value)
{
    const tb_gui_expander *const expander = data;

    (void)widget;
    *value = tb_gui_bool(expander->open);
    return true;
}

static bool tb_gui_expander_set_open_value(tb_widget widget, void *data, const tb_gui_value *value)
{
    (void)tb_gui_expander_fold(widget, data, value->boolean);
    return true;
}

static void tb_gui_expander_init(tb_widget widget, void *data)
{
    tb_gui_expander *const expander = data;

    (void)widget;
    expander->open = true;
}

static const tb_gui_property tb_gui_expander_properties[] = {
    {.name = "text",
     .type = TB_GUI_TYPE_TEXT,
     .offset = offsetof(tb_gui_expander, text),
     .flags = TB_GUI_PROPERTY_LAYOUT},
    {.name = "open",
     .type = TB_GUI_TYPE_BOOL,
     .flags = TB_GUI_PROPERTY_LAYOUT,
     .get = tb_gui_expander_get_open,
     .set = tb_gui_expander_set_open_value},
    {.name = "command", .type = TB_GUI_TYPE_COMMAND, .offset = offsetof(tb_gui_expander, command)},
};

static const tb_widget_class tb_gui_expander_kind = {
    .name = "expander",
    .data_size = sizeof(tb_gui_expander),
    .properties = tb_gui_expander_properties,
    .property_count = TB_GUI_COUNT_OF(tb_gui_expander_properties),
    .flags = TB_WIDGET_CLASS_FOCUSABLE,
    .mouse_filter = TB_GUI_MOUSE_STOP,
    .init = tb_gui_expander_init,
    .measure = tb_gui_expander_measure,
    .insets = tb_gui_expander_insets,
    .draw = tb_gui_expander_draw,
    .event = tb_gui_expander_event,
    .style = &tb_gui_expander_style};

static tb_gui_expander *tb_gui_expander_of(tb_widget widget)
{
    return tb_widget_class_of(widget) == &tb_gui_expander_kind ? tb_widget_data(widget) : NULL;
}

const tb_widget_class *tb_expander_class(void)
{
    return &tb_gui_expander_kind;
}

tb_widget tb_expander_content(tb_widget widget)
{
    tb_gui_expander *expander = tb_gui_expander_of(widget);

    if (expander == NULL)
    {
        return TB_WIDGET_NONE;
    }
    if (!tb_widget_alive(expander->content))
    {
        const tb_widget content = tb_frame(widget, &(tb_frame_desc){0});
        expander = tb_gui_expander_of(widget);
        expander->content = content;
        (void)tb_grid(content, &(tb_grid_options){.sticky = TB_STICKY_NSEW});
        (void)tb_grid_column_configure(widget, 0, &(tb_grid_track){.weight = 1.0f});
        tb_widget_set_visible(content, expander->open);
    }
    return expander->content;
}

tb_widget tb_expander(tb_widget parent, const tb_expander_desc *desc)
{
    const tb_expander_desc chosen = desc != NULL ? *desc : (tb_expander_desc){0};
    const tb_widget widget = tb_widget_create(parent, &tb_gui_expander_kind);
    const tb_gui_value command = tb_gui_command_of(chosen.command, chosen.user);

    if (!tb_widget_alive(widget))
    {
        return TB_WIDGET_NONE;
    }
    if (chosen.text != NULL)
    {
        (void)tb_widget_set_text(widget, chosen.text);
    }
    (void)tb_widget_set(widget, "command", &command);
    (void)tb_expander_content(widget);
    (void)tb_expander_set_open(widget, !chosen.closed);
    return widget;
}

bool tb_expander_open(tb_widget widget)
{
    const tb_gui_expander *const expander = tb_gui_expander_of(widget);
    return expander != NULL && expander->open;
}

bool tb_expander_set_open(tb_widget widget, bool open)
{
    tb_gui_expander *const expander = tb_gui_expander_of(widget);

    if (expander == NULL)
    {
        return false;
    }
    (void)tb_gui_expander_fold(widget, expander, open);
    return true;
}

/* ---------------------------------------------------------------------------
 * Vector fields.
 * ------------------------------------------------------------------------- */

typedef struct tb_gui_vector
{
    int32_t count;
    tb_widget fields[TB_VECTOR_MOST]; /* its spin boxes */
    tb_gui_command command;
    bool setting; /* the program is setting its numbers: no event is sent */
} tb_gui_vector;

static tb_gui_vector *tb_gui_vector_of(tb_widget widget);

/* One of its numbers was changed by the user. */
static void tb_gui_vector_changed(const tb_gui_event *event, void *user)
{
    const tb_widget widget = tb_widget_parent(event->widget);
    const tb_gui_vector *const vector = tb_gui_vector_of(widget);

    (void)user;
    if (vector != NULL && !vector->setting)
    {
        tb_gui_values_changed(widget, vector->command);
    }
}

static const tb_gui_property tb_gui_vector_properties[] = {
    {.name = "command", .type = TB_GUI_TYPE_COMMAND, .offset = offsetof(tb_gui_vector, command)},
};

static const tb_widget_class tb_gui_vector_kind = {.name = "vector",
                                                   .data_size = sizeof(tb_gui_vector),
                                                   .properties = tb_gui_vector_properties,
                                                   .property_count = 1,
                                                   .mouse_filter = TB_GUI_MOUSE_PASS};

static tb_gui_vector *tb_gui_vector_of(tb_widget widget)
{
    return tb_widget_class_of(widget) == &tb_gui_vector_kind ? tb_widget_data(widget) : NULL;
}

const tb_widget_class *tb_vector_class(void)
{
    return &tb_gui_vector_kind;
}

tb_widget tb_vector(tb_widget parent, const tb_vector_desc *desc)
{
    static const char *const names[TB_VECTOR_MOST] = {"X", "Y", "Z", "W"};
    const tb_vector_desc chosen = desc != NULL ? *desc : (tb_vector_desc){0};
    const int32_t count = chosen.count <= 0               ? 3
                          : chosen.count > TB_VECTOR_MOST ? TB_VECTOR_MOST
                                                          : chosen.count;
    const bool bounded = chosen.from != 0.0f || chosen.to != 0.0f;
    const tb_widget widget = tb_widget_create(parent, &tb_gui_vector_kind);
    const tb_gui_value command = tb_gui_command_of(chosen.command, chosen.user);

    if (!tb_widget_alive(widget))
    {
        return TB_WIDGET_NONE;
    }
    (void)tb_widget_set(widget, "command", &command);
    for (int32_t index = 0; index < count; index++)
    {
        const char *const name = chosen.labels != NULL ? chosen.labels[index] : names[index];
        /* Its name first, so that the fields follow one another for Tab. */
        if (name != NULL && name[0] != '\0')
        {
            (void)tb_grid(
                tb_label(widget, &(tb_label_desc){.text = name}),
                &(tb_grid_options){.column = index * 2, .padx = {index > 0 ? 6.0f : 0.0f, 3.0f}});
        }
        const tb_widget field = tb_spinbox(
            widget,
            &(tb_spinbox_desc){.from = bounded ? chosen.from : -FLT_MAX,
                               .to = bounded ? chosen.to : FLT_MAX,
                               .increment = chosen.increment > 0.0f ? chosen.increment : 0.1f,
                               .value = chosen.values != NULL ? chosen.values[index] : 0.0f,
                               .format = chosen.format,
                               .width = chosen.width > 0 ? chosen.width : 6,
                               .command = tb_gui_vector_changed});

        (void)tb_grid(field, &(tb_grid_options){.column = index * 2 + 1, .sticky = TB_STICKY_EW});
        (void)tb_grid_column_configure(widget, (size_t)(index * 2 + 1),
                                       &(tb_grid_track){.weight = 1.0f});
        tb_gui_vector *const vector = tb_gui_vector_of(widget);
        vector->fields[index] = field;
        vector->count = index + 1;
    }
    return widget;
}

int32_t tb_vector_get(tb_widget widget, float *values)
{
    const tb_gui_vector *const vector = tb_gui_vector_of(widget);

    TB_ASSERT(values != NULL);
    if (vector == NULL)
    {
        return 0;
    }
    for (int32_t index = 0; index < vector->count; index++)
    {
        tb_gui_value value = {0};
        values[index] = tb_widget_get(vector->fields[index], "value", &value) ? value.number : 0.0f;
    }
    return vector->count;
}

bool tb_vector_set(tb_widget widget, const float *values, int32_t count)
{
    tb_gui_vector *const vector = tb_gui_vector_of(widget);

    TB_ASSERT(values != NULL);
    if (vector == NULL)
    {
        return false;
    }
    vector->setting = true;
    for (int32_t index = 0; index < vector->count && index < count; index++)
    {
        const tb_gui_value value = tb_gui_float(values[index]);
        (void)tb_widget_set(vector->fields[index], "value", &value);
    }
    tb_gui_vector_of(widget)->setting = false;
    return true;
}

/* ---------------------------------------------------------------------------
 * A structure as a source.
 * ------------------------------------------------------------------------- */

static int32_t tb_gui_vector_size(tb_inspector_type type)
{
    switch (type)
    {
    case TB_INSPECTOR_VEC2:
        return 2;
    case TB_INSPECTOR_VEC3:
        return 3;
    case TB_INSPECTOR_VEC4:
        return 4;
    case TB_INSPECTOR_BOOL:
    case TB_INSPECTOR_INT:
    case TB_INSPECTOR_FLOAT:
    case TB_INSPECTOR_TEXT:
    case TB_INSPECTOR_ENUM:
    case TB_INSPECTOR_COLOR:
    case TB_INSPECTOR_TYPE_COUNT:
        break;
    }
    return 0;
}

static bool tb_gui_field_bounded(const tb_inspector_field *field)
{
    return field->minimum != 0.0 || field->maximum != 0.0;
}

static double tb_gui_field_keep(const tb_inspector_field *field, double value)
{
    if (!tb_gui_field_bounded(field))
    {
        return value;
    }
    return fmin(fmax(value, field->minimum), field->maximum);
}

static bool tb_gui_struct_get(void *object, const tb_inspector_field *field,
                              tb_inspector_value *value)
{
    const char *const at = (const char *)object + field->offset;

    *value = (tb_inspector_value){.type = field->type};
    switch (field->type)
    {
    case TB_INSPECTOR_BOOL:
        memcpy(&value->boolean, at, sizeof(bool));
        return true;
    case TB_INSPECTOR_INT: {
        int32_t held = 0;
        memcpy(&held, at, sizeof(held));
        value->integer = held;
        return true;
    }
    case TB_INSPECTOR_FLOAT: {
        float held = 0.0f;
        memcpy(&held, at, sizeof(held));
        value->number = (double)held;
        return true;
    }
    case TB_INSPECTOR_TEXT: {
        const size_t room =
            field->size < TB_INSPECTOR_TEXT_SIZE ? field->size : TB_INSPECTOR_TEXT_SIZE;
        size_t length = 0;
        while (length + 1 < room && at[length] != '\0')
        {
            length++;
        }
        memcpy(value->text, at, length);
        value->text[length] = '\0';
        return true;
    }
    case TB_INSPECTOR_ENUM:
        memcpy(&value->choice, at, sizeof(int32_t));
        return true;
    case TB_INSPECTOR_VEC2:
    case TB_INSPECTOR_VEC3:
    case TB_INSPECTOR_VEC4:
        memcpy(value->vector, at, (size_t)tb_gui_vector_size(field->type) * sizeof(float));
        return true;
    case TB_INSPECTOR_COLOR:
        memcpy(&value->color, at, sizeof(tb_vec4));
        return true;
    case TB_INSPECTOR_TYPE_COUNT:
        break;
    }
    return false;
}

static bool tb_gui_struct_set(void *object, const tb_inspector_field *field,
                              const tb_inspector_value *value)
{
    char *const at = (char *)object + field->offset;

    if (field->read_only || value->type != field->type)
    {
        return false;
    }
    switch (field->type)
    {
    case TB_INSPECTOR_BOOL:
        memcpy(at, &value->boolean, sizeof(bool));
        return true;
    case TB_INSPECTOR_INT: {
        const int32_t held = (int32_t)tb_gui_field_keep(field, (double)value->integer);
        memcpy(at, &held, sizeof(held));
        return true;
    }
    case TB_INSPECTOR_FLOAT: {
        const float held = (float)tb_gui_field_keep(field, value->number);
        memcpy(at, &held, sizeof(held));
        return true;
    }
    case TB_INSPECTOR_TEXT: {
        const size_t length = tb_str_length(value->text);
        if (field->size == 0 || length + 1 > field->size)
        {
            return false;
        }
        memcpy(at, value->text, length + 1);
        return true;
    }
    case TB_INSPECTOR_ENUM:
        if (value->choice < 0 || (size_t)value->choice >= field->choice_count)
        {
            return false;
        }
        memcpy(at, &value->choice, sizeof(int32_t));
        return true;
    case TB_INSPECTOR_VEC2:
    case TB_INSPECTOR_VEC3:
    case TB_INSPECTOR_VEC4: {
        float kept[TB_VECTOR_MOST] = {0};
        const int32_t count = tb_gui_vector_size(field->type);
        for (int32_t index = 0; index < count; index++)
        {
            kept[index] = (float)tb_gui_field_keep(field, (double)value->vector[index]);
        }
        memcpy(at, kept, (size_t)count * sizeof(float));
        return true;
    }
    case TB_INSPECTOR_COLOR:
        memcpy(at, &value->color, sizeof(tb_vec4));
        return true;
    case TB_INSPECTOR_TYPE_COUNT:
        break;
    }
    return false;
}

tb_inspector_source tb_inspector_struct_source(const tb_inspector_field *fields, size_t count,
                                               void *object)
{
    return (tb_inspector_source){.fields = fields,
                                 .count = count,
                                 .get = tb_gui_struct_get,
                                 .set = tb_gui_struct_set,
                                 .object = object};
}

/* ---------------------------------------------------------------------------
 * Inspectors.
 * ------------------------------------------------------------------------- */

typedef struct tb_gui_inspector_row
{
    const tb_inspector_field *field;
    tb_widget editor;
    tb_inspector_value shown; /* what its editor shows: the object's, when last read */
    bool readable;            /* the source read it */
} tb_gui_inspector_row;

typedef struct tb_gui_inspector
{
    tb_inspector_source source;
    tb_gui_inspector_row *rows;
    size_t row_count;
    tb_history *history;
    float label_width;
    tb_gui_command command;
    bool filling;                   /* its editors are being set from the object: no edit is made */
    size_t last_edited;             /* the row edited last; SIZE_MAX for none */
    tb_widget inspected;            /* the widget shown by tb_inspector_show_widget() */
    tb_inspector_field *own_fields; /* that widget's, owned */
} tb_gui_inspector;

#define TB_GUI_INSPECTOR_LABELS 120.0f

static tb_gui_inspector *tb_gui_inspector_of(tb_widget widget);

static bool tb_gui_values_same(const tb_inspector_value *a, const tb_inspector_value *b)
{
    if (a->type != b->type)
    {
        return false;
    }
    switch (a->type)
    {
    case TB_INSPECTOR_BOOL:
        return a->boolean == b->boolean;
    case TB_INSPECTOR_INT:
        return a->integer == b->integer;
    case TB_INSPECTOR_FLOAT:
        return a->number == b->number;
    case TB_INSPECTOR_TEXT:
        return tb_str_equal(a->text, b->text);
    case TB_INSPECTOR_ENUM:
        return a->choice == b->choice;
    case TB_INSPECTOR_VEC2:
    case TB_INSPECTOR_VEC3:
    case TB_INSPECTOR_VEC4:
        return memcmp(a->vector, b->vector, (size_t)tb_gui_vector_size(a->type) * sizeof(float)) ==
               0;
    case TB_INSPECTOR_COLOR:
        return a->color.x == b->color.x && a->color.y == b->color.y && a->color.z == b->color.z &&
               a->color.w == b->color.w;
    case TB_INSPECTOR_TYPE_COUNT:
        break;
    }
    return false;
}

/* Show a value in a row's editor. */
static void tb_gui_row_show(const tb_gui_inspector_row *row, const tb_inspector_value *value)
{
    switch (row->field->type)
    {
    case TB_INSPECTOR_BOOL: {
        const tb_gui_value selected = tb_gui_bool(value->boolean);
        (void)tb_widget_set(row->editor, "selected", &selected);
        break;
    }
    case TB_INSPECTOR_INT: {
        const tb_gui_value number = tb_gui_float((float)value->integer);
        (void)tb_widget_set(row->editor, "value", &number);
        break;
    }
    case TB_INSPECTOR_FLOAT: {
        const tb_gui_value number = tb_gui_float((float)value->number);
        (void)tb_widget_set(row->editor, "value", &number);
        break;
    }
    case TB_INSPECTOR_TEXT:
        if (!tb_text_equal(tb_widget_text(row->editor), tb_text_from_cstr(value->text)))
        {
            (void)tb_widget_set_text(row->editor, value->text);
        }
        break;
    case TB_INSPECTOR_ENUM: {
        const tb_gui_value current = tb_gui_int(value->choice);
        (void)tb_widget_set(row->editor, "current", &current);
        break;
    }
    case TB_INSPECTOR_VEC2:
    case TB_INSPECTOR_VEC3:
    case TB_INSPECTOR_VEC4:
        (void)tb_vector_set(row->editor, value->vector, tb_gui_vector_size(row->field->type));
        break;
    case TB_INSPECTOR_COLOR:
        (void)tb_color_widget_set(row->editor, value->color);
        break;
    case TB_INSPECTOR_TYPE_COUNT:
        break;
    }
}

/* What a row's editor holds, as a value of its field's type. */
static tb_inspector_value tb_gui_row_read(const tb_gui_inspector_row *row)
{
    tb_inspector_value value = {.type = row->field->type};
    tb_gui_value held = {0};

    switch (row->field->type)
    {
    case TB_INSPECTOR_BOOL:
        value.boolean = tb_widget_get(row->editor, "selected", &held) && held.boolean;
        break;
    case TB_INSPECTOR_INT:
        value.integer =
            tb_widget_get(row->editor, "value", &held) ? (int64_t)llround((double)held.number) : 0;
        break;
    case TB_INSPECTOR_FLOAT:
        value.number = tb_widget_get(row->editor, "value", &held) ? (double)held.number : 0.0;
        break;
    case TB_INSPECTOR_TEXT: {
        const tb_text text = tb_widget_text(row->editor);
        const size_t length =
            text.length < TB_INSPECTOR_TEXT_SIZE - 1 ? text.length : TB_INSPECTOR_TEXT_SIZE - 1;
        if (length > 0)
        {
            memcpy(value.text, text.bytes, length);
        }
        value.text[length] = '\0';
        break;
    }
    case TB_INSPECTOR_ENUM:
        value.choice = tb_widget_get(row->editor, "current", &held) ? held.integer : 0;
        break;
    case TB_INSPECTOR_VEC2:
    case TB_INSPECTOR_VEC3:
    case TB_INSPECTOR_VEC4:
        (void)tb_vector_get(row->editor, value.vector);
        break;
    case TB_INSPECTOR_COLOR:
        value.color = tb_color_widget_get(row->editor);
        break;
    case TB_INSPECTOR_TYPE_COUNT:
        break;
    }
    return value;
}

/* An edit, as the history keeps it: enough to set the field back and again
 * without the inspector, which may show another object by then. */
typedef struct tb_gui_inspector_edit
{
    tb_inspector_set *set;
    void *object;
    const tb_inspector_field *field;
    tb_inspector_value before;
    tb_inspector_value after;
} tb_gui_inspector_edit;

static void tb_gui_edit_back(const void *data, void *user)
{
    const tb_gui_inspector_edit *const edit = data;

    (void)user;
    (void)edit->set(edit->object, edit->field, &edit->before);
}

static void tb_gui_edit_again(const void *data, void *user)
{
    const tb_gui_inspector_edit *const edit = data;

    (void)user;
    (void)edit->set(edit->object, edit->field, &edit->after);
}

static void tb_gui_edit_merge(void *into, const void *from, void *user)
{
    tb_gui_inspector_edit *const earlier = into;
    const tb_gui_inspector_edit *const later = from;

    (void)user;
    earlier->after = later->after;
}

/* Read a row's field from the object into its editor, when it is another
 * value than the editor shows. */
static void tb_gui_row_refresh(tb_gui_inspector *inspector, size_t index)
{
    tb_gui_inspector_row *const row = &inspector->rows[index];
    tb_inspector_value value = {.type = row->field->type};
    const bool readable = inspector->source.get(inspector->source.object, row->field, &value);

    if (readable != row->readable)
    {
        row->readable = readable;
        tb_widget_set_enabled(row->editor,
                              readable && !row->field->read_only && inspector->source.set != NULL);
    }
    if (!readable || tb_gui_values_same(&value, &row->shown))
    {
        return;
    }
    row->shown = value;
    inspector->filling = true;
    tb_gui_row_show(row, &value);
    inspector->filling = false;
}

/* The user changed a row's editor: write the field, and keep the edit. */
static void tb_gui_row_edited(tb_widget widget, tb_gui_inspector *inspector, size_t index)
{
    tb_gui_inspector_row *const row = &inspector->rows[index];
    const tb_inspector_source source = inspector->source;
    const tb_inspector_value before = row->shown;
    tb_inspector_value after = tb_gui_row_read(row);

    if (tb_gui_values_same(&before, &after))
    {
        return;
    }
    if (source.set == NULL || !source.set(source.object, row->field, &after))
    {
        /* Refused: its editor shows what the object has. */
        row->shown.type = TB_INSPECTOR_TYPE_COUNT;
        tb_gui_row_refresh(inspector, index);
        return;
    }
    /* What the object took, which may not be what was typed: a number kept
     * within its range. */
    (void)source.get(source.object, row->field, &after);
    row->shown = after;
    inspector->last_edited = index;
    /* A widget shown by its properties is read through the inspector's
     * own copy of its handle, which a history must not outlive: those
     * edits are not kept. */
    if (inspector->history != NULL && !tb_widget_alive(inspector->inspected) &&
        !tb_gui_values_same(&before, &after))
    {
        const tb_gui_inspector_edit edit = {.set = source.set,
                                            .object = source.object,
                                            .field = row->field,
                                            .before = before,
                                            .after = after};
        tb_history_push(
            inspector->history,
            &(tb_history_action){.name = row->field->label != NULL ? row->field->label
                                                                   : row->field->name,
                                 .data = &edit,
                                 .size = sizeof(edit),
                                 .undo = tb_gui_edit_back,
                                 .redo = tb_gui_edit_again,
                                 .merge = (uintptr_t)row->field ^ (uintptr_t)source.object,
                                 .merge_into = tb_gui_edit_merge});
    }
    inspector->filling = true;
    tb_gui_row_show(row, &after);
    inspector = tb_gui_inspector_of(widget);
    inspector->filling = false;
    tb_gui_values_changed(widget, inspector->command);
}

/* The inspector an editor is in, and its row: an editor's events come from
 * the editor, or from a widget in it. */
static void tb_gui_inspector_editor_changed(const tb_gui_event *event, void *user)
{
    tb_widget inspector_widget = event->widget;
    tb_gui_inspector *inspector = NULL;

    (void)user;
    while (tb_widget_alive(inspector_widget) && inspector == NULL)
    {
        inspector_widget = tb_widget_parent(inspector_widget);
        inspector = tb_gui_inspector_of(inspector_widget);
    }
    if (inspector == NULL || inspector->filling)
    {
        return;
    }
    for (size_t index = 0; index < inspector->row_count; index++)
    {
        if (tb_widget_equal(inspector->rows[index].editor, event->widget))
        {
            tb_gui_row_edited(inspector_widget, inspector, index);
            return;
        }
    }
}

/* Make the editor of a field, of the kind its type asks for. */
static tb_widget tb_gui_inspector_editor_for(tb_widget parent, const tb_inspector_field *field)
{
    const bool whole = field->type == TB_INSPECTOR_INT;
    const double step = field->step > 0.0 ? field->step : (whole ? 1.0 : 0.1);
    const bool bounded = tb_gui_field_bounded(field);
    tb_widget editor = TB_WIDGET_NONE;

    switch (field->type)
    {
    case TB_INSPECTOR_BOOL:
        editor = tb_checkbutton(
            parent, &(tb_checkbutton_desc){.text = "", .command = tb_gui_inspector_editor_changed});
        break;
    case TB_INSPECTOR_INT:
    case TB_INSPECTOR_FLOAT:
        editor = tb_spinbox(parent,
                            &(tb_spinbox_desc){.from = bounded ? (float)field->minimum : -FLT_MAX,
                                               .to = bounded ? (float)field->maximum : FLT_MAX,
                                               .increment = (float)step,
                                               .width = 10,
                                               .command = tb_gui_inspector_editor_changed});
        break;
    case TB_INSPECTOR_TEXT:
        editor = tb_entry(parent, &(tb_entry_desc){.width = 16});
        (void)tb_bind(editor, TB_GUI_EVENT_CHANGED, tb_gui_inspector_editor_changed, NULL);
        break;
    case TB_INSPECTOR_ENUM:
        editor =
            tb_combobox(parent, &(tb_combobox_desc){.values = field->choices,
                                                    .value_count = field->choice_count,
                                                    .width = 14,
                                                    .command = tb_gui_inspector_editor_changed});
        break;
    case TB_INSPECTOR_VEC2:
    case TB_INSPECTOR_VEC3:
    case TB_INSPECTOR_VEC4:
        editor = tb_vector(parent, &(tb_vector_desc){.count = tb_gui_vector_size(field->type),
                                                     .from = bounded ? (float)field->minimum : 0.0f,
                                                     .to = bounded ? (float)field->maximum : 0.0f,
                                                     .increment = (float)step,
                                                     .command = tb_gui_inspector_editor_changed});
        break;
    case TB_INSPECTOR_COLOR:
        editor = tb_colorbutton(
            parent, &(tb_color_desc){.alpha = true, .command = tb_gui_inspector_editor_changed});
        break;
    case TB_INSPECTOR_TYPE_COUNT:
        break;
    }
    return editor;
}

/* Destroy every row, and every heading. */
static void tb_gui_inspector_empty(tb_widget widget, tb_gui_inspector *inspector)
{
    tb_widget child = tb_widget_first_child(widget);

    while (tb_widget_alive(child))
    {
        const tb_widget next = tb_widget_next_sibling(child);
        tb_widget_destroy(child);
        child = next;
    }
    tb_free(inspector->rows);
    inspector->rows = NULL;
    inspector->row_count = 0;
    inspector->last_edited = SIZE_MAX;
}

/* Two columns in a container of rows: the labels', as wide as the
 * inspector asks at least, and the editors', which takes the rest. */
static void tb_gui_inspector_columns(tb_widget container, float label_width)
{
    (void)tb_grid_column_configure(container, 0, &(tb_grid_track){.minsize = label_width});
    (void)tb_grid_column_configure(container, 1, &(tb_grid_track){.weight = 1.0f});
}

static bool tb_gui_same_group(const char *a, const char *b)
{
    return (a == NULL && b == NULL) || (a != NULL && b != NULL && tb_str_equal(a, b));
}

/* Build a row for each field, under a heading for each run of fields of
 * one group. */
static void tb_gui_inspector_build(tb_widget widget)
{
    tb_gui_inspector *inspector = tb_gui_inspector_of(widget);
    const tb_inspector_source source = inspector->source;
    const float label_width =
        inspector->label_width > 0.0f ? inspector->label_width : TB_GUI_INSPECTOR_LABELS;
    tb_widget container = widget;
    int32_t top_row = 0;
    int32_t row_in = 0;

    inspector->rows = source.count > 0 ? tb_calloc(source.count, sizeof(*inspector->rows)) : NULL;
    inspector->row_count = source.count;
    tb_gui_inspector_columns(widget, label_width);
    for (size_t index = 0; index < source.count; index++)
    {
        const tb_inspector_field *const field = &source.fields[index];
        const char *const before = index > 0 ? source.fields[index - 1].group : NULL;

        if (index == 0 || !tb_gui_same_group(field->group, before))
        {
            container = widget;
            row_in = top_row;
            if (field->group != NULL)
            {
                const tb_widget group =
                    tb_expander(widget, &(tb_expander_desc){.text = field->group});
                (void)tb_grid(group, &(tb_grid_options){
                                         .row = top_row, .column_span = 2, .sticky = TB_STICKY_EW});
                top_row++;
                container = tb_expander_content(group);
                tb_gui_inspector_columns(container, label_width);
                row_in = 0;
            }
        }
        const tb_widget label = tb_label(
            container, &(tb_label_desc){.text = field->label != NULL ? field->label : field->name});
        const tb_widget editor = tb_gui_inspector_editor_for(container, field);
        (void)tb_grid(label, &(tb_grid_options){.row = row_in,
                                                .sticky = TB_STICKY_W,
                                                .padx = {0.0f, 8.0f},
                                                .pady = {2.0f, 2.0f}});
        (void)tb_grid(
            editor, &(tb_grid_options){
                        .row = row_in, .column = 1, .sticky = TB_STICKY_EW, .pady = {2.0f, 2.0f}});
        if (field->doc != NULL && field->doc[0] != '\0')
        {
            (void)tb_tooltip(label, &(tb_tooltip_desc){.text = field->doc});
        }
        row_in++;
        if (container.index == widget.index)
        {
            top_row = row_in;
        }
        inspector = tb_gui_inspector_of(widget);
        inspector->rows[index] =
            (tb_gui_inspector_row){.field = field,
                                   .editor = editor,
                                   .readable = true,
                                   /* No value is of this type: the first reading shows. */
                                   .shown = {.type = TB_INSPECTOR_TYPE_COUNT}};
        if (field->read_only || source.set == NULL)
        {
            tb_widget_set_enabled(editor, false);
        }
    }
}

static void tb_gui_inspector_forget_widget(tb_gui_inspector *inspector)
{
    tb_free(inspector->own_fields);
    inspector->own_fields = NULL;
    inspector->inspected = TB_WIDGET_NONE;
}

static bool tb_gui_inspector_show_source(tb_widget widget, const tb_inspector_source *source)
{
    tb_gui_inspector *const inspector = tb_gui_inspector_of(widget);

    if (inspector == NULL || (source != NULL && source->get == NULL))
    {
        return false;
    }
    tb_gui_inspector_empty(widget, inspector);
    inspector->source = source != NULL ? *source : (tb_inspector_source){0};
    if (source != NULL)
    {
        tb_gui_inspector_build(widget);
        tb_inspector_refresh(widget);
    }
    return true;
}

bool tb_inspector_show(tb_widget widget, const tb_inspector_source *source)
{
    tb_gui_inspector *const inspector = tb_gui_inspector_of(widget);

    if (inspector == NULL)
    {
        return false;
    }
    const bool shown = tb_gui_inspector_show_source(widget, source);
    if (shown)
    {
        /* The fields of a widget shown before are no longer pointed to. */
        tb_gui_inspector_forget_widget(tb_gui_inspector_of(widget));
    }
    return shown;
}

void tb_inspector_refresh(tb_widget widget)
{
    tb_gui_inspector *const inspector = tb_gui_inspector_of(widget);

    if (inspector == NULL || inspector->source.get == NULL)
    {
        return;
    }
    for (size_t index = 0; index < inspector->row_count; index++)
    {
        tb_gui_row_refresh(inspector, index);
    }
    /* A gesture ends when the mouse is let go and the focus has left the
     * editor: the next edit of the field is a step of its own. */
    if (inspector->history != NULL && inspector->last_edited < inspector->row_count &&
        !tb_widget_alive(widget.gui->pressed))
    {
        const tb_widget editor = inspector->rows[inspector->last_edited].editor;
        bool inside = false;
        for (tb_widget at = widget.gui->focus; tb_widget_alive(at); at = tb_widget_parent(at))
        {
            inside = inside || tb_widget_equal(at, editor);
        }
        if (!inside)
        {
            tb_history_seal(inspector->history);
            inspector->last_edited = SIZE_MAX;
        }
    }
}

size_t tb_inspector_row_count(tb_widget widget)
{
    const tb_gui_inspector *const inspector = tb_gui_inspector_of(widget);
    return inspector != NULL ? inspector->row_count : 0;
}

tb_widget tb_inspector_editor(tb_widget widget, size_t row)
{
    const tb_gui_inspector *const inspector = tb_gui_inspector_of(widget);

    if (inspector == NULL || row >= inspector->row_count)
    {
        return TB_WIDGET_NONE;
    }
    return inspector->rows[row].editor;
}

static void tb_gui_inspector_init(tb_widget widget, void *data)
{
    tb_gui_inspector *const inspector = data;

    (void)widget;
    inspector->last_edited = SIZE_MAX;
}

static void tb_gui_inspector_destroy(tb_widget widget, void *data)
{
    tb_gui_inspector *const inspector = data;

    (void)widget;
    tb_free(inspector->rows);
    tb_free(inspector->own_fields);
}

static const tb_gui_property tb_gui_inspector_properties[] = {
    {.name = "label_width",
     .type = TB_GUI_TYPE_FLOAT,
     .offset = offsetof(tb_gui_inspector, label_width)},
    {.name = "command", .type = TB_GUI_TYPE_COMMAND, .offset = offsetof(tb_gui_inspector, command)},
};

static const tb_widget_class tb_gui_inspector_kind = {
    .name = "inspector",
    .data_size = sizeof(tb_gui_inspector),
    .properties = tb_gui_inspector_properties,
    .property_count = TB_GUI_COUNT_OF(tb_gui_inspector_properties),
    .mouse_filter = TB_GUI_MOUSE_PASS,
    .init = tb_gui_inspector_init,
    .destroy = tb_gui_inspector_destroy};

static tb_gui_inspector *tb_gui_inspector_of(tb_widget widget)
{
    return tb_widget_class_of(widget) == &tb_gui_inspector_kind ? tb_widget_data(widget) : NULL;
}

const tb_widget_class *tb_inspector_class(void)
{
    return &tb_gui_inspector_kind;
}

tb_widget tb_inspector(tb_widget parent, const tb_inspector_desc *desc)
{
    const tb_inspector_desc chosen = desc != NULL ? *desc : (tb_inspector_desc){0};
    const tb_widget widget = tb_widget_create(parent, &tb_gui_inspector_kind);
    tb_gui_inspector *const inspector = tb_gui_inspector_of(widget);

    if (inspector == NULL)
    {
        return TB_WIDGET_NONE;
    }
    inspector->history = chosen.history;
    inspector->label_width = chosen.label_width;
    inspector->command = (tb_gui_command){chosen.command, chosen.user};
    return widget;
}

/* ---------------------------------------------------------------------------
 * A widget's properties as a source.
 * ------------------------------------------------------------------------- */

/* The type of field a property is shown as; TYPE_COUNT for one that is not. */
static tb_inspector_type tb_gui_property_field(const tb_gui_property *property)
{
    switch (property->type)
    {
    case TB_GUI_TYPE_BOOL:
        return TB_INSPECTOR_BOOL;
    case TB_GUI_TYPE_INT:
        return TB_INSPECTOR_INT;
    case TB_GUI_TYPE_FLOAT:
        return TB_INSPECTOR_FLOAT;
    case TB_GUI_TYPE_VEC2:
        return TB_INSPECTOR_VEC2;
    case TB_GUI_TYPE_COLOR:
        return TB_INSPECTOR_COLOR;
    case TB_GUI_TYPE_TEXT:
        return TB_INSPECTOR_TEXT;
    case TB_GUI_TYPE_ENUM:
        return TB_INSPECTOR_ENUM;
    case TB_GUI_TYPE_FLAGS:
    case TB_GUI_TYPE_FONT:
    case TB_GUI_TYPE_COMMAND:
    case TB_GUI_TYPE_VARIABLE:
    case TB_GUI_TYPE_COUNT:
        break;
    }
    return TB_INSPECTOR_TYPE_COUNT;
}

static bool tb_gui_widget_get(void *object, const tb_inspector_field *field,
                              tb_inspector_value *value)
{
    const tb_widget widget = *(const tb_widget *)object;
    tb_gui_value held = {0};

    *value = (tb_inspector_value){.type = field->type};
    if (!tb_widget_get(widget, field->name, &held))
    {
        return false;
    }
    switch (field->type)
    {
    case TB_INSPECTOR_BOOL:
        value->boolean = held.boolean;
        return true;
    case TB_INSPECTOR_INT:
        value->integer = held.integer;
        return true;
    case TB_INSPECTOR_FLOAT:
        value->number = (double)held.number;
        return true;
    case TB_INSPECTOR_TEXT: {
        const size_t length = held.text.length < TB_INSPECTOR_TEXT_SIZE - 1
                                  ? held.text.length
                                  : TB_INSPECTOR_TEXT_SIZE - 1;
        if (length > 0)
        {
            memcpy(value->text, held.text.bytes, length);
        }
        value->text[length] = '\0';
        return true;
    }
    case TB_INSPECTOR_ENUM:
        value->choice = held.integer;
        return true;
    case TB_INSPECTOR_VEC2:
        value->vector[0] = held.vec2.x;
        value->vector[1] = held.vec2.y;
        return true;
    case TB_INSPECTOR_COLOR:
        value->color = held.color;
        return true;
    case TB_INSPECTOR_VEC3:
    case TB_INSPECTOR_VEC4:
    case TB_INSPECTOR_TYPE_COUNT:
        break;
    }
    return false;
}

static bool tb_gui_widget_set(void *object, const tb_inspector_field *field,
                              const tb_inspector_value *value)
{
    const tb_widget widget = *(const tb_widget *)object;
    tb_gui_value held = {0};

    switch (field->type)
    {
    case TB_INSPECTOR_BOOL:
        held = tb_gui_bool(value->boolean);
        break;
    case TB_INSPECTOR_INT:
        held = tb_gui_int((int32_t)value->integer);
        break;
    case TB_INSPECTOR_FLOAT:
        held = tb_gui_float((float)value->number);
        break;
    case TB_INSPECTOR_TEXT:
        held = tb_gui_text(tb_text_from_cstr(value->text));
        break;
    case TB_INSPECTOR_ENUM:
        held = tb_gui_enum(value->choice);
        break;
    case TB_INSPECTOR_VEC2:
        held = tb_gui_vec2((tb_vec2){value->vector[0], value->vector[1]});
        break;
    case TB_INSPECTOR_COLOR:
        held = tb_gui_color(value->color);
        break;
    case TB_INSPECTOR_VEC3:
    case TB_INSPECTOR_VEC4:
    case TB_INSPECTOR_TYPE_COUNT:
        return false;
    }
    return tb_widget_set(widget, field->name, &held);
}

bool tb_inspector_show_widget(tb_widget widget, tb_widget shown)
{
    tb_gui_inspector *inspector = tb_gui_inspector_of(widget);
    const size_t count = tb_widget_property_count(shown);
    size_t common = 0;
    size_t kept = 0;

    if (inspector == NULL || !tb_widget_alive(shown))
    {
        return false;
    }
    (void)tb_gui_common_properties(&common);
    tb_inspector_field *const fields = tb_calloc(count > 0 ? count : 1, sizeof(*fields));
    for (size_t index = 0; index < count; index++)
    {
        const tb_gui_property *const property = tb_widget_property_at(shown, index);
        const tb_inspector_type type = tb_gui_property_field(property);
        if (type == TB_INSPECTOR_TYPE_COUNT)
        {
            continue;
        }
        fields[kept] = (tb_inspector_field){
            .name = property->name,
            .type = type,
            .group = index < common ? "Widget" : tb_widget_class_of(shown)->name,
            .choices = property->names,
            .choice_count = property->name_count,
            .step = type == TB_INSPECTOR_FLOAT ? 1.0 : 0.0};
        kept++;
    }
    /* The rows shown point to the fields shown before: they go first. */
    (void)tb_gui_inspector_show_source(widget, NULL);
    inspector = tb_gui_inspector_of(widget);
    tb_gui_inspector_forget_widget(inspector);
    inspector->own_fields = fields;
    inspector->inspected = shown;
    const tb_inspector_source source = {.fields = fields,
                                        .count = kept,
                                        .get = tb_gui_widget_get,
                                        .set = tb_gui_widget_set,
                                        .object = &inspector->inspected};
    return tb_gui_inspector_show_source(widget, &source);
}

void tb_gui_register_inspect(tb_gui *gui)
{
    (void)tb_gui_register_class(gui, &tb_gui_expander_kind);
    (void)tb_gui_register_class(gui, &tb_gui_vector_kind);
    (void)tb_gui_register_class(gui, &tb_gui_inspector_kind);
}
