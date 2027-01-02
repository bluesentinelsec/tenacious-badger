/** @file audio.h
 * @brief Sound in one to three calls: a device and a mixer opened together,
 * a file played by its path, music streamed from its file, and volumes that
 * follow the settings.
 *
 * @code
 * tb_audio *audio = NULL;
 * tb_audio_open(NULL, &audio, NULL);                        // the default device, or silence
 * tb_audio_play(audio, "sounds/jump.wav", NULL, NULL);      // decoded once, then kept
 * tb_audio_play_music(audio, "music/level1.wav", NULL);     // looping, read a part at a time
 * // Once a frame:
 * tb_audio_update(audio, seconds_since_the_last);
 * // At the end:
 * tb_audio_close(audio);
 * @endcode
 *
 * **This is the productivity layer of sound.** Every function here is
 * written with the public primitives beneath it and nothing else:
 * badger/audio_device.h (the platform's output), badger/mixer.h (voices,
 * buses, clips and streams), badger/wav.h (decoding) and badger/stream.h
 * (files). It does what a finished game is expected to do, and each of
 * those opinions is a field of #tb_audio_options or of a call's options:
 *
 * - It opens the default device and starts it: `device_id`, `offline`, or
 *   a `system` of the caller's.
 * - It plays on in silence when there is no device: `require_device`.
 * - It keeps decoded sounds by path, 64 MiB of them: `cache_bytes`,
 *   `no_cache`, tb_audio_unload().
 * - It reads files from the disk: `vfs`, or `open_file` for anything else.
 * - It reads WAV: tb_audio_add_decoder(), `no_default_decoders`.
 * - It streams music a second ahead, in tb_audio_update():
 *   `music_buffer_seconds`; `jobs` feeds it on a worker; a track's `decoded`
 *   decodes it whole.
 * - It loops music, and crossfades to the next track: `once`,
 *   `crossfade_seconds`.
 * - It follows the settings' volumes at each update:
 *   tb_audio_follow_settings() with NULL.
 * - A pause holds everything but the interface's sounds: `pause_categories`.
 * - A pause, a volume or a pan that changes takes 5 ms, and does not click:
 *   `smoothing_seconds`, `no_smoothing`.
 * - Music keeps its voice however many sounds are played: #TB_AUDIO_MUSIC_PRIORITY.
 *
 * **The primitives stay in reach.** tb_audio_get_mixer(), tb_audio_get_device()
 * and tb_audio_get_system() hand out what the facade opened, and the handle
 * tb_audio_play() gives is the mixer's own #tb_mixer_voice: a caller does
 * one thing by hand, such as tb_mixer_set_pan() on a voice or a clip of its
 * own on the same mixer, and keeps the rest. Nothing here is needed by a
 * program that makes no sound, and nothing else in the library opens it.
 *
 * **Without a device a program runs unchanged.** A machine with no sound
 * card, a CI runner and a test get a facade that is *silent*: sounds are
 * decoded, voices play and end as time passes in tb_audio_update(), and
 * nothing is heard. An *offline* facade has no device either, and its caller
 * pulls the frames with tb_audio_render(): how a test hears what would have
 * played.
 *
 * See `docs/audio.md`.
 *
 * @par Threading
 * Externally synchronized: the caller serializes the calls on one facade,
 * usually by making them all from the main thread. The device renders on
 * its own thread, and with `jobs` music is decoded on a worker; neither is
 * the caller's concern. tb_audio_result_name(), tb_audio_output_name(),
 * tb_audio_bus() and tb_audio_wav_decoder() are thread-safe.
 */
#ifndef TB_AUDIO_H
#define TB_AUDIO_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/audio_device.h"
#include "badger/mixer.h"
#include "badger/spatial_audio.h"
#include "badger/stream.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct tb_engine_settings;
struct tb_jobs;
struct tb_vfs;

/** @brief A device, a mixer, a cache of sounds and the music, opened by
 * tb_audio_open(); owned by the caller; closed by tb_audio_close(). */
typedef struct tb_audio tb_audio;

/** @brief What a call came to. */
typedef enum tb_audio_result
{
    TB_AUDIO_OK,           /**< Done. */
    TB_AUDIO_INVALID,      /**< An option or an argument is out of range, or a path is empty. */
    TB_AUDIO_UNAVAILABLE,  /**< There is no output device, and `require_device` asked for one. */
    TB_AUDIO_NOT_FOUND,    /**< No file has the path. */
    TB_AUDIO_INPUT_FAILED, /**< The file could not be opened or read. */
    TB_AUDIO_MALFORMED,    /**< The file is damaged or cut short. */
    TB_AUDIO_UNSUPPORTED,  /**< No decoder reads the file's format. */
    TB_AUDIO_TOO_LARGE,    /**< The sound is over a limit of badger/sound.h. */
    /** The mixer took no more for now: its command queue is full. Nothing
     * changed; the same call succeeds after the next render. */
    TB_AUDIO_BUSY
} tb_audio_result;

