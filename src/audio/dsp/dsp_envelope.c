/* What moves slowly in badger/dsp.h: envelopes, ramps and low-frequency oscillators. */
#include "dsp_internal.h"

#include "badger/assert.h"

#define TB_ENVELOPE_LONGEST 600.0
#define TB_ENVELOPE_MOST_CURVE 20.0
#define TB_ENVELOPE_LEAST_CURVE 0.01

/* Begin a stage that goes from the level there is to `target`. A frame's level is the last one
 * times `factor` and `step`, which passes through the target after exactly its frames. */
static void begin(tb_envelope *envelope, tb_envelope_stage stage, double target, float seconds,
                  double curve, float rate)
{
    const double frames = floor(tb_dsp_within((double)seconds, 0.0, TB_ENVELOPE_LONGEST) *
                                    tb_dsp_within((double)rate, TB_DSP_MIN_RATE, TB_DSP_MAX_RATE) +
                                0.5);
    const double bend = tb_dsp_within(curve, 0.0, TB_ENVELOPE_MOST_CURVE);
    envelope->stage = stage;
    envelope->target = target;
    envelope->left = (uint32_t)frames;
    envelope->factor = 1.0;
    envelope->step = 0.0;
    if (envelope->left == 0)
    {
        return;
    }
    if (bend < TB_ENVELOPE_LEAST_CURVE)
    {
        envelope->step = (target - envelope->level) / frames;
        return;
    }
    /* It falls toward a level past the target, and is stopped as it crosses it. */
    const double past = (target - envelope->level * exp(-bend)) / (1.0 - exp(-bend));
    envelope->factor = exp(-bend / frames);
    envelope->step = past * (1.0 - envelope->factor);
}

/* Go on to the stage after the one that ended. */
static void advance(tb_envelope *envelope, const tb_envelope_desc *desc, float rate)
{
    const double sustain = tb_dsp_within((double)desc->sustain, 0.0, 1.0);
    switch (envelope->stage)
    {
    case TB_ENVELOPE_DELAY:
        begin(envelope, TB_ENVELOPE_ATTACK, 1.0, desc->attack, 0.0, rate);
        return;
    case TB_ENVELOPE_ATTACK:
        begin(envelope, TB_ENVELOPE_HOLD, 1.0, desc->hold, 0.0, rate);
        return;
    case TB_ENVELOPE_HOLD:
        begin(envelope, TB_ENVELOPE_DECAY, sustain, desc->decay, (double)desc->curve, rate);
        return;
    case TB_ENVELOPE_DECAY:
        if (sustain > 0.0)
        {
            envelope->stage = TB_ENVELOPE_SUSTAIN;
            return;
        }
        break;
    case TB_ENVELOPE_IDLE:
    case TB_ENVELOPE_SUSTAIN:
    case TB_ENVELOPE_RELEASE:
        break;
    }
    *envelope = TB_LITERAL(tb_envelope){0};
}

void tb_envelope_start(tb_envelope *envelope, const tb_envelope_desc *desc, float rate)
{
    TB_ASSERT(envelope != NULL);
    TB_ASSERT(desc != NULL);
    envelope->level = tb_dsp_within(envelope->level, 0.0, 1.0);
    begin(envelope, TB_ENVELOPE_DELAY, envelope->level, desc->delay, 0.0, rate);
}

void tb_envelope_release(tb_envelope *envelope, const tb_envelope_desc *desc, float rate)
{
    TB_ASSERT(envelope != NULL);
    TB_ASSERT(desc != NULL);
    if (envelope->stage != TB_ENVELOPE_IDLE && envelope->stage != TB_ENVELOPE_RELEASE)
    {
        begin(envelope, TB_ENVELOPE_RELEASE, 0.0, desc->release, (double)desc->curve, rate);
    }
}

