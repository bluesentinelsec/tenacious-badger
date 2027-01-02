/** @file band.h
 * @brief A band: instruments that play a piece together, and that can be played live.
 *
 * @code
 * tb_band *band = NULL;
 * size_t bass = 0;
 * tb_band_create(NULL, &band);
 * tb_band_add(band, "bass", "bass-guitar", &bass);   // part 0 plays track 0 of a piece
 * tb_band_add(band, "drums", "jazz-drums", NULL);   // part 1 plays track 1
 * tb_band_play(band, piece);
 *
 * tb_audio_play_unit(audio, tb_band_render, band, NULL, NULL);  // or any other render callback
 *
 * const tb_music_event key = tb_music_note_on(0, 1, 48.0f, 0.8f);
 * tb_band_send(band, bass, &key);                   // live, over the piece
 * @endcode
 *
 * A **part** is a place in the band with a name, a volume, a side, and one or more instruments of
 * which one plays at a time. Part 0 plays the first track of a piece, part 1 the second, and so on.
 *
 * - **Where a piece changes its instrument**, the part's instrument of that number plays the notes
 *   from there on, and the one before rings out. An instrument that a part was not given changes
 *   nothing, and is counted.
 * - **Parameters that a piece moves** are found by their names in whichever instruments have them.
 * - **Live notes** go beside those of the piece and never end one of them.
 *
 * This is the productivity layer of music. It is made of tb_instrument, tb_sequencer, tb_sound_rack
 * and tb_midi_map, each of which is used alone as well, and hands them out: a piece is paused,
 * looped and slowed with tb_band_sequencer(), an instrument changed with tb_band_instrument(), and
 * an effect with tb_band_rack().
 *
 * A band opens no device, no file and no port. What it renders goes wherever its caller puts it.
 *
 * @par Threading
 * Stage-owned. A band has two sides: **one thread renders it**, which may be an audio callback, and
 * **one controls it**, with every function that does not say otherwise. They run at the same time.
 * Rendering allocates nothing, waits for nothing and reads no file.
 */
#ifndef TB_BAND_H
#define TB_BAND_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/instrument.h"
#include "badger/midi_map.h"
#include "badger/midi_port.h"
#include "badger/music_event.h"
#include "badger/sequence.h"
#include "badger/sequencer.h"
#include "badger/sound_graph.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief What happened, or why not. */
typedef enum tb_band_result
{
    TB_BAND_OK,        /**< Success. */
    TB_BAND_INVALID,   /**< A rate or a value is out of range. */
    TB_BAND_NOT_FOUND, /**< The catalog has no instrument of the name, or its type was removed. */
    TB_BAND_TOO_LARGE, /**< There is no room for another part or instrument, or a piece is over the
                          limit of tb_sequencer_create(). */
    TB_BAND_BUSY /**< The last one given is not taken up yet: render a block, and ask again. */
} tb_band_result;

/** @brief The name of a result. @param result One. @return As `"ok"`, `"busy"`; static, never
 * NULL. @par Threading Thread-safe. */
TB_API const char *tb_band_result_name(tb_band_result result);

/** @brief The most parts of a band. */
#define TB_BAND_MOST_PARTS ((size_t)256)
/** @brief The most instruments of a part. */
#define TB_BAND_MOST_INSTRUMENTS ((size_t)256)
/** @brief The bytes of a part's name, its NUL included. */
#define TB_BAND_NAME_SIZE 64

/** @brief Instruments that play together. */
typedef struct tb_band tb_band;

/** @brief What a band is made with. */
typedef struct tb_band_options
{
    float rate; /**< Frames a second, 8000 to 192000: that of what plays it. */
    /** The kinds of instruments and effects there are; borrowed until the band is destroyed. NULL
     * for the engine's own. */
    tb_instrument_types *types;
    const tb_allocator *allocator; /**< Where memory comes from, copied; NULL for the engine's. It
                                      is never called by rendering. */
} tb_band_options;

/** @brief The options of a band unless it is told otherwise: 48 kHz, and the engine's types. */
#define TB_BAND_OPTIONS_INIT {48000.0f, NULL, NULL}

/** @brief Make a band with no parts. @param options NULL for #TB_BAND_OPTIONS_INIT.
 * @param[out] band Required: the caller's on success, for tb_band_destroy(); NULL otherwise.
 * @return OK, or INVALID for a rate. @par Errors Running out of memory ends the process. */
