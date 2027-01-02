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

/* The whole number below, as floor() gives it. A processor is asked for a whole number in one
 * instruction, where the C library is called for the other; what is too large for it is not. */
static inline double tb_dsp_floor(double value)
{
    if (!(fabs(value) < 4e15))
    {
        return floor(value);
    }
    const double whole = (double)(int64_t)value;
    return whole > value ? whole - 1.0 : whole;
}

/* A phase in turns brought into 0 up to 1. */
static inline double tb_dsp_turn(double phase)
{
    const double turned = phase - tb_dsp_floor(phase);
    return turned < 1.0 ? turned : 0.0;
}

/* tb_dsp_sine(), for what calls it for every frame. It has no branch, since which half of a turn a
 * phase is in is nothing that a processor can guess, and its terms are summed in pairs, so that few
 * of them wait for each other. */
static inline double tb_dsp_sine_at(double turns)
{
    const double x = turns - tb_dsp_floor(turns + 0.5);
    const double size = fabs(x);
    const double mirrored = 0.5 - size;
    /* The quarter about 0 holds every value the sine has. */
    const double near = (size < mirrored ? size : mirrored) * 6.283185307179586476925;
    const double squared = near * near;
    const double fourth = squared * squared;
    const double first = 1.0 - squared * (1.0 / 6.0);
    const double second = 1.0 / 120.0 - squared * (1.0 / 5040.0);
    const double third = 1.0 / 362880.0 - squared * (1.0 / 39916800.0);
    const double sine =
        near * (first + fourth * (second + fourth * (third + fourth * (1.0 / 6227020800.0))));
    return x < 0.0 ? -sine : sine;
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

/* tb_delay_line_write(), tb_delay_line_read() and tb_delay_line_read_between() for what the engine
 * renders with, a frame at a time: a call for each would cost more than it does. */
static inline void tb_dsp_line_write(tb_delay_line *line, float sample)
{
    line->samples[line->next] = (float)tb_dsp_keep((double)sample);
    line->next = line->next + 1 < line->capacity ? line->next + 1 : 0;
}

static inline float tb_dsp_line_read(const tb_delay_line *line, size_t delay)
{
    return line
        ->samples[line->next >= delay ? line->next - delay : line->next + line->capacity - delay];
}

static inline float tb_dsp_line_read_between(const tb_delay_line *line, double delay)
{
    const double within = tb_dsp_within(delay, 2.0, (double)line->capacity - 2.0);
    const size_t whole = (size_t)within;
    const double part = within - (double)whole;
    if (part == 0.0)
    {
        return tb_dsp_line_read(line, whole);
    }
    const double before = (double)tb_dsp_line_read(line, whole - 1);
    const double first = (double)tb_dsp_line_read(line, whole);
    const double second = (double)tb_dsp_line_read(line, whole + 1);
    const double after = (double)tb_dsp_line_read(line, whole + 2);
    const double slope = 0.5 * (second - before);
    const double bend = before - 2.5 * first + 2.0 * second - 0.5 * after;
    const double twist = 0.5 * (after - before) + 1.5 * (first - second);
    return (float)(first + part * (slope + part * (bend + part * twist)));
}

#endif
