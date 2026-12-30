/* The icon grid kind: the items of a data source as pictures over labels,
 * in cells of one size that wrap to the grid's width. The items are the
 * application's, asked for as they are drawn, and only the cells in view
 * are drawn. Items are chosen as a list box's are, the arrows moving in
 * both directions, and a press that moves drags an item out. */
#include "gui_select.h"

#include "badger/assert.h"
#include "badger/canvas.h"
#include "badger/memory.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define TB_GUI_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* Units a cell is wide and tall, unless chosen. */
#define TB_GUI_ICON_CELL 96.0f
/* Cells a grid is wide and tall when it is given no size. */
#define TB_GUI_ICON_ACROSS 4.0f
#define TB_GUI_ICON_DOWN 3.0f
/* The part of a cell a view may lack and still show it whole, once its
 * edges are on pixels. */
#define TB_GUI_ICON_SLACK 0.01f
/* The part of a cell's height a notch of the wheel scrolls. */
#define TB_GUI_ICON_WHEEL 0.5f

static const char *const tb_gui_iconview_selectmode_names[] = {"browse", "single", "multiple",
                                                               "extended"};

typedef struct tb_gui_iconview
{
    tb_iconview_source source;
    size_t count; /* the source's items, as last asked */
    tb_gui_selection selection;
    int32_t selectmode;
    float cell_width;
    float cell_height;
    float width;
    float height;
    float offset;
    tb_gui_command command;
    tb_gui_command activate_command;
    /* As last arranged. */
    tb_canvas_rect view;
    tb_canvas_rect track;
    bool bar;
    size_t columns;
    /* The mouse. */
    size_t hot;
    bool selecting;
    bool dragging_bar;
    float grab;
    tb_vec2 pressed_at;
    size_t pressed_item; /* the item a press is held on, or SIZE_MAX */
    /* A press on one of several items chosen keeps them all, so that they
     * can be dragged; it chooses the item alone when it comes up unmoved. */
    bool choose_on_release;
} tb_gui_iconview;

static tb_gui_iconview *tb_gui_iconview_of(tb_widget widget);

/* An icon grid's style: its box, its cells', and its bar's. Its padding is
 * each cell's, around its picture and its label. */
enum
{
    TB_GUI_ICON_SELECTION, /* a chosen cell */
    TB_GUI_ICON_HOT,       /* the cell under the mouse */
    TB_GUI_ICON_ACTIVE,    /* the ring of the active cell, with the focus */
    TB_GUI_ICON_ELEMENTS = TB_GUI_ICON_ACTIVE + 1 + TB_GUI_BAR_ELEMENTS
};

static const tb_style_element tb_gui_iconview_elements[TB_GUI_ICON_ELEMENTS] = {
    TB_ENTRY(TB_GUI_ICON_SELECTION, {"selection", TB_STYLE_COLOR}),
    TB_ENTRY(TB_GUI_ICON_HOT, {"hot_color", TB_STYLE_COLOR}),
    TB_ENTRY(TB_GUI_ICON_ACTIVE, {"active_color", TB_STYLE_COLOR}),
    TB_GUI_BAR_STYLE_ELEMENTS(TB_GUI_ICON_ACTIVE + 1)};

static const tb_widget_style_desc tb_gui_iconview_style = {.name = "Iconview",
                                                           .states = TB_WIDGET_FOCUSED |
                                                                     TB_WIDGET_DISABLED,
                                                           .elements = tb_gui_iconview_elements,
                                                           .element_count = TB_GUI_ICON_ELEMENTS};

/* ---------------------------------------------------------------------------
 * Cells on the screen.
 * ------------------------------------------------------------------------- */

static tb_vec2 tb_gui_iconview_cell(const tb_gui_iconview *grid)
{
    return TB_LITERAL(tb_vec2){grid->cell_width > 0.0f ? grid->cell_width : TB_GUI_ICON_CELL,
                               grid->cell_height > 0.0f ? grid->cell_height : TB_GUI_ICON_CELL};
}

static size_t tb_gui_iconview_lines(const tb_gui_iconview *grid)
{
    const size_t across = grid->columns > 0 ? grid->columns : 1u;
    return (grid->count + across - 1) / across;
}

