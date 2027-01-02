/* `cymbal`: a plate of metal, as the many tones that it rings with: hi-hats, rides, crashes and
 * bells.
 *
 * Each tone is a turning point that shrinks. A stick sets all of them going at once, and what is
 * hit hard passes its energy on to the high ones a little later: the noise that swells and is
 * called its wash. Where its tones are is its `character`, the same at every strike, as of one
 * cymbal. */
#include "badger/dsp.h"
#include "badger/instrument.h"

#include "../audio/dsp/dsp_internal.h"

typedef enum cymbal_parameter
{
    TONES,
    CHARACTER,
    SPREAD,
    RING,
    HIGH_RING,
    BRIGHTNESS,
    BELL,
    STICK,
    WASH,
    WASH_ATTACK,
    WASH_DECAY,
    WASH_TONE,
    RELEASE,
    PARAMETER_COUNT
} cymbal_parameter;

#define MOST_TONES 64
#define BELL_TONES 5

#define SHARE(name_, normal_, doc_)                                                                \
    {.name = (name_), .maximum = 1.0f, .normal = (normal_), .doc = (doc_)}
#define SECONDS(name_, normal_, doc_)                                                              \
    {.name = (name_),                                                                              \
     .unit = TB_SOUND_UNIT_SECONDS,                                                                \
     .maximum = 20.0f,                                                                             \
     .normal = (normal_),                                                                          \
     .doc = (doc_)}

static const tb_sound_parameter parameters[PARAMETER_COUNT] = {
    {.name = "tones",
     .unit = TB_SOUND_UNIT_COUNT,
     .minimum = 4.0f,
     .maximum = (float)MOST_TONES,
     .normal = 48.0f,
     .doc = "How many tones it rings with."},
    {.name = "character",
     .unit = TB_SOUND_UNIT_COUNT,
     .maximum = 999.0f,
     .normal = 1.0f,
     .doc = "Which cymbal it is: each number has its tones elsewhere."},
    {.name = "spread",
     .minimum = 1.0f,
     .maximum = 60.0f,
     .normal = 24.0f,
     .doc = "How many times its note its highest tone is."},
    SECONDS("ring", 3.0f, "How long its low tones ring."),
    SHARE("high_ring", 0.3f, "How long its highest ring beside them."),
    SHARE("brightness", 0.5f, "How loud its high tones are beside its low ones."),
    SHARE("bell", 0.0f, "How much it is struck on its bell, where few tones are loudest."),
    SHARE("stick", 0.4f, "How much is heard of the stick's tip."),
    SHARE("wash", 0.3f, "How much noise swells after it is struck."),
    SECONDS("wash_attack", 0.02f, "How long that takes."),
    SECONDS("wash_decay", 1.2f, "How long it takes to fall."),
    {.name = "wash_tone",
     .unit = TB_SOUND_UNIT_HERTZ,
     .minimum = 200.0f,
     .maximum = 16000.0f,
     .normal = 6000.0f,
     .doc = "Where the noise is."},
    SECONDS("release", 0.0f, "How long it rings once it is let go; 0 lets it ring."),
};

typedef struct cymbal_voice
{
    float across[MOST_TONES];
    float up[MOST_TONES];
    float turn_across[MOST_TONES];
    float turn_up[MOST_TONES];
    size_t count; /* Those that still ring. */
    tb_envelope wash;
    tb_envelope tip;
    tb_noise noise;
    tb_filter wash_filter;
    tb_filter tip_filter;
    tb_ramp held;
    bool let_go;
} cymbal_voice;

static tb_envelope_desc wash_of(const tb_voice *voice)
{
    const float shorter = voice->articulation == TB_ARTICULATION_MUTE ? 0.15f : 1.0f;
    return TB_LITERAL(tb_envelope_desc){.attack = voice->parameters[WASH_ATTACK],
                                        .decay = voice->parameters[WASH_DECAY] * shorter,
                                        .curve = 4.0f};
}

static const tb_envelope_desc tip_desc = {.decay = 0.006f, .curve = 3.0f};

static double random_share(uint32_t *random)
{
    return (double)tb_dsp_random(random) * (1.0 / 4294967296.0);
}

