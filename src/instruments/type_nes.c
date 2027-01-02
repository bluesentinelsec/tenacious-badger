/* `nes`: a voice of Nintendo's Entertainment System: a pulse of four widths, a triangle of 32
 * steps, noise of two lengths, or a recording told as steps up and down.
 *
 * Unlike the machine: any note may be any of them, the triangle has a loudness, voices do not
 * change each other's, and a note's pitch is exact unless `authentic_pitch` says otherwise. Noise
 * of the short kind is in tune. */
#include "chip.h"

#include <math.h>

typedef enum nes_parameter
{
    WAVE,
    AUTHENTIC_PITCH,
    PLAYER,
    PARAMETER_COUNT = PLAYER + TB_CHIP_PLAYER_COUNT
} nes_parameter;

typedef enum nes_wave
{
    PULSE_12,
    PULSE_25,
    PULSE_50,
    PULSE_75,
    TRIANGLE,
    NOISE,
    NOISE_SHORT,
    DELTA
} nes_wave;

#define CPU_CLOCK 1789772.7
/* The fastest that the machine reads a recording's steps. */
#define DELTA_CLOCK (CPU_CLOCK / 54.0)
#define DELTA_MIDDLE 64

static const char *const waves[] = {"pulse_12", "pulse_25", "pulse_50",    "pulse_75",
                                    "triangle", "noise",    "noise_short", "delta"};

static const tb_sound_parameter parameters[PARAMETER_COUNT] = {
    {.name = "wave",
     .unit = TB_SOUND_UNIT_CHOICE,
     .maximum = 7.0f,
     .normal = 1.0f,
     .choices = waves,
     .doc = "What the voice sounds: a pulse that is high for an eighth, a quarter, a half or three "
            "quarters, a triangle, noise, or a sample that the layer carries, as steps."},
    TB_CHIP_SWITCH("authentic_pitch", 0.0f, "Pitches are as near as the machine came to them."),
    TB_CHIP_PLAYER_ROWS(0.0f, 0.5f, 0.5f, 0.05f),
};

typedef struct nes_voice
{
    tb_chip_output output;
    tb_chip_player player;
    double clock;
    size_t step;
    uint32_t noise;
    int counter;  /* A recording's, from 0 to 127. */
    double place; /* In the recording, in samples of it. */
    bool over;
} nes_voice;

static void start(const tb_voice *voice)
{
    nes_voice *const state = (nes_voice *)voice->state;
    state->noise = (voice->seed & 0x7FFFu) | 1u;
    state->counter = DELTA_MIDDLE;
    state->step = 7; /* The triangle begins at its middle. */
    tb_chip_player_start(&state->player, voice, voice->parameters + PLAYER);
}

static void release(const tb_voice *voice)
{
    nes_voice *const state = (nes_voice *)voice->state;
    tb_chip_player_release(&state->player, voice, voice->parameters + PLAYER);
}

/* How many steps of its wave a voice makes in a second. */
static double clock_of(const tb_voice *voice, nes_wave wave, double pitch)
{
    static const double periods[] = {4,   8,   16,  32,  64,  96,   128,  160,
                                     202, 254, 380, 508, 762, 1016, 2034, 4068};
    const bool authentic = voice->parameters[AUTHENTIC_PITCH] > 0.5f;
    if (wave == DELTA)
    {
        return DELTA_CLOCK;
    }
    if (wave == NOISE || wave == NOISE_SHORT)
    {
        /* The short kind comes round after 93. */
        const double clock = pitch * (wave == NOISE_SHORT ? 93.0 : 32.0);
        size_t nearest = 0;
        for (size_t index = 1; authentic && index < 16; index++)
        {
            const double period = CPU_CLOCK / clock;
            nearest =
                fabs(periods[index] - period) < fabs(periods[nearest] - period) ? index : nearest;
        }
        return authentic ? CPU_CLOCK / periods[nearest] : clock;
    }
    const double turn = wave == TRIANGLE ? 32.0 : 16.0;
    return (authentic ? tb_chip_divided(pitch, CPU_CLOCK / turn, 2048.0) : pitch) *
           (wave == TRIANGLE ? 32.0 : 8.0);
}

