/* The editor's hierarchy: the level's actors as a tree. The tree shows the
 * level's data, and never the other way about: a rename, a drag to another
 * parent, a delete each change the level through its history, and the tree
 * is then brought into step with the level, an item at a time, so that ten
 * thousand actors cost what changed. */
#include "level_editor_internal.h"

#include <string.h>

/* Units the tree's own column and its column of kinds are wide. */
#define HIERARCHY_NAME_WIDTH 138.0f
#define HIERARCHY_KIND_WIDTH 80.0f

/* What a walk of the level's hierarchy reads: each actor's first child and
 * next sibling, and whether a search shows it. */
typedef struct hierarchy_walk
{
    level_editor *editor;
    size_t *first;
    size_t *next;
    uint8_t *visible; /* NULL when every actor is shown */
} hierarchy_walk;

/* ---------------------------------------------------------------------------
 * The tree's items and the level's actors.
 * ------------------------------------------------------------------------- */

/* An actor's item in the tree; the root when it has none. */
static tb_tree_item hierarchy_item(const level_editor *editor, uint32_t id)
{
    const tb_tree_item item = (size_t)id < editor->item_capacity ? editor->item_of[id] : 0;

    return item != TB_TREE_ROOT && tb_treeview_exists(editor->widgets.hierarchy, item)
               ? item
               : TB_TREE_ROOT;
}

/* An item's actor; 0 for the root. */
static uint32_t hierarchy_actor(const level_editor *editor, tb_tree_item item)
{
    return (size_t)item < editor->actor_capacity ? editor->actor_of[item] : 0;
}

/* Remember that an actor has an item. */
static void hierarchy_pair(level_editor *editor, uint32_t id, tb_tree_item item)
{
    if ((size_t)id >= editor->item_capacity)
    {
        const size_t grown = ((size_t)id + 1u) * 2u;
        editor->item_of = tb_realloc_array(editor->item_of, grown, sizeof(*editor->item_of));
        editor->listed_hidden = tb_realloc(editor->listed_hidden, grown);
        memset(editor->item_of + editor->item_capacity, 0,
               (grown - editor->item_capacity) * sizeof(*editor->item_of));
        memset(editor->listed_hidden + editor->item_capacity, 0, grown - editor->item_capacity);
        editor->item_capacity = grown;
    }
    if ((size_t)item >= editor->actor_capacity)
    {
        const size_t grown = ((size_t)item + 1u) * 2u;
        editor->actor_of = tb_realloc_array(editor->actor_of, grown, sizeof(*editor->actor_of));
        memset(editor->actor_of + editor->actor_capacity, 0,
               (grown - editor->actor_capacity) * sizeof(*editor->actor_of));
        editor->actor_capacity = grown;
    }
    editor->item_of[id] = item;
    editor->actor_of[item] = id;
}

static void hierarchy_list(level_editor *editor, uint32_t id)
{
    if (editor->listed_count == editor->listed_capacity)
    {
        editor->listed_capacity = editor->listed_capacity == 0 ? 64u : editor->listed_capacity * 2;
        editor->listed =
            tb_realloc_array(editor->listed, editor->listed_capacity, sizeof(*editor->listed));
    }
    editor->listed[editor->listed_count] = id;
    editor->listed_count++;
}

/* ---------------------------------------------------------------------------
 * Bringing the tree into step with the level.
 * ------------------------------------------------------------------------- */

/* Whether a name holds the text searched for, whatever the case. */
static bool hierarchy_matches(const char *name, tb_text search)
{
    const size_t length = tb_str_length(name);

    for (size_t at = 0; at + search.length <= length; at++)
    {
        size_t same = 0;
        while (same < search.length)
        {
            const char a = name[at + same];
            const char b = search.bytes[same];
            const char lower_a = a >= 'A' && a <= 'Z' ? (char)(a - 'A' + 'a') : a;
            const char lower_b = b >= 'A' && b <= 'Z' ? (char)(b - 'A' + 'a') : b;
            if (lower_a != lower_b)
            {
                break;
            }
            same++;
        }
        if (same == search.length)
        {
            return true;
        }
    }
    return false;
}

/* Which actors a search shows: those whose names hold it, and every actor
 * they are in, so that each is seen where it is. */
