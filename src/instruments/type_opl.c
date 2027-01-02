/* `opl`: a voice of the YM3812 and the YMF262, the FM of MS-DOS sound cards: two operators, or
 * four, of eight waves.
 *
 * Unlike the chips: times are in seconds and not in their steps, and loudness moves every frame. */
#include "fm.h"

#include <math.h>

typedef enum opl_parameter
{
    CONNECTION,
    FEEDBACK,
    KEY_SCALE,
    VIBRATO,
    TREMOLO,
    WAVE_1,
    WAVE_2,
    WAVE_3,
    WAVE_4,
    OPERATORS,
    PARAMETER_COUNT = OPERATORS + TB_FM_MOST_OPERATORS * TB_FM_ROWS
} opl_parameter;

#define VIBRATO_RATE 6.1f
#define TREMOLO_RATE 3.7f

static const char *const connections[] = {"fm_2",        "added_2", "row_4",
                                          "one_and_row", "pairs",   "one_pair_one"};

static const tb_fm_arrangement arrangements[6] = {
    {.pushed_by = {0, 1, 0, 0}, .heard = 2, .count = 2},
    {.pushed_by = {0, 0, 0, 0}, .heard = 3, .count = 2},
    {.pushed_by = {0, 1, 2, 4}, .heard = 8, .count = 4},
    {.pushed_by = {0, 0, 2, 4}, .heard = 9, .count = 4},
    {.pushed_by = {0, 1, 0, 4}, .heard = 10, .count = 4},
    {.pushed_by = {0, 0, 2, 0}, .heard = 13, .count = 4},
};

static const char *const waves[] = {"sine",   "half",         "whole",  "quarters",
                                    "double", "double_whole", "square", "spike"};

#define WAVE(n_)                                                                                   \
    {.name = "wave_" n_,                                                                           \
     .unit = TB_SOUND_UNIT_CHOICE,                                                                 \
     .maximum = 7.0f,                                                                              \
     .choices = waves,                                                                             \
     .doc = "The shape of operator " n_ "."}

static const tb_sound_parameter parameters[PARAMETER_COUNT] = {
    {.name = "connection",
     .unit = TB_SOUND_UNIT_CHOICE,
     .maximum = 5.0f,
     .choices = connections,
     .doc = "Who pushes whom, of two operators or of four."},
    {.name = "feedback",
     .unit = TB_SOUND_UNIT_COUNT,
     .maximum = 7.0f,
     .normal = 4.0f,
     .doc = "How far the first operator pushes itself."},
    {.name = "key_scale",
     .maximum = 1.0f,
     .normal = 0.3f,
     .doc = "How much faster high notes rise and fall."},
    {.name = "vibrato",
     .unit = TB_SOUND_UNIT_CENTS,
     .maximum = 14.0f,
     .doc = "How far the chip's vibrato moves the pitch; it has 7 and 14."},
    {.name = "tremolo",
     .unit = TB_SOUND_UNIT_DECIBELS,
     .maximum = 4.8f,
     .doc = "How much softer the chip's tremolo makes the sound; it has 1 and 4.8."},
    WAVE("1"),
    WAVE("2"),
    WAVE("3"),
    WAVE("4"),
    TB_FM_OPERATOR_ROWS("1", -18.0f, 1.0f, 0.0f, 0.001f, 3.0f, -18.0f, 0.0f, 0.5f, 0.3f),
    TB_FM_OPERATOR_ROWS("2", 0.0f, 1.0f, 0.0f, 0.001f, 6.0f, -9.0f, 0.0f, 0.4f, 0.0f),
    TB_FM_OPERATOR_ROWS("3", -24.0f, 2.0f, 2.0f, 0.001f, 3.0f, -24.0f, 0.0f, 0.5f, 0.3f),
    TB_FM_OPERATOR_ROWS("4", 0.0f, 1.0f, 2.0f, 0.001f, 6.0f, -9.0f, 0.0f, 0.4f, 0.0f),
};

typedef struct opl_voice
{
    tb_fm_voice fm;
    tb_lfo vibrato;
    tb_lfo tremolo;
} opl_voice;

/* The eight shapes of the YMF262, all of them parts of a sine but the last two. */
static double wave_of(int wave, double phase)
{
    switch (wave)
    {
    case 1:
        return phase < 0.5 ? tb_dsp_sine(phase) : 0.0;
    case 2:
        return fabs(tb_dsp_sine(phase));
    case 3:
        return fmod(phase, 0.5) < 0.25 ? fabs(tb_dsp_sine(phase)) : 0.0;
    case 4:
        return phase < 0.5 ? tb_dsp_sine(2.0 * phase) : 0.0;
    case 5:
        return phase < 0.5 ? fabs(tb_dsp_sine(2.0 * phase)) : 0.0;
    case 6:
        return phase < 0.5 ? 1.0 : -1.0;
    case 7:
        /* Evenly in decibels, 96 of them in half a turn. */
        return phase < 0.5 ? exp2(-31.89 * phase) : -exp2(-31.89 * (1.0 - phase));
    default:
        return tb_dsp_sine(phase);
    }
}

static void start(const tb_voice *voice)
{
    opl_voice *const state = (opl_voice *)voice->state;
    for (size_t index = 0; index < TB_FM_MOST_OPERATORS; index++)
    {
        state->fm.operators[index].below = 96.0;
    }
}

static void release(const tb_voice *voice)
{
    tb_fm_release(&((opl_voice *)voice->state)->fm, TB_FM_MOST_OPERATORS);
}

static bool render(const tb_voice *voice)
{
    opl_voice *const state = (opl_voice *)voice->state;
    const float *const values = voice->parameters;
    const int shapes[TB_FM_MOST_OPERATORS] = {(int)values[WAVE_1], (int)values[WAVE_2],
                                              (int)values[WAVE_3], (int)values[WAVE_4]};
    float vibrato[TB_VOICE_MOST_FRAMES] = {0};
    float tremolo[TB_VOICE_MOST_FRAMES] = {0};
    tb_lfo_render(&state->vibrato, TB_LFO_TRIANGLE, VIBRATO_RATE, voice->rate, vibrato,
                  voice->frames);
    tb_lfo_render(&state->tremolo, TB_LFO_TRIANGLE, TREMOLO_RATE, voice->rate, tremolo,
                  voice->frames);
    for (size_t frame = 0; frame < voice->frames; frame++)
    {
        vibrato[frame] = exp2f(vibrato[frame] * values[VIBRATO] / 1200.0f);
        tremolo[frame] = tb_dsp_gain(-0.5f * (1.0f + tremolo[frame]) * values[TREMOLO]);
    }
    const tb_fm_desc desc = {
        .arrangement = &arrangements[(size_t)values[CONNECTION]],
        .rows = values + OPERATORS,
        .stride = TB_FM_ROWS,
        .wave = wave_of,
        .waves = shapes,
        .feedback = values[FEEDBACK] < 0.5f ? 0.0 : exp2((double)values[FEEDBACK] - 6.0),
        .key_scale = (double)values[KEY_SCALE],
        .vibrato = vibrato,
        .tremolo = tremolo};
    return tb_fm_render(&state->fm, voice, &desc);
}

const tb_instrument_type *tb_instrument_type_opl(void)
{
    static const tb_instrument_type type = {
        .name = "opl",
        .label = "MS-DOS FM",
        .doc = "Two or four operators of eight waves, as sound cards had.",
        .version = 1,
        .parameters = parameters,
        .parameter_count = PARAMETER_COUNT,
        .voice_size = sizeof(opl_voice),
        .start = start,
        .release = release,
        .render = render,
    };
    return &type;
}
