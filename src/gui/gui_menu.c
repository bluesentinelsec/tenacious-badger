/* Menus: the menu kind, a column of items shown as a popup (commands, check
 * and radio items, cascades to other menus, and separators, with their
 * accelerators' text and mnemonics), and the menubar kind, a row of titles
 * that each open a menu below it, after Tk's `menu`. Items are data, not
 * widgets. A menu is driven by the mouse, or by the arrows, Enter, and the
 * letters of its mnemonics; Escape is the popup layer's. */
#include "gui_internal.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* Ems between an item's label and its accelerator. */
#define TB_GUI_MENU_ACCELERATOR_GAP 2.0f
/* Items, and titles, a menu or menu bar first holds. */
#define TB_GUI_MENU_FIRST 8u
/* The part of a row's height the check, radio mark, and cascade arrow take. */
#define TB_GUI_MENU_MARK 0.3f
/* Units below the capitals' baseline a mnemonic is underlined at. */
#define TB_GUI_MENU_UNDERLINE_GAP 2.0f

/* ---------------------------------------------------------------------------
 * Labels and their mnemonics.
 * ------------------------------------------------------------------------- */

/* A label without its '&' marks, and the byte its mnemonic is at. */
typedef struct tb_gui_menu_label
{
    tb_gui_string text;
    size_t mnemonic_at; /* SIZE_MAX for none */
    char mnemonic;      /* lowercase ASCII; 0 for none */
} tb_gui_menu_label;

static char tb_gui_lower(char letter)
{
    return letter >= 'A' && letter <= 'Z' ? (char)(letter - 'A' + 'a') : letter;
}

/* Read a label: "&File" is "File", F its mnemonic; "&&" is an ampersand. */
static void tb_gui_menu_label_set(const tb_blocks *blocks, tb_gui_menu_label *label,
                                  const char *source)
{
    const tb_text text = tb_text_from_cstr(source != NULL ? source : "");
    char *const bytes = (char *)tb_blocks_alloc(blocks, text.length + 1);
    size_t length = 0;

    label->mnemonic_at = SIZE_MAX;
    label->mnemonic = 0;
    for (size_t at = 0; at < text.length; at++)
    {
        const bool marked = text.bytes[at] == '&' && at + 1 < text.length;
        if (marked && text.bytes[at + 1] != '&' && label->mnemonic_at == SIZE_MAX)
        {
            label->mnemonic_at = length;
            label->mnemonic = tb_gui_lower(text.bytes[at + 1]);
            continue;
        }
        if (marked && text.bytes[at + 1] == '&')
        {
            at++;
        }
        bytes[length] = text.bytes[at];
        length++;
    }
    bytes[length] = '\0';
    tb_gui_string_free(blocks, &label->text);
    label->text = TB_LITERAL(tb_gui_string){.bytes = bytes, .length = length};
}

/* The letter a key types, lowercase; 0 for a key of none. */
static char tb_gui_key_letter(tb_key key)
{
    if (key >= TB_KEY_A && key <= TB_KEY_Z)
    {
        return (char)('a' + (int)(key - TB_KEY_A));
    }
    if (key >= TB_KEY_0 && key <= TB_KEY_9)
    {
        return (char)('0' + (int)(key - TB_KEY_0));
    }
    return 0;
}

/* A menu's style: its box, and its items'. Its padding is each item's:
 * the room above and below a line, and at the ends of a separator. */
enum
{
    TB_GUI_MENU_SELECTION,   /* the active item */
    TB_GUI_MENU_ACCELERATOR, /* an accelerator's text */
    TB_GUI_MENU_SEPARATOR,   /* a separator's line */
    TB_GUI_MENU_MARK_WIDTH,  /* units a check's lines are wide; a cascade's are half */
    TB_GUI_MENU_UNDERLINE,   /* units a mnemonic's underline is wide */
    TB_GUI_MENU_ELEMENTS
};

static const tb_style_element tb_gui_menu_elements[TB_GUI_MENU_ELEMENTS] = {
    TB_ENTRY(TB_GUI_MENU_SELECTION, {"selection", TB_STYLE_COLOR}),
    TB_ENTRY(TB_GUI_MENU_ACCELERATOR, {"accelerator_color", TB_STYLE_COLOR}),
    TB_ENTRY(TB_GUI_MENU_SEPARATOR, {"separator_color", TB_STYLE_COLOR}),
    TB_ENTRY(TB_GUI_MENU_MARK_WIDTH, {"mark_width", TB_STYLE_NUMBER}),
    TB_ENTRY(TB_GUI_MENU_UNDERLINE, {"underline_width", TB_STYLE_NUMBER})};

static const tb_widget_style_desc tb_gui_menu_style = {.name = "Menu",
                                                       .states = TB_WIDGET_DISABLED,
                                                       .elements = tb_gui_menu_elements,
                                                       .element_count = TB_GUI_MENU_ELEMENTS};

/* A menu bar's: its box, and its titles'. Its padding is each title's. */
enum
{
    TB_GUI_MENUBAR_SELECTION, /* the title whose menu is open */
    TB_GUI_MENUBAR_HOT,       /* the title under the mouse */
    TB_GUI_MENUBAR_UNDERLINE, /* units a mnemonic's underline is wide */
    TB_GUI_MENUBAR_ELEMENTS
};

static const tb_style_element tb_gui_menubar_elements[TB_GUI_MENUBAR_ELEMENTS] = {
    TB_ENTRY(TB_GUI_MENUBAR_SELECTION, {"selection", TB_STYLE_COLOR}),
    TB_ENTRY(TB_GUI_MENUBAR_HOT, {"hot_color", TB_STYLE_COLOR}),
    TB_ENTRY(TB_GUI_MENUBAR_UNDERLINE, {"underline_width", TB_STYLE_NUMBER})};

static const tb_widget_style_desc tb_gui_menubar_style = {.name = "Menubar",
                                                          .states = TB_WIDGET_DISABLED,
                                                          .elements = tb_gui_menubar_elements,
                                                          .element_count = TB_GUI_MENUBAR_ELEMENTS};

