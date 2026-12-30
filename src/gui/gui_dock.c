/* The dock kind: panels its user arranges, after Dear ImGui's docking and
 * Unity's editor. A panel is a child widget with an id; panels are tabs of
 * groups; groups are the leaves of a tree of splits, or float in front.
 *
 * The dock's children are its panels, a frame for each group, which draws
 * the group's tabs and takes the mouse on them, and an overlay in front of
 * them all, which draws where a drag would land. They are siblings, in the
 * order they are drawn: each docked group's frame and panels, then each
 * floating group's, the one in front last, then the overlay. The dock gives
 * each its place as it is arranged (tb_gui_node::place): the tree's
 * rectangles are not a grid's cells. */
#include "gui_dock.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define TB_GUI_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

/* Slots an array first holds. */
#define TB_DOCK_FIRST 8u
/* The least a group is wide, and its panel high under its tabs, in units. */
#define TB_DOCK_LEAST_WIDTH 80.0f
#define TB_DOCK_LEAST_CONTENT 40.0f
/* The marks a drag is dropped on: their size, the space between them, and
 * how far the dock's own are from its edges. */
#define TB_DOCK_MARK 34.0f
#define TB_DOCK_MARK_GAP 6.0f
#define TB_DOCK_MARK_INSET 10.0f
/* What a panel dropped on the dock's edge takes of it, and on a group's
 * side of the group. */
#define TB_DOCK_EDGE_SHARE 0.25f
#define TB_DOCK_HALF 0.5f
/* A floating group: the size the dock gives one, how far each new one is
 * from the last, and the band around it that resizes it. */
#define TB_DOCK_FLOAT_WIDTH 360.0f
#define TB_DOCK_FLOAT_HEIGHT 260.0f
#define TB_DOCK_FLOAT_STEP 28.0f
#define TB_DOCK_FLOAT_GRIP 5.0f
/* A tab's close mark: its side as a part of a line's height, the space
 * before it, and the part of it its cross fills. */
#define TB_DOCK_CLOSE_SIZE 0.72f
#define TB_DOCK_CLOSE_GAP 6.0f
#define TB_DOCK_CLOSE_CROSS 0.28f

/* ---------------------------------------------------------------------------
 * Styles: the dock's, and a group's tabs, which are a notebook's.
 * ------------------------------------------------------------------------- */

enum
{
    TB_DOCK_SASH_WIDTH,      /* units a sash is wide */
    TB_DOCK_SASH_COLOR,      /* a sash */
    TB_DOCK_SASH_ACTIVE,     /* a sash dragged, or under the mouse */
    TB_DOCK_PREVIEW,         /* where a drag would land */
    TB_DOCK_MARK_BACKGROUND, /* a mark a drag is dropped on */
    TB_DOCK_MARK_COLOR,      /* the part of a mark that says which side */
    TB_DOCK_MARK_HOT,        /* that part, of the mark under the mouse */
    TB_DOCK_ELEMENTS
};

static const tb_style_element tb_gui_dock_elements[TB_DOCK_ELEMENTS] = {
    TB_ENTRY(TB_DOCK_SASH_WIDTH, {"sash_width", TB_STYLE_NUMBER}),
    TB_ENTRY(TB_DOCK_SASH_COLOR, {"sash_color", TB_STYLE_COLOR}),
    TB_ENTRY(TB_DOCK_SASH_ACTIVE, {"sash_active_color", TB_STYLE_COLOR}),
    TB_ENTRY(TB_DOCK_PREVIEW, {"preview_color", TB_STYLE_COLOR}),
    TB_ENTRY(TB_DOCK_MARK_BACKGROUND, {"mark_background", TB_STYLE_COLOR}),
    TB_ENTRY(TB_DOCK_MARK_COLOR, {"mark_color", TB_STYLE_COLOR}),
    TB_ENTRY(TB_DOCK_MARK_HOT, {"mark_hot_color", TB_STYLE_COLOR})};

static const tb_widget_style_desc tb_gui_dock_style = {.name = "Dock",
                                                       .states = TB_WIDGET_DISABLED,
                                                       .elements = tb_gui_dock_elements,
                                                       .element_count = TB_DOCK_ELEMENTS};

enum
{
    TB_DOCK_TAB_BACKGROUND,
    TB_DOCK_TAB_HOT_BACKGROUND,
    TB_DOCK_TAB_SELECTED_BACKGROUND,
    TB_DOCK_TAB_TEXT,
    TB_DOCK_TAB_SELECTED_TEXT,
    TB_DOCK_TAB_LINE,
    TB_DOCK_TAB_LINE_WIDTH,
    TB_DOCK_TAB_PADDING,
    TB_DOCK_TAB_BAR_BACKGROUND,
    TB_DOCK_TAB_BORDER_WIDTH,
    TB_DOCK_TAB_RADIUS,
    TB_DOCK_TAB_INSET,
    TB_DOCK_CLOSE_COLOR,  /* a close mark's cross */
    TB_DOCK_CLOSE_HOT,    /* the ground of the close mark under the mouse */
    TB_DOCK_FLOAT_BORDER, /* the band around a floating group */
    TB_DOCK_GROUP_ELEMENTS
};

static const tb_style_element tb_gui_dock_group_elements[TB_DOCK_GROUP_ELEMENTS] = {
    TB_ENTRY(TB_DOCK_TAB_BACKGROUND, {"tab_background", TB_STYLE_COLOR}),
    TB_ENTRY(TB_DOCK_TAB_HOT_BACKGROUND, {"tab_hot_background", TB_STYLE_COLOR}),
    TB_ENTRY(TB_DOCK_TAB_SELECTED_BACKGROUND, {"tab_selected_background", TB_STYLE_COLOR}),
    TB_ENTRY(TB_DOCK_TAB_TEXT, {"tab_text_color", TB_STYLE_COLOR}),
    TB_ENTRY(TB_DOCK_TAB_SELECTED_TEXT, {"tab_selected_text_color", TB_STYLE_COLOR}),
    TB_ENTRY(TB_DOCK_TAB_LINE, {"tab_line_color", TB_STYLE_COLOR}),
    TB_ENTRY(TB_DOCK_TAB_LINE_WIDTH, {"tab_line_width", TB_STYLE_NUMBER}),
    TB_ENTRY(TB_DOCK_TAB_PADDING, {"tab_padding", TB_STYLE_EDGES}),
    TB_ENTRY(TB_DOCK_TAB_BAR_BACKGROUND, {"tab_bar_background", TB_STYLE_COLOR}),
    TB_ENTRY(TB_DOCK_TAB_BORDER_WIDTH, {"tab_border_width", TB_STYLE_NUMBER}),
    TB_ENTRY(TB_DOCK_TAB_RADIUS, {"tab_radius", TB_STYLE_NUMBER}),
    TB_ENTRY(TB_DOCK_TAB_INSET, {"tab_inset", TB_STYLE_NUMBER}),
    TB_ENTRY(TB_DOCK_CLOSE_COLOR, {"close_color", TB_STYLE_COLOR}),
    TB_ENTRY(TB_DOCK_CLOSE_HOT, {"close_hot_background", TB_STYLE_COLOR}),
    TB_ENTRY(TB_DOCK_FLOAT_BORDER, {"float_border_color", TB_STYLE_COLOR})};

static const tb_widget_style_desc tb_gui_dock_group_style = {
    .name = "DockGroup",
    .states = TB_WIDGET_FOCUSED | TB_WIDGET_DISABLED,
    .elements = tb_gui_dock_group_elements,
    .element_count = TB_DOCK_GROUP_ELEMENTS};

/* A group's frame holds which group it is. */
typedef struct tb_gui_dock_frame
{
    uint32_t group;
} tb_gui_dock_frame;

/* The kinds of a group's frame and of the overlay, which are the dock's
 * own: no program makes one. */
static const tb_widget_class *tb_gui_dock_frame_class(void);
static const tb_widget_class *tb_gui_dock_overlay_class(void);

tb_gui_dock *tb_gui_dock_of(tb_widget widget)
{
    return (tb_gui_dock *)(tb_widget_class_of(widget) == tb_dock_class() ? tb_widget_data(widget)
                                                                         : NULL);
}

/* ---------------------------------------------------------------------------
 * Text and rectangles.
 * ------------------------------------------------------------------------- */

static char *tb_gui_dock_copy(const tb_blocks *blocks, tb_text text)
{
    return tb_blocks_copy_text(blocks, text.bytes, text.length);
}

static bool tb_gui_dock_rect_finite(tb_canvas_rect rect)
{
    return isfinite(rect.x) && isfinite(rect.y) && isfinite(rect.width) && isfinite(rect.height);
}

static float tb_gui_dock_clamp(float value, float low, float high)
{
    return fminf(fmaxf(value, low), fmaxf(high, low));
}

/* ---------------------------------------------------------------------------
 * Panels, groups, and nodes: slots.
 * ------------------------------------------------------------------------- */

static void tb_gui_dock_init(tb_widget widget, void *data)
{
    tb_gui_dock *const dock = (tb_gui_dock *)data;

    dock->blocks = &widget.gui->blocks;
    dock->root = TB_DOCK_NONE;
    dock->sash = TB_DOCK_NONE;
    dock->hot_sash = TB_DOCK_NONE;
    dock->press_group = TB_DOCK_NONE;
    dock->resize_group = TB_DOCK_NONE;
    dock->drag_group = TB_DOCK_NONE;
    dock->drag_panel = TB_DOCK_NONE;
    dock->drag_over = TB_DOCK_NONE;
    dock->next_serial = 1;
}

static void tb_gui_dock_panel_free(const tb_blocks *blocks, tb_dock_panel *panel)
{
    tb_blocks_free(blocks, panel->id);
    tb_blocks_free(blocks, panel->title);
    *panel = TB_LITERAL(tb_dock_panel){0};
}

static void tb_gui_dock_destroy(tb_widget widget, void *data)
{
    tb_gui_dock *const dock = (tb_gui_dock *)data;

    tb_gui_dock_keep_free(widget, dock);
    for (size_t index = 0; index < dock->panel_count; index++)
    {
        tb_gui_dock_panel_free(dock->blocks, &dock->panels[index]);
    }
    for (size_t index = 0; index < dock->group_count; index++)
    {
        tb_blocks_free(dock->blocks, dock->groups[index].tabs);
    }
    tb_blocks_free(dock->blocks, dock->panels);
    tb_blocks_free(dock->blocks, dock->groups);
    tb_blocks_free(dock->blocks, dock->nodes);
    tb_blocks_free(dock->blocks, dock->floats);
    tb_blocks_free(dock->blocks, dock->default_text);
}

uint32_t tb_gui_dock_find(const tb_gui_dock *dock, tb_text id)
{
    for (size_t index = 0; index < dock->panel_count; index++)
    {
        const tb_dock_panel *const panel = &dock->panels[index];
        if (panel->used && tb_text_equal(tb_text_from_cstr(panel->id), id))
        {
            return (uint32_t)index;
        }
    }
    return TB_DOCK_NONE;
}

static uint32_t tb_gui_dock_find_id(const tb_gui_dock *dock, const char *id)
{
    return id != NULL ? tb_gui_dock_find(dock, tb_text_from_cstr(id)) : TB_DOCK_NONE;
}

static uint32_t tb_gui_dock_panel_new(tb_gui_dock *dock)
{
    if (dock->panel_count == dock->panel_capacity)
    {
        dock->panel_capacity = dock->panel_capacity == 0 ? TB_DOCK_FIRST : dock->panel_capacity * 2;
        dock->panels = (tb_dock_panel *)tb_blocks_realloc_array(
            dock->blocks, dock->panels, dock->panel_capacity, sizeof(*dock->panels));
    }
    dock->panels[dock->panel_count] = TB_LITERAL(tb_dock_panel){0};
    dock->panel_count++;
    return (uint32_t)(dock->panel_count - 1);
}

/* Forget a panel that is in no group. The panels are kept in the order
 * they were added: those after it move down, and the tabs that name them
 * with them. */
static void tb_gui_dock_panel_drop(tb_gui_dock *dock, uint32_t index)
{
    tb_gui_dock_panel_free(dock->blocks, &dock->panels[index]);
    for (size_t at = index; at + 1 < dock->panel_count; at++)
    {
        dock->panels[at] = dock->panels[at + 1];
    }
    dock->panel_count--;
    for (size_t group = 0; group < dock->group_count; group++)
    {
        const tb_dock_group *const held = &dock->groups[group];
        for (size_t tab = 0; held->used && tab < held->count; tab++)
        {
            held->tabs[tab] -= held->tabs[tab] > index ? 1u : 0u;
        }
    }
    if (dock->drag_panel == index)
    {
        /* The panel dragged is gone: the drag carries nothing. */
        dock->drag_panel = TB_DOCK_NONE;
        dock->dragging = false;
    }
    else if (dock->drag_panel != TB_DOCK_NONE && dock->drag_panel > index)
    {
        dock->drag_panel--;
    }
}

