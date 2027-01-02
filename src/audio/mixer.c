#include "mixer_internal.h"

#include "badger/assert.h"
#include "badger/engine_settings.h"
#include "badger/memory.h"

#include <math.h>
#include <string.h>

tb_mixer *tb_mixer_create(const tb_audio_format *format, size_t voice_limit,
                          const tb_allocator *allocator)
{
    TB_ASSERT(format != NULL);
    if (format->sample_rate < TB_AUDIO_DEVICE_MIN_RATE ||
        format->sample_rate > TB_AUDIO_DEVICE_MAX_RATE || format->channels == 0 ||
        format->channels > TB_AUDIO_DEVICE_MAX_CHANNELS || voice_limit == 0 ||
        voice_limit > SIZE_MAX / sizeof(tb_mixer_slot))
    {
        return NULL;
    }
    const tb_blocks blocks = tb_blocks_make(allocator);
    tb_mixer *const mixer = (tb_mixer *)tb_blocks_calloc(&blocks, 1, sizeof(*mixer));
    mixer->blocks = blocks;
    mixer->format = *format;
    mixer->limit = voice_limit;
    mixer->slots = (tb_mixer_slot *)tb_blocks_calloc(&blocks, voice_limit, sizeof(*mixer->slots));
    for (size_t index = 0; index < TB_MIXER_BUS_COUNT; index++)
    {
        tb_mixer_set_volume(mixer, (tb_mixer_bus)index, 1.0f);
        mixer->sums[index] = (double *)tb_blocks_calloc(
            &blocks, (size_t)TB_MIXER_BLOCK * format->channels, sizeof(double));
    }
    mixer->scratch = (float *)tb_blocks_calloc(&blocks, (size_t)TB_MIXER_BLOCK * format->channels,
                                               sizeof(float));
    return mixer;
}

void tb_mixer_destroy(tb_mixer *mixer)
{
    if (mixer == NULL)
    {
        return;
    }
    tb_mixer_drain(mixer);
    for (size_t slot = 0; slot < mixer->limit; slot++)
    {
        tb_mixer_finish(&mixer->slots[slot]);
    }
    for (size_t bus = 0; bus < TB_MIXER_BUS_COUNT; bus++)
    {
        tb_mixer_take_unit(mixer, bus);
    }
    /* The mixer is itself a block of its memory: a copy outlives it. */
    const tb_blocks blocks = mixer->blocks;
    for (size_t bus = 0; bus < TB_MIXER_BUS_COUNT; bus++)
    {
        tb_blocks_free(&blocks, mixer->sums[bus]);
    }
    tb_resampler_destroy(mixer->resampler);
    tb_blocks_free(&blocks, mixer->read_ahead);
    tb_blocks_free(&blocks, mixer->resampled);
    tb_blocks_free(&blocks, mixer->scratch);
    tb_blocks_free(&blocks, mixer->slots);
    tb_blocks_free(&blocks, mixer);
}

tb_sound_result tb_mixer_prepare_clip(const tb_mixer *mixer, const tb_sound *sound,
                                      tb_mixer_clip **clip)
{
    size_t byte_count = 0;
    const void *samples = NULL;
    tb_mixer_clip *prepared = NULL;
    TB_ASSERT(mixer != NULL);
    TB_ASSERT(sound != NULL);
    TB_ASSERT(clip != NULL);
    *clip = NULL;
    if (tb_sound_frame_count(sound) == 0)
    {
        return TB_SOUND_INVALID;
    }
    tb_sound *const copy = tb_sound_duplicate(sound, &mixer->blocks.allocator);
    tb_sound_result result = tb_sound_convert_format(copy, TB_SOUND_FORMAT_F32);
    if (result != TB_SOUND_OK)
    {
        goto cleanup;
    }
    result = tb_sound_convert_channels(copy, mixer->format.channels,
                                       tb_sound_default_channel_mask(mixer->format.channels));
    if (result != TB_SOUND_OK)
    {
        goto cleanup;
    }
    result = tb_sound_resample(copy, mixer->format.sample_rate);
    if (result != TB_SOUND_OK)
    {
        goto cleanup;
    }
    byte_count = 0;
    samples = tb_sound_samples(copy, &byte_count);
    prepared = (tb_mixer_clip *)tb_blocks_calloc(&mixer->blocks, 1, sizeof(*prepared));
    prepared->blocks = mixer->blocks;
    prepared->format = mixer->format;
    prepared->frames = tb_sound_frame_count(copy);
    prepared->samples =
        (float *)tb_blocks_calloc(&mixer->blocks, byte_count / sizeof(float), sizeof(float));
    memcpy(prepared->samples, samples, byte_count);
    for (size_t index = 0; index < byte_count / sizeof(float); index++)
    {
        if (!isfinite(prepared->samples[index]))
        {
            prepared->samples[index] = 0.0f;
        }
    }
    prepared->loop_count = tb_sound_loop_count(copy);
    for (size_t index = 0; index < prepared->loop_count; index++)
    {
        tb_sound_get_loop(copy, index, &prepared->loops[index]);
    }
    *clip = prepared;
cleanup:
    tb_sound_destroy(copy);
    return result;
}

