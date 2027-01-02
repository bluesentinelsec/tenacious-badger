/* A graph at work.
 *
 * As an instrument does, a rack moves everything that is set once in TICK frames, counted from when
 * it began, so that blocks change nothing. A program is a graph with the memory of its effects;
 * programs are made and released by the controlling thread, reach the processing thread through
 * `incoming`, which holds one, and come back through `outgoing`. */
#include "sound_graph_internal.h"

#include "badger/assert.h"
#include "badger/platform.h"
#include "badger/str.h"

#include "../audio/dsp/dsp_internal.h"
#include "../sound/event_queue.h"
#include "../sound/returned.h"

#include <math.h>
#include <string.h>

#define TICK ((size_t)TB_EFFECT_MOST_FRAMES)
#define LINE_MARGIN ((size_t)4)
#define SWAP_SECONDS 0.005f
/* What is replaced and goes round for longer than this is cut short. */
#define MOST_RINGING_SECONDS 30.0f
/* What goes round is held to this, 12 dB above full scale, and is nothing below the other. */
#define LOOP_CEILING 4.0f
#define LOOP_FLOOR 1e-6f
#define NO_PORT SIZE_MAX

typedef struct rack_way
{
    size_t from;
    bool key;
    bool loops; /* It has a delay of its own, and is read before what it comes from is made. */
    size_t first;
    tb_ramp gain;
    size_t wait; /* Frames. */
    size_t rest; /* Frames since something went into it. */
    tb_delay_line lines[2];
} rack_way;

typedef struct rack_node
{
    tb_sound_node_kind kind;
    size_t first;
    size_t port; /* Which input or output it is. */
    size_t way_first;
    size_t way_count;
    tb_effect_slot slot;
    tb_ramp gains[2];
    size_t wait; /* Of an output: frames until it is as late as the latest. */
    size_t rest;
    tb_delay_line lines[2];
    bool sounds;
    float sound[2][TB_EFFECT_MOST_FRAMES];
} rack_node;

typedef struct rack_program
{
    tb_returned returned; /* First, as what is handed back has it. */
    tb_sound_graph *graph;
    uint32_t generation;
    float *values;
    const tb_sound_parameter **parameters;
    bool moving;
    rack_node *nodes;
    size_t *order;
    rack_way *ways; /* Those into one node are beside each other. */
    unsigned char *slot_memory;
    float *line_memory;
    size_t line_size;
    size_t latency;
    size_t input_count;
    size_t *ports_before; /* For each node of the graph before it: its port in this one. */
    tb_ramp entering;
    tb_ramp leaving;
    bool cut;
    size_t age; /* Frames since it was replaced. */
    bool quiet;
} rack_program;

struct tb_sound_rack
{
    tb_blocks blocks;
    float rate;
    float smoothing;

    /* The controlling thread's. */
    tb_sound_graph *graph;
    uint32_t generation;
    size_t latency;

    /* Between the two. */
    tb_platform_atomic_pointer incoming;
    tb_platform_atomic_pointer outgoing; /* A list of what was replaced. */
    tb_event_queue queue;
    tb_platform_atomic_u32 ringing;
    tb_platform_atomic_u32 sounds;

    /* The processing thread's. */
    rack_program *now;
    rack_program *old; /* What it was before, ringing out, or NULL. */
    size_t clock;
};

/* ---------------------------------------------------------------------------
 * Programs, made by the controlling thread.
 * ------------------------------------------------------------------------- */

static const float *effect_values(const rack_program *from, const rack_node *node)
{
    return from->values + node->first + TB_EFFECT_SHARED_COUNT;
}

static bool is_bypassed(const rack_program *from, const rack_node *node)
{
    return from->values[node->first + TB_EFFECT_SHARED_BYPASS] > 0.5f;
}

static void describe_values(rack_program *made)
{
    const tb_sound_graph *const graph = made->graph;
    for (size_t index = 0; index < graph->node_count; index++)
    {
        const tb_sound_table table = tb_graph_node_table(&graph->nodes[index]);
        for (size_t at = 0; at < tb_sound_table_count(&table); at++)
        {
            made->parameters[graph->nodes[index].first + at] = tb_sound_table_at(&table, at);
        }
    }
    const tb_sound_table table = tb_graph_connection_table();
    for (size_t index = 0; index < graph->connection_count; index++)
    {
        made->parameters[graph->connections[index].first] = tb_sound_table_at(&table, 0);
    }
}

