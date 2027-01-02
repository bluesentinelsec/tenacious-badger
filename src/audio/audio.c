/* The productivity layer of sound: a device and a mixer opened together, a
 * cache of decoded sounds by path, and one current track of music. Everything
 * here is written with the public primitives of audio_device.h, mixer.h,
 * sound.h and stream.h; the decoders and the music's feeder are in
 * audio_decode.c and audio_music.c. */
#include "audio_internal.h"

#include "badger/assert.h"
#include "badger/engine_settings.h"
#include "badger/fmt.h"
#include "badger/jobs.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/vfs.h"

#include <math.h>
#include <string.h>

#define TB_AUDIO_DEFAULT_RATE 48000u
#define TB_AUDIO_DEFAULT_CHANNELS 2u
#define TB_AUDIO_DEFAULT_VOICES ((size_t)64)
#define TB_AUDIO_DEFAULT_CACHE_BYTES ((size_t)64 * 1024 * 1024)
#define TB_AUDIO_DEFAULT_MUSIC_SECONDS 1.0
#define TB_AUDIO_DEFAULT_SMOOTHING 0.005
#define TB_AUDIO_MOST_MUSIC_SECONDS 60.0
/* Frames a silent facade renders and discards at a time. */
#define TB_AUDIO_SILENT_BLOCK ((size_t)1024)
/* The most time one update of a silent facade lets go by: a program that
 * stood in a debugger does not then render minutes of silence. */
#define TB_AUDIO_SILENT_MOST_SECONDS 2.0

tb_audio_result tb_audio_fail(tb_audio *audio, tb_audio_result result, const char *format, ...)
{
    va_list arguments;

    audio->error.result = result;
    va_start(arguments, format);
    (void)tb_fmt_vbuffer(audio->error.message, sizeof(audio->error.message), format, arguments);
    va_end(arguments);
    return result;
}

size_t tb_audio_frames_of(const tb_audio *audio, double seconds)
{
    const double frames = seconds * (double)audio->format.sample_rate;

    if (!(frames > 0.0))
    {
        return 0;
    }
    /* A fade longer than a day is a fade of a day. */
    return frames < 86400.0 * (double)TB_AUDIO_DEVICE_MAX_RATE
               ? (size_t)llround(frames)
               : (size_t)86400 * TB_AUDIO_DEVICE_MAX_RATE;
}

static bool tb_audio_seconds_valid(double seconds)
{
    return isfinite(seconds) && seconds >= 0.0;
}

tb_mixer_bus tb_audio_bus(tb_audio_category category)
{
    switch (category)
    {
    case TB_AUDIO_EFFECT:
        return TB_MIXER_EFFECTS;
    case TB_AUDIO_MUSIC:
        return TB_MIXER_MUSIC;
    case TB_AUDIO_VOICE:
        return TB_MIXER_VOICE;
    case TB_AUDIO_INTERFACE:
        return TB_MIXER_INTERFACE;
    case TB_AUDIO_AMBIENCE:
        return TB_MIXER_AMBIENT;
    case TB_AUDIO_CATEGORY_COUNT:
        break;
    }
    return TB_MIXER_EFFECTS;
}

const char *tb_audio_result_name(tb_audio_result result)
{
    switch (result)
    {
    case TB_AUDIO_OK:
        return "ok";
    case TB_AUDIO_INVALID:
        return "invalid argument";
    case TB_AUDIO_UNAVAILABLE:
        return "unavailable";
    case TB_AUDIO_NOT_FOUND:
        return "not found";
    case TB_AUDIO_INPUT_FAILED:
        return "input failed";
    case TB_AUDIO_MALFORMED:
        return "malformed";
    case TB_AUDIO_UNSUPPORTED:
        return "unsupported";
    case TB_AUDIO_TOO_LARGE:
        return "too large";
    case TB_AUDIO_BUSY:
        return "busy";
    }
    return "unknown result";
}

const char *tb_audio_output_name(tb_audio_output output)
{
    switch (output)
    {
    case TB_AUDIO_OUTPUT_DEVICE:
        return "device";
    case TB_AUDIO_OUTPUT_SILENT:
        return "silent";
    case TB_AUDIO_OUTPUT_OFFLINE:
        return "offline";
    }
    return "unknown";
}