TB_API tb_band_result tb_band_create(const tb_band_options *options, tb_band **band);

/** @brief Release a band that nothing renders any more, with its instruments. @param band It, or
 * NULL. */
TB_API void tb_band_destroy(tb_band *band);

/** @brief The kinds of instruments and effects a band knows, to add a program's own to.
 * @param band Required. @return Never NULL: those of its options, or the band's own until it is
 * destroyed. */
TB_API tb_instrument_types *tb_band_types(const tb_band *band);

/** @name Parts
 * @{ */

/** @brief Add a part that plays an instrument of the catalog. The primitive is
 * tb_band_add_preset(). @param band Required. @param name Required: what people call it, cut at 63
 * bytes, at a character. @param instrument Required: as tb_instrument_catalog_find(), such as
 * `"jazz-guitar"`. @param[out] part Its number, one more than that of the part before; NULL for no
 * matter. @return OK; NOT_FOUND; or TOO_LARGE. */
TB_API tb_band_result tb_band_add(tb_band *band, const char *name, const char *instrument,
                                  size_t *part);

/** @brief Add a part that plays a preset, as its instrument 0. @param band Required.
 * @param name As tb_band_add(). @param preset Required; copied. @param[out] part As tb_band_add().
 * @return OK or TOO_LARGE. */
TB_API tb_band_result tb_band_add_preset(tb_band *band, const char *name,
                                         const tb_instrument_preset *preset, size_t *part);

/** @brief Give a part the instrument of a number, or another preset for the one it has: what sounds
 * goes on, as tb_instrument_replace() says. @param band Required. @param part Below
 * tb_band_part_count(). @param number Which, as a piece's changes of instrument name it: 0 is what
 * a part begins with, and a MIDI file's are its programs. @param preset Required; copied.
 * @return OK; TOO_LARGE; or BUSY while the last preset of that number is not taken up. */
TB_API tb_band_result tb_band_set_instrument(tb_band *band, size_t part, uint32_t number,
                                             const tb_instrument_preset *preset);

/** @brief How many parts there are. @param band Required. @return The number. */
TB_API size_t tb_band_part_count(const tb_band *band);

/** @brief What a part is called. @param band Required. @param part Below tb_band_part_count().
 * @return Its name, never NULL; the band's until it is destroyed. */
TB_API const char *tb_band_part_name(const tb_band *band, size_t part);

/** @brief An instrument of a part, to move its parameters, and to see or to save what it has
 * become. @param band Required. @param part Below tb_band_part_count(). @param number As
 * tb_band_set_instrument(). @return The band's until it is destroyed, for the controlling side of
 * badger/instrument.h alone; NULL when the part has none of the number. */
TB_API tb_instrument *tb_band_instrument(const tb_band *band, size_t part, uint32_t number);

/** @brief Move a parameter of every instrument of a part that has it. The primitive is
 * tb_instrument_set(). @param band Required. @param part Below tb_band_part_count().
 * @param name Required: as tb_instrument_preset_find(). @param value The nearest it takes is used.
 * @return False when none of them has it, or one found no room for it, as
 * tb_instrument_set(). */
TB_API bool tb_band_set_parameter(tb_band *band, size_t part, const char *name, float value);

/** @brief How loud a part is, beside what its instrument is. @param band Required.
 * @param part Below tb_band_part_count(). @param gain 0 for silence to 4; 1 unless it is set. What
 * is no number is 0. It moves within 5 ms. */
TB_API void tb_band_set_gain(tb_band *band, size_t part, float gain);

/** @brief Which side a part is on. @param band Required. @param part Below tb_band_part_count().
 * @param pan -1 for the left to 1 for the right; 0 unless it is set. It takes from the other side,
 * as tb_mixer_set_pan() does, within 5 ms. */
TB_API void tb_band_set_pan(tb_band *band, size_t part, float pan);
/** @} */

/** @name Live
 * @{ */

/** @brief Play a part by hand: what it is sent happens at the beginning of the next block.
 * @param band Required. @param part Below tb_band_part_count(). @param event Required; copied. Its
 * frame means nothing. The id of a note is below 2^30. A parameter is numbered as the preset that
 * plays numbers it, for the instrument that plays. @return False when 256 wait, and this one is
 * dropped and counted. */
TB_API bool tb_band_send(tb_band *band, size_t part, const tb_music_event *event);