static void create_nodes(const tb_sound_rack *rack, rack_program *made)
{
    const tb_sound_graph *const graph = made->graph;
    size_t inputs = 0;
    size_t outputs = 0;
    size_t size = 0;
    for (size_t index = 0; index < graph->node_count; index++)
    {
        rack_node *const node = &made->nodes[index];
        node->kind = graph->nodes[index].kind;
        node->first = graph->nodes[index].first;
        node->port = node->kind == TB_SOUND_NODE_INPUT    ? inputs++
                     : node->kind == TB_SOUND_NODE_OUTPUT ? outputs++
                                                          : NO_PORT;
        if (node->kind == TB_SOUND_NODE_EFFECT)
        {
            size += tb_effect_slot_size(graph->nodes[index].type, rack->rate,
                                        effect_values(made, node));
        }
    }
    made->input_count = inputs;
    if (size == 0)
    {
        return;
    }
    made->slot_memory = (unsigned char *)tb_blocks_alloc(&rack->blocks, size);
    size = 0;
    for (size_t index = 0; index < graph->node_count; index++)
    {
        rack_node *const node = &made->nodes[index];
        if (node->kind == TB_SOUND_NODE_EFFECT)
        {
            const float *const values = effect_values(made, node);
            tb_effect_slot_start(&node->slot, graph->nodes[index].type, rack->rate, values,
                                 is_bypassed(made, node), made->slot_memory + size);
            size += tb_effect_slot_size(graph->nodes[index].type, rack->rate, values);
        }
    }
}

static void create_ways(const tb_sound_rack *rack, rack_program *made)
{
    const tb_sound_graph *const graph = made->graph;
    size_t count = 0;
    for (size_t index = 0; index < graph->node_count; index++)
    {
        made->nodes[index].way_first = count;
        for (size_t at = 0; at < graph->connection_count; at++)
        {
            const tb_graph_connection *const way = &graph->connections[at];
            if (way->to != index)
            {
                continue;
            }
            const size_t delay = (size_t)(way->delay * rack->rate + 0.5f);
            made->ways[count] =
                TB_LITERAL(rack_way){.from = way->from,
                                     .key = way->key,
                                     .loops = way->delay > 0.0f,
                                     .first = way->first,
                                     .wait = way->delay > 0.0f && delay < TICK ? TICK : delay};
            count++;
        }
        made->nodes[index].way_count = count - made->nodes[index].way_first;
    }
}

/* Find how late each node is, and have what is early wait for what is late. */
static void align(const tb_sound_rack *rack, rack_program *made)
{
    const size_t node_count = made->graph->node_count;
    size_t *const late = (size_t *)tb_blocks_calloc(&rack->blocks, node_count, sizeof(size_t));
    for (size_t next = 0; next < node_count; next++)
    {
        rack_node *const node = &made->nodes[made->order[next]];
        size_t latest = 0;
        for (size_t at = 0; at < node->way_count; at++)
        {
            const rack_way *const way = &made->ways[node->way_first + at];
            latest = !way->loops && late[way->from] > latest ? late[way->from] : latest;
        }
        for (size_t at = 0; at < node->way_count; at++)
        {
            rack_way *const way = &made->ways[node->way_first + at];
            way->wait = way->loops ? way->wait : latest - late[way->from];
        }
        late[made->order[next]] = latest + node->slot.latency;
        if (node->kind == TB_SOUND_NODE_OUTPUT && latest > made->latency)
        {
            made->latency = latest;
        }
    }
    for (size_t index = 0; index < node_count; index++)
    {
        if (made->nodes[index].kind == TB_SOUND_NODE_OUTPUT)
        {
            made->nodes[index].wait = made->latency - late[index];
        }
    }
    tb_blocks_free(&rack->blocks, late);
}

static size_t line_size(size_t wait)
{
    return wait == 0 ? 0 : wait + LINE_MARGIN;
}

/* Put two lines at a place in the memory for them, silent. Returns where the next may be. */
static size_t place_lines(const rack_program *made, tb_delay_line *lines, size_t *rest, size_t wait,
                          size_t at)
{
    const size_t size = line_size(wait);
    *rest = SIZE_MAX / 2;
    if (size == 0)
    {
        return at;
    }
    tb_delay_line_init(&lines[0], made->line_memory + at, size);
    tb_delay_line_init(&lines[1], made->line_memory + at + size, size);
    return at + 2 * size;
}

static void place_all_lines(rack_program *made)
{
    size_t at = 0;
    for (size_t index = 0; index < made->graph->connection_count; index++)
    {
        rack_way *const way = &made->ways[index];
        at = place_lines(made, way->lines, &way->rest, way->wait, at);
    }
    for (size_t index = 0; index < made->graph->node_count; index++)
    {
        rack_node *const node = &made->nodes[index];
        at = place_lines(made, node->lines, &node->rest, node->wait, at);
    }
}

