/* A mixer as data: nodes, the connections between them, and one array of values for all that can be
 * set. */
#include "sound_graph_internal.h"

#include "badger/assert.h"
#include "badger/str.h"

#include <string.h>

#define MOST_DELAY 2.0f
#define MASTER "master"

static const tb_sound_parameter strip_parameters[TB_GRAPH_STRIP_COUNT] = {
    {.name = "level",
     .unit = TB_SOUND_UNIT_DECIBELS,
     .minimum = -60.0f,
     .maximum = 12.0f,
     .doc = "How loud it is."},
    {.name = "pan",
     .minimum = -1.0f,
     .maximum = 1.0f,
     .doc = "Which side is louder: -1 is only the left, and 1 only the right."},
    {.name = "mute", .unit = TB_SOUND_UNIT_SWITCH, .maximum = 1.0f, .doc = "Silences it."},
};

static const tb_sound_parameter connection_parameters[] = {
    {.name = "level",
     .unit = TB_SOUND_UNIT_DECIBELS,
     .minimum = -60.0f,
     .maximum = 12.0f,
     .doc = "How much goes this way."},
};

const char *tb_sound_graph_result_name(tb_sound_graph_result result)
{
    switch (result)
    {
    case TB_SOUND_GRAPH_OK:
        return "ok";
    case TB_SOUND_GRAPH_INVALID:
        return "invalid argument";
    case TB_SOUND_GRAPH_DUPLICATE:
        return "duplicate";
    case TB_SOUND_GRAPH_NOT_FOUND:
        return "not found";
    case TB_SOUND_GRAPH_CYCLE:
        return "a loop without a delay";
    case TB_SOUND_GRAPH_MALFORMED:
        return "malformed";
    case TB_SOUND_GRAPH_UNSUPPORTED:
        return "unsupported";
    case TB_SOUND_GRAPH_TOO_LARGE:
        return "too large";
    case TB_SOUND_GRAPH_BUSY:
        return "busy";
    case TB_SOUND_GRAPH_OUTPUT_FAILED:
        return "output failed";
    }
    return "unknown result";
}

tb_sound_table tb_graph_node_table(const tb_graph_node *node)
{
    if (node->type != NULL)
    {
        return tb_effect_type_table(node->type);
    }
    return TB_LITERAL(tb_sound_table){.owner = node->name,
                                      .own = strip_parameters,
                                      .own_count = TB_GRAPH_STRIP_COUNT,
                                      .version = 1};
}

tb_sound_table tb_graph_connection_table(void)
{
    return TB_LITERAL(tb_sound_table){
        .owner = "a connection", .own = connection_parameters, .own_count = 1, .version = 1};
}

/* Room for more of an array's items. */
static void *grown(const tb_blocks *blocks, void *items, size_t *capacity, size_t count,
                   size_t size)
{
    if (count <= *capacity)
    {
        return items;
    }
    while (*capacity < count)
    {
        *capacity = *capacity > 0 ? *capacity * 2 : 16;
    }
    return tb_blocks_realloc_array(blocks, items, *capacity, size);
}

/* Room for a table's values, as they are unless set. Returns the number of the first. */
static size_t push_values(tb_sound_graph *graph, const tb_sound_table *table)
{
    const size_t first = graph->value_count;
    graph->value_count += tb_sound_table_count(table);
    graph->values = (float *)grown(&graph->blocks, graph->values, &graph->value_capacity,
                                   graph->value_count, sizeof(float));
    tb_sound_table_reset(table, graph->values + first);
    return first;
}

static void remove_values(tb_sound_graph *graph, size_t first, size_t count)
{
    memmove(graph->values + first, graph->values + first + count,
            (graph->value_count - first - count) * sizeof(float));
    graph->value_count -= count;
    for (size_t index = 0; index < graph->node_count; index++)
    {
        size_t *const at = &graph->nodes[index].first;
        *at = *at > first ? *at - count : *at;
    }
    for (size_t index = 0; index < graph->connection_count; index++)
    {
        size_t *const at = &graph->connections[index].first;
        *at = *at > first ? *at - count : *at;
    }
}

tb_sound_graph *tb_sound_graph_create(const tb_allocator *allocator)
{
    const tb_blocks blocks = tb_blocks_make(allocator);
    tb_sound_graph *const graph = TB_BLOCKS_NEW(&blocks, tb_sound_graph);
    graph->blocks = blocks;
    (void)tb_sound_graph_add(graph, TB_SOUND_NODE_OUTPUT, MASTER);
    return graph;
}

