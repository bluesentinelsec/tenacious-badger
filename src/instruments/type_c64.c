/* `c64`: a voice of the Commodore 64's sound chip, the SID 6581 or 8580, with a filter of its own.
 *
 * A second oscillator, which is not heard, may begin the first one's wave again each time that it
 * comes round, or turn a triangle over each half of its turn: what the chip's voices do to each
 * other.
 *
 * Unlike the chip: each voice has a filter, times and levels are not in steps of 16, and waves are
 * not combined with each other. */
#include "chip.h"

#include <math.h>

typedef enum c64_parameter
{
    WAVE,
    DUTY,
    DUTY_SWEEP,
    DUTY_RATE,
    SYNC,
    RING,
    OTHER,
    FILTER,
    CUTOFF,
    RESONANCE,
    FILTER_AMOUNT,
    FILTER_TIME,
    DRIVE,
    PLAYER,
    PARAMETER_COUNT = PLAYER + TB_CHIP_PLAYER_COUNT
} c64_parameter;

typedef enum c64_wave
{
    C64_TRIANGLE,
    C64_SAWTOOTH,
    C64_PULSE,
    C64_NOISE
} c64_wave;

static const char *const waves[] = {"triangle", "sawtooth", "pulse", "noise"};
static const char *const filters[] = {"low_pass", "high_pass", "band_pass", "notch", "off"};
#define FILTER_OFF 4

static const tb_sound_parameter parameters[PARAMETER_COUNT] = {
    {.name = "wave",
     .unit = TB_SOUND_UNIT_CHOICE,
     .maximum = 3.0f,
     .normal = 2.0f,
     .choices = waves,
     .doc = "What the voice sounds."},
    {.name = "duty",
     .minimum = 0.02f,
     .maximum = 0.98f,
     .normal = 0.4f,
     .doc = "How much of a pulse is high."},
    TB_CHIP_SHARE("duty_sweep", 0.25f, "How far the duty moves from side to side."),
    {.name = "duty_rate",
     .unit = TB_SOUND_UNIT_HERTZ,
     .minimum = 0.01f,
     .maximum = 30.0f,
     .normal = 0.6f,
     .doc = "How fast it moves."},
    TB_CHIP_SWITCH("sync", 0.0f, "The other oscillator begins the wave again each time it turns."),
    TB_CHIP_SWITCH("ring", 0.0f, "The other oscillator turns a triangle over."),
    TB_CHIP_INTERVAL("other", 48.0f, "How far above the note the other oscillator is."),
    {.name = "filter",
     .unit = TB_SOUND_UNIT_CHOICE,
     .maximum = 4.0f,
     .choices = filters,
     .doc = "What the filter lets through."},
    {.name = "cutoff",
     .unit = TB_SOUND_UNIT_HERTZ,
     .minimum = 30.0f,
     .maximum = 12000.0f,
     .normal = 2200.0f,
     .doc = "The filter's frequency."},
    TB_CHIP_SHARE("resonance", 0.5f, "How much the filter rings at its frequency."),
    {.name = "filter_amount",
     .minimum = -6.0f,
     .maximum = 6.0f,
     .normal = 1.5f,
     .doc = "How many octaves from its frequency the filter begins."},
    TB_CHIP_SECONDS("filter_time", 0.25f, "How long it takes to come to its frequency."),
    TB_CHIP_SHARE("drive", 0.3f, "How much the filter bends a loud wave, as the first chips do."),
    TB_CHIP_PLAYER_ROWS(0.002f, 0.4f, 0.6f, 0.15f),
};

typedef struct c64_voice
{
    tb_chip_output output;
    tb_chip_player player;
    tb_filter filter;
    tb_lfo sweep;
    double phase;
    double other;
    double clock; /* The noise's. */
    uint32_t noise;
    double duty;
    double sign; /* 1, or -1 while a triangle is turned over. */
} c64_voice;

static void start(const tb_voice *voice)
{
    c64_voice *const state = (c64_voice *)voice->state;
    state->noise = (voice->seed & 0x7FFFFFu) | 1u;
    state->sign = 1.0;
    tb_chip_player_start(&state->player, voice, voice->parameters + PLAYER);
}

static void release(const tb_voice *voice)
{
    c64_voice *const state = (c64_voice *)voice->state;
    tb_chip_player_release(&state->player, voice, voice->parameters + PLAYER);
}

static double shape(const c64_voice *state, c64_wave wave, double phase)
{
    if (wave == C64_TRIANGLE)
    {
        return state->sign * (phase < 0.5 ? 4.0 * phase - 1.0 : 3.0 - 4.0 * phase);
    }
    if (wave == C64_SAWTOOTH)
    {
        return 2.0 * phase - 1.0;
    }
    return phase < state->duty ? 2.0 - 2.0 * state->duty : -2.0 * state->duty;
}

/* Turn the wave by `span`, to where it is `ago` frames before the next one. */
static void turn(c64_voice *state, c64_wave wave, double span, double ago, double speed)
{
    double left = span;
    while (left > 0.0)
    {
        const bool falls = wave == C64_PULSE && state->phase < state->duty;
        const double ends = falls ? state->duty : 1.0;
        const double way = ends - state->phase;
        if (way > left)
        {
            state->phase += left;
            return;
        }
        left -= way;
        const double before = falls ? 2.0 - 2.0 * state->duty : shape(state, wave, 1.0);
        state->phase = falls ? ends : 0.0;
        if (wave != C64_TRIANGLE)
        {
            tb_chip_edge(&state->output, shape(state, wave, state->phase) - before,
                         ago + left / speed);
        }
    }
}

