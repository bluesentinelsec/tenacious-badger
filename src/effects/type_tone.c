/* `equalizer`, `filter` and `cabinet`: what is made of filters. */
#include "effects_internal.h"

#include <math.h>

/* How long a filter that does not ring for long is still heard. */
#define TONE_TAIL 0.5f

static void filter_both(tb_filter *filters, const tb_effect_block *block, tb_filter_kind kind,
                        float frequency, float resonance, float gain)
{
    const float most = block->rate * 0.49f;
    const tb_filter_desc desc = {.kind = kind,
                                 .frequency = frequency < most ? frequency : most,
                                 .resonance = resonance,
                                 .gain = gain};
    tb_filter_render(&filters[0], &desc, block->rate, NULL, block->left, block->left,
                     block->frames);
    tb_filter_render(&filters[1], &desc, block->rate, NULL, block->right, block->right,
                     block->frames);
}

/* ------------------------------------------------------------------------- */

typedef enum equalizer_parameter
{
    LOW_CUT,
    LOW_FREQUENCY,
    LOW_GAIN,
    BAND_1_FREQUENCY,
    BAND_1_GAIN,
    BAND_1_WIDTH,
    BAND_2_FREQUENCY,
    BAND_2_GAIN,
    BAND_2_WIDTH,
    HIGH_FREQUENCY,
    HIGH_GAIN,
    HIGH_CUT,
    EQUALIZER_COUNT
} equalizer_parameter;

#define TB_ROW_HERTZ(name_, normal_, doc_)                                                         \
    TB_ROW(name_, TB_SOUND_UNIT_HERTZ, 20.0f, 20000.0f, normal_, doc_)
#define TB_ROW_GAIN(name_, doc_) TB_ROW(name_, TB_SOUND_UNIT_DECIBELS, -24.0f, 24.0f, 0.0f, doc_)
#define TB_ROW_WIDTH(name_)                                                                        \
    TB_ROW(name_, TB_SOUND_UNIT_NONE, 0.1f, 4.0f, 1.0f, "How many octaves wide the band is.")

static const tb_sound_parameter equalizer_parameters[EQUALIZER_COUNT] = {
    TB_ROW_HERTZ("low_cut", 20.0f, "What is below is taken out; at 20 Hz, nothing is."),
    TB_ROW_HERTZ("low_frequency", 120.0f, "What is below is the lows."),
    TB_ROW_GAIN("low_gain", "How much louder the lows are."),
    TB_ROW_HERTZ("band_1_frequency", 500.0f, "The middle of the first band."),
    TB_ROW_GAIN("band_1_gain", "How much louder it is."),
    TB_ROW_WIDTH("band_1_width"),
    TB_ROW_HERTZ("band_2_frequency", 2500.0f, "The middle of the second band."),
    TB_ROW_GAIN("band_2_gain", "How much louder it is."),
    TB_ROW_WIDTH("band_2_width"),
    TB_ROW_HERTZ("high_frequency", 6000.0f, "What is above is the highs."),
    TB_ROW_GAIN("high_gain", "How much louder the highs are."),
    TB_ROW_HERTZ("high_cut", 20000.0f, "What is above is taken out; at 20 kHz, nothing is."),
};

typedef struct equalizer_state
{
    tb_filter low_cut[2];
    tb_filter low[2];
    tb_filter bands[2][2];
    tb_filter high[2];
    tb_filter high_cut[2];
} equalizer_state;

/* The Q of a band some octaves wide. */
static float resonance_of(float octaves)
{
    return 0.5f / sinhf(0.34657359f * octaves);
}

static void equalizer_process(const tb_effect_block *block)
{
    equalizer_state *const state = (equalizer_state *)block->state;
    const float *const values = block->parameters;
    if (values[LOW_CUT] > 20.0f)
    {
        filter_both(state->low_cut, block, TB_FILTER_HIGH_PASS, values[LOW_CUT], 0.0f, 0.0f);
    }
    if (values[LOW_GAIN] != 0.0f)
    {
        filter_both(state->low, block, TB_FILTER_LOW_SHELF, values[LOW_FREQUENCY], 0.0f,
                    values[LOW_GAIN]);
    }
    if (values[BAND_1_GAIN] != 0.0f)
    {
        filter_both(state->bands[0], block, TB_FILTER_PEAK, values[BAND_1_FREQUENCY],
                    resonance_of(values[BAND_1_WIDTH]), values[BAND_1_GAIN]);
    }
    if (values[BAND_2_GAIN] != 0.0f)
    {
        filter_both(state->bands[1], block, TB_FILTER_PEAK, values[BAND_2_FREQUENCY],
                    resonance_of(values[BAND_2_WIDTH]), values[BAND_2_GAIN]);
    }
    if (values[HIGH_GAIN] != 0.0f)
    {
        filter_both(state->high, block, TB_FILTER_HIGH_SHELF, values[HIGH_FREQUENCY], 0.0f,
                    values[HIGH_GAIN]);
    }
    if (values[HIGH_CUT] < 20000.0f)
    {
        filter_both(state->high_cut, block, TB_FILTER_LOW_PASS, values[HIGH_CUT], 0.0f, 0.0f);
    }
}

