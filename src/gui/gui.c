/* The retained GUI: GUIs, the slots of widgets and their handles, the tree,
 * the kinds registered, the fonts opened for specs, and the update that
 * runs it all. */
#include "gui_internal.h"

#include "badger/assert.h"
#include "badger/font.h"
#include "badger/memory.h"
#include "badger/platform.h"
#include "badger/str.h"

#include <string.h>

/* The arena of a frame's text: a chunk's size. */
#define TB_GUI_ARENA_CHUNK (64u * 1024u)
/* Slots, kinds, and fonts a GUI first holds. */
#define TB_GUI_FIRST_CAPACITY 16u
/* Layouts an update runs at most after its events, while resize callbacks
 * keep changing sizes. */
#define TB_GUI_MOST_SETTLING_PASSES 4

/* A capacity doubled, or a first one. */
static size_t tb_gui_grown(size_t capacity)
{
    return capacity == 0 ? TB_GUI_FIRST_CAPACITY : capacity * 2;
}

/* ---------------------------------------------------------------------------
 * Text a widget owns.
 * ------------------------------------------------------------------------- */

void tb_gui_string_set(const tb_blocks *blocks, tb_gui_string *string, tb_text text)
{
    /* The text may be the string's own: it is copied before that goes. */
    char *const bytes = tb_blocks_copy_text(blocks, text.bytes, text.length);

    tb_blocks_free(blocks, string->bytes);
    string->bytes = bytes;
    string->length = text.length;
}

void tb_gui_string_free(const tb_blocks *blocks, tb_gui_string *string)
{
    tb_blocks_free(blocks, string->bytes);
    *string = TB_LITERAL(tb_gui_string){0};
}

tb_blocks tb_gui_blocks_of(tb_widget widget)
{
    if (widget.gui == NULL)
    {
        return tb_blocks_make(NULL);
    }
    return widget.gui->blocks;
}

tb_text tb_gui_string_text(const tb_gui_string *string)
{
    if (string->bytes == NULL)
    {
        return tb_text_make("", 0);
    }
    return tb_text_make(string->bytes, string->length);
}

/* ---------------------------------------------------------------------------
 * Slots and handles.
 * ------------------------------------------------------------------------- */

tb_gui_node *tb_gui_node_at(tb_gui *gui, uint32_t index)
{
    TB_ASSERT((size_t)index < gui->node_count);
    return &gui->nodes[index];
}

tb_gui_node *tb_gui_node_of(tb_widget widget)
{
    tb_gui_node *node = NULL;

    if (widget.gui == NULL || widget.generation == 0 ||
        (size_t)widget.index >= widget.gui->node_count)
    {
        return NULL;
    }
    node = &widget.gui->nodes[widget.index];
    if (!node->alive || node->generation != widget.generation)
    {
        return NULL;
    }
    return node;
}

tb_widget tb_gui_handle(tb_gui *gui, uint32_t index)
{
    if (index == TB_GUI_NO_NODE)
    {
        return TB_WIDGET_NONE;
    }
    return TB_LITERAL(tb_widget){gui, index, tb_gui_node_at(gui, index)->generation};
}

bool tb_widget_alive(tb_widget widget)
{
    return tb_gui_node_of(widget) != NULL;
}

bool tb_widget_equal(tb_widget a, tb_widget b)
{
    return a.gui == b.gui && a.index == b.index && a.generation == b.generation;
}

bool tb_gui_node_inside(tb_gui *gui, uint32_t index, uint32_t ancestor)
{
    for (uint32_t at = index; at != TB_GUI_NO_NODE; at = tb_gui_node_at(gui, at)->parent)
    {
        if (at == ancestor)
        {
            return true;
        }
    }
    return false;
}

bool tb_gui_node_shown_enabled(tb_gui *gui, uint32_t index)
{
    return tb_gui_node_at(gui, index)->shown && tb_gui_node_enabled(gui, index);
}

bool tb_gui_node_enabled(tb_gui *gui, uint32_t index)
{
    for (uint32_t at = index; at != TB_GUI_NO_NODE; at = tb_gui_node_at(gui, at)->parent)
    {
        if (!tb_gui_node_at(gui, at)->enabled)
        {
            return false;
        }
    }
    return true;
}

