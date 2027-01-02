/** @file event_processor.h
 * @brief Changes notes on their way to an instrument: an arpeggiator, a transposer, one of your
 * own.
 *
 * What an effect (badger/sound_effect.h) is to sound, a processor is to musical events. It is given
 * the events of a block and gives others, which go to another processor or to an instrument. It
 * knows neither where they come from nor what plays them.
 *
 * @code
 * tb_event_processor_types *types = tb_event_processor_types_create(NULL);
 * tb_event_processor *arpeggiator = NULL;
 * tb_event_processor_create(tb_event_processor_types_find(types, "arpeggiator"), NULL, NULL,
 *                           &arpeggiator);
 *
 * // wherever sound is made, for each step of a player:
 * const tb_music_clock clock = tb_sequencer_clock(player);
 * events = tb_event_processor_run(arpeggiator, &clock, events, count, step, &count);
 * tb_instrument_render(instrument, events, count, left, right, step);
 * @endcode
 *
 * **Nothing hangs.** A processor remembers which notes it has given and not let go of. It always
 * has room to let go of them: in a block with too much in it, it is notes that do not begin.
 *
 * @par Threading
 * A registry is externally synchronized while types are added or removed. A processor is externally
 * synchronized: it belongs to the thread that runs it. Running allocates nothing and waits for
 * nothing.
 */
#ifndef TB_EVENT_PROCESSOR_H
#define TB_EVENT_PROCESSOR_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/music_event.h"
#include "badger/sound_parameter.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief What happened, or why not. */
typedef enum tb_event_processor_result
{
    TB_EVENT_PROCESSOR_OK,        /**< Success. */
    TB_EVENT_PROCESSOR_INVALID,   /**< A type is malformed. */
    TB_EVENT_PROCESSOR_DUPLICATE, /**< A type of the name is registered. */
    TB_EVENT_PROCESSOR_NOT_FOUND  /**< No type of the name. */
} tb_event_processor_result;

/** @brief A result's name, for a message. @param result Any. @return Static, never NULL. */
TB_API const char *tb_event_processor_result_name(tb_event_processor_result result);

/** @brief The most notes that a processor has given and not yet let go of. */
#define TB_EVENT_PROCESSOR_MOST_NOTES ((size_t)256)

/** @brief A processor at work. */
typedef struct tb_event_processor tb_event_processor;

/** @brief What a type is given to work on. */
typedef struct tb_event_block
{
    void *state;                  /**< The type's own, zeroed at the beginning. */
    const float *parameters;      /**< One for each row of its table. */
    tb_music_clock clock;         /**< Musical time at the first frame. */
    const tb_music_event *events; /**< What happens, in the order of their frames. */
    size_t event_count;           /**< How many. */
    size_t frames;                /**< How long the block is. */
    tb_event_processor *to;       /**< Where to give what comes of it. */
} tb_event_block;

/** @brief A way of changing events. */
typedef struct tb_event_processor_type
{
    const char *name;  /**< What files call it: `a-z 0-9 _`. Required. */
    const char *label; /**< What people call it. Required. */
    const char *doc;   /**< A sentence about it. */
    uint32_t version;  /**< Of its parameters: from 1, and raised when they change their meaning. */
    const tb_sound_parameter *parameters; /**< Its table. */
    size_t parameter_count;               /**< Rows of it. */
    size_t state_size;                    /**< Bytes of its state. */
    /** @brief Give what comes of some events, with tb_event_processor_give(), in the order of their
     * frames. Required. @param block They and the rest. */
    void (*process)(const tb_event_block *block);
} tb_event_processor_type;

/** @name A registry of types
 * @{ */

/** @brief A registry of types. */
typedef struct tb_event_processor_types tb_event_processor_types;

/** @brief Make a registry with the engine's types in it: `arpeggiator` and `transposer`.
 * @param allocator Where its memory comes from, copied; NULL is the engine's heap.
 * @return The caller's, never NULL; release it with tb_event_processor_types_destroy().
 * @par Errors Running out of memory ends the process. */
TB_API tb_event_processor_types *tb_event_processor_types_create(const tb_allocator *allocator);

/** @brief Release a registry. What was made of its types may outlive it. @param types It, or NULL.
 */
TB_API void tb_event_processor_types_destroy(tb_event_processor_types *types);

/** @brief Add a type. @param types Required.
 * @param type Required; borrowed until it is removed and nothing made with it is left.
 * @return OK; INVALID for one without a name, a label, a version or `process`, or with a malformed
 * parameter; or DUPLICATE. */
