#include "mixer_internal.h"

#include "badger/assert.h"

#include <math.h>
#include <string.h>

static bool playing(const tb_mixer_track *track)
{
    return track->clip != NULL || track->stream != NULL || track->unit != NULL;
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
    if (track->unit != NULL)
    {
        (void)tb_platform_atomic_size_subtract(&track->unit->uses, 1);
        track->unit = NULL;
    }
    tb_platform_atomic_size_store(&slot->finished, track->handle.serial);
}

void tb_mixer_take_unit(tb_mixer *mixer, size_t bus)
{
    if (mixer->units[bus] != NULL)
    {
        (void)tb_platform_atomic_size_subtract(&mixer->units[bus]->uses, 1);
        mixer->units[bus] = NULL;
    }
}

static void ramp_to(tb_mixer_ramp *ramp, double target, size_t frames)
{
    ramp->target = target;
    ramp->left = frames;
    if (frames > 0)
    {
        ramp->step = (target - ramp->value) / (double)frames;
    }
    else
    {
        ramp->value = target;
    }
}

/* Go on by a frame; the value in it. */
static double ramp_next(tb_mixer_ramp *ramp)
{
    if (ramp->left > 0)
    {
        ramp->left--;
        ramp->value = ramp->left == 0 ? ramp->target : ramp->value + ramp->step;
    }
    return ramp->value;
}

