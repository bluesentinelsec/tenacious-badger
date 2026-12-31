/* The only engine source that calls the C library's allocator. Every other
 * file allocates through badger/memory.h; tools/check_foundation.py enforces it. */
#include "badger/memory.h"

#include "badger/assert.h"
#include "badger/fatal.h"
#include "badger/fmt.h"
#include "badger/platform.h"
#include "badger/size.h"
#include "memory_internal.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* An aligned block stores the address of the underlying allocation in the
 * bytes just before the address handed to the caller. */
#define TB_MEMORY_ALIGNED_HEADER_SIZE sizeof(void *)

/* ---------------------------------------------------------------------------
 * The built-in memory functions. They are wrapped rather than referenced so
 * their addresses are constants whichever way the C library is linked.
 * ------------------------------------------------------------------------- */

static void *tb_memory_original_malloc(size_t size)
{
    return malloc(size);
}

static void *tb_memory_original_calloc(size_t count, size_t size)
{
    return calloc(count, size);
}

static void *tb_memory_original_realloc(void *memory, size_t size)
{
    return realloc(memory, size);
}

static void tb_memory_original_free(void *memory)
{
    free(memory);
}

#define TB_MEMORY_ORIGINAL_FUNCTIONS                                                               \
    {.malloc_function = tb_memory_original_malloc,                                                 \
     .calloc_function = tb_memory_original_calloc,                                                 \
     .realloc_function = tb_memory_original_realloc,                                               \
     .free_function = tb_memory_original_free}

static tb_memory_functions tb_memory_installed = TB_MEMORY_ORIGINAL_FUNCTIONS;

/* Blocks allocated and not yet freed, counted in pieces.
 *
 * One number that every allocation and every release changes is one cache
 * line that every core must own in turn: with a thread on each of eight cores
 * allocating at once it cost ten times what the allocations did. So each
 * thread counts in a piece of its own, each piece is on a cache line of its
 * own, and the count is the sum of the pieces.
 *
 * A block released by a thread other than the one that allocated it takes one
 * from another piece than the one it was added to. A piece may so pass zero
 * and wrap around, which unsigned arithmetic defines; the sum is right all
 * the same. */
#define TB_MEMORY_PIECE_COUNT ((size_t)64)
#define TB_MEMORY_CACHE_LINE_SIZE ((size_t)64)

typedef struct tb_memory_piece
{
    tb_platform_atomic_size count;
    /* Keeps the counts of two pieces a cache line apart. */
    char padding[TB_MEMORY_CACHE_LINE_SIZE - sizeof(tb_platform_atomic_size)];
} tb_memory_piece;

static tb_memory_piece tb_memory_live_blocks[TB_MEMORY_PIECE_COUNT] = TB_ZERO;

/* The allocations ever made, counted in pieces as the live blocks are. */
static tb_memory_piece tb_memory_made_blocks[TB_MEMORY_PIECE_COUNT] = TB_ZERO;

/* Threads that have allocated or freed so far. */
static tb_platform_atomic_size tb_memory_thread_count = {0};

/* The number of the calling thread among them, counted from 1 in the order
 * the threads first allocated or freed; 0 until it does. */
static TB_THREAD_LOCAL size_t tb_memory_thread_number = 0;

/* The piece that the calling thread counts in. Threads take the pieces in
 * turn, so no two share one until there are more threads than pieces; those
 * that then share one count correctly, only more slowly. */
static tb_platform_atomic_size *tb_memory_piece_of_thread(void)
{
    if (tb_memory_thread_number == 0)
    {
        tb_memory_thread_number = tb_platform_atomic_size_add(&tb_memory_thread_count, 1);
    }
    return &tb_memory_live_blocks[(tb_memory_thread_number - 1) % TB_MEMORY_PIECE_COUNT].count;
}

/* Count an allocation made by the calling thread, which has a number by
 * now: every caller has just counted, or is about to count, a live block. */
static void tb_memory_count_made(void)
{
    (void)tb_memory_piece_of_thread();
    (void)tb_platform_atomic_size_add(
        &tb_memory_made_blocks[(tb_memory_thread_number - 1) % TB_MEMORY_PIECE_COUNT].count, 1);
}

/* Installed failure handler; a NULL handler selects the default report. */
typedef struct tb_memory_failure_binding
{
    tb_memory_failure_handler *handler;
    void *context;
} tb_memory_failure_binding;