static tb_gui_bar tb_gui_iconview_bar(const tb_gui_iconview *grid)
{
    return TB_LITERAL(tb_gui_bar){.track = grid->track,
                                  .vertical = true,
                                  .offset = grid->offset,
                                  .view = grid->view.height,
                                  .content = (float)tb_gui_iconview_lines(grid) *
                                             tb_gui_iconview_cell(grid).y};
}

static void tb_gui_iconview_scroll(tb_gui_iconview *grid, float offset)
{
    const tb_gui_bar bar = tb_gui_iconview_bar(grid);
    grid->offset = tb_gui_bar_clamp(&bar, offset);
}

static tb_canvas_rect tb_gui_iconview_rect(const tb_gui_iconview *grid, size_t index)
{
    const tb_vec2 cell = tb_gui_iconview_cell(grid);
    const size_t across = grid->columns > 0 ? grid->columns : 1u;

    return TB_LITERAL(tb_canvas_rect){
        grid->view.x + (float)(index % across) * cell.x,
        grid->view.y + (float)(index / across) * cell.y - grid->offset, cell.x, cell.y};
}

static size_t tb_gui_iconview_at(const tb_gui_iconview *grid, tb_vec2 point)
{
    const tb_vec2 cell = tb_gui_iconview_cell(grid);
    const size_t across = grid->columns > 0 ? grid->columns : 1u;

    if (!tb_ui_rect_contains(grid->view, point))
    {
        return SIZE_MAX;
    }
    const float column = floorf((point.x - grid->view.x) / cell.x);
    const float line = floorf((point.y - grid->view.y + grid->offset) / cell.y);
    if (column < 0.0f || column >= (float)across || line < 0.0f)
    {
        return SIZE_MAX;
    }
    const size_t index = (size_t)line * across + (size_t)column;
    return index < grid->count ? index : SIZE_MAX;
}

/* ---------------------------------------------------------------------------
 * The source and the selection.
 * ------------------------------------------------------------------------- */

/* Ask the source how many items it has: the rest is asked as it is drawn. */
static void tb_gui_iconview_count(tb_widget widget, tb_gui_iconview *grid)
{
    grid->count = grid->source.count != NULL ? grid->source.count(grid->source.user) : 0;
    tb_gui_selection_resize(&grid->selection, grid->count);
    grid->hot = SIZE_MAX;
    grid->pressed_item = SIZE_MAX;
    tb_gui_mark_widget_layout(widget.gui, widget.index);
}

bool tb_iconview_set_source(tb_widget iconview, const tb_iconview_source *source)
{
    tb_gui_iconview *const grid = tb_gui_iconview_of(iconview);

    if (grid == NULL)
    {
        return false;
    }
    grid->source = source != NULL ? *source : TB_LITERAL(tb_iconview_source){0};
    tb_gui_selection_clear(&grid->selection);
    grid->selection.active = SIZE_MAX;
    grid->selection.anchor = SIZE_MAX;
    grid->offset = 0.0f;
    tb_gui_iconview_count(iconview, grid);
    return true;
}

bool tb_iconview_refresh(tb_widget iconview)
{
    tb_gui_iconview *const grid = tb_gui_iconview_of(iconview);

    if (grid == NULL)
    {
        return false;
    }
    tb_gui_iconview_count(iconview, grid);
    return true;
}

size_t tb_iconview_size(tb_widget iconview)
{
    const tb_gui_iconview *const grid = tb_gui_iconview_of(iconview);
    return grid != NULL ? grid->count : 0;
}

size_t tb_iconview_columns(tb_widget iconview)
{
    const tb_gui_iconview *const grid = tb_gui_iconview_of(iconview);
    return grid != NULL && grid->columns > 0 ? grid->columns : 1u;
}

static bool tb_gui_iconview_many(const tb_gui_iconview *grid)
{
    return grid->selectmode == TB_LISTBOX_MULTIPLE || grid->selectmode == TB_LISTBOX_EXTENDED;
}

static void tb_gui_iconview_choose(tb_widget widget, tb_gui_iconview *grid, size_t index,
                                   uint32_t modifiers, bool toggle)
{
    if (tb_gui_selection_choose(&grid->selection, grid->selectmode, NULL, grid->count, index,
                                modifiers, toggle))
    {
        (void)tb_widget_invoke(widget);
    }
}