static void create_lines(const tb_sound_rack *rack, rack_program *made)
{
    size_t size = 0;
    for (size_t index = 0; index < made->graph->connection_count; index++)
    {
        size += 2 * line_size(made->ways[index].wait);
    }
    for (size_t index = 0; index < made->graph->node_count; index++)
    {
        size += 2 * line_size(made->nodes[index].wait);
    }
    made->line_size = size;
    made->line_memory = (float *)tb_blocks_calloc(&rack->blocks, size + 1, sizeof(float));
    place_all_lines(made);
}

/* Which port of this program each input and output of the one before it has, by their names. */
static void match_ports(const tb_sound_rack *rack, rack_program *made, const tb_sound_graph *before)
{
    made->ports_before =
        (size_t *)tb_blocks_calloc(&rack->blocks, before->node_count, sizeof(size_t));
    for (size_t index = 0; index < before->node_count; index++)
    {
        const tb_graph_node *const node = &before->nodes[index];
        const size_t same = tb_graph_find_node(made->graph, node->name, tb_str_length(node->name));
        made->ports_before[index] =
            same < made->graph->node_count && made->graph->nodes[same].kind == node->kind
                ? made->nodes[same].port
                : NO_PORT;
    }
}

static rack_program *program_create(const tb_sound_rack *rack, const tb_sound_graph *graph,
                                    const tb_sound_graph *before, uint32_t generation)
{
    const tb_blocks *const blocks = &rack->blocks;
    rack_program *const made = TB_BLOCKS_NEW(blocks, rack_program);
    made->graph = tb_sound_graph_duplicate(graph, &blocks->allocator);
    made->generation = generation;
    made->values = (float *)tb_blocks_calloc(blocks, graph->value_count, sizeof(float));
    memcpy(made->values, graph->values, graph->value_count * sizeof(float));
    made->parameters = (const tb_sound_parameter **)tb_blocks_calloc(blocks, graph->value_count,
                                                                     sizeof(*made->parameters));
    made->nodes = (rack_node *)tb_blocks_calloc(blocks, graph->node_count, sizeof(*made->nodes));
    made->order = (size_t *)tb_blocks_calloc(blocks, graph->node_count, sizeof(size_t));
    made->ways =
        (rack_way *)tb_blocks_calloc(blocks, graph->connection_count + 1, sizeof(*made->ways));
    made->quiet = true;
    tb_ramp_set(&made->entering, 1.0f);
    tb_ramp_set(&made->leaving, 1.0f);
    tb_graph_order(made->graph, made->order);
    describe_values(made);
    create_nodes(rack, made);
    create_ways(rack, made);
    align(rack, made);
    create_lines(rack, made);
    match_ports(rack, made, before);
    return made;
}

static void program_destroy(const tb_blocks *blocks, rack_program *made)
{
    if (made == NULL)
    {
        return;
    }
    tb_sound_graph_destroy(made->graph);
    tb_blocks_free(blocks, made->values);
    tb_blocks_free(blocks, made->parameters);
    tb_blocks_free(blocks, made->nodes);
    tb_blocks_free(blocks, made->order);
    tb_blocks_free(blocks, made->ways);
    tb_blocks_free(blocks, made->slot_memory);
    tb_blocks_free(blocks, made->line_memory);
    tb_blocks_free(blocks, made->ports_before);
    tb_blocks_free(blocks, made);
}

static bool has_same_fixed(const tb_sound_graph *one, const tb_sound_graph *other,
                           const tb_graph_node *node)
{
    for (size_t at = 0; node->type != NULL && at < node->type->parameter_count; at++)
    {
        const size_t value = node->first + TB_EFFECT_SHARED_COUNT + at;
        if (node->type->parameters[at].fixed && one->values[value] != other->values[value])
        {
            return false;
        }
    }
    return true;
}

