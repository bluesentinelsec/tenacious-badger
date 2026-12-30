/* Textures' blocks, of 1024 by 1024 texels: each format written on one thread and on all of
 * them, a job for eight rows of blocks as the renderer does it, and read back. Operations are
 * texels. The image is waves with a little noise, neither flat nor all noise. */
#include "tb_bench.h"

#include "badger/block_compression.h"
#include "badger/jobs.h"
#include "badger/memory.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define BLOCK_BENCH_SIDE 1024u
#define BLOCK_BENCH_ROWS_A_JOB 8u

typedef struct block_state
{
    tb_block_format format;
    const uint8_t *pixels;
    uint8_t *read;
    uint8_t *blocks;
    size_t size;
    tb_jobs *jobs;
} block_state;

static void compress_rows(void *context, size_t first, size_t count)
{
    const block_state *const state = (const block_state *)context;
    const size_t pitch = (size_t)BLOCK_BENCH_SIDE * 4u;
    const size_t row = tb_block_compressed_size(BLOCK_BENCH_SIDE, 1);

    tb_block_compress(state->format, state->pixels + first * TB_BLOCK_SIDE * pitch,
                      BLOCK_BENCH_SIDE, (uint32_t)count * TB_BLOCK_SIDE, pitch,
                      state->blocks + first * row, count * row);
}

static void run_compress(void *context)
{
    block_state *const state = (block_state *)context;
    const size_t rows = BLOCK_BENCH_SIDE / TB_BLOCK_SIDE;

    if (state->jobs != NULL)
    {
        tb_jobs_for(state->jobs, rows, BLOCK_BENCH_ROWS_A_JOB, compress_rows, state);
    }
    else
    {
        compress_rows(state, 0, rows);
    }
    tb_bench_keep(state->blocks[state->size - 1u]);
}

static void run_decompress(void *context)
{
    block_state *const state = (block_state *)context;

    tb_bench_keep(tb_block_decompress(state->format, state->blocks, state->size, BLOCK_BENCH_SIDE,
                                      BLOCK_BENCH_SIDE, state->read,
                                      (size_t)BLOCK_BENCH_SIDE * 4u));
}

void tb_bench_block_compression(tb_bench *bench)
{
    static const char *const names[2] = {"BC7, 1024 by 1024", "BC5, 1024 by 1024"};
    static const tb_block_format formats[2] = {TB_BLOCK_BC7, TB_BLOCK_BC5};
    const size_t bytes = (size_t)BLOCK_BENCH_SIDE * BLOCK_BENCH_SIDE * 4u;
    uint64_t random = 5;

    if (!tb_bench_wants(bench, "block_compression"))
    {
        return;
    }
    uint8_t *const pixels = (uint8_t *)tb_malloc(bytes);
    uint8_t *const read = (uint8_t *)tb_malloc(bytes);
    const size_t size = tb_block_compressed_size(BLOCK_BENCH_SIDE, BLOCK_BENCH_SIDE);
    uint8_t *const blocks = (uint8_t *)tb_malloc(size);
    tb_jobs *const jobs = tb_jobs_create(NULL);
    for (size_t index = 0; index < bytes; index++)
    {
        const float across = (float)(index / 4u % BLOCK_BENCH_SIDE) * 0.05f;
        const float down = (float)(index / 4u / BLOCK_BENCH_SIDE) * 0.03f;
        const float wave = sinf(across + (float)(index % 4u)) * cosf(down);
        pixels[index] = (uint8_t)(120.0f + 100.0f * wave + (float)(tb_bench_random(&random) % 8u));
    }
    for (size_t index = 0; index < 2; index++)
    {
        block_state alone = {.format = formats[index],
                             .pixels = pixels,
                             .read = read,
                             .blocks = blocks,
                             .size = size};
        block_state together = alone;
        together.jobs = jobs;
        const double texels = (double)BLOCK_BENCH_SIDE * BLOCK_BENCH_SIDE;
        const tb_bench_case cases[3] = {{.name = names[index],
                                         .variant = "tb_block_compress",
                                         .operations = texels,
                                         .run = run_compress,
                                         .context = &alone},
                                        {.name = names[index],
                                         .variant = "tb_block_compress, all threads",
                                         .operations = texels,
                                         .run = run_compress,
                                         .context = &together},
                                        {.name = names[index],
                                         .variant = "tb_block_decompress",
                                         .operations = texels,
                                         .run = run_decompress,
                                         .context = &alone}};
        run_compress(&alone);
        tb_bench_measure(bench, "block_compression", cases, 3);
    }
    tb_jobs_destroy(jobs);
    tb_free(blocks);
    tb_free(read);
    tb_free(pixels);
}