void tb_gui_mark_layout(tb_gui *gui)
{
    gui->layout_dirty = true;
    gui->layout_epoch++;
}

void tb_gui_mark_widget_layout(tb_gui *gui, uint32_t index)
{
    gui->layout_dirty = true;
    /* Every ancestor, with no early end at one already marked: a widget out
     * of its parent's grid keeps its mark while its ancestors lose theirs. */
    for (uint32_t at = index; at != TB_GUI_NO_NODE; at = tb_gui_node_at(gui, at)->parent)
    {
        tb_gui_node_at(gui, at)->layout_dirty = true;
    }
}

static uint32_t tb_gui_take_slot(tb_gui *gui)
{
    if (gui->free_count > 0)
    {
        gui->free_count--;
        return gui->free_slots[gui->free_count];
    }
    if (gui->node_count == gui->node_capacity)
    {
        gui->node_capacity = tb_gui_grown(gui->node_capacity);
        gui->nodes = (tb_gui_node *)tb_blocks_realloc_array(
            &gui->blocks, gui->nodes, gui->node_capacity, sizeof(*gui->nodes));
    }
    TB_ASSERT_MSG(gui->node_count < TB_GUI_NO_NODE, "too many widgets");
    gui->nodes[gui->node_count] = TB_LITERAL(tb_gui_node){.generation = 1};
    gui->node_count++;
    return (uint32_t)(gui->node_count - 1);
}

static void tb_gui_push_slot(tb_gui *gui, uint32_t **slots, size_t *count, size_t *capacity,
                             uint32_t slot)
{
    if (*count == *capacity)
    {
        *capacity = tb_gui_grown(*capacity);
        *slots =
            (uint32_t *)tb_blocks_realloc_array(&gui->blocks, *slots, *capacity, sizeof(**slots));
    }
    (*slots)[*count] = slot;
    (*count)++;
}

/* A slot's widget made of a kind, unlinked. */
static void tb_gui_fill_slot(tb_gui *gui, uint32_t index, const tb_widget_class *kind)
{
    tb_gui_node *const node = tb_gui_node_at(gui, index);
    const uint32_t generation = node->generation;

    *node = TB_LITERAL(tb_gui_node){.generation = generation,
                                    .in_use = true,
                                    .alive = true,
                                    .kind = kind,
                                    .parent = TB_GUI_NO_NODE,
                                    .first_child = TB_GUI_NO_NODE,
                                    .last_child = TB_GUI_NO_NODE,
                                    .next = TB_GUI_NO_NODE,
                                    .previous = TB_GUI_NO_NODE,
                                    .visible = true,
                                    .enabled = true,
                                    .cursor = TB_GUI_CURSOR_INHERIT,
                                    .mouse_filter = kind->mouse_filter,
                                    .grid_anchor = TB_GUI_ANCHOR_NW,
                                    .opacity = 1.0f,
                                    .scale = 1.0f};
    if (kind->data_size > 0)
    {
        node->data = tb_blocks_calloc(&gui->blocks, 1, kind->data_size);
    }
    gui->alive_count++;
}

static void tb_gui_link_last(tb_gui *gui, uint32_t parent, uint32_t child)
{
    tb_gui_node *const owner = tb_gui_node_at(gui, parent);
    tb_gui_node *const node = tb_gui_node_at(gui, child);

    node->parent = parent;
    node->previous = owner->last_child;
    node->next = TB_GUI_NO_NODE;
    if (owner->last_child != TB_GUI_NO_NODE)
    {
        tb_gui_node_at(gui, owner->last_child)->next = child;
    }
    else
    {
        owner->first_child = child;
    }
    owner->last_child = child;
}

static void tb_gui_unlink(tb_gui *gui, uint32_t child)
{
    tb_gui_node *const node = tb_gui_node_at(gui, child);
    tb_gui_node *const owner = tb_gui_node_at(gui, node->parent);

    if (node->previous != TB_GUI_NO_NODE)
    {
        tb_gui_node_at(gui, node->previous)->next = node->next;
    }
    else
    {
        owner->first_child = node->next;
    }
    if (node->next != TB_GUI_NO_NODE)
    {
        tb_gui_node_at(gui, node->next)->previous = node->previous;
    }
    else
    {
        owner->last_child = node->previous;
    }
    node->parent = TB_GUI_NO_NODE;
    node->next = TB_GUI_NO_NODE;
    node->previous = TB_GUI_NO_NODE;
}

