/* The notebook kind, after Tk's `ttk.Notebook`: a row of tabs over a page,
 * one page a child widget, the others hidden. A tab is chosen by a click,
 * by Control+Tab and Control+Page Up and Down from inside the notebook,
 * and by the arrows while the notebook has the focus. Its pages share its
 * grid's one cell. A layout file holds its tabs as its children, their
 * texts a line each in its `tabs` property, and the tab chosen. */
#include "gui_internal.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/size.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define TB_GUI_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* Tabs a notebook first holds. */
#define TB_GUI_NOTEBOOK_FIRST 4u

typedef struct tb_gui_notebook_tab
{
    tb_widget page;
    tb_gui_string text;
} tb_gui_notebook_tab;

typedef struct tb_gui_notebook
{
    const tb_blocks *blocks; /* borrowed: the memory of the GUI the widget is of */
    tb_gui_notebook_tab *tabs;
    size_t count;
    size_t capacity;
    size_t selected; /* SIZE_MAX for none */
    float padding;
    tb_gui_command command;
    size_t hot;
    tb_gui_string titles; /* the `tabs` set before its pages were added */
    tb_gui_string joined; /* the tabs' texts, a line each, as last read */
    size_t wanted;        /* the tab `selected` chose before there was one; SIZE_MAX for none */
} tb_gui_notebook;

static tb_gui_notebook *tb_gui_notebook_of(tb_widget widget);

static void tb_gui_notebook_init(tb_widget widget, void *data)
{
    tb_gui_notebook *const notebook = (tb_gui_notebook *)data;

    notebook->blocks = &widget.gui->blocks;
    notebook->selected = SIZE_MAX;
    notebook->hot = SIZE_MAX;
    notebook->wanted = SIZE_MAX;
}

static void tb_gui_notebook_destroy(tb_widget widget, void *data)
{
    tb_gui_notebook *const notebook = (tb_gui_notebook *)data;

    (void)widget;
    for (size_t index = 0; index < notebook->count; index++)
    {
        tb_gui_string_free(notebook->blocks, &notebook->tabs[index].text);
    }
    tb_blocks_free(notebook->blocks, notebook->tabs);
    tb_gui_string_free(notebook->blocks, &notebook->titles);
    tb_gui_string_free(notebook->blocks, &notebook->joined);
}

/* Forget the tabs whose pages were destroyed. */
static void tb_gui_notebook_prune(tb_gui_notebook *notebook)
{
    size_t kept = 0;
    size_t selected = SIZE_MAX;

    for (size_t index = 0; index < notebook->count; index++)
    {
        if (!tb_widget_alive(notebook->tabs[index].page))
        {
            tb_gui_string_free(notebook->blocks, &notebook->tabs[index].text);
            continue;
        }
        selected = index == notebook->selected ? kept : selected;
        notebook->tabs[kept] = notebook->tabs[index];
        kept++;
    }
    if (kept == notebook->count)
    {
        return;
    }
    /* The page shown was destroyed: the first is shown in its place. */
    notebook->count = kept;
    notebook->selected = selected != SIZE_MAX || kept == 0 ? selected : 0;
    notebook->hot = SIZE_MAX;
    for (size_t index = 0; index < kept; index++)
    {
        tb_widget_set_visible(notebook->tabs[index].page, index == notebook->selected);
    }
}

/* A notebook's style: its box is its page's, and its tabs' are elements. */
enum
{
    TB_GUI_TAB_BACKGROUND,          /* a tab not chosen */
    TB_GUI_TAB_HOT_BACKGROUND,      /* a tab under the mouse */
    TB_GUI_TAB_SELECTED_BACKGROUND, /* the tab chosen */
    TB_GUI_TAB_TEXT,                /* a tab's text */
    TB_GUI_TAB_SELECTED_TEXT,       /* the chosen tab's text */
    TB_GUI_TAB_LINE,                /* the line along the chosen tab's top */
    TB_GUI_TAB_LINE_WIDTH,          /* units it is wide */
    TB_GUI_TAB_PADDING,             /* around a tab's text */
    TB_GUI_TAB_BAR_BACKGROUND,      /* the strip the tabs are in, behind them */
    TB_GUI_TAB_BORDER_WIDTH,        /* units a tab's outline is wide */
    TB_GUI_TAB_RADIUS,              /* of a tab's corners */
    TB_GUI_TAB_INSET,               /* units a tab is drawn inside its place */
    TB_GUI_NOTEBOOK_ELEMENTS
};

