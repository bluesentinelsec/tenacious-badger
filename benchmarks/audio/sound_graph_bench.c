/* What a mixer costs: 64 channels of an equalizer, a compressor and a tremolo, with a reverb that
 * they share, in blocks of 256 stereo frames at 48 kHz. Operations are frames, and a processor has
 * 20,833 ns for each. */
#include "tb_bench.h"

#include "badger/dsp.h"
#include "badger/sound_graph.h"

#define GRAPH_BENCH_BLOCK ((size_t)256)
#define GRAPH_BENCH_BLOCKS ((size_t)20)
#define GRAPH_BENCH_CHANNELS ((size_t)64)

typedef struct graph_bench_state
{
    tb_sound_rack *rack;
    size_t blocks;
    float sound[256];
    float left[256];
    float right[256];
    tb_sound_in inputs[64];
} graph_bench_state;

static void run_rack(void *context)
{
    graph_bench_state *const state = (graph_bench_state *)context;
    const tb_sound_out output = {.left = state->left, .right = state->right};
    for (size_t block = 0; block < state->blocks; block++)
    {
        tb_sound_rack_process(state->rack, NULL, 0, state->inputs, GRAPH_BENCH_CHANNELS, &output, 1,
                              GRAPH_BENCH_BLOCK);
    }
    tb_bench_keep((uint64_t)(state->left[0] > 0.0f));
}

static tb_sound_graph *bench_graph(const tb_effect_types *types)
{
    static const char *const strip[] = {"equalizer", "compressor", "tremolo"};
    tb_sound_graph *const graph = tb_sound_graph_create(NULL);
    (void)tb_sound_graph_add_effect(graph, types, "reverb", "room");
    (void)tb_sound_graph_send(graph, "room", "master", 0.0f);
    for (size_t index = 0; index < GRAPH_BENCH_CHANNELS; index++)
    {
        const char name[] = {'c', (char)('0' + (char)(index / 10)),
                             (char)('0' + (char)(index % 10)), '\0'};
        (void)tb_sound_graph_add_channel(graph, types, name, strip, 3, "master");
        (void)tb_sound_graph_send(graph, name, "room", -12.0f);
    }
    return graph;
}

void tb_bench_sound_graph(tb_bench *bench)
{
    graph_bench_state state = {.rack = NULL};
    tb_noise noise = TB_ZERO;
    if (!tb_bench_wants(bench, "sound_graph"))
    {
        return;
    }
    state.blocks = tb_bench_size(bench, GRAPH_BENCH_BLOCKS);
    tb_noise_start(&noise, 1);
    tb_noise_render(&noise, TB_NOISE_PINK, state.sound, GRAPH_BENCH_BLOCK);
    tb_dsp_scale(state.sound, 0.02f, GRAPH_BENCH_BLOCK);
    tb_effect_types *const types = tb_effect_types_create(NULL);
    tb_sound_graph *const graph = bench_graph(types);
    for (size_t sounding = 0; sounding <= GRAPH_BENCH_CHANNELS;
         sounding += GRAPH_BENCH_CHANNELS / 2)
    {
        static const char *const names[] = {"64 silent channels", "32 of 64 channels",
                                            "64 channels"};
        for (size_t index = 0; index < sounding; index++)
        {
            state.inputs[index] =
                TB_LITERAL(tb_sound_in){.left = state.sound, .right = state.sound};
        }
        if (tb_sound_rack_create(graph, 48000.0f, NULL, &state.rack) == TB_SOUND_GRAPH_OK)
        {
            const tb_bench_case mixing = {.name = names[sounding / (GRAPH_BENCH_CHANNELS / 2)],
                                          .variant = "stereo",
                                          .operations = (double)(state.blocks * GRAPH_BENCH_BLOCK),
                                          .run = run_rack,
                                          .context = &state};
            tb_bench_measure(bench, "sound_graph", &mixing, 1);
            tb_sound_rack_destroy(state.rack);
        }
    }
    tb_sound_graph_destroy(graph);
    tb_effect_types_destroy(types);
}
