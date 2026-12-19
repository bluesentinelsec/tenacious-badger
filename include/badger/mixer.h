/** @file mixer.h
 * @brief Mix prepared sounds into the float frames of an output device.
 *
 * **This is the primitive layer of sound.** A mixer plays what it is given
 * on the voice and the bus it is told, and decides nothing: it opens no
 * device, reads no file and keeps no sound for its caller. Its productivity
 * layer is badger/audio.h, which opens a device and a mixer in one call,
 * plays a file by its path, and streams music; tb_audio_get_mixer() gives
 * the mixer it stands on, so the two are used together.
 *
 * A voice plays one of two things. A **clip** is a sound decoded whole and
 * converted once (tb_mixer_prepare_clip()), which any number of voices play.
 * A **stream** is a ring of frames that its caller feeds while one voice
 * plays it (tb_mixer_stream_create()): music read from its file a part at a
 * time, or sound a program makes as it runs.
 *
 * @par Threading
 * Externally synchronized on the control side: one producer plays voices and
 * changes settings. One consumer calls tb_mixer_render(), either from an audio
 * callback or from an offline renderer. They may run concurrently. Commands
 * take effect at the next render block. The render path neither locks nor
 * allocates. Serialize clip destruction with control threads that might play
 * that clip. Stop the consumer before destroying the mixer. A stream has one
 * feeder of its own, which may be another thread than the mixer's producer:
 * tb_mixer_stream_write(), tb_mixer_stream_space() and tb_mixer_stream_end()
 * are externally synchronized among themselves, and run beside the render.
 */
#ifndef TB_MIXER_H
#define TB_MIXER_H

#include "badger/allocator.h"
#include "badger/audio_device.h"
#include "badger/sound.h"

struct tb_engine_settings;

/** @brief Owned mixer. Release with tb_mixer_destroy(). */
typedef struct tb_mixer tb_mixer;
/** @brief Owned sound converted once for a mixer format. Release with tb_mixer_clip_destroy(). */
typedef struct tb_mixer_clip tb_mixer_clip;
/** @brief A voice in one mixer. A zero serial denotes an invalid handle. */
typedef struct tb_mixer_voice
{
    size_t slot;   /**< Mixer slot. */
    size_t serial; /**< Identifies this play even after the slot is reused. */
} tb_mixer_voice;

/** @brief Independent gain groups. Master gain applies to all five groups. */
typedef enum tb_mixer_bus
{
    TB_MIXER_EFFECTS,   /**< Sound effects. */
    TB_MIXER_MUSIC,     /**< Music. */
    TB_MIXER_AMBIENT,   /**< Environmental sound. */
    TB_MIXER_VOICE,     /**< Speech. */
    TB_MIXER_INTERFACE, /**< User interface. */
    TB_MIXER_MASTER,    /**< Combined output; used only to set volume. */
    TB_MIXER_BUS_COUNT  /**< Number of volume controls. */
} tb_mixer_bus;

/** @brief Voice parameters. Initialize with TB_MIXER_PLAY_INIT. */
typedef struct tb_mixer_play_desc
{
    tb_mixer_bus bus;  /**< Destination group. */
    float gain;        /**< Linear amplitude, 0 to 1. */
    float pan;         /**< Stereo balance from -1 (left) through 0 to 1 (right). */
    float pitch;       /**< Source frames per output frame, greater than 0 and at most 16. */
    bool loop;         /**< Repeat a region, or the entire clip if it has no sampler loops. */
    size_t loop_index; /**< Sampler loop index, or zero for a clip with no sampler loops. */
} tb_mixer_play_desc;

/** @brief Play at original pitch and full gain, centered on the effects bus. */
#define TB_MIXER_PLAY_INIT {TB_MIXER_EFFECTS, 1.0f, 0.0f, 1.0f, false, 0}

