/* What Linux does its own way among the POSIX rivals: the clock the
 * engine's adapter reads, and the unit of a process's peak memory. */
/* clock_gettime is a POSIX function; request the POSIX API from the strict C17 headers. */
#define _POSIX_C_SOURCE 200809L

#include "../posix/native_posix.h"

#include <time.h>

/* getrusage() counts the peak resident set in kibibytes here. */
#define NATIVE_LINUX_BYTES_PER_UNIT UINT64_C(1024)

const char tb_bench_posix_platform[] = "linux";
const char tb_bench_posix_clock[] = "clock_gettime";

uint64_t tb_bench_posix_read_clock(size_t count)
{
    uint64_t sum = 0;

    for (size_t index = 0; index < count; index++)
    {
        struct timespec now = {0};

        (void)clock_gettime(CLOCK_MONOTONIC, &now);
        sum += (uint64_t)now.tv_nsec;
    }
    return sum;
}

uint64_t tb_bench_posix_peak_bytes(long max_resident)
{
    if (max_resident <= 0)
    {
        return 0;
    }
    return (uint64_t)max_resident * NATIVE_LINUX_BYTES_PER_UNIT;
}
