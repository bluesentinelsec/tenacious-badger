/* `distortion`, `amplifier` and `crusher`: what bends a wave. Bending makes new tones, some of them
 * above what the rate can hold, so the first two work at a multiple of it. */
#include "effects_internal.h"

#include "badger/resampler.h"

#include <math.h>
#include <string.h>

#define MOST_FACTOR 8
#define MOST_LATENCY 64
#define DRIVE_TAIL 0.5f

static const char *const qualities[] = {"1x", "2x", "4x", "8x"};

#define TB_ROW_QUALITY(normal_)                                                                    \
    {.name = "quality",                                                                            \
     .unit = TB_SOUND_UNIT_CHOICE,                                                                 \
     .maximum = 3.0f,                                                                              \
     .normal = (normal_),                                                                          \
     .fixed = true,                                                                                \
     .choices = qualities,                                                                         \
     .doc = "The multiple of the rate it works at: higher is cleaner, dearer and later."}

static size_t latency_at(float quality)
{
    tb_oversampler oversampler = TB_ZERO;
    tb_oversampler_init(&oversampler, 1u << (unsigned)quality);
    return tb_oversampler_latency(&oversampler);
}

/* Of a sound that is the same on both sides, as most instruments' is, one side is worked out and
 * given to both. The other side's state is brought up to date once they differ. */
static bool is_same(const tb_effect_block *block)
{
    return memcmp(block->left, block->right, block->frames * sizeof(float)) == 0;
}

/* ------------------------------------------------------------------------- */

typedef enum distortion_parameter
{
    DISTORTION_SHAPE,
    DISTORTION_DRIVE,
    DISTORTION_TONE,
    DISTORTION_LEVEL,
    DISTORTION_MIX,
    DISTORTION_QUALITY,
    DISTORTION_COUNT
} distortion_parameter;

static const char *const shapes[] = {"soft", "tube", "hard", "fuzz", "fold"};

static const tb_sound_parameter distortion_parameters[DISTORTION_COUNT] = {
    {.name = "shape",
     .unit = TB_SOUND_UNIT_CHOICE,
     .maximum = 4.0f,
     .choices = shapes,
     .doc = "How it bends: gently, more on one side, at once, nearly square, or back on itself."},
    TB_ROW("drive", TB_SOUND_UNIT_DECIBELS, 0.0f, 60.0f, 12.0f, "How hard it is pushed."),
    TB_ROW("tone", TB_SOUND_UNIT_HERTZ, 200.0f, 20000.0f, 6000.0f, "What is above is softened."),
    TB_ROW("level", TB_SOUND_UNIT_DECIBELS, -60.0f, 12.0f, -6.0f, "How loud what leaves it is."),
    TB_ROW_MIX(1.0f),
    TB_ROW_QUALITY(2.0f),
};

typedef struct distortion_side
{
    tb_oversampler oversampler;
    tb_filter tone;
    tb_pole still; /* What does not move, as an uneven shape makes. */
    float dry[MOST_LATENCY];
    size_t next;
} distortion_side;

typedef struct distortion_state
{
    distortion_side sides[2];
    size_t latency;
    bool apart; /* The second side has a state of its own. */
} distortion_state;

static void distortion_start(const tb_effect_block *block)
{
    distortion_state *const state = (distortion_state *)block->state;
    const unsigned factor = 1u << (unsigned)block->parameters[DISTORTION_QUALITY];
    tb_oversampler_init(&state->sides[0].oversampler, factor);
    state->sides[1] = state->sides[0];
    state->latency = tb_oversampler_latency(&state->sides[0].oversampler);
}

static float shaped(int shape, float value)
{
    switch (shape)
    {
    case 0:
        return tb_effect_bend(value);
    case 1:
        /* A valve flattens one side before the other. */
        return value > 0.0f ? tb_effect_bend(value) : tb_effect_bend(0.6f * value) / 0.8f;
    case 2:
        return value > 1.0f ? 1.0f : (value < -1.0f ? -1.0f : value);
    case 3:
        return value / (0.25f + fabsf(value));
    default:
        return (float)tb_dsp_sine_at((double)value * 0.25);
    }
}