bool tb_iconview_select(tb_widget iconview, size_t index, bool selected)
{
    tb_gui_iconview *const grid = tb_gui_iconview_of(iconview);

    if (grid == NULL || index >= grid->count)
    {
        return false;
    }
    if (selected && !tb_gui_iconview_many(grid))
    {
        tb_gui_selection_clear(&grid->selection);
    }
    (void)tb_gui_selection_set(&grid->selection, index, selected);
    return true;
}

void tb_iconview_clear_selection(tb_widget iconview)
{
    tb_gui_iconview *const grid = tb_gui_iconview_of(iconview);

    if (grid != NULL)
    {
        tb_gui_selection_clear(&grid->selection);
    }
}

bool tb_iconview_selected(tb_widget iconview, size_t index)
{
    const tb_gui_iconview *const grid = tb_gui_iconview_of(iconview);
    return grid != NULL && tb_gui_selection_has(&grid->selection, index);
}

size_t tb_iconview_selection(tb_widget iconview, size_t *indices, size_t capacity)
{
    const tb_gui_iconview *const grid = tb_gui_iconview_of(iconview);

    TB_ASSERT(indices != NULL || capacity == 0);
    return grid != NULL ? tb_gui_selection_list(&grid->selection, indices, capacity) : 0;
}

size_t tb_iconview_active(tb_widget iconview)
{
    const tb_gui_iconview *const grid = tb_gui_iconview_of(iconview);
    return grid != NULL ? grid->selection.active : SIZE_MAX;
}

bool tb_iconview_activate(tb_widget iconview, size_t index)
{
    tb_gui_iconview *const grid = tb_gui_iconview_of(iconview);

    if (grid == NULL || index >= grid->count)
    {
        return false;
    }
    grid->selection.active = index;
    return true;
}

bool tb_iconview_see(tb_widget iconview, size_t index)
{
    tb_gui_iconview *const grid = tb_gui_iconview_of(iconview);

    if (grid == NULL || index >= grid->count)
    {
        return false;
    }
    tb_gui_layout(iconview.gui);
    const tb_vec2 cell = tb_gui_iconview_cell(grid);
    const float top = (float)(index / (grid->columns > 0 ? grid->columns : 1u)) * cell.y;
    if (top < grid->offset)
    {
        tb_gui_iconview_scroll(grid, top);
    }
    else if (top + cell.y > grid->offset + grid->view.height)
    {
        tb_gui_iconview_scroll(grid, top + cell.y - grid->view.height);
    }
    tb_gui_see_rect(iconview.gui, iconview.index, tb_gui_iconview_rect(grid, index));
    return true;
}

size_t tb_iconview_item_at(tb_widget iconview, tb_vec2 point)
{
    const tb_gui_iconview *const grid = tb_gui_iconview_of(iconview);
    return grid != NULL ? tb_gui_iconview_at(grid, point) : SIZE_MAX;
}

tb_canvas_rect tb_iconview_item_rect(tb_widget iconview, size_t index)
{
    const tb_gui_iconview *const grid = tb_gui_iconview_of(iconview);

    if (grid == NULL || index >= grid->count)
    {
        return TB_LITERAL(tb_canvas_rect){0};
    }
    return tb_gui_iconview_rect(grid, index);
}

/* ---------------------------------------------------------------------------
 * The kind's functions.
 * ------------------------------------------------------------------------- */

static void tb_gui_iconview_init(tb_widget widget, void *data)
{
    tb_gui_iconview *const grid = (tb_gui_iconview *)data;

    tb_gui_selection_init(&grid->selection, &widget.gui->blocks);
    grid->hot = SIZE_MAX;
    grid->pressed_item = SIZE_MAX;
    grid->columns = 1;
}

static void tb_gui_iconview_destroy(tb_widget widget, void *data)
{
    tb_gui_iconview *const grid = (tb_gui_iconview *)data;

    (void)widget;
    tb_gui_selection_free(&grid->selection);
}

static tb_vec2 tb_gui_iconview_measure(tb_widget widget, const void *data)
{
    const tb_gui_iconview *const grid = (const tb_gui_iconview *)data;
    const float border = tb_style_in(widget, 0)->border_width;
    const tb_vec2 cell = tb_gui_iconview_cell(grid);
    const float width = grid->width > 0.0f ? grid->width : cell.x * TB_GUI_ICON_ACROSS;
    const float height = grid->height > 0.0f ? grid->height : cell.y * TB_GUI_ICON_DOWN;

    return TB_LITERAL(tb_vec2){width + tb_gui_bar_width(widget) + 2.0f * border,
                               height + 2.0f * border};
}