static const tb_style_element tb_gui_notebook_elements[TB_GUI_NOTEBOOK_ELEMENTS] = {
    TB_ENTRY(TB_GUI_TAB_BACKGROUND, {"tab_background", TB_STYLE_COLOR}),
    TB_ENTRY(TB_GUI_TAB_HOT_BACKGROUND, {"tab_hot_background", TB_STYLE_COLOR}),
    TB_ENTRY(TB_GUI_TAB_SELECTED_BACKGROUND, {"tab_selected_background", TB_STYLE_COLOR}),
    TB_ENTRY(TB_GUI_TAB_TEXT, {"tab_text_color", TB_STYLE_COLOR}),
    TB_ENTRY(TB_GUI_TAB_SELECTED_TEXT, {"tab_selected_text_color", TB_STYLE_COLOR}),
    TB_ENTRY(TB_GUI_TAB_LINE, {"tab_line_color", TB_STYLE_COLOR}),
    TB_ENTRY(TB_GUI_TAB_LINE_WIDTH, {"tab_line_width", TB_STYLE_NUMBER}),
    TB_ENTRY(TB_GUI_TAB_PADDING, {"tab_padding", TB_STYLE_EDGES}),
    TB_ENTRY(TB_GUI_TAB_BAR_BACKGROUND, {"tab_bar_background", TB_STYLE_COLOR}),
    TB_ENTRY(TB_GUI_TAB_BORDER_WIDTH, {"tab_border_width", TB_STYLE_NUMBER}),
    TB_ENTRY(TB_GUI_TAB_RADIUS, {"tab_radius", TB_STYLE_NUMBER}),
    TB_ENTRY(TB_GUI_TAB_INSET, {"tab_inset", TB_STYLE_NUMBER})};

static const tb_widget_style_desc tb_gui_notebook_style = {
    .name = "Notebook",
    .states = TB_WIDGET_FOCUSED | TB_WIDGET_DISABLED,
    .elements = tb_gui_notebook_elements,
    .element_count = TB_GUI_NOTEBOOK_ELEMENTS};

static float tb_gui_notebook_tab_height(tb_widget widget)
{
    const tb_gui_edges padding = tb_style_edges(tb_style_in(widget, 0), TB_GUI_TAB_PADDING);
    return tb_gui_line_height(widget) + padding.top + padding.bottom;
}

static float tb_gui_notebook_tab_width(tb_widget widget, const tb_gui_notebook_tab *tab)
{
    const tb_gui_text_block block = {.text = tb_gui_string_text(&tab->text)};
    const tb_gui_edges padding = tb_style_edges(tb_style_in(widget, 0), TB_GUI_TAB_PADDING);
    return tb_widget_measure_text(widget, &block).x + padding.left + padding.right;
}

static tb_canvas_rect tb_gui_notebook_tab_rect(tb_widget widget, const tb_gui_notebook *notebook,
                                               size_t index)
{
    const tb_canvas_rect rect = tb_widget_rect(widget);
    float left = rect.x;

    for (size_t at = 0; at < index; at++)
    {
        left += tb_gui_notebook_tab_width(widget, &notebook->tabs[at]);
    }
    return TB_LITERAL(tb_canvas_rect){left, rect.y,
                                      tb_gui_notebook_tab_width(widget, &notebook->tabs[index]),
                                      tb_gui_notebook_tab_height(widget)};
}

static size_t tb_gui_notebook_tab_at(tb_widget widget, const tb_gui_notebook *notebook,
                                     tb_vec2 point)
{
    for (size_t index = 0; index < notebook->count; index++)
    {
        if (tb_ui_rect_contains(tb_gui_notebook_tab_rect(widget, notebook, index), point))
        {
            return index;
        }
    }
    return SIZE_MAX;
}