/* ---------------------------------------------------------------------------
 * Opening and closing.
 * ------------------------------------------------------------------------- */

/* What the device asks for. The mixer is made once the device has said what format it plays, which
 * is after the device was given this. A device that has just come back may ask while an update
 * still lets sound go by without one: the mixer has one caller at a time, and this block is then
 * silent. */
static void tb_audio_device_render_mixer(void *context, float *samples, size_t frame_count,
                                         uint32_t channels)
{
    tb_audio *const audio = (tb_audio *)context;
    if (tb_platform_atomic_u32_exchange(&audio->rendering, 1) != 0)
    {
        memset(samples, 0, frame_count * channels * sizeof(float));
        return;
    }
    tb_mixer_render(audio->mixer, samples, frame_count, channels);
    tb_platform_atomic_u32_store(&audio->pulled, 1);
    tb_platform_atomic_u32_store(&audio->rendering, 0);
}

static bool tb_audio_options_valid(const tb_audio_options *options)
{
    const tb_audio_format format = options->format;

    if (format.sample_rate != 0 && (format.sample_rate < TB_AUDIO_DEVICE_MIN_RATE ||
                                    format.sample_rate > TB_AUDIO_DEVICE_MAX_RATE))
    {
        return false;
    }
    if (format.channels > TB_AUDIO_DEVICE_MAX_CHANNELS)
    {
        return false;
    }
    return isfinite(options->music_buffer_seconds) && options->music_buffer_seconds >= 0.0 &&
           options->music_buffer_seconds <= TB_AUDIO_MOST_MUSIC_SECONDS;
}

/* Open the system and the device, stopped. Returns why there is none. */
static tb_audio_device_result tb_audio_open_device(tb_audio *audio, const tb_audio_options *options,
                                                   tb_audio_device_error *error)
{
    const tb_audio_device_desc desc = {.device_id = options->device_id,
                                       .format = options->format,
                                       .period_frames = options->period_frames,
                                       .stream_name = options->stream_name,
                                       .render = tb_audio_device_render_mixer,
                                       .context = audio};
    tb_audio_device_result result = TB_AUDIO_DEVICE_OK;

    audio->system = options->system;
    if (audio->system == NULL)
    {
        result = tb_audio_system_open(&audio->system, error);
        if (result != TB_AUDIO_DEVICE_OK)
        {
            audio->system = NULL;
            return result;
        }
        audio->owns_system = true;
    }
    result = tb_audio_device_open(audio->system, &desc, &audio->device, error);
    if (result != TB_AUDIO_DEVICE_OK)
    {
        audio->device = NULL;
    }
    return result;
}

static void tb_audio_release_system(tb_audio *audio)
{
    tb_audio_device_close(audio->device);
    audio->device = NULL;
    if (audio->owns_system)
    {
        tb_audio_system_close(audio->system);
    }
    audio->system = NULL;
    audio->owns_system = false;
}

static void tb_audio_fill_report(const tb_audio *audio, tb_audio_device_result device_result,
                                 const char *why, tb_audio_report *report)
{
    if (report == NULL)
    {
        return;
    }
    *report = TB_LITERAL(tb_audio_report){.output = audio->output,
                                          .format = audio->format,
                                          .voice_limit = audio->voice_limit,
                                          .device_result = device_result};
    if (audio->device != NULL)
    {
        tb_audio_system_info info = TB_ZERO;
        tb_audio_system_get_info(audio->system, &info);
        memcpy(report->backend, info.backend, sizeof(report->backend));
    }
    if (audio->output == TB_AUDIO_OUTPUT_SILENT)
    {
        (void)tb_fmt_buffer(report->message, sizeof(report->message), "silent: %s",
                            why[0] != '\0' ? why : tb_audio_device_result_name(device_result));
    }
}

