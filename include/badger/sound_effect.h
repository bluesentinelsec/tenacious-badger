/** @file sound_effect.h
 * @brief Effects: what changes a sound, each with parameters that are described, and a registry to
 * add to.
 *
 * - A **type** (#tb_effect_type) is a way of changing stereo sound: a table of functions and one of
 *   parameters. The engine has those of tb_effect_type_reverb() and its kin, and a program
 *   registers its own with one call.
 * - An **effect** (#tb_effect) is one of a type at work, for a program that routes its own sound.
 *   Where several follow one another, or share a send, badger/sound_graph.h runs them.
 *
 * @code
 * tb_effect *room = NULL;
 * tb_effect_create(tb_effect_type_reverb(), 48000.0f, NULL, NULL, &room);
 * tb_effect_set(room, tb_effect_find(room, "decay"), 2.5f);
 * tb_effect_process(room, left, right, NULL, NULL, frames);
 * @endcode
 *
 * Parameters move every 32 frames, smoothly, and how the frames are split into blocks changes no
 * sample.
 *
 * @par Threading
 * A registry is externally synchronized while types are added or removed. An effect is externally
 * synchronized: what processes it also sets it. Processing allocates nothing, waits for nothing and
 * reads no file.
 */
#ifndef TB_SOUND_EFFECT_H
#define TB_SOUND_EFFECT_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/sound_parameter.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief What happened, or why not. */
typedef enum tb_effect_result
{
    TB_EFFECT_OK,        /**< Success. */
    TB_EFFECT_INVALID,   /**< A type is malformed, or a rate is out of range. */
    TB_EFFECT_DUPLICATE, /**< A type of the name is registered. */
    TB_EFFECT_NOT_FOUND  /**< No type of the name. */
} tb_effect_result;

/** @brief The name of a result. @param result One. @return As `"ok"`; static, never NULL. */
TB_API const char *tb_effect_result_name(tb_effect_result result);

/** @name Types
 * @{ */

/** @brief The most frames a type is given at once. */
#define TB_EFFECT_MOST_FRAMES 32

/** @brief What a type is given of an effect. All of it is borrowed for the call. */
typedef struct tb_effect_block
{
    void *state;             /**< The effect's own memory, zeroed before it starts. */
    float rate;              /**< Frames a second. */
    const float *parameters; /**< In the order of the type's table, as they are now. */
    /** Frames since the parameters last moved. What a type works out from them for more than a
     * frame at once it works out in `start`, and when this is 0. */
    size_t since_tick;
    const float *key_left;  /**< Of a keyed type: the sound that it listens to instead; or NULL. */
    const float *key_right; /**< As `key_left`. */
    float *left;            /**< Read and written; NULL in `start`. */
    float *right;           /**< Read and written; NULL in `start`. */
    size_t frames;          /**< How many: up to #TB_EFFECT_MOST_FRAMES. */
} tb_effect_block;

/** @brief A way of changing a sound. Its functions neither allocate nor wait, and hold no state but
 * the effect's. */
typedef struct tb_effect_type
{
    const char *name;  /**< What files call it: `a-z 0-9 _`. Required. */
    const char *label; /**< What people call it. Required. */
    const char *doc;   /**< A sentence about it. */
    uint32_t version;  /**< Of its parameters: from 1, and raised when they change their meaning. */
    const tb_sound_parameter *parameters; /**< Its table. */
    size_t parameter_count;               /**< Rows of it. */
    size_t state_size;                    /**< Bytes of its state. */
    /** @brief More bytes it takes at a rate, after its state, as delay lines do; NULL for none.
     * @param rate Frames a second. @return Bytes, which lie at `state_size` rounded up to 16. */
    size_t (*extra_size)(float rate);
    bool
        keyed; /**< It may listen to another sound than the one it changes, as a compressor does. */
    /** @brief Begin, or NULL when a zeroed state is a beginning. @param block Without sound. */
    void (*start)(const tb_effect_block *block);
    /** @brief Change some frames. Required. @param block They and the rest. */
    void (*process)(const tb_effect_block *block);
    /** @brief How late what leaves it is; NULL for not at all. Of `parameters`, only those that are
     * fixed may matter. @param parameters Its own. @param rate Frames a second. @return Frames. */
    size_t (*latency)(const float *parameters, float rate);
    /** @brief How long it sounds after what enters it ends; NULL for not at all.
     * @param parameters Its own. @return Seconds, until 96 dB below where it was. */
    float (*tail)(const float *parameters);
    tb_sound_migrate *migrate; /**< For files of older versions; NULL when there is none older. */
} tb_effect_type;