/** @brief Create a mixer for an exact device format.
 * @param format Required, with a valid nonzero device rate and channel count.
 * @param voice_limit Maximum simultaneous voices. Must be positive.
 * @param allocator Where the mixer's memory comes from; copied; NULL is the
 * engine's heap. The mixer, its voices' slots, and every clip and stream made
 * for it (tb_mixer_prepare_clip(), tb_mixer_stream_create()) come from it,
 * with what a sound's conversion takes while a clip is prepared. A clip and a
 * stream keep the allocator and go back to it when they are destroyed, which
 * may be after their mixer is. It is called by tb_mixer_create(),
 * tb_mixer_prepare_clip(), tb_mixer_stream_create() and the functions that
 * destroy what those made, on the threads that make those calls, and never by
 * tb_mixer_render(), which allocates nothing: it must be thread-safe only if
 * those calls are made from more than one thread, as a facade with a job
 * scheduler makes them (badger/audio.h). What its context points to outlives
 * the mixer, its clips and its streams. A block of the mixer's own is asked
 * for at an alignment of 16 bytes, with 16 bytes before it for its size; what
 * a sound allocates while a clip is prepared is asked for as badger/sound.h
 * asks.
 * @return Owned mixer, or NULL for an invalid format or limit.
 */
TB_API tb_mixer *tb_mixer_create(const tb_audio_format *format, size_t voice_limit,
                                 const tb_allocator *allocator);
/** @brief Release queued and playing voices. @param mixer Owned mixer, or NULL. */
TB_API void tb_mixer_destroy(tb_mixer *mixer);
/** @brief Copy and convert a sound once into the mixer's sample rate and channel layout.
 * @param mixer Required. @param sound Required. May be edited or destroyed after this call.
 * @param[out] clip Required. Receives an owned clip on success or NULL on failure.
 * @return The sound conversion result. An empty sound returns TB_SOUND_INVALID.
 */
TB_API tb_sound_result tb_mixer_prepare_clip(const tb_mixer *mixer, const tb_sound *sound,
                                             tb_mixer_clip **clip);
/** @brief Release a clip when all queued and playing voices have finished with it.
 * @param clip Owned clip, or NULL.
 * @return True when released. False retains ownership and the caller can retry later.
 */
TB_API bool tb_mixer_clip_destroy(tb_mixer_clip *clip);
/** @brief Play a prepared clip. At the limit, replace the oldest voice.
 * @param mixer Required. @param clip Required clip prepared in the mixer's format.
 * @param desc Required playback parameters, copied on success.
 * @return A voice handle. A zero serial reports invalid parameters or a full command queue.
 */
TB_API tb_mixer_voice tb_mixer_play(tb_mixer *mixer, tb_mixer_clip *clip,
                                    const tb_mixer_play_desc *desc);
/** @brief Start a replacement at zero gain while fading the old voice to silence.
 * @param mixer Required. @param old Voice to fade out, belonging to this mixer.
 * @param clip Required replacement in mixer format. @param desc Required playback parameters.
 * @param frames Output frames in both fades. Zero switches immediately.
 * @return New handle, or a zero serial on failure with the old voice unchanged.
 * Overlapping two voices requires at least two slots. A stale old handle starts a fade-in.
 */
TB_API tb_mixer_voice tb_mixer_crossfade(tb_mixer *mixer, tb_mixer_voice old, tb_mixer_clip *clip,
                                         const tb_mixer_play_desc *desc, size_t frames);
/** @brief Set a voice's gain, optionally over a linear ramp.
 * @param mixer Required. @param voice Handle from this mixer. @param gain Target from 0 to 1.
 * @param frames Duration in output frames; zero applies the change immediately.
 * @return True if queued. False for a stale voice, invalid gain or full queue.
 */
TB_API bool tb_mixer_fade(tb_mixer *mixer, tb_mixer_voice voice, float gain, size_t frames);
/** @brief Stop one voice, optionally after a fade to silence.
 * @param mixer Required. @param voice Handle from this mixer. @param frames Fade duration.
 * @return True if queued. False for a stale voice or full queue.
 */
TB_API bool tb_mixer_stop(tb_mixer *mixer, tb_mixer_voice voice, size_t frames);
/** @brief Hold a voice where it is, or let it go on. A paused voice is silent,
 * keeps its place and its fades, and takes nothing from a stream.
 * @param mixer Required. @param voice Handle from this mixer.
 * @param paused True to hold it, false to let it go on.
 * @return True if queued. False for a stale voice or full queue.
 */