/* Show a tab's page and hide the others; the command is called when the
 * user changed it. */
static void tb_gui_notebook_show(tb_widget widget, tb_gui_notebook *notebook, size_t index,
                                 bool by_user)
{
    if (index >= notebook->count || index == notebook->selected)
    {
        return;
    }
    notebook->selected = index;
    for (size_t at = 0; at < notebook->count; at++)
    {
        tb_widget_set_visible(notebook->tabs[at].page, at == index);
    }
    if (by_user)
    {
        (void)tb_widget_invoke(widget);
    }
}

static tb_vec2 tb_gui_notebook_measure(tb_widget widget, const void *data)
{
    const tb_gui_notebook *const notebook = (const tb_gui_notebook *)data;
    float width = 0.0f;

    for (size_t index = 0; index < notebook->count; index++)
    {
        width += tb_gui_notebook_tab_width(widget, &notebook->tabs[index]);
    }
    return TB_LITERAL(tb_vec2){width, 0.0f};
}

static tb_gui_edges tb_gui_notebook_insets(tb_widget widget, const void *data)
{
    const tb_gui_notebook *const notebook = (const tb_gui_notebook *)data;
    const float edge = notebook->padding + tb_style_in(widget, 0)->border_width;

    return TB_LITERAL(tb_gui_edges){edge, tb_gui_notebook_tab_height(widget) + edge, edge, edge};
}

static void tb_gui_notebook_arrange(tb_widget widget, void *data, tb_canvas_rect rect)
{
    (void)widget;
    (void)rect;
    tb_gui_notebook_prune((tb_gui_notebook *)data);
}

static void tb_gui_notebook_draw(tb_widget widget, const void *data, tb_gui_paint *paint)
{
    const tb_gui_notebook *const notebook = (const tb_gui_notebook *)data;
    const tb_style *const style = tb_style_of(widget);
    const tb_canvas_rect rect = tb_gui_paint_rect(paint);
    const float tabs = tb_gui_notebook_tab_height(widget);
    const tb_canvas_rect page = {rect.x, rect.y + tabs, rect.width,
                                 fmaxf(rect.height - tabs, 0.0f)};

    const float inset = tb_style_number(style, TB_GUI_TAB_INSET);
    const float radius = tb_style_number(style, TB_GUI_TAB_RADIUS);
    const float outline = tb_style_number(style, TB_GUI_TAB_BORDER_WIDTH);

    tb_gui_paint_box(paint, page, style);
    tb_gui_paint_fill(paint, TB_LITERAL(tb_canvas_rect){rect.x, rect.y, rect.width, tabs}, 0.0f,
                      tb_style_color(style, TB_GUI_TAB_BAR_BACKGROUND));
    for (size_t index = 0; index < notebook->count; index++)
    {
        const tb_canvas_rect place = tb_gui_notebook_tab_rect(widget, notebook, index);
        const tb_canvas_rect tab = {place.x + inset, place.y + inset, place.width - 2.0f * inset,
                                    place.height - 2.0f * inset};
        const bool selected = index == notebook->selected;
        size_t fill = index == notebook->hot ? TB_GUI_TAB_HOT_BACKGROUND : TB_GUI_TAB_BACKGROUND;
        const tb_gui_text_block block = {.text = tb_gui_string_text(&notebook->tabs[index].text),
                                         .anchor = TB_GUI_ANCHOR_CENTER};
        if (selected)
        {
            fill = TB_GUI_TAB_SELECTED_BACKGROUND;
        }
        tb_gui_paint_fill(paint, tab, radius, tb_style_color(style, fill));
        if (outline > 0.0f)
        {
            tb_gui_paint_outline(paint, tab, radius, outline, style->border_color);
        }
        if (selected)
        {
            /* The chosen tab opens onto its page: its line along the top. */
            const float line = tb_style_number(style, TB_GUI_TAB_LINE_WIDTH);
            tb_gui_paint_fill(paint, TB_LITERAL(tb_canvas_rect){tab.x, tab.y, tab.width, line},
                              0.0f, tb_style_color(style, TB_GUI_TAB_LINE));
        }
        tb_gui_paint_text(
            paint, &block, tab,
            tb_style_color(style, selected ? TB_GUI_TAB_SELECTED_TEXT : TB_GUI_TAB_TEXT));
    }
}