/** @brief A registry of types. */
typedef struct tb_effect_types tb_effect_types;

/** @brief Make a registry with the engine's types in it.
 * @param allocator Where its memory comes from, copied; NULL is the engine's heap.
 * @return The caller's, never NULL; release it with tb_effect_types_destroy().
 * @par Errors Running out of memory ends the process. */
TB_API tb_effect_types *tb_effect_types_create(const tb_allocator *allocator);

/** @brief Release a registry. What was made of its types may outlive it: types are borrowed, and
 * theirs to keep valid. @param types It, or NULL. */
TB_API void tb_effect_types_destroy(tb_effect_types *types);

/** @brief Add a type, so that files may name it. @param types Required.
 * @param type Required; borrowed until it is removed and nothing made with it is left.
 * @return OK; INVALID for one without a name, a label, a version or `process`, or with a parameter
 * that is malformed or called `bypass`, which every effect of a preset or a graph has; or
 * DUPLICATE.
 */
TB_API tb_effect_result tb_effect_types_add(tb_effect_types *types, const tb_effect_type *type);

/** @brief Remove a type, as a module that is unloaded does. @param types Required.
 * @param name Required. @return OK, or NOT_FOUND. */
TB_API tb_effect_result tb_effect_types_remove(tb_effect_types *types, const char *name);

/** @brief Find a type. @param types Required. @param name Required.
 * @return The type, borrowed as it was added, or NULL. */
TB_API const tb_effect_type *tb_effect_types_find(const tb_effect_types *types, const char *name);

/** @brief How many types there are. @param types Required. @return The count. */
TB_API size_t tb_effect_types_count(const tb_effect_types *types);

/** @brief A type by its place. @param types Required. @param index Below the count.
 * @return The type, borrowed as it was added, or NULL past the last. */
TB_API const tb_effect_type *tb_effect_types_at(const tb_effect_types *types, size_t index);
/** @} */

/** @name One effect at work
 * @{ */

/** @brief An effect. */
typedef struct tb_effect tb_effect;

/** @brief Make an effect. @param type Required; borrowed as long as the effect lasts.
 * @param rate Frames a second, 8000 to 192000. @param values One for each of its parameters, of
 * which the nearest it takes is used; NULL for each as it is unless set.
 * @param allocator Where its memory comes from, copied; NULL is the engine's heap. Processing never
 * calls it. @param[out] effect Required; the caller's, to release with tb_effect_destroy().
 * @return OK, or INVALID for a rate. @par Errors Running out of memory ends the process. */
TB_API tb_effect_result tb_effect_create(const tb_effect_type *type, float rate,
                                         const float *values, const tb_allocator *allocator,
                                         tb_effect **effect);

/** @brief Release an effect. @param effect It, or NULL. */
TB_API void tb_effect_destroy(tb_effect *effect);

/** @brief Find a parameter by its name. @param effect Required. @param name Required.
 * @return Its number, or the count of them for none. */
TB_API size_t tb_effect_find(const tb_effect *effect, const char *name);

/** @brief Move a parameter. @param effect Required. @param index Below the count.
 * @param value The nearest it takes is used.
 * @return false for one that is fixed, which is given when the effect is made. */
TB_API bool tb_effect_set(tb_effect *effect, size_t index, float value);

