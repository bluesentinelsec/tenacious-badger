/* `gameboy`: a voice of Nintendo's Game Boy: a pulse of four widths, a wave of 32 steps of 16
 * levels, or noise of two lengths.
 *
 * Unlike the machine: any note may be any of them, and a note's pitch is exact unless
 * `authentic_pitch` says otherwise. Noise of the short kind is in tune. */
#include "chip.h"

#include <math.h>

typedef enum gameboy_parameter
{
    WAVE,
    TABLE,
    AUTHENTIC_PITCH,
    PLAYER,
    PARAMETER_COUNT = PLAYER + TB_CHIP_PLAYER_COUNT
} gameboy_parameter;

typedef enum gameboy_wave
{
    PULSE_12,
    PULSE_25,
    PULSE_50,
    PULSE_75,
    WAVE_TABLE,
    NOISE,
    NOISE_SHORT
} gameboy_wave;

#define STEPS 32

static const char *const waves[] = {"pulse_12", "pulse_25", "pulse_50",   "pulse_75",
                                    "table",    "noise",    "noise_short"};
static const char *const tables[] = {"triangle", "sawtooth", "organ", "bass", "bell", "sample"};
#define TABLE_SAMPLE 5

static const unsigned char steps_of[TABLE_SAMPLE][STEPS] = {
    {0,  1,  2,  3,  4,  5,  6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
     15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5,  4,  3,  2,  1,  0},
    {0, 0, 1, 1, 2,  2,  3,  3,  4,  4,  5,  5,  6,  6,  7,  7,
     8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13, 14, 14, 15, 15},
    {8, 11, 14, 15, 15, 13, 11, 10, 10, 11, 12, 12, 11, 9, 7, 6,
     7, 9,  10, 9,  7,  5,  3,  4,  5,  5,  4,  2,  0,  0, 1, 4},
    {8, 10, 12, 13, 14, 15, 15, 15, 15, 15, 14, 13, 12, 11, 10, 9,
     6, 5,  4,  3,  2,  1,  0,  0,  0,  0,  0,  1,  2,  3,  5,  7},
    {8,  14, 15, 9, 4, 6,  12, 13, 7, 2, 4, 10, 12, 6, 1, 3,
     12, 14, 9,  3, 5, 11, 13, 8,  2, 3, 9, 11, 6,  0, 1, 7},
};

static const tb_sound_parameter parameters[PARAMETER_COUNT] = {
    {.name = "wave",
     .unit = TB_SOUND_UNIT_CHOICE,
     .maximum = 6.0f,
     .normal = 2.0f,
     .choices = waves,
     .doc = "What the voice sounds: a pulse that is high for an eighth, a quarter, a half or three "
            "quarters, a wave from a table, or noise."},
    {.name = "table",
     .unit = TB_SOUND_UNIT_CHOICE,
     .maximum = 5.0f,
     .choices = tables,
     .doc = "Which wave: one of the engine's, or the first 32 of a sample that the layer carries."},
    TB_CHIP_SWITCH("authentic_pitch", 0.0f, "Pitches are as near as the machine came to them."),
    TB_CHIP_PLAYER_ROWS(0.0f, 0.6f, 0.5f, 0.05f),
};

typedef struct gameboy_voice
{
    tb_chip_output output;
    tb_chip_player player;
    double clock;
    size_t step;
    uint32_t noise;
    double levels[STEPS]; /* Of one turn. */
    size_t step_count;
} gameboy_voice;

/* Fill one turn of a wave, around zero. */
static void fill_levels(const tb_voice *voice, gameboy_voice *state)
{
    static const unsigned char high_eighths[] = {1, 2, 4, 6};
    const gameboy_wave wave = (gameboy_wave)(int)voice->parameters[WAVE];
    const int table = (int)voice->parameters[TABLE];
    state->step_count = wave < WAVE_TABLE ? 8 : STEPS;
    if (wave < WAVE_TABLE)
    {
        const double high = (double)high_eighths[wave] / 8.0;
        for (size_t step = 0; step < 8; step++)
        {
            state->levels[step] = step < high_eighths[wave] ? 2.0 - 2.0 * high : -2.0 * high;
        }
        return;
    }
    const tb_instrument_sample *const sample = tb_chip_sample_of(voice);
    double sum = 0.0;
    for (size_t step = 0; step < STEPS; step++)
    {
        const double own = step < sample->count ? (double)sample->samples[step] : 0.0;
        const double level =
            table == TABLE_SAMPLE ? floor(own * 7.5 + 8.0) : (double)steps_of[table][step];
        state->levels[step] = (level < 15.0 ? level : 15.0) / 7.5;
        sum += state->levels[step];
    }
    for (size_t step = 0; step < STEPS; step++)
    {
        state->levels[step] -= sum / (double)STEPS;
    }
}