void tb_sound_graph_destroy(tb_sound_graph *graph)
{
    if (graph == NULL)
    {
        return;
    }
    const tb_blocks blocks = graph->blocks;
    tb_blocks_free(&blocks, graph->nodes);
    tb_blocks_free(&blocks, graph->connections);
    tb_blocks_free(&blocks, graph->values);
    tb_blocks_free(&blocks, graph);
}

static void *copied(const tb_blocks *blocks, const void *items, size_t count, size_t size)
{
    if (count == 0)
    {
        return NULL;
    }
    void *const copy = tb_blocks_calloc(blocks, count, size);
    memcpy(copy, items, count * size);
    return copy;
}

tb_sound_graph *tb_sound_graph_duplicate(const tb_sound_graph *graph, const tb_allocator *allocator)
{
    TB_ASSERT(graph != NULL);
    const tb_blocks blocks = tb_blocks_make(allocator);
    tb_sound_graph *const copy = TB_BLOCKS_NEW(&blocks, tb_sound_graph);
    *copy = *graph;
    copy->blocks = blocks;
    copy->nodes =
        (tb_graph_node *)copied(&blocks, graph->nodes, graph->node_count, sizeof(*graph->nodes));
    copy->node_capacity = graph->node_count;
    copy->connections = (tb_graph_connection *)copied(
        &blocks, graph->connections, graph->connection_count, sizeof(*graph->connections));
    copy->connection_capacity = graph->connection_count;
    copy->values = (float *)copied(&blocks, graph->values, graph->value_count, sizeof(float));
    copy->value_capacity = graph->value_count;
    return copy;
}

size_t tb_graph_find_node(const tb_sound_graph *graph, const char *name, size_t length)
{
    size_t index = 0;
    while (index < graph->node_count && !tb_sound_key_is(name, length, graph->nodes[index].name))
    {
        index++;
    }
    return index;
}

static size_t node_named(const tb_sound_graph *graph, const char *name)
{
    return name == NULL ? graph->node_count : tb_graph_find_node(graph, name, tb_str_length(name));
}

tb_sound_graph_result tb_graph_push_node(tb_sound_graph *graph, tb_sound_node_kind kind,
                                         const tb_effect_type *type, const char *name,
                                         size_t length)
{
    if (!tb_sound_name_is_right(name, length))
    {
        return TB_SOUND_GRAPH_INVALID;
    }
    if (tb_graph_find_node(graph, name, length) < graph->node_count)
    {
        return TB_SOUND_GRAPH_DUPLICATE;
    }
    if (graph->node_count == TB_SOUND_GRAPH_MOST_NODES)
    {
        return TB_SOUND_GRAPH_TOO_LARGE;
    }
    graph->nodes = (tb_graph_node *)grown(&graph->blocks, graph->nodes, &graph->node_capacity,
                                          graph->node_count + 1, sizeof(*graph->nodes));
    tb_graph_node *const node = &graph->nodes[graph->node_count];
    *node = TB_LITERAL(tb_graph_node){.kind = kind, .type = type};
    memcpy(node->name, name, length);
    graph->node_count++;
    const tb_sound_table table = tb_graph_node_table(node);
    node->first = push_values(graph, &table);
    return TB_SOUND_GRAPH_OK;
}

tb_sound_graph_result tb_sound_graph_add(tb_sound_graph *graph, tb_sound_node_kind kind,
                                         const char *name)
{
    TB_ASSERT(graph != NULL);
    TB_ASSERT(name != NULL);
    return kind == TB_SOUND_NODE_EFFECT
               ? TB_SOUND_GRAPH_INVALID
               : tb_graph_push_node(graph, kind, NULL, name, tb_str_length(name));
}

tb_sound_graph_result tb_sound_graph_add_effect(tb_sound_graph *graph, const tb_effect_types *types,
                                                const char *type, const char *name)
{
    TB_ASSERT(graph != NULL);
    TB_ASSERT(name != NULL);
    const tb_effect_type *const found = tb_effect_types_find(types, type);
    return found == NULL
               ? TB_SOUND_GRAPH_NOT_FOUND
               : tb_graph_push_node(graph, TB_SOUND_NODE_EFFECT, found, name, tb_str_length(name));
}

/* How many connections without a delay go into each node. */
static void count_ways_in(const tb_sound_graph *graph, size_t *waiting)
{
    for (size_t index = 0; index < graph->connection_count; index++)
    {
        const tb_graph_connection *const way = &graph->connections[index];
        waiting[way->to] += way->delay > 0.0f ? 0u : 1u;
    }
}

