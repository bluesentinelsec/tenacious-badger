/* `delay` and `reverb`: echoes that are heard one by one, and those that are not. */
#include "effects_internal.h"

#include <math.h>

/* Ninety-six decibels below 1, where a tail ends, as its natural logarithm. */
#define TAIL_LOG (-11.0524f)

/* A delay line in the memory after a state. Returns where the next may begin. */
static float *place_line(tb_delay_line *line, float *memory, size_t capacity)
{
    tb_delay_line_init(line, memory, capacity);
    return memory + capacity;
}

/* ------------------------------------------------------------------------- */

typedef enum delay_parameter
{
    DELAY_TIME,
    DELAY_FEEDBACK,
    DELAY_LOW_CUT,
    DELAY_HIGH_CUT,
    DELAY_PING_PONG,
    DELAY_MIX,
    DELAY_COUNT
} delay_parameter;

#define DELAY_MOST_SECONDS 2.0f
#define DELAY_LEAST_SECONDS 0.001f

static const tb_sound_parameter delay_parameters[DELAY_COUNT] = {
    TB_ROW("time", TB_SOUND_UNIT_SECONDS, DELAY_LEAST_SECONDS, DELAY_MOST_SECONDS, 0.375f,
           "How long after a sound its echo comes."),
    TB_ROW("feedback", TB_SOUND_UNIT_NONE, 0.0f, 0.98f, 0.35f,
           "How much of each echo is in the next."),
    TB_ROW("low_cut", TB_SOUND_UNIT_HERTZ, 20.0f, 2000.0f, 100.0f,
           "What is below goes from each echo to the next."),
    TB_ROW("high_cut", TB_SOUND_UNIT_HERTZ, 500.0f, 20000.0f, 6000.0f, "What is above goes too."),
    TB_ROW("ping_pong", TB_SOUND_UNIT_SWITCH, 0.0f, 1.0f, 0.0f,
           "Echoes come from one side and then the other."),
    TB_ROW_MIX(0.3f),
};

typedef struct delay_state
{
    tb_delay_line lines[2];
    tb_pole lows[2];
    tb_pole highs[2];
    double time; /* Frames, on the way to what is asked. */
} delay_state;

static size_t delay_capacity(float rate)
{
    return (size_t)(DELAY_MOST_SECONDS * rate) + 8;
}

static size_t delay_extra(float rate)
{
    return 2 * delay_capacity(rate) * sizeof(float);
}

static void delay_start(const tb_effect_block *block)
{
    delay_state *const state = (delay_state *)block->state;
    float *memory = tb_effect_extra(block, sizeof(*state));
    memory = place_line(&state->lines[0], memory, delay_capacity(block->rate));
    (void)place_line(&state->lines[1], memory, delay_capacity(block->rate));
    state->time = (double)(block->parameters[DELAY_TIME] * block->rate);
}

static double within_echo(delay_state *state, size_t side, double echo, double low, double high)
{
    const double without_lows = echo - tb_pole_low(&state->lows[side], echo, low);
    return tb_pole_low(&state->highs[side], without_lows, high);
}

