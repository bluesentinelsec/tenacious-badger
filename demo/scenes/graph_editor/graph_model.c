/* The graph a node editor edits: see graph_model.h. */
#include "graph_model.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/rng.h"

#include <string.h>

/* How far along each paste of one copy lands from the one before. */
#define GRAPH_PASTE_STEP 24.0f

static const char *const graph_kind_names[GRAPH_KIND_COUNT] = {"Number", "Add", "Multiply",
                                                               "Negate", "Result"};
static const size_t graph_kind_input_counts[GRAPH_KIND_COUNT] = {0, 2, 2, 1, 1};

const char *graph_kind_name(graph_kind kind)
{
    return (int32_t)kind >= 0 && kind < GRAPH_KIND_COUNT ? graph_kind_names[kind] : "";
}

size_t graph_kind_inputs(graph_kind kind)
{
    return (int32_t)kind >= 0 && kind < GRAPH_KIND_COUNT ? graph_kind_input_counts[kind] : 0;
}

bool graph_kind_has_output(graph_kind kind)
{
    return (int32_t)kind >= 0 && kind < GRAPH_RESULT;
}

void graph_init(graph_model *graph)
{
    *graph = TB_LITERAL(graph_model){.next_id = 1};
}

void graph_free(graph_model *graph)
{
    tb_free(graph->nodes);
    tb_free(graph->groups);
    tb_free(graph->slots);
    tb_free(graph->copied);
    *graph = TB_LITERAL(graph_model){0};
}

/* ---------------------------------------------------------------------------
 * Nodes by their ids.
 * ------------------------------------------------------------------------- */

graph_node *graph_find(const graph_model *graph, uint32_t id)
{
    if (id == 0 || id >= graph->slot_capacity || graph->slots[id] == 0)
    {
        return NULL;
    }
    return &graph->nodes[graph->slots[id] - 1];
}

/* Say again where each node is, after nodes moved in their array. */
static void graph_index(graph_model *graph)
{
    if (graph->slot_capacity > 0)
    {
        memset(graph->slots, 0, graph->slot_capacity * sizeof(*graph->slots));
    }
    for (size_t index = 0; index < graph->count; index++)
    {
        graph->slots[graph->nodes[index].id] = (uint32_t)index + 1u;
    }
}

/* Add a node and give it back: borrowed until the next is added. */
static graph_node *graph_add_node(graph_model *graph, graph_kind kind, tb_vec2 position)
{
    const uint32_t id = graph->next_id;

    if (graph->count == graph->capacity)
    {
        graph->capacity = graph->capacity > 0 ? graph->capacity * 2 : 64;
        graph->nodes =
            (graph_node *)tb_realloc_array(graph->nodes, graph->capacity, sizeof(*graph->nodes));
    }
    if ((size_t)id >= graph->slot_capacity)
    {
        const size_t grown = graph->slot_capacity > 0 ? graph->slot_capacity * 2 : 128;

        graph->slots = (uint32_t *)tb_realloc_array(graph->slots, grown, sizeof(*graph->slots));
        memset(graph->slots + graph->slot_capacity, 0,
               (grown - graph->slot_capacity) * sizeof(*graph->slots));
        graph->slot_capacity = grown;
    }
    graph_node *const node = &graph->nodes[graph->count];
    *node = TB_LITERAL(graph_node){.id = id, .kind = kind, .position = position};
    (void)tb_fmt_buffer(node->title, sizeof(node->title), "%s", graph_kind_name(kind));
    graph->count++;
    graph->slots[id] = (uint32_t)graph->count;
    graph->next_id++;
    graph->stale = true;
    return node;
}

uint32_t graph_add(graph_model *graph, graph_kind kind, tb_vec2 position)
{
    return graph_add_node(graph, kind, position)->id;
}

/* ---------------------------------------------------------------------------
 * Where things are.
 * ------------------------------------------------------------------------- */

tb_canvas_rect graph_node_rect(const graph_node *node)
{
    const size_t inputs = graph_kind_inputs(node->kind);
    const float rows = inputs > 1 ? (float)inputs : 1.0f;

    return TB_LITERAL(tb_canvas_rect){node->position.x, node->position.y, GRAPH_NODE_WIDTH,
                                      GRAPH_NODE_HEADING + rows * GRAPH_NODE_ROW + GRAPH_NODE_FOOT};
}

