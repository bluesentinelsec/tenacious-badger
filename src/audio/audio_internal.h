/* What the sources of the audio facade share. The facade is written with
 * public primitives alone: nothing here names the mixer's or a device's
 * internals. */
#ifndef TB_AUDIO_INTERNAL_H
#define TB_AUDIO_INTERNAL_H

#include "badger/audio.h"
#include "badger/jobs.h"
#include "badger/platform.h"

#include "../core/blocks.h"

#include <stdarg.h>

/* A decoded sound the cache keeps, by the path it was played by. */
typedef struct tb_audio_sound
{
    char *path;
    uint64_t hash;
    tb_mixer_clip *clip;
    size_t bytes;  /* Of its samples in the mixer's format. */
    uint64_t used; /* The facade's counter when it was played last. */
    bool doomed;   /* No longer kept: released once no voice plays it. */
} tb_audio_sound;

/* A track of music: the current one, or one that is fading out. A streamed
 * track's decoder, source and scratch are its feeder's, which is the thread
 * that calls the facade or, with a scheduler, one job at a time. */
typedef struct tb_audio_track
{
    struct tb_audio_track *next; /* Of those fading out. */
    tb_audio *audio;
    char *path;
    tb_mixer_voice voice;
    bool loop;
    double seconds; /* Of a decoded track: time the updates counted. */
    /* Streamed tracks only. */
    tb_mixer_stream *stream;
    tb_stream source;
    const tb_audio_decoder *decoder;
    void *state;
    tb_audio_decoder_info info;
    uint64_t position; /* The frame of the file the next read decodes. */
    float *chunk;      /* TB_AUDIO_CHUNK_FRAMES frames in the file's channels. */
    bool ended;        /* The feeder told the stream that no more comes. */
    tb_job job;
    bool job_active;
    /* The feeder's failure: the result is published last, after its message. */
    char message[TB_AUDIO_MESSAGE_CAPACITY];
    tb_platform_atomic_u32 failed;
} tb_audio_track;

/* Frames a feeder decodes at a time. */
#define TB_AUDIO_CHUNK_FRAMES ((size_t)4096)

/* What makes the sound of a voice, and where. */
typedef struct tb_audio_placed
{
    size_t serial; /* The voice's; 0 for none. */
    tb_spatial_source source;
} tb_audio_placed;

/* A program's own sound, and the unit that the mixer calls it through. */
typedef struct tb_audio_unit
{
    struct tb_audio_unit *next;
    void *context;
    tb_mixer_unit *unit;
    tb_mixer_voice voice;
} tb_audio_unit;

struct tb_audio
{
    /* Where the facade and what it makes come from: its mixer, its sounds,
     * its tracks, and what its decoders and its files' streams allocate. */
    tb_blocks blocks;
    tb_audio_output output;
    tb_audio_format format;
    size_t voice_limit;
    tb_audio_system *system;
    bool owns_system;
    tb_audio_device *device;
    tb_mixer *mixer;
    bool device_lost;
    /* Of the device's thread and the caller's: whether one of them is in the mixer, and whether the
     * device has asked for anything since the last update. */
    tb_platform_atomic_u32 rendering;
    tb_platform_atomic_u32 pulled;
    /* Where files come from. */
    struct tb_vfs *vfs;
    tb_audio_open_file_function *open_file;
    void *open_context;
    /* Formats. */
    const tb_audio_decoder **decoders;
    size_t decoder_count;
    size_t decoder_capacity;
    /* Who hears, and where each voice's sound is, by the voice's slot. */
    tb_spatial_listener listener;
    tb_audio_placed *placed;
    /* The cache. `sounds` holds the doomed too; the counts are of the kept. */
    tb_audio_sound *sounds;
    size_t sound_count;
    size_t sound_capacity;
    size_t cached_count;
    size_t cached_bytes;
    size_t cache_bytes;
    bool no_cache;
    uint64_t use_counter;
    /* Music. */
    tb_audio_unit *units;
    double music_buffer_seconds;
    struct tb_jobs *jobs;
    tb_audio_track *music;    /* The current track, or NULL. */
    tb_audio_track *retiring; /* Tracks that fade out, until their voices end. */
    bool music_paused;
    size_t music_underruns; /* Of tracks released. */
    size_t music_starved;
    tb_audio_result music_result;
    /* Volumes and pausing. */
    const struct tb_engine_settings *settings;
    bool focused;
    bool paused;
    unsigned pause_categories;
    /* Where sound goes that nothing plays. */
    float *scratch;
    double silent_remainder;
    tb_audio_error error;
};

/* Record a failure's message and return its result. */
tb_audio_result tb_audio_fail(tb_audio *audio, tb_audio_result result, const char *format, ...);

/* Output frames in a time, for a fade. */
size_t tb_audio_frames_of(const tb_audio *audio, double seconds);

/* Open a path where the options say files come from. Reads only what does
 * not change after the facade is opened, so a feeder's job may call it. */
tb_audio_result tb_audio_open_path(const tb_audio *audio, const char *path, tb_stream *stream);

/* Open a file and the decoder that takes it. On failure nothing is open and
 * `message` says why. */
tb_audio_result tb_audio_open_decoder(const tb_audio *audio, const char *path, tb_stream *source,
                                      const tb_audio_decoder **decoder, void **state,
                                      tb_audio_decoder_info *info, char *message, size_t capacity);

/* Decode a file whole into a clip of the facade's mixer. `bytes` is what its
 * samples take in the mixer's format. */
tb_audio_result tb_audio_decode_clip(tb_audio *audio, const char *path, tb_mixer_clip **clip,
                                     size_t *bytes);

/* The cache. */
tb_audio_result tb_audio_load_sound(tb_audio *audio, const char *path, tb_audio_sound **loaded);
void tb_audio_settle_sound(tb_audio *audio, tb_audio_sound *sound);
void tb_audio_trim_cache(tb_audio *audio);

/* Let go of the units that no voice has; of all, once the mixer is gone. */
void tb_audio_trim_units(tb_audio *audio);

/* Whether the options of a play are within their ranges. */
bool tb_audio_play_options_valid(const tb_audio_play_options *options);

/* Music: a frame's work, its part of the status, and its end. */
void tb_audio_music_update(tb_audio *audio, double seconds);
void tb_audio_music_status(const tb_audio *audio, tb_audio_status *status);
void tb_audio_music_wait(tb_audio *audio);    /* Until no feeder's job runs. */
void tb_audio_music_release(tb_audio *audio); /* Every track, once the mixer is gone. */

#endif