static void delay_process(const tb_effect_block *block)
{
    delay_state *const state = (delay_state *)block->state;
    const float *const values = block->parameters;
    const double rate = (double)block->rate;
    const double target = floor((double)values[DELAY_TIME] * rate + 0.5);
    /* A time that moves moves the pitch of the echoes, as a tape that changes speed. */
    const double glide = tb_effect_share(0.05, rate);
    const double low = tb_pole_share((double)values[DELAY_LOW_CUT], rate);
    const double high = tb_pole_share((double)values[DELAY_HIGH_CUT], rate);
    const double feedback = (double)values[DELAY_FEEDBACK];
    const bool crosses = values[DELAY_PING_PONG] > 0.5f;
    for (size_t frame = 0; frame < block->frames; frame++)
    {
        const double away = target - state->time;
        state->time = fabs(away) < 0.001 ? target : state->time + away * glide;
        const double time = tb_dsp_within(state->time, 2.0, (double)state->lines[0].capacity - 4.0);
        /* Once it is there it is a whole number of frames, with nothing to work out between. */
        const bool is_there = state->time == target;
        const float left = is_there ? tb_delay_line_read(&state->lines[0], (size_t)time)
                                    : tb_delay_line_read_between(&state->lines[0], time);
        const float right = is_there ? tb_delay_line_read(&state->lines[1], (size_t)time)
                                     : tb_delay_line_read_between(&state->lines[1], time);
        const double left_again = within_echo(state, 0, (double)left * feedback, low, high);
        const double right_again = within_echo(state, 1, (double)right * feedback, low, high);
        const double in_left = (double)block->left[frame];
        const double in_right = (double)block->right[frame];
        if (crosses)
        {
            tb_delay_line_write(&state->lines[0],
                                (float)tb_dsp_keep(0.5 * (in_left + in_right) + right_again));
            tb_delay_line_write(&state->lines[1], (float)tb_dsp_keep(left_again));
        }
        else
        {
            tb_delay_line_write(&state->lines[0], (float)tb_dsp_keep(in_left + left_again));
            tb_delay_line_write(&state->lines[1], (float)tb_dsp_keep(in_right + right_again));
        }
        block->left[frame] = tb_effect_mix(block->left[frame], left, values[DELAY_MIX]);
        block->right[frame] = tb_effect_mix(block->right[frame], right, values[DELAY_MIX]);
    }
}

static float delay_tail(const float *parameters)
{
    const float feedback = parameters[DELAY_FEEDBACK];
    const float echoes = feedback > 0.0f ? 2.0f + TAIL_LOG / logf(feedback) : 1.0f;
    return parameters[DELAY_TIME] * echoes + 0.5f;
}

const tb_effect_type *tb_effect_type_delay(void)
{
    static const tb_effect_type type = {
        .name = "delay",
        .label = "Delay",
        .doc = "Echoes, each a little darker than the last.",
        .version = 1,
        .parameters = delay_parameters,
        .parameter_count = DELAY_COUNT,
        .state_size = sizeof(delay_state),
        .extra_size = delay_extra,
        .start = delay_start,
        .process = delay_process,
        .tail = delay_tail,
    };
    return &type;
}

/* ------------------------------------------------------------------------- */

typedef enum reverb_parameter
{
    REVERB_SIZE,
    REVERB_DECAY,
    REVERB_DAMPING,
    REVERB_PREDELAY,
    REVERB_LOW_CUT,
    REVERB_MOTION,
    REVERB_WIDTH,
    REVERB_MIX,
    REVERB_COUNT
} reverb_parameter;

#define REVERB_MOST_PREDELAY 0.25f
#define REVERB_LINES 8
#define REVERB_SMEARS 4
#define REVERB_MOTION_SECONDS 0.0004f

static const tb_sound_parameter reverb_parameters[REVERB_COUNT] = {
    TB_ROW("size", TB_SOUND_UNIT_NONE, 0.0f, 1.0f, 0.5f, "From a closet to a cathedral."),
    TB_ROW("decay", TB_SOUND_UNIT_SECONDS, 0.1f, 20.0f, 1.8f,
           "How long a sound takes to fall by 60 dB."),
    TB_ROW("damping", TB_SOUND_UNIT_HERTZ, 500.0f, 20000.0f, 6000.0f,
           "What is above dies away sooner, as in a room with curtains; at 20 kHz, nothing does."),
    TB_ROW("predelay", TB_SOUND_UNIT_SECONDS, 0.0f, REVERB_MOST_PREDELAY, 0.01f,
           "How long after a sound the room answers."),
    TB_ROW("low_cut", TB_SOUND_UNIT_HERTZ, 20.0f, 1000.0f, 120.0f,
           "What is below does not enter the room."),
    TB_ROW("motion", TB_SOUND_UNIT_NONE, 0.0f, 1.0f, 0.3f,
           "How much the room shifts, so that no tone of its own is heard."),
    TB_ROW("width", TB_SOUND_UNIT_NONE, 0.0f, 1.0f, 1.0f, "How far apart its two sides are."),
    TB_ROW_MIX(0.25f),
};