void tb_graph_order(const tb_sound_graph *graph, size_t *order)
{
    size_t *const waiting =
        (size_t *)tb_blocks_calloc(&graph->blocks, graph->node_count, sizeof(size_t));
    size_t count = 0;
    count_ways_in(graph, waiting);
    for (size_t index = 0; index < graph->node_count; index++)
    {
        if (waiting[index] == 0)
        {
            order[count] = index;
            count++;
        }
    }
    for (size_t next = 0; next < count; next++)
    {
        for (size_t index = 0; index < graph->connection_count; index++)
        {
            const tb_graph_connection *const way = &graph->connections[index];
            if (way->delay > 0.0f || way->from != order[next])
            {
                continue;
            }
            waiting[way->to]--;
            if (waiting[way->to] == 0)
            {
                order[count] = way->to;
                count++;
            }
        }
    }
    TB_ASSERT(count == graph->node_count);
    tb_blocks_free(&graph->blocks, waiting);
}

/* Whether sound gets from a node to another without a delay. */
static bool leads_to(const tb_sound_graph *graph, size_t from, size_t to)
{
    bool *const reached = (bool *)tb_blocks_calloc(&graph->blocks, graph->node_count, sizeof(bool));
    bool grew = true;
    reached[from] = true;
    while (grew && !reached[to])
    {
        grew = false;
        for (size_t index = 0; index < graph->connection_count; index++)
        {
            const tb_graph_connection *const way = &graph->connections[index];
            if (way->delay <= 0.0f && reached[way->from] && !reached[way->to])
            {
                reached[way->to] = true;
                grew = true;
            }
        }
    }
    const bool leads = reached[to];
    tb_blocks_free(&graph->blocks, reached);
    return leads;
}

static size_t find_connection(const tb_sound_graph *graph, size_t from, size_t to, bool key)
{
    size_t index = 0;
    while (index < graph->connection_count &&
           !(graph->connections[index].from == from && graph->connections[index].to == to &&
             graph->connections[index].key == key))
    {
        index++;
    }
    return index;
}

static void name_connection(const tb_sound_graph *graph, tb_graph_connection *way)
{
    const char *const from = graph->nodes[way->from].name;
    const char *const to = graph->nodes[way->to].name;
    const char *const arrow = way->key ? ">>" : ">";
    const size_t from_length = tb_str_length(from);
    const size_t arrow_length = tb_str_length(arrow);
    memcpy(way->name, from, from_length);
    memcpy(way->name + from_length, arrow, arrow_length);
    memcpy(way->name + from_length + arrow_length, to, tb_str_length(to));
}

tb_sound_graph_result tb_sound_graph_connect(tb_sound_graph *graph,
                                             const tb_sound_connection *connection)
{
    TB_ASSERT(graph != NULL);
    TB_ASSERT(connection != NULL);
    const size_t from = node_named(graph, connection->from);
    const size_t to = node_named(graph, connection->to);
    const tb_sound_parameter *const level = &connection_parameters[0];
    if (from == graph->node_count || to == graph->node_count)
    {
        return TB_SOUND_GRAPH_NOT_FOUND;
    }
    const tb_graph_node *const target = &graph->nodes[to];
    if (!(connection->level >= level->minimum && connection->level <= level->maximum) ||
        !(connection->delay >= 0.0f && connection->delay <= MOST_DELAY) ||
        target->kind == TB_SOUND_NODE_INPUT ||
        (connection->key && (target->type == NULL || !target->type->keyed)))
    {
        return TB_SOUND_GRAPH_INVALID;
    }
    if (find_connection(graph, from, to, connection->key) < graph->connection_count)
    {
        return TB_SOUND_GRAPH_DUPLICATE;
    }
    if (connection->delay <= 0.0f && leads_to(graph, to, from))
    {
        return TB_SOUND_GRAPH_CYCLE;
    }
    if (graph->connection_count == TB_SOUND_GRAPH_MOST_CONNECTIONS)
    {
        return TB_SOUND_GRAPH_TOO_LARGE;
    }
    graph->connections = (tb_graph_connection *)grown(
        &graph->blocks, graph->connections, &graph->connection_capacity,
        graph->connection_count + 1, sizeof(*graph->connections));
    tb_graph_connection *const way = &graph->connections[graph->connection_count];
    *way = TB_LITERAL(tb_graph_connection){
        .from = from, .to = to, .key = connection->key, .delay = connection->delay};
    name_connection(graph, way);
    graph->connection_count++;
    const tb_sound_table table = tb_graph_connection_table();
    way->first = push_values(graph, &table);
    graph->values[way->first] = connection->level;
    return TB_SOUND_GRAPH_OK;
}