void tb_gui_move_before(tb_gui *gui, uint32_t child, uint32_t sibling)
{
    tb_gui_node *const anchor = tb_gui_node_at(gui, sibling);
    const uint32_t parent = anchor->parent;
    tb_gui_node *node = NULL;

    TB_ASSERT(child != sibling && tb_gui_node_at(gui, child)->parent == parent);
    tb_gui_unlink(gui, child);
    node = tb_gui_node_at(gui, child);
    node->parent = parent;
    node->next = sibling;
    node->previous = anchor->previous;
    if (anchor->previous != TB_GUI_NO_NODE)
    {
        tb_gui_node_at(gui, anchor->previous)->next = child;
    }
    else
    {
        tb_gui_node_at(gui, parent)->first_child = child;
    }
    anchor->previous = child;
    tb_gui_mark_widget_layout(gui, parent);
}

/* Release the memory of a slot whose widget was destroyed, and free it. */
static void tb_gui_release(tb_gui *gui, uint32_t index)
{
    tb_gui_node *const node = tb_gui_node_at(gui, index);
    const tb_widget_class *const kind = node->kind;
    const tb_widget stale = {gui, index, node->generation};

    if (kind->destroy != NULL)
    {
        kind->destroy(stale, node->data);
    }
    for (size_t property = 0; property < kind->property_count; property++)
    {
        const tb_gui_property *const described = &kind->properties[property];
        if (described->type == TB_GUI_TYPE_TEXT && described->get == NULL && described->set == NULL)
        {
            tb_gui_string_free(&gui->blocks,
                               (tb_gui_string *)((char *)node->data + described->offset));
        }
    }
    tb_blocks_free(&gui->blocks, node->data);
    tb_gui_style_release(gui, index);
    tb_gui_string_free(&gui->blocks, &node->name);
    tb_gui_string_free(&gui->blocks, &node->style);
    tb_gui_string_free(&gui->blocks, &node->accessible_name);
    tb_blocks_free(&gui->blocks, node->bindings);
    tb_gui_axis_free(&gui->blocks, &node->axes[TB_GUI_COLUMNS]);
    tb_gui_axis_free(&gui->blocks, &node->axes[TB_GUI_ROWS]);
    *node = TB_LITERAL(tb_gui_node){.generation = node->generation};
    tb_gui_push_slot(gui, &gui->free_slots, &gui->free_count, &gui->free_capacity, index);
}

/* Mark a widget and its children destroyed, children first: their handles
 * go stale now, and their memory is released now or after the events. */
static void tb_gui_kill(tb_gui *gui, uint32_t index)
{
    uint32_t child = tb_gui_node_at(gui, index)->first_child;

    while (child != TB_GUI_NO_NODE)
    {
        const uint32_t next = tb_gui_node_at(gui, child)->next;
        tb_gui_kill(gui, child);
        child = next;
    }
    tb_gui_node *const node = tb_gui_node_at(gui, index);
    const tb_widget widget = {gui, index, node->generation};
    node->alive = false;
    node->generation = node->generation == UINT32_MAX ? 1u : node->generation + 1u;
    gui->alive_count--;
    tb_gui_transform_forget(gui, index);
    tb_gui_forget_widget(gui, widget);
    if (gui->dispatch_depth > 0)
    {
        tb_gui_push_slot(gui, &gui->deferred, &gui->deferred_count, &gui->deferred_capacity, index);
        return;
    }
    tb_gui_release(gui, index);
}

void tb_gui_flush_deferred(tb_gui *gui)
{
    for (size_t index = 0; index < gui->deferred_count; index++)
    {
        tb_gui_release(gui, gui->deferred[index]);
    }
    gui->deferred_count = 0;
}

/* ---------------------------------------------------------------------------
 * GUIs.
 * ------------------------------------------------------------------------- */

/* The appearance a palette is drawn in: dark when its windows are darker
 * than its text, as the dark appearance of every look is. */