/* Draw a label at the left of a rectangle, its mnemonic underlined. */
static void tb_gui_menu_draw_label(tb_gui_paint *paint, const tb_gui_menu_label *label,
                                   tb_canvas_rect rect, tb_vec4 color, float underline)
{
    tb_gui *const gui = paint->gui;
    const tb_text text = tb_gui_string_text(&label->text);
    const tb_gui_text_block block = {.text = text, .anchor = TB_GUI_ANCHOR_W};
    const tb_gui_resolved_font resolved =
        tb_gui_widget_font(paint->widget, TB_LITERAL(tb_font_spec) TB_ZERO);
    tb_ui_font_measures measures = {0};

    tb_gui_paint_text(paint, &block, rect, color);
    if (label->mnemonic_at == SIZE_MAX || resolved.font == NULL)
    {
        return;
    }
    const tb_gui_text_block before = {.text = tb_text_make(text.bytes, label->mnemonic_at)};
    const tb_gui_text_block through = {.text = tb_text_make(text.bytes, label->mnemonic_at + 1)};
    const float start = rect.x + tb_widget_measure_text(paint->widget, &before).x;
    const float end = rect.x + tb_widget_measure_text(paint->widget, &through).x;
    tb_ui_font_measures_of(resolved.font, resolved.size, gui->view.scale, &measures);
    const float y =
        rect.y + rect.height * 0.5f + measures.cap_height * 0.5f + TB_GUI_MENU_UNDERLINE_GAP;
    tb_gui_paint_line(paint, TB_LITERAL(tb_vec2){start, y}, TB_LITERAL(tb_vec2){end, y}, underline,
                      color);
}

/* A row of a menu, or a menu bar: a line, and its padding above and below. */
static float tb_gui_menu_row_height(tb_widget widget)
{
    const tb_style *const style = tb_style_in(widget, 0);
    return tb_gui_line_height(widget) + style->padding.top + style->padding.bottom;
}

static float tb_gui_label_width(tb_widget widget, const tb_gui_string *text)
{
    const tb_gui_text_block block = {.text = tb_gui_string_text(text)};
    return tb_widget_measure_text(widget, &block).x;
}

/* ---------------------------------------------------------------------------
 * Menus.
 * ------------------------------------------------------------------------- */

typedef struct tb_gui_menu_item
{
    int32_t kind; /* a tb_menu_item_kind */
    tb_gui_menu_label label;
    tb_gui_string accelerator;
    tb_gui_command command;
    bool checked;
    int32_t group;
    tb_widget submenu;
    bool disabled;
} tb_gui_menu_item;

typedef struct tb_gui_menu
{
    const tb_blocks *blocks; /* borrowed: the memory of the GUI the widget is of */
    tb_gui_menu_item *items;
    size_t count;
    size_t capacity;
    size_t active; /* SIZE_MAX for none */
} tb_gui_menu;

static tb_gui_menu *tb_gui_menu_of(tb_widget widget);

static void tb_gui_menu_init(tb_widget widget, void *data)
{
    tb_gui_menu *const menu = (tb_gui_menu *)data;

    menu->blocks = &widget.gui->blocks;
    menu->active = SIZE_MAX;
}

static void tb_gui_menu_destroy(tb_widget widget, void *data)
{
    tb_gui_menu *const menu = (tb_gui_menu *)data;

    (void)widget;
    for (size_t index = 0; index < menu->count; index++)
    {
        tb_gui_string_free(menu->blocks, &menu->items[index].label.text);
        tb_gui_string_free(menu->blocks, &menu->items[index].accelerator);
    }
    tb_blocks_free(menu->blocks, menu->items);
}

static bool tb_gui_menu_selectable(const tb_gui_menu_item *item)
{
    return item->kind != TB_MENU_ITEM_SEPARATOR && !item->disabled;
}

static float tb_gui_menu_item_height(tb_widget widget, const tb_gui_menu_item *item)
{
    if (item->kind == TB_MENU_ITEM_SEPARATOR)
    {
        const tb_style *const style = tb_style_in(widget, 0);
        return style->padding.top + style->padding.bottom + style->border_width;
    }
    return tb_gui_menu_row_height(widget);
}

/* An item's rectangle, in units of the GUI. */
static tb_canvas_rect tb_gui_menu_item_rect(tb_widget widget, const tb_gui_menu *menu, size_t index)
{
    const tb_canvas_rect rect = tb_widget_rect(widget);
    const float border = tb_style_in(widget, 0)->border_width;
    float top = rect.y + border;

    for (size_t at = 0; at < index; at++)
    {
        top += tb_gui_menu_item_height(widget, &menu->items[at]);
    }
    return TB_LITERAL(tb_canvas_rect){rect.x + border, top, rect.width - 2.0f * border,
                                      tb_gui_menu_item_height(widget, &menu->items[index])};
}

static size_t tb_gui_menu_item_at(tb_widget widget, const tb_gui_menu *menu, tb_vec2 point)
{
    for (size_t index = 0; index < menu->count; index++)
    {
        if (tb_ui_rect_contains(tb_gui_menu_item_rect(widget, menu, index), point))
        {
            return index;
        }
    }
    return SIZE_MAX;
}

static tb_vec2 tb_gui_menu_measure(tb_widget widget, const void *data)
{
    const tb_gui_menu *const menu = (const tb_gui_menu *)data;
    const tb_style *const style = tb_style_in(widget, 0);
    const float row = tb_gui_menu_row_height(widget);
    float labels = 0.0f;
    float accelerators = 0.0f;
    float height = 2.0f * style->border_width;

    for (size_t index = 0; index < menu->count; index++)
    {
        const tb_gui_menu_item *const item = &menu->items[index];
        labels = fmaxf(labels, tb_gui_label_width(widget, &item->label.text));
        accelerators = fmaxf(accelerators, tb_gui_label_width(widget, &item->accelerator));
        height += tb_gui_menu_item_height(widget, item);
    }
    if (accelerators > 0.0f)
    {
        accelerators += tb_gui_widget_font(widget, TB_LITERAL(tb_font_spec) TB_ZERO).size *
                        TB_GUI_MENU_ACCELERATOR_GAP;
    }
    /* A column for checks on the left, and for cascades' arrows on the right. */
    return TB_LITERAL(tb_vec2){2.0f * row + labels + accelerators + style->padding.left +
                                   style->padding.right + 2.0f * style->border_width,
                               height};
}

