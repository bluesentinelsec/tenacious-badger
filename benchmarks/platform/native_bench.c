/* The platform's primitives beside the system's own: what the engine's
 * interface adds to a mutex, the clock, a thread, a file and virtual memory.
 *
 * Each case does through the engine what its rival does through the system
 * (native.h), with the same calls beneath, in turn, round after round. The
 * line of the engine's case ends with how much more an operation cost it,
 * and how far the rounds were from that. The engine is a shared library, so
 * every call of it is one call further than the system's own: that, and
 * what the interface checks and converts, is the overhead. */
#include "tb_bench.h"

#include "native.h"

#include "badger/file.h"
#include "badger/memory.h"
#include "badger/platform.h"
#include "badger/str.h"
#include "badger/thread.h"
#include "badger/virtual_memory.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define NATIVE_LOCKS ((size_t)2000000)
#define NATIVE_CLOCK_READS ((size_t)2000000)
#define NATIVE_THREADS ((size_t)400)
#define NATIVE_COMMITS ((size_t)2000)
#define NATIVE_COMMIT_SIZE ((size_t)1 << 20)

/* A file of 16 MiB, written and read 64 KiB at a time. */
#define NATIVE_BLOCK_SIZE ((size_t)64 << 10)
#define NATIVE_BLOCKS ((size_t)256)
#define NATIVE_BLOCKS_QUICK ((size_t)4)

typedef struct native_state
{
    const tb_bench_native_table *native;
    size_t count;         /* Operations in a run. */
    tb_mutex lock;        /* Guards `guarded`. */
    uint64_t guarded;     /* Raised once under every lock. */
    char *directory;      /* Where the file is. */
    char *path;           /* The file. */
    unsigned char *block; /* What is written, and what is read into. */
} native_state;

/* ---------------------------------------------------------------------------
 * A mutex.
 * ------------------------------------------------------------------------- */

static void run_engine_mutex(void *context)
{
    native_state *const state = (native_state *)context;

    state->guarded = 0;
    for (size_t round = 0; round < state->count; round++)
    {
        tb_mutex_lock(&state->lock);
        state->guarded++;
        tb_mutex_unlock(&state->lock);
    }
    tb_bench_keep(state->guarded);
}

static void run_native_mutex(void *context)
{
    const native_state *const state = (const native_state *)context;

    tb_bench_keep(state->native->lock_mutex(state->count));
}

/* ---------------------------------------------------------------------------
 * The clock.
 * ------------------------------------------------------------------------- */

static void run_engine_clock(void *context)
{
    const native_state *const state = (const native_state *)context;
    uint64_t sum = 0;

    for (size_t index = 0; index < state->count; index++)
    {
        sum += tb_platform_clock_nanoseconds();
    }
    tb_bench_keep(sum);
}

static void run_native_clock(void *context)
{
    const native_state *const state = (const native_state *)context;

    tb_bench_keep(state->native->read_clock(state->count));
}

/* ---------------------------------------------------------------------------
 * A thread.
 * ------------------------------------------------------------------------- */

static void do_nothing(void *argument)
{
    (void)argument;
}

static void run_engine_threads(void *context)
{
    const native_state *const state = (const native_state *)context;

    for (size_t index = 0; index < state->count; index++)
    {
        tb_thread thread = {0};

        tb_thread_create(&thread, do_nothing, NULL);
        tb_thread_join(&thread);
    }
    tb_bench_keep(state->count);
}

static void run_native_threads(void *context)
{
    const native_state *const state = (const native_state *)context;

    tb_bench_keep(state->native->run_threads(state->count));
}

/* ---------------------------------------------------------------------------
 * A file.
 * ------------------------------------------------------------------------- */

static tb_path_view path_of(const native_state *state)
{
    return TB_LITERAL(tb_path_view){state->path, tb_str_length(state->path)};
}

static void run_engine_write(void *context)
{
    const native_state *const state = (const native_state *)context;
    tb_file file = {0};
    uint64_t total = 0;

    if (tb_file_open(path_of(state), TB_FILE_WRITE | TB_FILE_CREATE | TB_FILE_TRUNCATE, &file) !=
        TB_FS_OK)
    {
        return;
    }
    for (size_t index = 0; index < state->count; index++)
    {
        size_t written = 0;

        if (tb_file_write(&file, state->block, NATIVE_BLOCK_SIZE, &written) != TB_FS_OK)
        {
            break;
        }
        total += written;
    }
    (void)tb_file_close(&file);
    tb_bench_keep(total);
}

static void run_native_write(void *context)
{
    const native_state *const state = (const native_state *)context;

    tb_bench_keep(
        state->native->write_file(state->path, state->block, NATIVE_BLOCK_SIZE, state->count));
}

static void run_engine_read(void *context)
{
    const native_state *const state = (const native_state *)context;
    tb_file file = {0};
    uint64_t total = 0;

    if (tb_file_open(path_of(state), TB_FILE_READ, &file) != TB_FS_OK)
    {
        return;
    }
    for (;;)
    {
        size_t read = 0;

        if (tb_file_read(&file, state->block, NATIVE_BLOCK_SIZE, &read) != TB_FS_OK || read == 0)
        {
            break;
        }
        total += read;
    }
    (void)tb_file_close(&file);
    tb_bench_keep(total);
}

