/* What an effect costs, in blocks of 256 stereo frames at 48 kHz. Operations are frames, so an
 * effect that takes 20 ns for each takes 0.1% of a processor. */
#include "tb_bench.h"

#include "badger/dsp.h"
#include "badger/sound_effect.h"

#include <string.h>

#define EFFECT_BENCH_BLOCK ((size_t)256)
#define EFFECT_BENCH_BLOCKS ((size_t)200)

typedef struct effect_state
{
    tb_effect *effect;
    size_t blocks;
    float sound[2][256];
    float left[256];
    float right[256];
} effect_state;

static void run_effect(void *context)
{
    effect_state *const state = (effect_state *)context;
    for (size_t block = 0; block < state->blocks; block++)
    {
        memcpy(state->left, state->sound[0], sizeof(state->left));
        memcpy(state->right, state->sound[1], sizeof(state->right));
        tb_effect_process(state->effect, state->left, state->right, NULL, NULL, EFFECT_BENCH_BLOCK);
    }
    tb_bench_keep((uint64_t)(state->left[0] > 0.0f));
}

void tb_bench_effect(tb_bench *bench)
{
    effect_state state = {.effect = NULL};
    tb_noise noise = TB_ZERO;
    if (!tb_bench_wants(bench, "effect"))
    {
        return;
    }
    state.blocks = tb_bench_size(bench, EFFECT_BENCH_BLOCKS);
    tb_noise_start(&noise, 1);
    tb_noise_render(&noise, TB_NOISE_PINK, state.sound[0], EFFECT_BENCH_BLOCK);
    tb_noise_render(&noise, TB_NOISE_PINK, state.sound[1], EFFECT_BENCH_BLOCK);
    tb_effect_types *const types = tb_effect_types_create(NULL);
    for (size_t index = 0; index < tb_effect_types_count(types); index++)
    {
        const tb_effect_type *const type = tb_effect_types_at(types, index);
        if (tb_effect_create(type, 48000.0f, NULL, NULL, &state.effect) == TB_EFFECT_OK)
        {
            const tb_bench_case working = {.name = type->name,
                                           .variant = "stereo",
                                           .operations =
                                               (double)(state.blocks * EFFECT_BENCH_BLOCK),
                                           .run = run_effect,
                                           .context = &state};
            tb_bench_measure(bench, "effect", &working, 1);
            tb_effect_destroy(state.effect);
        }
    }
    tb_effect_types_destroy(types);
}