tb_vec2 graph_input_place(const graph_node *node, size_t input)
{
    return TB_LITERAL(tb_vec2){node->position.x, node->position.y + GRAPH_NODE_HEADING +
                                                     GRAPH_NODE_ROW * ((float)input + 0.5f)};
}

tb_vec2 graph_output_place(const graph_node *node)
{
    return TB_LITERAL(tb_vec2){node->position.x + GRAPH_NODE_WIDTH,
                               node->position.y + GRAPH_NODE_HEADING + GRAPH_NODE_ROW * 0.5f};
}

static bool graph_rect_holds(tb_canvas_rect rect, tb_vec2 point)
{
    return point.x >= rect.x && point.x < rect.x + rect.width && point.y >= rect.y &&
           point.y < rect.y + rect.height;
}

static bool graph_rects_touch(tb_canvas_rect a, tb_canvas_rect b)
{
    return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height &&
           b.y < a.y + a.height;
}

static bool graph_near(tb_vec2 a, tb_vec2 b)
{
    const float x = a.x - b.x;
    const float y = a.y - b.y;

    return x * x + y * y <= GRAPH_PORT_REACH * GRAPH_PORT_REACH;
}

uint32_t graph_node_at(const graph_model *graph, tb_vec2 point)
{
    /* The last painted is on top. */
    for (size_t index = graph->count; index > 0; index--)
    {
        if (graph_rect_holds(graph_node_rect(&graph->nodes[index - 1]), point))
        {
            return graph->nodes[index - 1].id;
        }
    }
    return 0;
}

bool graph_input_at(const graph_model *graph, tb_vec2 point, uint32_t *node, size_t *input)
{
    for (size_t index = graph->count; index > 0; index--)
    {
        const graph_node *const one = &graph->nodes[index - 1];
        const size_t inputs = graph_kind_inputs(one->kind);

        for (size_t at = 0; at < inputs; at++)
        {
            if (graph_near(graph_input_place(one, at), point))
            {
                *node = one->id;
                *input = at;
                return true;
            }
        }
    }
    return false;
}

uint32_t graph_output_at(const graph_model *graph, tb_vec2 point)
{
    for (size_t index = graph->count; index > 0; index--)
    {
        const graph_node *const one = &graph->nodes[index - 1];

        if (graph_kind_has_output(one->kind) && graph_near(graph_output_place(one), point))
        {
            return one->id;
        }
    }
    return 0;
}

bool graph_group_rect(const graph_model *graph, uint32_t group, tb_canvas_rect *rect)
{
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
    bool any = false;

    if (group == 0)
    {
        return false;
    }
    for (size_t index = 0; index < graph->count; index++)
    {
        const graph_node *const node = &graph->nodes[index];
        const tb_canvas_rect one = graph_node_rect(node);

        if (node->group != group)
        {
            continue;
        }
        left = !any || one.x < left ? one.x : left;
        top = !any || one.y < top ? one.y : top;
        right = !any || one.x + one.width > right ? one.x + one.width : right;
        bottom = !any || one.y + one.height > bottom ? one.y + one.height : bottom;
        any = true;
    }
    if (!any)
    {
        return false;
    }
    *rect = TB_LITERAL(tb_canvas_rect){
        left - GRAPH_GROUP_MARGIN, top - GRAPH_GROUP_MARGIN - GRAPH_GROUP_HEADING,
        right - left + GRAPH_GROUP_MARGIN * 2.0f,
        bottom - top + GRAPH_GROUP_MARGIN * 2.0f + GRAPH_GROUP_HEADING};
    return true;
}

uint32_t graph_group_at(const graph_model *graph, tb_vec2 point)
{
    for (size_t index = graph->group_count; index > 0; index--)
    {
        tb_canvas_rect rect = {0};

        if (!graph_group_rect(graph, graph->groups[index - 1].id, &rect))
        {
            continue;
        }
        rect.height = GRAPH_GROUP_HEADING;
        if (graph_rect_holds(rect, point))
        {
            return graph->groups[index - 1].id;
        }
    }
    return 0;
}

