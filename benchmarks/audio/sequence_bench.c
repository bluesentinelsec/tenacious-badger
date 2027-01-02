/* What a sequence of 100,000 events costs: to make it ready to be played, and to play it in blocks
 * of 256 frames. Operations are events. */
#include "tb_bench.h"

#include "badger/sequence.h"
#include "badger/sequencer.h"

#define SEQUENCE_BENCH_TRACKS ((size_t)16)
#define SEQUENCE_BENCH_BLOCK ((size_t)256)

typedef struct sequence_bench_state
{
    tb_sequence *piece;
    tb_sequencer *player;
} sequence_bench_state;

static void run_compile(void *context)
{
    const sequence_bench_state *const state = (const sequence_bench_state *)context;
    tb_sequencer *player = NULL;
    (void)tb_sequencer_create(state->piece, 48000.0f, NULL, &player);
    tb_bench_keep((uint64_t)(player != NULL));
    tb_sequencer_destroy(player);
}

static void run_player(void *context)
{
    const sequence_bench_state *const state = (const sequence_bench_state *)context;
    uint64_t given = 0;
    (void)tb_sequencer_seek(state->player, 0.0);
    (void)tb_sequencer_play(state->player);
    do
    {
        (void)tb_sequencer_advance(state->player, SEQUENCE_BENCH_BLOCK);
        for (size_t track = 0; track < SEQUENCE_BENCH_TRACKS; track++)
        {
            size_t count = 0;
            (void)tb_sequencer_events(state->player, track, &count);
            given += count;
        }
    } while (tb_sequencer_is_playing(state->player));
    tb_bench_keep(given);
}

void tb_bench_sequence(tb_bench *bench)
{
    sequence_bench_state state = {.piece = NULL};
    if (!tb_bench_wants(bench, "sequence"))
    {
        return;
    }
    const size_t notes = tb_bench_size(bench, 50000);
    state.piece = tb_sequence_create(NULL);
    for (size_t track = 0; track < SEQUENCE_BENCH_TRACKS; track++)
    {
        (void)tb_sequence_add_track(state.piece, "track", NULL);
    }
    for (size_t index = 0; index < notes; index++)
    {
        const size_t step = index / SEQUENCE_BENCH_TRACKS;
        const tb_sequence_note note = {.at = tb_sequence_time((int64_t)step, 12),
                                       .length = tb_sequence_time(1, 8),
                                       .note = (float)(40 + step % 40),
                                       .velocity = 0.5f};
        (void)tb_sequence_add_note(state.piece, index % SEQUENCE_BENCH_TRACKS, &note);
    }
    if (tb_sequencer_create(state.piece, 48000.0f, NULL, &state.player) == TB_SEQUENCE_OK)
    {
        const tb_bench_case compiling = {.name = "make ready",
                                         .variant = "16 tracks",
                                         .operations = (double)(2 * notes),
                                         .run = run_compile,
                                         .context = &state};
        const tb_bench_case playing = {.name = "play",
                                       .variant = "16 tracks",
                                       .operations = (double)(2 * notes),
                                       .run = run_player,
                                       .context = &state};
        tb_bench_measure(bench, "sequence", &compiling, 1);
        tb_bench_measure(bench, "sequence", &playing, 1);
    }
    tb_sequencer_destroy(state.player);
    tb_sequence_destroy(state.piece);
}
