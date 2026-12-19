/* What the POSIX rivals leave to each system: Linux and macOS read their
 * monotonic clocks through different calls, as the engine's adapters do,
 * and count a process's peak memory in different units. */
#ifndef TB_BENCH_NATIVE_POSIX_H
#define TB_BENCH_NATIVE_POSIX_H

#include <stddef.h>
#include <stdint.h>

/* The platform's name: "linux" or "macos". */
extern const char tb_bench_posix_platform[];

/* What the system's clock is called: "clock_gettime". */
extern const char tb_bench_posix_clock[];

/* Read the system's monotonic clock `count` times, as its adapter reads it.
 * Returns the sum of the readings. */
uint64_t tb_bench_posix_read_clock(size_t count);

/* The bytes that getrusage()'s `ru_maxrss` stands for on this system. */
uint64_t tb_bench_posix_peak_bytes(long max_resident);

#endif
