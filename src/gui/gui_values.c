/* What the kinds that edit values share: numbers written by a format, the
 * measures and frames they draw by, the events a change sends, and their
 * registration with the engine's other kinds. */
#include "gui_values.h"

#include "badger/assert.h"
#include "badger/decimal.h"
#include "badger/fmt.h"
#include "badger/utf8.h"

#include <math.h>
#include <string.h>

/* What a line is when the theme has no font: its height, ascent, and
 * capitals, in ems; and a character's width. */
#define TB_GUI_FALLBACK_LINE 1.25f
#define TB_GUI_FALLBACK_ASCENT 0.95f
#define TB_GUI_FALLBACK_CAPS 0.7f
#define TB_GUI_FALLBACK_CHAR 0.55f
/* The most decimals a step's digits have, and how near a whole number a
 * step's multiple must be to count as one. */
#define TB_GUI_MOST_DIGITS 6
#define TB_GUI_DIGITS_TOLERANCE 1e-5
/* The widest and most precise a format may write. */
#define TB_GUI_MOST_FORMAT_WIDTH 32

/* ---------------------------------------------------------------------------
 * Numbers.
 * ------------------------------------------------------------------------- */

static bool tb_gui_is_digit(char character)
{
    return character >= '0' && character <= '9';
}

/* Digits at `*at`, at most TB_GUI_MOST_FORMAT_WIDTH: false for a number
 * larger. */
static bool tb_gui_skip_number(tb_text format, size_t *at)
{
    int32_t value = 0;

    while (*at < format.length && tb_gui_is_digit(format.bytes[*at]))
    {
        value = value * 10 + (format.bytes[*at] - '0');
        if (value > TB_GUI_MOST_FORMAT_WIDTH)
        {
            return false;
        }
        (*at)++;
    }
    return true;
}

/* A conversion after its `%`, at `*at`: whether it is one of a double's. */
static bool tb_gui_skip_conversion(tb_text format, size_t *at)
{
    static const char flags[] = "-+ #0";
    static const char conversions[] = "fFeEgG";

    while (*at < format.length && memchr(flags, format.bytes[*at], sizeof(flags) - 1) != NULL)
    {
        (*at)++;
    }
    if (!tb_gui_skip_number(format, at))
    {
        return false;
    }
    if (*at < format.length && format.bytes[*at] == '.')
    {
        (*at)++;
        if (!tb_gui_skip_number(format, at))
        {
            return false;
        }
    }
    if (*at >= format.length ||
        memchr(conversions, format.bytes[*at], sizeof(conversions) - 1) == NULL)
    {
        return false;
    }
    (*at)++;
    return true;
}

bool tb_gui_format_valid(tb_text format)
{
    size_t conversions = 0;

    for (size_t at = 0; at < format.length;)
    {
        if (format.bytes[at] == '\0')
        {
            return false;
        }
        if (format.bytes[at] != '%')
        {
            at++;
            continue;
        }
        at++;
        if (at < format.length && format.bytes[at] == '%')
        {
            at++;
            continue;
        }
        if (!tb_gui_skip_conversion(format, &at))
        {
            return false;
        }
        conversions++;
    }
    return format.length == 0 || conversions == 1;
}

tb_text tb_gui_format_number(tb_text format, double value, int32_t digits, char *buffer)
{
    char pattern[TB_GUI_NUMBER_CAPACITY] = {0};
    size_t required = 0;

    /* -0 is written 0. */
    value = value == 0.0 ? 0.0 : value;
    if (format.length > 0 && format.length < sizeof(pattern))
    {
        memcpy(pattern, format.bytes, format.length);
        (void)tb_fmt_buffer(buffer, TB_GUI_NUMBER_CAPACITY, pattern, value);
        return tb_text_from_cstr(buffer);
    }
    if (digits >= 0)
    {
        (void)tb_fmt_buffer(pattern, sizeof(pattern), "%%.%df", (int)digits);
        (void)tb_fmt_buffer(buffer, TB_GUI_NUMBER_CAPACITY, pattern, value);
        return tb_text_from_cstr(buffer);
    }
    if (tb_decimal_shortest(value, buffer, TB_GUI_NUMBER_CAPACITY, &required) != TB_DECIMAL_OK)
    {
        buffer[0] = '\0';
    }
    return tb_text_from_cstr(buffer);
}