bool tb_mixer_clip_destroy(tb_mixer_clip *clip)
{
    if (clip == NULL)
    {
        return true;
    }
    if (tb_platform_atomic_size_load(&clip->uses) != 0)
    {
        return false;
    }
    const tb_blocks blocks = clip->blocks;
    tb_blocks_free(&blocks, clip->samples);
    tb_blocks_free(&blocks, clip);
    return true;
}

bool tb_mixer_voice_active(const tb_mixer *mixer, tb_mixer_voice voice)
{
    TB_ASSERT(mixer != NULL);
    return voice.serial != 0 && voice.slot < mixer->limit &&
           mixer->slots[voice.slot].reserved == voice.serial &&
           tb_platform_atomic_size_load(&mixer->slots[voice.slot].finished) != voice.serial;
}

/* Whether a voice is taken before another is: for less priority, and then for age. */
static bool goes_before(const tb_mixer_slot *voice, const tb_mixer_slot *other)
{
    return voice->priority != other->priority ? voice->priority < other->priority
                                              : voice->reserved < other->reserved;
}

/* Prefer a free slot, then the oldest voice of those of the least priority, which is no more than
 * the new one's. Keep the outgoing voice for the duration of a crossfade. */
static size_t choose_slot(const tb_mixer *mixer, tb_mixer_voice keep, int priority)
{
    size_t oldest = mixer->limit;
    for (size_t slot = 0; slot < mixer->limit; slot++)
    {
        const tb_mixer_voice candidate = {slot, mixer->slots[slot].reserved};
        if (!tb_mixer_voice_active(mixer, candidate))
        {
            return slot;
        }
        if (candidate.serial == keep.serial || mixer->slots[slot].priority > priority)
        {
            continue;
        }
        if (oldest == mixer->limit || goes_before(&mixer->slots[slot], &mixer->slots[oldest]))
        {
            oldest = slot;
        }
    }
    return oldest;
}

/* Only the producer writes at the write cursor. Publish after copying the
 * entire command and taking its reference to what it plays. */
static bool enqueue(tb_mixer *mixer, const tb_mixer_command *command)
{
    const size_t write = tb_platform_atomic_size_load(&mixer->write);
    const size_t next = (write + 1) % TB_MIXER_COMMAND_SLOTS;
    if (next == tb_platform_atomic_size_load(&mixer->read))
    {
        return false;
    }
    if (command->clip != NULL)
    {
        (void)tb_platform_atomic_size_add(&command->clip->uses, 1);
    }
    if (command->stream != NULL)
    {
        (void)tb_platform_atomic_size_add(&command->stream->uses, 1);
    }
    if (command->unit != NULL)
    {
        (void)tb_platform_atomic_size_add(&command->unit->uses, 1);
    }
    mixer->commands[write] = *command;
    tb_platform_atomic_size_store(&mixer->write, next);
    return true;
}

static bool valid_gain(float gain)
{
    return gain >= 0.0f && gain <= 1.0f;
}

static bool valid_pan(float pan)
{
    return pan >= -1.0f && pan <= 1.0f;
}

static bool valid_pitch(float pitch)
{
    return pitch > 0.0f && pitch <= 16.0f;
}

static bool valid_place(const tb_mixer_place *place)
{
    return valid_gain(place->left) && valid_gain(place->right) && valid_pitch(place->pitch);
}