/** @brief Bytes of an error's message, its NUL included. */
#define TB_AUDIO_MESSAGE_CAPACITY 256

/** @brief Why a call failed. */
typedef struct tb_audio_error
{
    tb_audio_result result; /**< As the function returned. */
    /** What went wrong, in UTF-8: "sounds/jump.wav: fmt  chunk at byte 12: no channels". */
    char message[TB_AUDIO_MESSAGE_CAPACITY];
} tb_audio_error;

/** @brief Where a facade's frames go. */
typedef enum tb_audio_output
{
    TB_AUDIO_OUTPUT_DEVICE, /**< To an output device, which pulls them on its own thread. */
    /** Nowhere: there is no device. tb_audio_update() lets as much sound go
     * by as time has passed. */
    TB_AUDIO_OUTPUT_SILENT,
    TB_AUDIO_OUTPUT_OFFLINE /**< To the caller, who pulls them with tb_audio_render(). */
} tb_audio_output;

/** @brief What a sound is, which says whose volume it follows. Each is a bus
 * of the mixer; see tb_audio_bus(). */
typedef enum tb_audio_category
{
    TB_AUDIO_EFFECT,        /**< A sound effect: #TB_MIXER_EFFECTS. */
    TB_AUDIO_MUSIC,         /**< Music: #TB_MIXER_MUSIC. */
    TB_AUDIO_VOICE,         /**< Speech: #TB_MIXER_VOICE. */
    TB_AUDIO_INTERFACE,     /**< A menu's or a button's sound: #TB_MIXER_INTERFACE. */
    TB_AUDIO_AMBIENCE,      /**< The sound of a place: #TB_MIXER_AMBIENT. */
    TB_AUDIO_CATEGORY_COUNT /**< Number of categories. */
} tb_audio_category;

/** @brief The bit of a category in `pause_categories`. */
#define TB_AUDIO_CATEGORY_BIT(category) (1u << (unsigned)(category))

/**
 * @brief Open a file for reading by the path a caller played: where sounds
 * are loaded from, when it is neither the disk nor a VFS.
 * @param context As the options gave it.
 * @param path The path given to tb_audio_play() or its kin; NUL-terminated.
 * @param[out] stream A zero stream; open for reading on #TB_AUDIO_OK, and
 * closed by the facade.
 * @return #TB_AUDIO_OK, #TB_AUDIO_NOT_FOUND or #TB_AUDIO_INPUT_FAILED.
 * @par Threading Called on the thread that calls the facade, and with `jobs`
 * also on a worker when a streamed track that cannot seek starts again.
 */
typedef tb_audio_result tb_audio_open_file_function(void *context, const char *path,
                                                    tb_stream *stream);

/** @brief How a facade is opened. Zero-initialized, it asks for the defaults:
 * the default device at its own rate, 64 voices, files from the disk. */