static float equalizer_tail(const float *parameters)
{
    (void)parameters;
    return TONE_TAIL;
}

const tb_effect_type *tb_effect_type_equalizer(void)
{
    static const tb_effect_type type = {
        .name = "equalizer",
        .label = "Equalizer",
        .doc = "Lows, highs and two bands between them, louder or softer.",
        .version = 1,
        .parameters = equalizer_parameters,
        .parameter_count = EQUALIZER_COUNT,
        .state_size = sizeof(equalizer_state),
        .process = equalizer_process,
        .tail = equalizer_tail,
    };
    return &type;
}

/* ------------------------------------------------------------------------- */

typedef enum filter_parameter
{
    FILTER_KIND,
    FILTER_CUTOFF,
    FILTER_RESONANCE,
    FILTER_RATE,
    FILTER_DEPTH,
    FILTER_FOLLOW,
    FILTER_MIX,
    FILTER_COUNT
} filter_parameter;

static const char *const filter_kinds[] = {"low_pass", "high_pass", "band_pass", "notch"};

static const tb_sound_parameter filter_parameters[FILTER_COUNT] = {
    {.name = "kind",
     .unit = TB_SOUND_UNIT_CHOICE,
     .maximum = 3.0f,
     .choices = filter_kinds,
     .doc = "What it lets through."},
    TB_ROW_HERTZ("cutoff", 1000.0f, "Its frequency."),
    TB_ROW("resonance", TB_SOUND_UNIT_NONE, 0.5f, 20.0f, 1.0f,
           "How much it rings at its frequency."),
    TB_ROW("rate", TB_SOUND_UNIT_HERTZ, 0.01f, 20.0f, 0.5f, "How fast it sweeps."),
    TB_ROW("depth", TB_SOUND_UNIT_NONE, 0.0f, 4.0f, 0.0f, "How many octaves it sweeps each way."),
    TB_ROW("follow", TB_SOUND_UNIT_NONE, -6.0f, 6.0f, 0.0f,
           "How many octaves the loudest sound opens it, as a wah that hears the player."),
    TB_ROW_MIX(1.0f),
};

typedef struct filter_state
{
    tb_filter filters[2];
    tb_lfo sweep;
    double loudness;
} filter_state;

static void filter_process(const tb_effect_block *block)
{
    filter_state *const state = (filter_state *)block->state;
    const float *const values = block->parameters;
    const double up = tb_effect_share(0.005, (double)block->rate);
    const double down = tb_effect_share(0.15, (double)block->rate);
    const float most = block->rate * 0.49f;
    const tb_filter_desc desc = {.kind = (tb_filter_kind)(int)values[FILTER_KIND],
                                 .frequency =
                                     values[FILTER_CUTOFF] < most ? values[FILTER_CUTOFF] : most,
                                 .resonance = values[FILTER_RESONANCE]};
    float scale[TB_EFFECT_MOST_FRAMES] = {0};
    float wet[2][TB_EFFECT_MOST_FRAMES] = {{0}};
    tb_lfo_render(&state->sweep, TB_LFO_SINE, values[FILTER_RATE], block->rate, scale,
                  block->frames);
    for (size_t frame = 0; frame < block->frames; frame++)
    {
        const double level = fabs((double)block->left[frame] + (double)block->right[frame]) * 0.5;
        state->loudness = tb_dsp_keep(state->loudness + (level - state->loudness) *
                                                            (level > state->loudness ? up : down));
        scale[frame] = exp2f(scale[frame] * values[FILTER_DEPTH] +
                             (float)state->loudness * values[FILTER_FOLLOW]);
    }
    tb_filter_render(&state->filters[0], &desc, block->rate, scale, block->left, wet[0],
                     block->frames);
    tb_filter_render(&state->filters[1], &desc, block->rate, scale, block->right, wet[1],
                     block->frames);
    for (size_t frame = 0; frame < block->frames; frame++)
    {
        block->left[frame] = tb_effect_mix(block->left[frame], wet[0][frame], values[FILTER_MIX]);
        block->right[frame] = tb_effect_mix(block->right[frame], wet[1][frame], values[FILTER_MIX]);
    }
}