static void start(const tb_voice *voice)
{
    /* The loudest of a bell, as times its note. */
    static const double bell_tones[BELL_TONES] = {1.0, 2.37, 3.91, 5.63, 7.9};
    cymbal_voice *const state = (cymbal_voice *)voice->state;
    const float *const values = voice->parameters;
    const size_t tones = (size_t)values[TONES];
    const double rate = (double)voice->rate;
    const double shorter = voice->articulation == TB_ARTICULATION_MUTE ? 0.15 : 1.0;
    const double spread = log2((double)values[SPREAD]);
    const double bell = (double)values[BELL];
    uint32_t random = (uint32_t)values[CHARACTER] * 7919u + 17u;
    uint32_t strike = voice->seed;
    const tb_envelope_desc wash = wash_of(voice);
    double loudness = 0.0;
    for (size_t index = 0; index < tones; index++)
    {
        const bool of_bell = index < BELL_TONES;
        const double place = ((double)index + random_share(&random)) / (double)tones;
        /* Closer together the higher they are, as a plate's are. */
        const double octaves = spread * sqrt(place);
        const double ratio = of_bell && bell > 0.0 ? bell_tones[index] : exp2(octaves);
        const double frequency = (double)voice->pitch[0] * ratio;
        const double bright = exp2((octaves - spread) * 3.0 * (1.0 - (double)values[BRIGHTNESS])) *
                              (1.0 + (double)voice->velocity * place);
        const double strength = (of_bell ? bright + 1.5 * bell : bright * (1.0 - 0.85 * bell)) *
                                (0.6 + 0.8 * random_share(&random)) *
                                (0.85 + 0.3 * random_share(&strike));
        const double ring = (double)values[RING] * shorter *
                            (1.0 + place * ((double)values[HIGH_RING] - 1.0)) *
                            (0.6 + 0.8 * random_share(&random));
        if (frequency > rate * 0.45)
        {
            continue;
        }
        const double shrink = ring > 0.001 ? exp(-6.907755 / (ring * rate)) : 0.0;
        const double turns = frequency / rate;
        state->turn_across[state->count] = (float)(shrink * tb_dsp_sine_at(turns + 0.25));
        state->turn_up[state->count] = (float)(shrink * tb_dsp_sine_at(turns));
        /* Each begins at its middle, so that nothing steps. */
        state->across[state->count] = (float)strength;
        loudness += strength * strength;
        state->count++;
    }
    for (size_t index = 0; index < state->count; index++)
    {
        state->across[index] *= (float)(0.35 / sqrt(loudness));
    }
    tb_noise_start(&state->noise, voice->seed);
    tb_envelope_start(&state->wash, &wash, voice->rate);
    tb_envelope_start(&state->tip, &tip_desc, voice->rate);
    tb_ramp_set(&state->held, 1.0f);
}

static void release(const tb_voice *voice)
{
    cymbal_voice *const state = (cymbal_voice *)voice->state;
    const float seconds = voice->parameters[RELEASE];
    if (seconds > 0.0f)
    {
        state->let_go = true;
        tb_ramp_to(&state->held, 0.0f, (size_t)(seconds * voice->rate) + 1);
    }
}

/* Turn every tone by a frame, for each frame, and add them up. */
static void add_tones(const tb_voice *voice, cymbal_voice *state)
{
    const size_t count = state->count;
    for (size_t frame = 0; frame < voice->frames; frame++)
    {
        float sum = 0.0f;
        for (size_t index = 0; index < count; index++)
        {
            const float across = state->across[index] * state->turn_across[index] -
                                 state->up[index] * state->turn_up[index];
            const float up = state->across[index] * state->turn_up[index] +
                             state->up[index] * state->turn_across[index];
            state->across[index] = across;
            state->up[index] = up;
            sum += up;
        }
        voice->samples_out[frame] = sum;
    }
}

/* Forget the tones that have died away. */
static void drop_silent(cymbal_voice *state)
{
    size_t kept = 0;
    for (size_t index = 0; index < state->count; index++)
    {
        const float size =
            state->across[index] * state->across[index] + state->up[index] * state->up[index];
        if (size > 1e-12f)
        {
            state->across[kept] = state->across[index];
            state->up[kept] = state->up[index];
            state->turn_across[kept] = state->turn_across[index];
            state->turn_up[kept] = state->turn_up[index];
            kept++;
        }
    }
    state->count = kept;
}

static bool render(const tb_voice *voice)
{
    cymbal_voice *const state = (cymbal_voice *)voice->state;
    const float *const values = voice->parameters;
    const tb_envelope_desc wash = wash_of(voice);
    const tb_filter_desc wash_filter = {
        .kind = TB_FILTER_BAND_PASS, .frequency = values[WASH_TONE], .resonance = 0.6f};
    const tb_filter_desc tip_filter = {
        .kind = TB_FILTER_HIGH_PASS, .frequency = 5000.0f, .resonance = 0.8f};
    float noise[TB_VOICE_MOST_FRAMES] = {0};
    float washes[TB_VOICE_MOST_FRAMES] = {0};
    float tips[TB_VOICE_MOST_FRAMES] = {0};
    if (voice->since_tick == 0)
    {
        drop_silent(state);
    }
    add_tones(voice, state);
    tb_noise_render(&state->noise, TB_NOISE_WHITE, noise, voice->frames);
    (void)tb_envelope_render(&state->wash, &wash, voice->rate, washes, voice->frames);
    (void)tb_envelope_render(&state->tip, &tip_desc, voice->rate, tips, voice->frames);
    tb_dsp_multiply(washes, noise, voice->frames);
    tb_dsp_multiply(tips, noise, voice->frames);
    tb_filter_render(&state->wash_filter, &wash_filter, voice->rate, NULL, washes, washes,
                     voice->frames);
    tb_filter_render(&state->tip_filter, &tip_filter, voice->rate, NULL, tips, tips, voice->frames);
    tb_dsp_mix(voice->samples_out, washes, values[WASH] * (0.3f + 0.7f * voice->velocity),
               voice->frames);
    tb_dsp_mix(voice->samples_out, tips, values[STICK] * 0.5f, voice->frames);
    tb_ramp_apply(&state->held, voice->samples_out, voice->frames);
    const bool is_held = !state->let_go || state->held.left > 0;
    return is_held && (state->count > 0 || state->wash.stage != TB_ENVELOPE_IDLE ||
                       state->tip.stage != TB_ENVELOPE_IDLE);
}

const tb_instrument_type *tb_instrument_type_cymbal(void)
{
    static const tb_instrument_type type = {
        .name = "cymbal",
        .label = "Cymbal",
        .doc = "A plate of metal that rings with many tones.",
        .version = 1,
        .parameters = parameters,
        .parameter_count = PARAMETER_COUNT,
        .voice_size = sizeof(cymbal_voice),
        .start = start,
        .release = release,
        .render = render,
    };
    return &type;
}