tb_canvas_rect graph_bounds(const graph_model *graph)
{
    tb_canvas_rect bounds = {0};

    for (size_t index = 0; index < graph->count; index++)
    {
        const tb_canvas_rect one = graph_node_rect(&graph->nodes[index]);
        const float right = bounds.x + bounds.width;
        const float bottom = bounds.y + bounds.height;

        if (index == 0)
        {
            bounds = one;
            continue;
        }
        bounds.x = one.x < bounds.x ? one.x : bounds.x;
        bounds.y = one.y < bounds.y ? one.y : bounds.y;
        bounds.width = (one.x + one.width > right ? one.x + one.width : right) - bounds.x;
        bounds.height = (one.y + one.height > bottom ? one.y + one.height : bottom) - bounds.y;
    }
    return bounds;
}

/* ---------------------------------------------------------------------------
 * Links.
 * ------------------------------------------------------------------------- */

static bool graph_refuse(const char **reason, const char *why)
{
    if (reason != NULL)
    {
        *reason = why;
    }
    return false;
}

/* Whether a node's value comes, by any number of links, from another's:
 * a walk up its inputs, with a list in place of recursion, so that a chain
 * of any length is walked. */
static bool graph_depends(const graph_model *graph, uint32_t node, uint32_t on)
{
    bool found = false;
    size_t waiting = 0;
    uint32_t *const list = (uint32_t *)tb_calloc(graph->count + 1, sizeof(*list));
    bool *const seen = (bool *)tb_calloc(graph->slot_capacity + 1, sizeof(*seen));

    list[waiting] = node;
    waiting++;
    seen[node] = true;
    while (waiting > 0 && !found)
    {
        waiting--;
        const graph_node *const one = graph_find(graph, list[waiting]);

        if (one == NULL)
        {
            continue;
        }
        found = one->id == on;
        for (size_t input = 0; input < GRAPH_MOST_INPUTS; input++)
        {
            const uint32_t source = one->inputs[input];

            if (source != 0 && source < graph->slot_capacity && !seen[source])
            {
                seen[source] = true;
                list[waiting] = source;
                waiting++;
            }
        }
    }
    tb_free(list);
    tb_free(seen);
    return found;
}

bool graph_connect(graph_model *graph, uint32_t from, uint32_t to, size_t input,
                   const char **reason)
{
    const graph_node *const source = graph_find(graph, from);
    graph_node *const target = graph_find(graph, to);

    if (source == NULL || target == NULL)
    {
        return graph_refuse(reason, "That node is gone.");
    }
    if (!graph_kind_has_output(source->kind))
    {
        return graph_refuse(reason, "A result has no output.");
    }
    if (input >= graph_kind_inputs(target->kind))
    {
        return graph_refuse(reason, "That node has no such input.");
    }
    if (graph_depends(graph, from, to))
    {
        return graph_refuse(reason, "That link would make a loop.");
    }
    target->inputs[input] = from;
    graph->stale = true;
    return true;
}

uint32_t graph_disconnect(graph_model *graph, uint32_t to, size_t input)
{
    graph_node *const target = graph_find(graph, to);

    if (target == NULL || input >= GRAPH_MOST_INPUTS)
    {
        return 0;
    }
    const uint32_t was = target->inputs[input];
    target->inputs[input] = 0;
    graph->stale = true;
    return was;
}

size_t graph_link_count(const graph_model *graph)
{
    size_t links = 0;

    for (size_t index = 0; index < graph->count; index++)
    {
        for (size_t input = 0; input < GRAPH_MOST_INPUTS; input++)
        {
            links += graph->nodes[index].inputs[input] != 0 ? 1u : 0u;
        }
    }
    return links;
}

/* ---------------------------------------------------------------------------
 * The selection.
 * ------------------------------------------------------------------------- */

void graph_select(graph_model *graph, uint32_t id, bool selected)
{
    graph_node *const node = graph_find(graph, id);

    if (node != NULL)
    {
        node->selected = selected;
    }
}

void graph_select_all(graph_model *graph, bool selected)
{
    for (size_t index = 0; index < graph->count; index++)
    {
        graph->nodes[index].selected = selected;
    }
}

void graph_select_only(graph_model *graph, uint32_t id)
{
    graph_select_all(graph, false);
    graph_select(graph, id, true);
}

