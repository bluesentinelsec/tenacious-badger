/** @file sequencer.h
 * @brief Plays a sequence: turns musical time into events at the very frames where they belong.
 *
 * A player opens no device and holds no instrument. Each block, it is asked what happens in it, and
 * gives every track its events, for whatever plays that track.
 *
 * @code
 * tb_sequencer *player = NULL;
 * tb_sequencer_create(piece, 48000.0f, NULL, &player);
 * tb_sequencer_play(player);
 *
 * // wherever sound is made, for each block:
 * size_t done = 0;
 * while (done < frames)
 * {
 *     const size_t step = tb_sequencer_advance(player, frames - done);
 *     for (size_t track = 0; track < track_count; track++)
 *     {
 *         size_t count = 0;
 *         const tb_music_event *events = tb_sequencer_events(player, track, &count);
 *         tb_instrument_render(instruments[track], events, count, left[track] + done,
 *                              right[track] + done, step);
 *     }
 *     done += step;
 * }
 * @endcode
 *
 * Every track is given its events of every step, a step of no frames included.
 *
 * **Exact.** An event is at the frame nearest to its time, however large the blocks are, however
 * long the piece has played and however often it has looped. The same piece and the same commands
 * give the same events.
 *
 * **Nothing hangs.** Wherever a player leaves a place, to pause, to jump, to loop or at the end, it
 * lets go of the notes that it holds and lifts the pedal. Wherever it arrives, it sets every bend,
 * pedal, parameter and instrument as they are there, and begins again what is held there.
 *
 * @par Threading
 * Stage-owned. A player has two sides: **one thread advances it**, which may be an audio callback,
 * and **one controls it**, with the functions that say so. They run at the same time. Advancing
 * allocates nothing and waits for nothing.
 */
#ifndef TB_SEQUENCER_H
#define TB_SEQUENCER_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/music_event.h"
#include "badger/sequence.h"

#include <stdbool.h>
#include <stddef.h>

/** @brief A player of a sequence. */
typedef struct tb_sequencer tb_sequencer;

/** @brief The slowest and the fastest that a piece is played, where 1 is as it is written. */
#define TB_SEQUENCER_LEAST_SPEED 0.0625
/** @brief The fastest that a piece is played. */
#define TB_SEQUENCER_MOST_SPEED 16.0

/** @brief Make a player, which waits at the beginning. @param sequence Required; what is needed
 * of it is copied. @param rate Frames a second, 8000 to 384000. @param allocator Where its
 * memory comes from; NULL for the engine's. @param[out] sequencer Required: the caller's on
 * success, for tb_sequencer_destroy(); NULL otherwise.
 * @return OK; INVALID for a rate; TOO_LARGE for over 16 million events once its parts are in
 * the order they are played. */
TB_API tb_sequence_result tb_sequencer_create(const tb_sequence *sequence, float rate,
                                              const tb_allocator *allocator,
                                              tb_sequencer **sequencer);

/** @brief Release a player that nothing advances any more. @param sequencer It, or NULL. */
TB_API void tb_sequencer_destroy(tb_sequencer *sequencer);

/** @brief Play another sequence, or the same one changed, from the quarter where it is.
 * @param sequencer Required. @param sequence Required; what is needed of it is copied.
 * @return OK; BUSY while the last one given waits for a step; TOO_LARGE as
 * tb_sequencer_create().
 * @par Threading Stage-owned: the controlling thread's. */
TB_API tb_sequence_result tb_sequencer_replace(tb_sequencer *sequencer,
                                               const tb_sequence *sequence);

/** @brief Play on from where it is, from the next step. @param sequencer Required.
 * @return False when 64 commands wait for a step already, and this one is not taken.
 * @par Threading Stage-owned: the controlling thread's. */
TB_API bool tb_sequencer_play(tb_sequencer *sequencer);

/** @brief Stop where it is. What it holds is let go. @param sequencer Required.
 * @return As tb_sequencer_play(). @par Threading Stage-owned: the controlling thread's. */
TB_API bool tb_sequencer_pause(tb_sequencer *sequencer);

/** @brief Go to another place, playing or not. @param sequencer Required.
 * @param quarters Quarter notes from the beginning as it is performed, its repeats counted;
 * brought to what there is of it. @return As tb_sequencer_play(). @par Threading The
 * controlling thread's. */
TB_API bool tb_sequencer_seek(tb_sequencer *sequencer, double quarters);

/** @brief Play a part round and round, without a gap. A player that is past its end plays on.
 * @param sequencer Required. @param from Quarters, as tb_sequencer_seek(): its beginning.
 * @param to Its end: at least 1/64 after its beginning. @return As tb_sequencer_play(), and
 * false for a part that is too short or begins below zero. @par Threading The controlling
 * thread's. */
TB_API bool tb_sequencer_loop(tb_sequencer *sequencer, double from, double to);

/** @brief Play on past the end of what was looped. @param sequencer Required.
 * @return As tb_sequencer_play(). @par Threading Stage-owned: the controlling thread's. */
TB_API bool tb_sequencer_end_loop(tb_sequencer *sequencer);

/** @brief Play faster or slower, at the same pitch. @param sequencer Required.
 * @param speed Brought between #TB_SEQUENCER_LEAST_SPEED and #TB_SEQUENCER_MOST_SPEED; 1 is as
 * it is written. @return As tb_sequencer_play(). @par Threading Stage-owned: the controlling
 * thread's. */
TB_API bool tb_sequencer_set_speed(tb_sequencer *sequencer, double speed);

/** @brief Where it was at the end of the last step. @param sequencer Required. @return Quarters
 * from the beginning as it is performed, to a 1024th. @par Threading Thread-safe. */
TB_API double tb_sequencer_position(const tb_sequencer *sequencer);

/** @brief Whether it was playing at the end of the last step. It stops by itself at the end.
 * @param sequencer Required. @return Whether it was. @par Threading Thread-safe. */
TB_API bool tb_sequencer_is_playing(const tb_sequencer *sequencer);

/** @brief How long it is, as it is performed and at the speed it is written in.
 * @param sequencer Required. @param[out] quarters In quarters; NULL for no matter.
 * @return Seconds. @par Threading Stage-owned: the controlling thread's. */
TB_API double tb_sequencer_duration(const tb_sequencer *sequencer, double *quarters);

/** @brief Go on by some frames. @param sequencer Required. @param frames The most to go on by.
 * @return How many it went on by: fewer where the tempo changes or the player jumps, and fewer, or
 * none, where more happens than one step has room for. Ask again for the rest. @par Threading The
 * advancing thread's. It neither allocates nor waits. */
TB_API size_t tb_sequencer_advance(tb_sequencer *sequencer, size_t frames);

/** @brief Musical time in the step just made, for what follows the beat: an arpeggiator, an echo.
 *
 * It is one line through the whole step: a step ends where the tempo changes and where the player
 * jumps, stops or begins again. @param sequencer Required. @return The time.
 * @par Threading Stage-owned: the advancing thread's. */
TB_API tb_music_clock tb_sequencer_clock(const tb_sequencer *sequencer);

/** @brief What happens on a track in the step just made. @param sequencer Required.
 * @param track Its number in the sequence; one that is not there has no events.
 * @param[out] count Required: how many.
 * @return The events, in the order of their frames, which count from the beginning of the step.
 * The player's, until it is advanced again. Never NULL.
 * @par Threading Stage-owned: the advancing thread's. */
TB_API const tb_music_event *tb_sequencer_events(const tb_sequencer *sequencer, size_t track,
                                                 size_t *count);

#endif
