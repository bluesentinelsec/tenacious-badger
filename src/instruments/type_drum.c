/* `drum`: a skin that is struck, and what rattles with it: kicks, snares, toms, sticks and brushes.
 *
 * Two tones of the skin fall in pitch as it slackens, and noise between two filters is the wires of
 * a snare, the click of a beater or the sweep of a brush. It sounds to its end, whenever it is let
 * go. */
#include "badger/dsp.h"
#include "badger/instrument.h"

#include "../audio/dsp/dsp_internal.h"

typedef enum drum_parameter
{
    SKIN,
    SKIN_DECAY,
    DROP,
    DROP_TIME,
    SECOND,
    SECOND_RATIO,
    DRIVE,
    CLICK,
    NOISE,
    NOISE_ATTACK,
    NOISE_DECAY,
    NOISE_LOW,
    NOISE_HIGH,
    NOISE_RESONANCE,
    NOISE_VELOCITY,
    PARAMETER_COUNT
} drum_parameter;

#define SHARE(name_, normal_, doc_)                                                                \
    {.name = (name_), .maximum = 1.0f, .normal = (normal_), .doc = (doc_)}
#define SECONDS(name_, normal_, doc_)                                                              \
    {.name = (name_),                                                                              \
     .unit = TB_SOUND_UNIT_SECONDS,                                                                \
     .maximum = 10.0f,                                                                             \
     .normal = (normal_),                                                                          \
     .doc = (doc_)}
#define HERTZ(name_, normal_, doc_)                                                                \
    {.name = (name_),                                                                              \
     .unit = TB_SOUND_UNIT_HERTZ,                                                                  \
     .minimum = 20.0f,                                                                             \
     .maximum = 18000.0f,                                                                          \
     .normal = (normal_),                                                                          \
     .doc = (doc_)}

static const tb_sound_parameter parameters[PARAMETER_COUNT] = {
    SHARE("skin", 0.9f, "How much of the skin is heard."),
    SECONDS("skin_decay", 0.35f, "How long it sounds."),
    {.name = "drop",
     .unit = TB_SOUND_UNIT_SEMITONES,
     .maximum = 60.0f,
     .normal = 12.0f,
     .doc = "How far above its note it begins, when it is struck hard."},
    SECONDS("drop_time", 0.04f, "How long it takes to come to its note."),
    SHARE("second", 0.3f, "How much there is of the skin's second tone."),
    {.name = "second_ratio",
     .minimum = 1.0f,
     .maximum = 4.0f,
     .normal = 1.593f,
     .doc = "How many times its note that tone is; 1.593 is that of an even skin."},
    SHARE("drive", 0.0f, "How hard the skin is pushed."),
    SHARE("click", 0.2f, "How much is heard of what strikes it."),
    SHARE("noise", 0.0f, "How much noise there is: wires, or a brush."),
    SECONDS("noise_attack", 0.0f, "How long the noise takes to rise."),
    SECONDS("noise_decay", 0.18f, "How long it takes to fall silent."),
    HERTZ("noise_low", 900.0f, "The lowest of the noise."),
    HERTZ("noise_high", 9000.0f, "The highest of it."),
    {.name = "noise_resonance",
     .minimum = 0.5f,
     .maximum = 12.0f,
     .normal = 0.7f,
     .doc = "How much its filters ring."},
    SHARE("noise_velocity", 0.5f, "How much brighter the noise of a hard note is."),
};

#define CLICK_SECONDS 0.004f

typedef struct drum_voice
{
    double phases[2];
    tb_envelope skin;
    tb_envelope second;
    tb_envelope rattle;
    tb_envelope click;
    tb_noise noise;
    tb_filter low;
    tb_filter high;
    size_t age;
} drum_voice;

static float shortened(const tb_voice *voice, float seconds)
{
    return voice->articulation == TB_ARTICULATION_MUTE ? seconds * 0.3f : seconds;
}

static tb_envelope_desc falls(float attack, float decay)
{
    return TB_LITERAL(tb_envelope_desc){.attack = attack, .decay = decay, .curve = 5.0f};
}

/* The four envelopes of a strike, in the order of its voice. */
static void describe(const tb_voice *voice, tb_envelope_desc *descs)
{
    const float *const values = voice->parameters;
    descs[0] = falls(0.0005f, shortened(voice, values[SKIN_DECAY]));
    descs[1] = falls(0.0005f, shortened(voice, values[SKIN_DECAY] * 0.6f));
    descs[2] = falls(values[NOISE_ATTACK], shortened(voice, values[NOISE_DECAY]));
    descs[3] = falls(0.0f, CLICK_SECONDS);
}

