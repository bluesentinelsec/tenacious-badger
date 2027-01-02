/** @file instrument.h
 * @brief Instruments: kinds of synthesis in a registry, presets that are data, and instances that
 * turn musical events into sound.
 *
 * - A **type** (#tb_instrument_type) is a way of making a note's sound: a table of functions and of
 *   parameters. The engine has several, and a program registers its own with one call.
 * - A **preset** (#tb_instrument_preset) is an instrument as data: one or more **layers**, each of
 * a type with its parameters set, and the notes it answers to. It is read from JSON or from the
 *   compact form that tb_instrument_preset_cook() makes of it, and both sound the same. What its
 *   layers sound may go through **effects** (badger/sound_effect.h), one after another.
 * - An **instrument** (#tb_instrument) plays a preset: it starts and steals voices, follows bends,
 *   glides, vibrato, the pedal and parameters that move, and mixes what its voices sound. A type's
 *   functions do none of that.
 *
 * @code
 * tb_instrument_types *types = tb_instrument_types_create(NULL);
 * tb_instrument_preset *preset = NULL;
 * tb_instrument *instrument = NULL;
 * tb_instrument_preset_load(types, text, length, NULL, &preset, NULL);
 * tb_instrument_create(preset, 48000.0f, NULL, &instrument);
 * tb_instrument_render(instrument, events, event_count, left, right, frames);
 * @endcode
 *
 * An instrument opens no device and knows no score. What it renders goes wherever its caller puts
 * it.
 *
 * **Blocks.** Events take effect at their frame, and neither where they fall in a block nor how
 * large the blocks are changes a sample. Parameters move every 32 frames, smoothly.
 *
 * @par Threading
 * A registry is externally synchronized while types are added or removed. A preset is externally
 * synchronized, and may be read by any number of threads while none changes it. An instrument has
 * two sides: **one thread renders it**, which may be an audio callback, and **one controls it**,
 * with the functions that say so. They run at the same time. Rendering allocates nothing, waits for
 * nothing and reads no file.
 */
#ifndef TB_INSTRUMENT_H
#define TB_INSTRUMENT_H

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
typedef enum tb_instrument_result
{
    TB_INSTRUMENT_OK,          /**< Success. */
    TB_INSTRUMENT_INVALID,     /**< A type is malformed, or a value or a rate is out of range. */
    TB_INSTRUMENT_DUPLICATE,   /**< A type of the name is registered. */
    TB_INSTRUMENT_NOT_FOUND,   /**< No type, layer or parameter of the name. */
    TB_INSTRUMENT_MALFORMED,   /**< A file is not a preset: its error says where. */
    TB_INSTRUMENT_UNSUPPORTED, /**< A file is newer than this engine, or than the type it names. */
    TB_INSTRUMENT_TOO_LARGE,   /**< A file, or what it asks for, is over a limit. */
    TB_INSTRUMENT_BUSY, /**< The last preset given is not taken up yet: render, and ask again. */
    TB_INSTRUMENT_OUTPUT_FAILED /**< A stream refused what was written. */
} tb_instrument_result;

/** @brief The name of a result. @param result One. @return As `"ok"`, `"not found"`; static, never
 * NULL. */
TB_API const char *tb_instrument_result_name(tb_instrument_result result);

/** @name Types
 * @{ */

/** @brief The most frames a voice is asked for at once: what a type's scratch arrays hold. */
#define TB_VOICE_MOST_FRAMES 32

/** @brief A recording or a wave that a layer carries. */
typedef struct tb_instrument_sample
{
    const char *name;     /**< As its file names it; "" for none. */
    const float *samples; /**< One channel. */
    size_t count;         /**< Samples of it. */
    float rate;           /**< Frames a second it was made at. */
    float root;           /**< The note it sounds at that rate. */
    float low_note;       /**< The lowest note it is for. */
    float high_note;      /**< The highest. */
    size_t loop_start;    /**< Where it repeats from. */
    size_t loop_end;      /**< Where it repeats at; 0 when it does not. */
} tb_instrument_sample;