/* A network of eight delays, each fed by all: what enters is smeared first, and each turn through
 * the network turns every echo into eight. Their lengths share no factor, so that the echoes do not
 * fall together. Seconds, for the largest room. */
static const float line_seconds[REVERB_LINES] = {0.0743f, 0.0857f, 0.0971f, 0.1087f,
                                                 0.1223f, 0.1361f, 0.1487f, 0.1663f};
static const float smear_seconds[REVERB_SMEARS] = {0.00472f, 0.00361f, 0.01273f, 0.00931f};
static const float smear_gains[REVERB_SMEARS] = {0.72f, 0.72f, 0.6f, 0.6f};

typedef struct reverb_state
{
    tb_delay_line before[2];
    tb_delay_line smears[2][REVERB_SMEARS];
    tb_delay_line lines[REVERB_LINES];
    tb_pole lows[2];
    tb_pole damped[REVERB_LINES];
    double lengths[REVERB_LINES]; /* Frames, on the way to what the size asks. */
    tb_lfo motion;
    double before_length;
} reverb_state;

static size_t frames_for(float seconds, float rate)
{
    return (size_t)(seconds * rate) + 8;
}

static size_t reverb_extra(float rate)
{
    size_t samples = 2 * frames_for(REVERB_MOST_PREDELAY, rate);
    for (size_t index = 0; index < REVERB_SMEARS; index++)
    {
        samples += 2 * frames_for(smear_seconds[index], rate);
    }
    for (size_t index = 0; index < REVERB_LINES; index++)
    {
        samples += frames_for(line_seconds[index] + 2.0f * REVERB_MOTION_SECONDS, rate);
    }
    return samples * sizeof(float);
}

/* A line's length for a size, in whole frames. */
static double length_for(const tb_effect_block *block, size_t index)
{
    const float size = 0.12f + 0.88f * block->parameters[REVERB_SIZE];
    return floor((double)(line_seconds[index] * size * block->rate));
}

static void reverb_start(const tb_effect_block *block)
{
    reverb_state *const state = (reverb_state *)block->state;
    const float rate = block->rate;
    float *memory = tb_effect_extra(block, sizeof(*state));
    for (size_t side = 0; side < 2; side++)
    {
        memory = place_line(&state->before[side], memory, frames_for(REVERB_MOST_PREDELAY, rate));
        for (size_t index = 0; index < REVERB_SMEARS; index++)
        {
            memory = place_line(&state->smears[side][index], memory,
                                frames_for(smear_seconds[index], rate));
        }
    }
    for (size_t index = 0; index < REVERB_LINES; index++)
    {
        memory = place_line(&state->lines[index], memory,
                            frames_for(line_seconds[index] + 2.0f * REVERB_MOTION_SECONDS, rate));
        state->lengths[index] = length_for(block, index);
    }
    state->before_length = (double)(block->parameters[REVERB_PREDELAY] * rate);
    tb_lfo_start(&state->motion, 0.0f, 1);
}

/* All passes in a row: every frequency as loud as it was, and each click a burst. */
static double smear(tb_delay_line *lines, float rate, double value)
{
    double smeared = value;
    for (size_t index = 0; index < REVERB_SMEARS; index++)
    {
        const size_t delay = (size_t)(smear_seconds[index] * rate) + 1;
        const double gain = (double)smear_gains[index];
        const double held = (double)tb_delay_line_read(&lines[index], delay);
        const double entered = smeared - gain * held;
        tb_delay_line_write(&lines[index], (float)tb_dsp_keep(entered));
        smeared = held + gain * entered;
    }
    return smeared;
}