uint32_t tb_gui_dock_group_new(tb_widget widget, tb_gui_dock *dock)
{
    uint32_t found = TB_DOCK_NONE;

    for (size_t index = 0; index < dock->group_count && found == TB_DOCK_NONE; index++)
    {
        if (!dock->groups[index].used)
        {
            found = (uint32_t)index;
        }
    }
    if (found == TB_DOCK_NONE)
    {
        if (dock->group_count == dock->group_capacity)
        {
            dock->group_capacity =
                dock->group_capacity == 0 ? TB_DOCK_FIRST : dock->group_capacity * 2;
            dock->groups = (tb_dock_group *)tb_blocks_realloc_array(
                dock->blocks, dock->groups, dock->group_capacity, sizeof(*dock->groups));
        }
        found = (uint32_t)dock->group_count;
        dock->group_count++;
    }
    dock->groups[found] = TB_LITERAL(tb_dock_group){
        .used = true, .serial = dock->next_serial, .node = TB_DOCK_NONE, .hot = SIZE_MAX};
    dock->next_serial++;
    /* Its frame, which draws its tabs: placed with it, as it is arranged.
     * The dock's data is its own block, which making a widget does not
     * move. */
    const tb_widget frame = tb_widget_create(widget, tb_gui_dock_frame_class());
    tb_gui_dock_frame *const held = (tb_gui_dock_frame *)tb_widget_data(frame);
    if (held != NULL)
    {
        held->group = found;
    }
    dock->groups[found].frame = frame;
    (void)tb_grid(frame, NULL);
    return found;
}

static uint32_t tb_gui_dock_node_new(tb_gui_dock *dock)
{
    for (size_t index = 0; index < dock->node_count; index++)
    {
        if (!dock->nodes[index].used)
        {
            return (uint32_t)index;
        }
    }
    if (dock->node_count == dock->node_capacity)
    {
        dock->node_capacity = dock->node_capacity == 0 ? TB_DOCK_FIRST : dock->node_capacity * 2;
        dock->nodes = (tb_dock_node *)tb_blocks_realloc_array(
            dock->blocks, dock->nodes, dock->node_capacity, sizeof(*dock->nodes));
    }
    dock->node_count++;
    return (uint32_t)(dock->node_count - 1);
}

uint32_t tb_gui_dock_leaf_new(tb_gui_dock *dock, uint32_t group)
{
    const uint32_t node = tb_gui_dock_node_new(dock);

    dock->nodes[node] = TB_LITERAL(tb_dock_node){.used = true,
                                                 .leaf = true,
                                                 .parent = TB_DOCK_NONE,
                                                 .group = group,
                                                 .first = TB_DOCK_NONE,
                                                 .second = TB_DOCK_NONE};
    dock->groups[group].node = node;
    dock->groups[group].floating = false;
    return node;
}

uint32_t tb_gui_dock_split_new(tb_gui_dock *dock, bool down, float ratio, uint32_t first,
                               uint32_t second)
{
    const uint32_t node = tb_gui_dock_node_new(dock);

    dock->nodes[node] = TB_LITERAL(tb_dock_node){
        .used = true,
        .parent = TB_DOCK_NONE,
        .group = TB_DOCK_NONE,
        .down = down,
        .ratio = tb_gui_dock_clamp(ratio, TB_DOCK_LEAST_SHARE, TB_DOCK_MOST_SHARE),
        .first = first,
        .second = second};
    dock->nodes[first].parent = node;
    dock->nodes[second].parent = node;
    return node;
}

/* Put a node where another is in the tree: under its parent, or at the root. */
static void tb_gui_dock_replace(tb_gui_dock *dock, uint32_t old, uint32_t with)
{
    const uint32_t parent = dock->nodes[old].parent;

    dock->nodes[with].parent = parent;
    if (parent == TB_DOCK_NONE)
    {
        dock->root = with;
    }
    else if (dock->nodes[parent].first == old)
    {
        dock->nodes[parent].first = with;
    }
    else
    {
        dock->nodes[parent].second = with;
    }
}

/* Dock a group that is neither docked nor floating: on a side of a node,
 * which it then shares the node's room with, taking `share` of it; or as
 * the root, when nothing is docked. */
static void tb_gui_dock_insert(tb_gui_dock *dock, uint32_t group, uint32_t beside,
                               tb_dock_side side, float share)
{
    const uint32_t leaf = tb_gui_dock_leaf_new(dock, group);
    const bool before = side == TB_DOCK_LEFT || side == TB_DOCK_TOP;
    const bool down = side == TB_DOCK_TOP || side == TB_DOCK_BOTTOM;

    if (beside == TB_DOCK_NONE)
    {
        dock->root = leaf;
        return;
    }
    const uint32_t parent = dock->nodes[beside].parent;
    const uint32_t split = tb_gui_dock_split_new(dock, down, before ? share : 1.0f - share,
                                                 before ? leaf : beside, before ? beside : leaf);
    /* The split takes the place the node had. */
    dock->nodes[split].parent = parent;
    if (parent == TB_DOCK_NONE)
    {
        dock->root = split;
    }
    else if (dock->nodes[parent].first == beside)
    {
        dock->nodes[parent].first = split;
    }
    else
    {
        dock->nodes[parent].second = split;
    }
}

void tb_gui_dock_group_float(tb_gui_dock *dock, uint32_t group, tb_canvas_rect rect)
{
    if (dock->float_count == dock->float_capacity)
    {
        dock->float_capacity = dock->float_capacity == 0 ? TB_DOCK_FIRST : dock->float_capacity * 2;
        dock->floats = (uint32_t *)tb_blocks_realloc_array(
            dock->blocks, dock->floats, dock->float_capacity, sizeof(*dock->floats));
    }
    dock->floats[dock->float_count] = group;
    dock->float_count++;
    dock->groups[group].floating = true;
    dock->groups[group].node = TB_DOCK_NONE;
    dock->groups[group].float_rect = rect;
}

/* Take a group out of the tree, or out of the floating ones: its sibling
 * takes its split's place. */
static void tb_gui_dock_detach(tb_gui_dock *dock, uint32_t group)
{
    tb_dock_group *const held = &dock->groups[group];

    if (held->floating)
    {
        size_t kept = 0;
        for (size_t index = 0; index < dock->float_count; index++)
        {
            if (dock->floats[index] != group)
            {
                dock->floats[kept] = dock->floats[index];
                kept++;
            }
        }
        dock->float_count = kept;
        held->floating = false;
        return;
    }
    const uint32_t leaf = held->node;
    if (leaf == TB_DOCK_NONE)
    {
        return;
    }
    const uint32_t parent = dock->nodes[leaf].parent;
    if (parent == TB_DOCK_NONE)
    {
        dock->root = TB_DOCK_NONE;
    }
    else
    {
        const uint32_t sibling = dock->nodes[parent].first == leaf ? dock->nodes[parent].second
                                                                   : dock->nodes[parent].first;
        tb_gui_dock_replace(dock, parent, sibling);
        dock->nodes[parent] = TB_LITERAL(tb_dock_node){0};
    }
    dock->nodes[leaf] = TB_LITERAL(tb_dock_node){0};
    held->node = TB_DOCK_NONE;
}

/* A group is going: what the mouse was doing with it is over. A drag that
 * began on it, which the program ended by closing its panels, carries
 * nothing any more. */
static void tb_gui_dock_group_forget(tb_gui_dock *dock, uint32_t group)
{
    if (dock->drag_group == group)
    {
        dock->dragging = false;
        dock->drag_group = TB_DOCK_NONE;
    }
    if (dock->drag_over == group)
    {
        dock->drag_over = TB_DOCK_NONE;
    }
    if (dock->target.group == group)
    {
        dock->target = TB_LITERAL(tb_dock_target) TB_ZERO;
    }
    if (dock->press_group == group)
    {
        dock->press_group = TB_DOCK_NONE;
    }
    if (dock->resize_group == group)
    {
        dock->resize_group = TB_DOCK_NONE;
    }
}

/* Release a group with no tabs: out of the tree, its frame destroyed. */
static void tb_gui_dock_group_free(tb_gui_dock *dock, uint32_t group)
{
    const tb_widget frame = dock->groups[group].frame;

    tb_gui_dock_group_forget(dock, group);
    tb_gui_dock_detach(dock, group);
    tb_blocks_free(dock->blocks, dock->groups[group].tabs);
    dock->groups[group] = TB_LITERAL(tb_dock_group){0};
    tb_widget_destroy(frame);
}

void tb_gui_dock_group_add(tb_gui_dock *dock, uint32_t group, uint32_t panel, size_t at)
{
    tb_dock_group *const held = &dock->groups[group];
    const size_t place = at < held->count ? at : held->count;

    if (held->count == held->capacity)
    {
        held->capacity = held->capacity == 0 ? TB_DOCK_FIRST : held->capacity * 2;
        held->tabs = (uint32_t *)tb_blocks_realloc_array(dock->blocks, held->tabs, held->capacity,
                                                         sizeof(*held->tabs));
    }
    for (size_t index = held->count; index > place; index--)
    {
        held->tabs[index] = held->tabs[index - 1];
    }
    held->tabs[place] = panel;
    held->count++;
    if (held->count > 1 && place <= held->selected)
    {
        held->selected++;
    }
    dock->panels[panel].group = group;
}

/* A panel's place among its group's tabs. */
static size_t tb_gui_dock_tab_of(const tb_gui_dock *dock, uint32_t panel)
{
    const tb_dock_group *const held = &dock->groups[dock->panels[panel].group];

    for (size_t index = 0; index < held->count; index++)
    {
        if (held->tabs[index] == panel)
        {
            return index;
        }
    }
    return 0;
}

/* Take a panel out of its group; a group left with no tabs is released,
 * unless it is `keep`, which is about to be given some. */
static void tb_gui_dock_take(tb_gui_dock *dock, uint32_t panel, uint32_t keep)
{
    const uint32_t group = dock->panels[panel].group;

    if (group == TB_DOCK_NONE)
    {
        return;
    }
    tb_dock_group *const held = &dock->groups[group];
    const size_t tab = tb_gui_dock_tab_of(dock, panel);
    for (size_t index = tab; index + 1 < held->count; index++)
    {
        held->tabs[index] = held->tabs[index + 1];
    }
    held->count--;
    if (held->selected > tab || (held->selected == tab && tab == held->count && tab > 0))
    {
        held->selected--;
    }
    held->hot = SIZE_MAX;
    dock->panels[panel].group = TB_DOCK_NONE;
    if (held->count == 0 && group != keep)
    {
        tb_gui_dock_group_free(dock, group);
    }
}

void tb_gui_dock_clear(tb_widget widget, tb_gui_dock *dock)
{
    (void)widget;
    for (size_t index = 0; index < dock->panel_count; index++)
    {
        if (dock->panels[index].used)
        {
            dock->panels[index].group = TB_DOCK_NONE;
            dock->panels[index].last_group = TB_DOCK_NONE;
            dock->panels[index].last_floating = false;
        }
    }
    for (size_t index = 0; index < dock->group_count; index++)
    {
        if (dock->groups[index].used)
        {
            const tb_widget frame = dock->groups[index].frame;
            tb_gui_dock_group_forget(dock, (uint32_t)index);
            tb_blocks_free(dock->blocks, dock->groups[index].tabs);
            dock->groups[index] = TB_LITERAL(tb_dock_group){0};
            tb_widget_destroy(frame);
        }
    }
    for (size_t index = 0; index < dock->node_count; index++)
    {
        dock->nodes[index] = TB_LITERAL(tb_dock_node){0};
    }
    dock->root = TB_DOCK_NONE;
    dock->float_count = 0;
}

/* The room a node has of the dock's, as a part of it, by its splits'
 * shares; and the docked group with the most. */
static void tb_gui_dock_largest_in(const tb_gui_dock *dock, uint32_t node, float room,
                                   uint32_t *found, float *most)
{
    const tb_dock_node *const held = &dock->nodes[node];

    if (held->leaf)
    {
        if (room > *most)
        {
            *most = room;
            *found = held->group;
        }
        return;
    }
    tb_gui_dock_largest_in(dock, held->first, room * held->ratio, found, most);
    tb_gui_dock_largest_in(dock, held->second, room * (1.0f - held->ratio), found, most);
}

uint32_t tb_gui_dock_largest(const tb_gui_dock *dock)
{
    uint32_t found = TB_DOCK_NONE;
    float most = 0.0f;

    if (dock->root != TB_DOCK_NONE)
    {
        tb_gui_dock_largest_in(dock, dock->root, 1.0f, &found, &most);
    }
    return found;
}

/* ---------------------------------------------------------------------------
 * A group's parts: its strip of tabs, its tabs, and its panel's place.
 * ------------------------------------------------------------------------- */

static float tb_gui_dock_tabs_height(tb_widget frame)
{
    const tb_gui_edges padding = tb_style_edges(tb_style_in(frame, 0), TB_DOCK_TAB_PADDING);
    return tb_gui_line_height(frame) + padding.top + padding.bottom;
}

/* The strip a group's tabs are in: along its top, inside a floating
 * group's band. */
static tb_canvas_rect tb_gui_dock_strip(const tb_dock_group *group)
{
    const float band = group->floating ? TB_DOCK_FLOAT_GRIP : 0.0f;
    const float height = tb_gui_dock_tabs_height(group->frame);

    return TB_LITERAL(tb_canvas_rect){group->rect.x + band, group->rect.y + band,
                                      fmaxf(group->rect.width - 2.0f * band, 0.0f),
                                      fminf(height, fmaxf(group->rect.height - 2.0f * band, 0.0f))};
}

