/* What macOS does its own way among the POSIX rivals: the clock the
 * engine's adapter reads, and the unit of a process's peak memory. */
/* clock_gettime_nsec_np is an Apple function; request it from the strict C17 headers. */
#define _DARWIN_C_SOURCE

#include "../posix/native_posix.h"

#include <time.h>

const char tb_bench_posix_platform[] = "macos";
const char tb_bench_posix_clock[] = "clock_gettime_nsec_np";

uint64_t tb_bench_posix_read_clock(size_t count)
{
    uint64_t sum = 0;

    for (size_t index = 0; index < count; index++)
    {
        sum += clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    }
    return sum;
}

/* getrusage() counts the peak resident set in bytes here. */
uint64_t tb_bench_posix_peak_bytes(long max_resident)
{
    if (max_resident <= 0)
    {
        return 0;
    }
    return (uint64_t)max_resident;
}