static void tb_gui_menu_draw_mark(tb_gui_paint *paint, const tb_gui_menu_item *item,
                                  tb_canvas_rect rect, tb_vec4 color, float thickness)
{
    const float size = rect.height * TB_GUI_MENU_MARK;
    const tb_vec2 middle = {rect.x + rect.height * 0.5f, rect.y + rect.height * 0.5f};

    if (item->kind == TB_MENU_ITEM_CHECK && item->checked)
    {
        tb_gui_paint_line(paint, TB_LITERAL(tb_vec2){middle.x - size, middle.y},
                          TB_LITERAL(tb_vec2){middle.x - size * 0.3f, middle.y + size * 0.7f},
                          thickness, color);
        tb_gui_paint_line(
            paint, TB_LITERAL(tb_vec2){middle.x - size * 0.3f, middle.y + size * 0.7f},
            TB_LITERAL(tb_vec2){middle.x + size, middle.y - size * 0.7f}, thickness, color);
    }
    if (item->kind == TB_MENU_ITEM_RADIO && item->checked)
    {
        const float radius = size * 0.6f;
        tb_gui_paint_fill(paint,
                          TB_LITERAL(tb_canvas_rect){middle.x - radius, middle.y - radius,
                                                     2.0f * radius, 2.0f * radius},
                          radius, color);
    }
    if (item->kind == TB_MENU_ITEM_CASCADE)
    {
        const float x = rect.x + rect.width - rect.height * 0.5f;
        tb_gui_paint_line(paint, TB_LITERAL(tb_vec2){x - size * 0.4f, middle.y - size},
                          TB_LITERAL(tb_vec2){x + size * 0.4f, middle.y}, thickness * 0.5f, color);
        tb_gui_paint_line(paint, TB_LITERAL(tb_vec2){x + size * 0.4f, middle.y},
                          TB_LITERAL(tb_vec2){x - size * 0.4f, middle.y + size}, thickness * 0.5f,
                          color);
    }
}

static void tb_gui_menu_draw_item(tb_widget widget, const tb_gui_menu *menu, tb_gui_paint *paint,
                                  size_t index)
{
    const tb_gui_menu_item *const item = &menu->items[index];
    /* A disabled item is drawn as the menu is when disabled. */
    const tb_style *const style =
        tb_style_in(widget, tb_widget_state(widget) | (item->disabled ? TB_WIDGET_DISABLED : 0u));
    const tb_canvas_rect rect = tb_gui_menu_item_rect(widget, menu, index);
    const tb_vec4 color = style->text_color;
    const float row = tb_gui_menu_row_height(widget);

    if (item->kind == TB_MENU_ITEM_SEPARATOR)
    {
        const float y = rect.y + rect.height * 0.5f;
        tb_gui_paint_line(paint, TB_LITERAL(tb_vec2){rect.x + style->padding.left, y},
                          TB_LITERAL(tb_vec2){rect.x + rect.width - style->padding.right, y},
                          style->border_width, tb_style_color(style, TB_GUI_MENU_SEPARATOR));
        return;
    }
    if (index == menu->active && !item->disabled)
    {
        /* In a menu of round corners, the active item is round too, and
         * drawn inside the menu's edge, so that it stays within them. */
        const float inset = style->radius * 0.5f;
        tb_gui_paint_fill(paint,
                          TB_LITERAL(tb_canvas_rect){rect.x + inset, rect.y,
                                                     fmaxf(rect.width - 2.0f * inset, 0.0f),
                                                     rect.height},
                          inset, tb_style_color(style, TB_GUI_MENU_SELECTION));
    }
    tb_gui_menu_draw_mark(paint, item, rect, color, tb_style_number(style, TB_GUI_MENU_MARK_WIDTH));
    const tb_canvas_rect text = {rect.x + row, rect.y,
                                 fmaxf(rect.width - 2.0f * row - style->padding.right, 0.0f),
                                 rect.height};
    tb_gui_menu_draw_label(paint, &item->label, text, color,
                           tb_style_number(style, TB_GUI_MENU_UNDERLINE));
    if (item->accelerator.length > 0)
    {
        const tb_gui_text_block block = {.text = tb_gui_string_text(&item->accelerator),
                                         .anchor = TB_GUI_ANCHOR_E};
        tb_gui_paint_text(paint, &block, text, tb_style_color(style, TB_GUI_MENU_ACCELERATOR));
    }
}

static void tb_gui_menu_draw(tb_widget widget, const void *data, tb_gui_paint *paint)
{
    const tb_gui_menu *const menu = (const tb_gui_menu *)data;

    tb_gui_paint_box(paint, tb_gui_paint_rect(paint), tb_style_of(widget));
    for (size_t index = 0; index < menu->count; index++)
    {
        tb_gui_menu_draw_item(widget, menu, paint, index);
    }
}

/* The popup level a menu is shown at; SIZE_MAX when it is not shown. */
static size_t tb_gui_menu_level(tb_widget widget)
{
    return tb_widget_is_popup(widget) ? tb_gui_popup_level(widget.gui, widget.index, false)
                                      : SIZE_MAX;
}

/* The next item that can be chosen from one, forward or back, around the
 * ends; SIZE_MAX when there is none. */
static size_t tb_gui_menu_step(const tb_gui_menu *menu, size_t from, bool forward)
{
    size_t at = from;

    for (size_t tried = 0; tried < menu->count; tried++)
    {
        if (at == SIZE_MAX)
        {
            at = forward ? 0 : menu->count - 1;
        }
        else if (forward)
        {
            at = at + 1 < menu->count ? at + 1 : 0;
        }
        else
        {
            at = at > 0 ? at - 1 : menu->count - 1;
        }
        if (tb_gui_menu_selectable(&menu->items[at]))
        {
            return at;
        }
    }
    return SIZE_MAX;
}

/* Close the popups in front of a menu: its cascade. */
static void tb_gui_menu_close_cascade(tb_widget widget)
{
    const size_t level = tb_gui_menu_level(widget);

    if (level != SIZE_MAX)
    {
        tb_gui_close_popups_from(widget.gui, level + 1, false);
    }
}

/* Open the cascade of an item, beside it; its first item active when it is
 * opened by a key. */
static void tb_gui_menu_open_cascade(tb_widget widget, tb_gui_menu *menu, size_t index, bool by_key)
{
    const tb_widget submenu = menu->items[index].submenu;
    tb_gui_menu *const sub = tb_gui_menu_of(submenu);

    if (sub == NULL || tb_widget_is_popup(submenu))
    {
        return;
    }
    tb_gui_menu_close_cascade(widget);
    sub->active = by_key ? tb_gui_menu_step(sub, SIZE_MAX, true) : SIZE_MAX;
    (void)tb_widget_popup(submenu,
                          TB_TEMPORARY(tb_gui_popup_options,
                                       .anchor = tb_gui_menu_item_rect(widget, menu, index),
                                       .placement = TB_GUI_POPUP_RIGHT));
}

/* Choose an item: a cascade opens; any other item closes the menus, is
 * checked as its kind has it, and calls its command. */
