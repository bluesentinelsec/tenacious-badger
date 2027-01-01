/* The parts of badger/dsp.h, a block of 256 frames at a time. Operations are frames of one voice:
 * at 48 kHz, a part that takes a nanosecond for each takes 0.005% of a processor. */
#include "tb_bench.h"

#include "badger/dsp.h"

#define DSP_BENCH_BLOCK ((size_t)256)
#define DSP_BENCH_BLOCKS ((size_t)400)

typedef struct dsp_state
{
    tb_oscillator oscillator;
    tb_oscillator_desc wave;
    tb_noise noise;
    tb_envelope envelope;
    tb_filter filter;
    size_t blocks;
    float samples[256];
    float scale[256];
} dsp_state;

static void run_oscillator(void *context)
{
    dsp_state *const state = (dsp_state *)context;
    for (size_t block = 0; block < state->blocks; block++)
    {
        tb_oscillator_render(&state->oscillator, &state->wave, 48000.0f, NULL, NULL, state->samples,
                             DSP_BENCH_BLOCK);
    }
    tb_bench_keep((uint64_t)(state->samples[0] > 0.0f));
}

static void run_sine(void *context)
{
    ((dsp_state *)context)->wave.wave = TB_WAVE_SINE;
    run_oscillator(context);
}

static void run_saw(void *context)
{
    ((dsp_state *)context)->wave.wave = TB_WAVE_SAWTOOTH;
    run_oscillator(context);
}

static void run_noise(void *context)
{
    dsp_state *const state = (dsp_state *)context;
    for (size_t block = 0; block < state->blocks; block++)
    {
        tb_noise_render(&state->noise, TB_NOISE_WHITE, state->samples, DSP_BENCH_BLOCK);
    }
    tb_bench_keep((uint64_t)(state->samples[0] > 0.0f));
}

static void run_envelope(void *context)
{
    static const tb_envelope_desc shape = {.attack = 0.5f, .decay = 1.0f, .curve = 4.0f};
    dsp_state *const state = (dsp_state *)context;
    tb_envelope_start(&state->envelope, &shape, 48000.0f);
    for (size_t block = 0; block < state->blocks; block++)
    {
        (void)tb_envelope_render(&state->envelope, &shape, 48000.0f, state->samples,
                                 DSP_BENCH_BLOCK);
    }
    tb_bench_keep((uint64_t)(state->samples[0] > 0.0f));
}

static void filter(dsp_state *state, const float *scale)
{
    static const tb_filter_desc low = {
        .kind = TB_FILTER_LOW_PASS, .frequency = 1000.0f, .resonance = 2.0f};
    for (size_t block = 0; block < state->blocks; block++)
    {
        state->samples[0] = 1.0f;
        tb_filter_render(&state->filter, &low, 48000.0f, scale, state->samples, state->samples,
                         DSP_BENCH_BLOCK);
    }
    tb_bench_keep((uint64_t)(state->samples[0] > 0.0f));
}

static void run_filter(void *context)
{
    filter((dsp_state *)context, NULL);
}

static void run_moving_filter(void *context)
{
    filter((dsp_state *)context, ((dsp_state *)context)->scale);
}

void tb_bench_dsp(tb_bench *bench)
{
    dsp_state state = {.wave = {.frequency = 440.0f}};
    tb_bench_case cases[] = {
        {.name = "sine", .variant = "tb_oscillator_render", .run = run_sine},
        {.name = "sawtooth", .variant = "tb_oscillator_render", .run = run_saw},
        {.name = "white noise", .variant = "tb_noise_render", .run = run_noise},
        {.name = "envelope", .variant = "tb_envelope_render", .run = run_envelope},
        {.name = "filter", .variant = "tb_filter_render", .run = run_filter},
        {.name = "moving filter", .variant = "tb_filter_render", .run = run_moving_filter},
    };
    if (!tb_bench_wants(bench, "dsp"))
    {
        return;
    }
    state.blocks = tb_bench_size(bench, DSP_BENCH_BLOCKS);
    for (size_t frame = 0; frame < DSP_BENCH_BLOCK; frame++)
    {
        state.scale[frame] = 1.0f + (float)frame / 256.0f;
    }
    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
    {
        cases[index].context = &state;
        cases[index].operations = (double)(state.blocks * DSP_BENCH_BLOCK);
        tb_bench_measure(bench, "dsp", &cases[index], 1);
    }
}
