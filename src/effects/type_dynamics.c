/* `compressor`, `limiter` and `gate`: loudness that answers to loudness. Both channels are turned
 * down by as much, so that nothing moves between them. */
#include "effects_internal.h"

#include <math.h>

/* The loudness of silence, in decibels. */
#define SILENCE (-120.0f)

static float level_of(const tb_effect_block *block, size_t frame)
{
    const float *const left = block->key_left != NULL ? block->key_left : block->left;
    const float *const right = block->key_right != NULL ? block->key_right : block->right;
    const float one = fabsf(left[frame]);
    const float other = fabsf(right[frame]);
    return one > other ? one : other;
}

static float decibels_of(float level)
{
    return level > 1e-6f ? 6.02059991f * log2f(level) : SILENCE;
}

static float gain_of(float decibels)
{
    return exp2f(decibels * (1.0f / 6.02059991f));
}

/* ------------------------------------------------------------------------- */

typedef enum compressor_parameter
{
    COMPRESSOR_THRESHOLD,
    COMPRESSOR_RATIO,
    COMPRESSOR_KNEE,
    COMPRESSOR_ATTACK,
    COMPRESSOR_RELEASE,
    COMPRESSOR_MAKEUP,
    COMPRESSOR_MIX,
    COMPRESSOR_COUNT
} compressor_parameter;

static const tb_sound_parameter compressor_parameters[COMPRESSOR_COUNT] = {
    TB_ROW("threshold", TB_SOUND_UNIT_DECIBELS, -60.0f, 0.0f, -18.0f, "Where it begins."),
    TB_ROW("ratio", TB_SOUND_UNIT_NONE, 1.0f, 30.0f, 3.0f,
           "How many decibels above it become one."),
    TB_ROW("knee", TB_SOUND_UNIT_DECIBELS, 0.0f, 24.0f, 6.0f, "How gradually it begins."),
    TB_ROW("attack", TB_SOUND_UNIT_SECONDS, 0.0f, 0.5f, 0.01f, "How long it takes to turn down."),
    TB_ROW("release", TB_SOUND_UNIT_SECONDS, 0.005f, 3.0f, 0.15f,
           "How long it takes to turn up again."),
    TB_ROW("makeup", TB_SOUND_UNIT_DECIBELS, 0.0f, 36.0f, 0.0f, "How much louder all of it is."),
    TB_ROW_MIX(1.0f),
};

typedef struct compressor_state
{
    double reduction; /* Decibels, from 0 down. */
} compressor_state;

static float reduction_for(const float *values, float level)
{
    const float over = level - values[COMPRESSOR_THRESHOLD];
    const float knee = values[COMPRESSOR_KNEE];
    const float slope = 1.0f / values[COMPRESSOR_RATIO] - 1.0f;
    if (over <= -0.5f * knee)
    {
        return 0.0f;
    }
    if (over < 0.5f * knee)
    {
        const float into = over + 0.5f * knee;
        return slope * into * into / (2.0f * knee);
    }
    return slope * over;
}

static void compressor_process(const tb_effect_block *block)
{
    compressor_state *const state = (compressor_state *)block->state;
    const float *const values = block->parameters;
    const double down = tb_effect_share((double)values[COMPRESSOR_ATTACK], (double)block->rate);
    const double up = tb_effect_share((double)values[COMPRESSOR_RELEASE], (double)block->rate);
    for (size_t frame = 0; frame < block->frames; frame++)
    {
        const double target = (double)reduction_for(values, decibels_of(level_of(block, frame)));
        const double away = target - state->reduction;
        state->reduction = tb_dsp_keep(state->reduction + away * (away < 0.0 ? down : up));
        const float gain =
            tb_effect_mix(1.0f, gain_of((float)state->reduction + values[COMPRESSOR_MAKEUP]),
                          values[COMPRESSOR_MIX]);
        block->left[frame] *= gain;
        block->right[frame] *= gain;
    }
}

const tb_effect_type *tb_effect_type_compressor(void)
{
    static const tb_effect_type type = {
        .name = "compressor",
        .label = "Compressor",
        .doc = "Turns down what is loud, so that the rest may be louder.",
        .version = 1,
        .parameters = compressor_parameters,
        .parameter_count = COMPRESSOR_COUNT,
        .state_size = sizeof(compressor_state),
        .keyed = true,
        .process = compressor_process,
    };
    return &type;
}

