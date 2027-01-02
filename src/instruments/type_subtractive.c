/* `subtractive`: what most synthesizers of the seventies and eighties are. Two oscillators, one
 * that may be several slightly out of tune, a third an octave below and noise go through a drive
 * and a filter that an envelope and a slow oscillator move. */
#include "badger/instrument.h"

#include "badger/dsp.h"

#include <math.h>

#define MOST_UNISON 7

typedef enum subtractive_parameter
{
    WAVE_1,
    DUTY_1,
    LEVEL_1,
    UNISON,
    DETUNE,
    WAVE_2,
    DUTY_2,
    LEVEL_2,
    TUNE_2,
    FINE_2,
    SUB_LEVEL,
    NOISE_LEVEL,
    DRIVE,
    FILTER,
    CUTOFF,
    RESONANCE,
    TRACKING,
    FILTER_AMOUNT,
    FILTER_VELOCITY,
    FILTER_ATTACK,
    FILTER_DECAY,
    FILTER_SUSTAIN,
    FILTER_RELEASE,
    ATTACK,
    DECAY,
    SUSTAIN,
    RELEASE,
    LFO_WAVE,
    LFO_RATE,
    LFO_FILTER,
    LFO_DUTY,
    PARAMETER_COUNT
} subtractive_parameter;

static const char *const waves[] = {"sine", "triangle", "sawtooth", "square"};
static const char *const filters[] = {"low_pass", "high_pass", "band_pass", "notch"};
static const char *const lfo_waves[] = {"sine", "triangle", "rise", "fall", "square", "random"};

#define SHARE(name_, normal_, doc_)                                                                \
    {.name = (name_), .maximum = 1.0f, .normal = (normal_), .doc = (doc_)}
#define DUTY(name_, doc_)                                                                          \
    {.name = (name_), .minimum = 0.02f, .maximum = 0.98f, .normal = 0.5f, .doc = (doc_)}
#define SECONDS(name_, normal_, doc_)                                                              \
    {.name = (name_),                                                                              \
     .unit = TB_SOUND_UNIT_SECONDS,                                                                \
     .maximum = 20.0f,                                                                             \
     .normal = (normal_),                                                                          \
     .doc = (doc_)}

static const tb_sound_parameter parameters[PARAMETER_COUNT] = {
    {.name = "wave_1",
     .unit = TB_SOUND_UNIT_CHOICE,
     .maximum = 3.0f,
     .normal = 2.0f,
     .choices = waves,
     .doc = "The first oscillator's shape."},
    DUTY("duty_1", "How much of a square wave is high."),
    SHARE("level_1", 0.7f, "How much of the first oscillator there is."),
    {.name = "unison",
     .unit = TB_SOUND_UNIT_COUNT,
     .minimum = 1.0f,
     .maximum = (float)MOST_UNISON,
     .normal = 1.0f,
     .doc = "How many of the first oscillator there are, out of tune with each other."},
    {.name = "detune",
     .unit = TB_SOUND_UNIT_CENTS,
     .maximum = 100.0f,
     .normal = 12.0f,
     .doc = "How far the outermost of them are from the note."},
    {.name = "wave_2",
     .unit = TB_SOUND_UNIT_CHOICE,
     .maximum = 3.0f,
     .normal = 2.0f,
     .choices = waves,
     .doc = "The second oscillator's shape."},
    DUTY("duty_2", "How much of a square wave is high."),
    SHARE("level_2", 0.0f, "How much of the second oscillator there is."),
    {.name = "tune_2",
     .unit = TB_SOUND_UNIT_SEMITONES,
     .minimum = -36.0f,
     .maximum = 36.0f,
     .doc = "How far above the first the second is."},
    {.name = "fine_2",
     .unit = TB_SOUND_UNIT_CENTS,
     .minimum = -100.0f,
     .maximum = 100.0f,
     .normal = 7.0f,
     .doc = "How far out of tune with the first it is."},
    SHARE("sub_level", 0.0f, "How much there is of a square an octave below."),
    SHARE("noise_level", 0.0f, "How much noise there is."),
    SHARE("drive", 0.0f, "How hard it is pushed before the filter."),
    {.name = "filter",
     .unit = TB_SOUND_UNIT_CHOICE,
     .maximum = 3.0f,
     .choices = filters,
     .doc = "What the filter lets through."},
    {.name = "cutoff",
     .unit = TB_SOUND_UNIT_HERTZ,
     .minimum = 20.0f,
     .maximum = 20000.0f,
     .normal = 4000.0f,
     .doc = "The filter's frequency."},
    {.name = "resonance",
     .minimum = 0.5f,
     .maximum = 20.0f,
     .normal = 0.8f,
     .doc = "How much the filter rings at its frequency."},
    SHARE("tracking", 0.3f, "How far the filter follows the note played."),
    {.name = "filter_amount",
     .minimum = -8.0f,
     .maximum = 8.0f,
     .normal = 1.0f,
     .doc = "How many octaves its envelope opens the filter."},
    {.name = "filter_velocity",
     .maximum = 4.0f,
     .normal = 0.5f,
     .doc = "How many octaves a hard note opens the filter."},
    SECONDS("filter_attack", 0.005f, "How long the filter takes to open."),
    SECONDS("filter_decay", 0.4f, "How long it takes to close to where it is held."),
    SHARE("filter_sustain", 0.3f, "How far open it is held."),
    SECONDS("filter_release", 0.3f, "How long it takes to close once the note is let go."),
    SECONDS("attack", 0.005f, "How long a note takes to rise."),
    SECONDS("decay", 0.3f, "How long it takes to fall to where it is held."),
    SHARE("sustain", 0.8f, "How loud it is held."),
    SECONDS("release", 0.2f, "How long it takes to fall silent once it is let go."),
    {.name = "lfo_wave",
     .unit = TB_SOUND_UNIT_CHOICE,
     .maximum = 5.0f,
     .choices = lfo_waves,
     .doc = "The slow oscillator's shape."},
    {.name = "lfo_rate",
     .unit = TB_SOUND_UNIT_HERTZ,
     .minimum = 0.01f,
     .maximum = 30.0f,
     .normal = 1.0f,
     .doc = "How fast it is."},
    {.name = "lfo_filter",
     .maximum = 4.0f,
     .doc = "How many octaves it moves the filter each way."},
    SHARE("lfo_duty", 0.0f, "How far it moves the duty of square waves."),
};