int32_t tb_gui_step_digits(double step)
{
    double scaled = fabs(step);

    if (!(scaled > 0.0) || !isfinite(scaled))
    {
        return 0;
    }
    for (int32_t digits = 0; digits < TB_GUI_MOST_DIGITS; digits++)
    {
        if (fabs(scaled - floor(scaled + 0.5)) < TB_GUI_DIGITS_TOLERANCE * fmax(scaled, 1.0))
        {
            return digits;
        }
        scaled *= 10.0;
    }
    return TB_GUI_MOST_DIGITS;
}

bool tb_gui_read_number(tb_text text, double *value)
{
    const tb_text trimmed = tb_text_trim(text, tb_text_from_cstr(" \t"));
    double read = 0.0;

    if (trimmed.length == 0 ||
        tb_decimal_parse(trimmed.bytes, trimmed.length, &read) != TB_DECIMAL_OK || !isfinite(read))
    {
        return false;
    }
    *value = read;
    return true;
}

/* ---------------------------------------------------------------------------
 * What kinds draw by.
 * ------------------------------------------------------------------------- */

tb_ui_font_measures tb_gui_values_measures(tb_widget widget)
{
    const tb_gui_resolved_font resolved =
        tb_gui_widget_font(widget, TB_LITERAL(tb_font_spec) TB_ZERO);
    tb_ui_font_measures measures = {0};

    if (resolved.font == NULL)
    {
        measures.line_height = resolved.size * TB_GUI_FALLBACK_LINE;
        measures.ascent = resolved.size * TB_GUI_FALLBACK_ASCENT;
        measures.cap_height = resolved.size * TB_GUI_FALLBACK_CAPS;
        return measures;
    }
    tb_ui_font_measures_of(resolved.font, resolved.size, widget.gui->view.scale, &measures);
    return measures;
}

float tb_gui_values_char_width(tb_widget widget, int32_t characters)
{
    const tb_gui_text_block block = {.text = tb_text_from_cstr("0")};
    float width = tb_widget_measure_text(widget, &block).x;

    if (!(width > 0.0f))
    {
        width = tb_gui_widget_font(widget, TB_LITERAL(tb_font_spec) TB_ZERO).size *
                TB_GUI_FALLBACK_CHAR;
    }
    return width * (float)characters;
}

tb_gui_edges tb_gui_values_insets(tb_widget widget)
{
    const tb_style *const style = tb_style_in(widget, 0);
    const float border = style->border_width;

    return TB_LITERAL(tb_gui_edges){style->padding.left + border, style->padding.top + border,
                                    style->padding.right + border, style->padding.bottom + border};
}

float tb_gui_values_line_top(tb_widget widget, tb_canvas_rect rect)
{
    const tb_ui_font_measures measures = tb_gui_values_measures(widget);

    /* Capitals are centered: they are what the eye lines up. */
    return rect.y + rect.height * 0.5f + measures.cap_height * 0.5f - measures.ascent;
}

void tb_gui_values_paint_line(tb_gui_paint *paint, tb_text text, float x, tb_canvas_rect rect,
                              tb_canvas_rect clip, tb_vec4 color)
{
    tb_gui *const gui = paint->gui;
    const tb_gui_resolved_font resolved =
        tb_gui_widget_font(paint->widget, TB_LITERAL(tb_font_spec) TB_ZERO);
    const tb_ui_text_run run = {.font = resolved.font, .size = resolved.size};

    if (resolved.font == NULL || text.length == 0)
    {
        return;
    }
    tb_ui_paint_text_sized(
        &gui->paint, paint->layer, tb_ui_rect_intersect(paint->clip, clip), &run, text,
        TB_LITERAL(tb_vec2){x, tb_gui_values_line_top(paint->widget, rect)},
        tb_gui_measure_run(gui, &run, text), color, (tb_ui_id)paint->widget.index + 1u);
}

bool tb_gui_values_plain(const tb_gui_event *event)
{
    const uint32_t chords = TB_MODIFIER_CONTROL | TB_MODIFIER_ALT | TB_MODIFIER_SUPER;
    return (event->modifiers & chords) == 0;
}

