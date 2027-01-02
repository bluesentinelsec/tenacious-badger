/* A facade's music: one current track, streamed from its file through a
 * decoder into a mixer's stream, or decoded whole; the tracks that fade out
 * behind it; and the feeder that keeps their streams ahead of the speakers,
 * on the caller's thread or on a worker, and never on the device's. */
#include "audio_internal.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <math.h>
#include <string.h>

/* The fewest frames a track's stream holds, whatever its buffer's seconds. */
#define TB_AUDIO_STREAM_LEAST_FRAMES ((size_t)1024)

/* ---------------------------------------------------------------------------
 * The feeder: one thread at a time for each track.
 * ------------------------------------------------------------------------- */

/* Stop feeding a track: what its stream holds plays out, then its voice
 * ends. The result is published last, for the thread that reads it. */
static void tb_audio_track_fail(tb_audio_track *track, tb_audio_result result, const char *message)
{
    (void)tb_fmt_buffer(track->message, sizeof(track->message), "%s", message);
    tb_mixer_stream_end(track->stream);
    track->ended = true;
    tb_platform_atomic_u32_store(&track->failed, (uint32_t)result);
}

/* Write the chunk's first frames to the stream, in the mixer's channels. */
static bool tb_audio_track_write(tb_audio_track *track, size_t frames)
{
    const uint32_t channels = track->audio->format.channels;
    const tb_sound_spec spec = {.format = TB_SOUND_FORMAT_F32,
                                .sample_rate = track->info.sample_rate,
                                .channels = track->info.channels};
    tb_sound *sound = NULL;
    size_t length = 0;

    if (track->info.channels == channels)
    {
        (void)tb_mixer_stream_write(track->stream, track->chunk, frames);
        return true;
    }
    /* The sound's own rule for channels, so a stream is laid out as a clip is. */
    if (tb_sound_create_borrowed(&spec, track->chunk, frames * track->info.channels * sizeof(float),
                                 &track->audio->blocks.allocator, &sound) != TB_SOUND_OK)
    {
        return false;
    }
    if (tb_sound_convert_channels(sound, channels, tb_sound_default_channel_mask(channels)) !=
        TB_SOUND_OK)
    {
        tb_sound_destroy(sound);
        return false;
    }
    (void)tb_mixer_stream_write(track->stream, (const float *)tb_sound_samples(sound, &length),
                                frames);
    tb_sound_destroy(sound);
    return true;
}

/* Put a track's decoder at a frame: by seeking, or for a source that cannot,
 * by opening the file again and decoding up to the frame. */
static tb_audio_result tb_audio_track_rewind(tb_audio_track *track, uint64_t frame, char *message,
                                             size_t capacity)
{
    tb_audio_decoder_info info = {0};
    uint64_t skipped = 0;

    tb_audio_result result = track->decoder->seek != NULL
                                 ? track->decoder->seek(track->state, frame)
                                 : TB_AUDIO_UNSUPPORTED;
    if (result == TB_AUDIO_OK)
    {
        return TB_AUDIO_OK;
    }
    if (result != TB_AUDIO_UNSUPPORTED)
    {
        (void)tb_fmt_buffer(message, capacity, "%s: cannot go back to repeat",
                            track->decoder->name);
        return result;
    }
    track->decoder->release(track->state);
    track->state = NULL;
    (void)tb_stream_close(&track->source);
    result = tb_audio_open_decoder(track->audio, track->path, &track->source, &track->decoder,
                                   &track->state, &info, message, capacity);
    if (result != TB_AUDIO_OK)
    {
        track->state = NULL;
        return result;
    }
    while (skipped < frame)
    {
        const uint64_t left = frame - skipped;
        size_t decoded = 0;
        result = track->decoder->decode(track->state, track->chunk,
                                        left < TB_AUDIO_CHUNK_FRAMES ? (size_t)left
                                                                     : TB_AUDIO_CHUNK_FRAMES,
                                        &decoded, message, capacity);
        if (result != TB_AUDIO_OK)
        {
            return result;
        }
        if (decoded == 0)
        {
            (void)tb_fmt_buffer(message, capacity, "%s", "the file ends before its loop begins");
            return TB_AUDIO_MALFORMED;
        }
        skipped += decoded;
    }
    return TB_AUDIO_OK;
}

