/* What a band costs: 64 parts of instruments of the catalog, playing a piece, mixed as bands
 * usually are, and waiting. Operations are frames: at 48 kHz there are 20,833 ns for each. */
#include "tb_bench.h"

#include "badger/band.h"

#define PARTS ((size_t)64)
#define BLOCK ((size_t)256)

typedef struct band_bench_state
{
    tb_band *band;
    size_t blocks;
    float output[2 * BLOCK];
} band_bench_state;

static void run_band(void *context)
{
    band_bench_state *const state = (band_bench_state *)context;
    for (size_t block = 0; block < state->blocks; block++)
    {
        tb_band_render(state->band, state->output, BLOCK, 2);
    }
    tb_bench_keep((uint64_t)(state->output[0] > 0.0f));
}

/* Every part plays three notes at a time, round and round. */
static tb_sequence *busy_piece(void)
{
    tb_sequence *const piece = tb_sequence_create(NULL);
    for (size_t track = 0; track < PARTS; track++)
    {
        (void)tb_sequence_add_track(piece, "track", NULL);
        for (size_t index = 0; index < 48; index++)
        {
            const tb_sequence_note note = {
                .at = tb_sequence_time((int64_t)(index / 3) * 2 + (int64_t)(track % 4), 4),
                .length = tb_sequence_time(1, 2),
                .note = 40.0f + (float)((track + index * 5) % 36),
                .velocity = 0.8f};
            (void)tb_sequence_add_note(piece, track, &note);
        }
    }
    return piece;
}

static const char *const names[] = {"fusion-lead", "jazz-guitar",  "bass-guitar", "jazz-drums",
                                    "nes-lead",    "genesis-bass", "opl-organ",   "electric-piano"};
#define NAMES (sizeof(names) / sizeof(names[0]))

/* A band of some parts, of every instrument in turn from one of them on. */
static void begin(band_bench_state *state, size_t parts, size_t first)
{
    tb_sound_graph *graph = NULL;
    (void)tb_band_create(NULL, &state->band);
    for (size_t part = 0; part < parts; part++)
    {
        (void)tb_band_add(state->band, "part", names[(first + part) % NAMES], NULL);
    }
    (void)tb_band_make_graph(state->band, &graph);
    (void)tb_band_set_graph(state->band, graph);
    tb_sound_graph_destroy(graph);
}

static void measure(tb_bench *bench, band_bench_state *state, const char *name, const char *variant)
{
    const tb_bench_case one = {.name = name,
                               .variant = variant,
                               .operations = (double)(state->blocks * BLOCK),
                               .run = run_band,
                               .context = state};
    tb_bench_measure(bench, "band", &one, 1);
}

static void play(band_bench_state *state, const tb_sequence *piece)
{
    (void)tb_band_play(state->band, piece);
    (void)tb_sequencer_loop(tb_band_sequencer(state->band), 0.0, 8.0);
}

void tb_bench_band(tb_bench *bench)
{
    if (!tb_bench_wants(bench, "band"))
    {
        return;
    }
    tb_sequence *const piece = busy_piece();
    band_bench_state state = {.blocks = tb_bench_size(bench, 200)};
    for (size_t index = 0; index < NAMES; index++)
    {
        begin(&state, 1, index);
        play(&state, piece);
        measure(bench, &state, "three notes", names[index]);
        tb_band_destroy(state.band);
    }
    begin(&state, PARTS, 0);
    measure(bench, &state, "64 instruments", "silent");
    play(&state, piece);
    measure(bench, &state, "64 instruments", "three notes each");
    tb_band_destroy(state.band);
    tb_sequence_destroy(piece);
}