tb_audio_result tb_audio_open(const tb_audio_options *options, tb_audio **audio,
                              tb_audio_report *report)
{
    const tb_audio_options chosen =
        options != NULL ? *options : TB_LITERAL(tb_audio_options) TB_ZERO;
    tb_audio_device_error device_error = TB_AUDIO_DEVICE_ERROR_INIT;
    tb_audio_device_result device_result = TB_AUDIO_DEVICE_OK;

    TB_ASSERT(audio != NULL);
    *audio = NULL;
    if (report != NULL)
    {
        *report = TB_LITERAL(tb_audio_report) TB_ZERO;
    }
    if (!tb_audio_options_valid(&chosen))
    {
        if (report != NULL)
        {
            (void)tb_fmt_buffer(report->message, sizeof(report->message), "%s",
                                "a format or a music buffer out of range");
        }
        return TB_AUDIO_INVALID;
    }
    const tb_blocks blocks = tb_blocks_make(chosen.allocator);
    tb_audio *const opened = (tb_audio *)tb_blocks_calloc(&blocks, 1, sizeof(*opened));
    opened->blocks = blocks;
    opened->voice_limit = chosen.voice_limit != 0 ? chosen.voice_limit : TB_AUDIO_DEFAULT_VOICES;
    opened->vfs = chosen.vfs;
    opened->open_file = chosen.open_file;
    opened->open_context = chosen.open_context;
    opened->cache_bytes =
        chosen.cache_bytes != 0 ? chosen.cache_bytes : TB_AUDIO_DEFAULT_CACHE_BYTES;
    opened->no_cache = chosen.no_cache;
    opened->music_buffer_seconds = chosen.music_buffer_seconds > 0.0
                                       ? chosen.music_buffer_seconds
                                       : TB_AUDIO_DEFAULT_MUSIC_SECONDS;
    opened->jobs = chosen.jobs;
    opened->settings = chosen.settings;
    opened->focused = true;
    opened->pause_categories = chosen.pause_categories != 0
                                   ? chosen.pause_categories
                                   : ~TB_AUDIO_CATEGORY_BIT(TB_AUDIO_INTERFACE) &
                                         (TB_AUDIO_CATEGORY_BIT(TB_AUDIO_CATEGORY_COUNT) - 1u);
    opened->format = chosen.format;
    opened->output = TB_AUDIO_OUTPUT_OFFLINE;
    if (!chosen.offline)
    {
        device_result = tb_audio_open_device(opened, &chosen, &device_error);
        opened->output =
            device_result == TB_AUDIO_DEVICE_OK ? TB_AUDIO_OUTPUT_DEVICE : TB_AUDIO_OUTPUT_SILENT;
    }
    if (opened->output == TB_AUDIO_OUTPUT_SILENT && chosen.require_device)
    {
        if (report != NULL)
        {
            report->device_result = device_result;
            (void)tb_fmt_buffer(report->message, sizeof(report->message), "%s",
                                device_error.message[0] != '\0'
                                    ? device_error.message
                                    : tb_audio_device_result_name(device_result));
        }
        tb_audio_release_system(opened);
        tb_blocks_free(&blocks, opened);
        return TB_AUDIO_UNAVAILABLE;
    }
    if (opened->device != NULL)
    {
        tb_audio_device_get_format(opened->device, &opened->format);
    }
    else
    {
        /* A facade of its own keeps no system it has no device of. */
        tb_audio_release_system(opened);
    }
    if (opened->format.sample_rate == 0)
    {
        opened->format.sample_rate = TB_AUDIO_DEFAULT_RATE;
    }
    if (opened->format.channels == 0)
    {
        opened->format.channels = TB_AUDIO_DEFAULT_CHANNELS;
    }
    opened->mixer = tb_mixer_create(&opened->format, opened->voice_limit, &blocks.allocator);
    if (opened->mixer == NULL)
    {
        /* A voice limit no mixer can be made for. */
        tb_audio_release_system(opened);
        tb_blocks_free(&blocks, opened);
        if (report != NULL)
        {
            (void)tb_fmt_buffer(report->message, sizeof(report->message), "%s",
                                "a voice limit out of range");
        }
        return TB_AUDIO_INVALID;
    }
    opened->listener = TB_LITERAL(tb_spatial_listener) TB_SPATIAL_LISTENER_INIT;
    opened->placed =
        (tb_audio_placed *)tb_blocks_calloc(&blocks, opened->voice_limit, sizeof(*opened->placed));
    if (!chosen.no_smoothing)
    {
        tb_mixer_set_smoothing(opened->mixer,
                               tb_audio_frames_of(opened, chosen.smoothing_seconds > 0.0
                                                              ? chosen.smoothing_seconds
                                                              : TB_AUDIO_DEFAULT_SMOOTHING));
    }
    /* A device may be lost, and is silent then. */
    if (opened->output != TB_AUDIO_OUTPUT_OFFLINE)
    {
        opened->scratch = (float *)tb_blocks_calloc(
            &blocks, TB_AUDIO_SILENT_BLOCK * opened->format.channels, sizeof(float));
    }
    if (!chosen.no_default_decoders)
    {
        (void)tb_audio_add_decoder(opened, tb_audio_wav_decoder());
    }
    if (opened->settings != NULL)
    {
        tb_mixer_apply_settings(opened->mixer, opened->settings, opened->focused);
    }
    if (opened->device != NULL)
    {
        tb_audio_device_start(opened->device);
    }
    tb_audio_fill_report(opened, device_result, device_error.message, report);
    *audio = opened;
    return TB_AUDIO_OK;
}