TB_API tb_event_processor_result tb_event_processor_types_add(tb_event_processor_types *types,
                                                              const tb_event_processor_type *type);

/** @brief Remove a type, as a module that is unloaded does. @param types Required.
 * @param name Required. @return OK, or NOT_FOUND. */
TB_API tb_event_processor_result tb_event_processor_types_remove(tb_event_processor_types *types,
                                                                 const char *name);

/** @brief Find a type. @param types Required. @param name Required.
 * @return The type, borrowed as it was added, or NULL. */
TB_API const tb_event_processor_type *tb_event_processor_types_find(
    const tb_event_processor_types *types, const char *name);

/** @brief How many types there are. @param types Required. @return The count. */
TB_API size_t tb_event_processor_types_count(const tb_event_processor_types *types);

/** @brief A type by its place. @param types Required. @param index Below the count.
 * @return The type, borrowed as it was added, or NULL past the last. */
TB_API const tb_event_processor_type *tb_event_processor_types_at(
    const tb_event_processor_types *types, size_t index);
/** @} */

/** @name One processor at work
 * @{ */

/** @brief Make a processor. @param type Required; borrowed as long as the processor lasts.
 * @param values One for each of its parameters, of which the nearest it takes is used; NULL for
 * each as it is unless set. @param allocator Where its memory comes from, copied; NULL is the
 * engine's heap. @return The caller's, never NULL; release it with tb_event_processor_destroy().
 * @par Errors Running out of memory ends the process. */
TB_API tb_event_processor *tb_event_processor_create(const tb_event_processor_type *type,
                                                     const float *values,
                                                     const tb_allocator *allocator);

/** @brief Release a processor. @param processor It, or NULL. */
TB_API void tb_event_processor_destroy(tb_event_processor *processor);

/** @brief Find a parameter by its name. @param processor Required. @param name Required.
 * @return Its number, or the count of them for none. */
TB_API size_t tb_event_processor_find(const tb_event_processor *processor, const char *name);

/** @brief Set a parameter, from the next block on. @param processor Required.
 * @param index Below the count. @param value The nearest it takes is used. */
TB_API void tb_event_processor_set(tb_event_processor *processor, size_t index, float value);

/** @brief What a parameter is. @param processor Required. @param index Below the count.
 * @return Its value. */
TB_API float tb_event_processor_get(const tb_event_processor *processor, size_t index);

/** @brief Pass events through as they are, or stop doing so. What it has given is let go of.
 * @param processor Required. @param bypassed Whether it does nothing. */
TB_API void tb_event_processor_bypass(tb_event_processor *processor, bool bypassed);

/** @brief Forget what it was given, from the next block on, and let go of every note.
 * @param processor Required. */
TB_API void tb_event_processor_reset(tb_event_processor *processor);

/** @brief Work on a block. @param processor Required. @param clock Required: musical time in it.
 * Where nothing keeps time, one that is not running, with a tempo.
 * @param events What happens, in the order of their frames; NULL with 0 of them.
 * @param event_count How many. @param frames How long the block is.
 * @param[out] given_count Required: how many events come of it.
 * @return They, in the order of their frames; the processor's, until it is run again. Never NULL.
 */
TB_API const tb_music_event *tb_event_processor_run(tb_event_processor *processor,
                                                    const tb_music_clock *clock,
                                                    const tb_music_event *events,
                                                    size_t event_count, size_t frames,
                                                    size_t *given_count);

/** @brief How many events found no room in their block since it was made: a count that is not 0
 * says that notes were asked for faster than they are played. @param processor Required.
 * @return The count. */
TB_API size_t tb_event_processor_dropped(const tb_event_processor *processor);
/** @} */

/** @brief Give an event, from a type's `process`. The end of a note that was not given, or that has
 * ended, is left out. @param processor The block's `to`. @param event Required.
 * @return False when there is no room, and it is not given. That is never so of a note's end. */
TB_API bool tb_event_processor_give(tb_event_processor *processor, const tb_music_event *event);

/** @brief Plays the notes that are held one after another, in time. @return Static, never NULL. */
TB_API const tb_event_processor_type *tb_event_processor_type_arpeggiator(void);

/** @brief Moves notes up or down. @return Static, never NULL. */
TB_API const tb_event_processor_type *tb_event_processor_type_transposer(void);

#endif
