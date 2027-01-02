/** @file midi_map.h
 * @brief Makes musical events of MIDI messages, so that a keyboard plays an instrument.
 *
 * @code
 * tb_midi_map *map = tb_midi_map_create(NULL, NULL);
 * tb_music_event events[TB_MIDI_MAP_MOST_EVENTS];
 * const size_t count = tb_midi_map_take(map, &message, frame, events, TB_MIDI_MAP_MOST_EVENTS);
 * tb_instrument_render(instrument, events, count, left, right, frames);
 * @endcode
 *
 * **Keys** become notes, with the velocity that they were struck with. **The wheels**, the pedal,
 * the volume, expression and pressure become the events of that name. **A program** becomes
 * #TB_MUSIC_INSTRUMENT. **Any controller** may move a parameter of the instrument instead, between
 * two values, with tb_midi_map_bind().
 *
 * **Guitars and other instruments with a channel for each string** work as they are: a map that
 * listens to every channel gives each channel's bends and pressure to the notes of that channel
 * alone. A note that begins on a bent channel begins at the pitch it is bent to.
 *
 * @par Threading
 * Externally synchronized: a map belongs to the thread that takes messages. Taking one allocates
 * nothing.
 */
#ifndef TB_MIDI_MAP_H
#define TB_MIDI_MAP_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/midi.h"
#include "badger/music_event.h"

#include <stddef.h>
#include <stdint.h>

/** @brief Every channel, for tb_midi_map_options::channel. */
#define TB_MIDI_EVERY_CHANNEL (-1)
/** @brief The most events that come of one message. */
#define TB_MIDI_MAP_MOST_EVENTS ((size_t)136)

/** @brief What a map listens to. */
typedef struct tb_midi_map_options
{
    int channel; /**< 0 to 15, or #TB_MIDI_EVERY_CHANNEL. */
    /** How many semitones the pitch wheel bends each way, 0 to 96; 2 unless it is set, as keyboards
     * have it. A device may set it itself, as the registered parameter 0. */
    float bend_range;
} tb_midi_map_options;

/** @brief What a map listens to unless it is told: every channel, and a wheel of 2 semitones. */
#define TB_MIDI_MAP_OPTIONS_DEFAULT {TB_MIDI_EVERY_CHANNEL, 2.0f}

/** @brief Makes events of messages. */
typedef struct tb_midi_map tb_midi_map;

/** @brief Make a map. @param options What it listens to, or NULL for #TB_MIDI_MAP_OPTIONS_DEFAULT;
 * a value out of range is brought into it. @param allocator Where its memory comes from, copied;
 * NULL is the engine's heap. @return The caller's, never NULL; release it with
 * tb_midi_map_destroy().
 * @par Errors Running out of memory ends the process. */
TB_API tb_midi_map *tb_midi_map_create(const tb_midi_map_options *options,
                                       const tb_allocator *allocator);

/** @brief Release a map. @param map It, or NULL. */
TB_API void tb_midi_map_destroy(tb_midi_map *map);

/** @brief Let a controller move a parameter, in place of what it did. @param map Required.
 * @param controller Which, 0 to 119. @param parameter Its number, as tb_instrument_preset_find()
 * gives it. @param low Its value where the controller is at 0. @param high Where it is at 127; it
 * may be below `low`. */
TB_API void tb_midi_map_bind(tb_midi_map *map, uint8_t controller, uint32_t parameter, float low,
                             float high);

/** @brief Let a controller do what it does by itself again. @param map Required.
 * @param controller Which, 0 to 119. */
TB_API void tb_midi_map_unbind(tb_midi_map *map, uint8_t controller);

/** @brief Take a message. @param map Required. @param message Required.
 * @param frame The frame of a block at which it takes effect, which its events have.
 * @param[out] events Required: room for them. @param room At least #TB_MIDI_MAP_MOST_EVENTS.
 * @return How many events come of it, which may be none. */
TB_API size_t tb_midi_map_take(tb_midi_map *map, const tb_midi_message *message, uint32_t frame,
                               tb_music_event *events, size_t room);

/** @brief Let go of every note and put every control at rest, as when a device goes.
 * @param map Required. @param frame As tb_midi_map_take(). @param[out] events Required.
 * @param room At least #TB_MIDI_MAP_MOST_EVENTS. @return How many events there are. */
TB_API size_t tb_midi_map_reset(tb_midi_map *map, uint32_t frame, tb_music_event *events,
                                size_t room);

#endif