/* A ramp of its own begins only where the target is another: the same one again leaves it be. */
static void ramp_toward(tb_mixer_ramp *ramp, double target, size_t frames)
{
    if (ramp->target != target)
    {
        ramp_to(ramp, target, frames);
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
    ramp_to(&slot->track.gain, (double)gain, frames);
    slot->track.stop_after_fade = stop;
}

static void set_balance(tb_mixer_track *track, float pan, size_t frames)
{
    ramp_to(&track->balance[0], pan > 0.0f ? 1.0 - (double)pan : 1.0, frames);
    ramp_to(&track->balance[1], pan < 0.0f ? 1.0 + (double)pan : 1.0, frames);
}

static float load_float(const tb_platform_atomic_u32 *from)
{
    const uint32_t bits = tb_platform_atomic_u32_load(from);
    float value = 0.0f;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

/* Whether a voice is held, by itself or with its bus. */
static bool is_held(const tb_mixer *mixer, const tb_mixer_track *track)
{
    return track->paused || tb_platform_atomic_u32_load(&mixer->paused[track->bus]) != 0 ||
           tb_platform_atomic_u32_load(&mixer->paused[TB_MIXER_MASTER]) != 0;
}

static void start_voice(tb_mixer *mixer, const tb_mixer_command *play)
{
    tb_mixer_slot *const slot = &mixer->slots[play->handle.slot];
    tb_mixer_track *const track = &slot->track;
    tb_mixer_finish(slot);
    *track = TB_LITERAL(tb_mixer_track){0};
    track->clip = play->clip;
    track->stream = play->stream;
    track->unit = play->unit;
    track->handle = play->handle;
    track->bus = play->desc.bus;
    track->pitch = (double)play->desc.pitch;
    track->place_pitch = (double)play->desc.place.pitch;
    set_balance(track, play->desc.pan, 0);
    ramp_to(&track->place[0], (double)play->desc.place.left, 0);
    ramp_to(&track->place[1], (double)play->desc.place.right, 0);
    ramp_to(&track->gain, (double)play->desc.gain, play->fade_frames);
    ramp_to(&track->held, is_held(mixer, track) ? 0.0 : 1.0, 0);
    const size_t now = tb_platform_atomic_size_load(&mixer->frame);
    track->wait = play->desc.start_frame > now ? play->desc.start_frame - now : 0;
    if (track->stream != NULL)
    {
        track->stream_read = tb_platform_atomic_size_load(&track->stream->read);
        track->stream_end = track->stream_read;
    }
    else if (play->desc.loop)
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
    case TB_MIXER_COMMAND_BUS_UNIT:
        tb_mixer_take_unit(mixer, (size_t)command->desc.bus);
        mixer->units[command->desc.bus] = command->unit;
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
        set_balance(&slot->track, command->desc.pan,
                    tb_platform_atomic_size_load(&mixer->smoothing));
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

/* Add a frame of a voice to its bus. Returns false once a fade that ends the voice is over. */
static bool add_frame(tb_mixer_track *track, double *output, const double *frame, uint32_t channels)
{
    const double gain = ramp_next(&track->gain) * ramp_next(&track->held);
    const double left = gain * ramp_next(&track->balance[0]) * ramp_next(&track->place[0]);
    const double right = gain * ramp_next(&track->balance[1]) * ramp_next(&track->place[1]);

    if (channels == 1)
    {
        output[0] += frame[0] * gain * track->place[0].value;
    }
    else
    {
        output[0] += frame[0] * left;
        output[1] += frame[1] * right;
    }
    const double others = fmin(track->place[0].value, track->place[1].value);
    for (uint32_t channel = 2; channel < channels; channel++)
    {
        output[channel] += frame[channel] * gain * others;
    }
    return !track->stop_after_fade || track->gain.left != 0;
}

/* Mix a frame of a clip. Returns whether the voice goes on. */
static bool mix_clip_frame(tb_mixer_track *track, double *output, uint32_t channels)
{
    double mixed[TB_AUDIO_DEVICE_MAX_CHANNELS] = {0};
    tb_mixer_cursor next = track->cursor;
    const size_t first = frame_at(track, track->cursor);
    advance(track, &next);
    const size_t second = ended(track, next) ? first : frame_at(track, next);
    for (uint32_t channel = 0; channel < channels; channel++)
    {
        const double from = (double)track->clip->samples[first * channels + channel];
        const double to = (double)track->clip->samples[second * channels + channel];
        mixed[channel] = from + (to - from) * track->fraction;
    }
    if (!add_frame(track, output, mixed, channels))
    {
        return false;
    }
    track->fraction += track->pitch * track->place_pitch;
    /* A pitch and a place's are at most 16 each, so even tiny sampler loops have bounded cost. */
    while (track->fraction >= 1.0)
    {
        track->fraction -= 1.0;
        track->cursor = next;
        if (ended(track, next))
        {
            return false;
        }
        advance(track, &next);
    }
    return true;
}

/* Mix a frame of a stream. A ring that is empty before its feeder said it ended is an underrun:
 * the frame is silent, and counted. Returns whether the voice goes on. */
static bool mix_stream_frame(tb_mixer_track *track, double *output, uint32_t channels)
{
    double mixed[TB_AUDIO_DEVICE_MAX_CHANNELS] = {0};
    tb_mixer_stream *const stream = track->stream;
    const size_t held = track->stream_end - track->stream_read;
    if (held == 0 && track->stream_ended)
    {
        return false;
    }
    if (held == 0)
    {
        if (!track->starving)
        {
            track->starving = true;
            (void)tb_platform_atomic_size_add(&stream->underruns, 1);
        }
        (void)tb_platform_atomic_size_add(&stream->starved, 1);
        return add_frame(track, output, mixed, channels);
    }
    const size_t first = track->stream_read % stream->size;
    const size_t second = held > 1 ? (track->stream_read + 1) % stream->size : first;
    track->starving = false;
    for (uint32_t channel = 0; channel < channels; channel++)
    {
        const double from = (double)stream->samples[first * channels + channel];
        const double to = (double)stream->samples[second * channels + channel];
        mixed[channel] = from + (to - from) * track->fraction;
    }
    track->fraction += track->pitch * track->place_pitch * stream->step;
    const double whole = floor(track->fraction);
    const size_t taken = (size_t)whole < held ? (size_t)whole : held;
    track->fraction -= whole;
    track->stream_read += taken;
    return add_frame(track, output, mixed, channels);
}

/* Whether a stream is read between its frames, at a speed the resampler takes. */
static bool is_resampled(const tb_mixer_track *track, double step)
{
    return (step != 1.0 || track->fraction != 0.0) && step <= TB_MIXER_RESAMPLED_MOST;
}

/* Mix frames of a stream that lie between its own, as many as its ring holds of them, which is at
 * least one. Returns how many it mixed. `goes_on` is set to whether the voice does. */
static size_t mix_resampled(tb_mixer *mixer, tb_mixer_track *track, double *output, size_t frames,
                            bool *goes_on)
{
    const uint32_t channels = mixer->format.channels;
    const tb_mixer_stream *const stream = track->stream;
    const double step = track->pitch * track->place_pitch * stream->step;
    const size_t held = track->stream_end - track->stream_read;
    const size_t reach = tb_resampler_reach(mixer->resampler, step);
    const size_t back = track->stream_read < reach ? track->stream_read : reach;
    size_t count = 1;
    TB_ASSERT(held != 0);
    while (count < frames && track->fraction + step * (double)count < (double)held)
    {
        count++;
    }
    const size_t last = (size_t)(track->fraction + step * (double)(count - 1));
    const size_t ahead = last + reach + 1 < held ? last + reach + 1 : held;
    TB_ASSERT(back + ahead <= TB_MIXER_RESAMPLED_FRAMES);
    for (uint32_t channel = 0; channel < channels; channel++)
    {
        double position = (double)back + track->fraction;
        for (size_t frame = 0; frame < back + ahead; frame++)
        {
            const size_t place = (track->stream_read - back + frame) % stream->size;
            mixer->read_ahead[frame] = stream->samples[place * channels + channel];
        }
        tb_resampler_render(mixer->resampler, mixer->read_ahead, back + ahead, &position, step,
                            &mixer->resampled[(size_t)channel * TB_MIXER_BLOCK], count);
    }
    *goes_on = true;
    for (size_t frame = 0; frame < count && *goes_on; frame++)
    {
        double mixed[TB_AUDIO_DEVICE_MAX_CHANNELS] = {0};
        for (uint32_t channel = 0; channel < channels; channel++)
        {
            mixed[channel] = (double)mixer->resampled[(size_t)channel * TB_MIXER_BLOCK + frame];
        }
        *goes_on = add_frame(track, &output[frame * channels], mixed, channels);
    }
    track->starving = false;
    track->fraction += step * (double)count;
    const double whole = floor(track->fraction);
    track->fraction -= whole;
    track->stream_read += (size_t)whole < held ? (size_t)whole : held;
    return count;
}

/* Call a unit on a block of samples, and let nothing through that is no sound. */
static void run_unit(const tb_mixer_unit *unit, float *samples, size_t frames)
{
    unit->render(unit->context, samples, frames, unit->channels);
    for (size_t index = 0; index < frames * unit->channels; index++)
    {
        if (!isfinite(samples[index]))
        {
            samples[index] = 0.0f;
        }
    }
}

/* Mix some frames of a unit. Returns whether the voice goes on. */
static bool mix_unit(tb_mixer *mixer, tb_mixer_track *track, double *output, size_t frames)
{
    const uint32_t channels = mixer->format.channels;
    memset(mixer->scratch, 0, frames * channels * sizeof(float));
    run_unit(track->unit, mixer->scratch, frames);
    for (size_t frame = 0; frame < frames; frame++)
    {
        double mixed[TB_AUDIO_DEVICE_MAX_CHANNELS] = {0};
        for (uint32_t channel = 0; channel < channels; channel++)
        {
            mixed[channel] = (double)mixer->scratch[frame * channels + channel];
        }
        if (!add_frame(track, &output[frame * channels], mixed, channels))
        {
            return false;
        }
    }
    return true;
}

/* Mix some frames of a stream. Returns whether the voice goes on. */
static bool mix_stream(tb_mixer *mixer, tb_mixer_track *track, double *output, size_t frames)
{
    const uint32_t channels = mixer->format.channels;
    const double step = track->pitch * track->place_pitch * track->stream->step;
    bool goes_on = true;
    for (size_t done = 0; done < frames && goes_on;)
    {
        double *const to = &output[done * channels];
        if (track->stream_read != track->stream_end && is_resampled(track, step))
        {
            done += mix_resampled(mixer, track, to, frames - done, &goes_on);
        }
        else
        {
            goes_on = mix_stream_frame(track, to, channels);
            done++;
        }
    }
    return goes_on;
}

/* Whether nothing about how loud a voice is changes from a frame to the next. */
static bool is_steady(const tb_mixer_track *track)
{
    return track->gain.left == 0 && track->held.left == 0 && track->balance[0].left == 0 &&
           track->balance[1].left == 0 && track->place[0].left == 0 && track->place[1].left == 0;
}

/* How many frames of a clip lie in a row from the cursor on, short of where it ends or turns. */
static size_t frames_in_a_row(const tb_mixer_track *track)
{
    const tb_mixer_cursor cursor = track->cursor;
    size_t end = track->clip->frames;
    if (cursor.looping && cursor.position < track->loop.start)
    {
        end = track->loop.start;
    }
    else if (cursor.looping)
    {
        end = track->loop.kind == TB_SOUND_LOOP_FORWARD ? track->loop.end : 0;
    }
    return cursor.position + 1 < end ? end - 1 - cursor.position : 0;
}

/* Mix frames of a clip that are as they were recorded and equally loud: what most voices are at
 * most times, in a fraction of the work. Returns how many there were, at most `frames`. */
static size_t mix_steady(const tb_mixer *mixer, tb_mixer_track *track, double *output,
                         size_t frames)
{
    const uint32_t channels = mixer->format.channels;
    if (!is_steady(track) || track->fraction != 0.0 || track->pitch * track->place_pitch != 1.0)
    {
        return 0;
    }
    const size_t row = frames_in_a_row(track);
    const size_t count = row < frames ? row : frames;
    const float *const from = &track->clip->samples[track->cursor.position * channels];
    const double gain = track->gain.value * track->held.value;
    double gains[TB_AUDIO_DEVICE_MAX_CHANNELS] = {0};
    for (uint32_t channel = 0; channel < channels; channel++)
    {
        gains[channel] = gain * fmin(track->place[0].value, track->place[1].value);
    }
    gains[0] = gain * track->place[0].value;
    if (channels >= 2)
    {
        gains[0] = gain * track->balance[0].value * track->place[0].value;
        gains[1] = gain * track->balance[1].value * track->place[1].value;
    }
    if (channels == 2)
    {
        const double left = gains[0];
        const double right = gains[1];
        for (size_t frame = 0; frame < count; frame++)
        {
            output[2 * frame] += (double)from[2 * frame] * left;
            output[2 * frame + 1] += (double)from[2 * frame + 1] * right;
        }
    }
    else
    {
        for (size_t index = 0; index < count * channels; index++)
        {
            output[index] += (double)from[index] * gains[index % channels];
        }
    }
    track->cursor.position += count;
    return count;
}

/* Mix some frames of a clip. Returns whether the voice goes on. */
static bool mix_clip(tb_mixer *mixer, tb_mixer_track *track, double *output, size_t frames)
{
    const uint32_t channels = mixer->format.channels;
    bool goes_on = true;
    for (size_t done = 0; done < frames && goes_on;)
    {
        done += mix_steady(mixer, track, &output[done * channels], frames - done);
        if (done < frames)
        {
            goes_on = mix_clip_frame(track, &output[done * channels], channels);
            done++;
        }
    }
    return goes_on;
}

/* Mix some frames of a voice to its bus. */
static void mix_voice(tb_mixer *mixer, tb_mixer_slot *slot, double *output, size_t frames)
{
    tb_mixer_track *const track = &slot->track;
    bool goes_on = false;
    if (track->unit != NULL)
    {
        goes_on = mix_unit(mixer, track, output, frames);
    }
    else if (track->stream != NULL)
    {
        goes_on = mix_stream(mixer, track, output, frames);
    }
    else
    {
        goes_on = mix_clip(mixer, track, output, frames);
    }
    if (!goes_on)
    {
        tb_mixer_finish(slot);
    }
}

/* Mix what sounds of a voice in a block: after it has waited, and until it is held. */
static void mix_slot(tb_mixer *mixer, tb_mixer_slot *slot, size_t frames)
{
    tb_mixer_track *const track = &slot->track;
    size_t from = 0;
    size_t count = frames;
    if (!playing(track))
    {
        return;
    }
    if (track->held.target == 0.0)
    {
        /* A voice that is being held plays only until its ramp is over, and one that waits waits.
         */
        count = track->wait != 0 ? 0 : (track->held.left < frames ? track->held.left : frames);
    }
    else if (track->wait != 0)
    {
        from = track->wait < frames ? track->wait : frames;
        track->wait -= from;
        count = frames - from;
    }
    if (count != 0)
    {
        mixer->heard[track->bus] = true;
        mix_voice(mixer, slot, &mixer->sums[track->bus][from * mixer->format.channels], count);
    }
}

/* Put a bus's unit to work on what is mixed in it. */
static void change_bus(tb_mixer *mixer, size_t bus, size_t frames)
{
    const size_t count = frames * mixer->format.channels;
    double *const sum = mixer->sums[bus];
    if (mixer->units[bus] == NULL)
    {
        return;
    }
    for (size_t index = 0; index < count; index++)
    {
        mixer->scratch[index] = (float)sum[index];
    }
    run_unit(mixer->units[bus], mixer->scratch, frames);
    for (size_t index = 0; index < count; index++)
    {
        sum[index] = (double)mixer->scratch[index];
    }
    mixer->heard[bus] = true;
}

/* Mix at most a block. */
static void mix_block(tb_mixer *mixer, float *samples, size_t frames)
{
    const uint32_t channels = mixer->format.channels;
    double *const master = mixer->sums[TB_MIXER_MASTER];
    for (size_t bus = 0; bus < TB_MIXER_BUS_COUNT; bus++)
    {
        memset(mixer->sums[bus], 0, frames * channels * sizeof(double));
        mixer->heard[bus] = false;
    }
    for (size_t slot = 0; slot < mixer->limit; slot++)
    {
        mix_slot(mixer, &mixer->slots[slot], frames);
    }
    for (size_t bus = 0; bus < TB_MIXER_MASTER; bus++)
    {
        const double *const sum = mixer->sums[bus];
        change_bus(mixer, bus, frames);
        for (size_t frame = 0; frame < frames; frame++)
        {
            const double level = ramp_next(&mixer->levels[bus]);
            for (uint32_t channel = 0; channel < channels && mixer->heard[bus]; channel++)
            {
                master[frame * channels + channel] += sum[frame * channels + channel] * level;
            }
        }
    }
    change_bus(mixer, TB_MIXER_MASTER, frames);
    for (size_t frame = 0; frame < frames; frame++)
    {
        const double level = ramp_next(&mixer->levels[TB_MIXER_MASTER]);
        for (uint32_t channel = 0; channel < channels; channel++)
        {
            const double value = master[frame * channels + channel] * level;
            samples[frame * channels + channel] =
                (float)(value < -1.0 ? -1.0 : (value > 1.0 ? 1.0 : value));
        }
    }
}

/* Take up what the control side set since the last render. */
static void take_settings(tb_mixer *mixer)
{
    const size_t smoothing = tb_platform_atomic_size_load(&mixer->smoothing);
    const bool first = tb_platform_atomic_size_load(&mixer->frame) == 0;
    for (size_t bus = 0; bus < TB_MIXER_BUS_COUNT; bus++)
    {
        ramp_toward(&mixer->levels[bus], (double)load_float(&mixer->volumes[bus]),
                    first ? 0 : smoothing);
    }
    for (size_t index = 0; index < mixer->limit; index++)
    {
        tb_mixer_slot *const slot = &mixer->slots[index];
        tb_mixer_track *const track = &slot->track;
        if (!playing(track))
        {
            continue;
        }
        ramp_toward(&track->held, is_held(mixer, track) ? 0.0 : 1.0, smoothing);
        if (tb_platform_atomic_size_load(&slot->place_serial) == track->handle.serial)
        {
            ramp_toward(&track->place[0], (double)load_float(&slot->place[0]), smoothing);
            ramp_toward(&track->place[1], (double)load_float(&slot->place[1]), smoothing);
            track->place_pitch = track->unit != NULL ? 1.0 : (double)load_float(&slot->place[2]);
        }
        if (track->stream != NULL)
        {
            /* What a stream holds is read once: its feeder cannot extend this callback's work,
             * and what it adds meanwhile is the next one's. */
            track->stream_ended = tb_platform_atomic_u32_load(&track->stream->ended) != 0;
            track->stream_end = tb_platform_atomic_size_load(&track->stream->write);
        }
    }
}

void tb_mixer_render(void *context, float *samples, size_t frame_count, uint32_t channels)
{
    tb_mixer *const mixer = (tb_mixer *)context;
    TB_ASSERT(mixer != NULL);
    TB_ASSERT(channels == mixer->format.channels);
    TB_ASSERT(frame_count == 0 || samples != NULL);
    TB_ASSERT(frame_count <= SIZE_MAX / sizeof(float) / channels);
    tb_mixer_drain(mixer);
    take_settings(mixer);
    for (size_t done = 0; done < frame_count;)
    {
        const size_t left = frame_count - done;
        const size_t frames = left < TB_MIXER_BLOCK ? left : TB_MIXER_BLOCK;
        mix_block(mixer, &samples[done * channels], frames);
        done += frames;
    }
    for (size_t slot = 0; slot < mixer->limit; slot++)
    {
        const tb_mixer_track *const track = &mixer->slots[slot].track;
        if (track->stream != NULL)
        {
            tb_platform_atomic_size_store(&track->stream->read, track->stream_read);
        }
    }
    (void)tb_platform_atomic_size_add(&mixer->frame, frame_count);
}