/** @brief Let a part listen to a MIDI port: what is played is heard in the next block, with no
 * other thread between. @param band Required. @param part Below tb_band_part_count().
 * @param input The port, which nothing else may take from; borrowed until the part listens to
 * another or to none. NULL to listen no more, which lets go of what it held.
 * @param map What its messages mean; as `input`, and the band's alone. NULL where that is NULL.
 *
 * It waits for the block that is being rendered to end, and no longer: once it returns, the port
 * and the map before are the caller's again. */
TB_API void tb_band_listen(tb_band *band, size_t part, tb_midi_input *input, tb_midi_map *map);
/** @} */

/** @name Pieces
 * @{ */

/** @brief Play a piece from its beginning, in place of the one there was. Its tracks go to the
 * parts in their order; those past the last part are not heard. @param band Required.
 * @param piece Required; what is needed of it is copied. @return OK; TOO_LARGE; or BUSY. */
TB_API tb_band_result tb_band_play(tb_band *band, const tb_sequence *piece);

/** @brief Change the piece where it is, as an editor does: it plays on, or waits on, at the same
 * quarter. Where there was none it waits at its beginning. @param band Required.
 * @param piece As tb_band_play(). @return As tb_band_play(). */
TB_API tb_band_result tb_band_change(tb_band *band, const tb_sequence *piece);

/** @brief What plays the piece: pause, seek, loop and slow it, and ask where it is.
 * @param band Required. @return The band's until it is destroyed, for the controlling side of
 * badger/sequencer.h alone; NULL before there is a piece. */
TB_API tb_sequencer *tb_band_sequencer(const tb_band *band);
/** @} */

/** @name The mix
 * @{ */

/** @brief Make the graph that a band of these parts is usually mixed with: a channel for each part,
 * a room that they share, and a limiter on the whole. Change it and give it to
 * tb_band_set_graph(). @param band Required. @param[out] graph Required: the caller's, for
 * tb_sound_graph_destroy(). Each channel is `part_0`, `part_1` and on, the room `room`, and the
 * limiter `limiter`. @return OK, or NOT_FOUND where tb_band_types() has none of these effects. */
TB_API tb_band_result tb_band_make_graph(const tb_band *band, tb_sound_graph **graph);

/** @brief Mix the parts with a graph: its first input is part 0, its second part 1, and so on.
 * Parts past its last input are added to its `master` as they are, and so is every part before
 * there is a graph. @param band Required. @param graph Required; copied. It replaces the one there
 * was as tb_sound_rack_replace() says. @return OK or BUSY. */
TB_API tb_band_result tb_band_set_graph(tb_band *band, const tb_sound_graph *graph);

/** @brief The graph at work, to move its parameters. @param band Required. @return The band's until
 * it is destroyed, for the controlling side of badger/sound_graph.h alone; NULL before
 * tb_band_set_graph(). */
TB_API tb_sound_rack *tb_band_rack(const tb_band *band);
/** @} */

/** @name Sound
 * @{ */

/** @brief Render the next frames, interleaved: a #tb_audio_render_function whose context is the
 * band, for a device, for a mixer's unit, or for a file. @param context The band. Required.
 * @param[out] output Written: `frames` times `channels`. With one channel it is the middle of the
 * two sides; those past the second are silent. @param frames How many. @param channels At least 1.
 * @par Threading Stage-owned: the rendering thread's. It neither allocates nor waits. */
TB_API void tb_band_render(void *context, float *output, size_t frames, uint32_t channels);

/** @brief Render the next frames into each output of the band's graph: stems. @param band Required.
 * @param outputs Where each goes, `master` first, in the order of the graph; written. Without a
 * graph there is `master` alone. @param output_count How many; the rest are not heard.
 * @param frames How many.
 * @par Threading Stage-owned: the rendering thread's. It neither allocates nor waits. */
TB_API void tb_band_process(tb_band *band, const tb_sound_out *outputs, size_t output_count,
                            size_t frames);

/** @brief What a band is doing. */
typedef struct tb_band_status
{
    size_t voices;  /**< That sound. */
    size_t dropped; /**< Live events that found no room. */
    size_t missing; /**< Changes to an instrument that the part was not given. */
    bool playing;   /**< A piece plays. */
    bool silent;    /**< Nothing sounds, and nothing will until something is played. */
} tb_band_status;

/** @brief What a band is doing. A piece is over, and has died away, once it is neither playing nor
 * sounding. @param band Required. @param[out] status Required. */
TB_API void tb_band_get_status(const tb_band *band, tb_band_status *status);
/** @} */

#endif