static double level_of(const nes_voice *state, nes_wave wave)
{
    static const unsigned char high_eighths[] = {1, 2, 4, 6};
    if (wave < TRIANGLE)
    {
        const double high = (double)high_eighths[wave] / 8.0;
        return state->step % 8 < high_eighths[wave] ? 2.0 - 2.0 * high : -2.0 * high;
    }
    if (wave == TRIANGLE)
    {
        const size_t level = state->step < 16 ? state->step : 31 - state->step;
        return (double)level / 7.5 - 1.0;
    }
    if (wave == DELTA)
    {
        return (double)(state->counter - DELTA_MIDDLE) / 64.0;
    }
    return (state->noise & 1u) != 0 ? -1.0 : 1.0;
}

/* One step of a recording: up or down by 2, towards it. */
static void step_delta(const tb_voice *voice, nes_voice *state, double pitch)
{
    const tb_instrument_sample *const sample = tb_chip_sample_of(voice);
    const double root = (double)tb_dsp_note_frequency(sample->root);
    if (sample->loop_end > 0 && state->place >= (double)sample->loop_end)
    {
        state->place =
            (double)sample->loop_start + fmod(state->place - (double)sample->loop_end,
                                              (double)(sample->loop_end - sample->loop_start));
    }
    state->over = state->place >= (double)sample->count;
    const double wanted = state->over ? 0.0 : (double)sample->samples[(size_t)state->place] * 63.0;
    const int step = wanted > (double)(state->counter - DELTA_MIDDLE) ? 2 : -2;
    /* What is over comes to rest, and stays there. */
    if (!(state->over && state->counter == DELTA_MIDDLE) && state->counter + step >= 0 &&
        state->counter + step <= 127)
    {
        state->counter += step;
    }
    state->place += (double)sample->rate / DELTA_CLOCK * pitch / root;
}

static void step_wave(const tb_voice *voice, nes_voice *state, nes_wave wave, double pitch)
{
    if (wave == DELTA)
    {
        step_delta(voice, state, pitch);
        return;
    }
    if (wave == NOISE || wave == NOISE_SHORT)
    {
        const uint32_t tap = wave == NOISE_SHORT ? 6u : 1u;
        const uint32_t bit = (state->noise ^ (state->noise >> tap)) & 1u;
        state->noise = (state->noise >> 1) | (bit << 14);
        return;
    }
    state->step = (state->step + 1) % 32;
}

static bool render(const tb_voice *voice)
{
    nes_voice *const state = (nes_voice *)voice->state;
    const nes_wave wave = (nes_wave)(int)voice->parameters[WAVE];
    const bool sounds = tb_chip_player_move(&state->player, voice, voice->parameters + PLAYER,
                                            tb_chip_loudness_even, NULL);
    const double loudness = (double)state->player.loudness;
    for (size_t frame = 0; frame < voice->frames; frame++)
    {
        const double pitch = (double)voice->pitch[frame] * state->player.interval;
        const double speed = clock_of(voice, wave, pitch) / (double)voice->rate;
        if (frame == 0 && voice->since_tick == 0)
        {
            tb_chip_level(&state->output, level_of(state, wave) * loudness, 0.0);
        }
        state->clock += speed;
        while (state->clock >= 1.0)
        {
            state->clock -= 1.0;
            step_wave(voice, state, wave, pitch);
            tb_chip_level(&state->output, level_of(state, wave) * loudness, state->clock / speed);
        }
        voice->samples_out[frame] = tb_chip_next(&state->output, state->output.held);
    }
    const bool is_over = wave == DELTA && state->over && state->counter == DELTA_MIDDLE;
    if (is_over && state->player.envelope.stage != TB_ENVELOPE_IDLE)
    {
        /* As a note that is let go at once. */
        state->player.envelope = TB_LITERAL(tb_envelope){.stage = TB_ENVELOPE_IDLE};
    }
    return sounds;
}

const tb_instrument_type *tb_instrument_type_nes(void)
{
    static const tb_instrument_type type = {
        .name = "nes",
        .label = "Nintendo Entertainment System",
        .doc = "Pulses, a stepped triangle, noise, and recordings told as steps.",
        .version = 1,
        .parameters = parameters,
        .parameter_count = PARAMETER_COUNT,
        .voice_size = sizeof(nes_voice),
        .start = start,
        .release = release,
        .render = render,
    };
    return &type;
}
