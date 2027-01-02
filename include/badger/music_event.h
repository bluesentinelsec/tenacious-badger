/** @file music_event.h
 * @brief Musical events: what a player does to an instrument, and when.
 *
 * They are the one language between what knows music and what makes sound. A sequencer, a MIDI
 * port, a score and a program's own code write them; an instrument (badger/instrument.h) reads
 * them. An event knows nothing of where it came from, and holds no pointer, so that it is copied
 * freely and goes from thread to thread.
 *
 * @code
 * const tb_music_event events[] = {
 *     tb_music_note_on(0, 1, 60.0f, 0.8f),
 *     tb_music_note_off(12000, 1),  // a quarter of a second later, at 48 kHz
 * };
 * tb_instrument_render(instrument, events, 2, left, right, 24000);
 * @endcode
 *
 * @par Threading Thread-safe: events are values.
 */
#ifndef TB_MUSIC_EVENT_H
#define TB_MUSIC_EVENT_H

#include "badger/api.h"

#include <stdbool.h>
#include <stdint.h>

/** @brief What an event does. */
typedef enum tb_music_event_kind
{
    TB_MUSIC_NOTE_ON,     /**< A note begins: `id`, `note`, `value` its velocity, `articulation`. */
    TB_MUSIC_NOTE_OFF,    /**< The note of `id` is let go. */
    TB_MUSIC_BEND,        /**< `value` semitones, of the note of `id`, or of all for 0. */
    TB_MUSIC_PRESSURE,    /**< `value` from 0 to 1, of the note of `id`, or of all for 0. */
    TB_MUSIC_EXPRESSION,  /**< `value` from 0 to 1: how loud, within what the notes are. */
    TB_MUSIC_MODULATION,  /**< `value` from 0 to 1: a player's wheel, which brings vibrato. */
    TB_MUSIC_SUSTAIN,     /**< `value` above 0.5 holds notes that are let go, until it falls. */
    TB_MUSIC_PARAMETER,   /**< The parameter numbered `index` goes to `value`. */
    TB_MUSIC_RELEASE_ALL, /**< Every note is let go, the pedal with them. */
    TB_MUSIC_SILENCE,     /**< Every note ends, in a few milliseconds and with no release. */
    /** Bends, pressure, expression, modulation and the pedal go back to where a player's hands
     * rest. */
    TB_MUSIC_RESET_CONTROLS,
    TB_MUSIC_PARAMETER_REST, /**< The parameter numbered `index` goes back to its preset's value. */
    /** From here on the notes are for the instrument numbered `index`, of those that whoever plays
     * them has. An instrument itself does nothing at it. */
    TB_MUSIC_INSTRUMENT
} tb_music_event_kind;

/** @brief How a note is played. An instrument does what it can of these. */
typedef enum tb_articulation
{
    TB_ARTICULATION_NORMAL,   /**< As the instrument is played. */
    TB_ARTICULATION_MUTE,     /**< Damped: a palm on the strings, a hand on the drum. */
    TB_ARTICULATION_GHOST,    /**< Barely there. */
    TB_ARTICULATION_LEGATO,   /**< Joined to the note before, without an attack of its own. */
    TB_ARTICULATION_SLIDE,    /**< Reached from the note before. */
    TB_ARTICULATION_HARMONIC, /**< A string touched, not pressed. */
    TB_ARTICULATION_COUNT     /**< How many there are. */
} tb_articulation;

/** @brief One thing a player does. */
typedef struct tb_music_event
{
    tb_music_event_kind kind; /**< What. */
    uint32_t frame;           /**< When: frames from the beginning of the block it is given with. */
    uint32_t id;              /**< Which note, by a number of the writer's; 0 is none. */
    uint32_t index;           /**< Which parameter. */
    float note;               /**< A note's number, 60 for middle C; fractions are between. */
    float value;              /**< How much. */
    tb_articulation articulation; /**< How a note is played. */
} tb_music_event;

/** @brief Musical time during some frames in which its tempo holds. */
typedef struct tb_music_clock
{
    double quarters;           /**< Quarter notes, at the first frame. */
    double quarters_per_frame; /**< How many pass in a frame, or would if time went on. */
    bool running; /**< Whether time goes on; where it does not, `quarters` is where it waits. */
} tb_music_clock;

/** @brief A note begins. @param frame When. @param id A number for it, which its end names: not 0.
 * Notes that sound at once have different ones. @param note 60 is middle C.
 * @param velocity How hard, from 0 to 1. @return The event. */
TB_API tb_music_event tb_music_note_on(uint32_t frame, uint32_t id, float note, float velocity);

/** @brief A note is let go. @param frame When. @param id As it began. @return The event. */
TB_API tb_music_event tb_music_note_off(uint32_t frame, uint32_t id);

/** @brief An event that is a kind and a value, of the whole instrument. @param frame When.
 * @param kind What. @param value How much. @return The event. */
TB_API tb_music_event tb_music_control(uint32_t frame, tb_music_event_kind kind, float value);

/** @brief A parameter moves. @param frame When. @param index Which, as
 * tb_instrument_preset_find() numbers them. @param value Where to. @return The event. */
TB_API tb_music_event tb_music_parameter(uint32_t frame, uint32_t index, float value);

/** @brief The name of an articulation. @param articulation One. @return As `"normal"`; static,
 * never NULL. */
TB_API const char *tb_articulation_name(tb_articulation articulation);

#endif
