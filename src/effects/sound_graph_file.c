/* Graphs as JSON. */
#include "sound_graph_internal.h"

#include "badger/assert.h"
#include "badger/fmt.h"

#include <string.h>

#define GRAPH_FORMAT "badger-sound-graph"
#define GRAPH_VERSION 1u
#define MOST_TEXT ((size_t)16 << 20)
#define WHERE_SIZE sizeof(((tb_sound_file_error *)0)->where)

static const char *const node_kinds[] = {"input", "bus", "effect", "output"};

typedef struct graph_reader
{
    tb_sound_reader file;
    const tb_effect_types *types;
    tb_sound_graph *graph;
} graph_reader;

static bool refuse(graph_reader *in, const tb_json_value *at, const char *where, const char *why)
{
    return tb_sound_fail(&in->file, TB_SOUND_FILE_MALFORMED, tb_json_offset_of(at), where, "%s",
                         why);
}

/* What is read of a node before it is made. */
typedef struct node_text
{
    const char *name;
    size_t name_length;
    const char *kind;
    size_t kind_length;
    const char *type;
    size_t type_length;
    double version;
    const tb_json_value *parameters;
} node_text;

static bool read_node_members(graph_reader *in, const tb_json_value *object, const char *where,
                              node_text *node)
{
    for (size_t member = 0; member < tb_json_count(object); member++)
    {
        const char *key = NULL;
        size_t length = 0;
        const tb_json_value *const value = tb_json_member_at(object, member, &key, &length);
        if (tb_sound_key_is(key, length, "name"))
        {
            node->name = tb_sound_string_of(value, &node->name_length);
        }
        else if (tb_sound_key_is(key, length, "kind"))
        {
            node->kind = tb_sound_string_of(value, &node->kind_length);
        }
        else if (tb_sound_key_is(key, length, "type"))
        {
            node->type = tb_sound_string_of(value, &node->type_length);
        }
        else if (tb_sound_key_is(key, length, "parameters"))
        {
            node->parameters = value;
        }
        else if (!tb_sound_key_is(key, length, "type_version"))
        {
            return tb_sound_fail(&in->file, TB_SOUND_FILE_MALFORMED, tb_json_offset_of(value),
                                 where, "a node has no member \"%.*s\"",
                                 (int)(length < 64 ? length : 64), key);
        }
        else if (!tb_sound_read_number(&in->file, value, where, 1.0, 1000000.0, &node->version))
        {
            return false;
        }
    }
    return true;
}

/* The type a node names, once it is one that can be read. NULL when it is not, which is said. */
static const tb_effect_type *read_type(graph_reader *in, const tb_json_value *object,
                                       const char *where, const node_text *node)
{
    char name[TB_SOUND_NAME_SIZE] = {0};
    if (node->type == NULL)
    {
        (void)refuse(in, object, where, "expected \"type\", the name of a kind of effect");
        return NULL;
    }
    memcpy(name, node->type,
           node->type_length < sizeof(name) ? node->type_length : sizeof(name) - 1);
    const tb_effect_type *const type = tb_effect_types_find(in->types, name);
    if (type == NULL)
    {
        (void)tb_sound_fail(&in->file, TB_SOUND_FILE_NOT_FOUND, tb_json_offset_of(object), where,
                            "no effect \"%s\" is registered", name);
        return NULL;
    }
    if (node->version > (double)type->version)
    {
        (void)tb_sound_fail(&in->file, TB_SOUND_FILE_UNSUPPORTED, tb_json_offset_of(object), where,
                            "written for version %g of %s, and this is %u", node->version, name,
                            (unsigned)type->version);
        return NULL;
    }
    return type;
}