void tb_audio_close(tb_audio *audio)
{
    if (audio == NULL)
    {
        return;
    }
    /* The device first: nothing renders once it is closed, so the mixer and
     * what it plays can go. */
    tb_audio_release_system(audio);
    tb_audio_music_wait(audio);
    tb_mixer_destroy(audio->mixer);
    tb_audio_trim_units(audio);
    tb_audio_music_release(audio);
    for (size_t index = 0; index < audio->sound_count; index++)
    {
        (void)tb_mixer_clip_destroy(audio->sounds[index].clip);
        tb_blocks_free(&audio->blocks, audio->sounds[index].path);
    }
    tb_blocks_free(&audio->blocks, audio->sounds);
    tb_blocks_free(&audio->blocks, (void *)audio->decoders);
    tb_blocks_free(&audio->blocks, audio->scratch);
    tb_blocks_free(&audio->blocks, audio->placed);
    /* The facade is itself a block of its memory: a copy outlives it. */
    const tb_blocks blocks = audio->blocks;
    tb_blocks_free(&blocks, audio);
}

tb_mixer *tb_audio_get_mixer(const tb_audio *audio)
{
    TB_ASSERT(audio != NULL);
    return audio->mixer;
}

tb_audio_device *tb_audio_get_device(const tb_audio *audio)
{
    TB_ASSERT(audio != NULL);
    return audio->device;
}

tb_audio_system *tb_audio_get_system(const tb_audio *audio)
{
    TB_ASSERT(audio != NULL);
    return audio->system;
}

void tb_audio_get_error(const tb_audio *audio, tb_audio_error *error)
{
    TB_ASSERT(audio != NULL);
    TB_ASSERT(error != NULL);
    *error = audio->error;
}

/* ---------------------------------------------------------------------------
 * The cache of decoded sounds.
 * ------------------------------------------------------------------------- */

static uint64_t tb_audio_hash(const char *path)
{
    /* FNV-1a: paths are short, and only compared for equality after it. */
    uint64_t hash = UINT64_C(14695981039346656037);

    for (size_t index = 0; path[index] != '\0'; index++)
    {
        hash = (hash ^ (unsigned char)path[index]) * UINT64_C(1099511628211);
    }
    return hash;
}

static tb_audio_sound *tb_audio_find_sound(tb_audio *audio, const char *path)
{
    const uint64_t hash = tb_audio_hash(path);

    for (size_t index = 0; index < audio->sound_count; index++)
    {
        tb_audio_sound *const sound = &audio->sounds[index];
        if (!sound->doomed && sound->hash == hash && tb_str_equal(sound->path, path))
        {
            return sound;
        }
    }
    return NULL;
}