static tb_gui_appearance tb_gui_palette_appearance(const tb_ui_theme *theme)
{
    const tb_vec4 window = theme->colors[TB_UI_COLOR_WINDOW];
    const tb_vec4 text = theme->colors[TB_UI_COLOR_TEXT];
    const float window_brightness = window.x + window.y + window.z;
    const float text_brightness = text.x + text.y + text.z;
    return window_brightness < text_brightness ? TB_GUI_APPEARANCE_DARK : TB_GUI_APPEARANCE_LIGHT;
}

tb_gui *tb_gui_create(const tb_gui_options *options)
{
    static const tb_gui_options defaults = {0};
    const tb_gui_options *const chosen = options != NULL ? options : &defaults;
    const tb_blocks blocks = tb_blocks_make(chosen->allocator);
    tb_gui *const gui = TB_BLOCKS_NEW(&blocks, tb_gui);
    uint32_t root = 0;

    gui->blocks = blocks;
    gui->theme = chosen->theme != NULL ? *chosen->theme : tb_ui_theme_dark();
    gui->appearance = tb_gui_palette_appearance(&gui->theme);
    gui->catalog = chosen->catalog;
    gui->layer = chosen->layer != 0 ? chosen->layer : TB_GUI_DEFAULT_LAYER;
    gui->viewport = TB_LITERAL(tb_viewport){.scale = {1.0f, 1.0f}};
    gui->text_scale = 1.0f;
    gui->zoom = chosen->scale > 0.0f ? chosen->scale : 1.0f;
    gui->cursor = TB_CURSOR_ARROW;
    gui->arena = tb_arena_create(TB_GUI_ARENA_CHUNK);
    gui->measured = (tb_gui_measured *)tb_blocks_calloc(&gui->blocks, TB_GUI_MEASURE_PLACES,
                                                        sizeof(*gui->measured));
    gui->layout_epoch = 1;
    gui->paint.arena = gui->arena;
    gui->paint.blocks = &gui->blocks;
    gui->paint.scale = 1.0f;
    gui->view = tb_gui_compute_view(gui);
    tb_gui_navigation_create(gui);
    tb_gui_register_builtins(gui);
    tb_gui_styles_init(gui, chosen->style_theme);

    root = tb_gui_take_slot(gui);
    TB_ASSERT(root == 0);
    tb_gui_fill_slot(gui, root, tb_frame_class());
    tb_gui_node_at(gui, root)->mouse_filter = TB_GUI_MOUSE_PASS;
    tb_gui_node_at(gui, root)->cursor = TB_CURSOR_ARROW;
    tb_gui_mark_layout(gui);
    return gui;
}

void tb_gui_destroy(tb_gui *gui)
{
    if (gui == NULL)
    {
        return;
    }
    tb_gui_flush_deferred(gui);
    tb_gui_watches_free(gui);
    tb_gui_names_free(gui);
    tb_gui_vars_free(gui);
    tb_ui_clipboard_state_free(&gui->clipboard, &gui->blocks);
    tb_gui_input_free(gui);
    tb_gui_navigation_free(gui);
    for (size_t index = 0; index < gui->node_count; index++)
    {
        if (gui->nodes[index].in_use)
        {
            tb_gui_release(gui, (uint32_t)index);
        }
    }
    tb_gui_styles_free(gui);
    for (size_t index = 0; index < gui->font_count; index++)
    {
        tb_font_close(gui->fonts[index].font);
    }
    tb_blocks_free(&gui->blocks, gui->fonts);
    tb_blocks_free(&gui->blocks, gui->measured);
    tb_gui_animations_free(gui);
    tb_gui_timers_free(gui);
    tb_blocks_free(&gui->blocks, gui->nodes);
    tb_blocks_free(&gui->blocks, gui->free_slots);
    tb_blocks_free(&gui->blocks, gui->deferred);
    tb_blocks_free(&gui->blocks, gui->classes);
    tb_blocks_free(&gui->blocks, gui->resized);
    tb_blocks_free(&gui->blocks, gui->queue);
    tb_blocks_free(&gui->blocks, gui->modals);
    tb_blocks_free(&gui->blocks, gui->popups);
    tb_gui_drag_free(gui);
    tb_gui_looks_free(gui);
    tb_ui_paint_free(&gui->paint);
    tb_arena_destroy(gui->arena);
    /* The GUI is itself a block of its memory: a copy outlives it. */
    const tb_blocks blocks = gui->blocks;
    tb_blocks_free(&blocks, gui);
}