static void tb_gui_menu_activate(tb_widget widget, tb_gui_menu *menu, size_t index, bool by_key,
                                 const tb_gui_event *cause)
{
    tb_gui_menu_item *const item = &menu->items[index];

    if (!tb_gui_menu_selectable(item))
    {
        return;
    }
    if (item->kind == TB_MENU_ITEM_CASCADE)
    {
        tb_gui_menu_open_cascade(widget, menu, index, by_key);
        return;
    }
    if (item->kind == TB_MENU_ITEM_CHECK)
    {
        item->checked = !item->checked;
    }
    if (item->kind == TB_MENU_ITEM_RADIO)
    {
        for (size_t at = 0; at < menu->count; at++)
        {
            if (menu->items[at].kind == TB_MENU_ITEM_RADIO && menu->items[at].group == item->group)
            {
                menu->items[at].checked = at == index;
            }
        }
    }
    const tb_gui_command command = item->command;
    tb_gui_close_popups(widget.gui);
    if (command.callback != NULL)
    {
        tb_gui_event event = *cause;
        event.kind = TB_GUI_EVENT_COMMAND;
        event.widget = widget;
        event.target = widget;
        command.callback(&event, command.user);
    }
}

static void tb_gui_menu_motion(tb_widget widget, tb_gui_menu *menu, const tb_gui_event *event)
{
    const size_t index = tb_gui_menu_item_at(widget, menu, event->position);

    if (index == SIZE_MAX || index == menu->active)
    {
        return;
    }
    menu->active = tb_gui_menu_selectable(&menu->items[index]) ? index : SIZE_MAX;
    if (menu->active != SIZE_MAX && menu->items[index].kind == TB_MENU_ITEM_CASCADE)
    {
        tb_gui_menu_open_cascade(widget, menu, index, false);
        return;
    }
    tb_gui_menu_close_cascade(widget);
}

static bool tb_gui_menu_mnemonic(tb_widget widget, tb_gui_menu *menu, const tb_gui_event *event)
{
    const char letter = tb_gui_key_letter(event->key);

    for (size_t index = 0; letter != 0 && index < menu->count; index++)
    {
        if (menu->items[index].label.mnemonic == letter &&
            tb_gui_menu_selectable(&menu->items[index]))
        {
            menu->active = index;
            tb_gui_menu_activate(widget, menu, index, true, event);
            return true;
        }
    }
    return false;
}

static bool tb_gui_menu_key(tb_widget widget, tb_gui_menu *menu, const tb_gui_event *event)
{
    const bool cascade = tb_gui_menu_of(tb_widget_parent(widget)) != NULL;

    /* A key a cascade did not use passes its menu on to the menu bar. */
    if (!tb_widget_equal(event->target, widget))
    {
        return false;
    }
    if (event->key == TB_KEY_UP || event->key == TB_KEY_DOWN)
    {
        menu->active = tb_gui_menu_step(menu, menu->active, event->key == TB_KEY_DOWN);
        tb_gui_menu_close_cascade(widget);
        return true;
    }
    if (event->key == TB_KEY_RIGHT && menu->active != SIZE_MAX &&
        menu->items[menu->active].kind == TB_MENU_ITEM_CASCADE)
    {
        tb_gui_menu_open_cascade(widget, menu, menu->active, true);
        return true;
    }
    if (event->key == TB_KEY_LEFT && cascade)
    {
        tb_widget_close_popup(widget);
        return true;
    }
    if ((event->key == TB_KEY_ENTER || event->key == TB_KEY_SPACE) && menu->active != SIZE_MAX)
    {
        tb_gui_menu_activate(widget, menu, menu->active, true, event);
        return true;
    }
    return tb_gui_menu_mnemonic(widget, menu, event);
}