static uint8_t *hierarchy_search(const level_editor *editor, tb_text search)
{
    const level_world *const world = &editor->world;
    uint8_t *const visible = tb_calloc(world->actor_count + 1u, sizeof(*visible));

    for (size_t index = 0; index < world->actor_count; index++)
    {
        if (!hierarchy_matches(world->actors[index].name, search))
        {
            continue;
        }
        /* Up to the first ancestor already shown. */
        size_t at = index;
        while (at != SIZE_MAX && visible[at] == 0)
        {
            visible[at] = 1;
            at = level_index_of(world, world->actors[at].parent);
        }
    }
    return visible;
}

/* Make the children of an item those of its actor, in the level's order:
 * an actor without an item is given one, one elsewhere in the tree is
 * moved here, and each shows its actor's name. */
static void hierarchy_place(const hierarchy_walk *walk, size_t parent, tb_tree_item parent_item,
                            size_t depth)
{
    level_editor *const editor = walk->editor;
    const level_world *const world = &editor->world;
    const tb_widget tree = editor->widgets.hierarchy;
    tb_tree_item cursor = tb_treeview_first_child(tree, parent_item);
    size_t position = 0;

    for (size_t child = walk->first[parent]; child != SIZE_MAX; child = walk->next[child])
    {
        const level_actor *const actor = &world->actors[child];
        tb_tree_item item = hierarchy_item(editor, actor->id);
        if (walk->visible != NULL && walk->visible[child] == 0)
        {
            continue;
        }
        if (item == TB_TREE_ROOT)
        {
            const char *const values[] = {level_kind_name(actor->kind)};
            /* At the end where it can be: that takes no walk along its
             * siblings. The top of the hierarchy opens; a search opens all. */
            item = tb_treeview_insert(
                tree, parent_item, cursor == TB_TREE_ROOT ? SIZE_MAX : position,
                &(tb_tree_item_desc){.text = actor->name,
                                     .values = values,
                                     .value_count = 1,
                                     .open = depth == 0 || walk->visible != NULL});
            hierarchy_pair(editor, actor->id, item);
            editor->listed_hidden[actor->id] = 0;
        }
        else if (item == cursor)
        {
            cursor = tb_treeview_next_sibling(tree, cursor);
        }
        else
        {
            (void)tb_treeview_move(tree, item, parent_item, position);
        }
        if (!tb_text_equal(tb_treeview_text(tree, item), tb_text_from_cstr(actor->name)))
        {
            (void)tb_treeview_set_text(tree, item, actor->name);
        }
        if ((editor->listed_hidden[actor->id] != 0) != actor->hidden)
        {
            const tb_vec4 dim = editor_color(editor, TB_UI_COLOR_TEXT_DIM);
            (void)tb_treeview_set_item_color(tree, item, actor->hidden ? &dim : NULL);
            editor->listed_hidden[actor->id] = actor->hidden ? 1 : 0;
        }
        hierarchy_list(editor, actor->id);
        position++;
        hierarchy_place(walk, child, item, depth + 1u);
    }
}

static void hierarchy_sync(level_editor *editor)
{
    const level_world *const world = &editor->world;
    const tb_widget tree = editor->widgets.hierarchy;
    const tb_text search = tb_var_get_text(editor->search);
    hierarchy_walk walk = {.editor = editor};

    walk.first = tb_malloc((world->actor_count + 1u) * sizeof(*walk.first));
    walk.next = tb_malloc((world->actor_count + 1u) * sizeof(*walk.next));
    level_children(world, walk.first, walk.next);
    walk.visible = search.length > 0 ? hierarchy_search(editor, search) : NULL;
    /* The items of actors that are gone, or that the search hides, go
     * first; an item in one of them went with it. */
    for (size_t index = 0; index < editor->listed_count; index++)
    {
        const uint32_t id = editor->listed[index];
        const size_t at = level_index_of(world, id);
        const tb_tree_item item = hierarchy_item(editor, id);
        if (item != TB_TREE_ROOT && (at == SIZE_MAX || (walk.visible != NULL && walk.visible[at] == 0)))
        {
            (void)tb_treeview_delete(tree, item);
        }
    }
    editor->listed_count = 0;
    hierarchy_place(&walk, world->actor_count, TB_TREE_ROOT, 0);
    tb_free(walk.visible);
    tb_free(walk.next);
    tb_free(walk.first);
    editor->listed_version = world->actors_version;
    editor->searched = search.length > 0;
}