static void tb_gui_iconview_arrange(tb_widget widget, void *data, tb_canvas_rect rect)
{
    tb_gui_iconview *const grid = (tb_gui_iconview *)data;
    const float border = tb_style_in(widget, 0)->border_width;
    const float bar_width = tb_gui_bar_width(widget);
    const tb_canvas_rect inner = tb_ui_rect_inset(rect, border, border);
    const tb_vec2 cell = tb_gui_iconview_cell(grid);

    /* As many cells across as fit without the bar; with it, when the lines
     * that makes do not fit down. */
    grid->view = inner;
    grid->columns = (size_t)fmaxf(floorf(inner.width / cell.x + TB_GUI_ICON_SLACK), 1.0f);
    grid->bar = (float)tb_gui_iconview_lines(grid) * cell.y > inner.height;
    if (grid->bar)
    {
        grid->view.width = fmaxf(inner.width - bar_width, 0.0f);
        grid->columns = (size_t)fmaxf(floorf(grid->view.width / cell.x + TB_GUI_ICON_SLACK), 1.0f);
    }
    grid->track =
        TB_LITERAL(tb_canvas_rect){inner.x + grid->view.width, inner.y, bar_width, inner.height};
    tb_gui_iconview_scroll(grid, grid->offset);
}

static void tb_gui_iconview_draw_cell(tb_widget widget, const tb_gui_iconview *grid,
                                      tb_gui_paint *cells, size_t index, const tb_style *style)
{
    const tb_canvas_rect rect = tb_gui_iconview_rect(grid, index);
    const tb_canvas_rect inner = {
        rect.x + style->padding.left, rect.y + style->padding.top,
        fmaxf(rect.width - style->padding.left - style->padding.right, 0.0f),
        fmaxf(rect.height - style->padding.top - style->padding.bottom, 0.0f)};
    const bool focused = (tb_widget_state(widget) & TB_WIDGET_FOCUSED) != 0;
    const float line = grid->source.label != NULL ? tb_gui_line_height(widget) : 0.0f;
    const tb_canvas_rect picture = {inner.x, inner.y, inner.width,
                                    fmaxf(inner.height - line, 0.0f)};
    const tb_image *const image =
        grid->source.image != NULL ? grid->source.image(grid->source.user, index) : NULL;
    char buffer[TB_GUI_CELL_CAPACITY] = {0};
    tb_gui_paint cut = *cells;

    cut.clip = tb_ui_rect_intersect(cells->clip, rect);
    if (tb_gui_selection_has(&grid->selection, index))
    {
        tb_gui_paint_fill(&cut, rect, style->radius, tb_style_color(style, TB_GUI_ICON_SELECTION));
    }
    else if (index == grid->hot)
    {
        tb_gui_paint_fill(&cut, rect, style->radius, tb_style_color(style, TB_GUI_ICON_HOT));
    }
    if (index == grid->selection.active && focused)
    {
        tb_gui_paint_outline(&cut, rect, style->radius, fmaxf(style->border_width, 1.0f),
                             tb_style_color(style, TB_GUI_ICON_ACTIVE));
    }
    if (image != NULL)
    {
        uint32_t width = 0;
        uint32_t height = 0;
        tb_vec4 tint = {1.0f, 1.0f, 1.0f, 1.0f};

        tb_image_size(image, &width, &height);
        if (grid->source.tint != NULL)
        {
            (void)grid->source.tint(grid->source.user, index, &tint);
        }
        tb_gui_paint_image(&cut, image,
                           tb_gui_fit_rect(TB_LITERAL(tb_vec2){(float)width, (float)height},
                                           picture, TB_IMAGE_FIT_CONTAIN, TB_GUI_ANCHOR_CENTER),
                           tint);
    }
    if (grid->source.label != NULL)
    {
        const tb_gui_text_block block = {
            .text = grid->source.label(grid->source.user, index, buffer, sizeof(buffer)),
            .anchor = TB_GUI_ANCHOR_CENTER};
        tb_gui_paint_text(
            &cut, &block,
            TB_LITERAL(tb_canvas_rect){inner.x, inner.y + inner.height - line, inner.width, line},
            style->text_color);
    }
}

