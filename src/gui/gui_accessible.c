/* What a widget is, to something that cannot see it: its role, its name,
 * its description, its value and its state, from its kind, its properties
 * and the widgets beside it; and the tree of what a GUI shows, described
 * so. A bridge to an operating system's accessibility API, a test and a
 * tool that describes a window all read these. */
#include "gui_internal.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/str.h"

#include <string.h>

const char *const tb_gui_role_names[TB_GUI_ROLE_COUNT] = {[TB_GUI_ROLE_NONE] = "none",
                                                          [TB_GUI_ROLE_GROUP] = "group",
                                                          [TB_GUI_ROLE_LABEL] = "label",
                                                          [TB_GUI_ROLE_BUTTON] = "button",
                                                          [TB_GUI_ROLE_CHECK_BOX] = "check_box",
                                                          [TB_GUI_ROLE_RADIO_BUTTON] =
                                                              "radio_button",
                                                          [TB_GUI_ROLE_SWITCH] = "switch",
                                                          [TB_GUI_ROLE_TEXT_FIELD] = "text_field",
                                                          [TB_GUI_ROLE_SPIN_BOX] = "spin_box",
                                                          [TB_GUI_ROLE_SLIDER] = "slider",
                                                          [TB_GUI_ROLE_PROGRESS] = "progress",
                                                          [TB_GUI_ROLE_COMBO_BOX] = "combo_box",
                                                          [TB_GUI_ROLE_LIST] = "list",
                                                          [TB_GUI_ROLE_TREE] = "tree",
                                                          [TB_GUI_ROLE_TABLE] = "table",
                                                          [TB_GUI_ROLE_GRID] = "grid",
                                                          [TB_GUI_ROLE_TAB_LIST] = "tab_list",
                                                          [TB_GUI_ROLE_MENU] = "menu",
                                                          [TB_GUI_ROLE_MENU_BAR] = "menu_bar",
                                                          [TB_GUI_ROLE_TOOL_BAR] = "tool_bar",
                                                          [TB_GUI_ROLE_STATUS_BAR] = "status_bar",
                                                          [TB_GUI_ROLE_SCROLL_BAR] = "scroll_bar",
                                                          [TB_GUI_ROLE_SCROLL_AREA] = "scroll_area",
                                                          [TB_GUI_ROLE_SPLITTER] = "splitter",
                                                          [TB_GUI_ROLE_SEPARATOR] = "separator",
                                                          [TB_GUI_ROLE_IMAGE] = "image",
                                                          [TB_GUI_ROLE_CANVAS] = "canvas",
                                                          [TB_GUI_ROLE_DIALOG] = "dialog",
                                                          [TB_GUI_ROLE_TOOLTIP] = "tooltip",
                                                          [TB_GUI_ROLE_DISCLOSURE] = "disclosure",
                                                          [TB_GUI_ROLE_COLOR_WELL] = "color_well",
                                                          [TB_GUI_ROLE_DOCK] = "dock"};

const char *tb_gui_role_name(tb_gui_role role)
{
    if ((int32_t)role < 0 || role >= TB_GUI_ROLE_COUNT)
    {
        return "unknown";
    }
    return tb_gui_role_names[role];
}

tb_gui_role tb_widget_role(tb_widget widget)
{
    const tb_gui_node *const node = tb_gui_node_of(widget);

    if (node == NULL)
    {
        return TB_GUI_ROLE_NONE;
    }
    return node->role != TB_GUI_ROLE_NONE ? node->role : node->kind->role;
}

bool tb_widget_set_role(tb_widget widget, tb_gui_role role)
{
    tb_gui_node *const node = tb_gui_node_of(widget);

    if (node == NULL || (int32_t)role < 0 || role >= TB_GUI_ROLE_COUNT)
    {
        return false;
    }
    node->role = role;
    return true;
}

bool tb_widget_set_accessible_name(tb_widget widget, const char *name)
{
    tb_gui_node *const node = tb_gui_node_of(widget);

    TB_ASSERT(name != NULL);
    if (node == NULL)
    {
        return false;
    }
    tb_gui_string_set(&widget.gui->blocks, &node->accessible_name, tb_text_from_cstr(name));
    return true;
}

/* Copy text into a buffer of TB_ACCESSIBLE_TEXT_SIZE bytes, cut at a
 * character's edge and at its first line's end, and terminated. */
