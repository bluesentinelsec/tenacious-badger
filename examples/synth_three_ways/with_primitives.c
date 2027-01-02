/* The first way: badger/dsp.h and nothing else. What plays when, which
 * voice takes a note, what a patch is, how voices are mixed and how an echo
 * is made are all written here, and all this program's to decide. */
#include "tune.h"

#include "badger/dsp.h"
#include "badger/memory.h"

#include <math.h>

#define VOICES 16
#define BLOCK 32
#define ECHO_SECONDS 0.375f
#define ECHO_FEEDBACK 0.35f
#define ECHO_LEVEL 0.3f

typedef struct patch
{
    tb_wave waves[2];
    float levels[2];
    float ratio; /* Of the second wave's pitch to the first's. */
    float cutoff;
    float resonance;
    float opens; /* Octaves that the envelope opens the filter. */
    tb_envelope_desc loudness;
    tb_envelope_desc opening;
    float gain;
    float pan;
} patch;

typedef struct voice
{
    const patch *from;
    const tune_note *note; /* NULL for a voice that is free. */
    bool held;
    size_t began;
    tb_oscillator oscillators[2];
    tb_filter filter;
    tb_envelope loudness;
    tb_envelope opening;
} voice;

typedef struct synthesizer
{
    float rate;
    size_t frame;
    patch patches[TUNE_PARTS];
    tune_note notes[TUNE_MOST_NOTES];
    size_t note_count;
    voice voices[TUNE_PARTS][VOICES];
    tb_delay_line echoes[2];
    tb_filter echo_filters[2];
    float *echo_memory;
} synthesizer;

static size_t frame_of(const synthesizer *state, int step)
{
    return (size_t)((double)step * 60.0 / TUNE_TEMPO / TUNE_STEPS_PER_QUARTER *
                        (double)state->rate +
                    0.5);
}

/* A free voice, or the one that began first. */
static voice *take_voice(synthesizer *state, tune_part part)
{
    voice *taken = &state->voices[part][0];

    for (size_t index = 0; index < VOICES; index++)
    {
        voice *const one = &state->voices[part][index];
        if (one->note == NULL)
        {
            return one;
        }
        if (one->began < taken->began)
        {
            taken = one;
        }
    }
    return taken;
}

static void begin(synthesizer *state, const tune_note *note)
{
    voice *const taken = take_voice(state, note->part);

    *taken = (voice){
        .from = &state->patches[note->part], .note = note, .held = true, .began = state->frame};
    tb_envelope_start(&taken->loudness, &taken->from->loudness, state->rate);
    tb_envelope_start(&taken->opening, &taken->from->opening, state->rate);
}

static void end(synthesizer *state, const tune_note *note)
{
    for (size_t index = 0; index < VOICES; index++)
    {
        voice *const one = &state->voices[note->part][index];
        if (one->note == note && one->held)
        {
            one->held = false;
            tb_envelope_release(&one->loudness, &one->from->loudness, state->rate);
            tb_envelope_release(&one->opening, &one->from->opening, state->rate);
        }
    }
}

/* Begin and end what does at this frame, and say how many frames there are
 * until something else does. */
static size_t follow_the_tune(synthesizer *state, size_t most)
{
    size_t next = most;

    for (size_t pass = 0; pass < 2; pass++)
    {
        for (size_t index = 0; index < state->note_count; index++)
        {
            const tune_note *const note = &state->notes[index];
            const size_t at = frame_of(state, pass == 0 ? note->at + note->length : note->at);
            if (at == state->frame && pass == 0)
            {
                end(state, note);
            }
            else if (at == state->frame)
            {
                begin(state, note);
            }
            else if (at > state->frame && at - state->frame < next)
            {
                next = at - state->frame;
            }
        }
    }
    return next;
}

static void add_voice(const synthesizer *state, voice *from, float *left, float *right,
                      size_t frames)
{
    const patch *const played = from->from;
    const float pitch = tb_dsp_note_frequency(from->note->note);
    const float gain = played->gain * from->note->velocity * from->note->velocity;
    const float turn = (played->pan + 1.0f) * 0.25f * 3.14159265f;
    const tb_filter_desc filter = {
        .kind = TB_FILTER_LOW_PASS, .frequency = played->cutoff, .resonance = played->resonance};
    float sum[BLOCK] = {0};
    float other[BLOCK] = {0};

    for (size_t index = 0; index < 2; index++)
    {
        const tb_oscillator_desc desc = {.wave = played->waves[index],
                                         .frequency = pitch * (index == 0 ? 1.0f : played->ratio)};
        tb_oscillator_render(&from->oscillators[index], &desc, state->rate, NULL, NULL, other,
                             frames);
        tb_dsp_mix(sum, other, played->levels[index], frames);
    }
    (void)tb_envelope_render(&from->opening, &played->opening, state->rate, other, frames);
    for (size_t frame = 0; frame < frames; frame++)
    {
        other[frame] = exp2f(other[frame] * played->opens);
    }
    tb_filter_render(&from->filter, &filter, state->rate, other, sum, sum, frames);
    (void)tb_envelope_render(&from->loudness, &played->loudness, state->rate, other, frames);
    tb_dsp_multiply(sum, other, frames);
    tb_dsp_mix(left, sum, gain * cosf(turn), frames);
    tb_dsp_mix(right, sum, gain * sinf(turn), frames);
    if (from->loudness.stage == TB_ENVELOPE_IDLE)
    {
        from->note = NULL;
    }
}