static void tb_gui_iconview_draw(tb_widget widget, const void *data, tb_gui_paint *paint)
{
    const tb_gui_iconview *const grid = (const tb_gui_iconview *)data;
    const tb_style *const style = tb_style_of(widget);
    const tb_vec2 cell = tb_gui_iconview_cell(grid);
    tb_gui_paint cells = *paint;

    cells.clip = tb_ui_rect_intersect(paint->clip, grid->view);
    tb_gui_paint_box(paint, paint->rect, style);
    /* Only the lines of cells that can be seen are drawn. */
    if (!tb_ui_rect_empty(cells.clip) && grid->count > 0)
    {
        const float top = cells.clip.y - grid->view.y + grid->offset;
        const float first = fmaxf(floorf(top / cell.y), 0.0f);
        const float last =
            fminf(ceilf((top + cells.clip.height) / cell.y), (float)tb_gui_iconview_lines(grid));
        for (size_t line = (size_t)first; (float)line < last; line++)
        {
            for (size_t column = 0; column < grid->columns; column++)
            {
                const size_t index = line * grid->columns + column;
                if (index < grid->count)
                {
                    tb_gui_iconview_draw_cell(widget, grid, &cells, index, style);
                }
            }
        }
    }
    if (grid->bar)
    {
        const tb_gui_bar bar = tb_gui_iconview_bar(grid);
        tb_gui_bar_draw(paint, &bar, grid->dragging_bar, style);
    }
}

static void tb_gui_iconview_call(tb_widget widget, tb_gui_command command)
{
    if (command.callback != NULL)
    {
        const tb_gui_event event = tb_gui_event_for(widget, TB_GUI_EVENT_COMMAND);
        command.callback(&event, command.user);
    }
}

static bool tb_gui_iconview_press(tb_widget widget, tb_gui_iconview *grid,
                                  const tb_gui_event *event)
{
    const tb_gui_bar bar = tb_gui_iconview_bar(grid);
    const tb_gui_bar_part part =
        grid->bar ? tb_gui_bar_part_at(&bar, event->position) : TB_GUI_BAR_NONE;
    const size_t index = tb_gui_iconview_at(grid, event->position);
    const bool plain = (event->modifiers & (TB_MODIFIER_SHIFT | TB_MODIFIER_CONTROL)) == 0;

    if (event->button == TB_MOUSE_BUTTON_RIGHT)
    {
        /* The item a context menu is opened over is chosen, unless it is
         * one of those chosen already. */
        if (index != SIZE_MAX && !tb_gui_selection_has(&grid->selection, index))
        {
            tb_gui_iconview_choose(widget, grid, index, 0, false);
        }
        return false;
    }
    if (event->button != TB_MOUSE_BUTTON_LEFT)
    {
        return false;
    }
    if (part == TB_GUI_BAR_THUMB)
    {
        grid->dragging_bar = true;
        grid->grab = tb_gui_bar_grab(&bar, event->position);
        return true;
    }
    if (part != TB_GUI_BAR_NONE)
    {
        tb_gui_iconview_scroll(grid, tb_gui_bar_page(&bar, part));
        return true;
    }
    if (index == SIZE_MAX)
    {
        return true;
    }
    grid->selecting = true;
    grid->pressed_item = index;
    grid->pressed_at = event->position;
    grid->choose_on_release = plain && grid->selectmode == TB_LISTBOX_EXTENDED &&
                              tb_gui_selection_has(&grid->selection, index);
    if (grid->choose_on_release)
    {
        grid->selection.active = index;
        return true;
    }
    tb_gui_iconview_choose(widget, grid, index, event->modifiers, true);
    return true;
}

/* A press held on an item and moved: the item is dragged out, where the
 * source says what it carries. Returns whether a drag began. */
static bool tb_gui_iconview_drag(tb_widget widget, tb_gui_iconview *grid, const tb_gui_event *event)
{
    const float across = event->position.x - grid->pressed_at.x;
    const float down = event->position.y - grid->pressed_at.y;
    tb_gui_drag_desc desc = {0};

    if (grid->pressed_item == SIZE_MAX || grid->source.drag == NULL ||
        across * across + down * down < TB_GUI_DRAG_DISTANCE * TB_GUI_DRAG_DISTANCE)
    {
        return false;
    }
    if (!grid->source.drag(grid->source.user, grid->pressed_item, &desc) ||
        !tb_widget_drag(widget, &desc))
    {
        return false;
    }
    grid->selecting = false;
    grid->choose_on_release = false;
    grid->pressed_item = SIZE_MAX;
    return true;
}

