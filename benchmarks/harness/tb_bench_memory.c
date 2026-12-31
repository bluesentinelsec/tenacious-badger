#include "tb_bench_memory.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/platform.h"

#include <stddef.h>
#include <string.h>

/* Bytes in front of every block, which hold the size its caller asked for.
 * Sixteen keeps the block aligned as the heap aligned the whole. */
#define TB_BENCH_MEMORY_HEADER ((size_t)16)

TB_STATIC_ASSERT(sizeof(size_t) <= TB_BENCH_MEMORY_HEADER, "the header holds a size");

/* The engine's own functions, which do the allocating. */
static tb_memory_functions tb_bench_memory_original = {0};
static bool tb_bench_memory_tracked = false;

static tb_platform_atomic_size tb_bench_memory_allocated = {0};
static tb_platform_atomic_size tb_bench_memory_live = {0};
static tb_platform_atomic_size tb_bench_memory_peak = {0};

/* A block of `size` bytes came to be. */
static void tb_bench_memory_count_in(size_t size)
{
    const size_t live = tb_platform_atomic_size_add(&tb_bench_memory_live, size);
    size_t peak = tb_platform_atomic_size_load(&tb_bench_memory_peak);

    (void)tb_platform_atomic_size_add(&tb_bench_memory_allocated, size);
    /* Raise the peak to what is live, unless another thread has raised it
     * further meanwhile: a failed exchange brings the value it found. */
    while (live > peak &&
           !tb_platform_atomic_size_compare_exchange(&tb_bench_memory_peak, &peak, live))
    {
    }
}

static void tb_bench_memory_count_out(size_t size)
{
    (void)tb_platform_atomic_size_subtract(&tb_bench_memory_live, size);
}

/* Write the size into a whole block's header and give the caller's part. */
static void *tb_bench_memory_begin_block(unsigned char *whole, size_t size)
{
    memcpy(whole, &size, sizeof(size));
    tb_bench_memory_count_in(size);
    return whole + TB_BENCH_MEMORY_HEADER;
}

static size_t tb_bench_memory_size_of(const void *memory)
{
    size_t size = 0;

    memcpy(&size, (const unsigned char *)memory - TB_BENCH_MEMORY_HEADER, sizeof(size));
    return size;
}

static void *tb_bench_memory_malloc(size_t size)
{
    unsigned char *whole = NULL;

    if (size > SIZE_MAX - TB_BENCH_MEMORY_HEADER)
    {
        return NULL;
    }
    whole =
        (unsigned char *)tb_bench_memory_original.malloc_function(size + TB_BENCH_MEMORY_HEADER);
    if (whole == NULL)
    {
        return NULL;
    }
    return tb_bench_memory_begin_block(whole, size);
}

static void *tb_bench_memory_calloc(size_t count, size_t size)
{
    /* The engine has checked that the product does not overflow. */
    const size_t total = count * size;
    unsigned char *whole = NULL;

    if (total > SIZE_MAX - TB_BENCH_MEMORY_HEADER)
    {
        return NULL;
    }
    whole = (unsigned char *)tb_bench_memory_original.calloc_function(
        1, total + TB_BENCH_MEMORY_HEADER);
    if (whole == NULL)
    {
        return NULL;
    }
    return tb_bench_memory_begin_block(whole, total);
}

static void *tb_bench_memory_realloc(void *memory, size_t size)
{
    const size_t old_size = tb_bench_memory_size_of(memory);
    unsigned char *whole = NULL;

    if (size > SIZE_MAX - TB_BENCH_MEMORY_HEADER)
    {
        return NULL;
    }
    whole = (unsigned char *)tb_bench_memory_original.realloc_function(
        (unsigned char *)memory - TB_BENCH_MEMORY_HEADER, size + TB_BENCH_MEMORY_HEADER);
    if (whole == NULL)
    {
        return NULL;
    }
    tb_bench_memory_count_out(old_size);
    return tb_bench_memory_begin_block(whole, size);
}

static void tb_bench_memory_free(void *memory)
{
    tb_bench_memory_count_out(tb_bench_memory_size_of(memory));
    tb_bench_memory_original.free_function((unsigned char *)memory - TB_BENCH_MEMORY_HEADER);
}

bool tb_bench_memory_track(void)
{
    const tb_memory_functions counting = {.malloc_function = tb_bench_memory_malloc,
                                          .calloc_function = tb_bench_memory_calloc,
                                          .realloc_function = tb_bench_memory_realloc,
                                          .free_function = tb_bench_memory_free};

    tb_memory_get_original_functions(&tb_bench_memory_original);
    tb_bench_memory_tracked = tb_memory_set_functions(&counting);
    return tb_bench_memory_tracked;
}

bool tb_bench_memory_is_tracked(void)
{
    return tb_bench_memory_tracked;
}

void tb_bench_memory_mark(void)
{
    tb_platform_atomic_size_store(&tb_bench_memory_peak,
                                  tb_platform_atomic_size_load(&tb_bench_memory_live));
}

void tb_bench_memory_read(tb_bench_memory_counts *counts)
{
    TB_ASSERT(counts != NULL);
    counts->allocated_bytes = tb_platform_atomic_size_load(&tb_bench_memory_allocated);
    counts->live_bytes = tb_platform_atomic_size_load(&tb_bench_memory_live);
    counts->peak_bytes = tb_platform_atomic_size_load(&tb_bench_memory_peak);
}