/* Decode into the stream until it is full or the track is over. */
static void tb_audio_track_feed(tb_audio_track *track)
{
    char message[TB_AUDIO_MESSAGE_CAPACITY] = {0};
    const bool region =
        track->loop && track->info.has_loop && track->info.loop_start < track->info.loop_end;
    bool repeated_without_frames = false;

    while (!track->ended)
    {
        const size_t space = tb_mixer_stream_space(track->stream);
        size_t want = space < TB_AUDIO_CHUNK_FRAMES ? space : TB_AUDIO_CHUNK_FRAMES;
        size_t decoded = 0;

        if (space == 0)
        {
            return;
        }
        if (region && track->position <= track->info.loop_end &&
            track->info.loop_end - track->position < want)
        {
            want = (size_t)(track->info.loop_end - track->position);
        }
        if (want > 0)
        {
            const tb_audio_result result = track->decoder->decode(
                track->state, track->chunk, want, &decoded, message, sizeof(message));
            if (result != TB_AUDIO_OK)
            {
                tb_audio_track_fail(track, result, message);
                return;
            }
        }
        if (decoded > 0)
        {
            if (!tb_audio_track_write(track, decoded))
            {
                tb_audio_track_fail(track, TB_AUDIO_MALFORMED, "channels no sound can hold");
                return;
            }
            track->position += decoded;
            repeated_without_frames = false;
        }
        if (decoded != 0 && !(region && track->position >= track->info.loop_end))
        {
            continue;
        }
        /* The end of the file, or of its loop. */
        if (!track->loop)
        {
            tb_mixer_stream_end(track->stream);
            track->ended = true;
            return;
        }
        if (repeated_without_frames)
        {
            tb_audio_track_fail(track, TB_AUDIO_MALFORMED, "no frames to repeat");
            return;
        }
        repeated_without_frames = true;
        const uint64_t target = region ? track->info.loop_start : 0;
        const tb_audio_result result =
            tb_audio_track_rewind(track, target, message, sizeof(message));
        if (result != TB_AUDIO_OK)
        {
            tb_audio_track_fail(track, result, message);
            return;
        }
        track->position = target;
    }
}

static void tb_audio_track_job(void *argument)
{
    tb_audio_track_feed((tb_audio_track *)argument);
}

/* ---------------------------------------------------------------------------
 * Tracks.
 * ------------------------------------------------------------------------- */

/* Note that a track's job has finished, when it has. */
static void tb_audio_track_poll(tb_audio *audio, tb_audio_track *track)
{
    if (track->job_active && tb_jobs_is_finished(audio->jobs, track->job))
    {
        track->job_active = false;
    }
}

/* Release a track whose voice has ended; false while its stream is still
 * the mixer's or its feeder still runs. */
static bool tb_audio_track_release(tb_audio *audio, tb_audio_track *track)
{
    if (track->job_active)
    {
        return false;
    }
    if (track->stream != NULL)
    {
        tb_mixer_stream_status status = {0};
        tb_mixer_stream_get_status(track->stream, &status);
        if (!tb_mixer_stream_destroy(track->stream))
        {
            return false;
        }
        track->stream = NULL;
        audio->music_underruns += status.underruns;
        audio->music_starved += status.starved_frames;
    }
    if (track->state != NULL)
    {
        track->decoder->release(track->state);
    }
    (void)tb_stream_close(&track->source);
    tb_blocks_free(&audio->blocks, track->chunk);
    tb_blocks_free(&audio->blocks, track->path);
    tb_blocks_free(&audio->blocks, track);
    return true;
}

/* Keep a streamed track's stream ahead of its voice, and learn of its
 * feeder's failure. */
static void tb_audio_track_service(tb_audio *audio, tb_audio_track *track)
{
    tb_audio_track_poll(audio, track);
    if (track->stream == NULL || track->job_active)
    {
        return;
    }
    const tb_audio_result failed = (tb_audio_result)tb_platform_atomic_u32_load(&track->failed);
    if (failed != TB_AUDIO_OK)
    {
        if (track == audio->music && audio->music_result == TB_AUDIO_OK)
        {
            audio->music_result =
                tb_audio_fail(audio, failed, "%s: %s", track->path, track->message);
        }
        return;
    }
    if (track->ended || !tb_mixer_voice_active(audio->mixer, track->voice))
    {
        return;
    }
    tb_mixer_stream_status status = {0};
    tb_mixer_stream_get_status(track->stream, &status);
    /* A quarter of it has been played: worth a read. */
    if (status.capacity_frames - status.buffered_frames < status.capacity_frames / 4)
    {
        return;
    }
    if (audio->jobs == NULL)
    {
        tb_audio_track_feed(track);
        return;
    }
    track->job = tb_jobs_submit(
        audio->jobs, TB_TEMPORARY(tb_job_description, .function = tb_audio_track_job,
                                  .argument = track, .priority = TB_JOB_PRIORITY_BACKGROUND));
    track->job_active = true;
}

static void tb_audio_retire(tb_audio *audio, tb_audio_track *track)
{
    track->next = audio->retiring;
    audio->retiring = track;
}