static void tb_gui_iconview_motion(tb_widget widget, tb_gui_iconview *grid,
                                   const tb_gui_event *event)
{
    if (grid->dragging_bar)
    {
        const tb_gui_bar bar = tb_gui_iconview_bar(grid);
        tb_gui_iconview_scroll(grid, tb_gui_bar_drag(&bar, event->position, grid->grab));
        return;
    }
    grid->hot = tb_gui_iconview_at(grid, event->position);
    if (grid->selecting && tb_gui_iconview_drag(widget, grid, event))
    {
        return;
    }
    /* Dragged over cells with nothing to carry, a browse grid follows the
     * mouse. */
    if (grid->selecting && grid->source.drag == NULL && grid->hot != SIZE_MAX &&
        grid->hot != grid->selection.active && grid->selectmode == TB_LISTBOX_BROWSE)
    {
        tb_gui_iconview_choose(widget, grid, grid->hot, 0, false);
    }
}

static bool tb_gui_iconview_key(tb_widget widget, tb_gui_iconview *grid, const tb_gui_event *event)
{
    const bool control = (event->modifiers & TB_MODIFIER_CONTROL) != 0;
    const tb_vec2 cell = tb_gui_iconview_cell(grid);
    const size_t page =
        (size_t)fmaxf(floorf(grid->view.height / cell.y + TB_GUI_ICON_SLACK), 1.0f) * grid->columns;
    const size_t active = grid->selection.active;

    if (grid->count == 0)
    {
        return false;
    }
    if (event->key == TB_KEY_A && control && tb_gui_iconview_many(grid))
    {
        if (tb_gui_selection_range(&grid->selection, NULL, grid->count, 0, grid->count - 1))
        {
            (void)tb_widget_invoke(widget);
        }
        return true;
    }
    if (event->key == TB_KEY_ENTER && active != SIZE_MAX)
    {
        tb_gui_iconview_call(widget, grid->activate_command);
        return true;
    }
    if (event->key == TB_KEY_SPACE && active != SIZE_MAX)
    {
        tb_gui_iconview_choose(widget, grid, active, event->modifiers | TB_MODIFIER_CONTROL, true);
        return true;
    }
    /* A grid of one cell across is a list: Left and Right are not its keys. */
    const size_t place =
        tb_gui_selection_key_place(grid->count, active, page, grid->columns, event->key);
    if (place == SIZE_MAX)
    {
        return false;
    }
    if (grid->selectmode == TB_LISTBOX_MULTIPLE ||
        (grid->selectmode == TB_LISTBOX_EXTENDED && control))
    {
        grid->selection.active = place;
    }
    else
    {
        tb_gui_iconview_choose(widget, grid, place, event->modifiers, false);
    }
    if (tb_gui_iconview_of(widget) != NULL)
    {
        (void)tb_iconview_see(widget, place);
    }
    return true;
}

static bool tb_gui_iconview_event(tb_widget widget, void *data, const tb_gui_event *event)
{
    tb_gui_iconview *const grid = (tb_gui_iconview *)data;

    switch (event->kind)
    {
    case TB_GUI_EVENT_PRESS:
        return tb_gui_iconview_press(widget, grid, event);
    case TB_GUI_EVENT_MOTION:
        tb_gui_iconview_motion(widget, grid, event);
        return true;
    case TB_GUI_EVENT_RELEASE:
        /* One of several chosen, pressed and let go unmoved, is chosen alone. */
        if (grid->choose_on_release && grid->pressed_item < grid->count)
        {
            tb_gui_iconview_choose(widget, grid, grid->pressed_item, 0, true);
        }
        grid->choose_on_release = false;
        grid->selecting = false;
        grid->dragging_bar = false;
        grid->pressed_item = SIZE_MAX;
        return true;
    case TB_GUI_EVENT_DOUBLE_CLICK: {
        const size_t index = tb_gui_iconview_at(grid, event->position);
        if (event->button == TB_MOUSE_BUTTON_LEFT && index != SIZE_MAX)
        {
            grid->selection.active = index;
            tb_gui_iconview_call(widget, grid->activate_command);
        }
        return true;
    }
    case TB_GUI_EVENT_LEAVE:
        grid->hot = SIZE_MAX;
        return false;
    case TB_GUI_EVENT_WHEEL: {
        const float before = grid->offset;
        tb_gui_iconview_scroll(grid, grid->offset - event->wheel.y * tb_gui_iconview_cell(grid).y *
                                                        TB_GUI_ICON_WHEEL);
        return grid->offset != before;
    }
    case TB_GUI_EVENT_KEY:
        return tb_gui_iconview_key(widget, grid, event);
    case TB_GUI_EVENT_COMMAND:
        if (grid->command.callback != NULL)
        {
            grid->command.callback(event, grid->command.user);
        }
        return true;
    case TB_GUI_EVENT_DRAG_END:
        grid->selecting = false;
        grid->pressed_item = SIZE_MAX;
        return true;
    case TB_GUI_EVENT_ENTER:
    case TB_GUI_EVENT_CLICK:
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
    case TB_GUI_EVENT_COUNT:
        break;
    }
    return false;
}