/* Release a sound if no voice has it; whether it went. */
static bool tb_audio_drop_sound(tb_audio *audio, size_t index)
{
    tb_audio_sound *const sound = &audio->sounds[index];

    if (!tb_mixer_clip_destroy(sound->clip))
    {
        return false;
    }
    if (!sound->doomed)
    {
        audio->cached_bytes -= sound->bytes;
        audio->cached_count--;
    }
    tb_blocks_free(&audio->blocks, sound->path);
    audio->sounds[index] = audio->sounds[audio->sound_count - 1];
    audio->sound_count--;
    return true;
}

/* Stop keeping a sound: it goes now, or when its voice ends. */
static void tb_audio_doom_sound(tb_audio *audio, size_t index)
{
    tb_audio_sound *const sound = &audio->sounds[index];

    if (!sound->doomed)
    {
        sound->doomed = true;
        audio->cached_bytes -= sound->bytes;
        audio->cached_count--;
    }
    (void)tb_audio_drop_sound(audio, index);
}

/* Let go of what was marked to go, then of the sounds played longest ago
 * while the cache is over its bound. A sound a voice plays stays. */
void tb_audio_trim_cache(tb_audio *audio)
{
    size_t index = 0;

    while (index < audio->sound_count)
    {
        if (!audio->sounds[index].doomed || !tb_audio_drop_sound(audio, index))
        {
            index++;
        }
    }
    uint64_t newer_than = 0;
    while (audio->cached_bytes > audio->cache_bytes)
    {
        size_t oldest = SIZE_MAX;
        for (index = 0; index < audio->sound_count; index++)
        {
            const tb_audio_sound *const sound = &audio->sounds[index];
            if (!sound->doomed && sound->used >= newer_than &&
                (oldest == SIZE_MAX || sound->used < audio->sounds[oldest].used))
            {
                oldest = index;
            }
        }
        if (oldest == SIZE_MAX)
        {
            return;
        }
        /* One that is playing is passed over, for the next oldest. */
        newer_than = audio->sounds[oldest].used + 1;
        (void)tb_audio_drop_sound(audio, oldest);
    }
}

tb_audio_result tb_audio_load_sound(tb_audio *audio, const char *path, tb_audio_sound **loaded)
{
    tb_mixer_clip *clip = NULL;
    size_t bytes = 0;

    *loaded = tb_audio_find_sound(audio, path);
    if (*loaded != NULL)
    {
        audio->use_counter++;
        (*loaded)->used = audio->use_counter;
        return TB_AUDIO_OK;
    }
    const tb_audio_result result = tb_audio_decode_clip(audio, path, &clip, &bytes);
    if (result != TB_AUDIO_OK)
    {
        return result;
    }
    if (audio->sound_count == audio->sound_capacity)
    {
        audio->sound_capacity = audio->sound_capacity != 0 ? audio->sound_capacity * 2 : 16;
        audio->sounds = (tb_audio_sound *)tb_blocks_realloc_array(
            &audio->blocks, audio->sounds, audio->sound_capacity, sizeof(*audio->sounds));
    }
    audio->use_counter++;
    audio->sounds[audio->sound_count] =
        TB_LITERAL(tb_audio_sound){.path = tb_blocks_copy_string(&audio->blocks, path),
                                   .hash = tb_audio_hash(path),
                                   .clip = clip,
                                   .bytes = bytes,
                                   .used = audio->use_counter};
    *loaded = &audio->sounds[audio->sound_count];
    audio->sound_count++;
    audio->cached_bytes += bytes;
    audio->cached_count++;
    return TB_AUDIO_OK;
}

/* Once a sound has been played or looked at: keep it, or with no cache let
 * it go when its voice ends. */
void tb_audio_settle_sound(tb_audio *audio, tb_audio_sound *sound)
{
    if (audio->no_cache)
    {
        tb_audio_doom_sound(audio, (size_t)(sound - audio->sounds));
        return;
    }
    tb_audio_trim_cache(audio);
}

static bool tb_audio_path_valid(const char *path)
{
    return path != NULL && path[0] != '\0';
}

