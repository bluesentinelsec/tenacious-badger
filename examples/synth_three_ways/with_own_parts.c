/* The third way: the second, with an oscillator and a mix of this program's
 * own in place of the library's. The sequence, the presets, the voices, the
 * echo and the rest are as they were. */
#include "tune.h"
#include "with_a_band.h"

#include "badger/dsp.h"

#include <math.h>

#define BLOCK 256
/* Where the mix begins to give way, so that it is never past full scale. */
#define KNEE 0.7f

/* ---------------------------------------------------------------------------
 * A kind of instrument whose waves are written here.
 * ------------------------------------------------------------------------- */

enum
{
    LEVEL_1,
    LEVEL_2,
    TUNE_2,
    FINE_2,
    CUTOFF,
    RESONANCE,
    FILTER_AMOUNT,
    FILTER_ATTACK,
    FILTER_DECAY,
    FILTER_SUSTAIN,
    FILTER_RELEASE,
    ATTACK,
    DECAY,
    SUSTAIN,
    RELEASE,
    PARAMETER_COUNT
};

/* Called what the library's own are, so that the presets are the same. */
static const tb_sound_parameter parameters[PARAMETER_COUNT] = {
    {.name = "level_1", .maximum = 1.0f, .normal = 0.7f},
    {.name = "level_2", .maximum = 1.0f},
    {.name = "tune_2", .unit = TB_SOUND_UNIT_SEMITONES, .minimum = -36.0f, .maximum = 36.0f},
    {.name = "fine_2", .unit = TB_SOUND_UNIT_CENTS, .minimum = -100.0f, .maximum = 100.0f},
    {.name = "cutoff",
     .unit = TB_SOUND_UNIT_HERTZ,
     .minimum = 20.0f,
     .maximum = 20000.0f,
     .normal = 4000.0f},
    {.name = "resonance", .minimum = 0.5f, .maximum = 20.0f, .normal = 0.8f},
    {.name = "filter_amount", .minimum = -8.0f, .maximum = 8.0f, .normal = 1.0f},
    {.name = "filter_attack", .unit = TB_SOUND_UNIT_SECONDS, .maximum = 20.0f, .normal = 0.005f},
    {.name = "filter_decay", .unit = TB_SOUND_UNIT_SECONDS, .maximum = 20.0f, .normal = 0.4f},
    {.name = "filter_sustain", .maximum = 1.0f, .normal = 0.3f},
    {.name = "filter_release", .unit = TB_SOUND_UNIT_SECONDS, .maximum = 20.0f, .normal = 0.3f},
    {.name = "attack", .unit = TB_SOUND_UNIT_SECONDS, .maximum = 20.0f, .normal = 0.005f},
    {.name = "decay", .unit = TB_SOUND_UNIT_SECONDS, .maximum = 20.0f, .normal = 0.3f},
    {.name = "sustain", .maximum = 1.0f, .normal = 0.8f},
    {.name = "release", .unit = TB_SOUND_UNIT_SECONDS, .maximum = 20.0f, .normal = 0.2f}};

typedef struct own_voice
{
    float phases[2]; /* Turns. */
    tb_filter filter;
    tb_envelope loudness;
    tb_envelope opening;
} own_voice;

static tb_envelope_desc envelope_of(const float *values)
{
    return (tb_envelope_desc){.attack = values[0],
                              .decay = values[1],
                              .sustain = values[2],
                              .release = values[3],
                              .curve = 4.0f};
}

/* What is taken from a wave that jumps, next to the jump, so that it turns
 * the corner as a wave with no tones above half the rate would. */
static float corner(float phase, float step)
{
    if (phase < step)
    {
        const float from = phase / step;
        return from + from - from * from - 1.0f;
    }
    if (phase > 1.0f - step)
    {
        const float to = (phase - 1.0f) / step;
        return to * to + to + to + 1.0f;
    }
    return 0.0f;
}

static float saw(float phase, float step)
{
    return 2.0f * phase - 1.0f - corner(phase, step);
}

/* A sawtooth, and a square made of two of them half a turn apart. */
static void add_waves(const tb_voice *voice, own_voice *state)
{
    const float *const values = voice->parameters;
    const float ratio = exp2f((values[TUNE_2] + values[FINE_2] * 0.01f) / 12.0f);

    for (size_t frame = 0; frame < voice->frames; frame++)
    {
        const float step = voice->pitch[frame] / voice->rate;
        const float second = state->phases[1];
        const float half = second < 0.5f ? second + 0.5f : second - 0.5f;
        voice->samples_out[frame] =
            values[LEVEL_1] * saw(state->phases[0], step) +
            values[LEVEL_2] * (saw(half, step * ratio) - saw(second, step * ratio));
        state->phases[0] += step;
        state->phases[1] += step * ratio;
        state->phases[0] -= state->phases[0] >= 1.0f ? 1.0f : 0.0f;
        state->phases[1] -= state->phases[1] >= 1.0f ? 1.0f : 0.0f;
    }
}