/* ---------------------------------------------------------------------------
 * Properties.
 * ------------------------------------------------------------------------- */

/* A size of the grid's or of its cells: a number that is not negative. */
static bool tb_gui_iconview_set_size(float *size, const tb_gui_value *value)
{
    if (value->number < 0.0f)
    {
        return false;
    }
    *size = value->number;
    return true;
}

static bool tb_gui_iconview_set_cell_width(tb_widget widget, void *data, const tb_gui_value *value)
{
    (void)widget;
    return tb_gui_iconview_set_size(&((tb_gui_iconview *)data)->cell_width, value);
}

static bool tb_gui_iconview_get_cell_width(tb_widget widget, const void *data, tb_gui_value *value)
{
    (void)widget;
    *value = tb_gui_float(((const tb_gui_iconview *)data)->cell_width);
    return true;
}

static bool tb_gui_iconview_set_cell_height(tb_widget widget, void *data, const tb_gui_value *value)
{
    (void)widget;
    return tb_gui_iconview_set_size(&((tb_gui_iconview *)data)->cell_height, value);
}

static bool tb_gui_iconview_get_cell_height(tb_widget widget, const void *data, tb_gui_value *value)
{
    (void)widget;
    *value = tb_gui_float(((const tb_gui_iconview *)data)->cell_height);
    return true;
}

static bool tb_gui_iconview_set_width(tb_widget widget, void *data, const tb_gui_value *value)
{
    (void)widget;
    return tb_gui_iconview_set_size(&((tb_gui_iconview *)data)->width, value);
}

static bool tb_gui_iconview_get_width(tb_widget widget, const void *data, tb_gui_value *value)
{
    (void)widget;
    *value = tb_gui_float(((const tb_gui_iconview *)data)->width);
    return true;
}

static bool tb_gui_iconview_set_height(tb_widget widget, void *data, const tb_gui_value *value)
{
    (void)widget;
    return tb_gui_iconview_set_size(&((tb_gui_iconview *)data)->height, value);
}

static bool tb_gui_iconview_get_height(tb_widget widget, const void *data, tb_gui_value *value)
{
    (void)widget;
    *value = tb_gui_float(((const tb_gui_iconview *)data)->height);
    return true;
}

static bool tb_gui_iconview_set_offset(tb_widget widget, void *data, const tb_gui_value *value)
{
    tb_gui_iconview *const grid = (tb_gui_iconview *)data;

    (void)widget;
    if (value->number < 0.0f)
    {
        return false;
    }
    tb_gui_iconview_scroll(grid, value->number);
    return true;
}

static bool tb_gui_iconview_get_offset(tb_widget widget, const void *data, tb_gui_value *value)
{
    (void)widget;
    *value = tb_gui_float(((const tb_gui_iconview *)data)->offset);
    return true;
}