/* The tab before or after the one shown, around the ends. */
static void tb_gui_notebook_step(tb_widget widget, tb_gui_notebook *notebook, bool forward)
{
    if (notebook->count == 0)
    {
        return;
    }
    const size_t at = notebook->selected < notebook->count ? notebook->selected : 0;
    const size_t next =
        forward ? (at + 1) % notebook->count : (at + notebook->count - 1) % notebook->count;
    tb_gui_notebook_show(widget, notebook, next, true);
}

static bool tb_gui_notebook_key(tb_widget widget, tb_gui_notebook *notebook,
                                const tb_gui_event *event)
{
    const bool control = (event->modifiers & TB_MODIFIER_CONTROL) != 0;
    const bool shift = (event->modifiers & TB_MODIFIER_SHIFT) != 0;
    const bool own = tb_widget_equal(event->target, widget);

    if (control && (event->key == TB_KEY_TAB || event->key == TB_KEY_PAGE_DOWN ||
                    event->key == TB_KEY_PAGE_UP))
    {
        const bool forward = event->key == TB_KEY_TAB ? !shift : event->key == TB_KEY_PAGE_DOWN;
        tb_gui_notebook_step(widget, notebook, forward);
        /* The page the focus was in is hidden: the focus goes to the tabs,
         * from where the arrows go on into the page shown. */
        if (!own)
        {
            (void)tb_widget_focus(widget);
        }
        return true;
    }
    if (own && (event->key == TB_KEY_LEFT || event->key == TB_KEY_RIGHT))
    {
        tb_gui_notebook_step(widget, notebook, event->key == TB_KEY_RIGHT);
        return true;
    }
    return false;
}