typedef struct tb_audio_options
{
    /** The rate and channels to mix at; zero asks for the device's own, and
     * without a device for 48000 frames a second in stereo. */
    tb_audio_format format;
    /** The device to open, as tb_audio_system_list_devices() names it; NULL
     * or "" for the default output. Borrowed for the call. */
    const char *device_id;
    /** The stream's name in the system's mixer; NULL for "badger". Borrowed
     * for the call. */
    const char *stream_name;
    uint32_t period_frames; /**< As #tb_audio_device_desc; 0 for the backend's default. */
    size_t voice_limit;     /**< Sounds that play at once; 0 is 64. */
    /** Open no device: the caller pulls frames with tb_audio_render(). */
    bool offline;
    /** Fail with #TB_AUDIO_UNAVAILABLE where no device can be opened, instead
     * of running silent. */
    bool require_device;
    /** An audio system of the caller's to open the device on, instead of
     * one of the facade's own: one whose devices the caller listed. Borrowed
     * until the facade is closed, and not closed by it. */
    tb_audio_system *system;
    /** Read every path through this VFS, instead of from the disk. Borrowed
     * until the facade is closed. */
    struct tb_vfs *vfs;
    /** Open every path with this function, instead of the disk or the VFS. */
    tb_audio_open_file_function *open_file;
    void *open_context; /**< Given to `open_file`. */
    /** Bytes of decoded sounds the cache keeps; 0 is 64 MiB. Past it, the
     * sounds played longest ago that no voice is playing are let go. */
    size_t cache_bytes;
    /** Keep no sound: each play decodes its file, and lets the sound go when
     * its voice ends. */
    bool no_cache;
    /** Seconds of a streamed track kept decoded ahead of the speakers; 0 is 1. */
    double music_buffer_seconds;
    /** Decode streamed music on a worker of this scheduler, instead of in
     * tb_audio_update(). Borrowed until the facade is closed. */
    struct tb_jobs *jobs;
    /** Settings whose `audio` volumes the mixer follows at each
     * tb_audio_update(); NULL follows none. Borrowed until the facade is
     * closed or tb_audio_follow_settings() changes it. */
    const struct tb_engine_settings *settings;
    /** The categories tb_audio_set_paused() holds, as a combination of
     * #TB_AUDIO_CATEGORY_BIT; 0 is every category but the interface's. */
    unsigned pause_categories;
    /** Seconds that a pause, or a change of a volume or a pan, takes (tb_mixer_set_smoothing()); 0
     * is 0.005. */
    double smoothing_seconds;
    bool no_smoothing; /**< Change them at once, whatever `smoothing_seconds` says. */
    /** Register no decoder: the caller adds its own with tb_audio_add_decoder(). */
    bool no_default_decoders;
    /** Where the facade's memory comes from; copied; NULL is the engine's
     * heap. Everything the facade allocates for itself comes from it and
     * goes back to it by tb_audio_close(): the facade, its mixer with its
     * clips and streams (tb_mixer_create()), the sounds it keeps and their
     * paths, its tracks of music, what a file is decoded into on its way to
     * a clip, the state of the files it opens from the disk or the VFS, and
     * the state of its decoders, which are handed it when they begin
     * (#tb_audio_decoder_begin_function). It is called by tb_audio_open(),
     * by every call that plays, loads or releases a sound or a track, by
     * tb_audio_update(), and by tb_audio_close(), on the thread that makes
     * the call; and, when `jobs` is given, on the workers that decode
     * streamed music, at the same time as that thread: with a scheduler
     * the allocator must be thread-safe. It is never called by the device's
     * thread, which allocates nothing. What its context points to outlives
     * the facade. A block of the facade's own is asked for at an alignment
     * of 16 bytes, with 16 bytes before it for its size; what another
     * module allocates for the facade (a sound, a stream, a WAV reader) is
     * asked for as that module asks.
     *
     * Not from it: the audio system and the device, whose memory is the
     * heap's and the operating system's (badger/audio_device.h); what
     * `open_file` allocates for the stream it opens, which is that
     * function's; and what a decoder of the caller's allocates otherwise
     * than through the allocator it is handed. */
    const tb_allocator *allocator;
} tb_audio_options;

/** @brief What tb_audio_open() opened. */
typedef struct tb_audio_report
{
    tb_audio_output output; /**< Where the frames go. */
    tb_audio_format format; /**< The rate and channels the mixer runs at. */
    size_t voice_limit;     /**< Sounds that play at once. */
    /** The backend's name, such as "WASAPI"; "" without a device. */
    char backend[TB_AUDIO_BACKEND_NAME_CAPACITY];
    /** Why there is no device: #TB_AUDIO_DEVICE_OK with one, and for a facade
     * opened offline. */
    tb_audio_device_result device_result;
    /** What a log should say of it: "silent: WASAPI: no output device"; ""
     * when a device plays. */
    char message[TB_AUDIO_MESSAGE_CAPACITY];
} tb_audio_report;

/**
 * @brief Open the audio system, the default device and a mixer wired to it,
 * and start it, in one call. The primitives it stands for are
 * tb_audio_system_open(), tb_audio_device_open() with tb_mixer_render() as
 * its render function, tb_mixer_create() and tb_audio_device_start().
 *
 * A machine with no device is not a failure: the facade is opened silent,
 * and the report says so and why.
 * @param options How to open it; NULL for the defaults. Borrowed for the
 * call, but for the pointers its fields say are kept.
 * @param[out] audio Required; the facade on #TB_AUDIO_OK, for
 * tb_audio_close(); NULL otherwise.
 * @param[out] report Optional; what was opened. On failure its message says why.
 * @return #TB_AUDIO_OK; #TB_AUDIO_INVALID for a format or a buffer length
 * out of range; #TB_AUDIO_UNAVAILABLE when `require_device` is set and no
 * device could be opened.
 * @par Errors Running out of memory ends the process.
 * @par Threading Thread-safe; facades are independent of one another.
 */
TB_API tb_audio_result tb_audio_open(const tb_audio_options *options, tb_audio **audio,
                                     tb_audio_report *report);

