/** @file sequence.h
 * @brief A piece of music as data: tracks of notes and changes, and the time that they are in.
 *
 * Time is **musical and exact**: a place is a fraction of quarter notes from the beginning
 * (badger/fraction.h), so that three triplets are a quarter and a thousand bars do not drift. It
 * becomes seconds, and then the number of a frame, only when a player (badger/sequencer.h) plays
 * it.
 *
 * @code
 * tb_sequence *piece = tb_sequence_create(NULL);
 * size_t bass = 0;
 * tb_sequence_add_track(piece, "bass", &bass);
 * tb_sequence_set_tempo(piece, tb_sequence_time(0, 1), 96.0);
 * const tb_sequence_note note = {.at = tb_sequence_time(3, 2), .length = tb_sequence_time(1, 2),
 *                                .note = 40.0f, .velocity = 0.8f};
 * tb_sequence_add_note(piece, bass, &note);
 * @endcode
 *
 * A sequence knows no instrument, no device and no file of any other format: a track is what one
 * instrument is given. It is written as JSON (docs/sequences.md), by hand or by
 * tb_sequence_save().
 *
 * @par Threading
 * Externally synchronized. Any number of threads may read one while none changes it.
 */
#ifndef TB_SEQUENCE_H
#define TB_SEQUENCE_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/fraction.h"
#include "badger/music_event.h"
#include "badger/sound_parameter.h"
#include "badger/stream.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief What happened, or why not. */
typedef enum tb_sequence_result
{
    TB_SEQUENCE_OK,           /**< Success. */
    TB_SEQUENCE_INVALID,      /**< A time is below zero, or a value is out of range. */
    TB_SEQUENCE_MALFORMED,    /**< A file is not a sequence: its error says where. */
    TB_SEQUENCE_UNSUPPORTED,  /**< A file is newer than this engine. */
    TB_SEQUENCE_TOO_LARGE,    /**< Over a limit, or a time needs more than 64 bits to be exact. */
    TB_SEQUENCE_BUSY,         /**< A player has not taken up the last sequence yet: play on, and ask
                                 again. */
    TB_SEQUENCE_OUTPUT_FAILED /**< A stream refused what was written. */
} tb_sequence_result;

/** @brief A result's name, for a message. @param result Any. @return Static, never NULL. */
TB_API const char *tb_sequence_result_name(tb_sequence_result result);

/** @brief The most tracks a sequence has. */
#define TB_SEQUENCE_MOST_TRACKS 1024
/** @brief The most notes, and the most changes, a track has. */
#define TB_SEQUENCE_MOST_EVENTS ((size_t)1 << 22)
/** @brief The bytes a track's name has room for, its zero included. */
#define TB_SEQUENCE_NAME_SIZE 128

/** @brief A note. */
typedef struct tb_sequence_note
{
    tb_fraction at;               /**< When it begins, in quarter notes. */
    tb_fraction length;           /**< How long it is held; above zero. */
    float note;                   /**< 60 is middle C; fractions are between. 0 to 127. */
    float velocity;               /**< How hard, from 0 to 1. */
    tb_articulation articulation; /**< How it is played. */
} tb_sequence_note;

/** @brief Something that changes while notes sound: a bend, a pedal, a parameter, an
 * instrument. */
typedef struct tb_sequence_change
{
    tb_fraction at; /**< When. */
    /** Over how long it goes from `from` to `value`; zero, or nothing set, for at
     * once, as a pedal and an instrument are. The next change of the same thing ends it. */
    tb_fraction length;
    /** What: #TB_MUSIC_BEND, #TB_MUSIC_PRESSURE, #TB_MUSIC_EXPRESSION, #TB_MUSIC_MODULATION,
     * #TB_MUSIC_SUSTAIN, #TB_MUSIC_PARAMETER or #TB_MUSIC_INSTRUMENT. */
    tb_music_event_kind kind;
    uint32_t index; /**< Of a parameter: its number in the track. Of an instrument: which. */
    float value;    /**< Where it goes. */
    float from;     /**< Where it comes from, when it takes a while. */
} tb_sequence_change;

/** @brief A tempo, from a time on. */
typedef struct tb_sequence_tempo
{
    tb_fraction at;             /**< From when. */
    double quarters_per_minute; /**< 1 to 1000. */
} tb_sequence_tempo;