static void add_echo(synthesizer *state, size_t side, float *samples, size_t frames)
{
    const tb_filter_desc dark = {.kind = TB_FILTER_LOW_PASS, .frequency = 6000.0f};
    const size_t delay = (size_t)(ECHO_SECONDS * state->rate);

    for (size_t frame = 0; frame < frames; frame++)
    {
        const float echo = tb_delay_line_read(&state->echoes[side], delay);
        float again = echo * ECHO_FEEDBACK;
        tb_filter_render(&state->echo_filters[side], &dark, state->rate, NULL, &again, &again, 1);
        tb_delay_line_write(&state->echoes[side], samples[frame] + again);
        samples[frame] += (echo - samples[frame]) * ECHO_LEVEL;
    }
}

static void *open_synthesizer(float rate)
{
    synthesizer *const state = tb_calloc(1, sizeof(*state));
    const size_t echo = (size_t)(ECHO_SECONDS * rate) + 8;

    state->rate = rate;
    state->patches[TUNE_LEAD] = (patch){
        .waves = {TB_WAVE_SAWTOOTH, TB_WAVE_SQUARE},
        .levels = {0.6f, 0.3f},
        .ratio = 1.0035f,
        .cutoff = 1400.0f,
        .resonance = 1.2f,
        .opens = 2.0f,
        .loudness = {.attack = 0.01f, .decay = 0.3f, .sustain = 0.6f, .release = 0.25f, .curve = 4},
        .opening = {.attack = 0.005f, .decay = 0.4f, .sustain = 0.3f, .release = 0.3f, .curve = 4},
        .gain = tb_dsp_gain(-9.0f),
        .pan = -0.3f};
    state->patches[TUNE_BASS] = (patch){
        .waves = {TB_WAVE_SAWTOOTH, TB_WAVE_SQUARE},
        .levels = {0.6f, 0.4f},
        .ratio = 0.5f,
        .cutoff = 500.0f,
        .resonance = 1.5f,
        .opens = 2.5f,
        .loudness =
            {.attack = 0.003f, .decay = 0.2f, .sustain = 0.7f, .release = 0.08f, .curve = 4},
        .opening = {.attack = 0.002f, .decay = 0.15f, .sustain = 0.2f, .release = 0.1f, .curve = 4},
        .gain = tb_dsp_gain(-8.0f),
        .pan = 0.2f};
    state->note_count = tune_write(state->notes);
    state->echo_memory = tb_calloc(echo * 2, sizeof(float));
    for (size_t side = 0; side < 2; side++)
    {
        tb_delay_line_init(&state->echoes[side], state->echo_memory + side * echo, echo);
    }
    return state;
}

static void render(void *context, float *output, size_t frames)
{
    synthesizer *const state = context;
    size_t count = 0;

    for (size_t done = 0; done < frames; done += count)
    {
        float sides[TUNE_PARTS][2][BLOCK] = {0};
        count = follow_the_tune(state, frames - done < BLOCK ? frames - done : BLOCK);
        for (size_t part = 0; part < TUNE_PARTS; part++)
        {
            for (size_t index = 0; index < VOICES; index++)
            {
                if (state->voices[part][index].note != NULL)
                {
                    add_voice(state, &state->voices[part][index], sides[part][0], sides[part][1],
                              count);
                }
            }
        }
        for (size_t side = 0; side < 2; side++)
        {
            add_echo(state, side, sides[TUNE_LEAD][side], count);
            for (size_t frame = 0; frame < count; frame++)
            {
                output[(done + frame) * 2 + side] =
                    sides[TUNE_LEAD][side][frame] + sides[TUNE_BASS][side][frame];
            }
        }
        state->frame += count;
    }
}

static void close_synthesizer(void *context)
{
    synthesizer *const state = context;

    if (state != NULL)
    {
        tb_free(state->echo_memory);
        tb_free(state);
    }
}

const way with_primitives = {"primitives", open_synthesizer, render, close_synthesizer};
