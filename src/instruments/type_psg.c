/* `psg`: a voice of the SN76489, which Sega's machines had for squares and noise, beside the
 * Genesis's FM.
 *
 * Unlike the chip: any note may be either, and a note's pitch is exact unless `authentic_pitch`
 * says otherwise. Its loudness is in the chip's steps of 2 dB. */
#include "chip.h"

#include <math.h>

typedef enum psg_parameter
{
    WAVE,
    AUTHENTIC_PITCH,
    PLAYER,
    PARAMETER_COUNT = PLAYER + TB_CHIP_PLAYER_COUNT
} psg_parameter;

typedef enum psg_wave
{
    SQUARE,
    NOISE,
    BUZZ
} psg_wave;

#define CLOCK 3579545.0
/* The register's bits on the Genesis and the Master System. */
#define REGISTER_BITS 16u

static const char *const waves[] = {"square", "noise", "buzz"};

static const tb_sound_parameter parameters[PARAMETER_COUNT] = {
    {.name = "wave",
     .unit = TB_SOUND_UNIT_CHOICE,
     .maximum = 2.0f,
     .choices = waves,
     .doc = "What the voice sounds: a square, noise, or a pulse a sixteenth wide, which the chip "
            "makes of its noise."},
    TB_CHIP_SWITCH("authentic_pitch", 0.0f, "Pitches are as near as the chip came to them."),
    TB_CHIP_PLAYER_ROWS(0.0f, 0.6f, 0.4f, 0.08f),
};

typedef struct psg_voice
{
    tb_chip_output output;
    tb_chip_player player;
    double clock;
    uint32_t bits;
} psg_voice;

static void start(const tb_voice *voice)
{
    psg_voice *const state = (psg_voice *)voice->state;
    state->bits = 1u << (REGISTER_BITS - 1u);
    for (uint32_t step = voice->seed % 977u; (int)voice->parameters[WAVE] == NOISE && step > 0;
         step--)
    {
        /* Notes at once begin at different places. */
        const uint32_t bit = (state->bits ^ (state->bits >> 3)) & 1u;
        state->bits = (state->bits >> 1) | (bit << (REGISTER_BITS - 1u));
    }
    tb_chip_player_start(&state->player, voice, voice->parameters + PLAYER);
}

static void release(const tb_voice *voice)
{
    psg_voice *const state = (psg_voice *)voice->state;
    tb_chip_player_release(&state->player, voice, voice->parameters + PLAYER);
}

/* Fifteen steps of 2 dB, and silence. */
static float loudness(float level)
{
    const float steps = floorf(-tb_dsp_decibels(level) / 2.0f + 0.5f);
    return steps < 15.0f ? tb_dsp_gain(-2.0f * steps) : 0.0f;
}

static double clock_of(const tb_voice *voice, psg_wave wave, double pitch)
{
    static const double steps[] = {2.0, 32.0, 16.0};
    const double exact = voice->parameters[AUTHENTIC_PITCH] > 0.5f
                             ? tb_chip_divided(pitch, CLOCK / 32.0, 1023.0)
                             : pitch;
    return exact * steps[wave];
}

static double level_of(const psg_voice *state, psg_wave wave)
{
    if (wave == BUZZ)
    {
        return (state->bits & 1u) != 0 ? 1.875 : -0.125;
    }
    /* A square is the lowest bit too. */
    return (state->bits & 1u) != 0 ? 1.0 : -1.0;
}

static void step_wave(psg_voice *state, psg_wave wave)
{
    if (wave == SQUARE)
    {
        state->bits ^= 1u;
        return;
    }
    const uint32_t bit = (wave == NOISE ? state->bits ^ (state->bits >> 3) : state->bits) & 1u;
    state->bits = (state->bits >> 1) | (bit << (REGISTER_BITS - 1u));
}

static bool render(const tb_voice *voice)
{
    psg_voice *const state = (psg_voice *)voice->state;
    const psg_wave wave = (psg_wave)(int)voice->parameters[WAVE];
    const bool sounds =
        tb_chip_player_move(&state->player, voice, voice->parameters + PLAYER, loudness, NULL);
    for (size_t frame = 0; frame < voice->frames; frame++)
    {
        const double pitch = (double)voice->pitch[frame] * state->player.interval;
        const double speed = clock_of(voice, wave, pitch) / (double)voice->rate;
        if (frame == 0 && voice->since_tick == 0)
        {
            tb_chip_level(&state->output, level_of(state, wave) * (double)state->player.loudness,
                          0.0);
        }
        state->clock += speed;
        while (state->clock >= 1.0)
        {
            state->clock -= 1.0;
            step_wave(state, wave);
            tb_chip_level(&state->output, level_of(state, wave) * (double)state->player.loudness,
                          state->clock / speed);
        }
        voice->samples_out[frame] = tb_chip_next(&state->output, state->output.held);
    }
    return sounds;
}

const tb_instrument_type *tb_instrument_type_psg(void)
{
    static const tb_instrument_type type = {
        .name = "psg",
        .label = "Sega square and noise",
        .doc = "The squares and the noise of the Master System and the Genesis.",
        .version = 1,
        .parameters = parameters,
        .parameter_count = PARAMETER_COUNT,
        .voice_size = sizeof(psg_voice),
        .start = start,
        .release = release,
        .render = render,
    };
    return &type;
}