/* Whether two graphs differ in no more than what moves. */
static bool is_same_shape(const tb_sound_graph *one, const tb_sound_graph *other)
{
    if (one->node_count != other->node_count || one->connection_count != other->connection_count)
    {
        return false;
    }
    for (size_t index = 0; index < one->node_count; index++)
    {
        const tb_graph_node *const left = &one->nodes[index];
        const tb_graph_node *const right = &other->nodes[index];
        if (left->kind != right->kind || left->type != right->type || left->first != right->first ||
            memcmp(left->name, right->name, sizeof(left->name)) != 0 ||
            !has_same_fixed(one, other, left))
        {
            return false;
        }
    }
    for (size_t index = 0; index < one->connection_count; index++)
    {
        const tb_graph_connection *const left = &one->connections[index];
        const tb_graph_connection *const right = &other->connections[index];
        if (left->from != right->from || left->to != right->to || left->key != right->key ||
            left->delay != right->delay || left->first != right->first)
        {
            return false;
        }
    }
    return true;
}

/* ---------------------------------------------------------------------------
 * Processing.
 * ------------------------------------------------------------------------- */

/* The gain of a fader, whose lowest place is silence. */
static float fader_gain(float level)
{
    return level <= -60.0f ? 0.0f : tb_dsp_gain(level);
}

static void move_to(tb_ramp *ramp, float target, bool at_once)
{
    if (at_once || (double)target != ramp->value)
    {
        tb_ramp_to(ramp, target, at_once ? 0 : TICK);
    }
}

static void smooth_values(const tb_sound_rack *rack, rack_program *from)
{
    bool moving = false;
    for (size_t index = 0; from->moving && index < from->graph->value_count; index++)
    {
        const float target = from->graph->values[index];
        if (from->values[index] != target)
        {
            from->values[index] = tb_sound_parameter_approach(
                from->parameters[index], from->values[index], target, rack->smoothing);
            moving = true;
        }
    }
    from->moving = moving;
}

static void tick_program(const tb_sound_rack *rack, rack_program *from, bool at_once)
{
    const bool moved = from->moving || at_once;
    smooth_values(rack, from);
    for (size_t index = 0; index < from->graph->node_count; index++)
    {
        rack_node *const node = &from->nodes[index];
        const float *const values = from->values + node->first;
        if (node->kind == TB_SOUND_NODE_EFFECT)
        {
            tb_effect_slot_bypass(&node->slot, is_bypassed(from, node));
            continue;
        }
        if (!moved)
        {
            continue;
        }
        const float pan = values[TB_GRAPH_PAN];
        const float gain = values[TB_GRAPH_MUTE] > 0.5f ? 0.0f : fader_gain(values[TB_GRAPH_LEVEL]);
        move_to(&node->gains[0], pan > 0.0f ? gain * (1.0f - pan) : gain, at_once);
        move_to(&node->gains[1], pan < 0.0f ? gain * (1.0f + pan) : gain, at_once);
    }
    for (size_t index = 0; moved && index < from->graph->connection_count; index++)
    {
        rack_way *const way = &from->ways[index];
        move_to(&way->gain, fader_gain(from->values[way->first]), at_once);
    }
}

static bool has_sound(const float *left, const float *right, size_t count)
{
    return tb_dsp_peak(left, count) > 0.0f || tb_dsp_peak(right, count) > 0.0f;
}

/* Multiply by a ramp, or by where it stays. */
static void apply_gain(tb_ramp *gain, float *samples, size_t count)
{
    if (gain->left > 0)
    {
        tb_ramp_apply(gain, samples, count);
    }
    else if (gain->value != 1.0)
    {
        tb_dsp_scale(samples, (float)gain->value, count);
    }
}

/* What comes out of two lines as frames go in. Returns false once nothing is in them. */
static bool wait_in_line(tb_delay_line *lines, size_t *rest, size_t wait, bool sounds,
                         const float *const *in, float (*out)[TB_EFFECT_MOST_FRAMES], size_t count)
{
    *rest = sounds ? 0 : *rest;
    if (*rest > wait + TICK)
    {
        return false;
    }
    *rest += sounds ? 0 : count;
    for (size_t frame = 0; frame < count; frame++)
    {
        for (size_t side = 0; side < 2; side++)
        {
            tb_delay_line_write(&lines[side], in[side][frame]);
            out[side][frame] = tb_delay_line_read(&lines[side], wait + 1);
        }
    }
    return true;
}