static void start(const tb_voice *voice)
{
    own_voice *const state = voice->state;
    const tb_envelope_desc loudness = envelope_of(voice->parameters + ATTACK);
    const tb_envelope_desc opening = envelope_of(voice->parameters + FILTER_ATTACK);

    tb_envelope_start(&state->loudness, &loudness, voice->rate);
    tb_envelope_start(&state->opening, &opening, voice->rate);
}

static void release(const tb_voice *voice)
{
    own_voice *const state = voice->state;
    const tb_envelope_desc loudness = envelope_of(voice->parameters + ATTACK);
    const tb_envelope_desc opening = envelope_of(voice->parameters + FILTER_ATTACK);

    tb_envelope_release(&state->loudness, &loudness, voice->rate);
    tb_envelope_release(&state->opening, &opening, voice->rate);
}

static bool render_voice(const tb_voice *voice)
{
    own_voice *const state = voice->state;
    const float *const values = voice->parameters;
    const tb_envelope_desc loudness = envelope_of(values + ATTACK);
    const tb_envelope_desc opening = envelope_of(values + FILTER_ATTACK);
    const tb_filter_desc filter = {
        .kind = TB_FILTER_LOW_PASS, .frequency = values[CUTOFF], .resonance = values[RESONANCE]};
    float levels[TB_VOICE_MOST_FRAMES] = {0};

    add_waves(voice, state);
    (void)tb_envelope_render(&state->opening, &opening, voice->rate, levels, voice->frames);
    for (size_t frame = 0; frame < voice->frames; frame++)
    {
        levels[frame] = exp2f(levels[frame] * values[FILTER_AMOUNT]);
    }
    tb_filter_render(&state->filter, &filter, voice->rate, levels, voice->samples_out,
                     voice->samples_out, voice->frames);
    (void)tb_envelope_render(&state->loudness, &loudness, voice->rate, levels, voice->frames);
    tb_dsp_multiply(voice->samples_out, levels, voice->frames);
    return state->loudness.stage != TB_ENVELOPE_IDLE;
}

static const tb_instrument_type own_type = {.name = "own",
                                            .label = "Waves of our own",
                                            .version = 1,
                                            .parameters = parameters,
                                            .parameter_count = PARAMETER_COUNT,
                                            .voice_size = sizeof(own_voice),
                                            .start = start,
                                            .release = release,
                                            .render = render_voice};

/* ---------------------------------------------------------------------------
 * A mix that is done here.
 * ------------------------------------------------------------------------- */

/* Each part to an output of its own, and nothing to the master. */
static bool mix_apart(tb_sound_graph *graph)
{
    return tb_sound_graph_add(graph, TB_SOUND_NODE_OUTPUT, "lead_out") == TB_SOUND_GRAPH_OK &&
           tb_sound_graph_add(graph, TB_SOUND_NODE_OUTPUT, "bass_out") == TB_SOUND_GRAPH_OK &&
           tb_sound_graph_send(graph, "echo", "lead_out", 0.0f) == TB_SOUND_GRAPH_OK &&
           tb_sound_graph_send(graph, "bass", "bass_out", 0.0f) == TB_SOUND_GRAPH_OK;
}

/* The policy: what is loud gives way smoothly, and never clips. */
static float give_way(float sample)
{
    const float size = fabsf(sample);
    const float room = 1.0f - KNEE;

    return size <= KNEE ? sample : copysignf(KNEE + room * tanhf((size - KNEE) / room), sample);
}

static void *open_own(float rate)
{
    return band_open(rate, &own_type, mix_apart);
}

static void render(void *state, float *output, size_t frames)
{
    for (size_t done = 0; done < frames; done += BLOCK)
    {
        const size_t count = frames - done < BLOCK ? frames - done : BLOCK;
        float sides[1 + TUNE_PARTS][2][BLOCK] = {0};
        const tb_sound_out outputs[1 + TUNE_PARTS] = {
            {sides[0][0], sides[0][1]}, {sides[1][0], sides[1][1]}, {sides[2][0], sides[2][1]}};
        tb_band_process(state, outputs, 1 + TUNE_PARTS, count);
        for (size_t frame = 0; frame < count; frame++)
        {
            for (size_t side = 0; side < 2; side++)
            {
                output[(done + frame) * 2 + side] =
                    give_way(sides[1][side][frame] + sides[2][side][frame]);
            }
        }
    }
}

static void close_own(void *state)
{
    tb_band_destroy(state);
}

const way with_own_parts = {"own parts", open_own, render, close_own};