static void distort(distortion_side *side, const tb_effect_block *block, size_t latency,
                    float *samples)
{
    const float *const values = block->parameters;
    const unsigned factor = tb_oversampler_factor(&side->oversampler);
    const float drive = tb_dsp_gain(values[DISTORTION_DRIVE]);
    const float level = tb_dsp_gain(values[DISTORTION_LEVEL]);
    const int shape = (int)values[DISTORTION_SHAPE];
    const double still = tb_pole_share(8.0, (double)block->rate);
    const float most = block->rate * 0.45f;
    const tb_filter_desc tone = {
        .kind = TB_FILTER_LOW_PASS,
        .frequency = values[DISTORTION_TONE] < most ? values[DISTORTION_TONE] : most};
    float many[TB_EFFECT_MOST_FRAMES * MOST_FACTOR] = {0};
    float wet[TB_EFFECT_MOST_FRAMES] = {0};
    tb_oversampler_up(&side->oversampler, samples, many, block->frames);
    for (size_t index = 0; index < block->frames * factor; index++)
    {
        many[index] = shaped(shape, many[index] * drive);
    }
    tb_oversampler_down(&side->oversampler, many, wet, block->frames);
    for (size_t frame = 0; frame < block->frames; frame++)
    {
        wet[frame] -= (float)tb_pole_low(&side->still, (double)wet[frame], still);
    }
    tb_filter_render(&side->tone, &tone, block->rate, NULL, wet, wet, block->frames);
    for (size_t frame = 0; frame < block->frames; frame++)
    {
        side->dry[side->next] = samples[frame];
        const float dry = side->dry[(side->next + MOST_LATENCY - latency) % MOST_LATENCY];
        side->next = (side->next + 1) % MOST_LATENCY;
        samples[frame] = tb_effect_mix(dry, wet[frame] * level, values[DISTORTION_MIX]);
    }
}

static void distortion_process(const tb_effect_block *block)
{
    distortion_state *const state = (distortion_state *)block->state;
    if (!state->apart && is_same(block))
    {
        distort(&state->sides[0], block, state->latency, block->left);
        memcpy(block->right, block->left, block->frames * sizeof(float));
        return;
    }
    if (!state->apart)
    {
        state->sides[1] = state->sides[0];
        state->apart = true;
    }
    distort(&state->sides[0], block, state->latency, block->left);
    distort(&state->sides[1], block, state->latency, block->right);
}

static size_t distortion_latency(const float *parameters, float rate)
{
    (void)rate;
    return latency_at(parameters[DISTORTION_QUALITY]);
}

static float drive_tail(const float *parameters)
{
    (void)parameters;
    return DRIVE_TAIL;
}

const tb_effect_type *tb_effect_type_distortion(void)
{
    static const tb_effect_type type = {
        .name = "distortion",
        .label = "Distortion",
        .doc = "Bends a wave, from a little warmth to a broken radio.",
        .version = 1,
        .parameters = distortion_parameters,
        .parameter_count = DISTORTION_COUNT,
        .state_size = sizeof(distortion_state),
        .start = distortion_start,
        .process = distortion_process,
        .latency = distortion_latency,
        .tail = drive_tail,
    };
    return &type;
}

/* ------------------------------------------------------------------------- */

typedef enum amplifier_parameter
{
    AMPLIFIER_GAIN,
    AMPLIFIER_STAGES,
    AMPLIFIER_BASS,
    AMPLIFIER_MIDDLE,
    AMPLIFIER_TREBLE,
    AMPLIFIER_PRESENCE,
    AMPLIFIER_MASTER,
    AMPLIFIER_SAG,
    AMPLIFIER_GATE,
    AMPLIFIER_LEVEL,
    AMPLIFIER_QUALITY,
    AMPLIFIER_COUNT
} amplifier_parameter;