/** @brief Where a parameter goes, or is. @param effect Required. @param index Below the count.
 * @return Its value. */
TB_API float tb_effect_get(const tb_effect *effect, size_t index);

/** @brief Let sound through as it is, or stop doing so, in 5 ms. It is as late as if it were
 * changed, so that nothing beside it is put out of step.
 * @param effect Required. @param bypassed Whether it does nothing. */
TB_API void tb_effect_bypass(tb_effect *effect, bool bypassed);

/** @brief Change some frames. @param effect Required. @param left Read and written.
 * @param right Read and written. @param key_left Of a keyed type: what it listens to, or NULL for
 * the sound itself. @param key_right NULL when `key_left` is. @param frames How many. */
TB_API void tb_effect_process(tb_effect *effect, float *left, float *right, const float *key_left,
                              const float *key_right, size_t frames);

/** @brief How late what leaves an effect is. @param effect Required. @return Frames. */
TB_API size_t tb_effect_latency(const tb_effect *effect);

/** @brief How long an effect sounds after what enters it ends, as it is set now.
 * @param effect Required. @return Seconds. */
TB_API float tb_effect_tail(const tb_effect *effect);

/** @brief Forget every sound, as a seek does. Parameters stay. @param effect Required. */
TB_API void tb_effect_reset(tb_effect *effect);
/** @} */

/** @name The engine's types
 * @{ */

/** @brief What is loud is made softer, so that the rest may be louder: `compressor`. Keyed.
 * @return Static, never NULL. */
TB_API const tb_effect_type *tb_effect_type_compressor(void);
/** @brief Nothing leaves it above its ceiling: `limiter`. Late by 1.5 ms. Keyed by nothing else.
 * @return Static, never NULL. */
TB_API const tb_effect_type *tb_effect_type_limiter(void);
/** @brief What is soft is made silent: `gate`. Keyed. @return Static, never NULL. */
TB_API const tb_effect_type *tb_effect_type_gate(void);
/** @brief Two shelves, two bands and two cuts: `equalizer`. @return Static, never NULL. */
TB_API const tb_effect_type *tb_effect_type_equalizer(void);
/** @brief One filter that may sweep, or follow what is played: `filter`.
 * @return Static, never NULL. */
TB_API const tb_effect_type *tb_effect_type_filter(void);
/** @brief A waveshaper, from warm to broken: `distortion`. @return Static, never NULL. */
TB_API const tb_effect_type *tb_effect_type_distortion(void);
/** @brief A guitar amplifier without its speaker: `amplifier`. @return Static, never NULL. */
TB_API const tb_effect_type *tb_effect_type_amplifier(void);
/** @brief The speaker and its box, as a microphone hears them: `cabinet`.
 * @return Static, never NULL. */
TB_API const tb_effect_type *tb_effect_type_cabinet(void);
/** @brief Fewer bits and fewer samples: `crusher`. @return Static, never NULL. */
TB_API const tb_effect_type *tb_effect_type_crusher(void);
/** @brief Echoes: `delay`. @return Static, never NULL. */
TB_API const tb_effect_type *tb_effect_type_delay(void);
/** @brief A room: `reverb`. @return Static, never NULL. */
TB_API const tb_effect_type *tb_effect_type_reverb(void);
/** @brief Several of a sound, each a little off: `chorus`. @return Static, never NULL. */
TB_API const tb_effect_type *tb_effect_type_chorus(void);
/** @brief A sound and its near echo, sweeping: `flanger`. @return Static, never NULL. */
TB_API const tb_effect_type *tb_effect_type_flanger(void);
/** @brief Notches that sweep: `phaser`. @return Static, never NULL. */
TB_API const tb_effect_type *tb_effect_type_phaser(void);
/** @brief Loudness that comes and goes, on both sides or from side to side: `tremolo`.
 * @return Static, never NULL. */
TB_API const tb_effect_type *tb_effect_type_tremolo(void);
/** @} */

#endif