static bool tb_gui_menu_event(tb_widget widget, void *data, const tb_gui_event *event)
{
    tb_gui_menu *const menu = (tb_gui_menu *)data;

    switch (event->kind)
    {
    case TB_GUI_EVENT_MOTION:
        tb_gui_menu_motion(widget, menu, event);
        return true;
    case TB_GUI_EVENT_LEAVE: {
        /* The item whose cascade is open stays lit. */
        const bool open =
            menu->active != SIZE_MAX && tb_widget_is_popup(menu->items[menu->active].submenu);
        menu->active = open ? menu->active : SIZE_MAX;
        return false;
    }
    case TB_GUI_EVENT_CLICK: {
        const size_t index = tb_gui_menu_item_at(widget, menu, event->position);
        if (event->button == TB_MOUSE_BUTTON_LEFT && index != SIZE_MAX)
        {
            tb_gui_menu_activate(widget, menu, index, false, event);
        }
        return true;
    }
    case TB_GUI_EVENT_KEY:
        return tb_gui_menu_key(widget, menu, event);
    case TB_GUI_EVENT_POPUP_CLOSE:
        menu->active = SIZE_MAX;
        return true;
    case TB_GUI_EVENT_ENTER:
    case TB_GUI_EVENT_PRESS:
    case TB_GUI_EVENT_RELEASE:
    case TB_GUI_EVENT_DOUBLE_CLICK:
    case TB_GUI_EVENT_WHEEL:
    case TB_GUI_EVENT_TEXT:
    case TB_GUI_EVENT_FOCUS_IN:
    case TB_GUI_EVENT_FOCUS_OUT:
    case TB_GUI_EVENT_RESIZE:
    case TB_GUI_EVENT_COMMAND:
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

/* What a layout file cannot hold yet (tb_widget_class::unsaved). */
static const char *tb_gui_menu_unsaved(tb_widget widget, const void *data)
{
    const tb_gui_menu *const menu = (const tb_gui_menu *)data;

    (void)widget;
    return menu->count > 0 ? "menu items" : NULL;
}

static const tb_widget_class tb_gui_menu_kind = {.name = "menu",
                                                 .data_size = sizeof(tb_gui_menu),
                                                 .mouse_filter = TB_GUI_MOUSE_STOP,
                                                 .role = TB_GUI_ROLE_MENU,
                                                 .init = tb_gui_menu_init,
                                                 .destroy = tb_gui_menu_destroy,
                                                 .measure = tb_gui_menu_measure,
                                                 .draw = tb_gui_menu_draw,
                                                 .event = tb_gui_menu_event,
                                                 .style = &tb_gui_menu_style,
                                                 .unsaved = tb_gui_menu_unsaved};

static tb_gui_menu *tb_gui_menu_of(tb_widget widget)
{
    return (tb_gui_menu *)(tb_widget_class_of(widget) == &tb_gui_menu_kind ? tb_widget_data(widget)
                                                                           : NULL);
}

const tb_widget_class *tb_menu_class(void)
{
    return &tb_gui_menu_kind;
}

tb_widget tb_menu(tb_widget parent)
{
    return tb_widget_create(parent, &tb_gui_menu_kind);
}

size_t tb_menu_add(tb_widget menu, const tb_menu_item_desc *item)
{
    tb_gui_menu *const data = tb_gui_menu_of(menu);

    TB_ASSERT(item != NULL);
    TB_ASSERT((uint32_t)item->kind <= (uint32_t)TB_MENU_ITEM_SEPARATOR);
    if (data == NULL)
    {
        return SIZE_MAX;
    }
    if (data->count == data->capacity)
    {
        data->capacity = data->capacity == 0 ? TB_GUI_MENU_FIRST : data->capacity * 2;
        data->items = (tb_gui_menu_item *)tb_blocks_realloc_array(
            data->blocks, data->items, data->capacity, sizeof(*data->items));
    }
    tb_gui_menu_item *const added = &data->items[data->count];
    *added = TB_LITERAL(tb_gui_menu_item){.kind = (int32_t)item->kind,
                                          .command = {item->command, item->user},
                                          .checked = item->checked,
                                          .group = item->group,
                                          .submenu = item->submenu,
                                          .disabled = item->disabled};
    tb_gui_menu_label_set(data->blocks, &added->label, item->label);
    tb_gui_string_set(data->blocks, &added->accelerator,
                      tb_text_from_cstr(item->accelerator != NULL ? item->accelerator : ""));
    data->count++;
    tb_gui_mark_widget_layout(menu.gui, menu.index);
    return data->count - 1;
}

size_t tb_menu_item_count(tb_widget menu)
{
    const tb_gui_menu *const data = tb_gui_menu_of(menu);
    return data != NULL ? data->count : 0;
}

bool tb_menu_item_checked(tb_widget menu, size_t index)
{
    const tb_gui_menu *const data = tb_gui_menu_of(menu);
    return data != NULL && index < data->count && data->items[index].checked;
}

bool tb_menu_set_checked(tb_widget menu, size_t index, bool checked)
{
    tb_gui_menu *const data = tb_gui_menu_of(menu);

    if (data == NULL || index >= data->count)
    {
        return false;
    }
    tb_gui_menu_item *const item = &data->items[index];
    if (item->kind != TB_MENU_ITEM_CHECK && item->kind != TB_MENU_ITEM_RADIO)
    {
        return false;
    }
    /* A radio item turned on turns the others of its group off, as a click
     * does. */
    for (size_t at = 0; checked && item->kind == TB_MENU_ITEM_RADIO && at < data->count; at++)
    {
        if (data->items[at].kind == TB_MENU_ITEM_RADIO && data->items[at].group == item->group)
        {
            data->items[at].checked = false;
        }
    }
    item->checked = checked;
    return true;
}

bool tb_menu_set_item_enabled(tb_widget menu, size_t index, bool enabled)
{
    tb_gui_menu *const data = tb_gui_menu_of(menu);

    if (data == NULL || index >= data->count)
    {
        return false;
    }
    data->items[index].disabled = !enabled;
    return true;
}

tb_text tb_menu_item_label(tb_widget menu, size_t index)
{
    const tb_gui_menu *const data = tb_gui_menu_of(menu);

    if (data == NULL || index >= data->count)
    {
        return tb_text_make("", 0);
    }
    return tb_text_make(data->items[index].label.text.bytes, data->items[index].label.text.length);
}

bool tb_menu_set_item_label(tb_widget menu, size_t index, const char *label)
{
    tb_gui_menu *const data = tb_gui_menu_of(menu);

    if (data == NULL || index >= data->count || data->items[index].kind == TB_MENU_ITEM_SEPARATOR)
    {
        return false;
    }
    tb_gui_menu_label_set(data->blocks, &data->items[index].label, label);
    /* Another label may be another width. */
    tb_gui_mark_widget_layout(menu.gui, menu.index);
    return true;
}

size_t tb_menu_active(tb_widget menu)
{
    const tb_gui_menu *const data = tb_gui_menu_of(menu);
    return data != NULL ? data->active : SIZE_MAX;
}

bool tb_menu_invoke(tb_widget menu, size_t index)
{
    tb_gui_menu *const data = tb_gui_menu_of(menu);

    if (data == NULL || index >= data->count || !tb_gui_menu_selectable(&data->items[index]))
    {
        return false;
    }
    const tb_gui_event cause = {.kind = TB_GUI_EVENT_COMMAND, .widget = menu, .target = menu};
    tb_gui_menu_activate(menu, data, index, true, &cause);
    return true;
}

bool tb_menu_popup(tb_widget menu, tb_vec2 position)
{
    tb_gui_menu *const data = tb_gui_menu_of(menu);

    if (data == NULL)
    {
        return false;
    }
    tb_gui_close_popups(menu.gui);
    data->active = SIZE_MAX;
    return tb_widget_popup(menu, TB_TEMPORARY(tb_gui_popup_options,
                                              .anchor = {.x = position.x, .y = position.y},
                                              .placement = TB_GUI_POPUP_AT));
}

/* ---------------------------------------------------------------------------
 * Menu bars.
 * ------------------------------------------------------------------------- */

typedef struct tb_gui_menubar_entry
{
    tb_gui_menu_label label;
    tb_widget menu;
} tb_gui_menubar_entry;

typedef struct tb_gui_menubar
{
    const tb_blocks *blocks; /* borrowed: the memory of the GUI the widget is of */
    tb_gui_menubar_entry *entries;
    size_t count;
    size_t capacity;
    size_t hot; /* SIZE_MAX for none */
    /* Its items' accelerators are chosen by their keys, and Alt opens it. */
    bool accelerators;
} tb_gui_menubar;

static tb_gui_menubar *tb_gui_menubar_of(tb_widget widget);

static void tb_gui_menubar_init(tb_widget widget, void *data)
{
    tb_gui_menubar *const bar = (tb_gui_menubar *)data;

    bar->blocks = &widget.gui->blocks;
    bar->hot = SIZE_MAX;
    bar->accelerators = true;
}

static void tb_gui_menubar_destroy(tb_widget widget, void *data)
{
    tb_gui_menubar *const bar = (tb_gui_menubar *)data;

    (void)widget;
    for (size_t index = 0; index < bar->count; index++)
    {
        tb_gui_string_free(bar->blocks, &bar->entries[index].label.text);
    }
    tb_blocks_free(bar->blocks, bar->entries);
}

static float tb_gui_menubar_entry_width(tb_widget widget, const tb_gui_menubar_entry *entry)
{
    const tb_style *const style = tb_style_in(widget, 0);
    return tb_gui_label_width(widget, &entry->label.text) + style->padding.left +
           style->padding.right;
}

static tb_canvas_rect tb_gui_menubar_entry_rect(tb_widget widget, const tb_gui_menubar *bar,
                                                size_t index)
{
    const tb_canvas_rect rect = tb_widget_rect(widget);
    float left = rect.x;

    for (size_t at = 0; at < index; at++)
    {
        left += tb_gui_menubar_entry_width(widget, &bar->entries[at]);
    }
    return TB_LITERAL(tb_canvas_rect){
        left, rect.y, tb_gui_menubar_entry_width(widget, &bar->entries[index]), rect.height};
}

static size_t tb_gui_menubar_entry_at(tb_widget widget, const tb_gui_menubar *bar, tb_vec2 point)
{
    for (size_t index = 0; index < bar->count; index++)
    {
        if (tb_ui_rect_contains(tb_gui_menubar_entry_rect(widget, bar, index), point))
        {
            return index;
        }
    }
    return SIZE_MAX;
}

/* The entry whose menu is open, or SIZE_MAX. */
static size_t tb_gui_menubar_open_entry(const tb_gui_menubar *bar)
{
    for (size_t index = 0; index < bar->count; index++)
    {
        if (tb_widget_is_popup(bar->entries[index].menu))
        {
            return index;
        }
    }
    return SIZE_MAX;
}

static void tb_gui_menubar_open(tb_widget widget, const tb_gui_menubar *bar, size_t index,
                                bool by_key)
{
    const tb_widget menu = bar->entries[index].menu;
    tb_gui_menu *const data = tb_gui_menu_of(menu);

    tb_gui_close_popups(widget.gui);
    if (data == NULL)
    {
        return;
    }
    data->active = by_key ? tb_gui_menu_step(data, SIZE_MAX, true) : SIZE_MAX;
    (void)tb_widget_popup(menu,
                          TB_TEMPORARY(tb_gui_popup_options,
                                       .anchor = tb_gui_menubar_entry_rect(widget, bar, index),
                                       .placement = TB_GUI_POPUP_BELOW));
}

static tb_vec2 tb_gui_menubar_measure(tb_widget widget, const void *data)
{
    const tb_gui_menubar *const bar = (const tb_gui_menubar *)data;
    float width = 0.0f;

    for (size_t index = 0; index < bar->count; index++)
    {
        width += tb_gui_menubar_entry_width(widget, &bar->entries[index]);
    }
    return TB_LITERAL(tb_vec2){width, tb_gui_menu_row_height(widget)};
}

static void tb_gui_menubar_draw(tb_widget widget, const void *data, tb_gui_paint *paint)
{
    const tb_gui_menubar *const bar = (const tb_gui_menubar *)data;
    const tb_style *const style = tb_style_of(widget);
    const size_t open = tb_gui_menubar_open_entry(bar);

    tb_gui_paint_box(paint, tb_gui_paint_rect(paint), style);
    for (size_t index = 0; index < bar->count; index++)
    {
        const tb_canvas_rect rect = tb_gui_menubar_entry_rect(widget, bar, index);
        if (index == open)
        {
            tb_gui_paint_fill(paint, rect, 0.0f, tb_style_color(style, TB_GUI_MENUBAR_SELECTION));
        }
        else if (index == bar->hot)
        {
            tb_gui_paint_fill(paint, rect, 0.0f, tb_style_color(style, TB_GUI_MENUBAR_HOT));
        }
        tb_gui_menu_draw_label(paint, &bar->entries[index].label,
                               tb_ui_rect_inset(rect, style->padding.left, 0.0f), style->text_color,
                               tb_style_number(style, TB_GUI_MENUBAR_UNDERLINE));
    }
}

static bool tb_gui_menubar_key(tb_widget widget, const tb_gui_menubar *bar,
                               const tb_gui_event *event)
{
    const size_t open = tb_gui_menubar_open_entry(bar);

    if (open == SIZE_MAX || bar->count == 0)
    {
        return false;
    }
    if (event->key == TB_KEY_LEFT)
    {
        tb_gui_menubar_open(widget, bar, open > 0 ? open - 1 : bar->count - 1, true);
        return true;
    }
    if (event->key == TB_KEY_RIGHT)
    {
        tb_gui_menubar_open(widget, bar, open + 1 < bar->count ? open + 1 : 0, true);
        return true;
    }
    return false;
}

static bool tb_gui_menubar_event(tb_widget widget, void *data, const tb_gui_event *event)
{
    tb_gui_menubar *const bar = (tb_gui_menubar *)data;

    switch (event->kind)
    {
    case TB_GUI_EVENT_PRESS: {
        const size_t index = tb_gui_menubar_entry_at(widget, bar, event->position);
        if (event->button == TB_MOUSE_BUTTON_LEFT && index != SIZE_MAX)
        {
            tb_gui_menubar_open(widget, bar, index, false);
        }
        return true;
    }
    case TB_GUI_EVENT_MOTION: {
        /* With a menu open, the mouse over another title opens its menu. */
        const size_t open = tb_gui_menubar_open_entry(bar);
        bar->hot = tb_gui_menubar_entry_at(widget, bar, event->position);
        if (open != SIZE_MAX && bar->hot != SIZE_MAX && bar->hot != open)
        {
            tb_gui_menubar_open(widget, bar, bar->hot, false);
        }
        return true;
    }
    case TB_GUI_EVENT_LEAVE:
        bar->hot = SIZE_MAX;
        return false;
    case TB_GUI_EVENT_KEY:
        return tb_gui_menubar_key(widget, bar, event);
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

/* What a layout file cannot hold yet (tb_widget_class::unsaved). */
static const char *tb_gui_menubar_unsaved(tb_widget widget, const void *data)
{
    const tb_gui_menubar *const bar = (const tb_gui_menubar *)data;

    (void)widget;
    return bar->count > 0 ? "menu bar entries" : NULL;
}

static const tb_gui_property tb_gui_menubar_properties[] = {
    {.name = "accelerators",
     .type = TB_GUI_TYPE_BOOL,
     .offset = offsetof(tb_gui_menubar, accelerators)},
};

static const tb_widget_class tb_gui_menubar_kind = {.name = "menubar",
                                                    .data_size = sizeof(tb_gui_menubar),
                                                    .properties = tb_gui_menubar_properties,
                                                    .property_count = 1,
                                                    .mouse_filter = TB_GUI_MOUSE_STOP,
                                                    .role = TB_GUI_ROLE_MENU_BAR,
                                                    .init = tb_gui_menubar_init,
                                                    .destroy = tb_gui_menubar_destroy,
                                                    .measure = tb_gui_menubar_measure,
                                                    .draw = tb_gui_menubar_draw,
                                                    .event = tb_gui_menubar_event,
                                                    .style = &tb_gui_menubar_style,
                                                    .unsaved = tb_gui_menubar_unsaved};

static tb_gui_menubar *tb_gui_menubar_of(tb_widget widget)
{
    return (tb_gui_menubar *)(tb_widget_class_of(widget) == &tb_gui_menubar_kind
                                  ? tb_widget_data(widget)
                                  : NULL);
}

/* ---------------------------------------------------------------------------
 * Accelerators, and Alt.
 * ------------------------------------------------------------------------- */

typedef struct tb_gui_key_alias
{
    const char *name; /* lowercase */
    tb_key key;
} tb_gui_key_alias;

/* The names an accelerator's text gives its key, beside a letter, a digit
 * and F1 to F12: what menus write. */
static const tb_gui_key_alias tb_gui_key_aliases[] = {
    {"del", TB_KEY_DELETE},     {"delete", TB_KEY_DELETE},       {"ins", TB_KEY_INSERT},
    {"insert", TB_KEY_INSERT},  {"esc", TB_KEY_ESCAPE},          {"escape", TB_KEY_ESCAPE},
    {"enter", TB_KEY_ENTER},    {"return", TB_KEY_ENTER},        {"space", TB_KEY_SPACE},
    {"tab", TB_KEY_TAB},        {"backspace", TB_KEY_BACKSPACE}, {"home", TB_KEY_HOME},
    {"end", TB_KEY_END},        {"pgup", TB_KEY_PAGE_UP},        {"pageup", TB_KEY_PAGE_UP},
    {"pgdn", TB_KEY_PAGE_DOWN}, {"pagedown", TB_KEY_PAGE_DOWN},  {"up", TB_KEY_UP},
    {"down", TB_KEY_DOWN},      {"left", TB_KEY_LEFT},           {"right", TB_KEY_RIGHT},
    {"`", TB_KEY_GRAVE},
};

/* The bits an accelerator's words set: Control and Command are one, since
 * a menu that says "Ctrl+S" is Command+S on a Mac. */
#define TB_GUI_ACCELERATOR_COMMAND ((uint32_t)TB_MODIFIER_CONTROL)

static uint32_t tb_gui_accelerator_modifiers(uint32_t modifiers)
{
    uint32_t folded = modifiers & ((uint32_t)TB_MODIFIER_SHIFT | (uint32_t)TB_MODIFIER_ALT);

    if ((modifiers & ((uint32_t)TB_MODIFIER_CONTROL | (uint32_t)TB_MODIFIER_SUPER)) != 0)
    {
        folded |= TB_GUI_ACCELERATOR_COMMAND;
    }
    return folded;
}

/* Whether a word of an accelerator, lowercase and `length` bytes, is `name`. */
static bool tb_gui_word_is(const char *word, size_t length, const char *name)
{
    return tb_str_length(name) == length && memcmp(word, name, length) == 0;
}

static bool tb_gui_word_modifier(const char *word, size_t length, uint32_t *modifiers)
{
    static const struct
    {
        const char *name;
        uint32_t bit;
    } words[] = {{"ctrl", TB_MODIFIER_CONTROL}, {"control", TB_MODIFIER_CONTROL},
                 {"cmd", TB_MODIFIER_SUPER},    {"command", TB_MODIFIER_SUPER},
                 {"super", TB_MODIFIER_SUPER},  {"win", TB_MODIFIER_SUPER},
                 {"meta", TB_MODIFIER_SUPER},   {"shift", TB_MODIFIER_SHIFT},
                 {"alt", TB_MODIFIER_ALT},      {"option", TB_MODIFIER_ALT},
                 {"opt", TB_MODIFIER_ALT}};

    for (size_t index = 0; index < sizeof(words) / sizeof(words[0]); index++)
    {
        if (tb_gui_word_is(word, length, words[index].name))
        {
            *modifiers |= words[index].bit;
            return true;
        }
    }
    return false;
}

static tb_key tb_gui_word_key(const char *word, size_t length)
{
    if (length == 1 && word[0] >= 'a' && word[0] <= 'z')
    {
        return (tb_key)((int32_t)TB_KEY_A + (word[0] - 'a'));
    }
    if (length == 1 && word[0] >= '0' && word[0] <= '9')
    {
        return (tb_key)((int32_t)TB_KEY_0 + (word[0] - '0'));
    }
    if (length >= 2 && length <= 3 && word[0] == 'f')
    {
        int32_t number = 0;
        for (size_t at = 1; at < length; at++)
        {
            if (word[at] < '0' || word[at] > '9')
            {
                number = 0;
                break;
            }
            number = number * 10 + (word[at] - '0');
        }
        if (number >= 1 && number <= 12)
        {
            return (tb_key)((int32_t)TB_KEY_F1 + number - 1);
        }
    }
    for (size_t index = 0; index < sizeof(tb_gui_key_aliases) / sizeof(tb_gui_key_aliases[0]);
         index++)
    {
        if (tb_gui_word_is(word, length, tb_gui_key_aliases[index].name))
        {
            return tb_gui_key_aliases[index].key;
        }
    }
    return TB_KEY_UNKNOWN;
}

/* Words longer than this are no key's and no modifier's name. */
#define TB_GUI_ACCELERATOR_WORD 16

static bool tb_gui_accelerator_of(tb_text text, tb_key *key, uint32_t *modifiers)
{
    char word[TB_GUI_ACCELERATOR_WORD] = {0};
    size_t length = 0;
    tb_key found = TB_KEY_UNKNOWN;
    uint32_t held = 0;

    *key = TB_KEY_UNKNOWN;
    *modifiers = 0;
    for (size_t at = 0;; at++)
    {
        const char letter = at < text.length ? text.bytes[at] : '\0';
        const bool ends = letter == '\0' || letter == '+' || letter == '-';
        if (!ends)
        {
            if (letter == ' ')
            {
                continue;
            }
            if (length + 1 >= TB_GUI_ACCELERATOR_WORD)
            {
                return false;
            }
            word[length] = tb_gui_lower(letter);
            length++;
            continue;
        }
        if (length == 0)
        {
            /* Nothing between two marks, or at an end. */
            return false;
        }
        if (!tb_gui_word_modifier(word, length, &held))
        {
            /* A key, and the only one. */
            const tb_key named = tb_gui_word_key(word, length);
            if (named == TB_KEY_UNKNOWN || found != TB_KEY_UNKNOWN)
            {
                return false;
            }
            found = named;
        }
        length = 0;
        if (letter == '\0')
        {
            break;
        }
    }
    if (found == TB_KEY_UNKNOWN)
    {
        return false;
    }
    *key = found;
    *modifiers = held;
    return true;
}

bool tb_gui_parse_accelerator(const char *text, tb_key *key, uint32_t *modifiers)
{
    TB_ASSERT(text != NULL);
    TB_ASSERT(key != NULL);
    TB_ASSERT(modifiers != NULL);
    return tb_gui_accelerator_of(tb_text_from_cstr(text), key, modifiers);
}

/* How deep cascades are followed for an accelerator: menus are not this
 * deep, and one that holds itself must not be walked for ever. */
#define TB_GUI_MENU_DEPTH 8

/* Choose the item of a menu, or of the menus it cascades to, whose
 * accelerator is a key with its modifiers. */
static bool tb_gui_menu_accelerate(tb_widget menu, tb_key key, uint32_t modifiers, int32_t depth)
{
    const tb_gui_menu *const data = tb_gui_menu_of(menu);

    if (data == NULL || depth > TB_GUI_MENU_DEPTH)
    {
        return false;
    }
    for (size_t index = 0; index < data->count; index++)
    {
        const tb_gui_menu_item *const item = &data->items[index];
        tb_key wanted = TB_KEY_UNKNOWN;
        uint32_t held = 0;

        if (item->kind == TB_MENU_ITEM_CASCADE)
        {
            if (!item->disabled && tb_gui_menu_accelerate(item->submenu, key, modifiers, depth + 1))
            {
                return true;
            }
            continue;
        }
        if (item->accelerator.length == 0 || !tb_gui_menu_selectable(item) ||
            !tb_gui_accelerator_of(tb_gui_string_text(&item->accelerator), &wanted, &held))
        {
            continue;
        }
        if (wanted == key && tb_gui_accelerator_modifiers(held) == modifiers)
        {
            return tb_menu_invoke(menu, index);
        }
    }
    return false;
}

/* The menu bars shown in a widget's subtree, each asked in turn. */
static bool tb_gui_bars_accelerate(tb_gui *gui, uint32_t index, tb_key key, uint32_t modifiers)
{
    const tb_widget widget = tb_gui_handle(gui, index);
    const tb_gui_menubar *const bar = tb_gui_menubar_of(widget);

    if (!tb_gui_node_at(gui, index)->shown)
    {
        return false;
    }
    if (bar != NULL && bar->accelerators && tb_gui_node_shown_enabled(gui, index))
    {
        for (size_t entry = 0; entry < bar->count; entry++)
        {
            if (tb_gui_menu_accelerate(bar->entries[entry].menu, key, modifiers, 0))
            {
                return true;
            }
        }
    }
    for (uint32_t child = tb_gui_node_at(gui, index)->first_child; child != TB_GUI_NO_NODE;
         child = tb_gui_node_at(gui, child)->next)
    {
        if (tb_gui_bars_accelerate(gui, child, key, modifiers))
        {
            return true;
        }
    }
    return false;
}

bool tb_gui_invoke_accelerator(tb_gui *gui, tb_key key, uint32_t modifiers)
{
    TB_ASSERT(gui != NULL);
    const tb_widget scope = tb_gui_top_modal(gui);

    return tb_gui_bars_accelerate(gui, scope.gui != NULL ? scope.index : 0, key,
                                  tb_gui_accelerator_modifiers(modifiers));
}

/* The first menu bar shown in a widget's subtree that has a title. */
static tb_widget tb_gui_first_bar(tb_gui *gui, uint32_t index)
{
    const tb_widget widget = tb_gui_handle(gui, index);
    const tb_gui_menubar *const bar = tb_gui_menubar_of(widget);

    if (!tb_gui_node_at(gui, index)->shown)
    {
        return TB_WIDGET_NONE;
    }
    if (bar != NULL && bar->count > 0 && bar->accelerators && tb_gui_node_shown_enabled(gui, index))
    {
        return widget;
    }
    for (uint32_t child = tb_gui_node_at(gui, index)->first_child; child != TB_GUI_NO_NODE;
         child = tb_gui_node_at(gui, child)->next)
    {
        const tb_widget found = tb_gui_first_bar(gui, child);
        if (tb_widget_alive(found))
        {
            return found;
        }
    }
    return TB_WIDGET_NONE;
}

bool tb_gui_menubar_activate(tb_gui *gui, tb_key key)
{
    const tb_widget scope = tb_gui_top_modal(gui);
    const tb_widget widget = tb_gui_first_bar(gui, scope.gui != NULL ? scope.index : 0);
    const tb_gui_menubar *const bar = tb_gui_menubar_of(widget);
    const char letter = tb_gui_key_letter(key);

    if (bar == NULL)
    {
        return false;
    }
    if (key == TB_KEY_UNKNOWN)
    {
        /* Alt alone: the first title's menu, walked by the arrows. */
        tb_gui_menubar_open(widget, bar, 0, true);
        return true;
    }
    for (size_t index = 0; letter != 0 && index < bar->count; index++)
    {
        if (bar->entries[index].label.mnemonic == letter)
        {
            tb_gui_menubar_open(widget, bar, index, true);
            return true;
        }
    }
    return false;
}

const tb_widget_class *tb_menubar_class(void)
{
    return &tb_gui_menubar_kind;
}

tb_widget tb_menubar(tb_widget parent)
{
    return tb_widget_create(parent, &tb_gui_menubar_kind);
}

size_t tb_menubar_add(tb_widget menubar, const char *label, tb_widget menu)
{
    tb_gui_menubar *const bar = tb_gui_menubar_of(menubar);

    TB_ASSERT(label != NULL);
    if (bar == NULL)
    {
        return SIZE_MAX;
    }
    if (bar->count == bar->capacity)
    {
        bar->capacity = bar->capacity == 0 ? TB_GUI_MENU_FIRST : bar->capacity * 2;
        bar->entries = (tb_gui_menubar_entry *)tb_blocks_realloc_array(
            bar->blocks, bar->entries, bar->capacity, sizeof(*bar->entries));
    }
    tb_gui_menubar_entry *const entry = &bar->entries[bar->count];
    *entry = TB_LITERAL(tb_gui_menubar_entry){.menu = menu};
    tb_gui_menu_label_set(bar->blocks, &entry->label, label);
    bar->count++;
    tb_gui_mark_widget_layout(menubar.gui, menubar.index);
    return bar->count - 1;
}

void tb_gui_register_menu_kinds(tb_gui *gui)
{
    (void)tb_gui_register_class(gui, &tb_gui_menu_kind);
    (void)tb_gui_register_class(gui, &tb_gui_menubar_kind);
}