#define MOST_STAGES 4

static const tb_sound_parameter amplifier_parameters[AMPLIFIER_COUNT] = {
    TB_ROW("gain", TB_SOUND_UNIT_NONE, 0.0f, 1.0f, 0.4f, "How hard the first valves are pushed."),
    TB_ROW("stages", TB_SOUND_UNIT_COUNT, 1.0f, (float)MOST_STAGES, 2.0f,
           "How many valves one after another: 1 stays clean, and 4 is for solos."),
    TB_ROW("bass", TB_SOUND_UNIT_NONE, 0.0f, 1.0f, 0.5f, "The lows; they are as they came at 0.5."),
    TB_ROW("middle", TB_SOUND_UNIT_NONE, 0.0f, 1.0f, 0.5f, "The middle."),
    TB_ROW("treble", TB_SOUND_UNIT_NONE, 0.0f, 1.0f, 0.5f, "The highs."),
    TB_ROW("presence", TB_SOUND_UNIT_NONE, 0.0f, 1.0f, 0.3f, "The bite, above them."),
    TB_ROW("master", TB_SOUND_UNIT_NONE, 0.0f, 1.0f, 0.4f, "How hard the last valves are pushed."),
    TB_ROW("sag", TB_SOUND_UNIT_NONE, 0.0f, 1.0f, 0.3f,
           "How much the power gives way under a loud note, and comes back."),
    TB_ROW("gate", TB_SOUND_UNIT_DECIBELS, -90.0f, -20.0f, -90.0f,
           "What is softer than this going in is silenced; at -90, nothing is."),
    TB_ROW("level", TB_SOUND_UNIT_DECIBELS, -60.0f, 12.0f, -6.0f, "How loud what leaves it is."),
    TB_ROW_QUALITY(2.0f),
};

typedef struct amplifier_side
{
    tb_oversampler oversampler;
    tb_pole tight;
    tb_pole coupled[MOST_STAGES];
    tb_pole dull[MOST_STAGES];
    tb_filter bass;
    tb_filter middle;
    tb_filter treble;
    tb_filter presence;
    tb_pole still;
    double supply; /* How much the power gives, */
    double noise;  /* how loud what comes in is, */
    double open;   /* and how open the gate is. */
} amplifier_side;

typedef struct amplifier_state
{
    amplifier_side sides[2];
    bool apart;
} amplifier_state;

static void amplifier_start(const tb_effect_block *block)
{
    amplifier_state *const state = (amplifier_state *)block->state;
    tb_oversampler_init(&state->sides[0].oversampler,
                        1u << (unsigned)block->parameters[AMPLIFIER_QUALITY]);
    state->sides[0].open = 1.0;
    state->sides[1] = state->sides[0];
}

/* A valve at rest a little off its middle, so that it bends one side more than the other. */
static float valve(float value)
{
    const float rest = 0.18f;
    return tb_effect_bend(value + rest) - tb_effect_bend(rest);
}

static void gate_input(amplifier_side *side, const tb_effect_block *block, float *samples)
{
    const double threshold = (double)tb_dsp_gain(block->parameters[AMPLIFIER_GATE]);
    const double up = tb_effect_share(0.0005, (double)block->rate);
    const double down = tb_effect_share(0.04, (double)block->rate);
    for (size_t frame = 0; frame < block->frames; frame++)
    {
        const double level = fabs((double)samples[frame]);
        side->noise =
            tb_dsp_keep(side->noise + (level - side->noise) * (level > side->noise ? up : down));
        const double target = side->noise > threshold ? 1.0 : 0.0;
        side->open += (target - side->open) * (target > side->open ? up : down);
        samples[frame] *= (float)side->open;
    }
}

