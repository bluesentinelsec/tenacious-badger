/* Private to the engine: what its types of effect share. */
#ifndef TB_EFFECTS_EFFECTS_INTERNAL_H
#define TB_EFFECTS_EFFECTS_INTERNAL_H

#include "badger/dsp.h"
#include "badger/sound_effect.h"

#include "../audio/dsp/dsp_internal.h"

#define TB_TWO_PI 6.28318530717958648

/* Rows of parameters. */
#define TB_ROW(name_, unit_, minimum_, maximum_, normal_, doc_)                                    \
    {.name = (name_),                                                                              \
     .unit = (unit_),                                                                              \
     .minimum = (minimum_),                                                                        \
     .maximum = (maximum_),                                                                        \
     .normal = (normal_),                                                                          \
     .doc = (doc_)}
#define TB_ROW_MIX(normal_)                                                                        \
    TB_ROW("mix", TB_SOUND_UNIT_NONE, 0.0f, 1.0f, normal_,                                         \
           "How much of what leaves is changed: 0 is none of it, and 1 no sound as it was.")

/* The memory after a state of `size` bytes, where a type keeps what depends on the rate. */
static inline float *tb_effect_extra(const tb_effect_block *block, size_t size)
{
    return (float *)(void *)((unsigned char *)block->state + ((size + 15u) & ~(size_t)15u));
}

/* How much of its way something goes in a frame, to go most of it in some seconds. */
static inline double tb_effect_share(double seconds, double rate)
{
    return seconds * rate > 1.0 ? 1.0 - exp(-1.0 / (seconds * rate)) : 1.0;
}

static inline float tb_effect_mix(float dry, float wet, float mix)
{
    return dry + (wet - dry) * mix;
}

/* As the hyperbolic tangent, from the ratio of two polynomials: 1 from 3 up. */
static inline float tb_effect_bend(float value)
{
    const float held = value > 3.0f ? 3.0f : (value < -3.0f ? -3.0f : value);
    const float square = held * held;
    return held * (27.0f + square) / (27.0f + 9.0f * square);
}

/* A filter of one pole. */
typedef struct tb_pole
{
    double value;
} tb_pole;

/* What is below the frequency that `share` was made for. What is above it is the rest. */
static inline double tb_pole_low(tb_pole *pole, double sample, double share)
{
    pole->value = tb_dsp_keep(pole->value + (sample - pole->value) * share);
    return pole->value;
}

/* The share of a pole at a frequency. */
static inline double tb_pole_share(double frequency, double rate)
{
    return 1.0 - exp(-TB_TWO_PI * frequency / rate);
}

#endif