/* One frame of a wave, and what the other oscillator does to it. */
static void step_wave(c64_voice *state, const float *values, c64_wave wave, double speed,
                      double other_speed)
{
    double done = 0.0; /* Of the frame. */
    double left = other_speed;
    while (left > 0.0)
    {
        const bool first_half = state->other < 0.5;
        const double way = (first_half ? 0.5 : 1.0) - state->other;
        if (way > left)
        {
            state->other += left;
            break;
        }
        left -= way;
        const double at = 1.0 - left / other_speed;
        turn(state, wave, (at - done) * speed, 1.0 - at, speed);
        done = at;
        const double before = shape(state, wave, state->phase);
        state->other = first_half ? 0.5 : 0.0;
        if (values[RING] > 0.5f && wave == C64_TRIANGLE)
        {
            state->sign = -state->sign;
        }
        if (values[SYNC] > 0.5f && !first_half)
        {
            state->phase = 0.0;
        }
        tb_chip_edge(&state->output, shape(state, wave, state->phase) - before, 1.0 - at);
    }
    turn(state, wave, (1.0 - done) * speed, 0.0, speed);
}

/* The chip shifts 23 bits 16 times in a turn, and eight of them are heard. */
static void step_noise(c64_voice *state, double speed)
{
    const double steps = speed * 16.0;
    state->clock += steps;
    while (state->clock >= 1.0)
    {
        state->clock -= 1.0;
        state->noise =
            ((state->noise << 1) | (((state->noise >> 22) ^ (state->noise >> 17)) & 1u)) &
            0x7FFFFFu;
        static const unsigned char taps[8] = {0, 2, 5, 9, 11, 14, 18, 20};
        uint32_t heard = 0;
        for (size_t bit = 0; bit < 8; bit++)
        {
            heard |= ((state->noise >> taps[bit]) & 1u) << bit;
        }
        tb_chip_level(&state->output, (double)heard / 127.5 - 1.0, state->clock / steps);
    }
}

static void filter_voice(const tb_voice *voice, c64_voice *state)
{
    const float *const values = voice->parameters;
    float opens[TB_VOICE_MOST_FRAMES] = {0};
    const float time = values[FILTER_TIME];
    const size_t age = state->player.age - voice->frames;
    for (size_t frame = 0; frame < voice->frames; frame++)
    {
        const float seconds = (float)(age + frame) / voice->rate;
        opens[frame] =
            seconds < time ? exp2f(values[FILTER_AMOUNT] * (1.0f - seconds / time)) : 1.0f;
    }
    if (values[DRIVE] > 0.0f)
    {
        const float push = 1.0f + 3.0f * values[DRIVE];
        for (size_t frame = 0; frame < voice->frames; frame++)
        {
            voice->samples_out[frame] = tanhf(voice->samples_out[frame] * push) / sqrtf(push);
        }
    }
    const tb_filter_desc desc = {.kind = (tb_filter_kind)(int)values[FILTER],
                                 .frequency = values[CUTOFF],
                                 .resonance = 0.7f + 2.5f * values[RESONANCE]};
    tb_filter_render(&state->filter, &desc, voice->rate, opens, voice->samples_out,
                     voice->samples_out, voice->frames);
}

static bool render(const tb_voice *voice)
{
    c64_voice *const state = (c64_voice *)voice->state;
    const float *const values = voice->parameters;
    const c64_wave wave = (c64_wave)(int)values[WAVE];
    float slow[TB_VOICE_MOST_FRAMES] = {0};
    float levels[TB_VOICE_MOST_FRAMES] = {0};
    const bool sounds = tb_chip_player_move(&state->player, voice, values + PLAYER, NULL, levels);
    tb_lfo_render(&state->sweep, TB_LFO_TRIANGLE, values[DUTY_RATE], voice->rate, slow,
                  voice->frames);
    if (voice->since_tick == 0)
    {
        const double duty = (double)(values[DUTY] + slow[0] * values[DUTY_SWEEP]);
        state->duty = duty < 0.02 ? 0.02 : (duty > 0.98 ? 0.98 : duty);
    }
    const double ratio = state->player.interval / (double)voice->rate;
    const double other = exp2((double)values[OTHER] / 12.0);
    for (size_t frame = 0; frame < voice->frames; frame++)
    {
        const double speed = (double)voice->pitch[frame] * ratio;
        if (wave == C64_NOISE)
        {
            step_noise(state, speed);
            voice->samples_out[frame] = tb_chip_next(&state->output, state->output.held);
            continue;
        }
        step_wave(state, values, wave, speed, speed * other);
        voice->samples_out[frame] = tb_chip_next(&state->output, shape(state, wave, state->phase));
    }
    if ((int)values[FILTER] != FILTER_OFF)
    {
        filter_voice(voice, state);
    }
    tb_dsp_multiply(voice->samples_out, levels, voice->frames);
    return sounds;
}

const tb_instrument_type *tb_instrument_type_c64(void)
{
    static const tb_instrument_type type = {
        .name = "c64",
        .label = "Commodore 64",
        .doc =
            "A wave whose pulse moves, which another may begin again or turn over, and a filter.",
        .version = 1,
        .parameters = parameters,
        .parameter_count = PARAMETER_COUNT,
        .voice_size = sizeof(c64_voice),
        .start = start,
        .release = release,
        .render = render,
    };
    return &type;
}