/**
 * @brief Stop the device and release everything the facade opened: its
 * voices, its sounds, its music, its mixer, its device and its own system.
 * A worker that feeds its music is waited for.
 * @param audio The facade, or NULL to do nothing. Handles of it are stale afterwards.
 */
TB_API void tb_audio_close(tb_audio *audio);

/**
 * @brief Do a frame's work: feed streamed music, follow the settings'
 * volumes, let go of sounds no longer needed, and take the device's events.
 * A silent facade lets `seconds` of sound go by, and so does one whose device is lost.
 * @param audio Required. @param seconds Time since the last update, 0 or more.
 */
TB_API void tb_audio_update(tb_audio *audio, double seconds);

/**
 * @brief Pull frames from a facade opened offline: tb_mixer_render() of its
 * mixer, for a test or a tool that writes a file.
 * @param audio Required; opened with `offline`, which is a precondition.
 * @param[out] samples Room for `frame_count` times the format's channels
 * floats; NULL only for zero frames.
 * @param frame_count Frames to render.
 */
TB_API void tb_audio_render(tb_audio *audio, float *samples, size_t frame_count);

/** @brief What a facade is doing now. */
typedef struct tb_audio_status
{
    tb_audio_output output; /**< Where the frames go. */
    /** The device has nothing to play on: it was unplugged, and there is no other. Sounds and music
     * go on unheard, and are heard again from where they are by then when one comes. */
    bool device_lost;
    bool paused;          /**< tb_audio_set_paused() holds its categories. */
    size_t cached_sounds; /**< Sounds the cache keeps. */
    size_t cached_bytes;  /**< Bytes of their decoded samples. */
    bool music_playing;   /**< A track is current. */
    bool music_paused;    /**< tb_audio_pause_music() holds it. */
    bool music_streamed;  /**< The current track is read a part at a time. */
    /** The current track's path, or ""; valid until the music changes. */
    const char *music_path;
    /** Seconds of the current track played since it started, loops included. */
    double music_seconds;
    /** Times a streamed track ran dry and was heard to: its feeder was too
     * slow for `music_buffer_seconds`. Counted since the facade was opened. */
    size_t music_underruns;
    size_t music_starved_frames; /**< Output frames that were silent for it. */
    /** Why a streamed track stopped being fed: #TB_AUDIO_OK while it is, or
     * the decoder's failure, with its message in tb_audio_get_error(). */
    tb_audio_result music_result;
} tb_audio_status;

/** @brief What the facade is doing now: its output, its cache and its music.
 * @param audio Required. @param[out] status Required. */
TB_API void tb_audio_get_status(const tb_audio *audio, tb_audio_status *status);

/**
 * @brief Why the last call on a facade that failed did, as a message for a
 * log or a player: the file, and what was wrong with it.
 * @param audio Required. @param[out] error Required; #TB_AUDIO_OK and "" when
 * no call has failed.
 */
TB_API void tb_audio_get_error(const tb_audio *audio, tb_audio_error *error);

/* ---------------------------------------------------------------------------
 * Sounds.
 * ------------------------------------------------------------------------- */

/** @brief How a sound is played. Initialize with #TB_AUDIO_PLAY_INIT. */
typedef struct tb_audio_play_options
{
    tb_audio_category category; /**< What it is: whose volume it follows. */
    float gain;                 /**< Linear amplitude, 0 to 1. */
    float pan;                  /**< Stereo balance from -1 (left) through 0 to 1 (right). */
    float pitch;                /**< Speed, greater than 0 and at most 16; 1 as recorded. */
    bool loop;                  /**< Repeat it, by its file's loop where it has one. */
    double fade_in_seconds;     /**< Seconds to reach its gain from silence; 0 starts at it. */
    /** What it is worth when no voice is free: it takes the voice of a sound worth as much or less,
     * the least first and then the oldest. Music is worth #TB_AUDIO_MUSIC_PRIORITY. */
    int priority;
    /** The mixer's frame to begin at (tb_mixer_frame()), to begin with something else exactly;
     * 0 is at once. */
    size_t start_frame;
} tb_audio_play_options;

/** @brief The priority of music, which a sound takes the voice of only with as much. */
#define TB_AUDIO_MUSIC_PRIORITY 1000

/** @brief An effect at full gain and its own pitch, centered, played once. */
#define TB_AUDIO_PLAY_INIT {TB_AUDIO_EFFECT, 1.0f, 0.0f, 1.0f, false, 0.0, 0, 0}

