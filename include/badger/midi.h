/** @file midi.h
 * @brief MIDI 1.0 messages: read from the bytes of a port, and written as them.
 *
 * A message is what a keyboard, a controller or a synthesizer says. badger/midi_map.h makes musical
 * events of messages, for instruments; badger/midi_file.h reads and writes files of them.
 *
 * @code
 * tb_midi_parser parser = TB_ZERO;
 * tb_midi_message message = TB_ZERO;
 * for (size_t index = 0; index < count; index++)
 * {
 *     if (tb_midi_parser_take(&parser, bytes[index], now, &message))
 *     {
 *         // a whole message
 *     }
 * }
 * @endcode
 *
 * @par Threading
 * Externally synchronized: a parser belongs to whoever feeds it. Messages are values.
 */
#ifndef TB_MIDI_H
#define TB_MIDI_H

#include "badger/api.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief What a message says. */
typedef enum tb_midi_kind
{
    TB_MIDI_NOTE_OFF,     /**< A key is let go: `number`, and `value` how fast. */
    TB_MIDI_NOTE_ON,      /**< A key is pressed: `number`, and `value` how hard; 0 lets it go. */
    TB_MIDI_KEY_PRESSURE, /**< How hard the key `number` is held: `value`. */
    TB_MIDI_CONTROL,      /**< The controller `number` is at `value`. */
    TB_MIDI_PROGRAM,      /**< The channel takes the sound `number`. */
    TB_MIDI_CHANNEL_PRESSURE, /**< How hard the keys are held: `value`. */
    TB_MIDI_BEND,             /**< The wheel is at `value`: 0 to 16383, and 8192 at rest. */
    TB_MIDI_SYSTEM_EXCLUSIVE, /**< A maker's own, in `bytes`. */
    TB_MIDI_TIME_CODE,        /**< A quarter of a frame: `value`. */
    TB_MIDI_SONG_POSITION,    /**< `value` sixteenths from the beginning: 0 to 16383. */
    TB_MIDI_SONG_SELECT,      /**< Which song: `number`. */
    TB_MIDI_TUNE_REQUEST,     /**< Tune yourself. */
    TB_MIDI_CLOCK,            /**< One of 24 in a quarter. */
    TB_MIDI_START,            /**< Play from the beginning. */
    TB_MIDI_CONTINUE,         /**< Play on. */
    TB_MIDI_STOP,             /**< Stop. */
    TB_MIDI_ACTIVE_SENSING,   /**< Still here. */
    TB_MIDI_RESET             /**< Be as when switched on. */
} tb_midi_kind;

/** @brief The controllers that the engine knows by name. */
typedef enum tb_midi_controller
{
    TB_MIDI_CONTROLLER_MODULATION = 1,  /**< The modulation wheel. */
    TB_MIDI_CONTROLLER_DATA = 6,        /**< The value of a registered parameter. */
    TB_MIDI_CONTROLLER_VOLUME = 7,      /**< A channel's volume. */
    TB_MIDI_CONTROLLER_EXPRESSION = 11, /**< Loudness within the volume. */
    TB_MIDI_CONTROLLER_DATA_FINE = 38,  /**< The rest of that value. */
    TB_MIDI_CONTROLLER_SUSTAIN = 64,    /**< The sustain pedal: down from 64 on. */
    TB_MIDI_CONTROLLER_OTHER_FINE = 98, /**< A maker's parameter is chosen. */
    TB_MIDI_CONTROLLER_OTHER = 99,      /**< A maker's parameter is chosen. */
    TB_MIDI_CONTROLLER_REGISTERED_FINE =
        100,                             /**< A registered parameter is chosen: the low part. */
    TB_MIDI_CONTROLLER_REGISTERED = 101, /**< A registered parameter is chosen: the high part. */
    TB_MIDI_CONTROLLER_SOUND_OFF = 120,  /**< Silence, at once. */
    TB_MIDI_CONTROLLER_RESET = 121,      /**< Controllers go back to rest. */
    TB_MIDI_CONTROLLER_NOTES_OFF = 123   /**< Every key is let go. */
} tb_midi_controller;