tb_audio_result tb_audio_preload(tb_audio *audio, const char *path)
{
    tb_audio_sound *sound = NULL;

    TB_ASSERT(audio != NULL);
    if (!tb_audio_path_valid(path))
    {
        return tb_audio_fail(audio, TB_AUDIO_INVALID, "%s", "a path is required");
    }
    const tb_audio_result result = tb_audio_load_sound(audio, path, &sound);
    if (result == TB_AUDIO_OK)
    {
        tb_audio_settle_sound(audio, sound);
    }
    return result;
}

size_t tb_audio_unload(tb_audio *audio, const char *path)
{
    size_t count = 0;
    size_t index = 0;

    TB_ASSERT(audio != NULL);
    while (index < audio->sound_count)
    {
        const size_t before = audio->sound_count;
        const tb_audio_sound *const sound = &audio->sounds[index];
        if (sound->doomed || (path != NULL && !tb_str_equal(sound->path, path)))
        {
            index++;
            continue;
        }
        tb_audio_doom_sound(audio, index);
        count++;
        if (audio->sound_count == before)
        {
            index++;
        }
    }
    return count;
}

/* ---------------------------------------------------------------------------
 * Playing.
 * ------------------------------------------------------------------------- */

bool tb_audio_play_options_valid(const tb_audio_play_options *options)
{
    return (unsigned)options->category < TB_AUDIO_CATEGORY_COUNT && options->gain >= 0.0f &&
           options->gain <= 1.0f && options->pan >= -1.0f && options->pan <= 1.0f &&
           options->pitch > 0.0f && options->pitch <= 16.0f &&
           tb_audio_seconds_valid(options->fade_in_seconds);
}

/* Play a sound, in a place or in none. */
static tb_audio_result tb_audio_play_placed(tb_audio *audio, const char *path,
                                            const tb_audio_play_options *options,
                                            const tb_spatial_source *source, tb_mixer_voice *voice)
{
    const tb_audio_play_options chosen =
        options != NULL ? *options : TB_LITERAL(tb_audio_play_options) TB_AUDIO_PLAY_INIT;
    tb_audio_sound *sound = NULL;

    TB_ASSERT(audio != NULL);
    if (voice != NULL)
    {
        *voice = TB_LITERAL(tb_mixer_voice){0};
    }
    if (!tb_audio_path_valid(path) || !tb_audio_play_options_valid(&chosen) ||
        (source != NULL && !tb_spatial_source_valid(source)))
    {
        return tb_audio_fail(audio, TB_AUDIO_INVALID, "%s",
                             "a path is required, and options within their ranges");
    }
    const tb_audio_result result = tb_audio_load_sound(audio, path, &sound);
    if (result != TB_AUDIO_OK)
    {
        return result;
    }
    const tb_mixer_play_desc desc = {
        .bus = tb_audio_bus(chosen.category),
        .gain = chosen.gain,
        .pan = chosen.pan,
        .pitch = chosen.pitch,
        .loop = chosen.loop,
        .start_frame = chosen.start_frame,
        .priority = chosen.priority,
        .place = source != NULL ? tb_spatial_place(&audio->listener, source, audio->format.channels)
                                : TB_LITERAL(tb_mixer_place) TB_MIXER_PLACE_INIT};
    /* A fade in is a crossfade from no voice. */
    const tb_mixer_voice started =
        tb_mixer_crossfade(audio->mixer, TB_LITERAL(tb_mixer_voice){0}, sound->clip, &desc,
                           tb_audio_frames_of(audio, chosen.fade_in_seconds));
    tb_audio_settle_sound(audio, sound);
    if (started.serial == 0)
    {
        return tb_audio_fail(audio, TB_AUDIO_BUSY,
                             "%s: no voice is free for it, or the mixer took no more commands",
                             path);
    }
    if (source != NULL)
    {
        audio->placed[started.slot] =
            TB_LITERAL(tb_audio_placed){.serial = started.serial, .source = *source};
    }
    if (voice != NULL)
    {
        *voice = started;
    }
    return TB_AUDIO_OK;
}

tb_audio_result tb_audio_play(tb_audio *audio, const char *path,
                              const tb_audio_play_options *options, tb_mixer_voice *voice)
{
    return tb_audio_play_placed(audio, path, options, NULL, voice);
}