static void amplify_first(amplifier_side *side, const float *values, double rate, float *many,
                          size_t count)
{
    const int stages = (int)values[AMPLIFIER_STAGES];
    /* From what barely bends to 40 dB a valve, shared by however many there are. */
    const float push =
        tb_dsp_gain((values[AMPLIFIER_GAIN] * 46.0f + 2.0f) / (0.5f + 0.5f * (float)stages));
    const double tight = tb_pole_share(stages > 2 ? 140.0 : 70.0, rate);
    const double coupled = tb_pole_share(25.0, rate);
    const double dull = tb_pole_share(9000.0, rate);
    for (size_t index = 0; index < count; index++)
    {
        double value = (double)many[index];
        value -= tb_pole_low(&side->tight, value, tight);
        for (int stage = 0; stage < stages; stage++)
        {
            value = (double)valve((float)value * push);
            value -= tb_pole_low(&side->coupled[stage], value, coupled);
            value = tb_pole_low(&side->dull[stage], value, dull);
        }
        many[index] = (float)value;
    }
}

static void amplify_tone(amplifier_side *side, const float *values, float rate, float *many,
                         size_t count)
{
    const tb_filter_desc bass = {.kind = TB_FILTER_LOW_SHELF,
                                 .frequency = 180.0f,
                                 .gain = (values[AMPLIFIER_BASS] - 0.5f) * 24.0f};
    const tb_filter_desc middle = {.kind = TB_FILTER_PEAK,
                                   .frequency = 700.0f,
                                   .resonance = 0.6f,
                                   .gain = (values[AMPLIFIER_MIDDLE] - 0.5f) * 20.0f};
    const tb_filter_desc treble = {.kind = TB_FILTER_HIGH_SHELF,
                                   .frequency = 2600.0f,
                                   .gain = (values[AMPLIFIER_TREBLE] - 0.5f) * 24.0f};
    const tb_filter_desc presence = {.kind = TB_FILTER_PEAK,
                                     .frequency = 3900.0f,
                                     .resonance = 0.9f,
                                     .gain = values[AMPLIFIER_PRESENCE] * 10.0f};
    tb_filter_render(&side->bass, &bass, rate, NULL, many, many, count);
    tb_filter_render(&side->middle, &middle, rate, NULL, many, many, count);
    tb_filter_render(&side->treble, &treble, rate, NULL, many, many, count);
    tb_filter_render(&side->presence, &presence, rate, NULL, many, many, count);
}

static void amplify_last(amplifier_side *side, const float *values, double rate, float *many,
                         size_t count)
{
    const float push = tb_dsp_gain(values[AMPLIFIER_MASTER] * 30.0f - 6.0f);
    const double down = tb_effect_share(0.01, rate);
    const double up = tb_effect_share(0.12, rate);
    for (size_t index = 0; index < count; index++)
    {
        const float given = 1.0f / (1.0f + 1.5f * values[AMPLIFIER_SAG] * (float)side->supply);
        const float value = tb_effect_bend(many[index] * push * given);
        const double level = fabs((double)value);
        side->supply =
            tb_dsp_keep(side->supply + (level - side->supply) * (level > side->supply ? down : up));
        many[index] = value;
    }
}

static void amplify(amplifier_side *side, const tb_effect_block *block, float *samples)
{
    const float *const values = block->parameters;
    const unsigned factor = tb_oversampler_factor(&side->oversampler);
    const float rate = block->rate * (float)factor;
    const size_t count = block->frames * factor;
    const float level = tb_dsp_gain(values[AMPLIFIER_LEVEL]);
    const double still = tb_pole_share(8.0, (double)block->rate);
    float many[TB_EFFECT_MOST_FRAMES * MOST_FACTOR] = {0};
    if (values[AMPLIFIER_GATE] > -90.0f)
    {
        gate_input(side, block, samples);
    }
    tb_oversampler_up(&side->oversampler, samples, many, block->frames);
    amplify_first(side, values, (double)rate, many, count);
    amplify_tone(side, values, rate, many, count);
    amplify_last(side, values, (double)rate, many, count);
    tb_oversampler_down(&side->oversampler, many, samples, block->frames);
    for (size_t frame = 0; frame < block->frames; frame++)
    {
        samples[frame] -= (float)tb_pole_low(&side->still, (double)samples[frame], still);
        samples[frame] *= level;
    }
}