/** @brief The channel of drums in General MIDI, counted from 0. */
#define TB_MIDI_DRUM_CHANNEL 9
/** @brief Where the pitch wheel rests. */
#define TB_MIDI_BEND_CENTER 8192
/** @brief The bytes that a message takes, but for a maker's own. */
#define TB_MIDI_MOST_BYTES 3
/** @brief The bytes of a maker's own message that a parser keeps. */
#define TB_MIDI_MOST_EXCLUSIVE 256

/** @brief A message. */
typedef struct tb_midi_message
{
    tb_midi_kind kind;    /**< What it says. */
    uint8_t channel;      /**< To which channel, 0 to 15, of the kinds that have one. */
    uint8_t number;       /**< Which key, controller, program or song. */
    uint16_t value;       /**< How much. */
    uint64_t time;        /**< When it came, in whatever unit it was given in. */
    const uint8_t *bytes; /**< Of a maker's own: what is between its first byte and its last. */
    size_t length;        /**< How many of them. */
} tb_midi_message;

/** @brief What a parser remembers between bytes. Zeroed, it is at a beginning. */
typedef struct tb_midi_parser
{
    uint8_t status;    /**< The message that data is for; 0 for none. */
    uint8_t data[2];   /**< What has come of it. */
    uint8_t count;     /**< How many bytes of it. */
    bool is_running;   /**< A message of `status` is whole: others may follow without it. */
    bool is_exclusive; /**< Within a maker's own message. */
    bool is_too_long;  /**< It is longer than is kept, and will be left out. */
    size_t length;     /**< Bytes of it kept. */
    uint64_t time;     /**< When the message began. */
    uint8_t exclusive[TB_MIDI_MOST_EXCLUSIVE]; /**< They. */
} tb_midi_parser;

/** @brief Take the next byte that came. Bytes that are part of no message are passed over, and a
 * message that another cuts short is left out. @param parser Required.
 * @param byte The byte. @param time When it came; a message has the time of its first byte.
 * @param[out] message Required: written when one is whole. A maker's own borrows its bytes from the
 * parser, until the next byte is taken.
 * @return Whether one is. */
TB_API bool tb_midi_parser_take(tb_midi_parser *parser, uint8_t byte, uint64_t time,
                                tb_midi_message *message);

/** @brief Write a message as bytes, its first byte always among them.
 * @param message Required; its channel, number and value are cut to the bits that they have.
 * @param[out] bytes Required: room for `room` of them. @param room #TB_MIDI_MOST_BYTES is enough
 * for all but a maker's own, which takes two more than its length.
 * @return How many were written; 0 when there is no room. */
TB_API size_t tb_midi_encode(const tb_midi_message *message, uint8_t *bytes, size_t room);

/** @brief A key is pressed. @param channel 0 to 15. @param key 60 is middle C.
 * @param velocity 1 to 127. @return The message. */
TB_API tb_midi_message tb_midi_note_on(uint8_t channel, uint8_t key, uint8_t velocity);

/** @brief A key is let go. @param channel 0 to 15. @param key Which. @return The message. */
TB_API tb_midi_message tb_midi_note_off(uint8_t channel, uint8_t key);

/** @brief A controller moves. @param channel 0 to 15. @param controller Which: 0 to 127.
 * @param value 0 to 127. @return The message. */
TB_API tb_midi_message tb_midi_control(uint8_t channel, uint8_t controller, uint8_t value);

/** @brief The pitch wheel moves. @param channel 0 to 15. @param value 0 to 16383.
 * @return The message. */
TB_API tb_midi_message tb_midi_bend(uint8_t channel, uint16_t value);

/** @brief What a kind is called, for a message. @param kind Any. @return Static, never NULL. */
TB_API const char *tb_midi_kind_name(tb_midi_kind kind);

#endif