tb_audio_result tb_audio_play_at(tb_audio *audio, const char *path,
                                 const tb_audio_play_options *options,
                                 const tb_spatial_source *source, tb_mixer_voice *voice)
{
    TB_ASSERT(source != NULL);
    return tb_audio_play_placed(audio, path, options, source, voice);
}

tb_audio_result tb_audio_move(tb_audio *audio, tb_mixer_voice voice,
                              const tb_spatial_source *source)
{
    TB_ASSERT(audio != NULL);
    TB_ASSERT(source != NULL);
    if (!tb_mixer_voice_active(audio->mixer, voice) || !tb_spatial_source_valid(source))
    {
        return tb_audio_fail(audio, TB_AUDIO_INVALID, "%s",
                             "a sound that has ended, or a source that cannot be placed");
    }
    audio->placed[voice.slot] =
        TB_LITERAL(tb_audio_placed){.serial = voice.serial, .source = *source};
    return TB_AUDIO_OK;
}

tb_audio_result tb_audio_set_listener(tb_audio *audio, const tb_spatial_listener *listener)
{
    TB_ASSERT(audio != NULL);
    TB_ASSERT(listener != NULL);
    if (!tb_spatial_listener_valid(listener))
    {
        return tb_audio_fail(audio, TB_AUDIO_INVALID, "%s",
                             "a listener needs two directions, forward and up, and finite numbers");
    }
    audio->listener = *listener;
    return TB_AUDIO_OK;
}

/* Put every sound that has a place where it is heard now. */
static void tb_audio_place_sounds(tb_audio *audio)
{
    for (size_t slot = 0; slot < audio->voice_limit; slot++)
    {
        tb_audio_placed *const placed = &audio->placed[slot];
        const tb_mixer_voice voice = {slot, placed->serial};
        if (placed->serial == 0)
        {
            continue;
        }
        const tb_mixer_place place =
            tb_spatial_place(&audio->listener, &placed->source, audio->format.channels);
        if (!tb_mixer_set_place(audio->mixer, voice, &place))
        {
            placed->serial = 0; /* It has ended. */
        }
    }
}

tb_audio_result tb_audio_stop(tb_audio *audio, tb_mixer_voice voice, double fade_seconds)
{
    TB_ASSERT(audio != NULL);
    if (!tb_audio_seconds_valid(fade_seconds) || !tb_mixer_voice_active(audio->mixer, voice))
    {
        return tb_audio_fail(audio, TB_AUDIO_INVALID, "%s",
                             "a sound that has ended, or a time below zero");
    }
    if (!tb_mixer_stop(audio->mixer, voice, tb_audio_frames_of(audio, fade_seconds)))
    {
        return tb_audio_fail(audio, TB_AUDIO_BUSY, "%s", "the mixer took no more commands");
    }
    return TB_AUDIO_OK;
}

tb_audio_result tb_audio_fade(tb_audio *audio, tb_mixer_voice voice, float gain, double seconds)
{
    TB_ASSERT(audio != NULL);
    if (!tb_audio_seconds_valid(seconds) || !(gain >= 0.0f && gain <= 1.0f) ||
        !tb_mixer_voice_active(audio->mixer, voice))
    {
        return tb_audio_fail(audio, TB_AUDIO_INVALID, "%s",
                             "a sound that has ended, a gain out of range, or a time below zero");
    }
    if (!tb_mixer_fade(audio->mixer, voice, gain, tb_audio_frames_of(audio, seconds)))
    {
        return tb_audio_fail(audio, TB_AUDIO_BUSY, "%s", "the mixer took no more commands");
    }
    return TB_AUDIO_OK;
}

/* ---------------------------------------------------------------------------
 * Volumes, pausing and a frame's work.
 * ------------------------------------------------------------------------- */

void tb_audio_follow_settings(tb_audio *audio, const tb_engine_settings *settings)
{
    TB_ASSERT(audio != NULL);
    audio->settings = settings;
    if (settings != NULL)
    {
        tb_mixer_apply_settings(audio->mixer, settings, audio->focused);
    }
}