/* What a voice is to play: one of the three. */
typedef struct tb_mixer_played
{
    tb_mixer_clip *clip;
    tb_mixer_stream *stream;
    tb_mixer_unit *unit;
} tb_mixer_played;

/* Queue a play, in place of `old` or beside it while both fade. */
static tb_mixer_voice start(tb_mixer *mixer, tb_mixer_voice old, tb_mixer_played what,
                            const tb_mixer_play_desc *desc, size_t frames)
{
    tb_mixer_voice handle = {0};
    if ((unsigned)desc->bus >= TB_MIXER_MASTER || !valid_gain(desc->gain) ||
        !valid_pan(desc->pan) || !valid_pitch(desc->pitch) || !valid_place(&desc->place) ||
        mixer->serial == SIZE_MAX)
    {
        return handle;
    }
    if (!tb_mixer_voice_active(mixer, old))
    {
        old = TB_LITERAL(tb_mixer_voice){0};
    }
    const size_t slot =
        old.serial != 0 && frames == 0 ? old.slot : choose_slot(mixer, old, desc->priority);
    if (slot == mixer->limit)
    {
        return handle;
    }
    const tb_mixer_command play = {.kind = TB_MIXER_COMMAND_PLAY,
                                   .handle = {slot, mixer->serial + 1},
                                   .old = old,
                                   .clip = what.clip,
                                   .stream = what.stream,
                                   .unit = what.unit,
                                   .desc = *desc,
                                   .fade_frames = frames};
    if (enqueue(mixer, &play))
    {
        handle = play.handle;
        mixer->slots[slot].reserved = handle.serial;
        mixer->slots[slot].priority = desc->priority;
        mixer->serial = handle.serial;
    }
    return handle;
}

tb_mixer_voice tb_mixer_crossfade(tb_mixer *mixer, tb_mixer_voice old, tb_mixer_clip *clip,
                                  const tb_mixer_play_desc *desc, size_t frames)
{
    TB_ASSERT(mixer != NULL);
    TB_ASSERT(clip != NULL);
    TB_ASSERT(desc != NULL);
    if (clip->format.channels != mixer->format.channels ||
        clip->format.sample_rate != mixer->format.sample_rate ||
        (desc->loop && desc->loop_index != 0 && desc->loop_index >= clip->loop_count))
    {
        return TB_LITERAL(tb_mixer_voice){0};
    }
    return start(mixer, old, TB_LITERAL(tb_mixer_played){.clip = clip}, desc, frames);
}

tb_mixer_voice tb_mixer_play(tb_mixer *mixer, tb_mixer_clip *clip, const tb_mixer_play_desc *desc)
{
    return tb_mixer_crossfade(mixer, TB_LITERAL(tb_mixer_voice){0}, clip, desc, 0);
}

tb_mixer_voice tb_mixer_crossfade_stream(tb_mixer *mixer, tb_mixer_voice old,
                                         tb_mixer_stream *stream, const tb_mixer_play_desc *desc,
                                         size_t frames)
{
    TB_ASSERT(mixer != NULL);
    TB_ASSERT(stream != NULL);
    TB_ASSERT(desc != NULL);
    /* A ring has one reader: a stream that a voice plays, or is queued to
     * play, is not played again until that voice has finished. */
    if (stream->format.channels != mixer->format.channels || desc->loop ||
        tb_platform_atomic_size_load(&stream->uses) != 0)
    {
        return TB_LITERAL(tb_mixer_voice){0};
    }
    if (mixer->resampler == NULL)
    {
        /* The consumer reads these only for a stream, which is queued after them. */
        mixer->read_ahead =
            (float *)tb_blocks_calloc(&mixer->blocks, TB_MIXER_RESAMPLED_FRAMES, sizeof(float));
        mixer->resampled = (float *)tb_blocks_calloc(
            &mixer->blocks, (size_t)TB_MIXER_BLOCK * mixer->format.channels, sizeof(float));
        mixer->resampler = tb_resampler_create(TB_RESAMPLER_GOOD, &mixer->blocks.allocator);
        TB_ASSERT(tb_resampler_reach(mixer->resampler, TB_MIXER_RESAMPLED_MOST) <=
                  TB_MIXER_RESAMPLED_REACH);
    }
    return start(mixer, old, TB_LITERAL(tb_mixer_played){.stream = stream}, desc, frames);
}

