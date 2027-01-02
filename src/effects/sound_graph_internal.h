/* Private to the engine: what a graph is made of, for the files that change it, read and write it,
 * and put it to work. */
#ifndef TB_EFFECTS_SOUND_GRAPH_INTERNAL_H
#define TB_EFFECTS_SOUND_GRAPH_INTERNAL_H

#include "effect_slot.h"

#include "badger/sound_graph.h"

#include "../core/blocks.h"

typedef enum tb_graph_strip
{
    TB_GRAPH_LEVEL,
    TB_GRAPH_PAN,
    TB_GRAPH_MUTE,
    TB_GRAPH_STRIP_COUNT
} tb_graph_strip;

typedef struct tb_graph_node
{
    tb_sound_node_kind kind;
    const tb_effect_type *type; /* An effect's, or NULL. */
    char name[TB_SOUND_NAME_SIZE];
    size_t first; /* The number of its first parameter. */
} tb_graph_node;

typedef struct tb_graph_connection
{
    size_t from;
    size_t to;
    bool key;
    float delay;
    char name[2 * TB_SOUND_NAME_SIZE + 2];
    size_t first; /* The number of its level. */
} tb_graph_connection;

struct tb_sound_graph
{
    tb_blocks blocks;
    tb_graph_node *nodes;
    size_t node_count;
    size_t node_capacity;
    tb_graph_connection *connections;
    size_t connection_count;
    size_t connection_capacity;
    float *values;
    size_t value_count;
    size_t value_capacity;
};

/* The number of a node, or the count. */
size_t tb_graph_find_node(const tb_sound_graph *graph, const char *name, size_t length);
tb_sound_table tb_graph_node_table(const tb_graph_node *node);
tb_sound_table tb_graph_connection_table(void);

/* Add a node. `type` is NULL for all but an effect. */
tb_sound_graph_result tb_graph_push_node(tb_sound_graph *graph, tb_sound_node_kind kind,
                                         const tb_effect_type *type, const char *name,
                                         size_t length);

/* Write the nodes in an order in which each comes after all that go into it without a delay. */
void tb_graph_order(const tb_sound_graph *graph, size_t *order);

#endif