size_t graph_select_in(graph_model *graph, tb_canvas_rect rect, bool add)
{
    size_t selected = 0;

    for (size_t index = 0; index < graph->count; index++)
    {
        graph_node *const node = &graph->nodes[index];
        const bool touched = graph_rects_touch(graph_node_rect(node), rect);

        node->selected = touched || (add && node->selected);
        selected += node->selected ? 1u : 0u;
    }
    return selected;
}

size_t graph_select_group(graph_model *graph, uint32_t group, bool add)
{
    size_t selected = 0;

    for (size_t index = 0; index < graph->count; index++)
    {
        graph_node *const node = &graph->nodes[index];
        const bool member = group != 0 && node->group == group;

        node->selected = member || (add && node->selected);
        selected += node->selected ? 1u : 0u;
    }
    return selected;
}

size_t graph_selected_count(const graph_model *graph)
{
    size_t selected = 0;

    for (size_t index = 0; index < graph->count; index++)
    {
        selected += graph->nodes[index].selected ? 1u : 0u;
    }
    return selected;
}

uint32_t graph_selected_one(const graph_model *graph)
{
    uint32_t one = 0;

    for (size_t index = 0; index < graph->count; index++)
    {
        if (!graph->nodes[index].selected)
        {
            continue;
        }
        if (one != 0)
        {
            return 0;
        }
        one = graph->nodes[index].id;
    }
    return one;
}

void graph_move_selected(graph_model *graph, tb_vec2 by)
{
    for (size_t index = 0; index < graph->count; index++)
    {
        if (graph->nodes[index].selected)
        {
            graph->nodes[index].position.x += by.x;
            graph->nodes[index].position.y += by.y;
        }
    }
}

/* Forget the groups no node is in. */
static void graph_drop_empty_groups(graph_model *graph)
{
    size_t kept = 0;

    for (size_t index = 0; index < graph->group_count; index++)
    {
        tb_canvas_rect rect = {0};

        if (graph_group_rect(graph, graph->groups[index].id, &rect))
        {
            graph->groups[kept] = graph->groups[index];
            kept++;
        }
    }
    graph->group_count = kept;
}

size_t graph_remove_selected(graph_model *graph)
{
    size_t kept = 0;
    size_t removed = 0;

    /* The links from a node that goes, go with it. */
    for (size_t index = 0; index < graph->count; index++)
    {
        graph_node *const node = &graph->nodes[index];

        for (size_t input = 0; input < GRAPH_MOST_INPUTS; input++)
        {
            const graph_node *const source = graph_find(graph, node->inputs[input]);

            if (source != NULL && source->selected)
            {
                node->inputs[input] = 0;
            }
        }
    }
    for (size_t index = 0; index < graph->count; index++)
    {
        if (graph->nodes[index].selected)
        {
            removed++;
            continue;
        }
        graph->nodes[kept] = graph->nodes[index];
        kept++;
    }
    graph->count = kept;
    graph_index(graph);
    graph_drop_empty_groups(graph);
    graph->stale = graph->stale || removed > 0;
    return removed;
}

/* ---------------------------------------------------------------------------
 * Copy and paste.
 * ------------------------------------------------------------------------- */

size_t graph_copy(graph_model *graph)
{
    const size_t selected = graph_selected_count(graph);
    size_t copied = 0;

    if (selected == 0)
    {
        return 0;
    }
    /* Where each selected node is in the copy, plus one, by its id. */
    uint32_t *const places = (uint32_t *)tb_calloc(graph->slot_capacity + 1, sizeof(*places));
    tb_free(graph->copied);
    graph->copied = (graph_node *)tb_calloc(selected, sizeof(*graph->copied));
    for (size_t index = 0; index < graph->count; index++)
    {
        if (graph->nodes[index].selected)
        {
            graph->copied[copied] = graph->nodes[index];
            copied++;
            places[graph->nodes[index].id] = (uint32_t)copied;
        }
    }
    /* A link to a node that was not copied is not copied. */
    for (size_t index = 0; index < copied; index++)
    {
        for (size_t input = 0; input < GRAPH_MOST_INPUTS; input++)
        {
            const uint32_t source = graph->copied[index].inputs[input];

            graph->copied[index].inputs[input] = source != 0 ? places[source] : 0;
        }
    }
    tb_free(places);
    graph->copied_count = copied;
    graph->pastes = 0;
    return copied;
}