static bool read_node(graph_reader *in, const tb_json_value *object, size_t index)
{
    char where[WHERE_SIZE] = {0};
    char within[WHERE_SIZE] = {0};
    node_text read = {.version = 1.0};
    size_t kind = 0;
    (void)tb_fmt_buffer(where, sizeof(where), "nodes[%zu]", index);
    (void)tb_fmt_buffer(within, sizeof(within), "%s.parameters", where);
    if (tb_json_type_of(object) != TB_JSON_OBJECT)
    {
        return refuse(in, object, where, "expected an object");
    }
    if (!read_node_members(in, object, where, &read))
    {
        return false;
    }
    while (kind < 4 &&
           (read.kind == NULL || !tb_sound_key_is(read.kind, read.kind_length, node_kinds[kind])))
    {
        kind++;
    }
    if (kind == 4 || read.name == NULL)
    {
        return refuse(in, object, where,
                      "expected a name, and a kind: input, bus, effect or output");
    }
    const bool is_effect = (tb_sound_node_kind)kind == TB_SOUND_NODE_EFFECT;
    const tb_effect_type *const type = is_effect ? read_type(in, object, where, &read) : NULL;
    if (is_effect && type == NULL)
    {
        return false;
    }
    size_t node = tb_graph_find_node(in->graph, read.name, read.name_length);
    /* The first of a graph is there from the beginning, and is only set. */
    if (!(index == 0 && node == 0 && (tb_sound_node_kind)kind == TB_SOUND_NODE_OUTPUT))
    {
        node = in->graph->node_count;
        const tb_sound_graph_result added = tb_graph_push_node(in->graph, (tb_sound_node_kind)kind,
                                                               type, read.name, read.name_length);
        if (added == TB_SOUND_GRAPH_TOO_LARGE)
        {
            return tb_sound_fail(&in->file, TB_SOUND_FILE_TOO_LARGE, tb_json_offset_of(object),
                                 where, "over %d nodes", TB_SOUND_GRAPH_MOST_NODES);
        }
        if (added != TB_SOUND_GRAPH_OK)
        {
            return refuse(in, object, where,
                          "expected a name of a-z, 0-9 and _ that no other node has");
        }
    }
    const tb_sound_table table = tb_graph_node_table(&in->graph->nodes[node]);
    return read.parameters == NULL ||
           tb_sound_read_values(&in->file, read.parameters, within, &table,
                                is_effect ? (uint32_t)read.version : table.version,
                                in->graph->values + in->graph->nodes[node].first);
}

static const char *kept_name(char *name, const tb_json_value *value)
{
    size_t length = 0;
    const char *const text = tb_sound_string_of(value, &length);
    if (text == NULL || length >= TB_SOUND_NAME_SIZE)
    {
        return NULL;
    }
    memcpy(name, text, length);
    return name;
}