static bool tb_gui_notebook_event(tb_widget widget, void *data, const tb_gui_event *event)
{
    tb_gui_notebook *const notebook = (tb_gui_notebook *)data;

    switch (event->kind)
    {
    case TB_GUI_EVENT_PRESS: {
        const size_t index = tb_gui_notebook_tab_at(widget, notebook, event->position);
        if (event->button == TB_MOUSE_BUTTON_LEFT && index != SIZE_MAX)
        {
            tb_gui_notebook_show(widget, notebook, index, true);
        }
        return true;
    }
    case TB_GUI_EVENT_MOTION:
        notebook->hot = tb_gui_notebook_tab_at(widget, notebook, event->position);
        return false;
    case TB_GUI_EVENT_LEAVE:
        notebook->hot = SIZE_MAX;
        return false;
    case TB_GUI_EVENT_KEY:
        return tb_gui_notebook_key(widget, notebook, event);
    case TB_GUI_EVENT_COMMAND:
        if (notebook->command.callback != NULL)
        {
            notebook->command.callback(event, notebook->command.user);
        }
        return true;
    case TB_GUI_EVENT_ENTER:
    case TB_GUI_EVENT_RELEASE:
    case TB_GUI_EVENT_CLICK:
    case TB_GUI_EVENT_DOUBLE_CLICK:
    case TB_GUI_EVENT_WHEEL:
    case TB_GUI_EVENT_TEXT:
    case TB_GUI_EVENT_FOCUS_IN:
    case TB_GUI_EVENT_FOCUS_OUT:
    case TB_GUI_EVENT_RESIZE:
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

static bool tb_gui_notebook_set_selected(tb_widget widget, void *data, const tb_gui_value *value)
{
    tb_gui_notebook *const notebook = (tb_gui_notebook *)data;

    if (value->integer < 0)
    {
        return false;
    }
    if (notebook->count == 0)
    {
        /* A layout file chooses the tab before it adds the pages. */
        notebook->wanted = (size_t)value->integer;
        return true;
    }
    if ((size_t)value->integer >= notebook->count)
    {
        return false;
    }
    tb_gui_notebook_show(widget, notebook, (size_t)value->integer, false);
    return true;
}

static bool tb_gui_notebook_get_selected(tb_widget widget, const void *data, tb_gui_value *value)
{
    const tb_gui_notebook *const notebook = (const tb_gui_notebook *)data;

    (void)widget;
    *value = tb_gui_int(notebook->selected != SIZE_MAX ? (int32_t)notebook->selected : -1);
    return true;
}

static bool tb_gui_notebook_set_padding(tb_widget widget, void *data, const tb_gui_value *value)
{
    tb_gui_notebook *const notebook = (tb_gui_notebook *)data;

    (void)widget;
    if (value->number < 0.0f)
    {
        return false;
    }
    notebook->padding = value->number;
    return true;
}

static bool tb_gui_notebook_get_padding(tb_widget widget, const void *data, tb_gui_value *value)
{
    const tb_gui_notebook *const notebook = (const tb_gui_notebook *)data;

    (void)widget;
    *value = tb_gui_float(notebook->padding);
    return true;
}

/* Line `index` of text, a line each; false past its last. */
static bool tb_gui_notebook_line(tb_text text, size_t index, tb_text *line)
{
    size_t start = 0;
    size_t at_line = 0;

    for (size_t at = 0; at <= text.length && text.length > 0; at++)
    {
        if (at < text.length && text.bytes[at] != '\n')
        {
            continue;
        }
        if (at_line == index)
        {
            *line = tb_text_make(text.bytes + start, at - start);
            return true;
        }
        at_line++;
        start = at + 1;
    }
    return false;
}

static bool tb_gui_notebook_set_tabs(tb_widget widget, void *data, const tb_gui_value *value)
{
    tb_gui_notebook *const notebook = (tb_gui_notebook *)data;
    tb_text line = {0};

    tb_gui_string_set(notebook->blocks, &notebook->titles, value->text);
    for (size_t index = 0; index < notebook->count; index++)
    {
        if (tb_gui_notebook_line(value->text, index, &line))
        {
            tb_gui_string_set(notebook->blocks, &notebook->tabs[index].text, line);
        }
    }
    tb_gui_mark_widget_layout(widget.gui, widget.index);
    return true;
}

static bool tb_gui_notebook_get_tabs(tb_widget widget, const void *data, tb_gui_value *value)
{
    tb_gui_notebook *const notebook = (tb_gui_notebook *)tb_widget_data(widget);
    size_t length = 1;
    size_t at = 0;
    bool fits = true;

    (void)data;
    if (notebook->count == 0)
    {
        *value = tb_gui_text(tb_gui_string_text(&notebook->titles));
        return true;
    }
    /* Each line and its break, and the terminator. */
    for (size_t index = 0; index < notebook->count && fits; index++)
    {
        fits = tb_size_add(length, notebook->tabs[index].text.length, &length) &&
               tb_size_add(length, 1, &length);
    }
    TB_ASSERT_MSG(fits, "a notebook's tabs are larger than memory");
    char *const bytes = (char *)tb_blocks_alloc(notebook->blocks, length);
    for (size_t index = 0; index < notebook->count; index++)
    {
        const tb_gui_string *const tab = &notebook->tabs[index].text;
        if (index > 0)
        {
            bytes[at] = '\n';
            at++;
        }
        if (tab->length > 0)
        {
            memcpy(bytes + at, tab->bytes, tab->length);
        }
        at += tab->length;
    }
    bytes[at] = '\0';
    tb_gui_string_free(notebook->blocks, &notebook->joined);
    notebook->joined = TB_LITERAL(tb_gui_string){.bytes = bytes, .length = at};
    *value = tb_gui_text(tb_gui_string_text(&notebook->joined));
    return true;
}

static const tb_gui_property tb_gui_notebook_properties[] = {
    {.name = "selected",
     .type = TB_GUI_TYPE_INT,
     .flags = TB_GUI_PROPERTY_LAYOUT,
     .get = tb_gui_notebook_get_selected,
     .set = tb_gui_notebook_set_selected},
    {.name = "padding",
     .type = TB_GUI_TYPE_FLOAT,
     .flags = TB_GUI_PROPERTY_LAYOUT,
     .get = tb_gui_notebook_get_padding,
     .set = tb_gui_notebook_set_padding},
    {.name = "command", .type = TB_GUI_TYPE_COMMAND, .offset = offsetof(tb_gui_notebook, command)},
    {.name = "tabs",
     .type = TB_GUI_TYPE_TEXT,
     .flags = TB_GUI_PROPERTY_LAYOUT,
     .get = tb_gui_notebook_get_tabs,
     .set = tb_gui_notebook_set_tabs},
};

/* What a layout file cannot hold (tb_widget_class::unsaved): tabs of
 * pages other than its children in their order, which a file, holding the
 * tabs as the children, cannot say. */
static const char *tb_gui_notebook_unsaved(tb_widget widget, const void *data)
{
    const tb_gui_notebook *const notebook = (const tb_gui_notebook *)data;
    tb_widget child = tb_widget_first_child(widget);
    size_t index = 0;

    for (; tb_widget_alive(child); child = tb_widget_next_sibling(child))
    {
        if (index >= notebook->count || !tb_widget_equal(notebook->tabs[index].page, child))
        {
            return "notebook children that are not its tabs, in their order";
        }
        index++;
    }
    return NULL;
}

/* A layout file built it: each child not yet a page becomes one, its tab's
 * text the line of `tabs` of its place, or else its name; then the tab the
 * file chose is shown. */
static void tb_gui_notebook_loaded(tb_widget widget, void *data)
{
    tb_gui_notebook *const notebook = (tb_gui_notebook *)data;
    const tb_text titles = tb_gui_string_text(&notebook->titles);
    size_t place = 0;

    for (tb_widget child = tb_widget_first_child(widget); tb_widget_alive(child);
         child = tb_widget_next_sibling(child))
    {
        bool added = false;
        for (size_t index = 0; index < notebook->count && !added; index++)
        {
            added = tb_widget_equal(notebook->tabs[index].page, child);
        }
        if (!added)
        {
            tb_text line = tb_widget_name(child);
            (void)tb_gui_notebook_line(titles, place, &line);
            char *const text = (char *)tb_blocks_alloc(notebook->blocks, line.length + 1);
            if (line.length > 0)
            {
                memcpy(text, line.bytes, line.length);
            }
            text[line.length] = '\0';
            (void)tb_notebook_add(widget, child, text);
            tb_blocks_free(notebook->blocks, text);
        }
        place++;
    }
    if (notebook->wanted < notebook->count)
    {
        tb_gui_notebook_show(widget, notebook, notebook->wanted, false);
    }
    notebook->wanted = SIZE_MAX;
}

static const tb_widget_class tb_gui_notebook_kind = {
    .name = "notebook",
    .data_size = sizeof(tb_gui_notebook),
    .properties = tb_gui_notebook_properties,
    .property_count = TB_GUI_COUNT_OF(tb_gui_notebook_properties),
    .flags = TB_WIDGET_CLASS_FOCUSABLE,
    .mouse_filter = TB_GUI_MOUSE_STOP,
    .role = TB_GUI_ROLE_TAB_LIST,
    .init = tb_gui_notebook_init,
    .destroy = tb_gui_notebook_destroy,
    .measure = tb_gui_notebook_measure,
    .insets = tb_gui_notebook_insets,
    .arrange = tb_gui_notebook_arrange,
    .draw = tb_gui_notebook_draw,
    .event = tb_gui_notebook_event,
    .style = &tb_gui_notebook_style,
    .unsaved = tb_gui_notebook_unsaved,
    .loaded = tb_gui_notebook_loaded};

static tb_gui_notebook *tb_gui_notebook_of(tb_widget widget)
{
    return (tb_gui_notebook *)(tb_widget_class_of(widget) == &tb_gui_notebook_kind
                                   ? tb_widget_data(widget)
                                   : NULL);
}

const tb_widget_class *tb_notebook_class(void)
{
    return &tb_gui_notebook_kind;
}

tb_widget tb_notebook(tb_widget parent, const tb_notebook_desc *desc)
{
    const tb_notebook_desc chosen = desc != NULL ? *desc : TB_LITERAL(tb_notebook_desc){0};
    const tb_widget widget = tb_widget_create(parent, &tb_gui_notebook_kind);
    const tb_gui_value padding = tb_gui_float(chosen.padding);
    const tb_gui_value command = tb_gui_command_of(chosen.command, chosen.user);

    (void)tb_widget_set(widget, "padding", &padding);
    (void)tb_widget_set(widget, "command", &command);
    return widget;
}

size_t tb_notebook_add(tb_widget notebook, tb_widget page, const char *text)
{
    tb_gui_notebook *const data = tb_gui_notebook_of(notebook);

    TB_ASSERT(text != NULL);
    if (data == NULL || !tb_widget_equal(tb_widget_parent(page), notebook))
    {
        return SIZE_MAX;
    }
    tb_gui_notebook_prune(data);
    if (data->count == data->capacity)
    {
        data->capacity = data->capacity == 0 ? TB_GUI_NOTEBOOK_FIRST : data->capacity * 2;
        data->tabs = (tb_gui_notebook_tab *)tb_blocks_realloc_array(
            data->blocks, data->tabs, data->capacity, sizeof(*data->tabs));
    }
    tb_gui_notebook_tab *const tab = &data->tabs[data->count];
    *tab = TB_LITERAL(tb_gui_notebook_tab){.page = page};
    tb_gui_string_set(data->blocks, &tab->text, tb_text_from_cstr(text));
    data->count++;
    (void)tb_grid(page, TB_TEMPORARY(tb_grid_options, .sticky = TB_STICKY_NSEW));
    (void)tb_grid_row_configure(notebook, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    (void)tb_grid_column_configure(notebook, 0, TB_TEMPORARY(tb_grid_track, .weight = 1.0f));
    tb_widget_set_visible(page, data->selected == SIZE_MAX);
    if (data->selected == SIZE_MAX)
    {
        data->selected = data->count - 1;
    }
    return data->count - 1;
}

size_t tb_notebook_tab_count(tb_widget notebook)
{
    tb_gui_notebook *const data = tb_gui_notebook_of(notebook);

    if (data == NULL)
    {
        return 0;
    }
    tb_gui_notebook_prune(data);
    return data->count;
}

size_t tb_notebook_selected(tb_widget notebook)
{
    tb_gui_notebook *const data = tb_gui_notebook_of(notebook);

    if (data == NULL)
    {
        return SIZE_MAX;
    }
    tb_gui_notebook_prune(data);
    return data->selected;
}

bool tb_notebook_select(tb_widget notebook, size_t index)
{
    tb_gui_notebook *const data = tb_gui_notebook_of(notebook);

    if (data == NULL)
    {
        return false;
    }
    tb_gui_notebook_prune(data);
    if (index >= data->count)
    {
        return false;
    }
    tb_gui_notebook_show(notebook, data, index, false);
    return true;
}

tb_widget tb_notebook_page(tb_widget notebook, size_t index)
{
    tb_gui_notebook *const data = tb_gui_notebook_of(notebook);

    if (data == NULL)
    {
        return TB_WIDGET_NONE;
    }
    tb_gui_notebook_prune(data);
    return index < data->count ? data->tabs[index].page : TB_WIDGET_NONE;
}

bool tb_notebook_set_tab_text(tb_widget notebook, size_t index, const char *text)
{
    tb_gui_notebook *const data = tb_gui_notebook_of(notebook);

    TB_ASSERT(text != NULL);
    if (data == NULL)
    {
        return false;
    }
    tb_gui_notebook_prune(data);
    if (index >= data->count)
    {
        return false;
    }
    tb_gui_string_set(data->blocks, &data->tabs[index].text, tb_text_from_cstr(text));
    tb_gui_mark_widget_layout(notebook.gui, notebook.index);
    return true;
}

void tb_gui_register_notebook(tb_gui *gui)
{
    (void)tb_gui_register_class(gui, &tb_gui_notebook_kind);
}