void tb_gui_values_changed(tb_widget widget, tb_gui_command command)
{
    tb_gui_event event = tb_gui_event_for(widget, TB_GUI_EVENT_CHANGED);

    (void)tb_gui_send(widget, &event);
    if (tb_widget_alive(widget) && command.callback != NULL)
    {
        command.callback(&event, command.user);
    }
}

/* ---------------------------------------------------------------------------
 * Text being edited, found by its widget.
 * ------------------------------------------------------------------------- */

tb_gui_field *tb_gui_field_of(tb_widget widget)
{
    const tb_widget_class *const kind = tb_widget_class_of(widget);

    /* Each kind that edits text has its field first in its data: a table
     * and a tree hold one for the cell or the item edited in place, and edit
     * text only while one is. */
    if (kind == tb_entry_class() || kind == tb_text_box_class() || kind == tb_spinbox_class())
    {
        return (tb_gui_field *)tb_widget_data(widget);
    }
    if (kind == tb_table_view_class() && tb_table_view_editing(widget, NULL, NULL))
    {
        return (tb_gui_field *)tb_widget_data(widget);
    }
    if (kind == tb_treeview_class() && tb_treeview_editing(widget) != TB_TREE_ROOT)
    {
        return (tb_gui_field *)tb_widget_data(widget);
    }
    return NULL;
}

void tb_gui_refuse_edit(tb_widget widget)
{
    tb_gui_field *const field = tb_gui_field_of(widget);

    if (field != NULL)
    {
        field->refused = true;
    }
}

/* A widget's field, with the text its variable has now: text a variable
 * brought has no edits to take back. */
static tb_gui_field *tb_gui_field_now(tb_widget widget)
{
    tb_gui_field *const field = tb_gui_field_of(widget);

    if (field != NULL)
    {
        tb_gui_field_sync(field);
    }
    return field;
}

bool tb_widget_undo(tb_widget widget)
{
    tb_gui_field *const field = tb_gui_field_now(widget);
    return field != NULL && tb_gui_field_undo(widget, field);
}

bool tb_widget_redo(tb_widget widget)
{
    tb_gui_field *const field = tb_gui_field_now(widget);
    return field != NULL && tb_gui_field_redo(widget, field);
}

size_t tb_widget_undo_count(tb_widget widget)
{
    const tb_gui_field *const field = tb_gui_field_now(widget);
    return field != NULL ? tb_gui_field_undo_count(field) : 0;
}

size_t tb_widget_redo_count(tb_widget widget)
{
    const tb_gui_field *const field = tb_gui_field_now(widget);
    return field != NULL ? tb_gui_field_redo_count(field) : 0;
}

bool tb_widget_edit_text(tb_widget widget, size_t begin, size_t end, tb_text text)
{
    tb_gui_field *const field = tb_gui_field_now(widget);

    TB_ASSERT(text.bytes != NULL || text.length == 0);
    return field != NULL && tb_gui_field_edit(widget, field, begin, end, text);
}

bool tb_widget_put_text(tb_widget widget, size_t begin, size_t end, tb_text text)
{
    tb_gui_field *const field = tb_gui_field_now(widget);

    TB_ASSERT(text.bytes != NULL || text.length == 0);
    return field != NULL && tb_gui_field_put(field, begin, end, text);
}

static char tb_gui_folded(char letter, bool fold)
{
    return fold && letter >= 'A' && letter <= 'Z' ? (char)(letter - 'A' + 'a') : letter;
}

