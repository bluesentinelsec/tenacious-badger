/** @file native.h
 * @brief What the benchmarks ask of the system itself, without the engine.
 *
 * Two things. **What the process has cost**: its peak memory and the
 * processor time it has used, which the harness reports beside a case's
 * times, and the room left on a disk, which a case that writes a large file
 * asks before it does. **The native rivals**: the system's own mutex,
 * clock, thread, file and virtual memory, each doing what a case does
 * through the engine, so that the two are measured in turn and the
 * difference is what the engine's interface adds.
 *
 * Every platform has a source file of its own under this directory, and the
 * build system compiles the one that belongs: `win32/`, `linux/` and
 * `macos/` (the last two share `posix/`), and `none/` for a platform with
 * no adapter, where nothing is known and there is no rival. Shared code
 * never asks which platform it is on: it asks tb_bench_native_get() what
 * there is.
 */
#ifndef TB_BENCH_NATIVE_H
#define TB_BENCH_NATIVE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * @brief The most memory the process has held at one time, in bytes: its
 * peak working set on Windows, its peak resident set elsewhere.
 * @return The bytes, or 0 where the platform does not say.
 * @par Threading Thread-safe.
 */
uint64_t tb_bench_native_peak_memory(void);

/**
 * @brief The processor time every thread of the process has used since it
 * started, in user and in kernel mode, in nanoseconds.
 *
 * The system counts it in ticks, of about 16 milliseconds on Windows, so a
 * difference of two readings means something over tenths of a second and
 * nothing over less.
 * @return The nanoseconds, or 0 where the platform does not say.
 * @par Threading Thread-safe.
 */
uint64_t tb_bench_native_processor_nanoseconds(void);

/**
 * @brief The bytes a file in a directory may still grow by.
 * @param directory An existing directory, UTF-8; required non-null.
 * @return The bytes free to the caller on the directory's volume, or
 * UINT64_MAX where the platform does not say.
 * @par Threading Thread-safe.
 */
uint64_t tb_bench_native_disk_free(const char *directory);

/**
 * @brief The system's own primitives, each doing the work of one benchmark
 * case. A name that is NULL means the platform has no such rival, and its
 * functions are NULL too.
 */
typedef struct tb_bench_native_table
{
    /** The platform these belong to: "win32", "linux", "macos", or "none". */
    const char *platform;

    /** What the mutex is: "SRWLOCK", "pthread_mutex". */
    const char *mutex_name;
    /** Take the system's mutex, add one to a count it guards, and give it
     * back, `count` times, with nobody else after it. Returns the count. */
    uint64_t (*lock_mutex)(size_t count);

    /** What the clock is: "QueryPerformanceCounter", "clock_gettime". */
    const char *clock_name;
    /** Read the system's monotonic clock `count` times, in its own units.
     * Returns the sum of the readings. */
    uint64_t (*read_clock)(size_t count);

    /** What the thread is: "CreateThread", "pthread_create". */
    const char *thread_name;
    /** Start a thread that returns at once and wait for it, `count` times.
     * Returns how many started. */
    uint64_t (*run_threads)(size_t count);

    /** What the file is: "WriteFile and ReadFile", "write and read". */
    const char *file_name;
    /** Create or empty the file at `path` (UTF-8) and write `blocks` blocks
     * of `block_size` bytes from `block` to it. Returns the bytes written. */
    uint64_t (*write_file)(const char *path, const unsigned char *block, size_t block_size,
                           size_t blocks);
    /** Read the file at `path` to its end, `block_size` bytes at a time into
     * `block`. Returns the bytes read. */
    uint64_t (*read_file)(const char *path, unsigned char *block, size_t block_size);

    /** What the memory is: "VirtualAlloc", "mmap and mprotect". */
    const char *memory_name;
    /** Reserve `size` bytes of address space, commit all of it, and release
     * it, `count` times, touching none of it. Returns a sum over the
     * addresses. */
    uint64_t (*commit_memory)(size_t count, size_t size);

    /** What the regular expressions are: "regcomp and regexec". */
    const char *regex_name;
    /** Compile a POSIX extended pattern (UTF-8). Returns the system's
     * compiled pattern, for count_matches and free_regex, or NULL when it
     * does not compile. */
    void *(*compile_regex)(const char *pattern);
    /** Count the matches of a compiled pattern in `text`, which has a zero
     * byte after its `length` bytes, each search starting where the last
     * match ended. Returns the count. */
    uint64_t (*count_matches)(void *regex, const char *text, size_t length);
    /** Release a pattern compile_regex made. */
    void (*free_regex)(void *regex);
} tb_bench_native_table;

/**
 * @brief The rivals this platform has.
 * @return The table; never NULL, and the same for the life of the process.
 * @par Threading Thread-safe. The functions of the table are for one thread
 * at a time.
 */
const tb_bench_native_table *tb_bench_native_get(void);

#endif