/** @brief What a type is told of a voice. All of it is borrowed for the call. */
typedef struct tb_voice
{
    void *state;             /**< The voice's own memory, zeroed before it starts. */
    float rate;              /**< Frames a second. */
    const float *parameters; /**< The type's, in the order of its table, as they are now. */
    const tb_instrument_sample *samples; /**< What its layer carries. */
    size_t sample_count;                 /**< How many. */
    float note;                          /**< The note it began as. */
    float velocity;                      /**< How hard, from 0 to 1. */
    tb_articulation articulation;        /**< How. */
    uint32_t seed;      /**< A number of its own, for noise: each note's is another. */
    float modulation;   /**< The player's wheel, from 0 to 1. */
    float pressure;     /**< On the note, from 0 to 1. */
    const float *pitch; /**< Hertz, one a frame: with bends, glide and vibrato. One in `start`. */
    float *samples_out; /**< Where to write; NULL but in `render`. */
    /** Frames since all that the instrument moves, its parameters first, last moved. What a type
     * works out for more than a frame at once it works out in `start`, and when this is 0: then how
     * a caller asks for its frames changes nothing. */
    size_t since_tick;
    size_t frames; /**< How many: up to #TB_VOICE_MOST_FRAMES. */
} tb_voice;

/** @brief A way of making a note's sound. Its functions are called while an instrument renders:
 * they neither allocate nor wait. They hold no state but the voice's. */
typedef struct tb_instrument_type
{
    const char *name;  /**< What presets call it: `a-z 0-9 _`. Required. */
    const char *label; /**< What people call it. Required. */
    const char *doc;   /**< A sentence about it. */
    uint32_t version;  /**< Of its parameters: from 1, and raised when they change their meaning. */
    const tb_sound_parameter *parameters; /**< Its table. */
    size_t parameter_count;               /**< Rows of it. */
    size_t voice_size;                    /**< Bytes of a voice's state. */
    /** @brief More bytes a voice takes at a rate, after its state, as a string's length does; NULL
     * for none. @param rate Frames a second. @return Bytes, which lie at `voice_size` rounded up
     * to 16. */
    size_t (*extra_size)(float rate);
    /** @brief Begin a note. Required. @param voice Its state is zero. */
    void (*start)(const tb_voice *voice);
    /** @brief The note is let go; NULL where that means nothing, as of a drum. @param voice It. */
    void (*release)(const tb_voice *voice);
    /** @brief Write some frames, one channel, nominally in -1 to 1 for a note as hard as can be.
     * Required. @param voice It. @return false when it is silent from here on. */
    bool (*render)(const tb_voice *voice);
    tb_sound_migrate *migrate; /**< For files of older versions; NULL when there is none older. */
} tb_instrument_type;

/** @brief A registry of types. */
typedef struct tb_instrument_types tb_instrument_types;

/** @brief Make a registry with the engine's types in it.
 * @param allocator Where its memory comes from, copied; NULL is the engine's heap.
 * @return The caller's, never NULL; release it with tb_instrument_types_destroy().
 * @par Errors Running out of memory ends the process. */
TB_API tb_instrument_types *tb_instrument_types_create(const tb_allocator *allocator);

/** @brief Release a registry. Presets and instruments of its types may outlive it: types are
 * borrowed, and theirs to keep valid. @param types It, or NULL. */
TB_API void tb_instrument_types_destroy(tb_instrument_types *types);

/** @brief Add a type, so that presets may name it. @param types Required.
 * @param type Required; borrowed until it is removed and nothing made with it is left.
 * @return OK; INVALID for one without a name, a label, a version or a function it needs, or with a
 * malformed parameter; or DUPLICATE. */
TB_API tb_instrument_result tb_instrument_types_add(tb_instrument_types *types,
                                                    const tb_instrument_type *type);

/** @brief Remove a type, as a module that is unloaded does. @param types Required.
 * @param name Required. @return OK, or NOT_FOUND. */
TB_API tb_instrument_result tb_instrument_types_remove(tb_instrument_types *types,
                                                       const char *name);

/** @brief Find a type. @param types Required. @param name Required.
 * @return The type, borrowed as it was added, or NULL. */
TB_API const tb_instrument_type *tb_instrument_types_find(const tb_instrument_types *types,
                                                          const char *name);

/** @brief How many types there are. @param types Required. @return The count. */
TB_API size_t tb_instrument_types_count(const tb_instrument_types *types);

/** @brief A type by its place. @param types Required. @param index Below the count.
 * @return The type, borrowed as it was added, or NULL past the last. */
TB_API const tb_instrument_type *tb_instrument_types_at(const tb_instrument_types *types,
                                                        size_t index);