void tb_gui_set_theme(tb_gui *gui, const tb_ui_theme *theme)
{
    TB_ASSERT(gui != NULL);
    TB_ASSERT(theme != NULL);
    /* A palette given is drawn as it is, by the tool theme of it. */
    gui->look = NULL;
    gui->theme = *theme;
    gui->appearance = tb_gui_palette_appearance(theme);
    tb_gui_styles_palette_changed(gui);
}

const tb_ui_theme *tb_gui_theme(const tb_gui *gui)
{
    TB_ASSERT(gui != NULL);
    return &gui->theme;
}

static bool tb_gui_views_equal(tb_gui_view a, tb_gui_view b)
{
    return a.origin.x == b.origin.x && a.origin.y == b.origin.y && a.scale == b.scale &&
           a.size.x == b.size.x && a.size.y == b.size.y && a.target == b.target;
}

/* Work out the view again, and lay out again when it changed. */
static void tb_gui_update_view(tb_gui *gui)
{
    const tb_gui_view view = tb_gui_compute_view(gui);

    if (!tb_gui_views_equal(view, gui->view))
    {
        gui->view = view;
        tb_gui_mark_layout(gui);
    }
}

void tb_gui_set_viewport(tb_gui *gui, const tb_viewport *viewport)
{
    TB_ASSERT(gui != NULL && viewport != NULL);
    TB_ASSERT_MSG(viewport->scale.x > 0.0f && viewport->scale.y > 0.0f, "a viewport of some scale");
    gui->viewport = *viewport;
    tb_gui_update_view(gui);
}

tb_viewport tb_gui_viewport_of(const tb_gui *gui)
{
    TB_ASSERT(gui != NULL);
    return gui->viewport;
}

void tb_gui_resize(tb_gui *gui, uint32_t width, uint32_t height, float display_scale)
{
    const tb_viewport_policy logical = TB_VIEWPORT_POLICY_LOGICAL;

    TB_ASSERT(gui != NULL);
    const tb_viewport viewport = tb_viewport_compute(
        &logical, TB_TEMPORARY(tb_viewport_frame, .width = width, .height = height,
                               .display_scale = display_scale));
    tb_gui_set_viewport(gui, &viewport);
}

void tb_gui_set_scale(tb_gui *gui, float scale)
{
    TB_ASSERT(gui != NULL);
    TB_ASSERT(scale > 0.0f);
    if (gui->zoom != scale)
    {
        gui->zoom = scale;
        tb_gui_update_view(gui);
        gui->reveal_focus_after_scale = true;
    }
}

void tb_gui_set_text_scale(tb_gui *gui, float scale)
{
    TB_ASSERT(gui != NULL);
    TB_ASSERT(scale > 0.0f);
    if (gui->text_scale != scale)
    {
        gui->text_scale = scale;
        gui->reveal_focus_after_scale = true;
        tb_gui_mark_layout(gui);
    }
}

tb_gui_view tb_gui_view_of(const tb_gui *gui)
{
    TB_ASSERT(gui != NULL);
    return gui->view;
}

void tb_gui_update(tb_gui *gui, double delta_seconds)
{
    TB_ASSERT(gui != NULL);
    TB_ASSERT_MSG(gui->dispatch_depth == 0, "a GUI updated from one of its callbacks");
    const uint64_t started = tb_platform_clock_nanoseconds();
    const size_t made = tb_memory_allocations_made();
    gui->time += delta_seconds;
    tb_gui_watches_poll(gui);
    tb_gui_timers_update(gui, delta_seconds);
    tb_gui_animations_update(gui, delta_seconds);
    tb_gui_vars_update(gui);
    if (gui->reveal_focus_after_scale)
    {
        gui->reveal_focus_after_scale = false;
        (void)tb_widget_see(gui->focus);
    }
    tb_gui_layout(gui);
    tb_gui_dispatch_resized(gui);
    tb_gui_input_update(gui);
    tb_gui_process_input(gui);
    tb_gui_vars_update(gui);
    for (int pass = 0; pass < TB_GUI_MOST_SETTLING_PASSES && gui->layout_dirty; pass++)
    {
        tb_gui_layout(gui);
        tb_gui_dispatch_resized(gui);
    }
    tb_gui_refresh_hover(gui);
    tb_gui_finish_input(gui);
    tb_gui_update_tooltips(gui);
    const uint64_t painting = tb_platform_clock_nanoseconds();
    tb_gui_build_commands(gui);
    const uint64_t ended = tb_platform_clock_nanoseconds();
    gui->paint_nanoseconds = ended - painting;
    gui->update_nanoseconds = ended - started;
    gui->update_allocations = tb_memory_allocations_made() - made;
}