tb_sound_graph_result tb_sound_graph_send(tb_sound_graph *graph, const char *from, const char *to,
                                          float level)
{
    const tb_sound_connection connection = {.from = from, .to = to, .level = level};
    return tb_sound_graph_connect(graph, &connection);
}

/* `<name>_<after>` into a name's memory; false when it does not fit. */
static bool join_name(char *joined, const char *name, const char *after)
{
    const size_t length = tb_str_length(name);
    const size_t after_length = tb_str_length(after);
    if (length + 1 + after_length >= TB_SOUND_NAME_SIZE)
    {
        return false;
    }
    memset(joined, 0, TB_SOUND_NAME_SIZE);
    memcpy(joined, name, length);
    joined[length] = '_';
    memcpy(joined + length + 1, after, after_length);
    return true;
}

static tb_sound_graph_result build_channel(tb_sound_graph *graph, const tb_effect_types *types,
                                           const char *name, const char *const *effects,
                                           size_t effect_count, const char *into)
{
    char before[TB_SOUND_NAME_SIZE] = {0};
    char next[TB_SOUND_NAME_SIZE] = {0};
    if (!join_name(before, name, "in"))
    {
        return TB_SOUND_GRAPH_INVALID;
    }
    tb_sound_graph_result result = tb_sound_graph_add(graph, TB_SOUND_NODE_INPUT, before);
    for (size_t index = 0; result == TB_SOUND_GRAPH_OK && index < effect_count; index++)
    {
        if (!join_name(next, name, effects[index]))
        {
            return TB_SOUND_GRAPH_INVALID;
        }
        result = tb_sound_graph_add_effect(graph, types, effects[index], next);
        result =
            result == TB_SOUND_GRAPH_OK ? tb_sound_graph_send(graph, before, next, 0.0f) : result;
        memcpy(before, next, sizeof(before));
    }
    result =
        result == TB_SOUND_GRAPH_OK ? tb_sound_graph_add(graph, TB_SOUND_NODE_BUS, name) : result;
    result = result == TB_SOUND_GRAPH_OK ? tb_sound_graph_send(graph, before, name, 0.0f) : result;
    return result == TB_SOUND_GRAPH_OK ? tb_sound_graph_send(graph, name, into, 0.0f) : result;
}

tb_sound_graph_result tb_sound_graph_add_channel(tb_sound_graph *graph,
                                                 const tb_effect_types *types, const char *name,
                                                 const char *const *effects, size_t effect_count,
                                                 const char *into)
{
    TB_ASSERT(graph != NULL);
    TB_ASSERT(name != NULL);
    TB_ASSERT(effects != NULL || effect_count == 0);
    const size_t nodes = graph->node_count;
    const size_t connections = graph->connection_count;
    const size_t values = graph->value_count;
    const tb_sound_graph_result result =
        build_channel(graph, types, name, effects, effect_count, into);
    if (result != TB_SOUND_GRAPH_OK)
    {
        /* All that was added is at the end. */
        graph->node_count = nodes;
        graph->connection_count = connections;
        graph->value_count = values;
    }
    return result;
}

static void remove_connection(tb_sound_graph *graph, size_t index)
{
    const size_t first = graph->connections[index].first;
    for (size_t at = index; at + 1 < graph->connection_count; at++)
    {
        graph->connections[at] = graph->connections[at + 1];
    }
    graph->connection_count--;
    remove_values(graph, first, 1);
}

tb_sound_graph_result tb_sound_graph_remove(tb_sound_graph *graph, const char *name)
{
    TB_ASSERT(graph != NULL);
    const size_t index = node_named(graph, name);
    if (index == graph->node_count)
    {
        return TB_SOUND_GRAPH_NOT_FOUND;
    }
    if (index == 0)
    {
        return TB_SOUND_GRAPH_INVALID;
    }
    for (size_t at = graph->connection_count; at > 0; at--)
    {
        tb_graph_connection *const way = &graph->connections[at - 1];
        if (way->from == index || way->to == index)
        {
            remove_connection(graph, at - 1);
            continue;
        }
        way->from -= way->from > index ? 1u : 0u;
        way->to -= way->to > index ? 1u : 0u;
    }
    const tb_sound_table table = tb_graph_node_table(&graph->nodes[index]);
    const size_t first = graph->nodes[index].first;
    const size_t count = tb_sound_table_count(&table);
    for (size_t at = index; at + 1 < graph->node_count; at++)
    {
        graph->nodes[at] = graph->nodes[at + 1];
    }
    graph->node_count--;
    remove_values(graph, first, count);
    return TB_SOUND_GRAPH_OK;
}