/* Add what comes by a way. */
static void add_way(const rack_program *from, rack_way *way, float (*to)[TB_EFFECT_MOST_FRAMES],
                    size_t count)
{
    const rack_node *const source = &from->nodes[way->from];
    const float *const now[2] = {source->sound[0], source->sound[1]};
    float held[2][TB_EFFECT_MOST_FRAMES] = {{0}};
    const bool is_held = way->loops || way->wait > 0;
    const float *const left = is_held ? held[0] : source->sound[0];
    const float *const right = is_held ? held[1] : source->sound[1];
    float gains[TB_EFFECT_MOST_FRAMES] = {0};
    bool sounds = source->sounds;
    TB_ASSERT(left != NULL && right != NULL);
    if (way->loops)
    {
        sounds = way->rest <= way->wait + TICK;
        for (size_t frame = 0; sounds && frame < count; frame++)
        {
            held[0][frame] = tb_delay_line_read(&way->lines[0], way->wait - frame);
            held[1][frame] = tb_delay_line_read(&way->lines[1], way->wait - frame);
        }
    }
    else if (way->wait > 0)
    {
        sounds = wait_in_line(way->lines, &way->rest, way->wait, source->sounds, now, held, count);
    }
    if (way->gain.left > 0)
    {
        /* It moves whether or not anything sounds, so that blocks change nothing. */
        tb_ramp_render(&way->gain, gains, count);
        for (size_t frame = 0; sounds && frame < count; frame++)
        {
            to[0][frame] += left[frame] * gains[frame];
            to[1][frame] += right[frame] * gains[frame];
        }
        return;
    }
    if (sounds)
    {
        tb_dsp_mix(to[0], left, (float)way->gain.value, count);
        tb_dsp_mix(to[1], right, (float)way->gain.value, count);
    }
}

/* Keep what goes round for when it comes back. */
static void feed_loop(const rack_program *from, rack_way *way, size_t count)
{
    const rack_node *const source = &from->nodes[way->from];
    if (!source->sounds && way->rest > way->wait + TICK)
    {
        return;
    }
    way->rest = source->sounds ? 0 : way->rest + count;
    for (size_t frame = 0; frame < count; frame++)
    {
        for (size_t side = 0; side < 2; side++)
        {
            const double held = tb_dsp_within((double)source->sound[side][frame],
                                              (double)-LOOP_CEILING, (double)LOOP_CEILING);
            tb_delay_line_write(&way->lines[side],
                                fabs(held) < (double)LOOP_FLOOR ? 0.0f : (float)held);
        }
    }
}

/* What a program is given to process. */
typedef struct rack_work
{
    const tb_sound_in *inputs;
    size_t input_count;
    const tb_sound_out *outputs;
    size_t output_count;
    size_t at;
    size_t count;
} rack_work;

static void take_input(const rack_work *now, rack_node *node, const float *entering)
{
    const float *const left = node->port < now->input_count ? now->inputs[node->port].left : NULL;
    const float *const right = node->port < now->input_count ? now->inputs[node->port].right : NULL;
    const float *const sides[2] = {left, right};
    for (size_t side = 0; side < 2; side++)
    {
        if (sides[side] == NULL)
        {
            continue;
        }
        memcpy(node->sound[side], sides[side] + now->at, now->count * sizeof(float));
        (void)tb_dsp_clean(node->sound[side], now->count);
        if (entering != NULL)
        {
            tb_dsp_multiply(node->sound[side], entering, now->count);
        }
    }
}

static void give_output(const rack_work *now, rack_node *node, const float *leaving)
{
    const float *const now_sounding[2] = {node->sound[0], node->sound[1]};
    float held[2][TB_EFFECT_MOST_FRAMES] = {{0}};
    bool sounds = node->sounds;
    if (node->wait > 0)
    {
        sounds = wait_in_line(node->lines, &node->rest, node->wait, node->sounds, now_sounding,
                              held, now->count);
    }
    if (!sounds || node->port >= now->output_count)
    {
        return;
    }
    float *const sides[2] = {now->outputs[node->port].left, now->outputs[node->port].right};
    for (size_t side = 0; side < 2; side++)
    {
        const float *const in = node->wait > 0 ? held[side] : node->sound[side];
        TB_ASSERT(in != NULL);
        for (size_t frame = 0; sides[side] != NULL && frame < now->count; frame++)
        {
            sides[side][now->at + frame] += in[frame] * (leaving == NULL ? 1.0f : leaving[frame]);
        }
    }
}

static void process_effect(rack_program *from, rack_node *node, size_t clock, size_t count)
{
    float keys[2][TB_EFFECT_MOST_FRAMES] = {{0}};
    bool keyed = false;
    for (size_t at = 0; at < node->way_count; at++)
    {
        rack_way *const way = &from->ways[node->way_first + at];
        add_way(from, way, way->key ? keys : node->sound, count);
        keyed = keyed || way->key;
    }
    tb_effect_slot_process(&node->slot, effect_values(from, node), clock, keyed ? keys[0] : NULL,
                           keyed ? keys[1] : NULL, node->sound[0], node->sound[1], count);
}