tb_widget tb_gui_root(tb_gui *gui)
{
    TB_ASSERT(gui != NULL);
    return TB_LITERAL(tb_widget){gui, 0, gui->nodes[0].generation};
}

void tb_gui_stats_of(const tb_gui *gui, tb_gui_stats *stats)
{
    TB_ASSERT(gui != NULL);
    TB_ASSERT(stats != NULL);
    *stats = TB_LITERAL(tb_gui_stats){
        .widgets = gui->alive_count,
        .layouts = gui->layouts,
        .commands = gui->paint.count,
        .update_nanoseconds = gui->update_nanoseconds,
        .paint_nanoseconds = gui->paint_nanoseconds,
        .allocations = gui->update_allocations,
        .hovered = gui->hovered,
        .pressed = gui->pressed,
        .focus = gui->focus,
        .modal = gui->modal_count > 0 ? gui->modals[gui->modal_count - 1] : TB_WIDGET_NONE,
        .popup = gui->popup_count > 0 ? gui->popups[gui->popup_count - 1].widget : TB_WIDGET_NONE};
}

/* ---------------------------------------------------------------------------
 * Kinds.
 * ------------------------------------------------------------------------- */

bool tb_gui_register_class(tb_gui *gui, const tb_widget_class *kind)
{
    TB_ASSERT(gui != NULL);
    TB_ASSERT(kind != NULL);
    TB_ASSERT(kind->name != NULL);
    if (tb_gui_find_class(gui, kind->name) != NULL)
    {
        return false;
    }
    if (gui->class_count == gui->class_capacity)
    {
        gui->class_capacity = tb_gui_grown(gui->class_capacity);
        gui->classes = (const tb_widget_class **)tb_blocks_realloc_array(
            &gui->blocks, (void *)gui->classes, gui->class_capacity, sizeof(*gui->classes));
    }
    gui->classes[gui->class_count] = kind;
    gui->class_count++;
    return true;
}

const tb_widget_class *tb_gui_find_class(const tb_gui *gui, const char *name)
{
    TB_ASSERT(gui != NULL);
    TB_ASSERT(name != NULL);
    for (size_t index = 0; index < gui->class_count; index++)
    {
        if (tb_str_equal(gui->classes[index]->name, name))
        {
            return gui->classes[index];
        }
    }
    return NULL;
}

size_t tb_gui_class_count(const tb_gui *gui)
{
    TB_ASSERT(gui != NULL);
    return gui->class_count;
}

const tb_widget_class *tb_gui_class_at(const tb_gui *gui, size_t index)
{
    TB_ASSERT(gui != NULL);
    return index < gui->class_count ? gui->classes[index] : NULL;
}

const char *tb_gui_registry_result_name(tb_gui_registry_result result)
{
    switch (result)
    {
    case TB_GUI_REGISTRY_OK:
        return "ok";
    case TB_GUI_REGISTRY_NOT_FOUND:
        return "not found";
    case TB_GUI_REGISTRY_IN_USE:
        return "in use";
    }
    return "unknown result";
}

size_t tb_gui_class_widget_count(const tb_gui *gui, const tb_widget_class *kind)
{
    TB_ASSERT(gui != NULL);
    TB_ASSERT(kind != NULL);
    size_t count = 0;

    /* A slot in use holds a widget alive, or one destroyed whose kind is
     * still to release it. */
    for (size_t index = 0; index < gui->node_count; index++)
    {
        if (gui->nodes[index].in_use && gui->nodes[index].kind == kind)
        {
            count++;
        }
    }
    return count;
}