/* ------------------------------------------------------------------------- */

typedef enum limiter_parameter
{
    LIMITER_GAIN,
    LIMITER_CEILING,
    LIMITER_RELEASE,
    LIMITER_COUNT
} limiter_parameter;

static const tb_sound_parameter limiter_parameters[LIMITER_COUNT] = {
    TB_ROW("gain", TB_SOUND_UNIT_DECIBELS, -24.0f, 36.0f, 0.0f,
           "How much louder it is made first."),
    TB_ROW("threshold", TB_SOUND_UNIT_DECIBELS, -36.0f, 0.0f, -0.3f, "What nothing goes above."),
    TB_ROW("release", TB_SOUND_UNIT_SECONDS, 0.005f, 3.0f, 0.1f,
           "How long it takes to turn up again."),
};

/* It looks ahead by `window` frames less one. The gain a frame needs is known that long before the
 * frame leaves: the least of the gains needed in a window is held, and its average over another
 * window falls to it in time and without a corner. */
typedef struct limiter_state
{
    size_t window;
    size_t next;    /* Where this frame goes in the rings. */
    uint64_t count; /* Frames so far. */
    size_t head;    /* Of the falling minima, kept as a queue of frames, */
    size_t length;  /* and how many there are. */
    float held;     /* The least, on its way up again. */
    double sum;     /* Of `averaged`. */
    float *needed;  /* A window each. */
    float *minima;  /* As `needed`, each the least since the one before it. */
    uint64_t *when; /* The frames of those. */
    float *averaged;
    float *delayed[2];
} limiter_state;

static size_t limiter_window(float rate)
{
    return (size_t)(0.0015f * rate) + 1;
}

static size_t limiter_extra(float rate)
{
    return limiter_window(rate) * (5 * sizeof(float) + sizeof(uint64_t)) + sizeof(uint64_t);
}

static size_t limiter_latency(const float *parameters, float rate)
{
    (void)parameters;
    return limiter_window(rate) - 1;
}

static void limiter_start(const tb_effect_block *block)
{
    limiter_state *const state = (limiter_state *)block->state;
    float *const memory = tb_effect_extra(block, sizeof(*state));
    const size_t window = limiter_window(block->rate);
    state->window = window;
    state->held = 1.0f;
    state->when = (uint64_t *)(void *)memory;
    state->needed = (float *)(void *)(state->when + window);
    state->minima = state->needed + window;
    state->averaged = state->minima + window;
    state->delayed[0] = state->averaged + window;
    state->delayed[1] = state->delayed[0] + window;
    for (size_t index = 0; index < window; index++)
    {
        state->averaged[index] = 1.0f;
    }
    state->sum = (double)window;
}

/* A place in a ring, of one that is less than twice its size. */
static size_t wrapped(size_t place, size_t size)
{
    return place < size ? place : place - size;
}

/* The least gain needed in the last window, this frame's included. */
static float limiter_least(limiter_state *state, float needed)
{
    while (state->length > 0 && state->when[state->head] + state->window <= state->count)
    {
        state->head = wrapped(state->head + 1, state->window);
        state->length--;
    }
    while (state->length > 0 &&
           state->minima[wrapped(state->head + state->length - 1, state->window)] >= needed)
    {
        state->length--;
    }
    const size_t last = wrapped(state->head + state->length, state->window);
    state->minima[last] = needed;
    state->when[last] = state->count;
    state->length++;
    return state->minima[state->head];
}

static void limiter_process(const tb_effect_block *block)
{
    limiter_state *const state = (limiter_state *)block->state;
    const float *const values = block->parameters;
    const float gain = gain_of(values[LIMITER_GAIN]);
    const float ceiling = gain_of(values[LIMITER_CEILING]);
    const float up = (float)tb_effect_share((double)values[LIMITER_RELEASE], (double)block->rate);
    for (size_t frame = 0; frame < block->frames; frame++)
    {
        const size_t next = state->next;
        const size_t oldest = wrapped(next + 1, state->window);
        const float level = level_of(block, frame) * gain;
        const float least = limiter_least(state, level > ceiling ? ceiling / level : 1.0f);
        const float rising = state->held + (1.0f - state->held) * up;
        state->held = least < rising ? least : rising;
        state->sum += (double)state->held - (double)state->averaged[next];
        state->averaged[next] = state->held;
        if (next == 0)
        {
            /* What rounding adds up to is forgotten once a window. */
            state->sum = 0.0;
            for (size_t index = 0; index < state->window; index++)
            {
                state->sum += (double)state->averaged[index];
            }
        }
        const float turned = gain * (float)(state->sum / (double)state->window);
        state->delayed[0][next] = block->left[frame];
        state->delayed[1][next] = block->right[frame];
        block->left[frame] = (float)tb_dsp_within((double)(state->delayed[0][oldest] * turned),
                                                  (double)-ceiling, (double)ceiling);
        block->right[frame] = (float)tb_dsp_within((double)(state->delayed[1][oldest] * turned),
                                                   (double)-ceiling, (double)ceiling);
        state->next = oldest;
        state->count++;
    }
}