static tb_memory_failure_binding tb_memory_failure_installed = {0};

/* ---------------------------------------------------------------------------
 * Running out of memory.
 * ------------------------------------------------------------------------- */

TB_NORETURN void tb_memory_fail(size_t count, size_t size, size_t alignment)
{
    const tb_memory_failure failure = {.count = count, .size = size, .alignment = alignment};

    if (tb_memory_failure_installed.handler != NULL)
    {
        tb_memory_failure_installed.handler(&failure, tb_memory_failure_installed.context);
    }
    else
    {
        /* A fatal report allocates nothing, so it can report this. */
        tb_fatal("badger: out of memory allocating %zu x %zu bytes (alignment %zu)", count, size,
                 alignment);
    }
    /* Reached by a handler that returned: the caller was promised memory, so
     * there is nothing to return to. */
    (void)tb_fmt_flush();
    tb_platform_abort();
}

void tb_memory_set_failure_handler(tb_memory_failure_handler *handler, void *context)
{
    tb_memory_failure_installed.handler = handler;
    tb_memory_failure_installed.context = context;
}

/* ---------------------------------------------------------------------------
 * Replacing the memory functions.
 * ------------------------------------------------------------------------- */

void tb_memory_get_original_functions(tb_memory_functions *functions)
{
    TB_ASSERT(functions != NULL);
    *functions = TB_LITERAL(tb_memory_functions) TB_MEMORY_ORIGINAL_FUNCTIONS;
}

void tb_memory_get_functions(tb_memory_functions *functions)
{
    TB_ASSERT(functions != NULL);
    *functions = tb_memory_installed;
}

bool tb_memory_set_functions(const tb_memory_functions *functions)
{
    TB_ASSERT(functions != NULL);
    if (functions->malloc_function == NULL || functions->calloc_function == NULL ||
        functions->realloc_function == NULL || functions->free_function == NULL)
    {
        return false;
    }
    /* A live block would later be resized or freed by the wrong allocator. */
    if (tb_memory_allocation_count() != 0)
    {
        return false;
    }
    tb_memory_installed = *functions;
    return true;
}

size_t tb_memory_allocation_count(void)
{
    size_t count = {0};

    for (size_t piece = 0; piece < TB_MEMORY_PIECE_COUNT; piece++)
    {
        count += tb_platform_atomic_size_load(&tb_memory_live_blocks[piece].count);
    }
    return count;
}

size_t tb_memory_allocations_made(void)
{
    size_t count = {0};

    for (size_t piece = 0; piece < TB_MEMORY_PIECE_COUNT; piece++)
    {
        count += tb_platform_atomic_size_load(&tb_memory_made_blocks[piece].count);
    }
    return count;
}

/* ---------------------------------------------------------------------------
 * Allocation for callers that can recover.
 * ------------------------------------------------------------------------- */

/* Every size the memory functions see is at least 1, so their result never
 * depends on how an allocator treats empty requests. */
static size_t tb_memory_at_least_one(size_t value)
{
    if (value == 0)
    {
        return 1;
    }
    return value;
}

void *tb_try_malloc(size_t size)
{
    void *const memory = tb_memory_installed.malloc_function(tb_memory_at_least_one(size));

    if (memory != NULL)
    {
        (void)tb_platform_atomic_size_add(tb_memory_piece_of_thread(), 1);
        tb_memory_count_made();
    }
    return memory;
}

void *tb_try_calloc(size_t count, size_t size)
{
    void *memory = NULL;
    size_t total_size = {0};

    count = tb_memory_at_least_one(count);
    size = tb_memory_at_least_one(size);
    if (!tb_size_multiply(count, size, &total_size))
    {
        return NULL;
    }
    memory = tb_memory_installed.calloc_function(count, size);
    if (memory != NULL)
    {
        (void)tb_platform_atomic_size_add(tb_memory_piece_of_thread(), 1);
        tb_memory_count_made();
    }
    return memory;
}

void *tb_try_realloc(void *memory, size_t size)
{
    if (memory == NULL)
    {
        return tb_try_malloc(size);
    }
    /* A resize neither adds nor removes a block, whether or not it succeeds.
     * It is an allocation made all the same: the block may have moved. */
    void *const resized =
        tb_memory_installed.realloc_function(memory, tb_memory_at_least_one(size));
    if (resized != NULL)
    {
        tb_memory_count_made();
    }
    return resized;
}

