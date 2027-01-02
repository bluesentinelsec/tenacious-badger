/* `chorus`, `flanger`, `phaser` and `tremolo`: what a slow oscillator moves. */
#include "effects_internal.h"

#include <math.h>

#define MOVEMENT_TAIL 0.2f

#define TB_ROW_RATE(normal_)                                                                       \
    TB_ROW("rate", TB_SOUND_UNIT_HERTZ, 0.01f, 20.0f, normal_, "How fast it moves.")
#define TB_ROW_SPREAD(normal_)                                                                     \
    TB_ROW("spread", TB_SOUND_UNIT_NONE, 0.0f, 1.0f, normal_,                                      \
           "How far the right side is behind the left: 1 is half a turn.")

/* The share of 1 that a sine of some turns is at: 0 at its lowest. */
static double swing_at(double turns)
{
    return 0.5 + 0.5 * tb_dsp_sine_at(turns);
}

/* ------------------------------------------------------------------------- */

typedef enum chorus_parameter
{
    CHORUS_RATE,
    CHORUS_DEPTH,
    CHORUS_VOICES,
    CHORUS_SPREAD,
    CHORUS_MIX,
    CHORUS_COUNT
} chorus_parameter;

#define CHORUS_MOST_VOICES 6
#define CHORUS_NEAREST 0.008f
#define CHORUS_DEEPEST 0.012f

static const tb_sound_parameter chorus_parameters[CHORUS_COUNT] = {
    TB_ROW_RATE(0.8f),
    TB_ROW("depth", TB_SOUND_UNIT_NONE, 0.0f, 1.0f, 0.3f, "How far each voice strays."),
    TB_ROW("voices", TB_SOUND_UNIT_COUNT, 1.0f, (float)CHORUS_MOST_VOICES, 3.0f,
           "How many there are beside the sound."),
    TB_ROW_SPREAD(0.5f),
    TB_ROW_MIX(0.5f),
};

/* Two lines of the near past, and where in its turn what moves through them is. */
typedef struct moving_lines
{
    tb_delay_line lines[2];
    double phase;
} moving_lines;

static size_t chorus_extra(float rate)
{
    return 2 * ((size_t)((CHORUS_NEAREST + CHORUS_DEEPEST) * rate) + 8) * sizeof(float);
}

static void chorus_start(const tb_effect_block *block)
{
    moving_lines *const state = (moving_lines *)block->state;
    float *const memory = tb_effect_extra(block, sizeof(*state));
    const size_t capacity = chorus_extra(block->rate) / (2 * sizeof(float));
    tb_delay_line_init(&state->lines[0], memory, capacity);
    tb_delay_line_init(&state->lines[1], memory + capacity, capacity);
}

static void chorus_process(const tb_effect_block *block)
{
    moving_lines *const state = (moving_lines *)block->state;
    const float *const values = block->parameters;
    const size_t voices = (size_t)values[CHORUS_VOICES];
    const double step = (double)(values[CHORUS_RATE] / block->rate);
    const double nearest = (double)(CHORUS_NEAREST * block->rate);
    const double depth = (double)(CHORUS_DEEPEST * values[CHORUS_DEPTH] * block->rate);
    const double behind = 0.5 * (double)values[CHORUS_SPREAD];
    const double level = 1.0 / sqrt((double)voices);
    float *const sides[2] = {block->left, block->right};
    /* Each voice is some of a turn from the first, and the sine of a sum is made of the sines of
     * its parts: two a frame are enough for all. */
    double sines[2][CHORUS_MOST_VOICES] = {{0.0}};
    double cosines[2][CHORUS_MOST_VOICES] = {{0.0}};
    for (size_t index = 0; index < voices; index++)
    {
        for (size_t side = 0; side < 2; side++)
        {
            const double away = (double)index / (double)voices + (side == 1 ? behind : 0.0);
            sines[side][index] = tb_dsp_sine_at(away);
            cosines[side][index] = tb_dsp_sine_at(away + 0.25);
        }
    }
    for (size_t frame = 0; frame < block->frames; frame++)
    {
        const double sine = tb_dsp_sine_at(state->phase);
        const double cosine = tb_dsp_sine_at(state->phase + 0.25);
        for (size_t side = 0; side < 2; side++)
        {
            double sum = 0.0;
            tb_dsp_line_write(&state->lines[side], sides[side][frame]);
            for (size_t index = 0; index < voices; index++)
            {
                const double swing =
                    0.5 + 0.5 * (sine * cosines[side][index] + cosine * sines[side][index]);
                sum +=
                    (double)tb_dsp_line_read_between(&state->lines[side], nearest + depth * swing);
            }
            sides[side][frame] =
                tb_effect_mix(sides[side][frame], (float)(sum * level), values[CHORUS_MIX]);
        }
        state->phase = tb_dsp_turn(state->phase + step);
    }
}