tb_mixer_voice tb_mixer_play_stream(tb_mixer *mixer, tb_mixer_stream *stream,
                                    const tb_mixer_play_desc *desc)
{
    return tb_mixer_crossfade_stream(mixer, TB_LITERAL(tb_mixer_voice){0}, stream, desc, 0);
}

bool tb_mixer_fade(tb_mixer *mixer, tb_mixer_voice voice, float gain, size_t frames)
{
    const tb_mixer_command fade = {.kind = TB_MIXER_COMMAND_FADE,
                                   .handle = voice,
                                   .desc = {.gain = gain},
                                   .fade_frames = frames};
    return tb_mixer_voice_active(mixer, voice) && valid_gain(gain) && enqueue(mixer, &fade);
}

bool tb_mixer_stop(tb_mixer *mixer, tb_mixer_voice voice, size_t frames)
{
    const tb_mixer_command stop = {
        .kind = TB_MIXER_COMMAND_STOP, .handle = voice, .fade_frames = frames};
    return tb_mixer_voice_active(mixer, voice) && enqueue(mixer, &stop);
}

bool tb_mixer_pause(tb_mixer *mixer, tb_mixer_voice voice, bool paused)
{
    const tb_mixer_command pause = {
        .kind = paused ? TB_MIXER_COMMAND_PAUSE : TB_MIXER_COMMAND_RESUME, .handle = voice};
    return tb_mixer_voice_active(mixer, voice) && enqueue(mixer, &pause);
}

bool tb_mixer_set_pan(tb_mixer *mixer, tb_mixer_voice voice, float pan)
{
    const tb_mixer_command command = {
        .kind = TB_MIXER_COMMAND_PAN, .handle = voice, .desc = {.pan = pan}};
    return tb_mixer_voice_active(mixer, voice) && valid_pan(pan) && enqueue(mixer, &command);
}

bool tb_mixer_set_pitch(tb_mixer *mixer, tb_mixer_voice voice, float pitch)
{
    const tb_mixer_command command = {
        .kind = TB_MIXER_COMMAND_PITCH, .handle = voice, .desc = {.pitch = pitch}};
    return tb_mixer_voice_active(mixer, voice) && valid_pitch(pitch) && enqueue(mixer, &command);
}

void tb_mixer_set_smoothing(tb_mixer *mixer, size_t frames)
{
    TB_ASSERT(mixer != NULL);
    tb_platform_atomic_size_store(&mixer->smoothing, frames);
}

static void store_float(tb_platform_atomic_u32 *to, float value)
{
    uint32_t bits = 0;
    TB_STATIC_ASSERT(sizeof(bits) == sizeof(value), "Mixer levels require 32-bit float");
    memcpy(&bits, &value, sizeof(bits));
    tb_platform_atomic_u32_store(to, bits);
}

bool tb_mixer_set_place(tb_mixer *mixer, tb_mixer_voice voice, const tb_mixer_place *place)
{
    TB_ASSERT(mixer != NULL);
    TB_ASSERT(place != NULL);
    if (!tb_mixer_voice_active(mixer, voice) || !valid_place(place))
    {
        return false;
    }
    tb_mixer_slot *const slot = &mixer->slots[voice.slot];
    store_float(&slot->place[0], place->left);
    store_float(&slot->place[1], place->right);
    store_float(&slot->place[2], place->pitch);
    tb_platform_atomic_size_store(&slot->place_serial, voice.serial);
    return true;
}

size_t tb_mixer_frame(const tb_mixer *mixer)
{
    TB_ASSERT(mixer != NULL);
    return tb_platform_atomic_size_load(&mixer->frame);
}

/* ---------------------------------------------------------------------------
 * Units.
 * ------------------------------------------------------------------------- */

tb_mixer_unit *tb_mixer_unit_create(const tb_mixer *mixer, tb_audio_render_function *render,
                                    void *context)
{
    TB_ASSERT(mixer != NULL);
    TB_ASSERT(render != NULL);
    tb_mixer_unit *const unit = (tb_mixer_unit *)tb_blocks_calloc(&mixer->blocks, 1, sizeof(*unit));
    unit->blocks = mixer->blocks;
    unit->channels = mixer->format.channels;
    unit->render = render;
    unit->context = context;
    return unit;
}

