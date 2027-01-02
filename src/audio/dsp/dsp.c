/* The numbers and the buffers of badger/dsp.h. */
#include "dsp_internal.h"

#include "badger/assert.h"

#include <string.h>

#define TB_DSP_TWO_PI 6.283185307179586476925

double tb_dsp_sine(double turns)
{
    double x = turns - floor(turns + 0.5);
    double squared = 0.0;
    /* The quarter about 0 holds every value the sine has. */
    if (x > 0.25)
    {
        x = 0.5 - x;
    }
    else if (x < -0.25)
    {
        x = -0.5 - x;
    }
    x *= TB_DSP_TWO_PI;
    squared = x * x;
    return x * (1.0 +
                squared * (-1.0 / 6.0 +
                           squared * (1.0 / 120.0 +
                                      squared * (-1.0 / 5040.0 +
                                                 squared * (1.0 / 362880.0 +
                                                            squared * (-1.0 / 39916800.0 +
                                                                       squared / 6227020800.0))))));
}

float tb_dsp_note_frequency(float note)
{
    return (float)(440.0 * pow(2.0, ((double)note - 69.0) / 12.0));
}

float tb_dsp_gain(float decibels)
{
    return decibels > -120.0f ? (float)pow(10.0, (double)decibels / 20.0) : 0.0f;
}

float tb_dsp_decibels(float gain)
{
    const double size = fabs((double)gain);
    return size > 1e-6 ? (float)(20.0 * log10(size)) : -120.0f;
}

float tb_dsp_beat_frequency(float beats, float tempo)
{
    return beats > 0.0f && tempo > 0.0f ? tempo / (60.0f * beats) : 0.0f;
}

void tb_dsp_clear(float *samples, size_t count)
{
    TB_ASSERT(samples != NULL || count == 0);
    if (count > 0)
    {
        memset(samples, 0, count * sizeof(*samples));
    }
}

void tb_dsp_mix(float *to, const float *from, float gain, size_t count)
{
    TB_ASSERT((to != NULL && from != NULL) || count == 0);
    for (size_t frame = 0; frame < count; frame++)
    {
        to[frame] += from[frame] * gain;
    }
}

void tb_dsp_scale(float *samples, float gain, size_t count)
{
    TB_ASSERT(samples != NULL || count == 0);
    for (size_t frame = 0; frame < count; frame++)
    {
        samples[frame] *= gain;
    }
}

void tb_dsp_multiply(float *samples, const float *by, size_t count)
{
    TB_ASSERT((samples != NULL && by != NULL) || count == 0);
    for (size_t frame = 0; frame < count; frame++)
    {
        samples[frame] *= by[frame];
    }
}

float tb_dsp_peak(const float *samples, size_t count)
{
    float peak = 0.0f;
    TB_ASSERT(samples != NULL || count == 0);
    for (size_t frame = 0; frame < count; frame++)
    {
        const float size = fabsf(samples[frame]);
        peak = size > peak ? size : peak;
    }
    return peak;
}

size_t tb_dsp_clean(float *samples, size_t count)
{
    size_t cleaned = 0;
    TB_ASSERT(samples != NULL || count == 0);
    for (size_t frame = 0; frame < count; frame++)
    {
        if (!isfinite(samples[frame]))
        {
            samples[frame] = 0.0f;
            cleaned++;
        }
    }
    return cleaned;
}

void tb_dsp_mix_channel(float *frames, size_t channels, size_t channel, const float *from,
                        float gain, size_t count)
{
    TB_ASSERT((frames != NULL && from != NULL) || count == 0);
    TB_ASSERT(channel < channels);
    for (size_t frame = 0; frame < count; frame++)
    {
        frames[frame * channels + channel] += from[frame] * gain;
    }
}