static float movement_tail(const float *parameters)
{
    (void)parameters;
    return MOVEMENT_TAIL;
}

const tb_effect_type *tb_effect_type_chorus(void)
{
    static const tb_effect_type type = {
        .name = "chorus",
        .label = "Chorus",
        .doc = "Several of a sound at once, none quite in tune or in time.",
        .version = 1,
        .parameters = chorus_parameters,
        .parameter_count = CHORUS_COUNT,
        .state_size = sizeof(moving_lines),
        .extra_size = chorus_extra,
        .start = chorus_start,
        .process = chorus_process,
        .tail = movement_tail,
    };
    return &type;
}

/* ------------------------------------------------------------------------- */

typedef enum flanger_parameter
{
    FLANGER_RATE,
    FLANGER_DEPTH,
    FLANGER_DELAY,
    FLANGER_FEEDBACK,
    FLANGER_SPREAD,
    FLANGER_MIX,
    FLANGER_COUNT
} flanger_parameter;

#define FLANGER_MOST_DELAY 0.01f

static const tb_sound_parameter flanger_parameters[FLANGER_COUNT] = {
    TB_ROW_RATE(0.25f),
    TB_ROW("depth", TB_SOUND_UNIT_NONE, 0.0f, 1.0f, 0.8f,
           "How much of its delay it moves through."),
    TB_ROW("delay", TB_SOUND_UNIT_SECONDS, 0.0002f, FLANGER_MOST_DELAY, 0.004f,
           "How far behind the sound its echo is, at the most."),
    TB_ROW("feedback", TB_SOUND_UNIT_NONE, -0.95f, 0.95f, 0.5f,
           "How much of the echo goes round again; below 0, upside down."),
    TB_ROW_SPREAD(0.25f),
    TB_ROW_MIX(0.5f),
};

static size_t flanger_extra(float rate)
{
    return 2 * ((size_t)(FLANGER_MOST_DELAY * rate) + 8) * sizeof(float);
}

static void flanger_start(const tb_effect_block *block)
{
    moving_lines *const state = (moving_lines *)block->state;
    float *const memory = tb_effect_extra(block, sizeof(*state));
    const size_t capacity = flanger_extra(block->rate) / (2 * sizeof(float));
    tb_delay_line_init(&state->lines[0], memory, capacity);
    tb_delay_line_init(&state->lines[1], memory + capacity, capacity);
}

static void flanger_process(const tb_effect_block *block)
{
    moving_lines *const state = (moving_lines *)block->state;
    const float *const values = block->parameters;
    const double step = (double)(values[FLANGER_RATE] / block->rate);
    const double longest = (double)(values[FLANGER_DELAY] * block->rate);
    const double behind = 0.5 * (double)values[FLANGER_SPREAD];
    float *const sides[2] = {block->left, block->right};
    for (size_t frame = 0; frame < block->frames; frame++)
    {
        for (size_t side = 0; side < 2; side++)
        {
            const double turns = state->phase + (side == 1 ? behind : 0.0);
            const double delay = longest * (1.0 - (double)values[FLANGER_DEPTH] * swing_at(turns));
            const float echo = tb_dsp_line_read_between(
                &state->lines[side],
                tb_dsp_within(delay, 2.0, (double)state->lines[side].capacity - 4.0));
            tb_dsp_line_write(
                &state->lines[side],
                (float)tb_dsp_keep((double)(sides[side][frame] + echo * values[FLANGER_FEEDBACK])));
            sides[side][frame] = tb_effect_mix(sides[side][frame], echo, values[FLANGER_MIX]);
        }
        state->phase = tb_dsp_turn(state->phase + step);
    }
}