static void start(const tb_voice *voice)
{
    gameboy_voice *const state = (gameboy_voice *)voice->state;
    state->noise = (voice->seed & 0x7FFFu) | 0x40u;
    tb_chip_player_start(&state->player, voice, voice->parameters + PLAYER);
}

static void release(const tb_voice *voice)
{
    gameboy_voice *const state = (gameboy_voice *)voice->state;
    tb_chip_player_release(&state->player, voice, voice->parameters + PLAYER);
}

/* How many steps of its wave a voice makes in a second. */
static double clock_of(const tb_voice *voice, gameboy_wave wave, double pitch)
{
    const bool authentic = voice->parameters[AUTHENTIC_PITCH] > 0.5f;
    if (wave == NOISE || wave == NOISE_SHORT)
    {
        /* The short kind comes round after 127. */
        const double clock = pitch * (wave == NOISE_SHORT ? 127.0 : 32.0);
        return authentic ? tb_chip_divided(clock, 262144.0, 1048576.0) : clock;
    }
    const double turns = wave == WAVE_TABLE ? 65536.0 : 131072.0;
    return (authentic ? tb_chip_divided(pitch, turns, 2048.0) : pitch) *
           (wave == WAVE_TABLE ? (double)STEPS : 8.0);
}

static double next_level(gameboy_voice *state, gameboy_wave wave)
{
    if (wave == NOISE || wave == NOISE_SHORT)
    {
        const uint32_t bit = (state->noise ^ (state->noise >> 1)) & 1u;
        state->noise = (state->noise >> 1) | (bit << 14);
        if (wave == NOISE_SHORT)
        {
            state->noise = (state->noise & ~0x40u) | (bit << 6);
        }
        return (state->noise & 1u) != 0 ? -1.0 : 1.0;
    }
    state->step = (state->step + 1) % state->step_count;
    return state->levels[state->step];
}

static bool render(const tb_voice *voice)
{
    gameboy_voice *const state = (gameboy_voice *)voice->state;
    const gameboy_wave wave = (gameboy_wave)(int)voice->parameters[WAVE];
    const bool sounds = tb_chip_player_move(&state->player, voice, voice->parameters + PLAYER,
                                            tb_chip_loudness_even, NULL);
    const double loudness = (double)state->player.loudness;
    if (voice->since_tick == 0)
    {
        fill_levels(voice, state);
        state->step %= state->step_count;
    }
    for (size_t frame = 0; frame < voice->frames; frame++)
    {
        const double pitch = (double)voice->pitch[frame] * state->player.interval;
        const double speed = clock_of(voice, wave, pitch) / (double)voice->rate;
        if (frame == 0 && voice->since_tick == 0)
        {
            const double level = wave >= NOISE ? ((state->noise & 1u) != 0 ? -1.0 : 1.0)
                                               : state->levels[state->step];
            tb_chip_level(&state->output, level * loudness, 0.0);
        }
        state->clock += speed;
        while (state->clock >= 1.0)
        {
            state->clock -= 1.0;
            tb_chip_level(&state->output, next_level(state, wave) * loudness, state->clock / speed);
        }
        voice->samples_out[frame] = tb_chip_next(&state->output, state->output.held);
    }
    return sounds;
}

const tb_instrument_type *tb_instrument_type_gameboy(void)
{
    static const tb_instrument_type type = {
        .name = "gameboy",
        .label = "Game Boy",
        .doc = "Pulses, waves of 32 steps, and noise.",
        .version = 1,
        .parameters = parameters,
        .parameter_count = PARAMETER_COUNT,
        .voice_size = sizeof(gameboy_voice),
        .start = start,
        .release = release,
        .render = render,
    };
    return &type;
}