void *tb_try_realloc_array(void *memory, size_t count, size_t size)
{
    size_t total_size = {0};

    count = tb_memory_at_least_one(count);
    size = tb_memory_at_least_one(size);
    if (!tb_size_multiply(count, size, &total_size))
    {
        return NULL;
    }
    return tb_try_realloc(memory, total_size);
}

void tb_free(void *memory)
{
    if (memory == NULL)
    {
        return;
    }
    tb_memory_installed.free_function(memory);
    (void)tb_platform_atomic_size_subtract(tb_memory_piece_of_thread(), 1);
}

/* ---------------------------------------------------------------------------
 * Allocation that fails fast.
 * ------------------------------------------------------------------------- */

void *tb_malloc(size_t size)
{
    void *const memory = tb_try_malloc(size);

    if (memory == NULL)
    {
        tb_memory_fail(1, size, 0);
    }
    return memory;
}

void *tb_calloc(size_t count, size_t size)
{
    void *const memory = tb_try_calloc(count, size);

    if (memory == NULL)
    {
        tb_memory_fail(count, size, 0);
    }
    return memory;
}

void *tb_realloc(void *memory, size_t size)
{
    void *const resized = tb_try_realloc(memory, size);

    if (resized == NULL)
    {
        tb_memory_fail(1, size, 0);
    }
    return resized;
}

void *tb_realloc_array(void *memory, size_t count, size_t size)
{
    void *const resized = tb_try_realloc_array(memory, count, size);

    if (resized == NULL)
    {
        tb_memory_fail(count, size, 0);
    }
    return resized;
}

/* ---------------------------------------------------------------------------
 * Aligned allocation, built on the memory functions so that a replacement
 * allocator needs nothing beyond the four of them.
 * ------------------------------------------------------------------------- */

static bool tb_memory_is_power_of_two(size_t value)
{
    return value != 0 && (value & (value - 1)) == 0;
}

void *tb_try_aligned_alloc(size_t alignment, size_t size)
{
    unsigned char *underlying = NULL;
    unsigned char *aligned = NULL;
    uintptr_t first_usable = {0};
    size_t padding = {0};
    size_t underlying_size = {0};

    TB_ASSERT_MSG(tb_memory_is_power_of_two(alignment), "alignment must be a power of two");
    size = tb_memory_at_least_one(size);
    /* Room for the header, plus enough slack to reach the next aligned address
     * from wherever the underlying block happens to start. */
    if (!tb_size_add(size, TB_MEMORY_ALIGNED_HEADER_SIZE, &underlying_size))
    {
        return NULL;
    }
    if (!tb_size_add(underlying_size, alignment, &underlying_size))
    {
        return NULL;
    }
    underlying = (unsigned char *)tb_try_malloc(underlying_size);
    if (underlying == NULL)
    {
        return NULL;
    }
    first_usable = (uintptr_t)underlying + TB_MEMORY_ALIGNED_HEADER_SIZE;
    padding = (size_t)(first_usable & (uintptr_t)(alignment - 1));
    if (padding != 0)
    {
        padding = alignment - padding;
    }
    aligned = underlying + TB_MEMORY_ALIGNED_HEADER_SIZE + padding;
    /* Copied, not assigned through a pointer: the header itself has no
     * alignment guarantee when the requested alignment is small. */
    memcpy(aligned - TB_MEMORY_ALIGNED_HEADER_SIZE, &underlying, TB_MEMORY_ALIGNED_HEADER_SIZE);
    return aligned;
}

void *tb_aligned_alloc(size_t alignment, size_t size)
{
    void *const memory = tb_try_aligned_alloc(alignment, size);

    if (memory == NULL)
    {
        tb_memory_fail(1, size, alignment);
    }
    return memory;
}

void tb_aligned_free(void *memory)
{
    unsigned char *underlying = NULL;

    if (memory == NULL)
    {
        return;
    }
    memcpy(&underlying, (unsigned char *)memory - TB_MEMORY_ALIGNED_HEADER_SIZE,
           TB_MEMORY_ALIGNED_HEADER_SIZE);
    tb_free(underlying);
}