static void run_native_read(void *context)
{
    const native_state *const state = (const native_state *)context;

    tb_bench_keep(state->native->read_file(state->path, state->block, NATIVE_BLOCK_SIZE));
}

/* ---------------------------------------------------------------------------
 * Virtual memory.
 * ------------------------------------------------------------------------- */

static void run_engine_commit(void *context)
{
    const native_state *const state = (const native_state *)context;
    uint64_t sum = 0;

    for (size_t index = 0; index < state->count; index++)
    {
        tb_vm_region region = {0};

        if (tb_vm_reserve(NATIVE_COMMIT_SIZE, &region) != TB_VM_OK)
        {
            continue;
        }
        (void)tb_vm_commit(&region, 0, NATIVE_COMMIT_SIZE);
        sum += (uintptr_t)region.address >> 12;
        (void)tb_vm_release(&region);
    }
    tb_bench_keep(sum);
}

static void run_native_commit(void *context)
{
    const native_state *const state = (const native_state *)context;

    tb_bench_keep(state->native->commit_memory(state->count, NATIVE_COMMIT_SIZE));
}

/* ---------------------------------------------------------------------------
 * The cases.
 * ------------------------------------------------------------------------- */

/* Measure the engine's case beside the system's, or alone where the
 * platform has no rival. */
static void measure_pair(tb_bench *bench, native_state *state, const char *name,
                         const char *engine_name, tb_bench_function *engine,
                         const char *native_name, tb_bench_function *native)
{
    const tb_bench_case cases[2] = {
        {.name = name,
         .variant = engine_name,
         .operations = (double)state->count,
         .run = engine,
         .context = state},
        {.name = name,
         .variant = native_name != NULL ? native_name : "none",
         .operations = (double)state->count,
         .run = native,
         .context = state},
    };

    if (native_name == NULL)
    {
        tb_bench_measure(bench, "native", cases, 1);
        return;
    }
    tb_bench_compare(bench, "native", cases, 2, 1);
}

static void measure_files(tb_bench *bench, native_state *state)
{
    const tb_bench_native_table *const native = state->native;

    state->directory = (char *)tb_calloc(TB_BENCH_PATH_CAPACITY, 1);
    state->path = (char *)tb_calloc(TB_BENCH_PATH_CAPACITY, 1);
    state->block = (unsigned char *)tb_malloc(NATIVE_BLOCK_SIZE);
    memset(state->block, 0x5A, NATIVE_BLOCK_SIZE);
    state->count = tb_bench_size(bench, NATIVE_BLOCKS);
    if (state->count < NATIVE_BLOCKS)
    {
        state->count = NATIVE_BLOCKS_QUICK;
    }
    if (tb_bench_temp_directory(state->directory) &&
        tb_bench_temp_path(state->directory, "native.bin", state->path))
    {
        measure_pair(bench, state, "write a file of 16 MiB, 64 KiB at a time", "tb_file_write",
                     run_engine_write, native->file_name, run_native_write);
        /* The last write left the file whole, whoever wrote it. */
        measure_pair(bench, state, "read a file of 16 MiB, 64 KiB at a time", "tb_file_read",
                     run_engine_read, native->file_name, run_native_read);
        (void)tb_fs_remove(path_of(state));
        (void)tb_fs_remove(
            TB_LITERAL(tb_path_view){state->directory, tb_str_length(state->directory)});
    }
    else
    {
        tb_bench_skip(bench, "native", "the file cases: no temporary directory could be made");
    }
    tb_free(state->block);
    tb_free(state->path);
    tb_free(state->directory);
}

void tb_bench_native(tb_bench *bench)
{
    native_state state = {.native = tb_bench_native_get()};
    const tb_bench_native_table *const native = state.native;

    if (!tb_bench_wants(bench, "native"))
    {
        return;
    }
    state.count = tb_bench_size(bench, NATIVE_LOCKS);
    measure_pair(bench, &state, "lock and unlock a mutex nobody else wants", "tb_mutex",
                 run_engine_mutex, native->mutex_name, run_native_mutex);
    state.count = tb_bench_size(bench, NATIVE_CLOCK_READS);
    measure_pair(bench, &state, "read the clock", "tb_platform_clock_nanoseconds", run_engine_clock,
                 native->clock_name, run_native_clock);
    state.count = tb_bench_size(bench, NATIVE_THREADS);
    measure_pair(bench, &state, "start a thread and wait for it", "tb_thread_create",
                 run_engine_threads, native->thread_name, run_native_threads);
    state.count = tb_bench_size(bench, NATIVE_COMMITS);
    measure_pair(bench, &state, "reserve, commit and release 1 MiB", "tb_vm_reserve",
                 run_engine_commit, native->memory_name, run_native_commit);
    measure_files(bench, &state);
}