/* Where a group's panel is: under its tabs. */
static tb_canvas_rect tb_gui_dock_content(const tb_dock_group *group)
{
    const float band = group->floating ? TB_DOCK_FLOAT_GRIP : 0.0f;
    const tb_canvas_rect strip = tb_gui_dock_strip(group);
    const float top = strip.y + strip.height;

    return TB_LITERAL(tb_canvas_rect){strip.x, top, strip.width,
                                      fmaxf(group->rect.y + group->rect.height - band - top, 0.0f)};
}

static float tb_gui_dock_close_side(tb_widget frame)
{
    return tb_gui_line_height(frame) * TB_DOCK_CLOSE_SIZE;
}

/* A tab's width as it wants it: its text, its padding, and its close mark. */
static float tb_gui_dock_tab_wants(const tb_gui_dock *dock, const tb_dock_group *group, size_t tab)
{
    const tb_dock_panel *const panel = &dock->panels[group->tabs[tab]];
    const tb_gui_text_block block = {.text = tb_text_from_cstr(panel->title)};
    const tb_gui_edges padding = tb_style_edges(tb_style_in(group->frame, 0), TB_DOCK_TAB_PADDING);
    const float close =
        panel->closable ? TB_DOCK_CLOSE_GAP + tb_gui_dock_close_side(group->frame) : 0.0f;

    return tb_widget_measure_text(group->frame, &block).x + padding.left + padding.right + close;
}

/* A tab's rectangle: the tabs side by side from the strip's left, each as
 * wide as it wants, or all narrowed alike when the strip is too short. */
static tb_canvas_rect tb_gui_dock_tab_rect(const tb_gui_dock *dock, const tb_dock_group *group,
                                           size_t tab)
{
    const tb_canvas_rect strip = tb_gui_dock_strip(group);
    float total = 0.0f;
    float left = 0.0f;

    for (size_t index = 0; index < group->count; index++)
    {
        const float wants = tb_gui_dock_tab_wants(dock, group, index);
        left += index < tab ? wants : 0.0f;
        total += wants;
    }
    const float narrowed = total > strip.width && total > 0.0f ? strip.width / total : 1.0f;
    return TB_LITERAL(tb_canvas_rect){strip.x + left * narrowed, strip.y,
                                      tb_gui_dock_tab_wants(dock, group, tab) * narrowed,
                                      strip.height};
}

/* A tab's close mark, at its right; empty for a tab without one, or one
 * too narrow to hold it. */
static tb_canvas_rect tb_gui_dock_close_rect(const tb_gui_dock *dock, const tb_dock_group *group,
                                             size_t tab)
{
    const tb_canvas_rect rect = tb_gui_dock_tab_rect(dock, group, tab);
    const tb_gui_edges padding = tb_style_edges(tb_style_in(group->frame, 0), TB_DOCK_TAB_PADDING);
    const float side = tb_gui_dock_close_side(group->frame);

    if (!dock->panels[group->tabs[tab]].closable ||
        rect.width < side + padding.left + padding.right)
    {
        return TB_LITERAL(tb_canvas_rect){0};
    }
    return TB_LITERAL(tb_canvas_rect){rect.x + rect.width - padding.right - side,
                                      rect.y + (rect.height - side) * 0.5f, side, side};
}

static size_t tb_gui_dock_tab_at(const tb_gui_dock *dock, const tb_dock_group *group, tb_vec2 point)
{
    for (size_t tab = 0; tab < group->count; tab++)
    {
        if (tb_ui_rect_contains(tb_gui_dock_tab_rect(dock, group, tab), point))
        {
            return tab;
        }
    }
    return SIZE_MAX;
}

/* The tab a point in a strip would put a dropped tab before: the first
 * whose middle is right of it, or the end. */
static size_t tb_gui_dock_tab_before(const tb_gui_dock *dock, const tb_dock_group *group,
                                     tb_vec2 point)
{
    for (size_t tab = 0; tab < group->count; tab++)
    {
        const tb_canvas_rect rect = tb_gui_dock_tab_rect(dock, group, tab);
        if (point.x < rect.x + rect.width * 0.5f)
        {
            return tab;
        }
    }
    return group->count;
}

/* ---------------------------------------------------------------------------
 * What is shown, and in what order.
 * ------------------------------------------------------------------------- */

void tb_gui_dock_prune(tb_widget widget, tb_gui_dock *dock)
{
    bool changed = false;

    for (size_t index = 0; index < dock->panel_count;)
    {
        if (tb_widget_alive(dock->panels[index].widget))
        {
            index++;
            continue;
        }
        tb_gui_dock_take(dock, (uint32_t)index, TB_DOCK_NONE);
        tb_gui_dock_panel_drop(dock, (uint32_t)index);
        changed = true;
    }
    if (changed)
    {
        tb_gui_dock_changed(widget, dock);
    }
}

/* Move a group's widgets to the front of the dock's children, behind the
 * overlay: its frame, then its panels. */
static void tb_gui_dock_front(tb_widget widget, const tb_gui_dock *dock, uint32_t group)
{
    const tb_dock_group *const held = &dock->groups[group];
    tb_gui *const gui = widget.gui;

    if (tb_widget_alive(held->frame))
    {
        tb_gui_move_before(gui, held->frame.index, dock->overlay.index);
    }
    for (size_t tab = 0; tab < held->count; tab++)
    {
        const tb_widget panel = dock->panels[held->tabs[tab]].widget;
        if (tb_widget_alive(panel))
        {
            tb_gui_move_before(gui, panel.index, dock->overlay.index);
        }
    }
}

static void tb_gui_dock_front_tree(tb_widget widget, const tb_gui_dock *dock, uint32_t node)
{
    const tb_dock_node *const held = &dock->nodes[node];

    if (held->leaf)
    {
        tb_gui_dock_front(widget, dock, held->group);
        return;
    }
    tb_gui_dock_front_tree(widget, dock, held->first);
    tb_gui_dock_front_tree(widget, dock, held->second);
}

void tb_gui_dock_changed(tb_widget widget, tb_gui_dock *dock)
{
    if (!tb_widget_alive(dock->overlay))
    {
        const tb_widget overlay = tb_widget_create(widget, tb_gui_dock_overlay_class());
        dock->overlay = overlay;
        (void)tb_grid(overlay, NULL);
    }
    /* A group shows the panel of its chosen tab, and hides the others. */
    for (size_t index = 0; index < dock->panel_count; index++)
    {
        const tb_dock_panel *const panel = &dock->panels[index];
        if (!panel->used)
        {
            continue;
        }
        const bool shown =
            panel->group != TB_DOCK_NONE &&
            dock->groups[panel->group].tabs[dock->groups[panel->group].selected] == (uint32_t)index;
        if (tb_widget_visible(panel->widget) != shown)
        {
            tb_widget_set_visible(panel->widget, shown);
        }
    }
    /* Drawn in order: the docked groups, the floating ones from the back,
     * and the overlay over them all. */
    if (dock->root != TB_DOCK_NONE)
    {
        tb_gui_dock_front_tree(widget, dock, dock->root);
    }
    for (size_t index = 0; index < dock->float_count; index++)
    {
        tb_gui_dock_front(widget, dock, dock->floats[index]);
    }
    dock->revision++;
    tb_gui_mark_widget_layout(widget.gui, widget.index);
}

/* The user changed the arrangement: its command is told, and the workspace
 * kept in a file is written. */
static void tb_gui_dock_user_changed(tb_widget widget)
{
    (void)tb_widget_invoke(widget);
    tb_gui_dock *const dock = tb_gui_dock_of(widget);
    if (dock != NULL)
    {
        tb_gui_dock_keep_write(widget, dock);
    }
}

/* ---------------------------------------------------------------------------
 * Layout: the tree's rectangles, the floating groups', and each child's.
 * ------------------------------------------------------------------------- */

static float tb_gui_dock_sash_width(tb_widget widget)
{
    return tb_style_number(tb_style_in(widget, 0), TB_DOCK_SASH_WIDTH);
}

/* The least a group is: wide enough to hold, and its tabs over a little of
 * its panel. */
static tb_vec2 tb_gui_dock_group_least(const tb_dock_group *group)
{
    const float band = group->floating ? 2.0f * TB_DOCK_FLOAT_GRIP : 0.0f;

    return TB_LITERAL(tb_vec2){TB_DOCK_LEAST_WIDTH + band, tb_gui_dock_tabs_height(group->frame) +
                                                               TB_DOCK_LEAST_CONTENT + band};
}

/* The least room a node fits in. */
static tb_vec2 tb_gui_dock_least(tb_widget widget, const tb_gui_dock *dock, uint32_t node)
{
    const tb_dock_node *const held = &dock->nodes[node];

    if (held->leaf)
    {
        return tb_gui_dock_group_least(&dock->groups[held->group]);
    }
    const tb_vec2 first = tb_gui_dock_least(widget, dock, held->first);
    const tb_vec2 second = tb_gui_dock_least(widget, dock, held->second);
    const float sash = tb_gui_dock_sash_width(widget);
    return held->down ? TB_LITERAL(tb_vec2){fmaxf(first.x, second.x), first.y + sash + second.y}
                      : TB_LITERAL(tb_vec2){first.x + sash + second.x, fmaxf(first.y, second.y)};
}

/* What a split's first node takes of the room along it: its share, kept
 * so that each node has its least, or shared by their leasts when the room
 * is less than both. */
static float tb_gui_dock_first_length(tb_widget widget, const tb_gui_dock *dock, uint32_t node,
                                      float room, float ratio)
{
    const tb_dock_node *const held = &dock->nodes[node];
    const tb_vec2 first = tb_gui_dock_least(widget, dock, held->first);
    const tb_vec2 second = tb_gui_dock_least(widget, dock, held->second);
    const float low = held->down ? first.y : first.x;
    const float other = held->down ? second.y : second.x;

    if (room < low + other)
    {
        return low + other > 0.0f ? room * low / (low + other) : 0.0f;
    }
    return tb_gui_dock_clamp(room * ratio, low, room - other);
}

static void tb_gui_dock_place_node(tb_widget widget, tb_gui_dock *dock, uint32_t node,
                                   tb_canvas_rect rect)
{
    tb_dock_node *const held = &dock->nodes[node];
    const float scale = widget.gui->view.scale;

    held->rect = rect;
    if (held->leaf)
    {
        dock->groups[held->group].rect = rect;
        return;
    }
    const float sash = tb_gui_dock_sash_width(widget);
    const float along = held->down ? rect.height : rect.width;
    const float room = fmaxf(along - sash, 0.0f);
    /* The sash's edges on whole pixels, so that it is as wide wherever it is. */
    const float start = held->down ? rect.y : rect.x;
    const float first =
        tb_ui_snap(scale, start + tb_gui_dock_first_length(widget, dock, node, room, held->ratio)) -
        start;
    const float rest = fmaxf(along - first - sash, 0.0f);
    if (held->down)
    {
        tb_gui_dock_place_node(widget, dock, held->first,
                               TB_LITERAL(tb_canvas_rect){rect.x, rect.y, rect.width, first});
        tb_gui_dock_place_node(
            widget, dock, held->second,
            TB_LITERAL(tb_canvas_rect){rect.x, rect.y + first + sash, rect.width, rest});
        return;
    }
    tb_gui_dock_place_node(widget, dock, held->first,
                           TB_LITERAL(tb_canvas_rect){rect.x, rect.y, first, rect.height});
    tb_gui_dock_place_node(
        widget, dock, held->second,
        TB_LITERAL(tb_canvas_rect){rect.x + first + sash, rect.y, rest, rect.height});
}

/* A split's sash: the gap between its nodes. */
static tb_canvas_rect tb_gui_dock_sash_rect(const tb_gui_dock *dock, uint32_t node)
{
    const tb_dock_node *const held = &dock->nodes[node];
    const tb_canvas_rect first = dock->nodes[held->first].rect;
    const tb_canvas_rect second = dock->nodes[held->second].rect;

    if (held->down)
    {
        const float top = first.y + first.height;
        return TB_LITERAL(tb_canvas_rect){held->rect.x, top, held->rect.width,
                                          fmaxf(second.y - top, 0.0f)};
    }
    const float left = first.x + first.width;
    return TB_LITERAL(tb_canvas_rect){left, held->rect.y, fmaxf(second.x - left, 0.0f),
                                      held->rect.height};
}

/* A floating group's rectangle in the dock: as large as asked, no smaller
 * than it can be used at and no larger than the dock, and inside it. */
static tb_canvas_rect tb_gui_dock_float_fit(const tb_dock_group *group, tb_canvas_rect inner)
{
    const tb_vec2 least = tb_gui_dock_group_least(group);
    const float width = fminf(fmaxf(group->float_rect.width, least.x), fmaxf(inner.width, 0.0f));
    const float height = fminf(fmaxf(group->float_rect.height, least.y), fmaxf(inner.height, 0.0f));

    return TB_LITERAL(tb_canvas_rect){
        inner.x + tb_gui_dock_clamp(group->float_rect.x, 0.0f, inner.width - width),
        inner.y + tb_gui_dock_clamp(group->float_rect.y, 0.0f, inner.height - height), width,
        height};
}

