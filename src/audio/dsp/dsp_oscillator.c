/* Waves and noise of badger/dsp.h. A step or a corner between two samples is given the shape that a
 * limited band would, over the two samples before it and the two after: the wave is the plain one
 * and that difference. */
#include "dsp_internal.h"

#include "badger/assert.h"

#define TB_OSCILLATOR_LEAST_DUTY 0.01

/* How much of a step, rounded by a cubic B-spline, is made `ahead` frames before it: half at 0, and
 * none from 2. */
static double step_ahead(double ahead)
{
    if (ahead >= 2.0)
    {
        return 0.0;
    }
    if (ahead >= 1.0)
    {
        const double left = 2.0 - ahead;
        return left * left * left * left / 24.0;
    }
    return 0.5 + ahead * (ahead * ahead * (1.0 / 3.0 - ahead * 0.125) - 2.0 / 3.0);
}

/* The sum of step_ahead() from there on: what a corner adds. */
static double corner_ahead(double ahead)
{
    if (ahead >= 2.0)
    {
        return 0.0;
    }
    if (ahead >= 1.0)
    {
        const double left = 2.0 - ahead;
        return left * left * left * left * left / 120.0;
    }
    return 7.0 / 30.0 +
           ahead * (-0.5 + ahead * (1.0 / 3.0 + ahead * ahead * (ahead / 40.0 - 1.0 / 12.0)));
}

/* What to add, `phase` turns past a step up of 1, where a frame is `step` turns. The next step may
 * be as near as the last. */
static double round_step(double phase, double step)
{
    return step_ahead((1.0 - phase) / step) - step_ahead(phase / step);
}

/* What to add, `phase` turns past a corner whose slope grows by 1 a frame. */
static double round_corner(double phase, double step)
{
    return corner_ahead((1.0 - phase) / step) + corner_ahead(phase / step);
}

static double plain_triangle(double phase)
{
    if (phase < 0.25)
    {
        return 4.0 * phase;
    }
    return phase < 0.75 ? 2.0 - 4.0 * phase : 4.0 * phase - 4.0;
}

/* A wave at a phase. A `step` of 0 leaves it unrounded. */
static double wave_at(tb_wave wave, double duty, double phase, double step)
{
    switch (wave)
    {
    case TB_WAVE_SINE:
        return tb_dsp_sine_at(phase);
    case TB_WAVE_TRIANGLE:
        return step > 0.0
                   ? plain_triangle(phase) + 8.0 * step *
                                                 (round_corner(tb_dsp_turn(phase + 0.25), step) -
                                                  round_corner(tb_dsp_turn(phase + 0.75), step))
                   : plain_triangle(phase);
    case TB_WAVE_SAWTOOTH:
        return 2.0 * phase - 1.0 - (step > 0.0 ? 2.0 * round_step(phase, step) : 0.0);
    case TB_WAVE_SQUARE:
        return (phase < duty ? 1.0 : -1.0) +
               (step > 0.0
                    ? 2.0 * (round_step(phase, step) - round_step(tb_dsp_turn(phase - duty), step))
                    : 0.0);
    }
    return 0.0;
}

void tb_oscillator_render(tb_oscillator *oscillator, const tb_oscillator_desc *desc, float rate,
                          const float *scale, const float *shift, float *samples, size_t count)
{
    TB_ASSERT(oscillator != NULL);
    TB_ASSERT(desc != NULL);
    TB_ASSERT(samples != NULL || count == 0);
    const double frames = tb_dsp_within((double)rate, TB_DSP_MIN_RATE, TB_DSP_MAX_RATE);
    const double frequency = tb_dsp_within((double)desc->frequency, 0.0, frames);
    const double duty = desc->duty == 0.0f
                            ? 0.5
                            : tb_dsp_within((double)desc->duty, TB_OSCILLATOR_LEAST_DUTY,
                                            1.0 - TB_OSCILLATOR_LEAST_DUTY);
    double phase = tb_dsp_turn(tb_dsp_keep(oscillator->phase));
    double step = frequency / frames;
    /* Most pitches stay as they are for a while, and a division is what costs most here. */
    float scaled = 1.0f;
    for (size_t frame = 0; frame < count; frame++)
    {
        if (scale != NULL && scale[frame] != scaled)
        {
            scaled = scale[frame];
            step = tb_dsp_within(frequency * (double)scale[frame], 0.0, frames) / frames;
        }
        if (step >= 0.5)
        {
            samples[frame] = 0.0f;
        }
        else if (shift != NULL)
        {
            samples[frame] = (float)wave_at(
                desc->wave, duty, tb_dsp_turn(phase + tb_dsp_keep((double)shift[frame])), 0.0);
        }
        else
        {
            samples[frame] = (float)wave_at(desc->wave, duty, phase, step);
        }
        phase += step;
        phase = phase < 1.0 ? phase : phase - 1.0;
    }
    oscillator->phase = tb_dsp_turn(phase);
}

void tb_noise_start(tb_noise *noise, uint32_t seed)
{
    TB_ASSERT(noise != NULL);
    *noise = TB_LITERAL(tb_noise){.state = seed};
}

/* White noise with 3 dB an octave taken from it, by Paul Kellet's sum of one-pole filters: within
 * half a decibel from 10 Hz up at 44.1 kHz. */
static double pink(double *held, double white)
{
    static const double keep[6] = {0.99886, 0.99332, 0.96900, 0.86650, 0.55000, -0.7616};
    static const double take[6] = {0.0555179, 0.0750759, 0.1538520,
                                   0.3104856, 0.5329522, -0.0168980};
    double sum = held[6] + white * 0.5362;
    for (size_t pole = 0; pole < 6; pole++)
    {
        held[pole] = tb_dsp_keep(keep[pole] * held[pole] + white * take[pole]);
        sum += held[pole];
    }
    held[6] = white * 0.115926;
    return tb_dsp_within(sum * 0.11, -1.0, 1.0);
}

void tb_noise_render(tb_noise *noise, tb_noise_color color, float *samples, size_t count)
{
    TB_ASSERT(noise != NULL);
    TB_ASSERT(samples != NULL || count == 0);
    for (size_t frame = 0; frame < count; frame++)
    {
        const double white = tb_dsp_random_sample(&noise->state);
        samples[frame] = (float)(color == TB_NOISE_PINK ? pink(noise->pink, white) : white);
    }
}