static void tb_gui_accessible_copy(char *buffer, tb_text text)
{
    size_t length = 0;

    while (length < text.length && length + 1 < TB_ACCESSIBLE_TEXT_SIZE &&
           text.bytes[length] != '\n')
    {
        length++;
    }
    /* Not in the middle of a character of several bytes. */
    while (length > 0 && length < text.length &&
           ((unsigned char)text.bytes[length] & 0xC0u) == 0x80u)
    {
        length--;
    }
    if (length > 0)
    {
        memcpy(buffer, text.bytes, length);
    }
    buffer[length] = '\0';
}

/* A text property of a widget, or empty when it has none of the name. */
static tb_text tb_gui_accessible_text(tb_widget widget, const char *name)
{
    tb_gui_value value = TB_ZERO;

    if (!tb_widget_get(widget, name, &value) || value.type != TB_GUI_TYPE_TEXT)
    {
        return tb_text_make("", 0);
    }
    return value.text;
}

/* The roles whose own text is what they hold, not what they are called: a
 * field's text is its value, and its name is its label's. */
static bool tb_gui_role_holds_text(tb_gui_role role)
{
    return role == TB_GUI_ROLE_TEXT_FIELD || role == TB_GUI_ROLE_SPIN_BOX ||
           role == TB_GUI_ROLE_COMBO_BOX;
}

/* The label that names a widget: the label made just before it in the same
 * row of the same grid, as forms are written. */
static tb_text tb_gui_accessible_label(tb_gui *gui, uint32_t index)
{
    const tb_gui_node *const node = tb_gui_node_at(gui, index);
    const uint32_t before = node->previous;

    if (before == TB_GUI_NO_NODE)
    {
        return tb_text_make("", 0);
    }
    const tb_gui_node *const label = tb_gui_node_at(gui, before);
    if (label->kind->role != TB_GUI_ROLE_LABEL || !label->gridded || !node->gridded ||
        label->grid.row != node->grid.row)
    {
        return tb_text_make("", 0);
    }
    return tb_gui_accessible_text(tb_gui_handle(gui, before), "text");
}

/* A widget's tooltip's text: its description. */
static tb_text tb_gui_accessible_tooltip(tb_gui *gui, uint32_t index)
{
    for (uint32_t child = tb_gui_node_at(gui, index)->first_child; child != TB_GUI_NO_NODE;
         child = tb_gui_node_at(gui, child)->next)
    {
        if (tb_gui_node_at(gui, child)->kind->role == TB_GUI_ROLE_TOOLTIP)
        {
            return tb_gui_accessible_text(tb_gui_handle(gui, child), "text");
        }
    }
    return tb_text_make("", 0);
}

/* A line of text by its number, from 0; empty past the last. */
static tb_text tb_gui_accessible_line(tb_text text, int32_t wanted)
{
    size_t begin = 0;
    int32_t line = 0;

    for (size_t at = 0; at <= text.length && wanted >= 0; at++)
    {
        if (at == text.length || text.bytes[at] == '\n')
        {
            if (line == wanted)
            {
                return tb_text_make(text.bytes + begin, at - begin);
            }
            line++;
            begin = at + 1;
        }
    }
    return tb_text_make("", 0);
}

/* What a widget holds, as text: a field's text, a number, a choice. */
static void tb_gui_accessible_value(tb_widget widget, tb_gui_role role, char *buffer)
{
    tb_gui_value value = TB_ZERO;

    buffer[0] = '\0';
    if (role == TB_GUI_ROLE_TEXT_FIELD)
    {
        /* What a field shows in place of its text, a password's marks, is
         * what is said of it too. */
        const tb_text mask = tb_gui_accessible_text(widget, "show");
        if (mask.length == 0)
        {
            tb_gui_accessible_copy(buffer, tb_gui_accessible_text(widget, "text"));
        }
        return;
    }
    if (role == TB_GUI_ROLE_COMBO_BOX && tb_widget_get(widget, "current", &value) &&
        value.type == TB_GUI_TYPE_INT)
    {
        /* The line of its values that is chosen. */
        tb_gui_accessible_copy(
            buffer,
            tb_gui_accessible_line(tb_gui_accessible_text(widget, "values"), value.integer));
        return;
    }
    if (role == TB_GUI_ROLE_SPIN_BOX)
    {
        tb_gui_accessible_copy(buffer, tb_widget_text(widget));
        if (buffer[0] != '\0')
        {
            return;
        }
    }
    if (tb_widget_get(widget, "value", &value) && value.type == TB_GUI_TYPE_FLOAT)
    {
        (void)tb_fmt_buffer(buffer, TB_ACCESSIBLE_TEXT_SIZE, "%g", (double)value.number);
    }
}