static float filter_tail(const float *parameters)
{
    /* A filter falls by 96 dB in 11 Q over pi turns of its frequency. */
    return TONE_TAIL + 3.6f * parameters[FILTER_RESONANCE] / parameters[FILTER_CUTOFF];
}

const tb_effect_type *tb_effect_type_filter(void)
{
    static const tb_effect_type type = {
        .name = "filter",
        .label = "Filter",
        .doc = "One filter that stands still, sweeps, or opens as the player plays harder.",
        .version = 1,
        .parameters = filter_parameters,
        .parameter_count = FILTER_COUNT,
        .state_size = sizeof(filter_state),
        .process = filter_process,
        .tail = filter_tail,
    };
    return &type;
}

/* ------------------------------------------------------------------------- */

typedef enum cabinet_parameter
{
    CABINET_SIZE,
    CABINET_MICROPHONE,
    CABINET_BRIGHTNESS,
    CABINET_LEVEL,
    CABINET_COUNT
} cabinet_parameter;

static const tb_sound_parameter cabinet_parameters[CABINET_COUNT] = {
    TB_ROW("size", TB_SOUND_UNIT_NONE, 0.0f, 1.0f, 0.5f,
           "From one small speaker to a closed box of four large ones."),
    TB_ROW("microphone", TB_SOUND_UNIT_NONE, 0.0f, 1.0f, 0.3f,
           "From the middle of the cone, which is bright, to its edge."),
    TB_ROW("brightness", TB_SOUND_UNIT_NONE, 0.0f, 1.0f, 0.5f, "How high the speaker reaches."),
    TB_ROW("level", TB_SOUND_UNIT_DECIBELS, -24.0f, 24.0f, 0.0f, "How loud what leaves it is."),
};

/* A speaker in a box: no lows below its resonance and a bump at it, a dip where the cone and the
 * box cancel, a peak where the cone breaks up, and nothing far above. */
typedef struct cabinet_state
{
    tb_filter lowest[2];
    tb_filter bump[2];
    tb_filter dip[2];
    tb_filter peak[2];
    tb_filter tops[2][2];
} cabinet_state;

static void cabinet_process(const tb_effect_block *block)
{
    cabinet_state *const state = (cabinet_state *)block->state;
    const float *const values = block->parameters;
    const float size = values[CABINET_SIZE];
    const float edge = values[CABINET_MICROPHONE];
    const float resonance = 130.0f - 60.0f * size;
    const float top = (3600.0f + 2600.0f * values[CABINET_BRIGHTNESS]) * (1.0f - 0.3f * edge);
    const float gain = tb_dsp_gain(values[CABINET_LEVEL]);
    filter_both(state->lowest, block, TB_FILTER_HIGH_PASS, resonance, 0.9f, 0.0f);
    filter_both(state->bump, block, TB_FILTER_PEAK, resonance * 1.5f, 1.2f, 2.0f + 2.5f * size);
    filter_both(state->dip, block, TB_FILTER_PEAK, 520.0f - 120.0f * size, 0.8f, -4.0f);
    filter_both(state->peak, block, TB_FILTER_PEAK, 2700.0f - 300.0f * size, 1.3f,
                6.0f - 5.0f * edge);
    /* Two in a row with the resonances of a fourth-order filter: flat, and then 24 dB an octave. */
    filter_both(state->tops[0], block, TB_FILTER_LOW_PASS, top, 0.5412f, 0.0f);
    filter_both(state->tops[1], block, TB_FILTER_LOW_PASS, top, 1.3066f, 0.0f);
    tb_dsp_scale(block->left, gain, block->frames);
    tb_dsp_scale(block->right, gain, block->frames);
}

const tb_effect_type *tb_effect_type_cabinet(void)
{
    static const tb_effect_type type = {
        .name = "cabinet",
        .label = "Speaker cabinet",
        .doc = "A guitar speaker in its box, as a microphone hears it.",
        .version = 1,
        .parameters = cabinet_parameters,
        .parameter_count = CABINET_COUNT,
        .state_size = sizeof(cabinet_state),
        .process = cabinet_process,
        .tail = equalizer_tail,
    };
    return &type;
}
