/* Private to the engine: what the parts of badger/dsp.h share. */
#ifndef TB_DSP_INTERNAL_H
#define TB_DSP_INTERNAL_H

#include "badger/dsp.h"

#include <math.h>

/* A state below this is silence: far under the last bit of a 24-bit sample, and far above the
 * numbers that a processor is slow with. */
#define TB_DSP_TINY 1e-20
/* A state above this has run away. */
#define TB_DSP_HUGE 1e20

/* A state as it may be kept: what is tiny, huge or no number is silence. */
static inline double tb_dsp_keep(double value)
{
    const double size = fabs(value);
    return size > TB_DSP_TINY && size < TB_DSP_HUGE ? value : 0.0;
}

/* A parameter in its range. What is no number is the least. */
static inline double tb_dsp_within(double value, double least, double most)
{
    if (!(value > least))
    {
        return least;
    }
    return value < most ? value : most;
}

/* A sample rate that the filters and oscillators are sound at. */
static inline double tb_dsp_rate(float rate)
{
    return tb_dsp_within((double)rate, (double)TB_DSP_MIN_RATE, (double)TB_DSP_MAX_RATE);
}

/* A phase in turns brought into 0 up to 1. */
static inline double tb_dsp_turn(double phase)
{
    const double turned = phase - floor(phase);
    return turned < 1.0 ? turned : 0.0;
}

/* The next number of a sequence that repeats after 2^32 of them, from any seed. */
static inline uint32_t tb_dsp_random(uint32_t *state)
{
    uint32_t mixed = 0;
    *state += 0x9E3779B9u;
    mixed = *state;
    mixed = (mixed ^ (mixed >> 16)) * 0x85EBCA6Bu;
    mixed = (mixed ^ (mixed >> 13)) * 0xC2B2AE35u;
    return mixed ^ (mixed >> 16);
}

/* A random number from -1 up to 1. */
static inline double tb_dsp_random_sample(uint32_t *state)
{
    return (double)tb_dsp_random(state) * (1.0 / 2147483648.0) - 1.0;
}

#endif