static bool is_resting(const rack_program *from)
{
    for (size_t index = 0; index < from->graph->node_count; index++)
    {
        const rack_node *const node = &from->nodes[index];
        if (node->sounds || (node->kind == TB_SOUND_NODE_EFFECT && !node->slot.asleep) ||
            (node->wait > 0 && node->rest <= node->wait + TICK))
        {
            return false;
        }
    }
    for (size_t index = 0; index < from->graph->connection_count; index++)
    {
        const rack_way *const way = &from->ways[index];
        if (way->wait > 0 && way->rest <= way->wait + TICK)
        {
            return false;
        }
    }
    return true;
}

/* Some frames within a tick. */
static void process_program(rack_program *from, const rack_work *now, size_t clock)
{
    float entering[TB_EFFECT_MOST_FRAMES] = {0};
    float leaving[TB_EFFECT_MOST_FRAMES] = {0};
    const bool enters = from->entering.left > 0 || from->entering.value < 1.0;
    const bool leaves = from->leaving.left > 0 || from->leaving.value < 1.0;
    tb_ramp_render(&from->entering, entering, now->count);
    tb_ramp_render(&from->leaving, leaving, now->count);
    for (size_t next = 0; next < from->graph->node_count; next++)
    {
        rack_node *const node = &from->nodes[from->order[next]];
        tb_dsp_clear(node->sound[0], now->count);
        tb_dsp_clear(node->sound[1], now->count);
        if (node->kind == TB_SOUND_NODE_EFFECT)
        {
            process_effect(from, node, clock, now->count);
        }
        else
        {
            for (size_t at = 0; at < node->way_count; at++)
            {
                add_way(from, &from->ways[node->way_first + at], node->sound, now->count);
            }
            if (node->kind == TB_SOUND_NODE_INPUT)
            {
                take_input(now, node, enters ? entering : NULL);
            }
            apply_gain(&node->gains[0], node->sound[0], now->count);
            apply_gain(&node->gains[1], node->sound[1], now->count);
        }
        node->sounds = has_sound(node->sound[0], node->sound[1], now->count);
        if (node->kind == TB_SOUND_NODE_OUTPUT)
        {
            give_output(now, node, leaves ? leaving : NULL);
        }
    }
    for (size_t index = 0; index < from->graph->connection_count; index++)
    {
        if (from->ways[index].loops)
        {
            feed_loop(from, &from->ways[index], now->count);
        }
    }
    from->quiet = is_resting(from);
}

static size_t swap_frames(const tb_sound_rack *rack)
{
    return (size_t)(SWAP_SECONDS * rack->rate) + 1;
}

static void cut_short(const tb_sound_rack *rack, rack_program *from)
{
    if (!from->cut)
    {
        from->cut = true;
        tb_ramp_to(&from->leaving, 0.0f, swap_frames(rack));
    }
}

/* Take up a graph that was given. */
static void take_up(tb_sound_rack *rack)
{
    rack_program *const given = (rack_program *)tb_platform_atomic_pointer_load(&rack->incoming);
    if (given == NULL)
    {
        return;
    }
    if (is_same_shape(given->graph, rack->now->graph))
    {
        tb_sound_graph *const before = rack->now->graph;
        rack->now->graph = given->graph;
        rack->now->generation = given->generation;
        rack->now->moving = true;
        given->graph = before;
        tb_returned_add(&rack->outgoing, &given->returned);
        tb_platform_atomic_pointer_store(&rack->incoming, NULL);
        return;
    }
    if (rack->old != NULL)
    {
        cut_short(rack, rack->old);
        return;
    }
    rack->old = rack->now;
    rack->now = given;
    for (size_t index = 0; index < rack->old->graph->node_count; index++)
    {
        rack->old->nodes[index].port = given->ports_before[index];
    }
    /* What comes in leaves the one as it enters the other, so that the two add up to it. */
    tb_ramp_to(&rack->old->entering, 0.0f, swap_frames(rack));
    tb_ramp_set(&given->entering, 0.0f);
    tb_ramp_to(&given->entering, 1.0f, swap_frames(rack));
    tick_program(rack, given, true);
    tb_platform_atomic_u32_store(&rack->ringing, 1);
    tb_platform_atomic_pointer_store(&rack->incoming, NULL);
}

static void happen(tb_sound_rack *rack, const tb_music_event *event)
{
    rack_program *const now = rack->now;
    if (event->kind == TB_MUSIC_PARAMETER && event->index < now->graph->value_count &&
        !now->parameters[event->index]->fixed)
    {
        now->graph->values[event->index] =
            tb_sound_parameter_keep(now->parameters[event->index], event->value);
        now->moving = true;
    }
}