static bool tb_gui_word_byte(char byte)
{
    return (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') ||
           (byte >= '0' && byte <= '9') || byte == '_' || (unsigned char)byte >= 0x80u;
}

/* Whether a needle is in a text at an offset, as the flags ask. */
static bool tb_gui_found_at(tb_text text, tb_text needle, size_t at, uint32_t flags)
{
    const bool fold = (flags & TB_GUI_FIND_IGNORE_CASE) != 0;

    for (size_t index = 0; index < needle.length; index++)
    {
        if (tb_gui_folded(text.bytes[at + index], fold) != tb_gui_folded(needle.bytes[index], fold))
        {
            return false;
        }
    }
    if ((flags & TB_GUI_FIND_WHOLE_WORD) != 0)
    {
        const bool before = at > 0 && tb_gui_word_byte(text.bytes[at - 1]);
        const bool after =
            at + needle.length < text.length && tb_gui_word_byte(text.bytes[at + needle.length]);
        return !before && !after;
    }
    return true;
}

size_t tb_gui_find_text(tb_text text, tb_text needle, size_t from, uint32_t flags)
{
    TB_ASSERT(text.bytes != NULL || text.length == 0);
    TB_ASSERT(needle.bytes != NULL || needle.length == 0);
    if (needle.length == 0 || needle.length > text.length)
    {
        return SIZE_MAX;
    }
    const size_t last = text.length - needle.length;
    if ((flags & TB_GUI_FIND_BACKWARD) != 0)
    {
        /* The last match that ends at or before `from`. */
        if (from < needle.length)
        {
            return SIZE_MAX;
        }
        size_t at = from - needle.length < last ? from - needle.length : last;
        for (;;)
        {
            if (tb_gui_found_at(text, needle, at, flags))
            {
                return at;
            }
            if (at == 0)
            {
                return SIZE_MAX;
            }
            at--;
        }
    }
    for (size_t at = from; at <= last; at++)
    {
        if (tb_gui_found_at(text, needle, at, flags))
        {
            return at;
        }
    }
    return SIZE_MAX;
}

void tb_gui_text_position(tb_text text, size_t offset, size_t *line, size_t *column)
{
    TB_ASSERT(line != NULL);
    TB_ASSERT(column != NULL);
    const size_t until = offset < text.length ? offset : text.length;
    size_t lines = 1;
    size_t characters = 1;

    for (size_t at = 0; at < until; at++)
    {
        const unsigned char byte = (unsigned char)text.bytes[at];
        if (byte == '\n')
        {
            lines++;
            characters = 1;
        }
        else if ((byte & 0xC0u) != 0x80u)
        {
            /* A byte that begins a character, not one that goes on with it. */
            characters++;
        }
    }
    *line = lines;
    *column = characters;
}

size_t tb_gui_text_offset(tb_text text, size_t line, size_t column)
{
    size_t at = 0;
    size_t current = 1;

    /* Past the break that ends each line before the one asked for. */
    while (current < line && at < text.length)
    {
        current += text.bytes[at] == '\n' ? 1u : 0u;
        at++;
    }
    for (size_t passed = 1; passed < column && at < text.length && text.bytes[at] != '\n';)
    {
        at++;
        /* On to the byte that begins the next character. */
        while (at < text.length && ((unsigned char)text.bytes[at] & 0xC0u) == 0x80u)
        {
            at++;
        }
        passed++;
    }
    return at;
}

bool tb_widget_selection(tb_widget widget, size_t *caret, size_t *anchor)
{
    tb_gui_field *const field = tb_gui_field_of(widget);

    TB_ASSERT(caret != NULL);
    TB_ASSERT(anchor != NULL);
    if (field == NULL)
    {
        return false;
    }
    tb_gui_field_sync(field);
    *caret = field->editor.caret;
    *anchor = field->editor.anchor;
    return true;
}

bool tb_widget_select(tb_widget widget, size_t caret, size_t anchor)
{
    tb_gui_field *const field = tb_gui_field_of(widget);
    size_t boundary = 0;

    if (field == NULL)
    {
        return false;
    }
    tb_gui_field_sync(field);
    tb_ui_editor *const editor = &field->editor;
    caret = caret < editor->length ? caret : editor->length;
    anchor = anchor < editor->length ? anchor : editor->length;
    if (tb_utf8_boundary(editor->buffer, editor->length, caret, &boundary))
    {
        caret = boundary;
    }
    if (tb_utf8_boundary(editor->buffer, editor->length, anchor, &boundary))
    {
        anchor = boundary;
    }
    editor->caret = caret;
    editor->anchor = anchor;
    field->blink = widget.gui->time;
    return true;
}

/* ---------------------------------------------------------------------------
 * Registration.
 * ------------------------------------------------------------------------- */

void tb_gui_register_value_kinds(tb_gui *gui)
{
    const tb_widget_class *const kinds[] = {tb_checkbutton_class(), tb_radiobutton_class(),
                                            tb_entry_class(),       tb_text_box_class(),
                                            tb_spinbox_class(),     tb_scale_class(),
                                            tb_progressbar_class(), tb_combobox_class()};

    for (size_t index = 0; index < TB_GUI_VALUES_COUNT_OF(kinds); index++)
    {
        (void)tb_gui_register_class(gui, kinds[index]);
    }
}