const tb_effect_type *tb_effect_type_limiter(void)
{
    static const tb_effect_type type = {
        .name = "limiter",
        .label = "Limiter",
        .doc = "Lets nothing above its threshold, and is heard as little as can be.",
        .version = 1,
        .parameters = limiter_parameters,
        .parameter_count = LIMITER_COUNT,
        .state_size = sizeof(limiter_state),
        .extra_size = limiter_extra,
        .start = limiter_start,
        .process = limiter_process,
        .latency = limiter_latency,
    };
    return &type;
}

/* ------------------------------------------------------------------------- */

typedef enum gate_parameter
{
    GATE_THRESHOLD,
    GATE_RANGE,
    GATE_ATTACK,
    GATE_HOLD,
    GATE_RELEASE,
    GATE_COUNT
} gate_parameter;

static const tb_sound_parameter gate_parameters[GATE_COUNT] = {
    TB_ROW("threshold", TB_SOUND_UNIT_DECIBELS, -90.0f, 0.0f, -50.0f, "What opens it."),
    TB_ROW("range", TB_SOUND_UNIT_DECIBELS, -90.0f, 0.0f, -80.0f,
           "How loud what it holds back still is."),
    TB_ROW("attack", TB_SOUND_UNIT_SECONDS, 0.0f, 0.5f, 0.001f, "How long it takes to open."),
    TB_ROW("hold", TB_SOUND_UNIT_SECONDS, 0.0f, 2.0f, 0.05f,
           "How long it stays open once it is soft."),
    TB_ROW("release", TB_SOUND_UNIT_SECONDS, 0.005f, 3.0f, 0.1f, "How long it takes to close."),
};

/* It closes this far below where it opens, so that it does not chatter about one level. */
#define GATE_CLOSES_BELOW 4.0f

typedef struct gate_state
{
    double gain;
    size_t left; /* Frames it stays open. */
    bool open;
} gate_state;

static void gate_process(const tb_effect_block *block)
{
    gate_state *const state = (gate_state *)block->state;
    const float *const values = block->parameters;
    const double floor_gain = (double)gain_of(values[GATE_RANGE]);
    const double opening = tb_effect_share((double)values[GATE_ATTACK], (double)block->rate);
    const double closing = tb_effect_share((double)values[GATE_RELEASE], (double)block->rate);
    for (size_t frame = 0; frame < block->frames; frame++)
    {
        const float level = decibels_of(level_of(block, frame));
        const float limit = values[GATE_THRESHOLD] - (state->open ? GATE_CLOSES_BELOW : 0.0f);
        if (level >= limit && level > SILENCE)
        {
            state->open = true;
            state->left = (size_t)(values[GATE_HOLD] * block->rate);
        }
        else if (state->left > 0)
        {
            state->left--;
        }
        else
        {
            state->open = false;
        }
        const double target = state->open ? 1.0 : floor_gain;
        state->gain += (target - state->gain) * (state->open ? opening : closing);
        block->left[frame] *= (float)state->gain;
        block->right[frame] *= (float)state->gain;
    }
}

static float gate_tail(const float *parameters)
{
    /* It keeps its time through a rest, and is closed by the end of it. */
    return parameters[GATE_HOLD] + 10.0f * parameters[GATE_RELEASE];
}

const tb_effect_type *tb_effect_type_gate(void)
{
    static const tb_effect_type type = {
        .name = "gate",
        .label = "Noise gate",
        .doc = "Silences what is soft, as the hum between notes is.",
        .version = 1,
        .parameters = gate_parameters,
        .parameter_count = GATE_COUNT,
        .state_size = sizeof(gate_state),
        .keyed = true,
        .process = gate_process,
        .tail = gate_tail,
    };
    return &type;
}
