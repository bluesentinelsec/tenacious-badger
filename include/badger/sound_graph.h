/** @file sound_graph.h
 * @brief Routing: where each sound goes, through which effects, and into what.
 *
 * - A **graph** (#tb_sound_graph) is a mixer as data: inputs, effects, buses and outputs, and the
 *   connections between them. It is made in code or read from JSON.
 * - A **rack** (#tb_sound_rack) is a graph at work. It is given the sound of the inputs and writes
 *   that of the outputs.
 *
 * Every graph has an output called `master`. More outputs are stems. An effect that several share
 * is connected from each of them, by as much as each sends. A key connection is a side chain.
 *
 * @code
 * static const char *const strip[] = {"equalizer", "compressor"};
 * tb_sound_graph *graph = tb_sound_graph_create(NULL);
 * tb_sound_graph_add_channel(graph, types, "lead", strip, 2, "master");
 * tb_sound_graph_add_effect(graph, types, "reverb", "room");
 * tb_sound_graph_send(graph, "lead", "room", -12.0f);
 * tb_sound_graph_send(graph, "room", "master", 0.0f);
 * tb_sound_rack_create(graph, 48000.0f, NULL, &rack);
 * tb_sound_rack_process(rack, NULL, 0, inputs, 1, outputs, 1, frames);
 * @endcode
 *
 * What goes round without a delay has no answer, and is refused. A connection with a delay may
 * close a loop. Where one way to a place is later than another, because of an effect that is late,
 * the others wait for it, so that they arrive together.
 *
 * @par Threading
 * A graph is externally synchronized, and may be read by any number of threads while none changes
 * it. A rack has two sides: **one thread processes**, which may be an audio callback, and **one
 * controls**, with the functions that say so. They run at the same time. Processing allocates
 * nothing, waits for nothing and reads no file.
 */
#ifndef TB_SOUND_GRAPH_H
#define TB_SOUND_GRAPH_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/music_event.h"
#include "badger/sound_effect.h"
#include "badger/sound_parameter.h"
#include "badger/stream.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief What happened, or why not. */
typedef enum tb_sound_graph_result
{
    TB_SOUND_GRAPH_OK,           /**< Success. */
    TB_SOUND_GRAPH_INVALID,      /**< A name, a value, a rate or a connection that cannot be. */
    TB_SOUND_GRAPH_DUPLICATE,    /**< The name is taken, or the two are connected so already. */
    TB_SOUND_GRAPH_NOT_FOUND,    /**< No node, connection or type of the name. */
    TB_SOUND_GRAPH_CYCLE,        /**< It would close a loop without a delay. */
    TB_SOUND_GRAPH_MALFORMED,    /**< A file is not a graph: its error says where. */
    TB_SOUND_GRAPH_UNSUPPORTED,  /**< A file is newer than this engine, or than a type it names. */
    TB_SOUND_GRAPH_TOO_LARGE,    /**< A file, or what it asks for, is over a limit. */
    TB_SOUND_GRAPH_BUSY,         /**< The last graph given is not taken up yet. */
    TB_SOUND_GRAPH_OUTPUT_FAILED /**< A stream refused what was written. */
} tb_sound_graph_result;

/** @brief The name of a result. @param result One. @return As `"ok"`; static, never NULL. */
TB_API const char *tb_sound_graph_result_name(tb_sound_graph_result result);

/** @name Graphs
 * @{ */

/** @brief The most nodes of a graph. */
#define TB_SOUND_GRAPH_MOST_NODES 1024
/** @brief The most connections of a graph. */
#define TB_SOUND_GRAPH_MOST_CONNECTIONS 4096

/** @brief What a node is. */
typedef enum tb_sound_node_kind
{
    TB_SOUND_NODE_INPUT,  /**< Where sound comes from: nothing is connected to it. */
    TB_SOUND_NODE_BUS,    /**< Where sounds meet. */
    TB_SOUND_NODE_EFFECT, /**< What changes the sounds that meet in it. */
    TB_SOUND_NODE_OUTPUT  /**< Where sound goes to. It may be connected from as a bus may. */
} tb_sound_node_kind;