tb_sound_graph_result tb_sound_graph_disconnect(tb_sound_graph *graph, const char *from,
                                                const char *to, bool key)
{
    TB_ASSERT(graph != NULL);
    const size_t index =
        find_connection(graph, node_named(graph, from), node_named(graph, to), key);
    if (index == graph->connection_count)
    {
        return TB_SOUND_GRAPH_NOT_FOUND;
    }
    remove_connection(graph, index);
    return TB_SOUND_GRAPH_OK;
}

size_t tb_sound_graph_nodes(const tb_sound_graph *graph)
{
    TB_ASSERT(graph != NULL);
    return graph->node_count;
}

tb_sound_node_kind tb_sound_graph_node(const tb_sound_graph *graph, size_t node, const char **name,
                                       const tb_effect_type **type)
{
    TB_ASSERT(graph != NULL);
    TB_ASSERT(node < graph->node_count);
    if (name != NULL)
    {
        *name = graph->nodes[node].name;
    }
    if (type != NULL)
    {
        *type = graph->nodes[node].type;
    }
    return graph->nodes[node].kind;
}

size_t tb_sound_graph_connections(const tb_sound_graph *graph)
{
    TB_ASSERT(graph != NULL);
    return graph->connection_count;
}

tb_sound_connection tb_sound_graph_connection(const tb_sound_graph *graph, size_t connection)
{
    TB_ASSERT(graph != NULL);
    TB_ASSERT(connection < graph->connection_count);
    const tb_graph_connection *const way = &graph->connections[connection];
    return TB_LITERAL(tb_sound_connection){.from = graph->nodes[way->from].name,
                                           .to = graph->nodes[way->to].name,
                                           .level = graph->values[way->first],
                                           .key = way->key,
                                           .delay = way->delay};
}

size_t tb_sound_graph_parameter_count(const tb_sound_graph *graph)
{
    TB_ASSERT(graph != NULL);
    return graph->value_count;
}

const tb_sound_parameter *tb_sound_graph_parameter(const tb_sound_graph *graph, size_t index,
                                                   const char **part)
{
    TB_ASSERT(graph != NULL);
    TB_ASSERT(index < graph->value_count);
    const char *owner = "";
    const tb_sound_parameter *found = &connection_parameters[0];
    for (size_t at = 0; at < graph->node_count; at++)
    {
        const tb_graph_node *const node = &graph->nodes[at];
        const tb_sound_table table = tb_graph_node_table(node);
        if (index >= node->first && index - node->first < tb_sound_table_count(&table))
        {
            owner = node->name;
            found = tb_sound_table_at(&table, index - node->first);
        }
    }
    for (size_t at = 0; at < graph->connection_count; at++)
    {
        owner = graph->connections[at].first == index ? graph->connections[at].name : owner;
    }
    if (part != NULL)
    {
        *part = owner;
    }
    return found;
}

size_t tb_sound_graph_find(const tb_sound_graph *graph, const char *name)
{
    TB_ASSERT(graph != NULL);
    TB_ASSERT(name != NULL);
    const size_t length = tb_str_length(name);
    const size_t dot = tb_str_find_char(name, 0, length, '.');
    if (dot >= length)
    {
        return graph->value_count;
    }
    const size_t node = tb_graph_find_node(graph, name, dot);
    if (node < graph->node_count)
    {
        const tb_sound_table table = tb_graph_node_table(&graph->nodes[node]);
        const size_t found = tb_sound_table_find(&table, name + dot + 1, length - dot - 1);
        return found < tb_sound_table_count(&table) ? graph->nodes[node].first + found
                                                    : graph->value_count;
    }
    for (size_t at = 0; at < graph->connection_count; at++)
    {
        if (tb_sound_key_is(name, dot, graph->connections[at].name) &&
            tb_str_equal(name + dot + 1, connection_parameters[0].name))
        {
            return graph->connections[at].first;
        }
    }
    return graph->value_count;
}

float tb_sound_graph_get(const tb_sound_graph *graph, size_t index)
{
    TB_ASSERT(graph != NULL);
    TB_ASSERT(index < graph->value_count);
    return graph->values[index];
}

void tb_sound_graph_set(tb_sound_graph *graph, size_t index, float value)
{
    TB_ASSERT(graph != NULL);
    TB_ASSERT(index < graph->value_count);
    graph->values[index] =
        tb_sound_parameter_keep(tb_sound_graph_parameter(graph, index, NULL), value);
}