/** @brief The effects that presets may name, which a program adds its own to.
 * @param types Required. @return The registry's own, never NULL; valid as long as it is. */
TB_API tb_effect_types *tb_instrument_types_effects(tb_instrument_types *types);
/** @} */

/** @name Presets
 * @{ */

/** @brief The most layers of a preset. */
#define TB_INSTRUMENT_MOST_LAYERS 64
/** @brief The most samples of a layer. */
#define TB_INSTRUMENT_MOST_SAMPLES 64
/** @brief The most effects of a preset. */
#define TB_INSTRUMENT_MOST_EFFECTS 16
/** @brief The most voices of an instrument. */
#define TB_INSTRUMENT_MOST_VOICES 64

/** @brief An instrument as data. */
typedef struct tb_instrument_preset tb_instrument_preset;

/** @brief Which notes a layer answers to, and how. */
typedef struct tb_instrument_zone
{
    float low_note;      /**< The lowest. */
    float high_note;     /**< The highest. */
    float low_velocity;  /**< The softest, from 0. */
    float high_velocity; /**< The hardest, to 1. */
    float fixed_note; /**< The note it sounds whichever is played, as a drum does; below 0 for the
                         note played. */
    /** A note of a group silences those of the same group, as a hi-hat closing does. 0 for none. */
    uint32_t choke;
} tb_instrument_zone;

/** @brief Make a preset of one layer, each parameter as it is unless set.
 * @param types Required. @param type The layer's type. @param allocator Where the preset's memory
 * comes from, copied; NULL is the engine's heap. @param[out] preset Required; the caller's, to
 * release with tb_instrument_preset_destroy().
 * @return OK, or NOT_FOUND with NULL written. @par Errors Running out of memory ends the process.
 */
TB_API tb_instrument_result tb_instrument_preset_create(const tb_instrument_types *types,
                                                        const char *type,
                                                        const tb_allocator *allocator,
                                                        tb_instrument_preset **preset);

/** @brief Read a preset: its JSON, or what tb_instrument_preset_cook() wrote.
 * @param types Required; the types it may name. @param bytes The file. @param length Bytes of it.
 * @param allocator As tb_instrument_preset_create(). @param[out] preset Required; the caller's.
 * @param[out] error Optional; where and why it was refused.
 * @return OK; MALFORMED; NOT_FOUND for a type not registered; UNSUPPORTED for a newer version; or
 * TOO_LARGE. @par Errors Running out of memory ends the process. */
TB_API tb_instrument_result tb_instrument_preset_load(const tb_instrument_types *types,
                                                      const void *bytes, size_t length,
                                                      const tb_allocator *allocator,
                                                      tb_instrument_preset **preset,
                                                      tb_sound_file_error *error);

/** @brief Write a preset as JSON, every parameter in the order of its table.
 * @param preset Required. @param sink Required. @return OK, or OUTPUT_FAILED. */
TB_API tb_instrument_result tb_instrument_preset_save(const tb_instrument_preset *preset,
                                                      tb_stream *sink);

/** @brief Write a preset in its compact form, for a program that ships: the parameters that are not
 * as they are unless set. @param preset Required. @param sink Required.
 * @return OK, or OUTPUT_FAILED. */
TB_API tb_instrument_result tb_instrument_preset_cook(const tb_instrument_preset *preset,
                                                      tb_stream *sink);

/** @brief Release a preset. Instruments made of it go on. @param preset It, or NULL. */
TB_API void tb_instrument_preset_destroy(tb_instrument_preset *preset);

/** @brief Copy a preset. @param preset Required. @param allocator As tb_instrument_preset_create().
 * @return The caller's, never NULL; release it with tb_instrument_preset_destroy(). */
TB_API tb_instrument_preset *tb_instrument_preset_duplicate(const tb_instrument_preset *preset,
                                                            const tb_allocator *allocator);

/** @brief What a preset is called. @param preset Required.
 * @return Its name, the preset's own until it is renamed or released; "" for none, never NULL. */
TB_API const char *tb_instrument_preset_name(const tb_instrument_preset *preset);

/** @brief Name a preset. @param preset Required. @param name Cut at 63 bytes, at a character. */
TB_API void tb_instrument_preset_rename(tb_instrument_preset *preset, const char *name);