/** @brief A mixer as data. */
typedef struct tb_sound_graph tb_sound_graph;

/** @brief A way for sound. */
typedef struct tb_sound_connection
{
    const char *from; /**< The node it leaves. */
    const char *to;   /**< The node it enters. */
    float level;      /**< Decibels, -60 to 12: how much of it. */
    bool key;         /**< It is what a keyed effect listens to, and not what it changes. */
    float delay;      /**< Seconds, to 2; 0 for none. With one, it may close a loop: it is then at
                         least 32 frames, and holds what goes round to 12 dB above full scale. */
} tb_sound_connection;

/** @brief Make a graph with one node: its output, `master`. @param allocator Where its memory comes
 * from, copied; NULL is the engine's heap.
 * @return The caller's, never NULL; release it with tb_sound_graph_destroy().
 * @par Errors Running out of memory ends the process. */
TB_API tb_sound_graph *tb_sound_graph_create(const tb_allocator *allocator);

/** @brief Release a graph. Racks made of it go on. @param graph It, or NULL. */
TB_API void tb_sound_graph_destroy(tb_sound_graph *graph);

/** @brief Copy a graph. @param graph Required. @param allocator As tb_sound_graph_create().
 * @return The caller's, never NULL; release it with tb_sound_graph_destroy(). */
TB_API tb_sound_graph *tb_sound_graph_duplicate(const tb_sound_graph *graph,
                                                const tb_allocator *allocator);

/** @brief Add an input, a bus or an output. A rack is given inputs and outputs in the order that
 * they are added. @param graph Required. @param kind Not an effect. @param name `a-z 0-9 _`, and no
 * other node's. @return OK, INVALID, DUPLICATE or TOO_LARGE. */
TB_API tb_sound_graph_result tb_sound_graph_add(tb_sound_graph *graph, tb_sound_node_kind kind,
                                                const char *name);

/** @brief Add an effect. @param graph Required. @param types Required. @param type Its type.
 * @param name As tb_sound_graph_add(). @return As there, or NOT_FOUND for the type. */
TB_API tb_sound_graph_result tb_sound_graph_add_effect(tb_sound_graph *graph,
                                                       const tb_effect_types *types,
                                                       const char *type, const char *name);

/** @brief Connect two nodes. @param graph Required. @param connection Required.
 * @return OK; NOT_FOUND for a name; INVALID for a value out of range, a way into an input, or a key
 * of what has none; DUPLICATE; CYCLE; or TOO_LARGE. */
TB_API tb_sound_graph_result tb_sound_graph_connect(tb_sound_graph *graph,
                                                    const tb_sound_connection *connection);

/** @brief Connect two nodes, with neither a key nor a delay. The primitive is
 * tb_sound_graph_connect(). @param graph Required. @param from One. @param to The other.
 * @param level Decibels. @return OK, or why not, as tb_sound_graph_connect(): NOT_FOUND, INVALID,
 * DUPLICATE, CYCLE or TOO_LARGE. */
TB_API tb_sound_graph_result tb_sound_graph_send(tb_sound_graph *graph, const char *from,
                                                 const char *to, float level);

/** @brief Add a mixer's channel: an input, effects one after another, and a bus with the channel's
 * name, its fader, which goes to another node. The input is called `<name>_in` and each effect
 * `<name>_<type>`. It is made of the functions above and nothing else.
 * @param graph Required. @param types Required. @param name The channel's.
 * @param effects Names of types, each of them once. @param effect_count How many; 0 for none.
 * @param into Where it goes: `"master"`. @return As they do, with nothing added unless OK. */
TB_API tb_sound_graph_result tb_sound_graph_add_channel(tb_sound_graph *graph,
                                                        const tb_effect_types *types,
                                                        const char *name,
                                                        const char *const *effects,
                                                        size_t effect_count, const char *into);

/** @brief Take a node out, and every connection of it. Parameters after them change their numbers.
 * @param graph Required. @param name Not `master`. @return OK, NOT_FOUND or INVALID. */
TB_API tb_sound_graph_result tb_sound_graph_remove(tb_sound_graph *graph, const char *name);