/* Give a child the place it is arranged in. */
static void tb_gui_dock_put(tb_widget child, tb_canvas_rect rect)
{
    tb_gui_node *const node = tb_gui_node_of(child);

    if (node != NULL)
    {
        node->placed = true;
        node->place = rect;
    }
}

static void tb_gui_dock_arrange(tb_widget widget, void *data, tb_canvas_rect rect)
{
    tb_gui_dock *const dock = (tb_gui_dock *)data;

    tb_gui_dock_prune(widget, dock);
    dock->inner = rect;
    if (dock->root != TB_DOCK_NONE)
    {
        tb_gui_dock_place_node(widget, dock, dock->root, rect);
    }
    for (size_t index = 0; index < dock->float_count; index++)
    {
        tb_dock_group *const group = &dock->groups[dock->floats[index]];
        group->rect = tb_gui_dock_float_fit(group, rect);
    }
    for (size_t index = 0; index < dock->group_count; index++)
    {
        const tb_dock_group *const group = &dock->groups[index];
        if (!group->used)
        {
            continue;
        }
        const tb_canvas_rect content = tb_gui_dock_content(group);
        tb_gui_dock_put(group->frame, group->rect);
        for (size_t tab = 0; tab < group->count; tab++)
        {
            tb_gui_dock_put(dock->panels[group->tabs[tab]].widget, content);
        }
    }
    tb_gui_dock_put(dock->overlay, rect);
}

static tb_vec2 tb_gui_dock_measure(tb_widget widget, const void *data)
{
    const tb_gui_dock *const dock = (const tb_gui_dock *)data;
    const tb_vec2 least = dock->root != TB_DOCK_NONE ? tb_gui_dock_least(widget, dock, dock->root)
                                                     : TB_LITERAL(tb_vec2){0};

    return TB_LITERAL(tb_vec2){dock->width > 0.0f ? dock->width : least.x,
                               dock->height > 0.0f ? dock->height : least.y};
}

/* Its panels are placed by its tree, in the room it is given: its natural
 * size is what it measures, and no panel's. */
static tb_gui_viewport tb_gui_dock_viewport(tb_widget widget, void *data, tb_canvas_rect inner)
{
    (void)widget;
    (void)data;
    return TB_LITERAL(tb_gui_viewport){.clip = inner, .content = {inner.width, inner.height}};
}

/* ---------------------------------------------------------------------------
 * What the mouse is over.
 * ------------------------------------------------------------------------- */

/* The group at a point: the floating ones from the front, then the docked;
 * never `skip`, which is being dragged and so under the mouse. */
static uint32_t tb_gui_dock_group_at(const tb_gui_dock *dock, tb_vec2 point, uint32_t skip)
{
    for (size_t index = dock->float_count; index > 0; index--)
    {
        const uint32_t group = dock->floats[index - 1];
        if (group != skip && tb_ui_rect_contains(dock->groups[group].rect, point))
        {
            return group;
        }
    }
    for (size_t index = 0; index < dock->group_count; index++)
    {
        const tb_dock_group *const group = &dock->groups[index];
        if (group->used && !group->floating && (uint32_t)index != skip &&
            tb_ui_rect_contains(group->rect, point))
        {
            return (uint32_t)index;
        }
    }
    return TB_DOCK_NONE;
}

/* The split whose sash is at a point. */
static uint32_t tb_gui_dock_sash_at(const tb_gui_dock *dock, tb_vec2 point)
{
    for (size_t index = 0; index < dock->node_count; index++)
    {
        const tb_dock_node *const node = &dock->nodes[index];
        if (node->used && !node->leaf &&
            tb_ui_rect_contains(tb_gui_dock_sash_rect(dock, (uint32_t)index), point))
        {
            return (uint32_t)index;
        }
    }
    return TB_DOCK_NONE;
}

/* A mark of a rectangle: at its middle for tabs, beside the middle for a
 * side. */
static tb_canvas_rect tb_gui_dock_mark(tb_canvas_rect rect, tb_dock_side side)
{
    const float step = TB_DOCK_MARK + TB_DOCK_MARK_GAP;
    tb_canvas_rect mark = {rect.x + (rect.width - TB_DOCK_MARK) * 0.5f,
                           rect.y + (rect.height - TB_DOCK_MARK) * 0.5f, TB_DOCK_MARK,
                           TB_DOCK_MARK};

    switch (side)
    {
    case TB_DOCK_LEFT:
        mark.x -= step;
        break;
    case TB_DOCK_RIGHT:
        mark.x += step;
        break;
    case TB_DOCK_TOP:
        mark.y -= step;
        break;
    case TB_DOCK_BOTTOM:
        mark.y += step;
        break;
    case TB_DOCK_TAB:
    case TB_DOCK_FLOAT:
        break;
    }
    return mark;
}

/* A mark of the dock's own: at the middle of an edge, inside it. */
static tb_canvas_rect tb_gui_dock_edge_mark(tb_canvas_rect inner, tb_dock_side side)
{
    tb_canvas_rect mark = {inner.x + (inner.width - TB_DOCK_MARK) * 0.5f,
                           inner.y + (inner.height - TB_DOCK_MARK) * 0.5f, TB_DOCK_MARK,
                           TB_DOCK_MARK};

    switch (side)
    {
    case TB_DOCK_LEFT:
        mark.x = inner.x + TB_DOCK_MARK_INSET;
        break;
    case TB_DOCK_RIGHT:
        mark.x = inner.x + inner.width - TB_DOCK_MARK_INSET - TB_DOCK_MARK;
        break;
    case TB_DOCK_TOP:
        mark.y = inner.y + TB_DOCK_MARK_INSET;
        break;
    case TB_DOCK_BOTTOM:
        mark.y = inner.y + inner.height - TB_DOCK_MARK_INSET - TB_DOCK_MARK;
        break;
    case TB_DOCK_TAB:
    case TB_DOCK_FLOAT:
        break;
    }
    return mark;
}

/* The part of a rectangle a panel dropped on a side of it takes. */
static tb_canvas_rect tb_gui_dock_side_rect(tb_canvas_rect rect, tb_dock_side side, float share)
{
    switch (side)
    {
    case TB_DOCK_LEFT:
        return TB_LITERAL(tb_canvas_rect){rect.x, rect.y, rect.width * share, rect.height};
    case TB_DOCK_RIGHT:
        return TB_LITERAL(tb_canvas_rect){rect.x + rect.width * (1.0f - share), rect.y,
                                          rect.width * share, rect.height};
    case TB_DOCK_TOP:
        return TB_LITERAL(tb_canvas_rect){rect.x, rect.y, rect.width, rect.height * share};
    case TB_DOCK_BOTTOM:
        return TB_LITERAL(tb_canvas_rect){rect.x, rect.y + rect.height * (1.0f - share), rect.width,
                                          rect.height * share};
    case TB_DOCK_TAB:
    case TB_DOCK_FLOAT:
        break;
    }
    return rect;
}

static const tb_dock_side tb_gui_dock_sides[] = {TB_DOCK_LEFT, TB_DOCK_RIGHT, TB_DOCK_TOP,
                                                 TB_DOCK_BOTTOM};

/* Whether a drag carries every panel of the group it began on. */
static bool tb_gui_dock_drags_group(const tb_gui_dock *dock)
{
    return dock->drag_panel == TB_DOCK_NONE || dock->groups[dock->drag_group].count == 1;
}

/* The size a panel dragged out of a group floats at: its group's, within
 * what a floating group is given. */
static tb_canvas_rect tb_gui_dock_float_at(const tb_gui_dock *dock, tb_vec2 point)
{
    const tb_canvas_rect from = dock->groups[dock->drag_group].rect;
    const float width = tb_gui_dock_clamp(from.width, TB_DOCK_FLOAT_WIDTH * TB_DOCK_HALF,
                                          TB_DOCK_FLOAT_WIDTH * 2.0f);
    const float height = tb_gui_dock_clamp(from.height, TB_DOCK_FLOAT_HEIGHT * TB_DOCK_HALF,
                                           TB_DOCK_FLOAT_HEIGHT * 2.0f);

    /* Its tabs come under the mouse, where the drag holds it. */
    return TB_LITERAL(tb_canvas_rect){point.x - TB_DOCK_FLOAT_STEP,
                                      point.y - TB_DOCK_FLOAT_GRIP * 2.0f, width, height};
}

/* Where what is dragged would land with the mouse at a point: among the
 * tabs of the strip it is over, on a mark of the dock's or of the group it
 * is over, or floating. A drop that would change nothing is no target. */
static tb_dock_target tb_gui_dock_target_at(tb_gui_dock *dock, tb_vec2 point)
{
    const bool whole = tb_gui_dock_drags_group(dock);
    const uint32_t over =
        tb_gui_dock_group_at(dock, point, dock->drag_moves ? dock->drag_group : TB_DOCK_NONE);
    const bool own = over == dock->drag_group;

    dock->drag_over = over;
    /* The dock's own marks first: they are drawn over what they cover. */
    for (size_t index = 0; index < TB_GUI_COUNT_OF(tb_gui_dock_sides); index++)
    {
        const tb_dock_side side = tb_gui_dock_sides[index];
        if (tb_ui_rect_contains(tb_gui_dock_edge_mark(dock->inner, side), point))
        {
            return TB_LITERAL(tb_dock_target){
                .kind = TB_DOCK_TARGET_EDGE,
                .side = side,
                .preview = tb_gui_dock_side_rect(dock->inner, side, TB_DOCK_EDGE_SHARE)};
        }
    }
    if (over != TB_DOCK_NONE && !(own && whole))
    {
        const tb_dock_group *const group = &dock->groups[over];
        if (tb_ui_rect_contains(tb_gui_dock_strip(group), point))
        {
            return TB_LITERAL(tb_dock_target){.kind = TB_DOCK_TARGET_TAB,
                                              .group = over,
                                              .tab = tb_gui_dock_tab_before(dock, group, point),
                                              .preview = group->rect};
        }
        if (!own && tb_ui_rect_contains(tb_gui_dock_mark(group->rect, TB_DOCK_TAB), point))
        {
            return TB_LITERAL(tb_dock_target){.kind = TB_DOCK_TARGET_TAB,
                                              .group = over,
                                              .tab = group->count,
                                              .preview = group->rect};
        }
        for (size_t index = 0; index < TB_GUI_COUNT_OF(tb_gui_dock_sides) && !group->floating;
             index++)
        {
            const tb_dock_side side = tb_gui_dock_sides[index];
            if (tb_ui_rect_contains(tb_gui_dock_mark(group->rect, side), point))
            {
                return TB_LITERAL(tb_dock_target){
                    .kind = TB_DOCK_TARGET_SPLIT,
                    .group = over,
                    .side = side,
                    .preview = tb_gui_dock_side_rect(group->rect, side, TB_DOCK_HALF)};
            }
        }
    }
    if (dock->drag_moves)
    {
        /* A floating group moved is where it is let go already. */
        return TB_LITERAL(tb_dock_target){.kind = TB_DOCK_TARGET_NONE};
    }
    return TB_LITERAL(tb_dock_target){.kind = TB_DOCK_TARGET_FLOAT,
                                      .preview = tb_gui_dock_float_at(dock, point)};
}

/* ---------------------------------------------------------------------------
 * Changes: a panel moved, a tab chosen, a panel closed and shown.
 * ------------------------------------------------------------------------- */

/* Move a panel to a group's tabs, before tab `at`, and choose it. */
static void tb_gui_dock_move(tb_gui_dock *dock, uint32_t panel, uint32_t group, size_t at)
{
    size_t place = at;

    if (dock->panels[panel].group == group)
    {
        /* Among its own group's tabs: the tabs after it move down as it
         * leaves, and its place with them. */
        const size_t from = tb_gui_dock_tab_of(dock, panel);
        place = at > from ? at - 1 : at;
    }
    tb_gui_dock_take(dock, panel, group);
    tb_gui_dock_group_add(dock, group, panel, place);
    dock->groups[group].selected = tb_gui_dock_tab_of(dock, panel);
}

/* Where a floating group is put when nothing says: a step from the last. */
static tb_canvas_rect tb_gui_dock_float_default(const tb_gui_dock *dock)
{
    const float step = TB_DOCK_FLOAT_STEP * (float)(1 + dock->float_count % 8);

    return TB_LITERAL(tb_canvas_rect){step, step, TB_DOCK_FLOAT_WIDTH, TB_DOCK_FLOAT_HEIGHT};
}

/* A floating rectangle as it is kept: one of no size is the dock's choice. */
static tb_canvas_rect tb_gui_dock_float_chosen(const tb_gui_dock *dock, tb_canvas_rect rect)
{
    const tb_canvas_rect chosen = tb_gui_dock_float_default(dock);

    return TB_LITERAL(tb_canvas_rect){rect.width > 0.0f && rect.height > 0.0f ? rect.x : chosen.x,
                                      rect.width > 0.0f && rect.height > 0.0f ? rect.y : chosen.y,
                                      rect.width > 0.0f ? rect.width : chosen.width,
                                      rect.height > 0.0f ? rect.height : chosen.height};
}