TB_API bool tb_mixer_pause(tb_mixer *mixer, tb_mixer_voice voice, bool paused);
/** @brief Change a voice's stereo balance at the next render block.
 * @param mixer Required. @param voice Handle from this mixer.
 * @param pan From -1 (left) through 0 to 1 (right).
 * @return True if queued. False for a stale voice, a pan out of range or a full queue.
 */
TB_API bool tb_mixer_set_pan(tb_mixer *mixer, tb_mixer_voice voice, float pan);
/** @brief Change a voice's pitch at the next render block.
 * @param mixer Required. @param voice Handle from this mixer.
 * @param pitch Source frames per output frame, greater than 0 and at most 16.
 * @return True if queued. False for a stale voice, a pitch out of range or a full queue.
 */
TB_API bool tb_mixer_set_pitch(tb_mixer *mixer, tb_mixer_voice voice, float pitch);
/** @brief Hold every voice of a bus, or of all of them, from the next render
 * block: what a game does to its effects while it is paused. Voices keep
 * their places, and plays queued meanwhile wait with them.
 * @param mixer Required. @param bus A gain group, or the master for every voice.
 * @param paused True to hold them, false to let them go on.
 */
TB_API void tb_mixer_set_bus_paused(tb_mixer *mixer, tb_mixer_bus bus, bool paused);
/** @brief Whether a bus is held by tb_mixer_set_bus_paused(). The master's
 * answer is of the master alone, not of each group.
 * @param mixer Required. @param bus A gain group or the master.
 * @return True while it is held.
 * @par Threading Thread-safe.
 */
TB_API bool tb_mixer_bus_paused(const tb_mixer *mixer, tb_mixer_bus bus);
/** @brief The rate and channels a mixer was created for.
 * @param mixer Required. @param[out] format Required.
 * @par Threading Thread-safe.
 */
TB_API void tb_mixer_get_format(const tb_mixer *mixer, tb_audio_format *format);

/* ---------------------------------------------------------------------------
 * Streams: sound that is fed while it plays.
 * ------------------------------------------------------------------------- */

/** @brief Owned ring of frames a voice plays while its caller feeds it.
 * Release with tb_mixer_stream_destroy(). */
typedef struct tb_mixer_stream tb_mixer_stream;

/** @brief What a stream holds and what became of it. */
typedef struct tb_mixer_stream_status
{
    uint32_t sample_rate;   /**< Frames a second, as it was created. */
    uint32_t channels;      /**< The mixer's. */
    size_t capacity_frames; /**< Frames the ring holds at most. */
    size_t buffered_frames; /**< Frames written and not yet played. */
    size_t played_frames;   /**< Frames a voice has taken since the stream was made. */
    /** Times a voice found the ring empty before tb_mixer_stream_end(): each
     * is a gap that was heard. */
    size_t underruns;
    size_t starved_frames; /**< Output frames that were silent for it. */
    bool ended;            /**< tb_mixer_stream_end() was called. */
} tb_mixer_stream_status;

/** @brief Create a ring of frames for one feeder and one voice.
 *
 * The frames are 32-bit floats in the mixer's channels, at a rate of the
 * stream's own: the mixer converts the rate as it plays, by the linear
 * interpolation it uses for pitch, so a file is fed as it is decoded.
 * @param mixer Required; the stream plays on mixers of its channel count.
 * @param sample_rate Frames a second of what is written, within the device limits.
 * @param capacity_frames Frames the ring holds, at least 2: about a second
 * of sound is usual, and more for a feeder that runs seldom.
 * @return Owned stream, or NULL for a rate or capacity out of range.
 * @par Errors Running out of memory ends the process.
 * @par Threading Thread-safe; the new stream is the caller's.
 */
TB_API tb_mixer_stream *tb_mixer_stream_create(const tb_mixer *mixer, uint32_t sample_rate,
                                               size_t capacity_frames);
/** @brief Release a stream once no queued or playing voice has it.
 * @param stream Owned stream, or NULL.
 * @return True when released. False retains ownership: stop its voice, let
 * the mixer render, and try again.
 * @par Threading Externally synchronized with the stream's feeder and with
 * control threads that might play it.
 */