/* Show the editor's selection in the tree. */
static void hierarchy_show_selection(level_editor *editor)
{
    const tb_widget tree = editor->widgets.hierarchy;

    editor->tree_choosing = true;
    tb_treeview_clear_selection(tree);
    for (size_t index = 0; index < editor->selected_count; index++)
    {
        const tb_tree_item item = hierarchy_item(editor, editor->selected[index]);
        if (item != TB_TREE_ROOT)
        {
            (void)tb_treeview_select(tree, item, true);
        }
    }
    const tb_tree_item primary = hierarchy_item(editor, level_editor_primary(editor));
    if (primary != TB_TREE_ROOT)
    {
        (void)tb_treeview_set_focus_item(tree, primary);
        (void)tb_treeview_see(tree, primary);
    }
    editor->tree_choosing = false;
    editor->tree_selection = editor->selection_version;
}

void editor_hierarchy_tick(level_editor *editor)
{
    const bool changed = editor->listed_version != editor->world.actors_version;

    /* Not while a name is being typed in the tree: the item typed in must
     * stay where it is. */
    if (changed && tb_treeview_editing(editor->widgets.hierarchy) == TB_TREE_ROOT)
    {
        hierarchy_sync(editor);
        hierarchy_show_selection(editor);
    }
    else if (editor->tree_selection != editor->selection_version)
    {
        hierarchy_show_selection(editor);
    }
}

void editor_hierarchy_free(level_editor *editor)
{
    tb_free(editor->item_of);
    tb_free(editor->actor_of);
    tb_free(editor->listed);
    tb_free(editor->listed_hidden);
}

/* ---------------------------------------------------------------------------
 * What the user does in the tree.
 * ------------------------------------------------------------------------- */

/* The tree's selection changed: it is the editor's. */
static void hierarchy_on_select(const tb_gui_event *event, void *user)
{
    level_editor *const editor = user;
    const tb_widget tree = editor->widgets.hierarchy;

    (void)event;
    if (editor->tree_choosing)
    {
        return;
    }
    const size_t count = tb_treeview_selection(tree, NULL, 0);
    tb_tree_item *const items = tb_calloc(count + 1u, sizeof(*items));
    uint32_t *const ids = tb_calloc(count + 1u, sizeof(*ids));
    const tb_tree_item focus = tb_treeview_focus_item(tree);
    size_t chosen = 0;
    (void)tb_treeview_selection(tree, items, count);
    /* The item the tree's focus is on is the primary: it is last. */
    for (size_t index = 0; index < count; index++)
    {
        if (items[index] != focus)
        {
            ids[chosen] = hierarchy_actor(editor, items[index]);
            chosen++;
        }
    }
    for (size_t index = 0; index < count; index++)
    {
        if (items[index] == focus)
        {
            ids[chosen] = hierarchy_actor(editor, items[index]);
            chosen++;
        }
    }
    editor_select_many(editor, ids, chosen);
    /* The tree shows it already. */
    editor->tree_selection = editor->selection_version;
    tb_free(ids);
    tb_free(items);
}

/* A name typed in the tree is about to be taken: the actor is renamed, as
 * a step; an empty name is refused. */
static void hierarchy_on_rename(const tb_gui_event *event, void *user)
{
    level_editor *const editor = user;
    const tb_widget tree = editor->widgets.hierarchy;
    const uint32_t id = hierarchy_actor(editor, tb_treeview_editing(tree));
    const char *const name = event->text != NULL ? event->text : "";
    size_t length = tb_str_length(name);

    while (length > 0 && name[length - 1u] == ' ')
    {
        length--;
    }
    if (length == 0 || editor->world.playing)
    {
        tb_gui_refuse_edit(tree);
        return;
    }
    (void)level_edit_rename(&editor->edit, id, name, length);
}

/* How many of a parent's children come before one of them, the actors
 * being moved not counted: where the level puts what the tree showed. */
