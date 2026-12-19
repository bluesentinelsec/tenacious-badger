/** @file tb_bench_memory.h
 * @brief The bytes a benchmark case asks of the engine's heap: how many, the
 * most it held at one time, and what it kept.
 *
 * The engine counts its allocations itself, for nothing
 * (tb_memory_allocations_made()), and the harness always reports them. It
 * does not count their bytes: that takes a size beside every block and
 * three shared counters, which cost every allocation some time and cost
 * threads that allocate together a great deal. So the bytes are counted
 * only in a run that asks for them, `tb_bench --memory`, by memory
 * functions installed in front of the engine's own, and such a run's times
 * are of the counting as much as of the code.
 */
#ifndef TB_BENCH_MEMORY_H
#define TB_BENCH_MEMORY_H

#include <stdbool.h>
#include <stdint.h>

/** @brief The bytes asked of the engine's heap, at one moment. */
typedef struct tb_bench_memory_counts
{
    uint64_t allocated_bytes; /**< Asked for since tracking began, freed or not. */
    uint64_t live_bytes;      /**< Asked for and not freed. */
    uint64_t peak_bytes;      /**< The most live at one time since tb_bench_memory_mark(). */
} tb_bench_memory_counts;

/**
 * @brief Count the bytes of every allocation the engine makes from here on.
 *
 * Call it first, before the engine has allocated: the functions cannot be
 * replaced while a block is live.
 * @return true when the counting functions were installed; false, changing
 * nothing, when a block was already allocated.
 * @par Threading Stage-owned: call during single-threaded startup.
 */
bool tb_bench_memory_track(void);

/** @brief Whether tb_bench_memory_track() installed the counting functions. */
bool tb_bench_memory_is_tracked(void);

/**
 * @brief Begin a new peak: the most bytes live is what is live now.
 * @par Threading Call while no other thread allocates.
 */
void tb_bench_memory_mark(void);

/**
 * @brief Read the counts.
 * @param[out] counts Required non-null. All zero when nothing is tracked.
 * @par Threading Thread-safe; exact while no other thread allocates.
 */
void tb_bench_memory_read(tb_bench_memory_counts *counts);

#endif