static void take_events(tb_sound_rack *rack)
{
    for (const tb_sent_event *next = tb_event_queue_next(&rack->queue); next != NULL;
         next = tb_event_queue_next(&rack->queue))
    {
        if ((int32_t)(rack->now->generation - next->generation) < 0)
        {
            break; /* For a graph that is not taken up yet. */
        }
        if (next->generation == rack->now->generation)
        {
            happen(rack, &next->event);
        }
        tb_event_queue_take(&rack->queue);
    }
}

static void process_old(tb_sound_rack *rack, const rack_work *now)
{
    rack_program *const old = rack->old;
    const bool is_cut = old->cut && old->leaving.left <= now->count;
    const bool is_out = old->entering.left <= now->count;
    process_program(old, now, rack->clock);
    old->age += now->count;
    if ((float)old->age > MOST_RINGING_SECONDS * rack->rate)
    {
        cut_short(rack, old);
    }
    if (is_cut || (is_out && old->quiet))
    {
        tb_returned_add(&rack->outgoing, &old->returned);
        rack->old = NULL;
        tb_platform_atomic_u32_store(&rack->ringing, 0);
    }
}

void tb_sound_rack_process(tb_sound_rack *rack, const tb_music_event *events, size_t event_count,
                           const tb_sound_in *inputs, size_t input_count,
                           const tb_sound_out *outputs, size_t output_count, size_t frames)
{
    TB_ASSERT(rack != NULL);
    TB_ASSERT(events != NULL || event_count == 0);
    TB_ASSERT(inputs != NULL || input_count == 0);
    TB_ASSERT(outputs != NULL || output_count == 0);
    rack_work now = {.inputs = inputs,
                     .input_count = input_count,
                     .outputs = outputs,
                     .output_count = output_count};
    size_t next = 0;
    take_up(rack);
    take_events(rack);
    for (size_t index = 0; index < output_count; index++)
    {
        if (outputs[index].left != NULL)
        {
            tb_dsp_clear(outputs[index].left, frames);
        }
        if (outputs[index].right != NULL)
        {
            tb_dsp_clear(outputs[index].right, frames);
        }
    }
    while (now.at < frames)
    {
        while (next < event_count && events[next].frame <= now.at)
        {
            happen(rack, &events[next]);
            next++;
        }
        if (rack->clock == 0)
        {
            tick_program(rack, rack->now, false);
            if (rack->old != NULL)
            {
                tick_program(rack, rack->old, false);
            }
        }
        now.count = TICK - rack->clock;
        now.count = now.count < frames - now.at ? now.count : frames - now.at;
        if (next < event_count && events[next].frame - now.at < now.count)
        {
            now.count = events[next].frame - now.at;
        }
        process_program(rack->now, &now, rack->clock);
        if (rack->old != NULL)
        {
            process_old(rack, &now);
        }
        rack->clock = (rack->clock + now.count) % TICK;
        now.at += now.count;
    }
    for (; next < event_count; next++)
    {
        happen(rack, &events[next]);
    }
    tb_platform_atomic_u32_store(&rack->sounds, rack->old != NULL || !rack->now->quiet ? 1u : 0u);
}

static void forget(const tb_sound_rack *rack, rack_program *from)
{
    memcpy(from->values, from->graph->values, from->graph->value_count * sizeof(float));
    memset(from->line_memory, 0, from->line_size * sizeof(float));
    place_all_lines(from);
    for (size_t index = 0; index < from->graph->node_count; index++)
    {
        rack_node *const node = &from->nodes[index];
        node->sounds = false;
        if (node->kind == TB_SOUND_NODE_EFFECT)
        {
            node->slot.bypassed = is_bypassed(from, node);
            tb_effect_slot_reset(&node->slot, effect_values(from, node));
        }
    }
    from->quiet = true;
    tick_program(rack, from, true);
}

void tb_sound_rack_reset(tb_sound_rack *rack)
{
    TB_ASSERT(rack != NULL);
    forget(rack, rack->now);
    tb_ramp_set(&rack->now->entering, 1.0f);
    if (rack->old != NULL)
    {
        forget(rack, rack->old);
        tb_ramp_set(&rack->old->entering, 0.0f);
    }
    rack->clock = 0;
    tb_event_queue_empty(&rack->queue);
    tb_platform_atomic_u32_store(&rack->sounds, 0);
}

/* ---------------------------------------------------------------------------
 * The controlling thread's.
 * ------------------------------------------------------------------------- */