/* Put a panel in a floating group of its own, in front. */
static void tb_gui_dock_float_panel(tb_widget widget, tb_gui_dock *dock, uint32_t panel,
                                    tb_canvas_rect rect)
{
    const uint32_t group = tb_gui_dock_group_new(widget, dock);

    tb_gui_dock_group_float(dock, group, rect);
    tb_gui_dock_move(dock, panel, group, 0);
}

/* Put a panel in a group of its own on a side of a node, or of the dock. */
static void tb_gui_dock_split_panel(tb_widget widget, tb_gui_dock *dock, uint32_t panel,
                                    uint32_t beside, tb_dock_side side, float share)
{
    const uint32_t group = tb_gui_dock_group_new(widget, dock);

    tb_gui_dock_insert(dock, group, beside, side, share);
    tb_gui_dock_move(dock, panel, group, 0);
}

/* Put a panel among the tabs of the docked group with the most room, or in
 * the dock's first group. */
void tb_gui_dock_tab_anywhere(tb_widget widget, tb_gui_dock *dock, uint32_t panel)
{
    const uint32_t largest = tb_gui_dock_largest(dock);

    if (largest == TB_DOCK_NONE)
    {
        tb_gui_dock_split_panel(widget, dock, panel, TB_DOCK_NONE, TB_DOCK_LEFT, TB_DOCK_HALF);
        return;
    }
    if (dock->panels[panel].group != largest)
    {
        tb_gui_dock_move(dock, panel, largest, SIZE_MAX);
    }
    dock->groups[largest].selected = tb_gui_dock_tab_of(dock, panel);
}

/* Choose a tab of a group; whether it was another than the one shown. */
static bool tb_gui_dock_choose(tb_widget widget, tb_gui_dock *dock, uint32_t group, size_t tab)
{
    tb_dock_group *const held = &dock->groups[group];

    if (tab >= held->count || tab == held->selected)
    {
        return false;
    }
    held->selected = tab;
    tb_gui_dock_changed(widget, dock);
    return true;
}

/* Close a panel, remembering where it was. */
static void tb_gui_dock_close_panel(tb_widget widget, tb_gui_dock *dock, uint32_t index)
{
    tb_dock_panel *const panel = &dock->panels[index];

    if (panel->group == TB_DOCK_NONE)
    {
        return;
    }
    const tb_dock_group *const group = &dock->groups[panel->group];
    panel->last_group = panel->group;
    panel->last_serial = group->serial;
    panel->last_tab = tb_gui_dock_tab_of(dock, index);
    panel->last_floating = group->floating;
    panel->last_rect = group->float_rect;
    tb_gui_dock_take(dock, index, TB_DOCK_NONE);
    tb_gui_dock_changed(widget, dock);
}

/* Show a closed panel where it was: in its group, if that group is still
 * there; floating as it was; or among the tabs of the largest group. */
static void tb_gui_dock_show_panel(tb_widget widget, tb_gui_dock *dock, uint32_t index)
{
    const tb_dock_panel panel = dock->panels[index];
    const bool there = panel.last_group != TB_DOCK_NONE && panel.last_group < dock->group_count &&
                       dock->groups[panel.last_group].used &&
                       dock->groups[panel.last_group].serial == panel.last_serial;

    if (panel.group != TB_DOCK_NONE)
    {
        dock->groups[panel.group].selected = tb_gui_dock_tab_of(dock, index);
    }
    else if (there)
    {
        tb_gui_dock_move(dock, index, panel.last_group, panel.last_tab);
    }
    else if (panel.last_floating)
    {
        tb_gui_dock_float_panel(widget, dock, index, panel.last_rect);
    }
    else
    {
        tb_gui_dock_tab_anywhere(widget, dock, index);
    }
    tb_gui_dock_changed(widget, dock);
}

/* Bring a floating group in front of the others. */
static void tb_gui_dock_raise(tb_widget widget, tb_gui_dock *dock, uint32_t group)
{
    if (dock->float_count == 0 || dock->floats[dock->float_count - 1] == group)
    {
        return;
    }
    const tb_canvas_rect rect = dock->groups[group].float_rect;
    tb_gui_dock_detach(dock, group);
    tb_gui_dock_group_float(dock, group, rect);
    tb_gui_dock_changed(widget, dock);
}

/* ---------------------------------------------------------------------------
 * A drag: begun on a group's tabs, moved, dropped, or given up.
 * ------------------------------------------------------------------------- */

/* A floating group's rectangle as it is arranged, from the dock's top
 * left: what a move or a resize starts from, so that a group the dock kept
 * inside it moves from where it is seen. */
static tb_canvas_rect tb_gui_dock_float_seen(const tb_gui_dock *dock, uint32_t group)
{
    const tb_canvas_rect rect = dock->groups[group].rect;

    return TB_LITERAL(tb_canvas_rect){rect.x - dock->inner.x, rect.y - dock->inner.y, rect.width,
                                      rect.height};
}

static void tb_gui_dock_drag_begin(tb_widget widget, tb_gui_dock *dock, tb_widget frame)
{
    const uint32_t group = dock->press_group;
    const tb_dock_group *const held = &dock->groups[group];
    const uint32_t panel =
        dock->press_tab < held->count ? held->tabs[dock->press_tab] : TB_DOCK_NONE;
    const uint32_t named = panel != TB_DOCK_NONE ? panel : held->tabs[held->selected];
    const tb_gui_drag_desc desc = {.type = TB_DOCK_DRAG_TYPE, .text = dock->panels[named].title};

    if (!tb_widget_drag(frame, &desc))
    {
        return;
    }
    dock->dragging = true;
    dock->drag_group = group;
    dock->drag_panel = panel;
    dock->drag_over = TB_DOCK_NONE;
    dock->target = TB_LITERAL(tb_dock_target) TB_ZERO;
    /* A floating group dragged whole follows the mouse. */
    dock->drag_moves = held->floating && tb_gui_dock_drags_group(dock);
    dock->drag_start = tb_gui_dock_float_seen(dock, group);
    if (dock->drag_moves)
    {
        dock->drag_panel = TB_DOCK_NONE;
    }
    (void)widget;
}

static void tb_gui_dock_drag_move(tb_widget widget, tb_gui_dock *dock, tb_vec2 point)
{
    if (dock->drag_moves)
    {
        tb_dock_group *const group = &dock->groups[dock->drag_group];
        group->float_rect.x = dock->drag_start.x + point.x - dock->press_at.x;
        group->float_rect.y = dock->drag_start.y + point.y - dock->press_at.y;
        group->float_rect.width = dock->drag_start.width;
        group->float_rect.height = dock->drag_start.height;
        tb_gui_mark_widget_layout(widget.gui, widget.index);
    }
    dock->target = tb_gui_dock_target_at(dock, point);
}

/* The panels a drag carries, in the order of their tabs: the caller's to
 * free. */
static uint32_t *tb_gui_dock_carried(const tb_gui_dock *dock, size_t *count)
{
    const tb_dock_group *const group = &dock->groups[dock->drag_group];
    const bool whole = dock->drag_panel == TB_DOCK_NONE;
    uint32_t *const panels =
        (uint32_t *)tb_blocks_alloc(dock->blocks, (whole ? group->count : 1) * sizeof(*panels));

    *count = whole ? group->count : 1;
    for (size_t index = 0; index < *count; index++)
    {
        panels[index] = whole ? group->tabs[index] : dock->drag_panel;
    }
    return panels;
}

/* Drop what is dragged where the drag's target says. */
static void tb_gui_dock_drop(tb_widget widget, tb_gui_dock *dock)
{
    const tb_dock_target target = dock->target;
    size_t count = 0;
    uint32_t *const panels = tb_gui_dock_carried(dock, &count);
    uint32_t group = target.group;
    size_t at = target.tab;

    switch (target.kind)
    {
    case TB_DOCK_TARGET_NONE:
        break;
    case TB_DOCK_TARGET_TAB:
        for (size_t index = 0; index < count; index++)
        {
            /* Each after the last, wherever leaving its own tabs put it. */
            tb_gui_dock_move(dock, panels[index], group, at);
            at = tb_gui_dock_tab_of(dock, panels[index]) + 1;
        }
        dock->groups[group].selected = tb_gui_dock_tab_of(dock, panels[0]);
        break;
    case TB_DOCK_TARGET_SPLIT:
    case TB_DOCK_TARGET_EDGE:
    case TB_DOCK_TARGET_FLOAT:
        group = tb_gui_dock_group_new(widget, dock);
        if (target.kind == TB_DOCK_TARGET_FLOAT)
        {
            tb_gui_dock_group_float(dock, group,
                                    TB_LITERAL(tb_canvas_rect){target.preview.x - dock->inner.x,
                                                               target.preview.y - dock->inner.y,
                                                               target.preview.width,
                                                               target.preview.height});
        }
        else if (target.kind == TB_DOCK_TARGET_SPLIT)
        {
            tb_gui_dock_insert(dock, group, dock->groups[target.group].node, target.side,
                               TB_DOCK_HALF);
        }
        else
        {
            tb_gui_dock_insert(dock, group, dock->root, target.side, TB_DOCK_EDGE_SHARE);
        }
        for (size_t index = 0; index < count; index++)
        {
            tb_gui_dock_move(dock, panels[index], group, SIZE_MAX);
        }
        dock->groups[group].selected = 0;
        break;
    }
    tb_blocks_free(dock->blocks, panels);
    tb_gui_dock_changed(widget, dock);
}

/* The drag is over: dropped, or given up, which puts a floating group
 * moved back where it was. */
static void tb_gui_dock_drag_end(tb_widget widget, tb_gui_dock *dock, bool dropped)
{
    if (!dock->dragging)
    {
        return;
    }
    dock->dragging = false;
    dock->press_group = TB_DOCK_NONE;
    if (dropped)
    {
        tb_gui_dock_drop(widget, dock);
        dock->drag_group = TB_DOCK_NONE;
        dock->drag_panel = TB_DOCK_NONE;
        /* The GUI's drag ends with it, and its source is told nothing more. */
        tb_gui_cancel_drag(widget.gui);
        tb_gui_dock_user_changed(widget);
        return;
    }
    if (dock->drag_moves && dock->drag_group != TB_DOCK_NONE && dock->groups[dock->drag_group].used)
    {
        dock->groups[dock->drag_group].float_rect = dock->drag_start;
    }
    dock->drag_group = TB_DOCK_NONE;
    dock->drag_panel = TB_DOCK_NONE;
    tb_gui_mark_widget_layout(widget.gui, widget.index);
}

/* ---------------------------------------------------------------------------
 * A floating group resized by its band.
 * ------------------------------------------------------------------------- */

/* The edges of a floating group's band a point is on, as sticky bits. */
static uint32_t tb_gui_dock_band_at(const tb_dock_group *group, tb_vec2 point)
{
    const tb_canvas_rect rect = group->rect;
    /* A corner reaches a little along each edge. */
    const float corner = TB_DOCK_FLOAT_GRIP * 3.0f;
    uint32_t edges = 0;

    if (!group->floating || !tb_ui_rect_contains(rect, point) ||
        tb_ui_rect_contains(tb_ui_rect_inset(rect, TB_DOCK_FLOAT_GRIP, TB_DOCK_FLOAT_GRIP), point))
    {
        return 0;
    }
    edges |= point.x < rect.x + corner ? (uint32_t)TB_STICKY_W : 0u;
    edges |= point.x >= rect.x + rect.width - corner ? (uint32_t)TB_STICKY_E : 0u;
    edges |= point.y < rect.y + corner ? (uint32_t)TB_STICKY_N : 0u;
    edges |= point.y >= rect.y + rect.height - corner ? (uint32_t)TB_STICKY_S : 0u;
    /* Along an edge, away from its corners: that edge alone. */
    if (point.x < rect.x + TB_DOCK_FLOAT_GRIP ||
        point.x >= rect.x + rect.width - TB_DOCK_FLOAT_GRIP)
    {
        edges &= (edges & (uint32_t)TB_STICKY_NS) != 0 && (edges & (uint32_t)TB_STICKY_EW) != 0
                     ? (uint32_t)TB_STICKY_NSEW
                     : (uint32_t)TB_STICKY_EW;
    }
    else
    {
        edges &= (edges & (uint32_t)TB_STICKY_NS) != 0 && (edges & (uint32_t)TB_STICKY_EW) != 0
                     ? (uint32_t)TB_STICKY_NSEW
                     : (uint32_t)TB_STICKY_NS;
    }
    return edges;
}

static tb_cursor tb_gui_dock_band_cursor(uint32_t edges)
{
    const bool across = (edges & (uint32_t)TB_STICKY_EW) != 0;
    const bool down = (edges & (uint32_t)TB_STICKY_NS) != 0;
    const bool falling =
        edges == (TB_STICKY_N | TB_STICKY_W) || edges == (TB_STICKY_S | TB_STICKY_E);

    if (across && down)
    {
        return falling ? TB_CURSOR_RESIZE_DIAGONAL_DOWN : TB_CURSOR_RESIZE_DIAGONAL_UP;
    }
    if (across)
    {
        return TB_CURSOR_RESIZE_HORIZONTAL;
    }
    return down ? TB_CURSOR_RESIZE_VERTICAL : TB_CURSOR_COUNT;
}