static void reverb_process(const tb_effect_block *block)
{
    reverb_state *const state = (reverb_state *)block->state;
    const float *const values = block->parameters;
    const double rate = (double)block->rate;
    const double glide = tb_effect_share(0.1, rate);
    const double low = tb_pole_share((double)values[REVERB_LOW_CUT], rate);
    const double damping = values[REVERB_DAMPING] < 20000.0f
                               ? tb_pole_share((double)values[REVERB_DAMPING], rate)
                               : 1.0;
    const double swing = (double)(values[REVERB_MOTION] * REVERB_MOTION_SECONDS) * rate;
    double targets[REVERB_LINES] = {0};
    double gains[REVERB_LINES] = {0};
    float motion[TB_EFFECT_MOST_FRAMES] = {0};
    for (size_t index = 0; index < REVERB_LINES; index++)
    {
        targets[index] = length_for(block, index);
        /* Every line loses as much a second, whatever its length is. */
        gains[index] = pow(10.0, -3.0 * targets[index] / (rate * (double)values[REVERB_DECAY]));
    }
    tb_lfo_render(&state->motion, TB_LFO_SINE, 0.7f, block->rate, motion, block->frames);
    for (size_t frame = 0; frame < block->frames; frame++)
    {
        double entering[2] = {0};
        double leaving[REVERB_LINES] = {0};
        double sum = 0.0;
        double sides[2] = {0};
        state->before_length +=
            (floor((double)values[REVERB_PREDELAY] * rate) - state->before_length) * glide;
        for (size_t side = 0; side < 2; side++)
        {
            const double in = (double)(side == 0 ? block->left[frame] : block->right[frame]);
            tb_delay_line_write(&state->before[side],
                                (float)(in - tb_pole_low(&state->lows[side], in, low)));
            entering[side] = smear(state->smears[side], block->rate,
                                   (double)tb_delay_line_read_between(&state->before[side],
                                                                      2.0 + state->before_length));
        }
        for (size_t index = 0; index < REVERB_LINES; index++)
        {
            const double away = targets[index] - state->lengths[index];
            state->lengths[index] =
                fabs(away) < 0.001 ? targets[index] : state->lengths[index] + away * glide;
            /* Two of the lines move, each against the other. */
            const double moved = index == 2   ? swing * (1.0 + (double)motion[frame])
                                 : index == 5 ? swing * (1.0 - (double)motion[frame])
                                              : 0.0;
            const double out = (double)tb_delay_line_read_between(
                &state->lines[index], tb_dsp_within(state->lengths[index] + moved, 2.0, 1e9));
            leaving[index] = tb_pole_low(&state->damped[index], out, damping) * gains[index];
            sum += leaving[index];
            sides[index % 2] += (index / 2) % 2 == 0 ? out : -out;
        }
        for (size_t index = 0; index < REVERB_LINES; index++)
        {
            const double fed = leaving[index] - sum * (2.0 / (double)REVERB_LINES);
            tb_delay_line_write(&state->lines[index],
                                (float)tb_dsp_keep(fed + 0.5 * entering[index % 2]));
        }
        const double middle = 0.5 * (sides[0] + sides[1]);
        const double width = (double)values[REVERB_WIDTH];
        block->left[frame] =
            tb_effect_mix(block->left[frame], (float)(0.7 * (middle + (sides[0] - middle) * width)),
                          values[REVERB_MIX]);
        block->right[frame] = tb_effect_mix(block->right[frame],
                                            (float)(0.7 * (middle + (sides[1] - middle) * width)),
                                            values[REVERB_MIX]);
    }
}

static float reverb_tail(const float *parameters)
{
    return parameters[REVERB_PREDELAY] + 1.6f * parameters[REVERB_DECAY] + 0.5f;
}

const tb_effect_type *tb_effect_type_reverb(void)
{
    static const tb_effect_type type = {
        .name = "reverb",
        .label = "Reverb",
        .doc = "A room around a sound.",
        .version = 1,
        .parameters = reverb_parameters,
        .parameter_count = REVERB_COUNT,
        .state_size = sizeof(reverb_state),
        .extra_size = reverb_extra,
        .start = reverb_start,
        .process = reverb_process,
        .tail = reverb_tail,
    };
    return &type;
}