tb_sound_graph_result tb_sound_rack_create(const tb_sound_graph *graph, float rate,
                                           const tb_allocator *allocator, tb_sound_rack **rack)
{
    TB_ASSERT(graph != NULL);
    TB_ASSERT(rack != NULL);
    *rack = NULL;
    if (!(rate >= 8000.0f && rate <= 192000.0f))
    {
        return TB_SOUND_GRAPH_INVALID;
    }
    const tb_blocks blocks = tb_blocks_make(allocator);
    tb_sound_rack *const made = TB_BLOCKS_NEW(&blocks, tb_sound_rack);
    made->blocks = blocks;
    made->rate = rate;
    made->smoothing = 1.0f - expf(-(float)TICK / (TB_EFFECT_SMOOTH_SECONDS * rate));
    made->graph = tb_sound_graph_duplicate(graph, &blocks.allocator);
    made->now = program_create(made, graph, graph, 0);
    made->latency = made->now->latency;
    tick_program(made, made->now, true);
    *rack = made;
    return TB_SOUND_GRAPH_OK;
}

static void release_returned(tb_sound_rack *rack)
{
    tb_returned *next = tb_returned_take(&rack->outgoing);
    while (next != NULL)
    {
        rack_program *const done = (rack_program *)next;
        next = next->next;
        program_destroy(&rack->blocks, done);
    }
}

void tb_sound_rack_destroy(tb_sound_rack *rack)
{
    if (rack == NULL)
    {
        return;
    }
    const tb_blocks blocks = rack->blocks;
    release_returned(rack);
    program_destroy(&blocks, (rack_program *)tb_platform_atomic_pointer_load(&rack->incoming));
    program_destroy(&blocks, rack->now);
    program_destroy(&blocks, rack->old);
    tb_sound_graph_destroy(rack->graph);
    tb_blocks_free(&blocks, rack);
}

size_t tb_sound_rack_inputs(const tb_sound_rack *rack)
{
    TB_ASSERT(rack != NULL);
    return rack->now->input_count;
}

const tb_sound_graph *tb_sound_rack_get_graph(const tb_sound_rack *rack)
{
    TB_ASSERT(rack != NULL);
    return rack->graph;
}

bool tb_sound_rack_set(tb_sound_rack *rack, size_t index, float value)
{
    TB_ASSERT(rack != NULL);
    TB_ASSERT(index < rack->graph->value_count);
    const tb_sound_parameter *const parameter = tb_sound_graph_parameter(rack->graph, index, NULL);
    const float kept = tb_sound_parameter_keep(parameter, value);
    const tb_music_event event = tb_music_parameter(0, (uint32_t)index, kept);
    if (parameter->fixed || !tb_event_queue_send(&rack->queue, &event, rack->generation))
    {
        return false;
    }
    rack->graph->values[index] = kept;
    return true;
}

tb_sound_graph_result tb_sound_rack_replace(tb_sound_rack *rack, const tb_sound_graph *graph)
{
    TB_ASSERT(rack != NULL);
    TB_ASSERT(graph != NULL);
    release_returned(rack);
    if (tb_platform_atomic_pointer_load(&rack->incoming) != NULL)
    {
        return TB_SOUND_GRAPH_BUSY;
    }
    /* Copied before the old one goes, since a caller may give the rack its own. */
    tb_sound_graph *const kept = tb_sound_graph_duplicate(graph, &rack->blocks.allocator);
    rack->generation++;
    rack_program *const made = program_create(rack, kept, rack->graph, rack->generation);
    tb_sound_graph_destroy(rack->graph);
    rack->graph = kept;
    rack->latency = made->latency;
    tb_platform_atomic_pointer_store(&rack->incoming, made);
    return TB_SOUND_GRAPH_OK;
}

size_t tb_sound_rack_latency(const tb_sound_rack *rack)
{
    TB_ASSERT(rack != NULL);
    return rack->latency;
}

void tb_sound_rack_get_status(const tb_sound_rack *rack, tb_sound_rack_status *status)
{
    TB_ASSERT(rack != NULL);
    TB_ASSERT(status != NULL);
    *status = TB_LITERAL(tb_sound_rack_status){
        .dropped = tb_platform_atomic_size_load(&rack->queue.dropped),
        .silent = tb_platform_atomic_u32_load(&rack->sounds) == 0,
        .settled = tb_platform_atomic_pointer_load(&rack->incoming) == NULL &&
                   tb_platform_atomic_u32_load(&rack->ringing) == 0};
}
