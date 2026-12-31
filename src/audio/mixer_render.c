#include "mixer_internal.h"

#include "badger/assert.h"

#include <math.h>
#include <string.h>

static bool playing(const tb_mixer_track *track)
{
    return track->clip != NULL || track->stream != NULL;
}

void tb_mixer_finish(tb_mixer_slot *slot)
{
    tb_mixer_track *const track = &slot->track;
    if (!playing(track))
    {
        return;
    }
    if (track->clip != NULL)
    {
        (void)tb_platform_atomic_size_subtract(&track->clip->uses, 1);
        track->clip = NULL;
    }
    if (track->stream != NULL)
    {
        /* What the voice took from the ring is the feeder's to refill. */
        tb_platform_atomic_size_store(&track->stream->read, track->stream_read);
        (void)tb_platform_atomic_size_subtract(&track->stream->uses, 1);
        track->stream = NULL;
    }
    tb_platform_atomic_size_store(&slot->finished, track->handle.serial);
}

static void fade_to(tb_mixer_track *track, double target, size_t frames, bool stop)
{
    track->target = target;
    track->fade_frames = frames;
    track->stop_after_fade = stop;
    if (frames > 0)
    {
        track->step = (target - track->gain) / (double)frames;
    }
    else
    {
        track->gain = target;
    }
}

/* The slot of a voice that is still playing, or NULL. */
static tb_mixer_slot *slot_of(tb_mixer *mixer, tb_mixer_voice voice)
{
    if (voice.serial == 0)
    {
        return NULL;
    }
    tb_mixer_slot *const slot = &mixer->slots[voice.slot];
    if (!playing(&slot->track) || slot->track.handle.serial != voice.serial)
    {
        return NULL;
    }
    return slot;
}

static void fade_voice(tb_mixer *mixer, tb_mixer_voice voice, float gain, size_t frames, bool stop)
{
    tb_mixer_slot *const slot = slot_of(mixer, voice);
    if (slot == NULL)
    {
        return;
    }
    if (stop && frames == 0)
    {
        tb_mixer_finish(slot);
        return;
    }
    fade_to(&slot->track, (double)gain, frames, stop);
}

static void set_balance(tb_mixer_track *track, float pan)
{
    track->balance[0] = pan > 0.0f ? 1.0 - (double)pan : 1.0;
    track->balance[1] = pan < 0.0f ? 1.0 + (double)pan : 1.0;
}

static void start_voice(tb_mixer *mixer, const tb_mixer_command *play)
{
    tb_mixer_slot *const slot = &mixer->slots[play->handle.slot];
    tb_mixer_track *const track = &slot->track;
    tb_mixer_finish(slot);
    *track = TB_LITERAL(tb_mixer_track){0};
    track->clip = play->clip;
    track->stream = play->stream;
    track->handle = play->handle;
    track->bus = play->desc.bus;
    track->pitch = (double)play->desc.pitch;
    set_balance(track, play->desc.pan);
    fade_to(track, (double)play->desc.gain, play->fade_frames, false);
    if (track->stream != NULL)
    {
        track->stream_read = tb_platform_atomic_size_load(&track->stream->read);
        track->stream_end = track->stream_read;
        return;
    }
    if (play->desc.loop)
    {
        track->loop = track->clip->loop_count != 0
                          ? track->clip->loops[play->desc.loop_index]
                          : TB_LITERAL(tb_sound_loop){.end = track->clip->frames,
                                                      .kind = TB_SOUND_LOOP_FORWARD};
        const size_t length = track->loop.end - track->loop.start;
        track->cycle =
            track->loop.kind == TB_SOUND_LOOP_PING_PONG && length > 1 ? 2 * (length - 1) : length;
        track->cursor.looping = true;
        track->cursor.remaining = track->loop.play_count;
    }
}