/** @brief A time signature, from a time on. */
typedef struct tb_sequence_meter
{
    tb_fraction at; /**< From when: where a bar begins. */
    uint32_t beats; /**< Beats in a bar: 1 to 64. */
    uint32_t unit;  /**< What a beat is: 1, 2, 4, 8, 16, 32 or 64, for a whole to a 64th. */
} tb_sequence_meter;

/** @brief How notes in pairs are swung, from a time on. */
typedef struct tb_sequence_swing
{
    tb_fraction at;    /**< From when: where a pair begins. */
    tb_fraction pair;  /**< How long a pair is: 1 swings eighths, and 1/2 sixteenths. */
    tb_fraction share; /**< How much of it the first has: 1/2 is straight, and 2/3 a shuffle. */
} tb_sequence_swing;

/** @brief A part of a piece, to be played in its turn. */
typedef struct tb_sequence_span
{
    tb_fraction from; /**< Its beginning. */
    tb_fraction to;   /**< Its end, which is not in it. */
} tb_sequence_span;

/** @brief A piece of music. */
typedef struct tb_sequence tb_sequence;

/** @brief A time of a whole number over another, for what is written in a program.
 * @param numerator Quarter notes. @param denominator Above zero: 3 for triplets of a quarter.
 * @return The time. Zero where 64 bits cannot hold it in lowest terms. */
TB_API tb_fraction tb_sequence_time(int64_t numerator, int64_t denominator);

/** @brief Make an empty piece: 120 quarters a minute, 4/4, straight.
 * @param allocator Where its memory comes from, and that of what plays it; NULL for the
 * engine's.
 * @return The piece, never NULL, for tb_sequence_destroy(). Running out of memory ends the
 * process. */
TB_API tb_sequence *tb_sequence_create(const tb_allocator *allocator);

/** @brief Release a piece. What plays it has its own copy. @param sequence The piece, or NULL.
 */
TB_API void tb_sequence_destroy(tb_sequence *sequence);

/** @brief Copy a piece. @param sequence Required. @param allocator As tb_sequence_create().
 * @return The copy, never NULL, for tb_sequence_destroy(). */
TB_API tb_sequence *tb_sequence_duplicate(const tb_sequence *sequence,
                                          const tb_allocator *allocator);

/** @brief Add a track. @param sequence Required. @param name Required: what people call it, cut
 * to #TB_SEQUENCE_NAME_SIZE. @param[out] track Its number, on success; NULL for no matter.
 * @return OK, or TOO_LARGE past #TB_SEQUENCE_MOST_TRACKS. */
TB_API tb_sequence_result tb_sequence_add_track(tb_sequence *sequence, const char *name,
                                                size_t *track);

/** @brief How many tracks there are. @param sequence Required. @return The number. */
TB_API size_t tb_sequence_track_count(const tb_sequence *sequence);

/** @brief A track's name. @param sequence Required. @param track Below
 * tb_sequence_track_count().
 * @return Its name, never NULL, until the sequence is changed or destroyed. */
TB_API const char *tb_sequence_track_name(const tb_sequence *sequence, size_t track);

/** @brief Add a note. They need no order. @param sequence Required. @param track Which track.
 * @param note Required; copied.
 * @return OK; INVALID for a time below zero, a length that is not above it, or a note or
 * velocity out of range; TOO_LARGE past #TB_SEQUENCE_MOST_EVENTS. */
TB_API tb_sequence_result tb_sequence_add_note(tb_sequence *sequence, size_t track,
                                               const tb_sequence_note *note);

/** @brief How many notes a track has. @param sequence Required. @param track Which.
 * @return The number. */
TB_API size_t tb_sequence_note_count(const tb_sequence *sequence, size_t track);

/** @brief A note of a track, in the order that they were added. @param sequence Required.
 * @param track Which track. @param index Below tb_sequence_note_count(). @return The note. */
TB_API tb_sequence_note tb_sequence_note_at(const tb_sequence *sequence, size_t track,
                                            size_t index);

/** @brief Take a note out; those after it move down by one. @param sequence Required.
 * @param track Which track. @param index Below tb_sequence_note_count(). */