void tb_audio_set_focused(tb_audio *audio, bool focused)
{
    TB_ASSERT(audio != NULL);
    audio->focused = focused;
}

void tb_audio_set_paused(tb_audio *audio, bool paused)
{
    TB_ASSERT(audio != NULL);
    audio->paused = paused;
    for (unsigned category = 0; category < TB_AUDIO_CATEGORY_COUNT; category++)
    {
        if ((audio->pause_categories & TB_AUDIO_CATEGORY_BIT(category)) != 0)
        {
            tb_mixer_set_bus_paused(audio->mixer, tb_audio_bus((tb_audio_category)category),
                                    paused);
        }
    }
}

/* Let time go by for a facade that nothing pulls frames from, so that its
 * sounds end and its music moves on as they would be heard to. */
static void tb_audio_pass_silently(tb_audio *audio, double seconds)
{
    const double most =
        seconds < TB_AUDIO_SILENT_MOST_SECONDS ? seconds : TB_AUDIO_SILENT_MOST_SECONDS;
    const double exact = most * (double)audio->format.sample_rate + audio->silent_remainder;
    size_t frames = (size_t)exact;

    audio->silent_remainder = exact - (double)frames;
    while (frames > 0)
    {
        const size_t block = frames < TB_AUDIO_SILENT_BLOCK ? frames : TB_AUDIO_SILENT_BLOCK;
        tb_mixer_render(audio->mixer, audio->scratch, block, audio->format.channels);
        /* What music needs is decoded as it is taken, as a device's pull is
         * followed by updates. */
        tb_audio_music_update(audio, 0.0);
        frames -= block;
    }
}

/* A device that is lost asks for nothing, and what plays would wait for it: sounds would keep their
 * voices, and all be heard at once when it comes back. */
static void tb_audio_pass_while_lost(tb_audio *audio, double seconds)
{
    const bool pulled = tb_platform_atomic_u32_exchange(&audio->pulled, 0) != 0;
    if (!audio->device_lost || pulled || tb_platform_atomic_u32_exchange(&audio->rendering, 1) != 0)
    {
        return;
    }
    tb_audio_pass_silently(audio, seconds);
    tb_platform_atomic_u32_store(&audio->rendering, 0);
}

void tb_audio_update(tb_audio *audio, double seconds)
{
    tb_audio_device_event event = TB_ZERO;

    TB_ASSERT(audio != NULL);
    TB_ASSERT(tb_audio_seconds_valid(seconds));
    if (audio->settings != NULL)
    {
        tb_mixer_apply_settings(audio->mixer, audio->settings, audio->focused);
    }
    while (audio->device != NULL && tb_audio_device_next_event(audio->device, &event))
    {
        audio->device_lost = event.type == TB_AUDIO_DEVICE_EVENT_LOST;
    }
    tb_audio_place_sounds(audio);
    tb_audio_music_update(audio, seconds);
    if (audio->output == TB_AUDIO_OUTPUT_SILENT)
    {
        tb_audio_pass_silently(audio, seconds);
    }
    else if (audio->output == TB_AUDIO_OUTPUT_DEVICE)
    {
        tb_audio_pass_while_lost(audio, seconds);
    }
    tb_audio_trim_cache(audio);
    tb_audio_trim_units(audio);
}

void tb_audio_render(tb_audio *audio, float *samples, size_t frame_count)
{
    TB_ASSERT(audio != NULL);
    TB_ASSERT(audio->output == TB_AUDIO_OUTPUT_OFFLINE);
    tb_mixer_render(audio->mixer, samples, frame_count, audio->format.channels);
}

void tb_audio_get_status(const tb_audio *audio, tb_audio_status *status)
{
    TB_ASSERT(audio != NULL);
    TB_ASSERT(status != NULL);
    *status = TB_LITERAL(tb_audio_status){.output = audio->output,
                                          .device_lost = audio->device_lost,
                                          .paused = audio->paused,
                                          .cached_sounds = audio->cached_count,
                                          .cached_bytes = audio->cached_bytes,
                                          .music_path = ""};
    tb_audio_music_status(audio, status);
}