bool tb_mixer_unit_destroy(tb_mixer_unit *unit)
{
    if (unit == NULL)
    {
        return true;
    }
    if (tb_platform_atomic_size_load(&unit->uses) != 0)
    {
        return false;
    }
    const tb_blocks blocks = unit->blocks;
    tb_blocks_free(&blocks, unit);
    return true;
}

static bool can_use_unit(const tb_mixer *mixer, const tb_mixer_unit *unit)
{
    return unit->channels == mixer->format.channels &&
           tb_platform_atomic_size_load(&unit->uses) == 0;
}

tb_mixer_voice tb_mixer_play_unit(tb_mixer *mixer, tb_mixer_unit *unit,
                                  const tb_mixer_play_desc *desc)
{
    TB_ASSERT(mixer != NULL);
    TB_ASSERT(unit != NULL);
    TB_ASSERT(desc != NULL);
    if (!can_use_unit(mixer, unit) || desc->loop || desc->pitch != 1.0f ||
        desc->place.pitch != 1.0f)
    {
        return TB_LITERAL(tb_mixer_voice){0};
    }
    return start(mixer, TB_LITERAL(tb_mixer_voice){0}, TB_LITERAL(tb_mixer_played){.unit = unit},
                 desc, 0);
}

bool tb_mixer_set_bus_unit(tb_mixer *mixer, tb_mixer_bus bus, tb_mixer_unit *unit)
{
    TB_ASSERT(mixer != NULL);
    TB_ASSERT((unsigned)bus < TB_MIXER_BUS_COUNT);
    const tb_mixer_command command = {
        .kind = TB_MIXER_COMMAND_BUS_UNIT, .unit = unit, .desc = {.bus = bus}};
    return (unit == NULL || can_use_unit(mixer, unit)) && enqueue(mixer, &command);
}

void tb_mixer_set_bus_paused(tb_mixer *mixer, tb_mixer_bus bus, bool paused)
{
    TB_ASSERT(mixer != NULL);
    TB_ASSERT((unsigned)bus < TB_MIXER_BUS_COUNT);
    tb_platform_atomic_u32_store(&mixer->paused[bus], paused ? 1u : 0u);
}

bool tb_mixer_bus_paused(const tb_mixer *mixer, tb_mixer_bus bus)
{
    TB_ASSERT(mixer != NULL);
    TB_ASSERT((unsigned)bus < TB_MIXER_BUS_COUNT);
    return tb_platform_atomic_u32_load(&mixer->paused[bus]) != 0;
}

void tb_mixer_get_format(const tb_mixer *mixer, tb_audio_format *format)
{
    TB_ASSERT(mixer != NULL);
    TB_ASSERT(format != NULL);
    *format = mixer->format;
}

/* ---------------------------------------------------------------------------
 * Streams.
 * ------------------------------------------------------------------------- */

tb_mixer_stream *tb_mixer_stream_create(const tb_mixer *mixer, uint32_t sample_rate,
                                        size_t capacity_frames)
{
    TB_ASSERT(mixer != NULL);
    if (sample_rate < TB_AUDIO_DEVICE_MIN_RATE || sample_rate > TB_AUDIO_DEVICE_MAX_RATE ||
        capacity_frames < 2 ||
        capacity_frames >
            SIZE_MAX / sizeof(float) / mixer->format.channels - TB_MIXER_RESAMPLED_REACH)
    {
        return NULL;
    }
    tb_mixer_stream *const stream =
        (tb_mixer_stream *)tb_blocks_calloc(&mixer->blocks, 1, sizeof(*stream));
    stream->blocks = mixer->blocks;
    stream->format = TB_LITERAL(tb_audio_format){sample_rate, mixer->format.channels};
    stream->step = (double)sample_rate / (double)mixer->format.sample_rate;
    stream->capacity = capacity_frames;
    stream->size = capacity_frames + TB_MIXER_RESAMPLED_REACH;
    stream->samples = (float *)tb_blocks_calloc(
        &mixer->blocks, stream->size * mixer->format.channels, sizeof(float));
    return stream;
}