tb_gui_registry_result tb_gui_unregister_class(tb_gui *gui, const char *name)
{
    TB_ASSERT(gui != NULL);
    TB_ASSERT(name != NULL);
    size_t found = 0;

    while (found < gui->class_count && !tb_str_equal(gui->classes[found]->name, name))
    {
        found++;
    }
    if (found == gui->class_count)
    {
        return TB_GUI_REGISTRY_NOT_FOUND;
    }
    if (tb_gui_class_widget_count(gui, gui->classes[found]) > 0)
    {
        return TB_GUI_REGISTRY_IN_USE;
    }
    /* The others keep the order they were registered in. */
    for (size_t index = found; index + 1 < gui->class_count; index++)
    {
        gui->classes[index] = gui->classes[index + 1];
    }
    gui->class_count--;
    return TB_GUI_REGISTRY_OK;
}

/* ---------------------------------------------------------------------------
 * The tree.
 * ------------------------------------------------------------------------- */

tb_widget tb_widget_create(tb_widget parent, const tb_widget_class *kind)
{
    tb_gui *const gui = parent.gui;
    uint32_t index = 0;
    tb_widget widget = TB_WIDGET_NONE;

    TB_ASSERT(kind != NULL);
    if (tb_gui_node_of(parent) == NULL)
    {
        return TB_WIDGET_NONE;
    }
    index = tb_gui_take_slot(gui);
    tb_gui_fill_slot(gui, index, kind);
    tb_gui_link_last(gui, parent.index, index);
    widget = tb_gui_handle(gui, index);
    if (kind->init != NULL)
    {
        kind->init(widget, tb_gui_node_at(gui, index)->data);
    }
    tb_gui_mark_widget_layout(gui, index);
    return widget;
}

void tb_widget_destroy(tb_widget widget)
{
    tb_gui_node *const node = tb_gui_node_of(widget);
    tb_gui *const gui = widget.gui;

    if (node == NULL)
    {
        return;
    }
    if (node->parent == TB_GUI_NO_NODE)
    {
        while (tb_gui_node_at(gui, widget.index)->first_child != TB_GUI_NO_NODE)
        {
            const uint32_t child = tb_gui_node_at(gui, widget.index)->first_child;
            tb_gui_unlink(gui, child);
            tb_gui_kill(gui, child);
        }
        tb_gui_mark_layout(gui);
        return;
    }
    tb_gui_mark_widget_layout(gui, node->parent);
    tb_gui_unlink(gui, widget.index);
    tb_gui_kill(gui, widget.index);
}

tb_widget tb_widget_parent(tb_widget widget)
{
    const tb_gui_node *const node = tb_gui_node_of(widget);
    return node != NULL ? tb_gui_handle(widget.gui, node->parent) : TB_WIDGET_NONE;
}

tb_widget tb_widget_first_child(tb_widget widget)
{
    const tb_gui_node *const node = tb_gui_node_of(widget);
    return node != NULL ? tb_gui_handle(widget.gui, node->first_child) : TB_WIDGET_NONE;
}

tb_widget tb_widget_next_sibling(tb_widget widget)
{
    const tb_gui_node *const node = tb_gui_node_of(widget);
    return node != NULL ? tb_gui_handle(widget.gui, node->next) : TB_WIDGET_NONE;
}

size_t tb_widget_child_count(tb_widget widget)
{
    const tb_gui_node *const node = tb_gui_node_of(widget);
    size_t count = 0;

    if (node == NULL)
    {
        return 0;
    }
    for (uint32_t child = node->first_child; child != TB_GUI_NO_NODE;
         child = tb_gui_node_at(widget.gui, child)->next)
    {
        count++;
    }
    return count;
}

const tb_widget_class *tb_widget_class_of(tb_widget widget)
{
    const tb_gui_node *const node = tb_gui_node_of(widget);
    return node != NULL ? node->kind : NULL;
}

void *tb_widget_data(tb_widget widget)
{
    tb_gui_node *const node = tb_gui_node_of(widget);
    return node != NULL ? node->data : NULL;
}

tb_canvas_rect tb_widget_rect(tb_widget widget)
{
    const tb_gui_node *const node = tb_gui_node_of(widget);
    return node != NULL && node->shown ? node->rect : TB_LITERAL(tb_canvas_rect){0};
}