TB_API bool tb_mixer_stream_destroy(tb_mixer_stream *stream);
/** @brief Frames that can be written now without being refused.
 * @param stream Required. @return At most the capacity; it only grows until
 * the feeder writes.
 * @par Threading The feeder's: externally synchronized with tb_mixer_stream_write().
 */
TB_API size_t tb_mixer_stream_space(const tb_mixer_stream *stream);
/** @brief Feed frames to a stream. It neither waits nor allocates: frames
 * past what the ring has room for are not taken.
 * @param stream Required. @param frames Interleaved floats in the stream's
 * channels; NULL only for zero frames. A value that is not finite becomes silence.
 * @param frame_count Frames offered.
 * @return Frames taken, from the first: fewer than offered when the ring is full.
 * @par Threading The feeder's: one thread at a time, beside the render.
 */
TB_API size_t tb_mixer_stream_write(tb_mixer_stream *stream, const float *frames,
                                    size_t frame_count);
/** @brief Say that no more frames will come: the voice that plays the stream
 * finishes when the ring is empty, instead of counting an underrun.
 * @param stream Required.
 * @par Threading The feeder's.
 */
TB_API void tb_mixer_stream_end(tb_mixer_stream *stream);
/** @brief What a stream holds, and how often it ran dry: how a caller learns
 * that its feeder is too slow, which is never silent.
 * @param stream Required. @param[out] status Required.
 * @par Threading Thread-safe.
 */
TB_API void tb_mixer_stream_get_status(const tb_mixer_stream *stream,
                                       tb_mixer_stream_status *status);
/** @brief Play a stream on a voice. Feed it first: a voice that finds its
 * ring empty counts an underrun.
 * @param mixer Required. @param stream Required, of the mixer's channels,
 * and not played or queued on another voice.
 * @param desc Required playback parameters, copied on success; `loop` must be
 * false, because repeating is the feeder's to do.
 * @return A voice handle. A zero serial reports invalid parameters, a stream
 * that a voice already has, or a full command queue.
 */
TB_API tb_mixer_voice tb_mixer_play_stream(tb_mixer *mixer, tb_mixer_stream *stream,
                                           const tb_mixer_play_desc *desc);
/** @brief tb_mixer_crossfade() to a stream: start it at zero gain while the
 * old voice, of a clip or of a stream, fades to silence and stops.
 * @param mixer Required. @param old Voice to fade out, belonging to this mixer.
 * @param stream Required, as for tb_mixer_play_stream(). @param desc Required.
 * @param frames Output frames in both fades. Zero switches immediately.
 * @return New handle, or a zero serial on failure with the old voice unchanged.
 */
TB_API tb_mixer_voice tb_mixer_crossfade_stream(tb_mixer *mixer, tb_mixer_voice old,
                                                tb_mixer_stream *stream,
                                                const tb_mixer_play_desc *desc, size_t frames);
/** @brief Check whether a handle still denotes a queued or playing voice.
 * @param mixer Required. @param voice A handle from this mixer.
 * @return True until the voice ends or another play reserves its slot.
 */
TB_API bool tb_mixer_voice_active(const tb_mixer *mixer, tb_mixer_voice voice);
/** @brief Change a volume at the next render block. All volumes start at 1.
 * @param mixer Required. @param bus A gain group or the master. @param gain From 0 to 1.
 */
TB_API void tb_mixer_set_volume(tb_mixer *mixer, tb_mixer_bus bus, float gain);
/** @brief Apply the engine's master and group levels on the control thread.
 * @param mixer Required. @param settings Required engine settings. @param focused Window focus,
 * used with audio.mute_when_unfocused.
 */
TB_API void tb_mixer_apply_settings(tb_mixer *mixer, const struct tb_engine_settings *settings,
                                    bool focused);
/** @brief Audio-device render callback; may also be called offline for deterministic output.
 * @param context Mixer. @param samples Output for frame_count * channels floats; NULL for zero
 * frames.
 * @param frame_count Frames requested. @param channels Must match the mixer.
 * The combined output is clipped to [-1, 1].
 */
TB_API void tb_mixer_render(void *context, float *samples, size_t frame_count, uint32_t channels);

#endif