static size_t hierarchy_place_before(const level_editor *editor, uint32_t parent, uint32_t before,
                                     const uint32_t *moved, size_t moved_count)
{
    const level_world *const world = &editor->world;
    size_t place = 0;

    if (before == 0)
    {
        return SIZE_MAX;
    }
    for (size_t index = 0; index < world->actor_count; index++)
    {
        const level_actor *const actor = &world->actors[index];
        bool moving = false;
        if (actor->id == before)
        {
            return place;
        }
        for (size_t which = 0; which < moved_count && !moving; which++)
        {
            moving = moved[which] == actor->id;
        }
        place += actor->parent == parent && !moving ? 1u : 0u;
    }
    return SIZE_MAX;
}

/* An item dragged is about to be moved: the level is changed instead, as a
 * step, and the tree left as it is until it is brought into step. With
 * the item dragged, every other chosen actor goes too. */
static void hierarchy_on_move(const tb_gui_event *event, void *user)
{
    level_editor *const editor = user;
    const tb_widget tree = editor->widgets.hierarchy;
    tb_tree_move move = {0};

    (void)event;
    if (!tb_treeview_pending_move(tree, &move))
    {
        return;
    }
    tb_treeview_refuse_move(tree);
    const uint32_t dragged = hierarchy_actor(editor, move.item);
    const uint32_t parent = hierarchy_actor(editor, move.parent);
    if (dragged == 0 || editor->world.playing)
    {
        return;
    }
    /* The child of the parent the item would come before, in the tree. */
    tb_tree_item before = tb_treeview_first_child(tree, move.parent);
    for (size_t index = 0; before != TB_TREE_ROOT && index < move.index;)
    {
        index += before != move.item ? 1u : 0u;
        before = tb_treeview_next_sibling(tree, before);
    }
    before = before == move.item ? tb_treeview_next_sibling(tree, before) : before;
    uint32_t *const ids = tb_calloc(editor->selected_count + 1u, sizeof(*ids));
    size_t count = 1;
    ids[0] = dragged;
    if (editor_is_selected(editor, dragged))
    {
        count = editor_selected_tops(editor, ids);
    }
    const size_t place =
        hierarchy_place_before(editor, parent, hierarchy_actor(editor, before), ids, count);
    if (level_edit_reparent(&editor->edit, ids, count, parent, place) == 0)
    {
        level_editor_say(editor, LEVEL_LOG_WARNING, "An actor cannot be put in itself.");
    }
    tb_free(ids);
}

static void hierarchy_on_search(tb_var var, void *user)
{
    level_editor *const editor = user;

    (void)var;
    /* The tree is brought into step at the next update. */
    editor->listed_version = editor->world.actors_version - 1u;
}

/* A press of the right button chooses the row under it, unless it is
 * chosen already, and opens the menu there. */
static void hierarchy_on_press(const tb_gui_event *event, void *user)
{
    level_editor *const editor = user;
    const tb_widget tree = editor->widgets.hierarchy;

    if (event->button != TB_MOUSE_BUTTON_RIGHT)
    {
        return;
    }
    const uint32_t id = hierarchy_actor(editor, tb_treeview_identify_row(tree, event->position.y));
    if (id != 0 && !editor_is_selected(editor, id))
    {
        editor_select_only(editor, id);
    }
    (void)tb_menu_popup(editor->widgets.hierarchy_menu, event->position);
    tb_gui_accept_event(event);
}

static void hierarchy_on_menu_rename(const tb_gui_event *event, void *user)
{
    level_editor *const editor = user;
    const tb_tree_item item = hierarchy_item(editor, level_editor_primary(editor));

    (void)event;
    if (item != TB_TREE_ROOT)
    {
        (void)tb_widget_focus(editor->widgets.hierarchy);
        (void)tb_treeview_edit(editor->widgets.hierarchy, item);
    }
}

static void hierarchy_on_menu_duplicate(const tb_gui_event *event, void *user)
{
    (void)event;
    level_editor_duplicate(user);
}

static void hierarchy_on_menu_delete(const tb_gui_event *event, void *user)
{
    (void)event;
    level_editor_delete(user);
}

static void hierarchy_on_menu_frame(const tb_gui_event *event, void *user)
{
    (void)event;
    editor_frame_selection(user);
}