/** @brief Add a layer to a preset, for every note. @param preset Required. @param types Required.
 * @param type Its type. @param name What its parameters are called by, before a dot: `a-z 0-9 _`,
 * and no other layer's. @param zone Its notes, or NULL for all.
 * @return OK; NOT_FOUND; INVALID for a name; DUPLICATE for one taken; or TOO_LARGE. */
TB_API tb_instrument_result tb_instrument_preset_add_layer(tb_instrument_preset *preset,
                                                           const tb_instrument_types *types,
                                                           const char *type, const char *name,
                                                           const tb_instrument_zone *zone);

/** @brief How many layers a preset has. @param preset Required. @return At least 1. */
TB_API size_t tb_instrument_preset_layers(const tb_instrument_preset *preset);

/** @brief The type and the notes of a layer. @param preset Required. @param layer Below their
 * count.
 * @param[out] zone Optional. @return The type, borrowed as it was registered; never NULL. */
TB_API const tb_instrument_type *tb_instrument_preset_layer(const tb_instrument_preset *preset,
                                                            size_t layer, tb_instrument_zone *zone);

/** @brief Give a layer a sample of 16-bit sound. @param preset Required.
 * @param layer Below the count. @param sample Required; copied, its samples rounded to 16 bits.
 * @return OK; INVALID for one without samples, or whose loop is not in it; or TOO_LARGE. */
TB_API tb_instrument_result tb_instrument_preset_add_sample(tb_instrument_preset *preset,
                                                            size_t layer,
                                                            const tb_instrument_sample *sample);

/** @brief Add an effect, which all that the layers sound goes through, after those there are.
 * @param preset Required. @param types Required. @param type Its type.
 * @param name What its parameters are called by, before a dot: `a-z 0-9 _`, and no other effect's
 * or layer's; NULL for its type's name.
 * @return OK; NOT_FOUND; INVALID for a name; DUPLICATE for one taken; or TOO_LARGE. */
TB_API tb_instrument_result tb_instrument_preset_add_effect(tb_instrument_preset *preset,
                                                            tb_instrument_types *types,
                                                            const char *type, const char *name);

/** @brief Put an effect of another type in the place of one, under its name, each parameter as it
 * is unless set: another amplifier before the same cabinet. Parameters after it change their
 * numbers.
 * @param preset Required. @param types Required. @param effect Below the count. @param type Its
 * type.
 * @return OK, or NOT_FOUND. */
TB_API tb_instrument_result tb_instrument_preset_replace_effect(tb_instrument_preset *preset,
                                                                tb_instrument_types *types,
                                                                size_t effect, const char *type);

/** @brief Take an effect out. Parameters after it change their numbers. @param preset Required.
 * @param effect Below the count. */
TB_API void tb_instrument_preset_remove_effect(tb_instrument_preset *preset, size_t effect);

/** @brief How many effects a preset has. @param preset Required. @return The count. */
TB_API size_t tb_instrument_preset_effects(const tb_instrument_preset *preset);

/** @brief An effect's type and name. @param preset Required. @param effect Below the count.
 * @param[out] name Optional; the preset's own. @return The type, borrowed as it was registered;
 * never NULL. */
TB_API const tb_effect_type *tb_instrument_preset_effect(const tb_instrument_preset *preset,
                                                         size_t effect, const char **name);

/** @brief How many parameters a preset has: first those of every instrument
 * (#tb_instrument_common), then those of each layer and effect in the order they were added: a
 * layer's level, pan and tuning before its type's, and an effect's `bypass` before its type's.
 * @param preset Required. @return The count. */
TB_API size_t tb_instrument_preset_parameter_count(const tb_instrument_preset *preset);

/** @brief Describe a parameter. @param preset Required. @param index Below the count.
 * @param[out] part Optional; the name of its layer or effect, the preset's own, or "" of the whole
 * instrument and of a preset's only layer. @return Its description; static, or its type's; never
 * NULL. */
TB_API const tb_sound_parameter *tb_instrument_preset_parameter(const tb_instrument_preset *preset,
                                                                size_t index, const char **part);

/** @brief Find a parameter by its name. @param preset Required. @param name As `"cutoff"`, or
 * `"kick.decay"` of a layer or an effect with a name. @return Its number, or the count for none. */
TB_API size_t tb_instrument_preset_find(const tb_instrument_preset *preset, const char *name);

/** @brief The value of a parameter. @param preset Required. @param index Below the count.
 * @return It. */
TB_API float tb_instrument_preset_get(const tb_instrument_preset *preset, size_t index);