/* Move the edges held to the mouse; the others stay, and the group is
 * never smaller than it can be used at. */
static void tb_gui_dock_resize(tb_widget widget, tb_gui_dock *dock, tb_vec2 point)
{
    tb_dock_group *const group = &dock->groups[dock->resize_group];
    const tb_vec2 least = tb_gui_dock_group_least(group);
    const tb_canvas_rect start = dock->resize_start;
    const float by_x = point.x - dock->press_at.x;
    const float by_y = point.y - dock->press_at.y;
    tb_canvas_rect rect = start;

    if ((dock->resize_edges & (uint32_t)TB_STICKY_E) != 0)
    {
        rect.width = fmaxf(start.width + by_x, least.x);
    }
    if ((dock->resize_edges & (uint32_t)TB_STICKY_S) != 0)
    {
        rect.height = fmaxf(start.height + by_y, least.y);
    }
    if ((dock->resize_edges & (uint32_t)TB_STICKY_W) != 0)
    {
        rect.width = fmaxf(start.width - fmaxf(by_x, -start.x), least.x);
        rect.x = start.x + start.width - rect.width;
    }
    if ((dock->resize_edges & (uint32_t)TB_STICKY_N) != 0)
    {
        rect.height = fmaxf(start.height - fmaxf(by_y, -start.y), least.y);
        rect.y = start.y + start.height - rect.height;
    }
    group->float_rect = rect;
    dock->revision++;
    tb_gui_mark_widget_layout(widget.gui, widget.index);
}

/* ---------------------------------------------------------------------------
 * A group's frame: its tabs drawn, and the mouse and the keys on them.
 * ------------------------------------------------------------------------- */

/* The dock a frame is of, and its group; false for a frame whose group is
 * gone, which is about to be destroyed. */
static bool tb_gui_dock_frame_group(tb_widget frame, const void *data, tb_widget *widget,
                                    tb_gui_dock **dock, uint32_t *group)
{
    const tb_gui_dock_frame *const held = (const tb_gui_dock_frame *)data;

    *widget = tb_widget_parent(frame);
    *dock = tb_gui_dock_of(*widget);
    *group = held->group;
    return *dock != NULL && held->group < (*dock)->group_count &&
           (*dock)->groups[held->group].used &&
           tb_widget_equal((*dock)->groups[held->group].frame, frame);
}

static void tb_gui_dock_draw_close(tb_gui_paint *paint, tb_canvas_rect mark, bool hot,
                                   const tb_style *style)
{
    const float inset = mark.width * TB_DOCK_CLOSE_CROSS;
    const tb_vec4 color = tb_style_color(style, TB_DOCK_CLOSE_COLOR);

    if (hot)
    {
        tb_gui_paint_fill(paint, mark, mark.width * 0.25f,
                          tb_style_color(style, TB_DOCK_CLOSE_HOT));
    }
    tb_gui_paint_line(
        paint, TB_LITERAL(tb_vec2){mark.x + inset, mark.y + inset},
        TB_LITERAL(tb_vec2){mark.x + mark.width - inset, mark.y + mark.height - inset}, 1.5f,
        color);
    tb_gui_paint_line(paint, TB_LITERAL(tb_vec2){mark.x + mark.width - inset, mark.y + inset},
                      TB_LITERAL(tb_vec2){mark.x + inset, mark.y + mark.height - inset}, 1.5f,
                      color);
}

static void tb_gui_dock_frame_draw(tb_widget frame, const void *data, tb_gui_paint *paint)
{
    const tb_style *const style = tb_style_of(frame);
    tb_widget widget = TB_WIDGET_NONE;
    tb_gui_dock *dock = NULL;
    uint32_t index = 0;

    if (!tb_gui_dock_frame_group(frame, data, &widget, &dock, &index))
    {
        return;
    }
    const tb_dock_group *const group = &dock->groups[index];
    const tb_canvas_rect strip = tb_gui_dock_strip(group);
    const float inset = tb_style_number(style, TB_DOCK_TAB_INSET);
    const float radius = tb_style_number(style, TB_DOCK_TAB_RADIUS);
    const float outline = tb_style_number(style, TB_DOCK_TAB_BORDER_WIDTH);

    if (group->floating)
    {
        tb_gui_paint_fill(paint, group->rect, style->radius,
                          tb_style_color(style, TB_DOCK_FLOAT_BORDER));
    }
    /* The ground behind the panel shown, unless what is under the GUI is
     * to be seen through it. */
    if (group->count == 0 || !dock->panels[group->tabs[group->selected]].see_through)
    {
        tb_gui_paint_box(paint, tb_gui_dock_content(group), style);
    }
    tb_gui_paint_fill(paint, strip, 0.0f, tb_style_color(style, TB_DOCK_TAB_BAR_BACKGROUND));
    for (size_t tab = 0; tab < group->count; tab++)
    {
        const tb_dock_panel *const panel = &dock->panels[group->tabs[tab]];
        const tb_canvas_rect place = tb_gui_dock_tab_rect(dock, group, tab);
        const tb_canvas_rect rect = {place.x + inset, place.y + inset,
                                     fmaxf(place.width - 2.0f * inset, 0.0f),
                                     fmaxf(place.height - 2.0f * inset, 0.0f)};
        const tb_canvas_rect close = tb_gui_dock_close_rect(dock, group, tab);
        const tb_gui_edges padding = tb_style_edges(style, TB_DOCK_TAB_PADDING);
        const bool selected = tab == group->selected;
        const bool hot = tab == group->hot;
        size_t fill = hot ? TB_DOCK_TAB_HOT_BACKGROUND : TB_DOCK_TAB_BACKGROUND;
        const tb_gui_text_block block = {.text = tb_text_from_cstr(panel->title),
                                         .anchor = TB_GUI_ANCHOR_W};
        /* The title, between the tab's padding and its close mark. */
        const float text_right = close.width > 0.0f ? close.x - TB_DOCK_CLOSE_GAP
                                                    : place.x + place.width - padding.right;
        const tb_canvas_rect text = {place.x + padding.left, place.y,
                                     fmaxf(text_right - place.x - padding.left, 0.0f),
                                     place.height};

        if (selected)
        {
            fill = TB_DOCK_TAB_SELECTED_BACKGROUND;
        }
        tb_gui_paint_fill(paint, rect, radius, tb_style_color(style, fill));
        if (outline > 0.0f)
        {
            tb_gui_paint_outline(paint, rect, radius, outline, style->border_color);
        }
        if (selected)
        {
            const float line = tb_style_number(style, TB_DOCK_TAB_LINE_WIDTH);
            tb_gui_paint_fill(paint, TB_LITERAL(tb_canvas_rect){rect.x, rect.y, rect.width, line},
                              0.0f, tb_style_color(style, TB_DOCK_TAB_LINE));
        }
        tb_gui_paint_text(
            paint, &block, text,
            tb_style_color(style, selected ? TB_DOCK_TAB_SELECTED_TEXT : TB_DOCK_TAB_TEXT));
        if (close.width > 0.0f)
        {
            tb_gui_dock_draw_close(paint, close, hot && group->hot_close, style);
        }
    }
}

/* The tab before or after the one shown, around the ends; by the user. */
static void tb_gui_dock_step(tb_widget widget, tb_gui_dock *dock, uint32_t group, bool forward)
{
    const tb_dock_group *const held = &dock->groups[group];
    const size_t next = forward ? (held->selected + 1) % held->count
                                : (held->selected + held->count - 1) % held->count;

    if (tb_gui_dock_choose(widget, dock, group, next))
    {
        tb_gui_dock_user_changed(widget);
    }
}

/* Control with Tab, Page Down or Page Up: around a group's tabs. */
static bool tb_gui_dock_tab_key(const tb_gui_event *event, bool *forward)
{
    const bool control = (event->modifiers & TB_MODIFIER_CONTROL) != 0;
    const bool shift = (event->modifiers & TB_MODIFIER_SHIFT) != 0;

    if (!control || (event->key != TB_KEY_TAB && event->key != TB_KEY_PAGE_DOWN &&
                     event->key != TB_KEY_PAGE_UP))
    {
        return false;
    }
    *forward = event->key == TB_KEY_TAB ? !shift : event->key == TB_KEY_PAGE_DOWN;
    return true;
}

static bool tb_gui_dock_frame_press(tb_widget widget, tb_gui_dock *dock, uint32_t index,
                                    const tb_gui_event *event)
{
    if (event->button != TB_MOUSE_BUTTON_LEFT)
    {
        return true;
    }
    if (dock->groups[index].floating)
    {
        tb_gui_dock_raise(widget, dock, index);
    }
    const tb_dock_group *const group = &dock->groups[index];
    const uint32_t edges = tb_gui_dock_band_at(group, event->position);
    dock->press_at = event->position;
    dock->press_close = false;
    if (edges != 0)
    {
        dock->resize_group = index;
        dock->resize_edges = edges;
        dock->resize_start = tb_gui_dock_float_seen(dock, index);
        return true;
    }
    if (!tb_ui_rect_contains(tb_gui_dock_strip(group), event->position))
    {
        return true;
    }
    const size_t tab = tb_gui_dock_tab_at(dock, group, event->position);
    dock->press_group = index;
    dock->press_tab = tab;
    if (tab == SIZE_MAX)
    {
        return true;
    }
    if (tb_ui_rect_contains(tb_gui_dock_close_rect(dock, group, tab), event->position))
    {
        dock->press_close = true;
        return true;
    }
    if (tb_gui_dock_choose(widget, dock, index, tab))
    {
        tb_gui_dock_user_changed(widget);
    }
    return true;
}

static bool tb_gui_dock_frame_motion(tb_widget widget, tb_gui_dock *dock, uint32_t index,
                                     tb_widget frame, const tb_gui_event *event)
{
    tb_dock_group *const group = &dock->groups[index];
    const float moved =
        hypotf(event->position.x - dock->press_at.x, event->position.y - dock->press_at.y);

    if (dock->resize_group == index)
    {
        tb_gui_dock_resize(widget, dock, event->position);
        return true;
    }
    if (dock->dragging)
    {
        tb_gui_dock_drag_move(widget, dock, event->position);
        return true;
    }
    group->hot = tb_gui_dock_tab_at(dock, group, event->position);
    group->hot_close =
        group->hot != SIZE_MAX &&
        tb_ui_rect_contains(tb_gui_dock_close_rect(dock, group, group->hot), event->position);
    tb_widget_set_cursor(frame,
                         tb_gui_dock_band_cursor(tb_gui_dock_band_at(group, event->position)));
    if (dock->press_group == index && !dock->press_close && moved >= TB_GUI_DRAG_DISTANCE)
    {
        tb_gui_dock_drag_begin(widget, dock, frame);
        if (dock->dragging)
        {
            tb_gui_dock_drag_move(widget, dock, event->position);
        }
        return true;
    }
    return false;
}

static bool tb_gui_dock_frame_release(tb_widget widget, tb_gui_dock *dock, uint32_t index,
                                      const tb_gui_event *event)
{
    if (event->button != TB_MOUSE_BUTTON_LEFT)
    {
        return true;
    }
    if (dock->resize_group == index)
    {
        dock->resize_group = TB_DOCK_NONE;
        tb_gui_dock_user_changed(widget);
        return true;
    }
    if (dock->dragging)
    {
        dock->target = tb_gui_dock_target_at(dock, event->position);
        tb_gui_dock_drag_end(widget, dock, true);
        return true;
    }
    const tb_dock_group *const group = &dock->groups[index];
    const bool closes =
        dock->press_group == index && dock->press_close && dock->press_tab < group->count &&
        tb_ui_rect_contains(tb_gui_dock_close_rect(dock, group, dock->press_tab), event->position);
    dock->press_group = TB_DOCK_NONE;
    dock->press_close = false;
    if (closes)
    {
        tb_gui_dock_close_panel(widget, dock, group->tabs[dock->press_tab]);
        tb_gui_dock_user_changed(widget);
    }
    return true;
}

static bool tb_gui_dock_frame_event(tb_widget frame, void *data, const tb_gui_event *event)
{
    tb_widget widget = TB_WIDGET_NONE;
    tb_gui_dock *dock = NULL;
    uint32_t index = 0;
    bool forward = false;

    if (!tb_gui_dock_frame_group(frame, data, &widget, &dock, &index))
    {
        return false;
    }
    switch (event->kind)
    {
    case TB_GUI_EVENT_PRESS:
        return tb_gui_dock_frame_press(widget, dock, index, event);
    case TB_GUI_EVENT_MOTION:
        return tb_gui_dock_frame_motion(widget, dock, index, frame, event);
    case TB_GUI_EVENT_RELEASE:
        return tb_gui_dock_frame_release(widget, dock, index, event);
    case TB_GUI_EVENT_DRAG_END:
        /* Given up, by Escape or by the GUI: a drop ends it before this. */
        tb_gui_dock_drag_end(widget, dock, false);
        return true;
    case TB_GUI_EVENT_LEAVE:
        dock->groups[index].hot = SIZE_MAX;
        dock->groups[index].hot_close = false;
        if (dock->resize_group != index)
        {
            tb_widget_set_cursor(frame, TB_CURSOR_COUNT);
        }
        return false;
    case TB_GUI_EVENT_KEY:
        if (tb_gui_dock_tab_key(event, &forward))
        {
            tb_gui_dock_step(widget, dock, index, forward);
            return true;
        }
        if (event->key == TB_KEY_LEFT || event->key == TB_KEY_RIGHT)
        {
            tb_gui_dock_step(widget, dock, index, event->key == TB_KEY_RIGHT);
            return true;
        }
        return false;
    case TB_GUI_EVENT_ENTER:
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
    case TB_GUI_EVENT_COUNT:
        break;
    }
    return false;
}

