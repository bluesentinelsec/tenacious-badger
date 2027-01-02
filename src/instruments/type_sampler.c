/* `sampler`: small recordings that a layer carries, each for some notes, played faster for a higher
 * note, through an envelope and a filter.
 *
 * Between samples it reads the cubic through the four around it. What is read more than twice as
 * fast as it was recorded folds its highs back: a recording for every octave keeps clear of that.
 */
#include "chip.h"

#include <math.h>

typedef enum sampler_parameter
{
    ATTACK,
    DECAY,
    SUSTAIN,
    RELEASE,
    CUTOFF,
    RESONANCE,
    CUTOFF_VELOCITY,
    PARAMETER_COUNT
} sampler_parameter;

static const tb_sound_parameter parameters[PARAMETER_COUNT] = {
    TB_CHIP_SECONDS("attack", 0.0f, "How long a note takes to rise."),
    TB_CHIP_SECONDS("decay", 0.0f, "How long it takes to fall to where it is held."),
    TB_CHIP_SHARE("sustain", 1.0f, "How loud it is held."),
    TB_CHIP_SECONDS("release", 0.05f, "How long it takes to fall silent once it is let go."),
    {.name = "cutoff",
     .unit = TB_SOUND_UNIT_HERTZ,
     .minimum = 20.0f,
     .maximum = 20000.0f,
     .normal = 20000.0f,
     .doc = "The frequency above which it is softer."},
    {.name = "resonance",
     .minimum = 0.5f,
     .maximum = 20.0f,
     .normal = 0.7f,
     .doc = "How much its filter rings there."},
    {.name = "cutoff_velocity",
     .maximum = 6.0f,
     .doc = "How many octaves duller the softest note is than the hardest."},
};

typedef struct sampler_voice
{
    tb_envelope envelope;
    tb_filter filter;
    double place; /* In samples, from the recording's first. */
} sampler_voice;

static tb_envelope_desc envelope_of(const float *values)
{
    return TB_LITERAL(tb_envelope_desc){.attack = values[ATTACK],
                                        .decay = values[DECAY],
                                        .sustain = values[SUSTAIN],
                                        .release = values[RELEASE],
                                        .curve = 3.0f};
}

static void start(const tb_voice *voice)
{
    const tb_envelope_desc desc = envelope_of(voice->parameters);
    tb_envelope_start(&((sampler_voice *)voice->state)->envelope, &desc, voice->rate);
}

static void release(const tb_voice *voice)
{
    const tb_envelope_desc desc = envelope_of(voice->parameters);
    tb_envelope_release(&((sampler_voice *)voice->state)->envelope, &desc, voice->rate);
}

/* A sample of a recording, round its loop, and silence outside of it. */
static float sample_at(const tb_instrument_sample *sample, size_t index)
{
    size_t place = index;
    if (sample->loop_end > 0 && place >= sample->loop_end)
    {
        place = sample->loop_start +
                (place - sample->loop_end) % (sample->loop_end - sample->loop_start);
    }
    return place < sample->count ? sample->samples[place] : 0.0f;
}

static float read_between(const tb_instrument_sample *sample, double place)
{
    const size_t whole = (size_t)place;
    const float t = (float)(place - (double)whole);
    const float before = whole > 0 ? sample_at(sample, whole - 1) : 0.0f;
    const float here = sample_at(sample, whole);
    const float next = sample_at(sample, whole + 1);
    const float after = sample_at(sample, whole + 2);
    const float slope = 0.5f * (next - before);
    const float end = 0.5f * (after - here);
    const float rise = next - here;
    return here +
           t * (slope + t * (3.0f * rise - 2.0f * slope - end + t * (slope + end - 2.0f * rise)));
}

static bool render(const tb_voice *voice)
{
    sampler_voice *const state = (sampler_voice *)voice->state;
    const float *const values = voice->parameters;
    const tb_instrument_sample *const sample = tb_chip_sample_of(voice);
    const tb_envelope_desc desc = envelope_of(values);
    const double speed =
        (double)sample->rate / ((double)tb_dsp_note_frequency(sample->root) * (double)voice->rate);
    float levels[TB_VOICE_MOST_FRAMES] = {0};
    for (size_t frame = 0; frame < voice->frames; frame++)
    {
        voice->samples_out[frame] = read_between(sample, state->place);
        state->place += speed * (double)voice->pitch[frame];
        if (sample->loop_end > 0 && state->place >= (double)sample->loop_end + 4.0)
        {
            /* Brought back, so that a place stays exact however long the note is. */
            const double length = (double)(sample->loop_end - sample->loop_start);
            state->place -= length * floor((state->place - (double)sample->loop_start) / length);
        }
    }
    if (values[CUTOFF] < 20000.0f || values[CUTOFF_VELOCITY] > 0.0f)
    {
        const tb_filter_desc filter = {
            .kind = TB_FILTER_LOW_PASS,
            .frequency = values[CUTOFF] * exp2f(values[CUTOFF_VELOCITY] * (voice->velocity - 1.0f)),
            .resonance = values[RESONANCE]};
        tb_filter_render(&state->filter, &filter, voice->rate, NULL, voice->samples_out,
                         voice->samples_out, voice->frames);
    }
    (void)tb_envelope_render(&state->envelope, &desc, voice->rate, levels, voice->frames);
    tb_dsp_multiply(voice->samples_out, levels, voice->frames);
    const bool is_over = sample->loop_end == 0 && state->place > (double)sample->count + 64.0;
    return !is_over && state->envelope.stage != TB_ENVELOPE_IDLE;
}

const tb_instrument_type *tb_instrument_type_sampler(void)
{
    static const tb_instrument_type type = {
        .name = "sampler",
        .label = "Sampler",
        .doc = "Small recordings, each for some notes.",
        .version = 1,
        .parameters = parameters,
        .parameter_count = PARAMETER_COUNT,
        .voice_size = sizeof(sampler_voice),
        .start = start,
        .release = release,
        .render = render,
    };
    return &type;
}