/* The top left of what was copied. */
static tb_vec2 graph_copied_corner(const graph_model *graph)
{
    tb_vec2 corner = {0};

    for (size_t index = 0; index < graph->copied_count; index++)
    {
        const tb_vec2 at = graph->copied[index].position;

        corner.x = index == 0 || at.x < corner.x ? at.x : corner.x;
        corner.y = index == 0 || at.y < corner.y ? at.y : corner.y;
    }
    return corner;
}

tb_vec2 graph_paste_place(const graph_model *graph)
{
    const tb_vec2 corner = graph_copied_corner(graph);
    const float along = GRAPH_PASTE_STEP * (float)(graph->pastes + 1u);

    return TB_LITERAL(tb_vec2){corner.x + along, corner.y + along};
}

size_t graph_paste(graph_model *graph, tb_vec2 at)
{
    const tb_vec2 corner = graph_copied_corner(graph);
    const uint32_t first = graph->next_id;

    if (graph->copied_count == 0)
    {
        return 0;
    }
    graph_select_all(graph, false);
    for (size_t index = 0; index < graph->copied_count; index++)
    {
        const graph_node *const copy = &graph->copied[index];
        const tb_vec2 place = {at.x + copy->position.x - corner.x,
                               at.y + copy->position.y - corner.y};
        graph_node *const node = graph_add_node(graph, copy->kind, place);

        memcpy(node->title, copy->title, sizeof(node->title));
        node->number = copy->number;
        node->selected = true;
        /* The copy's nodes are added in its order, so the node a link
         * names is the id that many after the first. */
        for (size_t input = 0; input < GRAPH_MOST_INPUTS; input++)
        {
            node->inputs[input] = copy->inputs[input] != 0 ? first + copy->inputs[input] - 1u : 0;
        }
    }
    graph->pastes++;
    return graph->copied_count;
}

/* ---------------------------------------------------------------------------
 * Groups.
 * ------------------------------------------------------------------------- */

uint32_t graph_group_selected(graph_model *graph, const char *title)
{
    const uint32_t id = graph->next_id;

    if (graph_selected_count(graph) == 0)
    {
        return 0;
    }
    if (graph->group_count == graph->group_capacity)
    {
        graph->group_capacity = graph->group_capacity > 0 ? graph->group_capacity * 2 : 8;
        graph->groups = (graph_group *)tb_realloc_array(graph->groups, graph->group_capacity,
                                                        sizeof(*graph->groups));
    }
    graph_group *const group = &graph->groups[graph->group_count];
    *group = TB_LITERAL(graph_group){.id = id};
    (void)tb_fmt_buffer(group->title, sizeof(group->title), "%s", title);
    graph->group_count++;
    graph->next_id++;
    for (size_t index = 0; index < graph->count; index++)
    {
        if (graph->nodes[index].selected)
        {
            graph->nodes[index].group = id;
        }
    }
    graph_drop_empty_groups(graph);
    return id;
}

size_t graph_ungroup_selected(graph_model *graph)
{
    size_t taken = 0;

    for (size_t index = 0; index < graph->count; index++)
    {
        graph_node *const node = &graph->nodes[index];

        if (node->selected && node->group != 0)
        {
            node->group = 0;
            taken++;
        }
    }
    graph_drop_empty_groups(graph);
    return taken;
}

/* ---------------------------------------------------------------------------
 * Values.
 * ------------------------------------------------------------------------- */

/* A node's value from its inputs', which are worked out already. */
static void graph_value(const graph_model *graph, graph_node *node)
{
    float inputs[GRAPH_MOST_INPUTS] = {0};
    const size_t count = graph_kind_inputs(node->kind);

    node->valued = true;
    node->value = 0.0f;
    for (size_t input = 0; input < count; input++)
    {
        const graph_node *const source = graph_find(graph, node->inputs[input]);

        if (source == NULL || !source->valued)
        {
            node->valued = false;
            return;
        }
        inputs[input] = source->value;
    }
    switch (node->kind)
    {
    case GRAPH_NUMBER:
        node->value = node->number;
        break;
    case GRAPH_ADD:
        node->value = inputs[0] + inputs[1];
        break;
    case GRAPH_MULTIPLY:
        node->value = inputs[0] * inputs[1];
        break;
    case GRAPH_NEGATE:
        node->value = -inputs[0];
        break;
    case GRAPH_RESULT:
        node->value = inputs[0];
        break;
    case GRAPH_KIND_COUNT:
        node->valued = false;
        break;
    }
}