/** @brief Take a connection out. Parameters after it change their numbers. @param graph Required.
 * @param from One node. @param to The other. @param key Whether it is the key's.
 * @return OK or NOT_FOUND. */
TB_API tb_sound_graph_result tb_sound_graph_disconnect(tb_sound_graph *graph, const char *from,
                                                       const char *to, bool key);

/** @brief How many nodes there are. @param graph Required. @return At least 1. */
TB_API size_t tb_sound_graph_nodes(const tb_sound_graph *graph);

/** @brief A node. @param graph Required. @param node Below the count. @param[out] name Optional;
 * the graph's own, until it is changed. @param[out] type Optional; an effect's, and NULL for
 * others; owned by its registry, and valid as long as that is.
 * @return Its kind. */
TB_API tb_sound_node_kind tb_sound_graph_node(const tb_sound_graph *graph, size_t node,
                                              const char **name, const tb_effect_type **type);

/** @brief How many connections there are. @param graph Required. @return The count. */
TB_API size_t tb_sound_graph_connections(const tb_sound_graph *graph);

/** @brief A connection. @param graph Required. @param connection Below the count.
 * @return It, as its level is now; its names are the graph's own, until it is changed. */
TB_API tb_sound_connection tb_sound_graph_connection(const tb_sound_graph *graph,
                                                     size_t connection);

/** @brief How many parameters a graph has, of its nodes and connections in the order that they were
 * added. An input, a bus and an output have `level`, `pan` and `mute`; an effect `bypass` and its
 * type's; a connection `level`. @param graph Required. @return The count. */
TB_API size_t tb_sound_graph_parameter_count(const tb_sound_graph *graph);

/** @brief Describe a parameter. @param graph Required. @param index Below the count.
 * @param[out] part Optional; whose it is: a node's name, or `"lead>room"` of a connection, with
 * `"lead>>room"` of a key's; owned by the graph, and valid until that is changed. @return Its
 * description; static, or its type's; never NULL. */
TB_API const tb_sound_parameter *tb_sound_graph_parameter(const tb_sound_graph *graph, size_t index,
                                                          const char **part);

/** @brief Find a parameter by its name. @param graph Required. @param name As `"room.decay"` or
 * `"lead>room.level"`. @return Its number, or the count for none. */
TB_API size_t tb_sound_graph_find(const tb_sound_graph *graph, const char *name);

/** @brief The value of a parameter. @param graph Required. @param index Below the count.
 * @return It. */
TB_API float tb_sound_graph_get(const tb_sound_graph *graph, size_t index);

/** @brief Set a parameter, to the nearest value it takes. @param graph Required.
 * @param index Below the count. @param value Any. */
TB_API void tb_sound_graph_set(tb_sound_graph *graph, size_t index, float value);

/** @brief Read a graph. @param types Required; the types it may name. @param text JSON.
 * @param length Bytes of it. @param allocator As tb_sound_graph_create().
 * @param[out] graph Required; the caller's. @param[out] error Optional; where and why it was
 * refused. @return OK, MALFORMED, NOT_FOUND, CYCLE, UNSUPPORTED or TOO_LARGE.
 * @par Errors Running out of memory ends the process. */
TB_API tb_sound_graph_result tb_sound_graph_load(const tb_effect_types *types, const char *text,
                                                 size_t length, const tb_allocator *allocator,
                                                 tb_sound_graph **graph,
                                                 tb_sound_file_error *error);

/** @brief Write a graph as JSON. @param graph Required. @param sink Required.
 * @return OK, or OUTPUT_FAILED. */
TB_API tb_sound_graph_result tb_sound_graph_save(const tb_sound_graph *graph, tb_stream *sink);
/** @} */

/** @name Racks
 * @{ */

/** @brief A graph at work. */
typedef struct tb_sound_rack tb_sound_rack;

/** @brief The sound of an input. Either may be NULL for silence. */
typedef struct tb_sound_in
{
    const float *left;  /**< Read. */
    const float *right; /**< Read. */
} tb_sound_in;