static const tb_widget_class tb_gui_dock_frame_kind = {.name = "dockgroup",
                                                       .data_size = sizeof(tb_gui_dock_frame),
                                                       .flags = TB_WIDGET_CLASS_FOCUSABLE,
                                                       .mouse_filter = TB_GUI_MOUSE_STOP,
                                                       .draw = tb_gui_dock_frame_draw,
                                                       .event = tb_gui_dock_frame_event,
                                                       .style = &tb_gui_dock_group_style};

/* ---------------------------------------------------------------------------
 * The overlay: where a drag would land, drawn over every panel.
 * ------------------------------------------------------------------------- */

/* A mark: a small picture of a rectangle with the side it stands for
 * filled, or all of it for tabs. */
static void tb_gui_dock_draw_mark(tb_gui_paint *paint, tb_canvas_rect mark, tb_dock_side side,
                                  bool hot, const tb_style *style)
{
    const tb_canvas_rect inside = tb_ui_rect_inset(mark, mark.width * 0.2f, mark.height * 0.2f);
    const tb_vec4 color = tb_style_color(style, hot ? TB_DOCK_MARK_HOT : TB_DOCK_MARK_COLOR);

    tb_gui_paint_fill(paint, mark, 6.0f, tb_style_color(style, TB_DOCK_MARK_BACKGROUND));
    tb_gui_paint_outline(paint, inside, 2.0f, 1.0f, color);
    tb_gui_paint_fill(
        paint, tb_gui_dock_side_rect(inside, side, side == TB_DOCK_TAB ? 1.0f : TB_DOCK_HALF), 2.0f,
        color);
}

static void tb_gui_dock_overlay_draw(tb_widget overlay, const void *data, tb_gui_paint *paint)
{
    const tb_widget widget = tb_widget_parent(overlay);
    const tb_gui_dock *const dock = tb_gui_dock_of(widget);

    (void)data;
    if (dock == NULL || !dock->dragging)
    {
        return;
    }
    const tb_style *const style = tb_style_of(widget);
    const tb_dock_target *const target = &dock->target;
    const bool whole = tb_gui_dock_drags_group(dock);
    const bool own = dock->drag_over == dock->drag_group;

    if (target->kind != TB_DOCK_TARGET_NONE)
    {
        tb_gui_paint_fill(paint, target->preview, 4.0f, tb_style_color(style, TB_DOCK_PREVIEW));
        tb_gui_paint_outline(paint, target->preview, 4.0f, 1.0f,
                             tb_style_color(style, TB_DOCK_MARK_HOT));
    }
    for (size_t index = 0; index < TB_GUI_COUNT_OF(tb_gui_dock_sides); index++)
    {
        const tb_dock_side side = tb_gui_dock_sides[index];
        tb_gui_dock_draw_mark(paint, tb_gui_dock_edge_mark(dock->inner, side), side,
                              target->kind == TB_DOCK_TARGET_EDGE && target->side == side, style);
    }
    if (dock->drag_over == TB_DOCK_NONE || (own && whole))
    {
        return;
    }
    const tb_dock_group *const group = &dock->groups[dock->drag_over];
    if (!own)
    {
        tb_gui_dock_draw_mark(paint, tb_gui_dock_mark(group->rect, TB_DOCK_TAB), TB_DOCK_TAB,
                              target->kind == TB_DOCK_TARGET_TAB, style);
    }
    for (size_t index = 0; index < TB_GUI_COUNT_OF(tb_gui_dock_sides) && !group->floating; index++)
    {
        const tb_dock_side side = tb_gui_dock_sides[index];
        tb_gui_dock_draw_mark(paint, tb_gui_dock_mark(group->rect, side), side,
                              target->kind == TB_DOCK_TARGET_SPLIT && target->side == side, style);
    }
}

static const tb_widget_class tb_gui_dock_overlay_kind = {
    .name = "dockoverlay", .mouse_filter = TB_GUI_MOUSE_IGNORE, .draw = tb_gui_dock_overlay_draw};

static const tb_widget_class *tb_gui_dock_frame_class(void)
{
    return &tb_gui_dock_frame_kind;
}

static const tb_widget_class *tb_gui_dock_overlay_class(void)
{
    return &tb_gui_dock_overlay_kind;
}

/* ---------------------------------------------------------------------------
 * The dock itself: its sashes, and the keys its panels pass up.
 * ------------------------------------------------------------------------- */

static void tb_gui_dock_draw(tb_widget widget, const void *data, tb_gui_paint *paint)
{
    const tb_gui_dock *const dock = (const tb_gui_dock *)data;
    const tb_style *const style = tb_style_of(widget);

    /* Its docked groups and its sashes cover it: its own ground is drawn
     * where there are none, and never under a panel that is seen through. */
    if (dock->root == TB_DOCK_NONE)
    {
        tb_gui_paint_fill(paint, tb_gui_paint_rect(paint), style->radius, style->background);
    }
    for (size_t index = 0; index < dock->node_count; index++)
    {
        const tb_dock_node *const node = &dock->nodes[index];
        if (node->used && !node->leaf)
        {
            const bool lit = dock->sash == (uint32_t)index || dock->hot_sash == (uint32_t)index;
            tb_gui_paint_fill(
                paint, tb_gui_dock_sash_rect(dock, (uint32_t)index), 0.0f,
                tb_style_color(style, lit ? TB_DOCK_SASH_ACTIVE : TB_DOCK_SASH_COLOR));
        }
    }
}

/* Drag a split's sash to a place along it: its first node's share is what
 * that leaves it of the room, each node kept its least. */
static void tb_gui_dock_sash_move(tb_widget widget, tb_gui_dock *dock, uint32_t node, float along)
{
    tb_dock_node *const held = &dock->nodes[node];
    const float sash = tb_gui_dock_sash_width(widget);
    const float room = fmaxf((held->down ? held->rect.height : held->rect.width) - sash, 0.0f);
    const float start = held->down ? held->rect.y : held->rect.x;

    if (!(room > 0.0f))
    {
        return;
    }
    const float first = tb_gui_dock_first_length(widget, dock, node, room, (along - start) / room);
    held->ratio = tb_gui_dock_clamp(first / room, TB_DOCK_LEAST_SHARE, TB_DOCK_MOST_SHARE);
    dock->revision++;
    tb_gui_mark_widget_layout(widget.gui, widget.index);
}

/* The panel a widget is in: the dock's child it is, or is inside. */
static uint32_t tb_gui_dock_panel_of(tb_widget widget, const tb_gui_dock *dock, tb_widget inside)
{
    tb_widget child = inside;

    while (tb_widget_alive(child) && !tb_widget_equal(tb_widget_parent(child), widget))
    {
        child = tb_widget_parent(child);
    }
    for (size_t index = 0; index < dock->panel_count; index++)
    {
        if (dock->panels[index].used && tb_widget_equal(dock->panels[index].widget, child))
        {
            return (uint32_t)index;
        }
    }
    return TB_DOCK_NONE;
}

static bool tb_gui_dock_key(tb_widget widget, tb_gui_dock *dock, const tb_gui_event *event)
{
    bool forward = false;

    if (!tb_gui_dock_tab_key(event, &forward))
    {
        return false;
    }
    const uint32_t panel = tb_gui_dock_panel_of(widget, dock, event->target);
    if (panel == TB_DOCK_NONE || dock->panels[panel].group == TB_DOCK_NONE)
    {
        return false;
    }
    const uint32_t group = dock->panels[panel].group;
    const tb_widget frame = dock->groups[group].frame;
    tb_gui_dock_step(widget, dock, group, forward);
    /* The panel the focus was in is hidden: the focus goes to the tabs. */
    (void)tb_widget_focus(frame);
    return true;
}

