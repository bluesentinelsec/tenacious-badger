/* `genesis`: a voice of the YM2612, the FM of Sega's Genesis: four operators in eight arrangements.
 *
 * Unlike the chip: times are in seconds and not in its steps, loudness moves every frame, and its
 * output is exact unless `grit` asks for its converter of nine bits. The chip's strange shapes of
 * loudness that come round again are not here. */
#include "fm.h"

#include <math.h>

typedef enum genesis_parameter
{
    ALGORITHM,
    FEEDBACK,
    KEY_SCALE,
    LFO_RATE,
    VIBRATO,
    TREMOLO,
    GRIT,
    OPERATORS,
    PARAMETER_COUNT = OPERATORS + TB_FM_MOST_OPERATORS * TB_FM_ROWS
} genesis_parameter;

/* As the chip's manual numbers them: from a row of four to four side by side. */
static const tb_fm_arrangement arrangements[8] = {
    {.pushed_by = {0, 1, 2, 4}, .heard = 8, .count = 4},
    {.pushed_by = {0, 0, 3, 4}, .heard = 8, .count = 4},
    {.pushed_by = {0, 0, 2, 5}, .heard = 8, .count = 4},
    {.pushed_by = {0, 1, 0, 6}, .heard = 8, .count = 4},
    {.pushed_by = {0, 1, 0, 4}, .heard = 10, .count = 4},
    {.pushed_by = {0, 1, 1, 1}, .heard = 14, .count = 4},
    {.pushed_by = {0, 1, 0, 0}, .heard = 14, .count = 4},
    {.pushed_by = {0, 0, 0, 0}, .heard = 15, .count = 4},
};

static const tb_sound_parameter parameters[PARAMETER_COUNT] = {
    {.name = "algorithm",
     .unit = TB_SOUND_UNIT_COUNT,
     .maximum = 7.0f,
     .normal = 4.0f,
     .doc = "Who pushes whom: from 0, each the next, to 7, all four heard and none pushed."},
    {.name = "feedback",
     .unit = TB_SOUND_UNIT_COUNT,
     .maximum = 7.0f,
     .normal = 3.0f,
     .doc = "How far the first operator pushes itself."},
    {.name = "key_scale",
     .maximum = 1.0f,
     .normal = 0.3f,
     .doc = "How much faster high notes rise and fall."},
    {.name = "lfo_rate",
     .unit = TB_SOUND_UNIT_HERTZ,
     .minimum = 0.1f,
     .maximum = 72.0f,
     .normal = 6.0f,
     .doc = "How fast the vibrato and the tremolo are."},
    {.name = "vibrato",
     .unit = TB_SOUND_UNIT_CENTS,
     .maximum = 100.0f,
     .doc = "How far it moves the pitch each way."},
    {.name = "tremolo",
     .unit = TB_SOUND_UNIT_DECIBELS,
     .maximum = 12.0f,
     .doc = "How much softer it makes the sound."},
    {.name = "grit",
     .unit = TB_SOUND_UNIT_SWITCH,
     .maximum = 1.0f,
     .doc = "The sound has the nine bits of the chip's converter."},
    TB_FM_OPERATOR_ROWS("1", -26.0f, 1.0f, 3.0f, 0.001f, 4.0f, -24.0f, 20.0f, 0.5f, 0.4f),
    TB_FM_OPERATOR_ROWS("2", -6.0f, 1.0f, 0.0f, 0.001f, 6.0f, -12.0f, 12.0f, 0.5f, 0.0f),
    TB_FM_OPERATOR_ROWS("3", -32.0f, 4.0f, -3.0f, 0.001f, 1.5f, -36.0f, 10.0f, 0.5f, 0.4f),
    TB_FM_OPERATOR_ROWS("4", -6.0f, 1.0f, 0.0f, 0.001f, 6.0f, -12.0f, 12.0f, 0.5f, 0.0f),
};

typedef struct genesis_voice
{
    tb_fm_voice fm;
    tb_lfo slow;
} genesis_voice;

static void start(const tb_voice *voice)
{
    genesis_voice *const state = (genesis_voice *)voice->state;
    for (size_t index = 0; index < TB_FM_MOST_OPERATORS; index++)
    {
        state->fm.operators[index].below = 96.0;
    }
}

static void release(const tb_voice *voice)
{
    tb_fm_release(&((genesis_voice *)voice->state)->fm, TB_FM_MOST_OPERATORS);
}

static bool render(const tb_voice *voice)
{
    genesis_voice *const state = (genesis_voice *)voice->state;
    const float *const values = voice->parameters;
    float slow[TB_VOICE_MOST_FRAMES] = {0};
    float vibrato[TB_VOICE_MOST_FRAMES] = {0};
    float tremolo[TB_VOICE_MOST_FRAMES] = {0};
    tb_lfo_render(&state->slow, TB_LFO_TRIANGLE, values[LFO_RATE], voice->rate, slow,
                  voice->frames);
    for (size_t frame = 0; frame < voice->frames; frame++)
    {
        vibrato[frame] = exp2f(slow[frame] * values[VIBRATO] / 1200.0f);
        tremolo[frame] = tb_dsp_gain(-0.5f * (1.0f + slow[frame]) * values[TREMOLO]);
    }
    const tb_fm_desc desc = {
        .arrangement = &arrangements[(size_t)values[ALGORITHM]],
        .rows = values + OPERATORS,
        .stride = TB_FM_ROWS,
        .feedback = values[FEEDBACK] < 0.5f ? 0.0 : exp2((double)values[FEEDBACK] - 6.0),
        .key_scale = (double)values[KEY_SCALE],
        .vibrato = vibrato,
        .tremolo = tremolo};
    const bool sounds = tb_fm_render(&state->fm, voice, &desc);
    for (size_t frame = 0; values[GRIT] > 0.5f && frame < voice->frames; frame++)
    {
        voice->samples_out[frame] = floorf(voice->samples_out[frame] * 256.0f + 0.5f) / 256.0f;
    }
    return sounds;
}

const tb_instrument_type *tb_instrument_type_genesis(void)
{
    static const tb_instrument_type type = {
        .name = "genesis",
        .label = "Sega Genesis FM",
        .doc = "Four operators that push each other, in eight arrangements.",
        .version = 1,
        .parameters = parameters,
        .parameter_count = PARAMETER_COUNT,
        .voice_size = sizeof(genesis_voice),
        .start = start,
        .release = release,
        .render = render,
    };
    return &type;
}