size_t tb_envelope_render(tb_envelope *envelope, const tb_envelope_desc *desc, float rate,
                          float *samples, size_t count)
{
    TB_ASSERT(envelope != NULL);
    TB_ASSERT(desc != NULL);
    TB_ASSERT(samples != NULL || count == 0);
    for (size_t frame = 0; frame < count; frame++)
    {
        while (envelope->left == 0 && envelope->stage != TB_ENVELOPE_SUSTAIN &&
               envelope->stage != TB_ENVELOPE_IDLE)
        {
            envelope->level = envelope->target;
            advance(envelope, desc, rate);
        }
        if (envelope->stage == TB_ENVELOPE_IDLE)
        {
            tb_dsp_clear(samples + frame, count - frame);
            return frame;
        }
        if (envelope->stage != TB_ENVELOPE_SUSTAIN)
        {
            envelope->left--;
            envelope->level = envelope->left == 0
                                  ? envelope->target
                                  : envelope->level * envelope->factor + envelope->step;
        }
        samples[frame] = (float)envelope->level;
    }
    return count;
}

void tb_ramp_set(tb_ramp *ramp, float value)
{
    TB_ASSERT(ramp != NULL);
    *ramp = TB_LITERAL(tb_ramp){.value = (double)value, .target = (double)value};
}

void tb_ramp_to(tb_ramp *ramp, float target, size_t frames)
{
    TB_ASSERT(ramp != NULL);
    if (frames == 0)
    {
        tb_ramp_set(ramp, target);
        return;
    }
    ramp->target = (double)target;
    ramp->step = (ramp->target - ramp->value) / (double)frames;
    ramp->left = frames;
}

static double next_of(tb_ramp *ramp)
{
    if (ramp->left > 0)
    {
        ramp->left--;
        ramp->value = ramp->left == 0 ? ramp->target : ramp->value + ramp->step;
    }
    return ramp->value;
}

void tb_ramp_render(tb_ramp *ramp, float *samples, size_t count)
{
    TB_ASSERT(ramp != NULL);
    TB_ASSERT(samples != NULL || count == 0);
    for (size_t frame = 0; frame < count; frame++)
    {
        samples[frame] = (float)next_of(ramp);
    }
}

void tb_ramp_apply(tb_ramp *ramp, float *samples, size_t count)
{
    size_t frame = 0;
    TB_ASSERT(ramp != NULL);
    TB_ASSERT(samples != NULL || count == 0);
    for (; frame < count && ramp->left > 0; frame++)
    {
        samples[frame] *= (float)next_of(ramp);
    }
    tb_dsp_scale(samples + frame, (float)ramp->value, count - frame);
}

void tb_lfo_start(tb_lfo *lfo, float phase, uint32_t seed)
{
    TB_ASSERT(lfo != NULL);
    *lfo = TB_LITERAL(tb_lfo){.phase = tb_dsp_turn(tb_dsp_keep((double)phase)), .random = seed};
}

static double movement_at(const tb_lfo *lfo, tb_lfo_wave wave, double phase)
{
    uint32_t random = lfo->random;
    switch (wave)
    {
    case TB_LFO_SINE:
        return tb_dsp_sine_at(phase);
    case TB_LFO_TRIANGLE:
        if (phase < 0.25)
        {
            return 4.0 * phase;
        }
        return phase < 0.75 ? 2.0 - 4.0 * phase : 4.0 * phase - 4.0;
    case TB_LFO_RISE:
        return 2.0 * phase - 1.0;
    case TB_LFO_FALL:
        return 1.0 - 2.0 * phase;
    case TB_LFO_SQUARE:
        return phase < 0.5 ? 1.0 : -1.0;
    case TB_LFO_RANDOM:
        return tb_dsp_random_sample(&random);
    }
    return 0.0;
}

void tb_lfo_render(tb_lfo *lfo, tb_lfo_wave wave, float frequency, float rate, float *samples,
                   size_t count)
{
    TB_ASSERT(lfo != NULL);
    TB_ASSERT(samples != NULL || count == 0);
    const double frames = tb_dsp_within((double)rate, TB_DSP_MIN_RATE, TB_DSP_MAX_RATE);
    const double step = tb_dsp_within((double)frequency, 0.0, 0.5 * frames) / frames;
    for (size_t frame = 0; frame < count; frame++)
    {
        samples[frame] = (float)movement_at(lfo, wave, lfo->phase);
        lfo->phase += step;
        if (lfo->phase >= 1.0)
        {
            lfo->phase -= 1.0;
            (void)tb_dsp_random(&lfo->random);
        }
    }
}