TB_API void tb_sequence_remove_note(tb_sequence *sequence, size_t track, size_t index);

/** @brief Give a parameter of whatever plays a track a number, for changes to name it by.
 *
 * A piece names parameters, such as `amp.gain`, since it does not know which instrument will
 * play it. What plays it says with tb_sequence_bind_parameter() what each is to that
 * instrument.
 * @param sequence Required. @param track Which track. @param name Required: 1 to 63 bytes.
 * @param[out] number Required: its number in the track, which is the same each time it is asked
 * for.
 * @return OK, or INVALID for a name of no bytes or too many. */
TB_API tb_sequence_result tb_sequence_parameter(tb_sequence *sequence, size_t track,
                                                const char *name, uint32_t *number);

/** @brief How many parameters a track names. @param sequence Required. @param track Which.
 * @return The number. */
TB_API size_t tb_sequence_parameter_count(const tb_sequence *sequence, size_t track);

/** @brief A parameter's name. @param sequence Required. @param track Which track.
 * @param number Below tb_sequence_parameter_count().
 * @return Its name, never NULL, until the sequence is changed or destroyed. */
TB_API const char *tb_sequence_parameter_name(const tb_sequence *sequence, size_t track,
                                              uint32_t number);

/** @brief Say what a parameter is to the instrument that plays a track: the number that the
 * events of a player carry. Unless it is said, it is its number in the track. It is not in a
 * file.
 * @param sequence Required. @param track Which track. @param number Below
 * tb_sequence_parameter_count(). @param index As tb_instrument_preset_find() gives it. */
TB_API void tb_sequence_bind_parameter(tb_sequence *sequence, size_t track, uint32_t number,
                                       uint32_t index);

/** @brief Add a change. They need no order; of two at one time the one added last is heard
 * last.
 * @param sequence Required. @param track Which track. @param change Required; copied.
 * @return OK; INVALID for a time or a length below zero, a kind that is not a change, a pedal
 * or an instrument that takes a while, a parameter that the track has not named, or a value
 * that is no number; TOO_LARGE past #TB_SEQUENCE_MOST_EVENTS. */
TB_API tb_sequence_result tb_sequence_add_change(tb_sequence *sequence, size_t track,
                                                 const tb_sequence_change *change);

/** @brief How many changes a track has. @param sequence Required. @param track Which.
 * @return The number. */
TB_API size_t tb_sequence_change_count(const tb_sequence *sequence, size_t track);

/** @brief A change of a track, in the order that they were added. @param sequence Required.
 * @param track Which track. @param index Below tb_sequence_change_count(). @return The change.
 */
TB_API tb_sequence_change tb_sequence_change_at(const tb_sequence *sequence, size_t track,
                                                size_t index);

/** @brief Take a change out; those after it move down by one. @param sequence Required.
 * @param track Which track. @param index Below tb_sequence_change_count(). */
TB_API void tb_sequence_remove_change(tb_sequence *sequence, size_t track, size_t index);

/** @brief Set the tempo from a time on, in place of one set at that very time.
 * @param sequence Required. @param at From when. @param quarters_per_minute 1 to 1000.
 * @return OK, or INVALID for a time below zero or a tempo out of range. */
TB_API tb_sequence_result tb_sequence_set_tempo(tb_sequence *sequence, tb_fraction at,
                                                double quarters_per_minute);

/** @brief How many tempos there are: at least one. @param sequence Required. @return The
 * number. */
TB_API size_t tb_sequence_tempo_count(const tb_sequence *sequence);

/** @brief A tempo, in the order of their times. The first is at zero. @param sequence Required.
 * @param index Below tb_sequence_tempo_count(). @return The tempo. */
TB_API tb_sequence_tempo tb_sequence_tempo_at(const tb_sequence *sequence, size_t index);

/** @brief Set the time signature from a time on, in place of one set at that very time.
 * @param sequence Required. @param at From when: a bar begins there.
 * @param beats 1 to 64. @param unit 1, 2, 4, 8, 16, 32 or 64.
 * @return OK, or INVALID for a time below zero, or beats or a unit that is none of these. */
TB_API tb_sequence_result tb_sequence_set_meter(tb_sequence *sequence, tb_fraction at,
                                                uint32_t beats, uint32_t unit);