void tb_audio_music_update(tb_audio *audio, double seconds)
{
    tb_audio_track **link = &audio->retiring;

    if (audio->music != NULL)
    {
        tb_audio_track_service(audio, audio->music);
        if (!tb_mixer_voice_active(audio->mixer, audio->music->voice))
        {
            /* It played to its end, or its feeder failed. */
            tb_audio_retire(audio, audio->music);
            audio->music = NULL;
            audio->music_paused = false;
        }
        else if (!audio->music_paused && !tb_mixer_bus_paused(audio->mixer, TB_MIXER_MUSIC) &&
                 !tb_mixer_bus_paused(audio->mixer, TB_MIXER_MASTER))
        {
            audio->music->seconds += seconds;
        }
    }
    while (*link != NULL)
    {
        tb_audio_track *const track = *link;
        tb_audio_track_service(audio, track);
        if (!tb_mixer_voice_active(audio->mixer, track->voice))
        {
            tb_audio_track *const next = track->next;
            if (tb_audio_track_release(audio, track))
            {
                *link = next;
                continue;
            }
        }
        link = &track->next;
    }
}

void tb_audio_music_wait(tb_audio *audio)
{
    if (audio->music != NULL && audio->music->job_active)
    {
        tb_jobs_wait(audio->jobs, audio->music->job);
        audio->music->job_active = false;
    }
    for (tb_audio_track *track = audio->retiring; track != NULL; track = track->next)
    {
        if (track->job_active)
        {
            tb_jobs_wait(audio->jobs, track->job);
            track->job_active = false;
        }
    }
}

void tb_audio_music_release(tb_audio *audio)
{
    if (audio->music != NULL)
    {
        tb_audio_retire(audio, audio->music);
        audio->music = NULL;
    }
    while (audio->retiring != NULL)
    {
        tb_audio_track *const track = audio->retiring;
        audio->retiring = track->next;
        const bool released = tb_audio_track_release(audio, track);
        /* The mixer is gone, and no feeder runs: nothing holds a track. */
        TB_ASSERT(released);
        (void)released;
    }
}

void tb_audio_music_status(const tb_audio *audio, tb_audio_status *status)
{
    const tb_audio_track *const music = audio->music;

    status->music_underruns = audio->music_underruns;
    status->music_starved_frames = audio->music_starved;
    status->music_result = audio->music_result;
    status->music_paused = audio->music_paused;
    for (const tb_audio_track *track = audio->retiring; track != NULL; track = track->next)
    {
        if (track->stream != NULL)
        {
            tb_mixer_stream_status stream = {0};
            tb_mixer_stream_get_status(track->stream, &stream);
            status->music_underruns += stream.underruns;
            status->music_starved_frames += stream.starved_frames;
        }
    }
    if (music == NULL)
    {
        return;
    }
    status->music_playing = tb_mixer_voice_active(audio->mixer, music->voice);
    status->music_path = music->path;
    status->music_streamed = music->stream != NULL;
    status->music_seconds = music->seconds;
    if (music->stream != NULL)
    {
        tb_mixer_stream_status stream = {0};
        tb_mixer_stream_get_status(music->stream, &stream);
        status->music_underruns += stream.underruns;
        status->music_starved_frames += stream.starved_frames;
        status->music_seconds = (double)stream.played_frames / (double)stream.sample_rate;
    }
}

/* ---------------------------------------------------------------------------
 * Playing music.
 * ------------------------------------------------------------------------- */

/* Open a track's file and stream, and decode its first buffer, so that its
 * voice has frames from its first block. */
static tb_audio_result tb_audio_track_open_stream(tb_audio *audio, tb_audio_track *track)
{
    char message[TB_AUDIO_MESSAGE_CAPACITY] = {0};
    const tb_audio_result result =
        tb_audio_open_decoder(audio, track->path, &track->source, &track->decoder, &track->state,
                              &track->info, message, sizeof(message));

    if (result != TB_AUDIO_OK)
    {
        track->state = NULL;
        return tb_audio_fail(audio, result, "%s: %s", track->path, message);
    }
    const double wanted = audio->music_buffer_seconds * (double)track->info.sample_rate;
    track->stream = tb_mixer_stream_create(audio->mixer, track->info.sample_rate,
                                           wanted > (double)TB_AUDIO_STREAM_LEAST_FRAMES
                                               ? (size_t)wanted
                                               : TB_AUDIO_STREAM_LEAST_FRAMES);
    if (track->stream == NULL)
    {
        return tb_audio_fail(audio, TB_AUDIO_UNSUPPORTED,
                             "%s: %u frames a second cannot be streamed; play it decoded",
                             track->path, (unsigned)track->info.sample_rate);
    }
    track->chunk = (float *)tb_blocks_calloc(
        &audio->blocks, TB_AUDIO_CHUNK_FRAMES * track->info.channels, sizeof(float));
    tb_audio_track_feed(track);
    const tb_audio_result failed = (tb_audio_result)tb_platform_atomic_u32_load(&track->failed);
    if (failed != TB_AUDIO_OK)
    {
        return tb_audio_fail(audio, failed, "%s: %s", track->path, track->message);
    }
    return TB_AUDIO_OK;
}