static float flanger_tail(const float *parameters)
{
    const float feedback = fabsf(parameters[FLANGER_FEEDBACK]);
    return parameters[FLANGER_DELAY] * (feedback > 0.0f ? 2.0f - 11.1f / logf(feedback) : 2.0f);
}

const tb_effect_type *tb_effect_type_flanger(void)
{
    static const tb_effect_type type = {
        .name = "flanger",
        .label = "Flanger",
        .doc = "A sound and an echo so near that they cancel, sweeping.",
        .version = 1,
        .parameters = flanger_parameters,
        .parameter_count = FLANGER_COUNT,
        .state_size = sizeof(moving_lines),
        .extra_size = flanger_extra,
        .start = flanger_start,
        .process = flanger_process,
        .tail = flanger_tail,
    };
    return &type;
}

/* ------------------------------------------------------------------------- */

typedef enum phaser_parameter
{
    PHASER_RATE,
    PHASER_DEPTH,
    PHASER_FREQUENCY,
    PHASER_FEEDBACK,
    PHASER_STAGES,
    PHASER_SPREAD,
    PHASER_MIX,
    PHASER_COUNT
} phaser_parameter;

#define PHASER_MOST_STAGES 12

static const tb_sound_parameter phaser_parameters[PHASER_COUNT] = {
    TB_ROW_RATE(0.4f),
    TB_ROW("depth", TB_SOUND_UNIT_NONE, 0.0f, 4.0f, 1.5f, "How many octaves it sweeps each way."),
    TB_ROW("frequency", TB_SOUND_UNIT_HERTZ, 50.0f, 8000.0f, 800.0f, "The middle of its sweep."),
    TB_ROW("feedback", TB_SOUND_UNIT_NONE, -0.95f, 0.95f, 0.3f,
           "How much goes round again, which sharpens it."),
    TB_ROW("stages", TB_SOUND_UNIT_COUNT, 2.0f, (float)PHASER_MOST_STAGES, 4.0f,
           "How many filters: each two make a notch."),
    TB_ROW_SPREAD(0.0f),
    TB_ROW_MIX(0.5f),
};

typedef struct phaser_state
{
    double held[2][PHASER_MOST_STAGES];
    double last[2];
    double phase;
} phaser_state;

static void phaser_process(const tb_effect_block *block)
{
    phaser_state *const state = (phaser_state *)block->state;
    const float *const values = block->parameters;
    const size_t stages = (size_t)values[PHASER_STAGES];
    const double step = (double)(values[PHASER_RATE] / block->rate);
    const double most = 0.45 * (double)block->rate;
    const double behind = 0.5 * (double)values[PHASER_SPREAD];
    float *const sides[2] = {block->left, block->right};
    for (size_t frame = 0; frame < block->frames; frame++)
    {
        for (size_t side = 0; side < 2; side++)
        {
            const double turns = state->phase + (side == 1 ? behind : 0.0);
            const double frequency = (double)values[PHASER_FREQUENCY] *
                                     exp2((double)values[PHASER_DEPTH] * tb_dsp_sine_at(turns));
            const double bent =
                tan(0.5 * TB_TWO_PI * tb_dsp_within(frequency, 5.0, most) / (double)block->rate);
            const double turn = (bent - 1.0) / (bent + 1.0);
            double value =
                (double)sides[side][frame] + state->last[side] * (double)values[PHASER_FEEDBACK];
            for (size_t stage = 0; stage < stages; stage++)
            {
                const double out = turn * value + state->held[side][stage];
                state->held[side][stage] = tb_dsp_keep(value - turn * out);
                value = out;
            }
            state->last[side] = tb_dsp_keep(value);
            sides[side][frame] =
                tb_effect_mix(sides[side][frame], (float)value, values[PHASER_MIX]);
        }
        state->phase = tb_dsp_turn(state->phase + step);
    }
}

