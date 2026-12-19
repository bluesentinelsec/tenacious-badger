/* The graph a node editor edits: nodes of arithmetic joined output to
 * input, selected, moved, copied, grouped and evaluated. It knows nothing
 * of the GUI: an editor paints it and tells it what the mouse did. Places
 * are in the graph's own coordinates, which a view zooms and pans. */
#ifndef DEMO_GRAPH_MODEL_H
#define DEMO_GRAPH_MODEL_H

#include "badger/canvas.h"
#include "badger/math.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* What a node does with its inputs. */
typedef enum graph_kind
{
    GRAPH_NUMBER,   /* no input: the number it holds */
    GRAPH_ADD,      /* two inputs: their sum */
    GRAPH_MULTIPLY, /* two inputs: their product */
    GRAPH_NEGATE,   /* one input: it, negated */
    GRAPH_RESULT,   /* one input, no output: what the graph comes to */
    GRAPH_KIND_COUNT
} graph_kind;

#define GRAPH_MOST_INPUTS 2
#define GRAPH_TITLE_SIZE 24

/* A node's shape, in the graph's units. Every node is as wide; it is as
 * tall as its heading and its rows of ports. */
#define GRAPH_NODE_WIDTH 168.0f
#define GRAPH_NODE_HEADING 26.0f
#define GRAPH_NODE_ROW 22.0f
#define GRAPH_NODE_FOOT 8.0f
/* How near a port a point is, to be on it. */
#define GRAPH_PORT_REACH 9.0f
/* A group frames its nodes by this much, under a heading this tall. */
#define GRAPH_GROUP_MARGIN 16.0f
#define GRAPH_GROUP_HEADING 24.0f

typedef struct graph_node
{
    uint32_t id; /* never 0, never given twice */
    graph_kind kind;
    tb_vec2 position; /* its top left */
    char title[GRAPH_TITLE_SIZE];
    float number; /* a GRAPH_NUMBER's */
    /* The node each input is joined to, by its id; 0 for none. A node has
     * one output at most, so a link is the node it leaves and the input
     * it enters. */
    uint32_t inputs[GRAPH_MOST_INPUTS];
    uint32_t group; /* the group it is in; 0 for none */
    bool selected;
    /* What it comes to, by graph_evaluate(): `valued` is false for a node
     * with an input that is not joined, or joined to one without a value. */
    float value;
    bool valued;
    bool feeds; /* some node's input is joined to it, as of graph_evaluate() */
} graph_node;

typedef struct graph_group
{
    uint32_t id;
    char title[GRAPH_TITLE_SIZE];
} graph_group;

typedef struct graph_model
{
    graph_node *nodes; /* in the order they are painted: the last is on top */
    size_t count;
    size_t capacity;
    graph_group *groups;
    size_t group_count;
    size_t group_capacity;
    uint32_t next_id;
    /* Where each id's node is in `nodes`, plus one; 0 for an id that is gone. */
    uint32_t *slots;
    size_t slot_capacity;
    /* What was copied: nodes whose inputs name one another by index plus
     * one, so that they are pasted any number of times. */
    graph_node *copied;
    size_t copied_count;
    uint32_t pastes; /* since the copy: each paste lands further along */
    bool stale;      /* the values are older than the graph_model */
} graph_model;

void graph_init(graph_model *graph);
void graph_free(graph_model *graph);

const char *graph_kind_name(graph_kind kind);
size_t graph_kind_inputs(graph_kind kind);
bool graph_kind_has_output(graph_kind kind);

/* Add a node, its top left at a place; returns its id. */
uint32_t graph_add(graph_model *graph, graph_kind kind, tb_vec2 position);

/* A node by its id; NULL when it is gone. Borrowed until nodes are added
 * or removed. */
graph_node *graph_find(const graph_model *graph, uint32_t id);

/* Where a node and its ports are. */
tb_canvas_rect graph_node_rect(const graph_node *node);
tb_vec2 graph_input_place(const graph_node *node, size_t input);
tb_vec2 graph_output_place(const graph_node *node);

/* What is at a point: the topmost node (0 for none), an input (false for
 * none), the node whose output it is (0), the group whose heading it is. */
uint32_t graph_node_at(const graph_model *graph, tb_vec2 point);
bool graph_input_at(const graph_model *graph, tb_vec2 point, uint32_t *node, size_t *input);
uint32_t graph_output_at(const graph_model *graph, tb_vec2 point);
uint32_t graph_group_at(const graph_model *graph, tb_vec2 point);

/* Join a node's output to an input of another, in place of what the input
 * was joined to. false changes nothing and says why: a node is gone, the
 * first has no output, the second no such input, or the link would make a
 * loop. */
bool graph_connect(graph_model *graph, uint32_t from, uint32_t to, size_t input,
                   const char **reason);
/* Unjoin an input; returns the node it was joined to, 0 for none. */
uint32_t graph_disconnect(graph_model *graph, uint32_t to, size_t input);
size_t graph_link_count(const graph_model *graph);

/* The selection. graph_select_in() selects the nodes a rectangle touches,
 * beside those selected when `add`, in place of them otherwise. */
void graph_select(graph_model *graph, uint32_t id, bool selected);
void graph_select_only(graph_model *graph, uint32_t id);
void graph_select_all(graph_model *graph, bool selected);
size_t graph_select_in(graph_model *graph, tb_canvas_rect rect, bool add);
size_t graph_select_group(graph_model *graph, uint32_t group, bool add);
size_t graph_selected_count(const graph_model *graph);
/* The one node selected; 0 when none or several are. */
uint32_t graph_selected_one(const graph_model *graph);

/* Move the selected nodes; remove them and their links, returning how many. */
void graph_move_selected(graph_model *graph, tb_vec2 by);
size_t graph_remove_selected(graph_model *graph);

/* Copy the selected nodes, and the links among them; paste what was
 * copied as new nodes, selected alone, the copy's top left at a place.
 * Both return how many nodes. */
size_t graph_copy(graph_model *graph);
size_t graph_paste(graph_model *graph, tb_vec2 at);
/* Where a paste lands when nothing says: beside what was copied, further
 * with each paste. */
tb_vec2 graph_paste_place(const graph_model *graph);

/* Put the selected nodes in a new group, taken out of any they were in;
 * returns its id, 0 when nothing is selected. graph_ungroup_selected()
 * takes them out. A group with no node left is gone. */
uint32_t graph_group_selected(graph_model *graph, const char *title);
size_t graph_ungroup_selected(graph_model *graph);
/* The frame of a group about its nodes, heading included; false for a
 * group that is gone. */
bool graph_group_rect(const graph_model *graph, uint32_t group, tb_canvas_rect *rect);

/* What holds every node; a rectangle of nothing for an empty graph. */
tb_canvas_rect graph_bounds(const graph_model *graph);

/* Work out every node's value, when the graph changed since the last time. */
void graph_evaluate(graph_model *graph);

/* Fill an empty graph with `count` nodes in chains that each end in a
 * result, the same for the same seed: enough of them to try an editor. */
void graph_generate(graph_model *graph, size_t count, uint64_t seed);

#endif
