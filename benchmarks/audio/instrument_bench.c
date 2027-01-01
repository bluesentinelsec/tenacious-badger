/* What an instrument costs to play, in blocks of 256 frames at 48 kHz. Operations are frames of one
 * voice, so a case of sixteen voices that takes a nanosecond for each takes 0.08% of a processor.
 */
#include "tb_bench.h"

#include "badger/instrument.h"

#define INSTRUMENT_BENCH_BLOCK ((size_t)256)
#define INSTRUMENT_BENCH_BLOCKS ((size_t)200)
#define INSTRUMENT_BENCH_VOICES ((uint32_t)16)

typedef struct instrument_state
{
    tb_instrument *instrument;
    size_t blocks;
    uint32_t voices;
    float left[256];
    float right[256];
} instrument_state;

static void run_instrument(void *context)
{
    instrument_state *const state = (instrument_state *)context;
    tb_instrument_reset(state->instrument);
    for (uint32_t voice = 0; voice < state->voices; voice++)
    {
        const tb_music_event struck =
            tb_music_note_on(0, voice + 1, 40.0f + 2.0f * (float)voice, 0.8f);
        (void)tb_instrument_send(state->instrument, &struck);
    }
    for (size_t block = 0; block < state->blocks; block++)
    {
        tb_instrument_render(state->instrument, NULL, 0, state->left, state->right,
                             INSTRUMENT_BENCH_BLOCK);
    }
    tb_bench_keep((uint64_t)(state->left[0] > 0.0f));
}

void tb_bench_instrument(tb_bench *bench)
{
    instrument_state state = {.instrument = NULL};
    if (!tb_bench_wants(bench, "instrument"))
    {
        return;
    }
    state.blocks = tb_bench_size(bench, INSTRUMENT_BENCH_BLOCKS);
    tb_instrument_types *const types = tb_instrument_types_create(NULL);
    for (size_t index = 0; index < tb_instrument_types_count(types); index++)
    {
        tb_instrument_preset *preset = NULL;
        const char *const name = tb_instrument_types_at(types, index)->name;
        if (tb_instrument_preset_create(types, name, NULL, &preset) != TB_INSTRUMENT_OK)
        {
            continue;
        }
        if (tb_instrument_create(preset, 48000.0f, NULL, &state.instrument) == TB_INSTRUMENT_OK)
        {
            tb_bench_case playing = {
                .name = name, .variant = "16 voices", .run = run_instrument, .context = &state};
            state.voices = INSTRUMENT_BENCH_VOICES;
            playing.operations =
                (double)(state.blocks * INSTRUMENT_BENCH_BLOCK * INSTRUMENT_BENCH_VOICES);
            tb_bench_measure(bench, "instrument", &playing, 1);
            if (index == 0)
            {
                tb_bench_case idle = {.name = "idle",
                                      .variant = "no voices",
                                      .operations =
                                          (double)(state.blocks * INSTRUMENT_BENCH_BLOCK),
                                      .run = run_instrument,
                                      .context = &state};
                state.voices = 0;
                tb_bench_measure(bench, "instrument", &idle, 1);
            }
            tb_instrument_destroy(state.instrument);
        }
        tb_instrument_preset_destroy(preset);
    }
    tb_instrument_types_destroy(types);
}