static void apply(tb_mixer *mixer, const tb_mixer_command *command)
{
    tb_mixer_slot *slot = NULL;
    switch (command->kind)
    {
    case TB_MIXER_COMMAND_PLAY:
        fade_voice(mixer, command->old, 0.0f, command->fade_frames, true);
        start_voice(mixer, command);
        return;
    case TB_MIXER_COMMAND_FADE:
        fade_voice(mixer, command->handle, command->desc.gain, command->fade_frames, false);
        return;
    case TB_MIXER_COMMAND_STOP:
        fade_voice(mixer, command->handle, 0.0f, command->fade_frames, true);
        return;
    case TB_MIXER_COMMAND_PAUSE:
    case TB_MIXER_COMMAND_RESUME:
    case TB_MIXER_COMMAND_PAN:
    case TB_MIXER_COMMAND_PITCH:
        break;
    }
    slot = slot_of(mixer, command->handle);
    if (slot == NULL)
    {
        return;
    }
    if (command->kind == TB_MIXER_COMMAND_PAN)
    {
        set_balance(&slot->track, command->desc.pan);
    }
    else if (command->kind == TB_MIXER_COMMAND_PITCH)
    {
        slot->track.pitch = (double)command->desc.pitch;
    }
    else
    {
        slot->track.paused = command->kind == TB_MIXER_COMMAND_PAUSE;
    }
}

void tb_mixer_drain(tb_mixer *mixer)
{
    size_t read = tb_platform_atomic_size_load(&mixer->read);
    /* Snapshot once. The producer cannot extend this callback's workload. */
    const size_t end = tb_platform_atomic_size_load(&mixer->write);
    while (read != end)
    {
        apply(mixer, &mixer->commands[read]);
        read = (read + 1) % TB_MIXER_COMMAND_SLOTS;
    }
    tb_platform_atomic_size_store(&mixer->read, read);
}

/* The cursor travels forwards in time through the intro, loop cycles and
 * tail. Map its position inside each cycle to the corresponding source frame. */
static size_t frame_at(const tb_mixer_track *track, tb_mixer_cursor cursor)
{
    const tb_sound_loop *const loop = &track->loop;
    if (!cursor.looping || cursor.position < loop->start)
    {
        return cursor.position;
    }
    const size_t offset = cursor.position - loop->start;
    if (loop->kind == TB_SOUND_LOOP_BACKWARD)
    {
        return loop->end - 1 - offset;
    }
    if (loop->kind == TB_SOUND_LOOP_PING_PONG && offset >= loop->end - loop->start)
    {
        return loop->start + (track->cycle - offset);
    }
    return cursor.position;
}

static void advance(const tb_mixer_track *track, tb_mixer_cursor *cursor)
{
    cursor->position++;
    if (cursor->looping && cursor->position == track->loop.start + track->cycle)
    {
        if (cursor->remaining == 1)
        {
            cursor->looping = false;
            cursor->position = track->loop.end;
        }
        else
        {
            if (cursor->remaining > 1)
            {
                cursor->remaining--;
            }
            cursor->position = track->loop.start;
        }
    }
}

static bool ended(const tb_mixer_track *track, tb_mixer_cursor cursor)
{
    return !cursor.looping && cursor.position >= track->clip->frames;
}

/* Advance a fade by one frame; the gain the frame is mixed at. */
static double next_gain(tb_mixer_track *track, double volume)
{
    if (track->fade_frames > 0)
    {
        track->fade_frames--;
        track->gain = track->fade_frames == 0 ? track->target : track->gain + track->step;
    }
    return volume * track->gain;
}

static void mix_frame(tb_mixer_slot *slot, double *output, uint32_t channels, double volume)
{
    tb_mixer_track *const track = &slot->track;
    tb_mixer_cursor next = track->cursor;
    const size_t first = frame_at(track, track->cursor);
    advance(track, &next);
    const size_t second = ended(track, next) ? first : frame_at(track, next);
    const double gain = next_gain(track, volume);
    for (uint32_t channel = 0; channel < channels; channel++)
    {
        const double left = (double)track->clip->samples[first * channels + channel];
        const double right = (double)track->clip->samples[second * channels + channel];
        const double sample = left + (right - left) * track->fraction;
        const double balance = channels >= 2 && channel < 2 ? track->balance[channel] : 1.0;
        output[channel] += sample * gain * balance;
    }
    if (track->stop_after_fade && track->fade_frames == 0)
    {
        tb_mixer_finish(slot);
        return;
    }
    track->fraction += track->pitch;
    /* Pitch is at most 16, so even tiny sampler loops have bounded cost. */
    while (track->fraction >= 1.0)
    {
        track->fraction -= 1.0;
        track->cursor = next;
        if (ended(track, next))
        {
            tb_mixer_finish(slot);
            return;
        }
        advance(track, &next);
    }
}

/* One output frame of a stream's voice. A ring that is empty before its
 * feeder said it ended is an underrun: the frame is silent, and counted. */
