/** @file counting_allocator.h
 * @brief An allocator that counts, for the tests of a subsystem's allocator.
 *
 * A subsystem that takes an allocator when it is created promises three
 * things: that everything it allocates for itself comes from that allocator,
 * that it says truthfully how large each block is when it resizes or
 * releases one, and that all of it has gone back by the time the subsystem
 * is destroyed. A test proves them by giving the subsystem this allocator:
 *
 * @code
 * tb_counting_allocator counting = {0};
 * const tb_allocator allocator = tb_counting_allocator_start(&counting);
 * const size_t heap_before = tb_memory_allocations_made();
 *
 * use_the_subsystem(&allocator);
 * TB_TEST_EXPECT_STRING(tb_counting_allocator_violation(&counting), ==, "none");
 * TB_TEST_EXPECT_UINT(tb_counting_allocator_live(&counting), ==, 0);
 * TB_TEST_EXPECT_UINT(tb_counting_allocator_made(&counting), >, 0);
 * // The heap moved by this allocator's own blocks, and by nothing else.
 * TB_TEST_EXPECT_UINT(tb_memory_allocations_made() - heap_before, ==,
 *                     tb_counting_allocator_made(&counting));
 * @endcode
 *
 * Unlike tb_test_allocator (test_allocator.h) it holds any number of live
 * blocks and may be called from any thread, as the allocator of a job
 * scheduler or of a mixer is. It keeps what it knows of a block in a header
 * before the block, checks every resize and release against it, and moves a
 * block every time it is resized, so that a pointer kept into the old block
 * is an invalid access.
 *
 * Its memory is the engine's heap's, one heap block for each block it hands
 * out, so the leak check after every case covers it, a sanitizer sees past
 * the end of each block, and the heap's own count of allocations says
 * whether a subsystem took anything from the heap behind the allocator's
 * back: tb_memory_allocations_made() grows by tb_counting_allocator_made()
 * and no more.
 *
 * @par Threading
 * Thread-safe once started. Start it, and read it, on the thread that runs
 * the case, while no other thread allocates.
 */
#ifndef TB_COUNTING_ALLOCATOR_H
#define TB_COUNTING_ALLOCATOR_H

#include "badger/allocator.h"
#include "badger/thread.h"

#include <stddef.h>

/**
 * @brief The state of one counting allocator. Declare it zero-initialized,
 * start it with tb_counting_allocator_start(), and read it through the
 * functions below. It must not move while a block of it is live.
 */
typedef struct tb_counting_allocator
{
    tb_mutex lock;               /**< Held around every change of the counts. */
    size_t live_block_count;     /**< Blocks handed out and not yet released. */
    size_t live_byte_count;      /**< Sum of the sizes of the live blocks. */
    size_t peak_byte_count;      /**< Largest value live_byte_count has had. */
    size_t allocation_count;     /**< Requests for a new block. */
    size_t reallocation_count;   /**< Requests to resize a block. */
    size_t release_count;        /**< Requests to release a block. */
    size_t violation_count;      /**< Calls that broke the allocator's contract. */
    const char *first_violation; /**< What the first did wrong; "none" while there is none. */
} tb_counting_allocator;

/**
 * @brief Reset a counting allocator and get the tb_allocator that uses it.
 * @param counting Required non-null; must outlive every use of the result.
 * @return An allocator to pass, by address, to the code under test.
 */
tb_allocator tb_counting_allocator_start(tb_counting_allocator *counting);

/** @brief Blocks handed out and not yet released: 0 when nothing leaked. */
size_t tb_counting_allocator_live(tb_counting_allocator *counting);

/** @brief Bytes of the live blocks. */
size_t tb_counting_allocator_live_bytes(tb_counting_allocator *counting);

/**
 * @brief Blocks the allocator ever supplied, new or resized: also the heap
 * allocations it made itself, one for each.
 */
size_t tb_counting_allocator_made(tb_counting_allocator *counting);

/** @brief Blocks the allocator was asked to release. */
size_t tb_counting_allocator_released(tb_counting_allocator *counting);

/**
 * @brief What the first call that broke the allocator's contract did wrong:
 * a block that is not this allocator's, a size or an alignment the block
 * was not given. "none" when every call kept it.
 */
const char *tb_counting_allocator_violation(tb_counting_allocator *counting);

#endif