tb_audio_result tb_audio_play_music(tb_audio *audio, const char *path,
                                    const tb_audio_music_options *options)
{
    const tb_audio_music_options chosen =
        options != NULL ? *options : TB_LITERAL(tb_audio_music_options){0};
    const float gain = chosen.gain != 0.0f ? chosen.gain : 1.0f;
    tb_mixer_play_desc desc = {.bus = TB_MIXER_MUSIC,
                               .gain = gain,
                               .pitch = 1.0f,
                               .priority = TB_AUDIO_MUSIC_PRIORITY,
                               .place = TB_MIXER_PLACE_INIT};
    tb_mixer_voice voice = {0};
    tb_audio_result result = TB_AUDIO_OK;

    TB_ASSERT(audio != NULL);
    if (path == NULL || path[0] == '\0' || !(gain > 0.0f && gain <= 1.0f) ||
        !isfinite(chosen.crossfade_seconds) || chosen.crossfade_seconds < 0.0)
    {
        return tb_audio_fail(audio, TB_AUDIO_INVALID, "%s",
                             "a path is required, a gain above 0 to 1, and a time of 0 or more");
    }
    const size_t fade = tb_audio_frames_of(audio, chosen.crossfade_seconds);
    const tb_mixer_voice old =
        audio->music != NULL ? audio->music->voice : TB_LITERAL(tb_mixer_voice){0};
    tb_audio_track *const track =
        (tb_audio_track *)tb_blocks_calloc(&audio->blocks, 1, sizeof(*track));
    track->audio = audio;
    track->path = tb_blocks_copy_string(&audio->blocks, path);
    track->loop = !chosen.once;
    if (chosen.decoded)
    {
        tb_audio_sound *sound = NULL;
        result = tb_audio_load_sound(audio, path, &sound);
        if (result == TB_AUDIO_OK)
        {
            desc.loop = track->loop;
            voice = tb_mixer_crossfade(audio->mixer, old, sound->clip, &desc, fade);
            tb_audio_settle_sound(audio, sound);
        }
    }
    else
    {
        result = tb_audio_track_open_stream(audio, track);
        if (result == TB_AUDIO_OK)
        {
            voice = tb_mixer_crossfade_stream(audio->mixer, old, track->stream, &desc, fade);
        }
    }
    if (result == TB_AUDIO_OK && voice.serial == 0)
    {
        result = tb_audio_fail(audio, TB_AUDIO_BUSY, "%s: the mixer took no more commands", path);
    }
    if (result != TB_AUDIO_OK)
    {
        /* No voice has its stream: it goes at once, and the track before plays on. */
        (void)tb_audio_track_release(audio, track);
        return result;
    }
    track->voice = voice;
    if (audio->music != NULL)
    {
        tb_audio_retire(audio, audio->music);
    }
    audio->music = track;
    audio->music_paused = false;
    audio->music_result = TB_AUDIO_OK;
    return TB_AUDIO_OK;
}

tb_audio_result tb_audio_stop_music(tb_audio *audio, double fade_seconds)
{
    TB_ASSERT(audio != NULL);
    if (!isfinite(fade_seconds) || fade_seconds < 0.0)
    {
        return tb_audio_fail(audio, TB_AUDIO_INVALID, "%s", "a time below zero");
    }
    if (audio->music == NULL)
    {
        return TB_AUDIO_OK;
    }
    if (tb_mixer_voice_active(audio->mixer, audio->music->voice) &&
        !tb_mixer_stop(audio->mixer, audio->music->voice, tb_audio_frames_of(audio, fade_seconds)))
    {
        return tb_audio_fail(audio, TB_AUDIO_BUSY, "%s", "the mixer took no more commands");
    }
    tb_audio_retire(audio, audio->music);
    audio->music = NULL;
    audio->music_paused = false;
    return TB_AUDIO_OK;
}

tb_audio_result tb_audio_pause_music(tb_audio *audio, bool paused)
{
    TB_ASSERT(audio != NULL);
    if (audio->music == NULL)
    {
        return TB_AUDIO_OK;
    }
    if (tb_mixer_voice_active(audio->mixer, audio->music->voice) &&
        !tb_mixer_pause(audio->mixer, audio->music->voice, paused))
    {
        return tb_audio_fail(audio, TB_AUDIO_BUSY, "%s", "the mixer took no more commands");
    }
    audio->music_paused = paused;
    return TB_AUDIO_OK;
}

tb_mixer_voice tb_audio_music_voice(const tb_audio *audio)
{
    TB_ASSERT(audio != NULL);
    return audio->music != NULL ? audio->music->voice : TB_LITERAL(tb_mixer_voice){0};
}