/**
 * @brief Play a sound file in one call. The file is decoded the first time
 * its path is played and kept in the cache, so playing it again reads
 * nothing. Its primitives are tb_stream_open_file(), tb_wav_read_stream(),
 * tb_mixer_prepare_clip() and tb_mixer_play().
 * @param audio Required.
 * @param path The file: a path on the disk, or in the VFS the options gave,
 * or what `open_file` takes. Required, not empty; copied.
 * @param options How to play it; NULL for #TB_AUDIO_PLAY_INIT.
 * @param[out] voice Optional; the mixer's handle of the play, to stop it, to
 * fade it or to change it with tb_audio_stop(), tb_audio_fade(),
 * tb_mixer_pause(), tb_mixer_set_pan() and tb_mixer_set_pitch(). A zero
 * serial on failure.
 * @return #TB_AUDIO_OK; #TB_AUDIO_INVALID for options out of range;
 * #TB_AUDIO_NOT_FOUND, #TB_AUDIO_INPUT_FAILED, #TB_AUDIO_MALFORMED,
 * #TB_AUDIO_UNSUPPORTED or #TB_AUDIO_TOO_LARGE for the file, with the reason
 * in tb_audio_get_error(); #TB_AUDIO_BUSY when the mixer took no more, or
 * every voice is worth more.
 */
TB_API tb_audio_result tb_audio_play(tb_audio *audio, const char *path,
                                     const tb_audio_play_options *options, tb_mixer_voice *voice);

/**
 * @brief Play a sound somewhere in a world. tb_audio_update() keeps it where it is to the listener
 * (tb_audio_set_listener()), by distance, side and movement. Its primitives are tb_spatial_place()
 * and tb_mixer_set_place().
 * @param audio Required. @param path As tb_audio_play(). @param options As tb_audio_play(); its pan
 * comes on top, and is best left in the middle.
 * @param source Required; where it is and how it carries; copied. What its `context` points to
 * lasts as long as the sound.
 * @param[out] voice As tb_audio_play(); what tb_audio_move() moves.
 * @return As tb_audio_play(); #TB_AUDIO_INVALID also for a source that cannot be placed.
 */
TB_API tb_audio_result tb_audio_play_at(tb_audio *audio, const char *path,
                                        const tb_audio_play_options *options,
                                        const tb_spatial_source *source, tb_mixer_voice *voice);

/**
 * @brief Move what makes a sound; it is heard there from the next tb_audio_update(). A sound of
 * tb_audio_play() or music, moved, is in a place from then on.
 * @param audio Required. @param voice A voice of the facade's mixer.
 * @param source Required; copied, as tb_audio_play_at() does.
 * @return #TB_AUDIO_OK; #TB_AUDIO_INVALID for a sound that has ended, or a source that cannot be
 * placed.
 */
TB_API tb_audio_result tb_audio_move(tb_audio *audio, tb_mixer_voice voice,
                                     const tb_spatial_source *source);

/**
 * @brief Say who hears, from the next tb_audio_update(): a game does so each frame, with its
 * camera. Until then it is #TB_SPATIAL_LISTENER_INIT.
 * @param audio Required. @param listener Required; copied.
 * @return #TB_AUDIO_OK, or #TB_AUDIO_INVALID for one that cannot hear, with the last one kept.
 */
TB_API tb_audio_result tb_audio_set_listener(tb_audio *audio, const tb_spatial_listener *listener);

/**
 * @brief Play sound that a program makes as it is asked for: an instrument, a tb_band, a
 * synthesizer of its own. Nothing is queued between its making and the device, beyond the
 * device's own buffer.
 *
 * It is a voice like any other, with the volume of its category, its pauses, its place and its
 * fades, and it plays until tb_audio_stop(). The primitive is tb_mixer_play_unit().
 *
 * @code
 * tb_audio_play_unit(audio, tb_band_render, band, NULL, NULL);
 * ...
 * tb_audio_close(audio);      // the sound first,
 * tb_band_destroy(band);      // and then what makes it
 * @endcode
 *
 * @param audio Required.
 * @param render Required. Called on the thread that renders, for at most
 * #TB_MIXER_UNIT_MOST_FRAMES at a time, at the rate and with the channels of the facade's format;
 * it writes them all, and neither waits nor allocates.
 * @param context Passed to it; required, and played no more than once at a time. Borrowed until
 * tb_audio_release_unit() says that it is let go of, or the facade is closed.
 * @param options NULL for music's: #TB_AUDIO_MUSIC and #TB_AUDIO_MUSIC_PRIORITY, at its own
 * volume. Neither a pitch but 1 nor a loop means anything to it.
 * @param[out] voice Optional; its handle.
 * @return OK; INVALID for an option out of range, or a context that is played already; or BUSY
 * when no voice is free for it, or the mixer took no more commands.
 * @par Threading Stage-owned: the thread that opened the facade.
 */