static void start(const tb_voice *voice)
{
    drum_voice *const state = (drum_voice *)voice->state;
    tb_envelope_desc descs[4] = {TB_ZERO};
    describe(voice, descs);
    tb_envelope_start(&state->skin, &descs[0], voice->rate);
    tb_envelope_start(&state->second, &descs[1], voice->rate);
    tb_envelope_start(&state->rattle, &descs[2], voice->rate);
    tb_envelope_start(&state->click, &descs[3], voice->rate);
    tb_noise_start(&state->noise, voice->seed);
}

static void add_skin(const tb_voice *voice, drum_voice *state, const float *skin,
                     const float *second)
{
    const float *const values = voice->parameters;
    const float push = 1.0f + 6.0f * values[DRIVE];
    const float drop = values[DROP] * (0.5f + 0.5f * voice->velocity) / 12.0f;
    for (size_t frame = 0; frame < voice->frames; frame++)
    {
        const float seconds = (float)(state->age + frame) / voice->rate;
        const float above =
            values[DROP_TIME] > 0.0f ? drop * expf(-4.0f * seconds / values[DROP_TIME]) : 0.0f;
        const double speed = (double)(voice->pitch[frame] * exp2f(above) / voice->rate);
        float sample = (float)tb_dsp_sine_at(state->phases[0]) * skin[frame] +
                       (float)tb_dsp_sine_at(state->phases[1]) * second[frame] * values[SECOND];
        state->phases[0] = tb_dsp_turn(state->phases[0] + speed);
        state->phases[1] = tb_dsp_turn(state->phases[1] + speed * (double)values[SECOND_RATIO]);
        if (values[DRIVE] > 0.0f)
        {
            sample = tanhf(sample * push) / sqrtf(push);
        }
        voice->samples_out[frame] = sample * values[SKIN];
    }
}

static void add_noise(const tb_voice *voice, drum_voice *state, const float *rattle,
                      const float *click)
{
    const float *const values = voice->parameters;
    const float opened = exp2f(2.0f * values[NOISE_VELOCITY] * (voice->velocity - 1.0f));
    const tb_filter_desc low = {.kind = TB_FILTER_HIGH_PASS,
                                .frequency = values[NOISE_LOW],
                                .resonance = values[NOISE_RESONANCE]};
    const tb_filter_desc high = {.kind = TB_FILTER_LOW_PASS,
                                 .frequency = values[NOISE_HIGH] * opened,
                                 .resonance = values[NOISE_RESONANCE]};
    float noise[TB_VOICE_MOST_FRAMES] = {0};
    tb_noise_render(&state->noise, TB_NOISE_WHITE, noise, voice->frames);
    for (size_t frame = 0; frame < voice->frames; frame++)
    {
        voice->samples_out[frame] += noise[frame] * click[frame] * values[CLICK];
        noise[frame] *= rattle[frame] * values[NOISE];
    }
    tb_filter_render(&state->low, &low, voice->rate, NULL, noise, noise, voice->frames);
    tb_filter_render(&state->high, &high, voice->rate, NULL, noise, noise, voice->frames);
    tb_dsp_mix(voice->samples_out, noise, 1.0f, voice->frames);
}

static bool render(const tb_voice *voice)
{
    drum_voice *const state = (drum_voice *)voice->state;
    tb_envelope_desc descs[4] = {TB_ZERO};
    float levels[4][TB_VOICE_MOST_FRAMES] = {{0}};
    tb_envelope *const envelopes[4] = {&state->skin, &state->second, &state->rattle, &state->click};
    bool sounds = false;
    describe(voice, descs);
    for (size_t index = 0; index < 4; index++)
    {
        (void)tb_envelope_render(envelopes[index], &descs[index], voice->rate, levels[index],
                                 voice->frames);
        sounds = sounds || envelopes[index]->stage != TB_ENVELOPE_IDLE;
    }
    add_skin(voice, state, levels[0], levels[1]);
    add_noise(voice, state, levels[2], levels[3]);
    state->age += voice->frames;
    return sounds;
}

const tb_instrument_type *tb_instrument_type_drum(void)
{
    static const tb_instrument_type type = {
        .name = "drum",
        .label = "Drum",
        .doc = "A skin that is struck, with wires, a stick or a brush.",
        .version = 1,
        .parameters = parameters,
        .parameter_count = PARAMETER_COUNT,
        .voice_size = sizeof(drum_voice),
        .start = start,
        .render = render,
    };
    return &type;
}