static bool tb_gui_dock_event(tb_widget widget, void *data, const tb_gui_event *event)
{
    tb_gui_dock *const dock = (tb_gui_dock *)data;

    switch (event->kind)
    {
    case TB_GUI_EVENT_PRESS: {
        const uint32_t sash = tb_gui_dock_sash_at(dock, event->position);
        if (event->button != TB_MOUSE_BUTTON_LEFT || sash == TB_DOCK_NONE ||
            !tb_widget_equal(event->target, widget))
        {
            return false;
        }
        const tb_canvas_rect rect = tb_gui_dock_sash_rect(dock, sash);
        dock->sash = sash;
        dock->sash_grab =
            dock->nodes[sash].down ? event->position.y - rect.y : event->position.x - rect.x;
        return true;
    }
    case TB_GUI_EVENT_MOTION: {
        if (!tb_widget_equal(event->target, widget))
        {
            return false;
        }
        const uint32_t over =
            dock->sash != TB_DOCK_NONE ? dock->sash : tb_gui_dock_sash_at(dock, event->position);
        dock->hot_sash = over;
        if (over == TB_DOCK_NONE)
        {
            tb_widget_set_cursor(widget, TB_CURSOR_COUNT);
            return false;
        }
        const bool down = dock->nodes[over].down;
        tb_widget_set_cursor(widget,
                             down ? TB_CURSOR_RESIZE_VERTICAL : TB_CURSOR_RESIZE_HORIZONTAL);
        if (dock->sash == TB_DOCK_NONE)
        {
            return false;
        }
        tb_gui_dock_sash_move(widget, dock, dock->sash,
                              (down ? event->position.y : event->position.x) - dock->sash_grab);
        return true;
    }
    case TB_GUI_EVENT_RELEASE:
        if (dock->sash == TB_DOCK_NONE)
        {
            return false;
        }
        dock->sash = TB_DOCK_NONE;
        tb_gui_dock_user_changed(widget);
        return true;
    case TB_GUI_EVENT_LEAVE:
        if (dock->sash == TB_DOCK_NONE)
        {
            dock->hot_sash = TB_DOCK_NONE;
            tb_widget_set_cursor(widget, TB_CURSOR_COUNT);
        }
        return false;
    case TB_GUI_EVENT_KEY:
        return tb_gui_dock_key(widget, dock, event);
    case TB_GUI_EVENT_COMMAND:
        if (dock->command.callback != NULL)
        {
            dock->command.callback(event, dock->command.user);
        }
        return true;
    case TB_GUI_EVENT_ENTER:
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

/* ---------------------------------------------------------------------------
 * Properties, and the kind.
 * ------------------------------------------------------------------------- */

static bool tb_gui_dock_set_width(tb_widget widget, void *data, const tb_gui_value *value)
{
    tb_gui_dock *const dock = (tb_gui_dock *)data;

    (void)widget;
    if (!(value->number >= 0.0f))
    {
        return false;
    }
    dock->width = value->number;
    return true;
}

static bool tb_gui_dock_get_width(tb_widget widget, const void *data, tb_gui_value *value)
{
    const tb_gui_dock *const dock = (const tb_gui_dock *)data;

    (void)widget;
    *value = tb_gui_float(dock->width);
    return true;
}

static bool tb_gui_dock_set_height(tb_widget widget, void *data, const tb_gui_value *value)
{
    tb_gui_dock *const dock = (tb_gui_dock *)data;

    (void)widget;
    if (!(value->number >= 0.0f))
    {
        return false;
    }
    dock->height = value->number;
    return true;
}

static bool tb_gui_dock_get_height(tb_widget widget, const void *data, tb_gui_value *value)
{
    const tb_gui_dock *const dock = (const tb_gui_dock *)data;

    (void)widget;
    *value = tb_gui_float(dock->height);
    return true;
}

static const tb_gui_property tb_gui_dock_properties[] = {
    {.name = "width",
     .type = TB_GUI_TYPE_FLOAT,
     .flags = TB_GUI_PROPERTY_LAYOUT,
     .get = tb_gui_dock_get_width,
     .set = tb_gui_dock_set_width},
    {.name = "height",
     .type = TB_GUI_TYPE_FLOAT,
     .flags = TB_GUI_PROPERTY_LAYOUT,
     .get = tb_gui_dock_get_height,
     .set = tb_gui_dock_set_height},
    {.name = "command", .type = TB_GUI_TYPE_COMMAND, .offset = offsetof(tb_gui_dock, command)},
};

/* What a layout file cannot hold yet (tb_widget_class::unsaved): which of
 * its children are panels, and how they are arranged, which a workspace
 * file holds (tb_dock_save()). */
static const char *tb_gui_dock_unsaved(tb_widget widget, const void *data)
{
    const tb_gui_dock *const dock = (const tb_gui_dock *)data;

    (void)widget;
    for (size_t index = 0; index < dock->panel_count; index++)
    {
        if (dock->panels[index].used)
        {
            return "dock panels";
        }
    }
    return NULL;
}

static const tb_widget_class tb_gui_dock_kind = {.name = "dock",
                                                 .data_size = sizeof(tb_gui_dock),
                                                 .properties = tb_gui_dock_properties,
                                                 .property_count =
                                                     TB_GUI_COUNT_OF(tb_gui_dock_properties),
                                                 .mouse_filter = TB_GUI_MOUSE_STOP,
                                                 .role = TB_GUI_ROLE_DOCK,
                                                 .init = tb_gui_dock_init,
                                                 .destroy = tb_gui_dock_destroy,
                                                 .measure = tb_gui_dock_measure,
                                                 .arrange = tb_gui_dock_arrange,
                                                 .draw = tb_gui_dock_draw,
                                                 .event = tb_gui_dock_event,
                                                 .viewport = tb_gui_dock_viewport,
                                                 .style = &tb_gui_dock_style,
                                                 .unsaved = tb_gui_dock_unsaved};

const tb_widget_class *tb_dock_class(void)
{
    return &tb_gui_dock_kind;
}

void tb_gui_register_dock(tb_gui *gui)
{
    (void)tb_gui_register_class(gui, &tb_gui_dock_kind);
}

/* ---------------------------------------------------------------------------
 * The public functions.
 * ------------------------------------------------------------------------- */

tb_widget tb_dock(tb_widget parent, const tb_dock_desc *desc)
{
    const tb_dock_desc chosen = desc != NULL ? *desc : TB_LITERAL(tb_dock_desc){0};
    const tb_widget widget = tb_widget_create(parent, &tb_gui_dock_kind);
    const tb_gui_value width = tb_gui_float(chosen.width);
    const tb_gui_value height = tb_gui_float(chosen.height);
    const tb_gui_value command = tb_gui_command_of(chosen.command, chosen.user);

    (void)tb_widget_set(widget, "width", &width);
    (void)tb_widget_set(widget, "height", &height);
    (void)tb_widget_set(widget, "command", &command);
    return widget;
}

/* A dock's data, with the panels destroyed since forgotten. */
static tb_gui_dock *tb_gui_dock_pruned(tb_widget widget)
{
    tb_gui_dock *const dock = tb_gui_dock_of(widget);

    if (dock == NULL)
    {
        return NULL;
    }
    tb_gui_dock_prune(widget, dock);
    return dock;
}

/* An id is one line of text, and not empty. */
static bool tb_gui_dock_id_fits(const char *id)
{
    if (id == NULL || id[0] == '\0')
    {
        return false;
    }
    for (size_t index = 0; id[index] != '\0'; index++)
    {
        if ((unsigned char)id[index] < 0x20)
        {
            return false;
        }
    }
    return true;
}

/* Put a panel by another, or by the dock: what tb_dock_place() says. */
static bool tb_gui_dock_put_panel(tb_widget widget, tb_gui_dock *dock, uint32_t panel,
                                  const char *beside, tb_dock_side side, float share,
                                  tb_canvas_rect floating)
{
    const uint32_t other = tb_gui_dock_find_id(dock, beside);
    const bool sideways = side == TB_DOCK_LEFT || side == TB_DOCK_RIGHT || side == TB_DOCK_TOP ||
                          side == TB_DOCK_BOTTOM;
    uint32_t by = TB_DOCK_NONE;
    float taken = beside != NULL ? TB_DOCK_HALF : TB_DOCK_EDGE_SHARE;

    if (!isfinite(share) || share < 0.0f || !tb_gui_dock_rect_finite(floating) ||
        (side != TB_DOCK_TAB && side != TB_DOCK_FLOAT && !sideways))
    {
        return false;
    }
    if (beside != NULL &&
        (other == TB_DOCK_NONE || other == panel || dock->panels[other].group == TB_DOCK_NONE))
    {
        return false;
    }
    if (beside != NULL)
    {
        by = dock->panels[other].group;
    }
    if (sideways && by != TB_DOCK_NONE && dock->groups[by].floating)
    {
        return false;
    }
    if (share > 0.0f)
    {
        taken = tb_gui_dock_clamp(share, TB_DOCK_LEAST_SHARE, TB_DOCK_MOST_SHARE);
    }
    if (side == TB_DOCK_FLOAT)
    {
        tb_gui_dock_float_panel(widget, dock, panel, tb_gui_dock_float_chosen(dock, floating));
    }
    else if (side == TB_DOCK_TAB && by == TB_DOCK_NONE)
    {
        tb_gui_dock_tab_anywhere(widget, dock, panel);
    }
    else if (side == TB_DOCK_TAB)
    {
        if (dock->panels[panel].group != by)
        {
            tb_gui_dock_move(dock, panel, by, SIZE_MAX);
        }
        dock->groups[by].selected = tb_gui_dock_tab_of(dock, panel);
    }
    else
    {
        tb_gui_dock_split_panel(widget, dock, panel,
                                by != TB_DOCK_NONE ? dock->groups[by].node : dock->root, side,
                                taken);
    }
    tb_gui_dock_changed(widget, dock);
    return true;
}

bool tb_dock_add(tb_widget dock, tb_widget panel, const tb_dock_panel_desc *desc)
{
    tb_gui_dock *data = tb_gui_dock_pruned(dock);

    TB_ASSERT(desc != NULL);
    if (data == NULL || !tb_widget_alive(panel) ||
        !tb_widget_equal(tb_widget_parent(panel), dock) || !tb_gui_dock_id_fits(desc->id) ||
        tb_gui_dock_find_id(data, desc->id) != TB_DOCK_NONE ||
        tb_gui_dock_panel_of(dock, data, panel) != TB_DOCK_NONE ||
        tb_widget_class_of(panel) == tb_gui_dock_frame_class() ||
        tb_widget_class_of(panel) == tb_gui_dock_overlay_class())
    {
        return false;
    }
    const uint32_t index = tb_gui_dock_panel_new(data);
    const char *const title = desc->title != NULL ? desc->title : desc->id;
    data->panels[index] =
        TB_LITERAL(tb_dock_panel){.used = true,
                                  .widget = panel,
                                  .id = tb_gui_dock_copy(data->blocks, tb_text_from_cstr(desc->id)),
                                  .title = tb_gui_dock_copy(data->blocks, tb_text_from_cstr(title)),
                                  .closable = desc->closable,
                                  .see_through = desc->see_through,
                                  .group = TB_DOCK_NONE,
                                  .last_group = TB_DOCK_NONE};
    (void)tb_grid(panel, NULL);
    if (!tb_gui_dock_put_panel(dock, data, index, desc->beside, desc->side, desc->share,
                               desc->floating))
    {
        tb_gui_dock_panel_drop(data, index);
        return false;
    }
    return true;
}

bool tb_dock_remove(tb_widget dock, const char *id)
{
    tb_gui_dock *const data = tb_gui_dock_pruned(dock);
    const uint32_t index = data != NULL ? tb_gui_dock_find_id(data, id) : TB_DOCK_NONE;

    if (index == TB_DOCK_NONE)
    {
        return false;
    }
    const tb_widget panel = data->panels[index].widget;
    tb_gui_node *const node = tb_gui_node_of(panel);
    tb_gui_dock_take(data, index, TB_DOCK_NONE);
    tb_gui_dock_panel_drop(data, index);
    /* The dock's no more: it is placed by its cell again, and hidden. */
    if (node != NULL)
    {
        node->placed = false;
    }
    tb_widget_set_visible(panel, false);
    tb_gui_dock_changed(dock, data);
    return true;
}

bool tb_dock_place(tb_widget dock, const char *id, const char *beside, tb_dock_side side,
                   float share)
{
    tb_gui_dock *const data = tb_gui_dock_pruned(dock);
    const uint32_t index = data != NULL ? tb_gui_dock_find_id(data, id) : TB_DOCK_NONE;

    if (index == TB_DOCK_NONE)
    {
        return false;
    }
    return tb_gui_dock_put_panel(dock, data, index, beside, side, share,
                                 TB_LITERAL(tb_canvas_rect){0});
}

bool tb_dock_float(tb_widget dock, const char *id, tb_canvas_rect rect)
{
    tb_gui_dock *const data = tb_gui_dock_pruned(dock);
    const uint32_t index = data != NULL ? tb_gui_dock_find_id(data, id) : TB_DOCK_NONE;

    if (index == TB_DOCK_NONE)
    {
        return false;
    }
    return tb_gui_dock_put_panel(dock, data, index, NULL, TB_DOCK_FLOAT, 0.0f, rect);
}

bool tb_dock_close(tb_widget dock, const char *id)
{
    tb_gui_dock *const data = tb_gui_dock_pruned(dock);
    const uint32_t index = data != NULL ? tb_gui_dock_find_id(data, id) : TB_DOCK_NONE;

    if (index == TB_DOCK_NONE)
    {
        return false;
    }
    tb_gui_dock_close_panel(dock, data, index);
    return true;
}

bool tb_dock_show(tb_widget dock, const char *id)
{
    tb_gui_dock *const data = tb_gui_dock_pruned(dock);
    const uint32_t index = data != NULL ? tb_gui_dock_find_id(data, id) : TB_DOCK_NONE;

    if (index == TB_DOCK_NONE)
    {
        return false;
    }
    tb_gui_dock_show_panel(dock, data, index);
    return true;
}

bool tb_dock_select(tb_widget dock, const char *id)
{
    tb_gui_dock *const data = tb_gui_dock_pruned(dock);
    const uint32_t index = data != NULL ? tb_gui_dock_find_id(data, id) : TB_DOCK_NONE;

    if (index == TB_DOCK_NONE || data->panels[index].group == TB_DOCK_NONE)
    {
        return false;
    }
    (void)tb_gui_dock_choose(dock, data, data->panels[index].group,
                             tb_gui_dock_tab_of(data, index));
    return true;
}

bool tb_dock_set_title(tb_widget dock, const char *id, const char *title)
{
    tb_gui_dock *const data = tb_gui_dock_pruned(dock);
    const uint32_t index = data != NULL ? tb_gui_dock_find_id(data, id) : TB_DOCK_NONE;

    TB_ASSERT(title != NULL);
    if (index == TB_DOCK_NONE)
    {
        return false;
    }
    tb_blocks_free(data->blocks, data->panels[index].title);
    data->panels[index].title = tb_gui_dock_copy(data->blocks, tb_text_from_cstr(title));
    return true;
}

size_t tb_dock_panel_count(tb_widget dock)
{
    const tb_gui_dock *const data = tb_gui_dock_pruned(dock);
    size_t count = 0;

    for (size_t index = 0; data != NULL && index < data->panel_count; index++)
    {
        count += data->panels[index].used ? 1u : 0u;
    }
    return count;
}

static void tb_gui_dock_info(const tb_gui_dock *dock, uint32_t index, tb_dock_panel_info *info)
{
    const tb_dock_panel *const panel = &dock->panels[index];

    *info = TB_LITERAL(tb_dock_panel_info){.id = panel->id,
                                           .title = panel->title,
                                           .widget = panel->widget,
                                           .state = TB_DOCK_PANEL_CLOSED,
                                           .closable = panel->closable,
                                           .see_through = panel->see_through,
                                           .group = SIZE_MAX};
    if (panel->group == TB_DOCK_NONE)
    {
        return;
    }
    const tb_dock_group *const group = &dock->groups[panel->group];
    info->state = group->floating ? TB_DOCK_PANEL_FLOATING : TB_DOCK_PANEL_DOCKED;
    info->group = panel->group;
    info->tab = tb_gui_dock_tab_of(dock, index);
    info->selected = info->tab == group->selected;
    info->rect = group->rect;
    info->tab_rect = tb_gui_dock_tab_rect(dock, group, info->tab);
    info->close_rect = tb_gui_dock_close_rect(dock, group, info->tab);
}

bool tb_dock_panel_at(tb_widget dock, size_t index, tb_dock_panel_info *info)
{
    const tb_gui_dock *const data = tb_gui_dock_pruned(dock);
    size_t place = 0;

    TB_ASSERT(info != NULL);
    *info = TB_LITERAL(tb_dock_panel_info){.group = SIZE_MAX};
    for (size_t slot = 0; data != NULL && slot < data->panel_count; slot++)
    {
        if (!data->panels[slot].used)
        {
            continue;
        }
        if (place == index)
        {
            tb_gui_dock_info(data, (uint32_t)slot, info);
            return true;
        }
        place++;
    }
    return false;
}

bool tb_dock_panel_find(tb_widget dock, const char *id, tb_dock_panel_info *info)
{
    const tb_gui_dock *const data = tb_gui_dock_pruned(dock);
    const uint32_t index = data != NULL ? tb_gui_dock_find_id(data, id) : TB_DOCK_NONE;

    TB_ASSERT(info != NULL);
    *info = TB_LITERAL(tb_dock_panel_info){.group = SIZE_MAX};
    if (index == TB_DOCK_NONE)
    {
        return false;
    }
    tb_gui_dock_info(data, index, info);
    return true;
}

uint64_t tb_dock_revision(tb_widget dock)
{
    const tb_gui_dock *const data = tb_gui_dock_of(dock);
    return data != NULL ? data->revision : 0;
}