/** @brief How many time signatures there are: at least one. @param sequence Required.
 * @return The number. */
TB_API size_t tb_sequence_meter_count(const tb_sequence *sequence);

/** @brief A time signature, in the order of their times. The first is at zero.
 * @param sequence Required. @param index Below tb_sequence_meter_count(). @return It. */
TB_API tb_sequence_meter tb_sequence_meter_at(const tb_sequence *sequence, size_t index);

/** @brief When a bar begins. @param sequence Required. @param bar Which, from 0.
 * @return The time. Zero where it is too far for 64 bits. */
TB_API tb_fraction tb_sequence_bar_start(const tb_sequence *sequence, uint32_t bar);

/** @brief Swing notes from a time on, in place of what was set at that very time.
 *
 * What is written at the half of a pair, or at halves of its halves, moves to where the swing
 * puts it. What is written in thirds or fifths stays: it is a tuplet, and is played as it is
 * written.
 * @param sequence Required. @param at From when: a pair begins there. @param pair Above zero: 1
 * to swing eighths. @param share Between 0 and 1, neither included: 1/2 is straight, and 2/3 a
 * shuffle.
 * @return OK, or INVALID where a time, a pair or a share is out of range. */
TB_API tb_sequence_result tb_sequence_set_swing(tb_sequence *sequence, tb_fraction at,
                                                tb_fraction pair, tb_fraction share);

/** @brief How many swings are set. @param sequence Required. @return The number, which may be
 * 0. */
TB_API size_t tb_sequence_swing_count(const tb_sequence *sequence);

/** @brief A swing, in the order of their times. @param sequence Required.
 * @param index Below tb_sequence_swing_count(). @return The swing. */
TB_API tb_sequence_swing tb_sequence_swing_at(const tb_sequence *sequence, size_t index);

/** @brief Say in what order its parts are played: repeats, endings and jumps. Each part is
 * played with its own tempos and time signatures, and with its changes as they are there.
 * @param sequence Required. @param spans The parts, copied; NULL with 0 to play it from its
 * beginning to its end. @param count How many.
 * @return OK; INVALID for a part that begins below zero or does not end after it begins;
 * TOO_LARGE for more than 65536. */
TB_API tb_sequence_result tb_sequence_set_order(tb_sequence *sequence,
                                                const tb_sequence_span *spans, size_t count);

/** @brief How many parts its order has. @param sequence Required. @return The number, 0 when it
 * is played from beginning to end. */
TB_API size_t tb_sequence_order_count(const tb_sequence *sequence);

/** @brief A part of its order. @param sequence Required. @param index Below
 * tb_sequence_order_count(). @return The part. */
TB_API tb_sequence_span tb_sequence_order_at(const tb_sequence *sequence, size_t index);

/** @brief Say where it ends, for silence after its last note. A note that ends later moves the
 * end.
 * @param sequence Required. @param end The time. @return OK, or INVALID below zero. */
TB_API tb_sequence_result tb_sequence_set_end(tb_sequence *sequence, tb_fraction end);

/** @brief Where it ends, as it is written: where tb_sequence_set_end() said, or its last note
 * or change ends. @param sequence Required. @return The time. */
TB_API tb_fraction tb_sequence_end(const tb_sequence *sequence);

/** @brief Write a piece as JSON, which tb_sequence_load() reads back the same.
 * @param sequence Required. @param sink Required: where to. @return OK, or OUTPUT_FAILED. */
TB_API tb_sequence_result tb_sequence_save(const tb_sequence *sequence, tb_stream *sink);

/** @brief Read a piece from JSON. Nothing is made of a file with anything wrong in it.
 * @param text Its bytes, UTF-8. @param length How many. @param allocator As
 * tb_sequence_create().
 * @param[out] sequence Required: the caller's on success, for tb_sequence_destroy(); NULL
 * otherwise.
 * @param[out] error Where it is wrong, and what was expected; NULL for no matter.
 * @return OK, MALFORMED, UNSUPPORTED, INVALID or TOO_LARGE. */
TB_API tb_sequence_result tb_sequence_load(const char *text, size_t length,
                                           const tb_allocator *allocator, tb_sequence **sequence,
                                           tb_sound_file_error *error);

#endif