TB_API tb_audio_result tb_audio_play_unit(tb_audio *audio, tb_audio_render_function *render,
                                          void *context, const tb_audio_play_options *options,
                                          tb_mixer_voice *voice);

/**
 * @brief Ask for what tb_audio_play_unit() borrowed back, while the facade goes on. Its sound
 * is stopped, if it was not.
 * @param audio Required.
 * @param context As it was given.
 * @return true once nothing calls it, and it may go: at once for one that is not played. Until
 * then, go on updating the facade, and ask again; that is a block or two.
 * @par Threading Stage-owned: the thread that opened the facade.
 */
TB_API bool tb_audio_release_unit(tb_audio *audio, const void *context);

/** @brief What the facade renders, and a unit is asked for: the device's rate and channels, or
 * those of its options.
 * @param audio Required. @return The format, by value.
 * @par Threading Thread-safe. */
TB_API tb_audio_format tb_audio_get_format(const tb_audio *audio);

/**
 * @brief Decode a sound file into the cache without playing it, as a
 * loading screen does, so that its first play reads nothing.
 * @param audio Required. @param path As tb_audio_play().
 * @return As tb_audio_play() for the file. With `no_cache` the file is
 * checked and nothing is kept.
 */
TB_API tb_audio_result tb_audio_preload(tb_audio *audio, const char *path);

/**
 * @brief Let a cached sound go. A sound that a voice still plays goes when
 * the voice ends.
 * @param audio Required. @param path As it was played; NULL lets every sound go.
 * @return How many sounds were let go or marked to go.
 */
TB_API size_t tb_audio_unload(tb_audio *audio, const char *path);

/**
 * @brief Stop a sound, after a fade to silence.
 * @param audio Required. @param voice A handle of tb_audio_play().
 * @param fade_seconds Seconds the fade takes; 0 stops it at once.
 * @return #TB_AUDIO_OK; #TB_AUDIO_INVALID for a sound that has ended, or
 * negative seconds; #TB_AUDIO_BUSY when the mixer took no more.
 */
TB_API tb_audio_result tb_audio_stop(tb_audio *audio, tb_mixer_voice voice, double fade_seconds);

/**
 * @brief Change a sound's gain, over a time.
 * @param audio Required. @param voice A handle of tb_audio_play().
 * @param gain The gain to reach, 0 to 1. @param seconds Seconds it takes; 0 sets it at once.
 * @return As tb_audio_stop(); #TB_AUDIO_INVALID also for a gain out of range.
 */
TB_API tb_audio_result tb_audio_fade(tb_audio *audio, tb_mixer_voice voice, float gain,
                                     double seconds);

/* ---------------------------------------------------------------------------
 * Music: one current track.
 * ------------------------------------------------------------------------- */

/** @brief How a track is played. Zero-initialized: looping, streamed, at
 * full gain, switched to at once. */
typedef struct tb_audio_music_options
{
    float gain; /**< Linear amplitude, above 0 to 1; 0 is 1. */
    bool once;  /**< Play it once and stop, instead of looping. */
    /** Seconds over which the track before fades out and this one fades in;
     * 0 switches at once. */
    double crossfade_seconds;
    /** Decode the file whole into the cache, as a sound is, instead of
     * streaming it: for a short jingle. */
    bool decoded;
} tb_audio_music_options;

/**
 * @brief Make a track the current music: it plays looping on the music bus,
 * read from its file a part at a time, and the track before it, if any,
 * fades out as this one fades in.
 *
 * A file that has a loop (a WAV's `smpl` chunk) plays to the loop's end and
 * repeats from its start, so a track has an introduction; another repeats
 * whole. Its primitives are tb_wav_reader_open(), tb_mixer_stream_create(),
 * tb_mixer_stream_write() and tb_mixer_crossfade_stream().
 * @param audio Required. @param path As tb_audio_play().
 * @param options How to play it; NULL for the defaults.
 * @return As tb_audio_play(). On failure the track before keeps playing.
 */
TB_API tb_audio_result tb_audio_play_music(tb_audio *audio, const char *path,
                                           const tb_audio_music_options *options);

/**
 * @brief Stop the music, after a fade to silence. Without music, nothing.
 * @param audio Required. @param fade_seconds Seconds the fade takes; 0 stops at once.
 * @return #TB_AUDIO_OK; #TB_AUDIO_INVALID for negative seconds;
 * #TB_AUDIO_BUSY when the mixer took no more.
 */