static const tb_gui_property tb_gui_iconview_properties[] = {
    {.name = "selectmode",
     .type = TB_GUI_TYPE_ENUM,
     .offset = offsetof(tb_gui_iconview, selectmode),
     .names = tb_gui_iconview_selectmode_names,
     .name_count = TB_GUI_COUNT_OF(tb_gui_iconview_selectmode_names)},
    {.name = "cell_width",
     .type = TB_GUI_TYPE_FLOAT,
     .flags = TB_GUI_PROPERTY_LAYOUT,
     .get = tb_gui_iconview_get_cell_width,
     .set = tb_gui_iconview_set_cell_width},
    {.name = "cell_height",
     .type = TB_GUI_TYPE_FLOAT,
     .flags = TB_GUI_PROPERTY_LAYOUT,
     .get = tb_gui_iconview_get_cell_height,
     .set = tb_gui_iconview_set_cell_height},
    {.name = "width",
     .type = TB_GUI_TYPE_FLOAT,
     .flags = TB_GUI_PROPERTY_LAYOUT,
     .get = tb_gui_iconview_get_width,
     .set = tb_gui_iconview_set_width},
    {.name = "height",
     .type = TB_GUI_TYPE_FLOAT,
     .flags = TB_GUI_PROPERTY_LAYOUT,
     .get = tb_gui_iconview_get_height,
     .set = tb_gui_iconview_set_height},
    {.name = "offset",
     .type = TB_GUI_TYPE_FLOAT,
     .get = tb_gui_iconview_get_offset,
     .set = tb_gui_iconview_set_offset},
    {.name = "command", .type = TB_GUI_TYPE_COMMAND, .offset = offsetof(tb_gui_iconview, command)},
    {.name = "activate_command",
     .type = TB_GUI_TYPE_COMMAND,
     .offset = offsetof(tb_gui_iconview, activate_command)},
};

/* What a layout file cannot hold yet (tb_widget_class::unsaved). */
static const char *tb_gui_iconview_unsaved(tb_widget widget, const void *data)
{
    const tb_gui_iconview *const grid = (const tb_gui_iconview *)data;

    (void)widget;
    return grid->source.count != NULL ? "icon grid source" : NULL;
}

static const tb_widget_class tb_gui_iconview_kind = {
    .name = "iconview",
    .data_size = sizeof(tb_gui_iconview),
    .properties = tb_gui_iconview_properties,
    .property_count = TB_GUI_COUNT_OF(tb_gui_iconview_properties),
    .flags = TB_WIDGET_CLASS_FOCUSABLE | TB_WIDGET_CLASS_FOCUS_ON_CLICK |
             TB_WIDGET_CLASS_NOT_TYPED | TB_WIDGET_CLASS_ENGAGES,
    .mouse_filter = TB_GUI_MOUSE_STOP,
    .role = TB_GUI_ROLE_GRID,
    .init = tb_gui_iconview_init,
    .destroy = tb_gui_iconview_destroy,
    .measure = tb_gui_iconview_measure,
    .arrange = tb_gui_iconview_arrange,
    .draw = tb_gui_iconview_draw,
    .event = tb_gui_iconview_event,
    .style = &tb_gui_iconview_style,
    .unsaved = tb_gui_iconview_unsaved};

static tb_gui_iconview *tb_gui_iconview_of(tb_widget widget)
{
    return (tb_gui_iconview *)(tb_widget_class_of(widget) == &tb_gui_iconview_kind
                                   ? tb_widget_data(widget)
                                   : NULL);
}

const tb_widget_class *tb_iconview_class(void)
{
    return &tb_gui_iconview_kind;
}

tb_widget tb_iconview(tb_widget parent, const tb_iconview_desc *desc)
{
    const tb_iconview_desc chosen = desc != NULL ? *desc : TB_LITERAL(tb_iconview_desc) TB_ZERO;
    const tb_widget widget = tb_widget_create(parent, &tb_gui_iconview_kind);
    const tb_gui_value values[] = {tb_gui_enum((int32_t)chosen.selectmode),
                                   tb_gui_float(chosen.cell_width),
                                   tb_gui_float(chosen.cell_height),
                                   tb_gui_float(chosen.width),
                                   tb_gui_float(chosen.height),
                                   tb_gui_command_of(chosen.command, chosen.user),
                                   tb_gui_command_of(chosen.activate_command, chosen.user)};
    static const char *const names[] = {"selectmode", "cell_width", "cell_height",     "width",
                                        "height",     "command",    "activate_command"};

    for (size_t index = 0; index < TB_GUI_COUNT_OF(names); index++)
    {
        (void)tb_widget_set(widget, names[index], &values[index]);
    }
    (void)tb_iconview_set_source(widget, &chosen.source);
    return widget;
}

void tb_gui_register_iconview(tb_gui *gui)
{
    (void)tb_gui_register_class(gui, &tb_gui_iconview_kind);
}