typedef struct subtractive_voice
{
    tb_oscillator first[MOST_UNISON];
    tb_oscillator second;
    tb_oscillator sub;
    tb_noise noise;
    tb_filter filter;
    tb_envelope loudness;
    tb_envelope opening;
    tb_lfo slow;
    float duty_shift;
} subtractive_voice;

static tb_envelope_desc loudness_of(const float *values)
{
    return TB_LITERAL(tb_envelope_desc){.attack = values[ATTACK],
                                        .decay = values[DECAY],
                                        .sustain = values[SUSTAIN],
                                        .release = values[RELEASE],
                                        .curve = 4.0f};
}

static tb_envelope_desc opening_of(const float *values)
{
    return TB_LITERAL(tb_envelope_desc){.attack = values[FILTER_ATTACK],
                                        .decay = values[FILTER_DECAY],
                                        .sustain = values[FILTER_SUSTAIN],
                                        .release = values[FILTER_RELEASE],
                                        .curve = 4.0f};
}

static void start(const tb_voice *voice)
{
    subtractive_voice *const state = (subtractive_voice *)voice->state;
    const tb_envelope_desc loudness = loudness_of(voice->parameters);
    const tb_envelope_desc opening = opening_of(voice->parameters);
    /* Oscillators of a unison that began together would sound as one until they drift apart. */
    for (size_t index = 1; index < MOST_UNISON; index++)
    {
        const uint32_t turned = voice->seed * (uint32_t)(2 * index + 1);
        state->first[index].phase = (double)turned * (1.0 / 4294967296.0);
    }
    tb_noise_start(&state->noise, voice->seed);
    tb_lfo_start(&state->slow, 0.0f, voice->seed);
    tb_envelope_start(&state->loudness, &loudness, voice->rate);
    tb_envelope_start(&state->opening, &opening, voice->rate);
}

static void release(const tb_voice *voice)
{
    subtractive_voice *const state = (subtractive_voice *)voice->state;
    const tb_envelope_desc loudness = loudness_of(voice->parameters);
    const tb_envelope_desc opening = opening_of(voice->parameters);
    tb_envelope_release(&state->loudness, &loudness, voice->rate);
    tb_envelope_release(&state->opening, &opening, voice->rate);
}

static float octaves(float count)
{
    return exp2f(count);
}

/* An oscillator at the voice's pitch times `ratio`, added to what there is. */
static void add_oscillator(const tb_voice *voice, tb_oscillator *oscillator, tb_wave wave,
                           float duty, float ratio, float level, float *sum)
{
    float samples[TB_VOICE_MOST_FRAMES] = {0};
    const tb_oscillator_desc desc = {.wave = wave, .frequency = ratio, .duty = duty};
    tb_oscillator_render(oscillator, &desc, voice->rate, voice->pitch, NULL, samples,
                         voice->frames);
    tb_dsp_mix(sum, samples, level, voice->frames);
}