TB_API tb_audio_result tb_audio_stop_music(tb_audio *audio, double fade_seconds);

/**
 * @brief Hold the current track where it is, or let it go on.
 * @param audio Required. @param paused True to hold it.
 * @return #TB_AUDIO_OK, also without music; #TB_AUDIO_BUSY when the mixer took no more.
 */
TB_API tb_audio_result tb_audio_pause_music(tb_audio *audio, bool paused);

/** @brief The mixer's handle of the current track, to fade it or to change
 * it by hand. @param audio Required. @return A zero serial without music. */
TB_API tb_mixer_voice tb_audio_music_voice(const tb_audio *audio);

/* ---------------------------------------------------------------------------
 * Volumes and pausing.
 * ------------------------------------------------------------------------- */

/**
 * @brief Follow the volumes of other settings, or of none: at each
 * tb_audio_update() the facade calls tb_mixer_apply_settings() for its
 * caller, so a volume the player moves in an options menu is heard at once.
 * @param audio Required. @param settings The settings, borrowed until the
 * facade is closed or this is called again; NULL follows none, and leaves
 * the volumes to tb_mixer_set_volume().
 */
TB_API void tb_audio_follow_settings(tb_audio *audio, const struct tb_engine_settings *settings);

/**
 * @brief Say whether the application's window has the focus, for the
 * `audio.mute_when_unfocused` setting. A facade starts focused.
 * @param audio Required. @param focused Whether it has.
 */
TB_API void tb_audio_set_focused(tb_audio *audio, bool focused);

/**
 * @brief Hold every sound of the paused categories where it is, or let them
 * go on: what a game does when it pauses. By default the interface's sounds
 * keep playing, so a pause menu is heard.
 * @param audio Required. @param paused True to hold them.
 */
TB_API void tb_audio_set_paused(tb_audio *audio, bool paused);

/**
 * @brief The mixer's bus of a category, for the mixer's own functions:
 * `tb_mixer_set_volume(tb_audio_get_mixer(audio), tb_audio_bus(TB_AUDIO_MUSIC), 0.5f)`.
 * @param category A category; any other value is #TB_MIXER_EFFECTS.
 * @return The bus.
 */
TB_API tb_mixer_bus tb_audio_bus(tb_audio_category category);

/* ---------------------------------------------------------------------------
 * Decoders: the formats a facade reads.
 * ------------------------------------------------------------------------- */

/** @brief What a decoder found in a file. */
typedef struct tb_audio_decoder_info
{
    uint32_t sample_rate; /**< Frames a second. */
    uint32_t channels;    /**< Samples a frame, 1 to #TB_SOUND_MAX_CHANNELS. */
    uint64_t frame_count; /**< Frames in the file; 0 when it is not known before the end. */
    bool has_loop;        /**< The file says what to repeat. */
    uint64_t loop_start;  /**< The loop's first frame. */
    uint64_t loop_end;    /**< One past its last frame. */
} tb_audio_decoder_info;

/**
 * @brief Whether a file's first bytes are of a decoder's format.
 * @param bytes The file's first bytes. @param length How many, at most 16.
 * @return True to be given the file.
 */
typedef bool tb_audio_decoder_probe_function(const unsigned char *bytes, size_t length);

/**
 * @brief Read a file's header, ready to decode its frames.
 * @param source Open for reading at the file's first byte; borrowed until
 * `release`, and moved by the decoder alone meanwhile.
 * @param allocator The facade's (tb_audio_options::allocator), for the
 * decoder's state and whatever it allocates until `release`, which gives it
 * all back; never NULL, and valid until `release` returns. A decoder that
 * allocates otherwise keeps its memory out of the facade's allocator. It is
 * the allocator the facade was opened with, so a decoder of music uses it on
 * the thread that feeds the track: a worker, where the facade has a
 * scheduler.
 * @param[out] state The decoder's own, given to its other functions; set on #TB_AUDIO_OK.
 * @param[out] info What it found; set on #TB_AUDIO_OK.
 * @param[out] message Why it failed, NUL-terminated; "" on success.
 * @param capacity Bytes of `message`.
 * @return #TB_AUDIO_OK, #TB_AUDIO_MALFORMED, #TB_AUDIO_UNSUPPORTED,
 * #TB_AUDIO_TOO_LARGE or #TB_AUDIO_INPUT_FAILED.
 */
typedef tb_audio_result tb_audio_decoder_begin_function(tb_stream *source,
                                                        const tb_allocator *allocator, void **state,
                                                        tb_audio_decoder_info *info, char *message,
                                                        size_t capacity);