static void mix_stream_frame(tb_mixer_slot *slot, double *output, uint32_t channels, double volume)
{
    tb_mixer_track *const track = &slot->track;
    tb_mixer_stream *const stream = track->stream;
    const size_t held = track->stream_end - track->stream_read;
    const double gain = next_gain(track, volume);
    if (held == 0 && track->stream_ended)
    {
        tb_mixer_finish(slot);
        return;
    }
    if (held == 0)
    {
        if (!track->starving)
        {
            track->starving = true;
            (void)tb_platform_atomic_size_add(&stream->underruns, 1);
        }
        (void)tb_platform_atomic_size_add(&stream->starved, 1);
    }
    else
    {
        const size_t first = track->stream_read % stream->capacity;
        const size_t second = held > 1 ? (track->stream_read + 1) % stream->capacity : first;
        track->starving = false;
        for (uint32_t channel = 0; channel < channels; channel++)
        {
            const double left = (double)stream->samples[first * channels + channel];
            const double right = (double)stream->samples[second * channels + channel];
            const double sample = left + (right - left) * track->fraction;
            const double balance = channels >= 2 && channel < 2 ? track->balance[channel] : 1.0;
            output[channel] += sample * gain * balance;
        }
        track->fraction += track->pitch * stream->step;
        const double whole = floor(track->fraction);
        const size_t taken = (size_t)whole < held ? (size_t)whole : held;
        track->fraction -= whole;
        track->stream_read += taken;
    }
    if (track->stop_after_fade && track->fade_frames == 0)
    {
        tb_mixer_finish(slot);
    }
}

void tb_mixer_render(void *context, float *samples, size_t frame_count, uint32_t channels)
{
    tb_mixer *const mixer = (tb_mixer *)context;
    float volumes[TB_MIXER_BUS_COUNT] = {0};
    bool paused[TB_MIXER_BUS_COUNT] = {0};
    TB_ASSERT(mixer != NULL);
    TB_ASSERT(channels == mixer->format.channels);
    TB_ASSERT(frame_count == 0 || samples != NULL);
    TB_ASSERT(frame_count <= SIZE_MAX / sizeof(float) / channels);
    tb_mixer_drain(mixer);
    for (size_t index = 0; index < TB_MIXER_BUS_COUNT; index++)
    {
        const uint32_t bits = tb_platform_atomic_u32_load(&mixer->volumes[index]);
        memcpy(&volumes[index], &bits, sizeof(bits));
        paused[index] = tb_platform_atomic_u32_load(&mixer->paused[index]) != 0;
    }
    /* What each stream holds is read once: its feeder cannot extend this
     * callback's work, and what it adds meanwhile is the next block's. */
    for (size_t slot = 0; slot < mixer->limit; slot++)
    {
        tb_mixer_track *const track = &mixer->slots[slot].track;
        if (track->stream != NULL)
        {
            track->stream_end = tb_platform_atomic_size_load(&track->stream->write);
            track->stream_ended = tb_platform_atomic_u32_load(&track->stream->ended) != 0;
        }
    }
    for (size_t frame = 0; frame < frame_count; frame++)
    {
        double sum[TB_AUDIO_DEVICE_MAX_CHANNELS] = {0};
        for (size_t slot = 0; slot < mixer->limit; slot++)
        {
            tb_mixer_slot *const voice = &mixer->slots[slot];
            const tb_mixer_track *const track = &voice->track;
            if (!playing(track) || track->paused || paused[track->bus] || paused[TB_MIXER_MASTER])
            {
                continue;
            }
            if (track->stream != NULL)
            {
                mix_stream_frame(voice, sum, channels, (double)volumes[track->bus]);
            }
            else
            {
                mix_frame(voice, sum, channels, (double)volumes[track->bus]);
            }
        }
        for (uint32_t channel = 0; channel < channels; channel++)
        {
            double value = sum[channel] * (double)volumes[TB_MIXER_MASTER];
            if (value < -1.0)
            {
                value = -1.0;
            }
            else if (value > 1.0)
            {
                value = 1.0;
            }
            samples[frame * channels + channel] = (float)value;
        }
    }
    for (size_t slot = 0; slot < mixer->limit; slot++)
    {
        const tb_mixer_track *const track = &mixer->slots[slot].track;
        if (track->stream != NULL)
        {
            tb_platform_atomic_size_store(&track->stream->read, track->stream_read);
        }
    }
}