/** @brief Where the sound of an output goes. Either may be NULL for nowhere. */
typedef struct tb_sound_out
{
    float *left;  /**< Written. */
    float *right; /**< Written. */
} tb_sound_out;

/** @brief What a rack is doing. */
typedef struct tb_sound_rack_status
{
    size_t dropped; /**< Parameters moved by tb_sound_rack_set() that found no room. */
    bool silent;    /**< Nothing sounds, and nothing will until an input does. */
    bool settled;   /**< The last graph given is at work, and the one before it has died away. */
} tb_sound_rack_status;

/** @brief Put a graph to work. @param graph Required; copied. @param rate Frames a second, 8000 to
 * 192000. @param allocator Where its memory comes from, copied; NULL is the engine's heap. It is
 * never called by processing. @param[out] rack Required; the caller's, to release with
 * tb_sound_rack_destroy().
 * @return OK, or INVALID for a rate. @par Errors Running out of memory ends the process. */
TB_API tb_sound_graph_result tb_sound_rack_create(const tb_sound_graph *graph, float rate,
                                                  const tb_allocator *allocator,
                                                  tb_sound_rack **rack);

/** @brief Release a rack that nothing processes any more. @param rack It, or NULL. */
TB_API void tb_sound_rack_destroy(tb_sound_rack *rack);

/** @brief Process some frames. @param rack Required.
 * @param events Parameters that move in them, in the order of their frames; other kinds are passed
 * over. @param event_count How many. @param inputs The sound of each input, in the order of the
 * graph; those not given are silent. @param input_count How many.
 * @param outputs Where each output goes, `master` first; written, never added to. An output may not
 * be where an input is. @param output_count How many. @param frames How many.
 * @par Threading The processing thread's. It neither allocates nor waits. */
TB_API void tb_sound_rack_process(tb_sound_rack *rack, const tb_music_event *events,
                                  size_t event_count, const tb_sound_in *inputs, size_t input_count,
                                  const tb_sound_out *outputs, size_t output_count, size_t frames);

/** @brief How many inputs the graph has that the last block was processed with: those given past
 * them went nowhere. @param rack Required. @return The number.
 * @par Threading Stage-owned: the processing thread's. */
TB_API size_t tb_sound_rack_inputs(const tb_sound_rack *rack);

/** @brief The graph a rack was given, with what tb_sound_rack_set() changed since.
 * @param rack Required. @return The rack's own, never NULL, until tb_sound_rack_replace() or its
 * release. @par Threading The controlling thread's. */
TB_API const tb_sound_graph *tb_sound_rack_get_graph(const tb_sound_rack *rack);

/** @brief Move a parameter. @param rack Required. @param index As its graph numbers them.
 * @param value The nearest it takes is used.
 * @return false when it finds no room, or the parameter is fixed, with nothing changed.
 * @par Threading The controlling thread's. */
TB_API bool tb_sound_rack_set(tb_sound_rack *rack, size_t index, float value);

/** @brief Give a rack another graph while it works. Where the two differ in no more than values,
 * everything goes on and they move. Otherwise what comes in goes to the new one within 5 ms, and
 * what is in the old one rings out beside it, into the outputs of the same names.
 * @param rack Required; its handle stays. @param graph Required; copied.
 * @return OK, or BUSY while the last one is not taken up: process a block, and ask again.
 * @par Errors Running out of memory ends the process. @par Threading The controlling thread's. */
TB_API tb_sound_graph_result tb_sound_rack_replace(tb_sound_rack *rack,
                                                   const tb_sound_graph *graph);

/** @brief Forget every sound, as a seek does. @param rack Required.
 * @par Threading The processing thread's. */
TB_API void tb_sound_rack_reset(tb_sound_rack *rack);

/** @brief How late every output is, with the graph given last. @param rack Required.
 * @return Frames. @par Threading The controlling thread's. */
TB_API size_t tb_sound_rack_latency(const tb_sound_rack *rack);

/** @brief What a rack is doing. @param rack Required. @param[out] status Required.
 * @par Threading Thread-safe. */
TB_API void tb_sound_rack_get_status(const tb_sound_rack *rack, tb_sound_rack_status *status);
/** @} */

#endif