/**
 * @brief Decode the next frames, as interleaved floats in the file's channels.
 * @param state As `begin` gave it. @param[out] frames Room for `capacity_frames` frames.
 * @param capacity_frames Frames wanted, above 0.
 * @param[out] decoded Frames decoded: fewer than wanted only at the end, and 0 there.
 * @param[out] message Why it failed. @param capacity Bytes of `message`.
 * @return #TB_AUDIO_OK, #TB_AUDIO_MALFORMED or #TB_AUDIO_INPUT_FAILED.
 */
typedef tb_audio_result tb_audio_decoder_decode_function(void *state, float *frames,
                                                         size_t capacity_frames, size_t *decoded,
                                                         char *message, size_t capacity);

/**
 * @brief Move to a frame, for the next read: a loop's start.
 * @param state As `begin` gave it. @param frame At most the frame count.
 * @return #TB_AUDIO_OK; #TB_AUDIO_UNSUPPORTED for a source that cannot seek,
 * after which the facade opens the file again; another result ends the track.
 */
typedef tb_audio_result tb_audio_decoder_seek_function(void *state, uint64_t frame);

/** @brief Release a decoder's state; its source is the facade's again.
 * @param state As `begin` gave it. */
typedef void tb_audio_decoder_release_function(void *state);

/** @brief A format a facade reads: a table of functions, as a stream is.
 * Every sound and every track is decoded through one, whole or a part at a
 * time. The table and its name outlive the facade it is added to. */
typedef struct tb_audio_decoder
{
    const char *name;                           /**< For messages: "wav". Required. */
    tb_audio_decoder_probe_function *probe;     /**< Required. */
    tb_audio_decoder_begin_function *begin;     /**< Required. */
    tb_audio_decoder_decode_function *decode;   /**< Required. */
    tb_audio_decoder_seek_function *seek;       /**< NULL when it never seeks. */
    tb_audio_decoder_release_function *release; /**< Required. */
} tb_audio_decoder;

/**
 * @brief Add a format to those a facade reads. A file is given to the first
 * decoder whose probe takes it, those added last asked first, so a decoder
 * replaces one of the same format.
 * @param audio Required. @param decoder Required, with its required
 * functions; borrowed until the facade is closed.
 * @return #TB_AUDIO_OK; #TB_AUDIO_INVALID for a table without a name or a
 * required function.
 */
TB_API tb_audio_result tb_audio_add_decoder(tb_audio *audio, const tb_audio_decoder *decoder);

/** @brief How many decoders a facade has. @param audio Required.
 * @return How many, the default decoders included. */
TB_API size_t tb_audio_decoder_count(const tb_audio *audio);

/** @brief A decoder by position, in the order they were added.
 * @param audio Required. @param index Below tb_audio_decoder_count().
 * @return The table as it was added, its adder's, borrowed by the facade until it is closed; never
 * NULL. */
TB_API const tb_audio_decoder *tb_audio_decoder_at(const tb_audio *audio, size_t index);

/** @brief The decoder of WAV files that every facade has unless
 * `no_default_decoders` is set: tb_wav_reader_open() and its kin behind the
 * decoder's table.
 * @return The table, with static storage duration; never NULL. */
TB_API const tb_audio_decoder *tb_audio_wav_decoder(void);

/* ---------------------------------------------------------------------------
 * The primitives beneath.
 * ------------------------------------------------------------------------- */

/** @brief The mixer a facade plays on, for the functions of badger/mixer.h:
 * a clip or a stream of the caller's own plays beside the facade's sounds.
 * @param audio Required. @return The mixer; never NULL; the facade's, valid
 * until it is closed, and not destroyed by the caller. */
TB_API tb_mixer *tb_audio_get_mixer(const tb_audio *audio);

/** @brief The device a facade plays through, for the functions of
 * badger/audio_device.h: its latency, or to stop it.
 * @param audio Required. @return The device, or NULL for a silent or an
 * offline facade; the facade's, valid until it is closed. */
TB_API tb_audio_device *tb_audio_get_device(const tb_audio *audio);

/** @brief The audio system a facade's device is of, to list the devices.
 * @param audio Required. @return The system, the facade's own or the one
 * its options gave; NULL when none could be opened, or offline. */
TB_API tb_audio_system *tb_audio_get_system(const tb_audio *audio);

/** @brief Name a result: "not found". @param result Any value.
 * @return A string with static storage duration; "unknown result" for no result. Never NULL. */
TB_API const char *tb_audio_result_name(tb_audio_result result);

/** @brief Name an output: "device", "silent", "offline". @param output Any value.
 * @return A string with static storage duration; "unknown" for no output. Never NULL. */
TB_API const char *tb_audio_output_name(tb_audio_output output);

#endif