static void add_sources(const tb_voice *voice, subtractive_voice *state, float *sum)
{
    const float *const values = voice->parameters;
    const float duty_shift = state->duty_shift;
    const size_t unison = (size_t)values[UNISON];
    const float level = values[LEVEL_1] / sqrtf((float)unison);
    for (size_t index = 0; index < unison && level > 0.0f; index++)
    {
        const float place = unison > 1 ? 2.0f * (float)index / (float)(unison - 1) - 1.0f : 0.0f;
        add_oscillator(voice, &state->first[index], (tb_wave)(int)values[WAVE_1],
                       values[DUTY_1] + duty_shift, octaves(place * values[DETUNE] / 1200.0f),
                       level, sum);
    }
    if (values[LEVEL_2] > 0.0f)
    {
        add_oscillator(
            voice, &state->second, (tb_wave)(int)values[WAVE_2], values[DUTY_2] + duty_shift,
            octaves((values[TUNE_2] + values[FINE_2] * 0.01f) / 12.0f), values[LEVEL_2], sum);
    }
    if (values[SUB_LEVEL] > 0.0f)
    {
        add_oscillator(voice, &state->sub, TB_WAVE_SQUARE, 0.5f, 0.5f, values[SUB_LEVEL], sum);
    }
    if (values[NOISE_LEVEL] > 0.0f)
    {
        float samples[TB_VOICE_MOST_FRAMES] = {0};
        tb_noise_render(&state->noise, TB_NOISE_WHITE, samples, voice->frames);
        tb_dsp_mix(sum, samples, values[NOISE_LEVEL], voice->frames);
    }
}

static bool render(const tb_voice *voice)
{
    subtractive_voice *const state = (subtractive_voice *)voice->state;
    const float *const values = voice->parameters;
    const tb_envelope_desc loudness = loudness_of(values);
    const tb_envelope_desc opening = opening_of(values);
    float levels[TB_VOICE_MOST_FRAMES] = {0};
    float opens[TB_VOICE_MOST_FRAMES] = {0};
    float slow[TB_VOICE_MOST_FRAMES] = {0};
    float *const out = voice->samples_out;
    tb_dsp_clear(out, voice->frames);
    /* It waits while it moves nothing, which most instruments leave it at. */
    if (values[LFO_FILTER] > 0.0f || values[LFO_DUTY] > 0.0f)
    {
        tb_lfo_render(&state->slow, (tb_lfo_wave)(int)values[LFO_WAVE], values[LFO_RATE],
                      voice->rate, slow, voice->frames);
    }
    if (voice->since_tick == 0)
    {
        state->duty_shift = slow[0] * values[LFO_DUTY] * 0.48f;
    }
    add_sources(voice, state, out);
    if (values[DRIVE] > 0.0f)
    {
        const float push = 1.0f + 8.0f * values[DRIVE];
        for (size_t frame = 0; frame < voice->frames; frame++)
        {
            out[frame] = tanhf(out[frame] * push) / sqrtf(push);
        }
    }
    (void)tb_envelope_render(&state->opening, &opening, voice->rate, opens, voice->frames);
    for (size_t frame = 0; frame < voice->frames; frame++)
    {
        opens[frame] =
            octaves(opens[frame] * values[FILTER_AMOUNT] + slow[frame] * values[LFO_FILTER] +
                    voice->velocity * values[FILTER_VELOCITY]);
    }
    const tb_filter_desc filter = {
        .kind = (tb_filter_kind)(int)values[FILTER],
        .frequency = values[CUTOFF] * octaves((voice->note - 60.0f) / 12.0f * values[TRACKING]),
        .resonance = values[RESONANCE]};
    tb_filter_render(&state->filter, &filter, voice->rate, opens, out, out, voice->frames);
    (void)tb_envelope_render(&state->loudness, &loudness, voice->rate, levels, voice->frames);
    tb_dsp_multiply(out, levels, voice->frames);
    return state->loudness.stage != TB_ENVELOPE_IDLE;
}

const tb_instrument_type *tb_instrument_type_subtractive(void)
{
    static const tb_instrument_type type = {
        .name = "subtractive",
        .label = "Subtractive synthesizer",
        .doc = "Two oscillators, one below and noise, through a filter that moves.",
        .version = 1,
        .parameters = parameters,
        .parameter_count = PARAMETER_COUNT,
        .voice_size = sizeof(subtractive_voice),
        .start = start,
        .release = release,
        .render = render,
    };
    return &type;
}