static bool read_connection(graph_reader *in, const tb_json_value *object, size_t index)
{
    char where[WHERE_SIZE] = {0};
    char from[TB_SOUND_NAME_SIZE] = {0};
    char to[TB_SOUND_NAME_SIZE] = {0};
    tb_sound_connection read = TB_ZERO;
    (void)tb_fmt_buffer(where, sizeof(where), "connections[%zu]", index);
    if (tb_json_type_of(object) != TB_JSON_OBJECT)
    {
        return refuse(in, object, where, "expected an object");
    }
    for (size_t member = 0; member < tb_json_count(object); member++)
    {
        const char *key = NULL;
        size_t length = 0;
        double number = 0.0;
        const tb_json_value *const value = tb_json_member_at(object, member, &key, &length);
        if (tb_sound_key_is(key, length, "from"))
        {
            read.from = kept_name(from, value);
        }
        else if (tb_sound_key_is(key, length, "to"))
        {
            read.to = kept_name(to, value);
        }
        else if (tb_sound_key_is(key, length, "key") && tb_json_as_bool(value, &read.key))
        {
            continue;
        }
        else if (tb_sound_key_is(key, length, "level"))
        {
            if (!tb_sound_read_number(&in->file, value, where, -60.0, 12.0, &number))
            {
                return false;
            }
            read.level = (float)number;
        }
        else if (tb_sound_key_is(key, length, "delay"))
        {
            if (!tb_sound_read_number(&in->file, value, where, 0.0, 2.0, &number))
            {
                return false;
            }
            read.delay = (float)number;
        }
        else
        {
            return refuse(in, value, where,
                          "expected \"from\", \"to\", \"level\", \"delay\", or \"key\": true");
        }
    }
    switch (tb_sound_graph_connect(in->graph, &read))
    {
    case TB_SOUND_GRAPH_OK:
        return true;
    case TB_SOUND_GRAPH_NOT_FOUND:
        return refuse(in, object, where, "expected \"from\" and \"to\", names of nodes");
    case TB_SOUND_GRAPH_DUPLICATE:
        return refuse(in, object, where, "the two are connected already");
    case TB_SOUND_GRAPH_CYCLE:
        return refuse(in, object, where, "it closes a loop, which needs a delay");
    case TB_SOUND_GRAPH_TOO_LARGE:
        return tb_sound_fail(&in->file, TB_SOUND_FILE_TOO_LARGE, tb_json_offset_of(object), where,
                             "over %d connections", TB_SOUND_GRAPH_MOST_CONNECTIONS);
    case TB_SOUND_GRAPH_INVALID:
    case TB_SOUND_GRAPH_MALFORMED:
    case TB_SOUND_GRAPH_UNSUPPORTED:
    case TB_SOUND_GRAPH_BUSY:
    case TB_SOUND_GRAPH_OUTPUT_FAILED:
        break;
    }
    return refuse(in, object, where,
                  "nothing goes into an input, and a key only into an effect that has one");
}

typedef bool read_item(graph_reader *in, const tb_json_value *object, size_t index);

static bool read_items(graph_reader *in, const tb_json_value *array, const char *name,
                       read_item *read_one)
{
    if (array == NULL)
    {
        return true;
    }
    if (tb_json_type_of(array) != TB_JSON_ARRAY)
    {
        return refuse(in, array, name, "expected an array");
    }
    for (size_t index = 0; index < tb_json_count(array); index++)
    {
        if (!read_one(in, tb_json_at(array, index), index))
        {
            return false;
        }
    }
    return true;
}

static bool read_graph(graph_reader *in, const tb_json_value *root)
{
    const tb_json_value *nodes = NULL;
    const tb_json_value *connections = NULL;
    for (size_t index = 0; index < tb_json_count(root); index++)
    {
        const char *key = NULL;
        size_t length = 0;
        const tb_json_value *const value = tb_json_member_at(root, index, &key, &length);
        if (tb_sound_key_is(key, length, "nodes"))
        {
            nodes = value;
        }
        else if (tb_sound_key_is(key, length, "connections"))
        {
            connections = value;
        }
        else if (!tb_sound_key_is(key, length, "format") &&
                 !tb_sound_key_is(key, length, "version"))
        {
            return refuse(in, value, "", "a graph has \"nodes\" and \"connections\"");
        }
    }
    return read_items(in, nodes, "nodes", read_node) &&
           read_items(in, connections, "connections", read_connection);
}

static tb_sound_graph_result result_of(tb_sound_file_status status)
{
    switch (status)
    {
    case TB_SOUND_FILE_OK:
        break;
    case TB_SOUND_FILE_MALFORMED:
        return TB_SOUND_GRAPH_MALFORMED;
    case TB_SOUND_FILE_NOT_FOUND:
        return TB_SOUND_GRAPH_NOT_FOUND;
    case TB_SOUND_FILE_UNSUPPORTED:
        return TB_SOUND_GRAPH_UNSUPPORTED;
    case TB_SOUND_FILE_TOO_LARGE:
        return TB_SOUND_GRAPH_TOO_LARGE;
    }
    return TB_SOUND_GRAPH_OK;
}