/** @brief Set a parameter, to the nearest value it takes. @param preset Required.
 * @param index Below the count. @param value Any. */
TB_API void tb_instrument_preset_set(tb_instrument_preset *preset, size_t index, float value);

/** @brief The parameters every instrument has, by number. */
typedef enum tb_instrument_common
{
    TB_INSTRUMENT_VOLUME,   /**< `volume`: decibels. */
    TB_INSTRUMENT_PAN,      /**< `pan`: -1 is left and 1 right. */
    TB_INSTRUMENT_VOICES,   /**< `voices`: how many sound at once. Fixed. */
    TB_INSTRUMENT_MODE,     /**< `mode`: `poly`, `mono` or `legato`. */
    TB_INSTRUMENT_GLIDE,    /**< `glide`: seconds from a note to the next, of mono and legato. */
    TB_INSTRUMENT_VELOCITY, /**< `velocity`: how much softer a soft note is. */
    TB_INSTRUMENT_VIBRATO_DEPTH, /**< `vibrato_depth`: cents, always there. */
    TB_INSTRUMENT_WHEEL_DEPTH,   /**< `wheel_depth`: cents that the player's wheel adds. */
    TB_INSTRUMENT_VIBRATO_RATE,  /**< `vibrato_rate`: hertz. */
    TB_INSTRUMENT_VIBRATO_DELAY, /**< `vibrato_delay`: seconds a note sounds before it comes. */
    TB_INSTRUMENT_COMMON_COUNT   /**< How many there are. */
} tb_instrument_common;
/** @} */

/** @name Instruments
 * @{ */

/** @brief An instrument that plays. */
typedef struct tb_instrument tb_instrument;

/** @brief What an instrument is doing. */
typedef struct tb_instrument_status
{
    size_t voices;  /**< That sound. */
    size_t stolen;  /**< Notes cut short for newer ones, since it was made. */
    size_t dropped; /**< Events of tb_instrument_send() that found no room. */
    size_t faults;  /**< Voices ended because what they wrote was no sound. */
    /** Nothing sounds, and nothing will until a note: voices have ended, and effects rest. */
    bool silent;
    bool settled; /**< The last preset given is playing, and the one before it has died away. */
} tb_instrument_status;

/** @brief Make an instrument of a preset. @param preset Required; copied.
 * @param rate Frames a second, 8000 to 192000. @param allocator Where its memory comes from,
 * copied; NULL is the engine's heap. It is called by this, by the functions of the control side,
 * and never by rendering. @param[out] instrument Required; the caller's, to release with
 * tb_instrument_destroy().
 * @return OK, or INVALID for a rate. @par Errors Running out of memory ends the process. */
TB_API tb_instrument_result tb_instrument_create(const tb_instrument_preset *preset, float rate,
                                                 const tb_allocator *allocator,
                                                 tb_instrument **instrument);

/** @brief Release an instrument that nothing renders any more. @param instrument It, or NULL. */
TB_API void tb_instrument_destroy(tb_instrument *instrument);

/** @brief Render some frames. @param instrument Required.
 * @param events What happens in them, in the order of their frames; one at or past the end happens
 * at the end. @param event_count How many. @param[out] left Written. @param[out] right Written.
 * @param frames How many.
 * @par Threading The rendering thread's. It neither allocates nor waits. */
TB_API void tb_instrument_render(tb_instrument *instrument, const tb_music_event *events,
                                 size_t event_count, float *left, float *right, size_t frames);

/** @brief Find a parameter by its name, in the preset that the next block is rendered with: for
 * what knows names and no numbers, as a piece of music does. That block takes up no other.
 * @param instrument Required. @param name As tb_instrument_preset_find().
 * @return Its number, or one that no parameter has, which changes nothing.
 * @par Threading Stage-owned: the rendering thread's. It neither allocates nor waits. */
TB_API size_t tb_instrument_find_playing(tb_instrument *instrument, const char *name);

/** @brief Send an event from the controlling thread: it happens at the beginning of the next block.
 * @param instrument Required. @param event Required; its frame means nothing.
 * @return false when 256 are waiting, and this one is dropped and counted.
 * @par Threading The controlling thread's. */
TB_API bool tb_instrument_send(tb_instrument *instrument, const tb_music_event *event);

/** @brief The preset an instrument was given, with what tb_instrument_set() changed since: save it
 * to keep the instrument as it is. @param instrument Required.
 * @return The instrument's own, never NULL, until tb_instrument_replace() or its release.
 * @par Threading The controlling thread's. */