static uint32_t tb_gui_accessible_states(tb_widget widget)
{
    const uint32_t state = tb_widget_state(widget);
    tb_gui_value value = TB_ZERO;
    uint32_t states = 0;

    states |= (state & TB_WIDGET_DISABLED) != 0 ? (uint32_t)TB_ACCESSIBLE_DISABLED : 0u;
    states |= (state & TB_WIDGET_FOCUSED) != 0 ? (uint32_t)TB_ACCESSIBLE_FOCUSED : 0u;
    if ((tb_widget_class_of(widget)->flags & TB_WIDGET_CLASS_FOCUSABLE) != 0)
    {
        states |= (uint32_t)TB_ACCESSIBLE_FOCUSABLE;
    }
    if (tb_widget_get(widget, "selected", &value) && value.type == TB_GUI_TYPE_BOOL &&
        value.boolean)
    {
        states |= (uint32_t)TB_ACCESSIBLE_CHECKED;
    }
    if (tb_widget_get(widget, "open", &value) && value.type == TB_GUI_TYPE_BOOL)
    {
        states |=
            value.boolean ? (uint32_t)TB_ACCESSIBLE_EXPANDED : (uint32_t)TB_ACCESSIBLE_COLLAPSED;
    }
    if (tb_widget_get(widget, "read_only", &value) && value.type == TB_GUI_TYPE_BOOL &&
        value.boolean)
    {
        states |= (uint32_t)TB_ACCESSIBLE_READ_ONLY;
    }
    return states;
}

bool tb_widget_accessible(tb_widget widget, tb_accessible *accessible)
{
    const tb_gui_node *const node = tb_gui_node_of(widget);

    TB_ASSERT(accessible != NULL);
    *accessible = (tb_accessible){.widget = widget};
    if (node == NULL)
    {
        return false;
    }
    const tb_gui_role role = tb_widget_role(widget);
    tb_text name = tb_gui_string_text(&node->accessible_name);

    accessible->role = role;
    accessible->rect = node->rect;
    accessible->states = tb_gui_accessible_states(widget);
    /* Its name: the one it was given; or its own text, unless that is what
     * it holds; or its label's. */
    if (name.length == 0 && !tb_gui_role_holds_text(role))
    {
        name = tb_gui_accessible_text(widget, "text");
    }
    if (name.length == 0)
    {
        name = tb_gui_accessible_label(widget.gui, widget.index);
    }
    tb_gui_accessible_copy(accessible->name, name);
    tb_gui_accessible_copy(accessible->description,
                           tb_gui_accessible_tooltip(widget.gui, widget.index));
    tb_gui_accessible_value(widget, role, accessible->value);
    return true;
}

/* Describe a widget that is shown, and the widgets in it. A tooltip is its
 * widget's description, not a part of the window. */
static size_t tb_gui_accessible_visit(tb_gui *gui, uint32_t index, size_t depth,
                                      tb_accessible_visitor *visitor, void *user)
{
    const tb_gui_node *const node = tb_gui_node_at(gui, index);
    tb_accessible accessible = {0};
    size_t count = 0;

    if (!node->shown || node->kind->role == TB_GUI_ROLE_TOOLTIP)
    {
        return 0;
    }
    if (tb_widget_accessible(tb_gui_handle(gui, index), &accessible))
    {
        accessible.depth = depth;
        visitor(&accessible, user);
        count++;
    }
    for (uint32_t child = tb_gui_node_at(gui, index)->first_child; child != TB_GUI_NO_NODE;
         child = tb_gui_node_at(gui, child)->next)
    {
        count += tb_gui_accessible_visit(gui, child, depth + 1, visitor, user);
    }
    return count;
}

size_t tb_gui_accessible_walk(tb_gui *gui, tb_accessible_visitor *visitor, void *user)
{
    TB_ASSERT(gui != NULL);
    TB_ASSERT(visitor != NULL);
    /* With a modal widget shown, it is the window: what is behind it takes
     * no input, and is not offered. */
    const tb_widget modal = tb_gui_top_modal(gui);

    return tb_gui_accessible_visit(gui, modal.gui != NULL ? modal.index : 0, 0, visitor, user);
}