tb_sound_graph_result tb_sound_graph_load(const tb_effect_types *types, const char *text,
                                          size_t length, const tb_allocator *allocator,
                                          tb_sound_graph **graph, tb_sound_file_error *error)
{
    tb_sound_file_error unused = TB_ZERO;
    TB_ASSERT(types != NULL);
    TB_ASSERT(text != NULL || length == 0);
    TB_ASSERT(graph != NULL);
    *graph = NULL;
    graph_reader in = {
        .file = {.text = text, .length = length, .error = error == NULL ? &unused : error},
        .types = types};
    *in.file.error = unused;
    if (length > MOST_TEXT)
    {
        (void)tb_sound_fail(&in.file, TB_SOUND_FILE_TOO_LARGE, 0, "", "over %zu bytes", MOST_TEXT);
        return TB_SOUND_GRAPH_TOO_LARGE;
    }
    tb_arena *const arena = tb_arena_create(0);
    const tb_json_value *const root =
        tb_sound_read_root(&in.file, arena, GRAPH_FORMAT, GRAPH_VERSION);
    if (root != NULL)
    {
        in.graph = tb_sound_graph_create(allocator);
        if (read_graph(&in, root))
        {
            *graph = in.graph;
        }
        else
        {
            tb_sound_graph_destroy(in.graph);
        }
    }
    tb_arena_destroy(arena);
    return result_of(in.file.status);
}

static void write_node(tb_json_writer *out, const tb_sound_graph *graph, const tb_graph_node *node)
{
    const tb_sound_table table = tb_graph_node_table(node);
    (void)tb_json_write_begin_object(out);
    tb_sound_write_text(out, "name", node->name);
    tb_sound_write_text(out, "kind", node_kinds[node->kind]);
    if (node->type != NULL)
    {
        tb_sound_write_text(out, "type", node->type->name);
        tb_sound_write_key(out, "type_version");
        (void)tb_json_write_uint64(out, node->type->version);
    }
    tb_sound_write_key(out, "parameters");
    tb_sound_write_values(out, &table, graph->values + node->first);
    (void)tb_json_write_end_object(out);
}

static void write_connection(tb_json_writer *out, const tb_sound_connection *way)
{
    (void)tb_json_write_begin_object(out);
    tb_sound_write_text(out, "from", way->from);
    tb_sound_write_text(out, "to", way->to);
    tb_sound_write_key(out, "level");
    tb_sound_write_number(out, way->level);
    if (way->key)
    {
        tb_sound_write_key(out, "key");
        (void)tb_json_write_bool(out, true);
    }
    if (way->delay > 0.0f)
    {
        tb_sound_write_key(out, "delay");
        tb_sound_write_number(out, way->delay);
    }
    (void)tb_json_write_end_object(out);
}

tb_sound_graph_result tb_sound_graph_save(const tb_sound_graph *graph, tb_stream *sink)
{
    TB_ASSERT(graph != NULL);
    TB_ASSERT(sink != NULL);
    tb_json_writer *const out =
        tb_json_writer_create(sink, TB_JSON_INDENTED, &graph->blocks.allocator);
    (void)tb_json_write_begin_object(out);
    tb_sound_write_text(out, "format", GRAPH_FORMAT);
    tb_sound_write_key(out, "version");
    (void)tb_json_write_uint64(out, GRAPH_VERSION);
    tb_sound_write_key(out, "nodes");
    (void)tb_json_write_begin_array(out);
    for (size_t index = 0; index < graph->node_count; index++)
    {
        write_node(out, graph, &graph->nodes[index]);
    }
    (void)tb_json_write_end_array(out);
    tb_sound_write_key(out, "connections");
    (void)tb_json_write_begin_array(out);
    for (size_t index = 0; index < graph->connection_count; index++)
    {
        const tb_sound_connection way = tb_sound_graph_connection(graph, index);
        write_connection(out, &way);
    }
    (void)tb_json_write_end_array(out);
    (void)tb_json_write_end_object(out);
    const tb_json_result result = tb_json_writer_finish(out);
    tb_json_writer_destroy(out);
    return result == TB_JSON_OK ? TB_SOUND_GRAPH_OK : TB_SOUND_GRAPH_OUTPUT_FAILED;
}