static void amplifier_process(const tb_effect_block *block)
{
    amplifier_state *const state = (amplifier_state *)block->state;
    if (!state->apart && is_same(block))
    {
        amplify(&state->sides[0], block, block->left);
        memcpy(block->right, block->left, block->frames * sizeof(float));
        return;
    }
    if (!state->apart)
    {
        state->sides[1] = state->sides[0];
        state->apart = true;
    }
    amplify(&state->sides[0], block, block->left);
    amplify(&state->sides[1], block, block->right);
}

static size_t amplifier_latency(const float *parameters, float rate)
{
    (void)rate;
    return latency_at(parameters[AMPLIFIER_QUALITY]);
}

const tb_effect_type *tb_effect_type_amplifier(void)
{
    static const tb_effect_type type = {
        .name = "amplifier",
        .label = "Guitar amplifier",
        .doc = "Valves, tone controls and a power stage that gives way; a cabinet comes after it.",
        .version = 1,
        .parameters = amplifier_parameters,
        .parameter_count = AMPLIFIER_COUNT,
        .state_size = sizeof(amplifier_state),
        .start = amplifier_start,
        .process = amplifier_process,
        .latency = amplifier_latency,
        .tail = drive_tail,
    };
    return &type;
}

/* ------------------------------------------------------------------------- */

typedef enum crusher_parameter
{
    CRUSHER_BITS,
    CRUSHER_RATE,
    CRUSHER_MIX,
    CRUSHER_COUNT
} crusher_parameter;

static const tb_sound_parameter crusher_parameters[CRUSHER_COUNT] = {
    TB_ROW("bits", TB_SOUND_UNIT_NONE, 1.0f, 16.0f, 8.0f, "How finely a sample is kept."),
    TB_ROW("rate", TB_SOUND_UNIT_HERTZ, 100.0f, 48000.0f, 11025.0f,
           "How many samples are kept a second; what folds back is part of it."),
    TB_ROW_MIX(1.0f),
};

typedef struct crusher_state
{
    double phase;
    float held[2];
} crusher_state;

static void crusher_process(const tb_effect_block *block)
{
    crusher_state *const state = (crusher_state *)block->state;
    const float *const values = block->parameters;
    const float steps = exp2f(values[CRUSHER_BITS] - 1.0f);
    const double step = (double)values[CRUSHER_RATE] / (double)block->rate;
    for (size_t frame = 0; frame < block->frames; frame++)
    {
        state->phase += step;
        if (state->phase >= 1.0)
        {
            state->phase = step >= 1.0 ? 0.0 : state->phase - 1.0;
            state->held[0] = floorf(block->left[frame] * steps + 0.5f) / steps;
            state->held[1] = floorf(block->right[frame] * steps + 0.5f) / steps;
        }
        block->left[frame] = tb_effect_mix(block->left[frame], state->held[0], values[CRUSHER_MIX]);
        block->right[frame] =
            tb_effect_mix(block->right[frame], state->held[1], values[CRUSHER_MIX]);
    }
}

static float crusher_tail(const float *parameters)
{
    return 2.0f / parameters[CRUSHER_RATE];
}

const tb_effect_type *tb_effect_type_crusher(void)
{
    static const tb_effect_type type = {
        .name = "crusher",
        .label = "Bit crusher",
        .doc = "Keeps fewer bits and fewer samples, as early machines did.",
        .version = 1,
        .parameters = crusher_parameters,
        .parameter_count = CRUSHER_COUNT,
        .state_size = sizeof(crusher_state),
        .process = crusher_process,
        .tail = crusher_tail,
    };
    return &type;
}