bool tb_mixer_stream_destroy(tb_mixer_stream *stream)
{
    if (stream == NULL)
    {
        return true;
    }
    if (tb_platform_atomic_size_load(&stream->uses) != 0)
    {
        return false;
    }
    const tb_blocks blocks = stream->blocks;
    tb_blocks_free(&blocks, stream->samples);
    tb_blocks_free(&blocks, stream);
    return true;
}

size_t tb_mixer_stream_space(const tb_mixer_stream *stream)
{
    TB_ASSERT(stream != NULL);
    const size_t held =
        tb_platform_atomic_size_load(&stream->write) - tb_platform_atomic_size_load(&stream->read);
    return stream->capacity - held;
}

size_t tb_mixer_stream_write(tb_mixer_stream *stream, const float *frames, size_t frame_count)
{
    TB_ASSERT(stream != NULL);
    TB_ASSERT(frame_count == 0 || frames != NULL);
    const size_t channels = stream->format.channels;
    const size_t write = tb_platform_atomic_size_load(&stream->write);
    const size_t space = tb_mixer_stream_space(stream);
    const size_t count = frame_count < space ? frame_count : space;
    for (size_t frame = 0; frame < count; frame++)
    {
        float *const to = &stream->samples[((write + frame) % stream->size) * channels];
        for (size_t channel = 0; channel < channels; channel++)
        {
            const float sample = frames[frame * channels + channel];
            to[channel] = isfinite(sample) ? sample : 0.0f;
        }
    }
    /* Publish only whole frames, after they are in the ring. */
    tb_platform_atomic_size_store(&stream->write, write + count);
    return count;
}

void tb_mixer_stream_end(tb_mixer_stream *stream)
{
    TB_ASSERT(stream != NULL);
    tb_platform_atomic_u32_store(&stream->ended, 1u);
}

void tb_mixer_stream_get_status(const tb_mixer_stream *stream, tb_mixer_stream_status *status)
{
    TB_ASSERT(stream != NULL);
    TB_ASSERT(status != NULL);
    const size_t read = tb_platform_atomic_size_load(&stream->read);
    *status = TB_LITERAL(tb_mixer_stream_status){
        .sample_rate = stream->format.sample_rate,
        .channels = stream->format.channels,
        .capacity_frames = stream->capacity,
        .buffered_frames = tb_platform_atomic_size_load(&stream->write) - read,
        .played_frames = read,
        .underruns = tb_platform_atomic_size_load(&stream->underruns),
        .starved_frames = tb_platform_atomic_size_load(&stream->starved),
        .ended = tb_platform_atomic_u32_load(&stream->ended) != 0};
}

void tb_mixer_set_volume(tb_mixer *mixer, tb_mixer_bus bus, float gain)
{
    TB_ASSERT(mixer != NULL);
    TB_ASSERT((unsigned)bus < TB_MIXER_BUS_COUNT);
    TB_ASSERT(valid_gain(gain));
    store_float(&mixer->volumes[bus], gain);
}

void tb_mixer_apply_settings(tb_mixer *mixer, const tb_engine_settings *settings, bool focused)
{
    TB_ASSERT(settings != NULL);
    const bool mute = !focused && tb_setting_boolean(settings->audio.mute_when_unfocused);
    const float master = mute ? 0.0f : (float)tb_setting_number(settings->audio.master_volume);
    tb_mixer_set_volume(mixer, TB_MIXER_MASTER, master);
    tb_mixer_set_volume(mixer, TB_MIXER_EFFECTS,
                        (float)tb_setting_number(settings->audio.effects_volume));
    tb_mixer_set_volume(mixer, TB_MIXER_MUSIC,
                        (float)tb_setting_number(settings->audio.music_volume));
    tb_mixer_set_volume(mixer, TB_MIXER_AMBIENT,
                        (float)tb_setting_number(settings->audio.ambient_volume));
    tb_mixer_set_volume(mixer, TB_MIXER_VOICE,
                        (float)tb_setting_number(settings->audio.voice_volume));
    tb_mixer_set_volume(mixer, TB_MIXER_INTERFACE,
                        (float)tb_setting_number(settings->audio.interface_volume));
}