/* Hide the chosen actors, or show them when the primary one is hidden: a
 * step for each, and one step together. */
static void hierarchy_on_menu_hide(const tb_gui_event *event, void *user)
{
    level_editor *const editor = user;
    level_world *const world = &editor->world;
    const level_actor *const primary = level_find_actor(world, level_editor_primary(editor));

    (void)event;
    if (primary == NULL || world->playing)
    {
        return;
    }
    const bool hidden = !primary->hidden;
    tb_history_begin(editor->edit.history, hidden ? "Hide" : "Show");
    for (size_t index = 0; index < editor->selected_count; index++)
    {
        level_actor *const actor = level_find_actor(world, editor->selected[index]);
        if (actor == NULL || actor->hidden == hidden)
        {
            continue;
        }
        const level_actor before = *actor;
        actor->hidden = hidden;
        world->actors_version++;
        (void)level_edit_changed(&editor->edit, hidden ? "Hide" : "Show", &before);
    }
    tb_history_end(editor->edit.history);
}

static void hierarchy_on_menu_group(const tb_gui_event *event, void *user)
{
    (void)event;
    editor_group(user);
}

tb_widget editor_build_hierarchy(level_editor *editor, tb_widget parent)
{
    const tb_widget page = tb_frame(parent, &(tb_frame_desc){0});
    const tb_widget search = tb_entry(
        page, &(tb_entry_desc){.variable = editor->search, .placeholder = "Search actors", .width = 8});
    const tb_widget tree = tb_treeview(page, &(tb_treeview_desc){.selectmode = TB_LISTBOX_EXTENDED,
                                                                 .heading = "Actor",
                                                                 .tree_width = HIERARCHY_NAME_WIDTH,
                                                                 .height = 6,
                                                                 .command = hierarchy_on_select,
                                                                 .user = editor,
                                                                 .editable = true,
                                                                 .reorderable = true,
                                                                 .edit_command = hierarchy_on_rename,
                                                                 .move_command = hierarchy_on_move});
    const tb_widget menu = tb_menu(tree);
    const struct
    {
        const char *label;
        const char *accelerator;
        tb_gui_callback *command;
    } items[] = {{"&Rename", "F2", hierarchy_on_menu_rename},
                 {"D&uplicate", "Ctrl+D", hierarchy_on_menu_duplicate},
                 {"&Delete", "Del", hierarchy_on_menu_delete},
                 {NULL, NULL, NULL},
                 {"&Group", "Ctrl+G", hierarchy_on_menu_group},
                 {"&Hide or Show", NULL, hierarchy_on_menu_hide},
                 {"&Frame in the Scene", "F", hierarchy_on_menu_frame}};

    editor->widgets.hierarchy = tree;
    editor->widgets.hierarchy_search = search;
    editor->widgets.hierarchy_menu = menu;
    (void)tb_treeview_add_column(
        tree, &(tb_treeview_column_desc){.heading = "Kind", .width = HIERARCHY_KIND_WIDTH});
    for (size_t index = 0; index < EDITOR_COUNT_OF(items); index++)
    {
        (void)tb_menu_add(menu, &(tb_menu_item_desc){.kind = items[index].label != NULL
                                                                 ? TB_MENU_ITEM_COMMAND
                                                                 : TB_MENU_ITEM_SEPARATOR,
                                                     .label = items[index].label,
                                                     .accelerator = items[index].accelerator,
                                                     .command = items[index].command,
                                                     .user = editor});
    }
    (void)tb_grid(search, &(tb_grid_options){.sticky = TB_STICKY_EW,
                                             .padx = {EDITOR_GAP, EDITOR_GAP},
                                             .pady = {EDITOR_GAP, EDITOR_GAP}});
    (void)tb_grid(tree, &(tb_grid_options){.row = 1, .sticky = TB_STICKY_NSEW});
    (void)tb_grid_column_configure(page, 0, &(tb_grid_track){.weight = 1.0f});
    (void)tb_grid_row_configure(page, 1, &(tb_grid_track){.weight = 1.0f});
    (void)tb_bind(tree, TB_GUI_EVENT_PRESS, hierarchy_on_press, editor);
    (void)tb_var_trace(editor->search, hierarchy_on_search, editor);
    return page;
}