void graph_evaluate(graph_model *graph)
{
    enum
    {
        WAITING,
        OPENED,
        VALUED
    };
    size_t depth = 0;

    if (!graph->stale)
    {
        return;
    }
    graph->stale = false;
    if (graph->count == 0)
    {
        return;
    }
    /* Each node after its inputs, with a list in place of recursion: a
     * node is opened, its inputs are worked out, and then it is. */
    uint8_t *const state = (uint8_t *)tb_calloc(graph->count, sizeof(*state));
    size_t *const open = (size_t *)tb_calloc(graph->count, sizeof(*open));
    for (size_t index = 0; index < graph->count; index++)
    {
        graph->nodes[index].feeds = false;
    }
    for (size_t index = 0; index < graph->count; index++)
    {
        for (size_t input = 0; input < GRAPH_MOST_INPUTS; input++)
        {
            graph_node *const source = graph_find(graph, graph->nodes[index].inputs[input]);

            if (source != NULL)
            {
                source->feeds = true;
            }
        }
    }
    for (size_t root = 0; root < graph->count; root++)
    {
        if (state[root] != WAITING)
        {
            continue;
        }
        open[0] = root;
        depth = 1;
        state[root] = OPENED;
        while (depth > 0)
        {
            graph_node *const node = &graph->nodes[open[depth - 1]];
            bool ready = true;

            for (size_t input = 0; input < GRAPH_MOST_INPUTS && ready; input++)
            {
                const graph_node *const source = graph_find(graph, node->inputs[input]);
                const size_t at = source != NULL ? (size_t)(source - graph->nodes) : 0;

                if (source != NULL && state[at] == WAITING)
                {
                    state[at] = OPENED;
                    open[depth] = at;
                    depth++;
                    ready = false;
                }
            }
            if (ready)
            {
                graph_value(graph, node);
                state[open[depth - 1]] = VALUED;
                depth--;
            }
        }
    }
    tb_free(state);
    tb_free(open);
}

/* ---------------------------------------------------------------------------
 * A graph to try an editor with.
 * ------------------------------------------------------------------------- */

void graph_generate(graph_model *graph, size_t count, uint64_t seed)
{
    enum
    {
        CHAIN = 8, /* nodes in a row, the last of them a result */
        ACROSS = 3 /* chains side by side, so that the graph is not a ribbon */
    };
    const float across = GRAPH_NODE_WIDTH + 72.0f;
    const float down = 190.0f;
    tb_rng rng = {0};
    uint32_t before = 0;
    const float chain_wide = (float)CHAIN * across + 160.0f;
    size_t column = 0;
    size_t chain = 0;

    tb_rng_seed(&rng, seed);
    while (graph->count < count)
    {
        const size_t left = count - graph->count;
        const tb_vec2 place = {(float)(chain % ACROSS) * chain_wide + (float)column * across,
                               (float)(chain / ACROSS) * down};
        const bool last = column == CHAIN - 1 || left == 1;
        graph_kind kind = GRAPH_NUMBER;

        if (column > 0)
        {
            kind = last ? GRAPH_RESULT : (graph_kind)(GRAPH_ADD + tb_rng_below(&rng, 3));
        }
        graph_node *const node = graph_add_node(graph, kind, place);
        const uint32_t id = node->id;

        node->number = (float)tb_rng_below(&rng, 19) - 9.0f;
        node->inputs[0] = column > 0 ? before : 0;
        if (graph_kind_inputs(kind) > 1)
        {
            /* Its second input is a number of its own, below the node
             * before it, so that the link to it runs forward. Adding it may
             * move the nodes, so the node is the one before the last. */
            graph_node *const number = graph_add_node(
                graph, GRAPH_NUMBER, TB_LITERAL(tb_vec2){place.x - across, place.y + 100.0f});

            number->number = (float)tb_rng_below(&rng, 9) + 1.0f;
            graph->nodes[graph->count - 2].inputs[1] = number->id;
        }
        before = id;
        column = last ? 0 : column + 1;
        chain += last ? 1u : 0u;
    }
    graph->stale = true;
}