static float phaser_tail(const float *parameters)
{
    (void)parameters;
    return 1.0f;
}

const tb_effect_type *tb_effect_type_phaser(void)
{
    static const tb_effect_type type = {
        .name = "phaser",
        .label = "Phaser",
        .doc = "Notches that sweep up and down through a sound.",
        .version = 1,
        .parameters = phaser_parameters,
        .parameter_count = PHASER_COUNT,
        .state_size = sizeof(phaser_state),
        .process = phaser_process,
        .tail = phaser_tail,
    };
    return &type;
}

/* ------------------------------------------------------------------------- */

typedef enum tremolo_parameter
{
    TREMOLO_RATE,
    TREMOLO_DEPTH,
    TREMOLO_WAVE,
    TREMOLO_SPREAD,
    TREMOLO_COUNT
} tremolo_parameter;

static const char *const tremolo_waves[] = {"sine", "triangle", "square"};

static const tb_sound_parameter tremolo_parameters[TREMOLO_COUNT] = {
    TB_ROW_RATE(5.0f),
    TB_ROW("depth", TB_SOUND_UNIT_NONE, 0.0f, 1.0f, 0.5f, "How much softer it becomes."),
    {.name = "wave",
     .unit = TB_SOUND_UNIT_CHOICE,
     .maximum = 2.0f,
     .choices = tremolo_waves,
     .doc = "How it comes and goes."},
    TB_ROW_SPREAD(0.0f),
};

typedef struct tremolo_state
{
    double phase;
    tb_pole gains[2];
} tremolo_state;

static double tremolo_at(int wave, double turns)
{
    const double turn = tb_dsp_turn(turns);
    switch (wave)
    {
    case 0:
        return swing_at(turn + 0.25);
    case 1:
        return fabs(1.0 - 2.0 * turn);
    default:
        return turn < 0.5 ? 1.0 : 0.0;
    }
}

static void tremolo_start(const tb_effect_block *block)
{
    tremolo_state *const state = (tremolo_state *)block->state;
    state->gains[0].value = 1.0;
    state->gains[1].value = 1.0;
}

static void tremolo_process(const tb_effect_block *block)
{
    tremolo_state *const state = (tremolo_state *)block->state;
    const float *const values = block->parameters;
    const double step = (double)(values[TREMOLO_RATE] / block->rate);
    const double behind = 0.5 * (double)values[TREMOLO_SPREAD];
    /* A square turns in a few milliseconds and not at once, which would click. */
    const double soft = tb_effect_share(0.001, (double)block->rate);
    float *const sides[2] = {block->left, block->right};
    for (size_t frame = 0; frame < block->frames; frame++)
    {
        for (size_t side = 0; side < 2; side++)
        {
            const double at =
                tremolo_at((int)values[TREMOLO_WAVE], state->phase + (side == 1 ? behind : 0.0));
            const double gain = 1.0 - (double)values[TREMOLO_DEPTH] * (1.0 - at);
            sides[side][frame] *= (float)tb_pole_low(&state->gains[side], gain, soft);
        }
        state->phase = tb_dsp_turn(state->phase + step);
    }
}

const tb_effect_type *tb_effect_type_tremolo(void)
{
    static const tb_effect_type type = {
        .name = "tremolo",
        .label = "Tremolo",
        .doc = "Loudness that comes and goes, or a sound that goes from side to side.",
        .version = 1,
        .parameters = tremolo_parameters,
        .parameter_count = TREMOLO_COUNT,
        .state_size = sizeof(tremolo_state),
        .start = tremolo_start,
        .process = tremolo_process,
    };
    return &type;
}