TB_API const tb_instrument_preset *tb_instrument_get_preset(const tb_instrument *instrument);

/** @brief Move a parameter. @param instrument Required. @param index As its preset numbers them.
 * @param value The nearest it takes is used.
 * @return false when the event finds no room, or the parameter is fixed, with nothing changed.
 * @par Threading The controlling thread's. */
TB_API bool tb_instrument_set(tb_instrument *instrument, size_t index, float value);

/** @brief Give an instrument another preset while it plays. Where the two have the same layers and
 * effects of the same types, and as many voices, notes that sound go on and take the new
 * parameters. Otherwise they are let go and ring out as they were, and new notes are the new
 * preset's.
 * @param instrument Required; its handle stays. @param preset Required; copied.
 * @return OK, or BUSY while the last one is not taken up: render a block, and ask again.
 * @par Errors Running out of memory ends the process. @par Threading The controlling thread's. */
TB_API tb_instrument_result tb_instrument_replace(tb_instrument *instrument,
                                                  const tb_instrument_preset *preset);

/** @brief End every note at once, and forget bends, the pedal and events that wait, as a seek does.
 * @param instrument Required. @par Threading The rendering thread's. */
TB_API void tb_instrument_reset(tb_instrument *instrument);

/** @brief How late an instrument sounds because of its effects, with the preset it was given last.
 * @param instrument Required. @return Frames. @par Threading The controlling thread's. */
TB_API size_t tb_instrument_latency(const tb_instrument *instrument);

/** @brief What an instrument is doing. @param instrument Required. @param[out] status Required.
 * @par Threading Thread-safe. */
TB_API void tb_instrument_get_status(const tb_instrument *instrument, tb_instrument_status *status);
/** @} */

/** @name The engine's types
 * @{ */

/** @brief Two waves, a third an octave below and noise, through a filter: `subtractive`.
 * @return Static, never NULL. */
TB_API const tb_instrument_type *tb_instrument_type_subtractive(void);

/** @brief A string that is plucked, as guitars and basses have: `plucked`.
 * @return Static, never NULL. */
TB_API const tb_instrument_type *tb_instrument_type_plucked(void);

/** @brief A skin that is struck, with wires, a stick or a brush: `drum`.
 * @return Static, never NULL. */
TB_API const tb_instrument_type *tb_instrument_type_drum(void);

/** @brief A plate of metal: `cymbal`. @return Static, never NULL. */
TB_API const tb_instrument_type *tb_instrument_type_cymbal(void);

/** @brief Small recordings that a layer carries: `sampler`. @return Static, never NULL. */
TB_API const tb_instrument_type *tb_instrument_type_sampler(void);

/** @brief A voice of the Commodore 64: `c64`. @return Static, never NULL. */
TB_API const tb_instrument_type *tb_instrument_type_c64(void);

/** @brief A voice of the Game Boy, a pulse, a wave or noise: `gameboy`.
 * @return Static, never NULL. */
TB_API const tb_instrument_type *tb_instrument_type_gameboy(void);

/** @brief A voice of the Nintendo Entertainment System, a pulse, a triangle, noise or a stepped
 * recording: `nes`. @return Static, never NULL. */
TB_API const tb_instrument_type *tb_instrument_type_nes(void);

/** @brief A voice of the Super Nintendo, a small recording as it kept them: `snes`.
 * @return Static, never NULL. */
TB_API const tb_instrument_type *tb_instrument_type_snes(void);

/** @brief The FM of the Sega Genesis, four operators in eight arrangements: `genesis`. Its squares
 * and noise are `psg`. @return Static, never NULL. */
TB_API const tb_instrument_type *tb_instrument_type_genesis(void);

/** @brief The squares and noise of the Sega Genesis and the Master System: `psg`.
 * @return Static, never NULL. */
TB_API const tb_instrument_type *tb_instrument_type_psg(void);

/** @brief The FM of MS-DOS sound cards, two or four operators of eight waves: `opl`.
 * @return Static, never NULL. */
TB_API const tb_instrument_type *tb_instrument_type_opl(void);

/** @brief The speaker of early PCs: `pc_speaker`. @return Static, never NULL. */
TB_API const tb_instrument_type *tb_instrument_type_pc_speaker(void);
/** @} */

#endif