tb_vec2 tb_widget_natural_size(tb_widget widget)
{
    const tb_gui_node *const node = tb_gui_node_of(widget);
    return node != NULL ? node->natural : TB_LITERAL(tb_vec2){0};
}

bool tb_widget_request_layout(tb_widget widget)
{
    if (tb_gui_node_of(widget) == NULL)
    {
        return false;
    }
    tb_gui_mark_widget_layout(widget.gui, widget.index);
    return true;
}

uint32_t tb_widget_state(tb_widget widget)
{
    const tb_gui_node *const node = tb_gui_node_of(widget);
    tb_gui *const gui = widget.gui;
    uint32_t state = 0;

    if (node == NULL)
    {
        return 0;
    }
    /* Being shown is not being enabled, as Godot's `visible` and `disabled`
     * are separate: a widget not shown reports its own flags. */
    if (!tb_gui_node_enabled(gui, widget.index))
    {
        return TB_WIDGET_DISABLED;
    }
    if (tb_widget_equal(gui->hovered, widget))
    {
        state |= TB_WIDGET_HOVERED;
    }
    if (tb_widget_equal(gui->pressed, widget))
    {
        state |= TB_WIDGET_PRESSED;
    }
    if (tb_widget_equal(gui->focus, widget))
    {
        state |= TB_WIDGET_FOCUSED;
        state |= gui->focus_visible ? TB_WIDGET_FOCUS_VISIBLE : 0u;
        state |= gui->focus_engaged ? TB_WIDGET_ENGAGED : 0u;
    }
    return state;
}

/* ---------------------------------------------------------------------------
 * Fonts.
 * ------------------------------------------------------------------------- */

static bool tb_gui_same_face(tb_font_spec a, tb_font_spec b)
{
    return a.role == b.role && a.weight == b.weight && a.italic == b.italic;
}

/* The font of a spec from the catalog, opened once; NULL when it has none. */
static const tb_font *tb_gui_catalog_font(tb_gui *gui, tb_font_spec spec)
{
    size_t found = 0;
    tb_font *font = NULL;

    for (size_t index = 0; index < gui->font_count; index++)
    {
        if (tb_gui_same_face(gui->fonts[index].spec, spec))
        {
            return gui->fonts[index].font;
        }
    }
    if (spec.role < TB_FONT_ROLE_COUNT && tb_font_catalog_find_spec(gui->catalog, spec, &found) &&
        !tb_font_catalog_open(gui->catalog, found, &gui->blocks.allocator, &font))
    {
        font = NULL;
    }
    if (gui->font_count == gui->font_capacity)
    {
        gui->font_capacity = tb_gui_grown(gui->font_capacity);
        gui->fonts = (tb_gui_font_entry *)tb_blocks_realloc_array(
            &gui->blocks, gui->fonts, gui->font_capacity, sizeof(*gui->fonts));
    }
    gui->fonts[gui->font_count] = TB_LITERAL(tb_gui_font_entry){.spec = spec, .font = font};
    gui->font_count++;
    return font;
}

tb_gui_resolved_font tb_gui_resolve_font(tb_gui *gui, tb_font_spec base, tb_font_spec spec)
{
    const tb_font_spec face = spec.weight != 0 ? spec : base;
    float size = gui->theme.font_size;
    tb_gui_resolved_font resolved = {0};

    if (spec.size > 0.0f)
    {
        size = spec.size;
    }
    else if (base.size > 0.0f)
    {
        size = base.size;
    }
    resolved = TB_LITERAL(tb_gui_resolved_font){.font = gui->theme.fonts[TB_UI_FONT_REGULAR],
                                                .size = size * gui->text_scale};
    if (face.weight != 0 && gui->catalog != NULL)
    {
        const tb_font *const font = tb_gui_catalog_font(gui, face);
        if (font != NULL)
        {
            resolved.font = font;
        }
    }
    return resolved;
}

void tb_gui_forget_fonts(const tb_gui *gui, tb_renderer *renderer)
{
    TB_ASSERT(gui != NULL);
    TB_ASSERT(renderer != NULL);
    for (size_t index = 0; index < gui->font_count; index++)
    {
        if (gui->fonts[index].font != NULL)
        {
            tb_canvas_forget_font(renderer, gui->fonts[index].font);
        }
    }
}
