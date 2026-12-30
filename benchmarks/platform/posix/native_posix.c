/* Linux and macOS themselves, without the engine: what the process has
 * cost, and the calls the engine's platform interfaces wrap, each doing the
 * work of one benchmark case. Every call here but the regular expressions,
 * which are the system's rival to the engine's own, is the one the adapter in
 * src/platform/posix makes, so that the difference between a case and its
 * rival is the interface and nothing else. */
/* MAP_ANONYMOUS is outside strict POSIX; ask each system for its own API. */
#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#define _FILE_OFFSET_BITS 64

#include "native_posix.h"
#include "native.h"

#include "badger/memory.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <regex.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <unistd.h>

#define NATIVE_NANOSECONDS_PER_SECOND UINT64_C(1000000000)
#define NATIVE_NANOSECONDS_PER_MICROSECOND UINT64_C(1000)

/* What a file the benchmark makes may be read and written by: its owner. */
#define NATIVE_FILE_MODE 0600

uint64_t tb_bench_native_peak_memory(void)
{
    struct rusage usage = TB_ZERO;

    if (getrusage(RUSAGE_SELF, &usage) != 0)
    {
        return 0;
    }
    return tb_bench_posix_peak_bytes(usage.ru_maxrss);
}

static uint64_t native_timeval(struct timeval time)
{
    return (uint64_t)time.tv_sec * NATIVE_NANOSECONDS_PER_SECOND +
           (uint64_t)time.tv_usec * NATIVE_NANOSECONDS_PER_MICROSECOND;
}

uint64_t tb_bench_native_processor_nanoseconds(void)
{
    struct rusage usage = TB_ZERO;

    if (getrusage(RUSAGE_SELF, &usage) != 0)
    {
        return 0;
    }
    return native_timeval(usage.ru_utime) + native_timeval(usage.ru_stime);
}

uint64_t tb_bench_native_disk_free(const char *directory)
{
    struct statvfs volume = {0};

    if (statvfs(directory, &volume) != 0)
    {
        return UINT64_MAX;
    }
    return (uint64_t)volume.f_bavail * (uint64_t)volume.f_frsize;
}

/* The lock and what it guards are in memory together, as the engine's case
 * has them, so that neither loop keeps its count in a register. */
typedef struct native_guarded
{
    pthread_mutex_t lock;
    uint64_t count;
} native_guarded;

static uint64_t native_lock_mutex(size_t count)
{
    static native_guarded guarded = {PTHREAD_MUTEX_INITIALIZER, 0};

    guarded.count = 0;
    for (size_t round = 0; round < count; round++)
    {
        (void)pthread_mutex_lock(&guarded.lock);
        guarded.count++;
        (void)pthread_mutex_unlock(&guarded.lock);
    }
    return guarded.count;
}

static void *native_thread_entry(void *argument)
{
    return argument;
}

static uint64_t native_run_threads(size_t count)
{
    uint64_t started = 0;

    for (size_t index = 0; index < count; index++)
    {
        pthread_t thread = {0};

        if (pthread_create(&thread, NULL, native_thread_entry, NULL) != 0)
        {
            continue;
        }
        (void)pthread_join(thread, NULL);
        started++;
    }
    return started;
}

/* A file opened as tb_file_open() opens one, again when a signal interrupts. */
static int native_open(const char *path, int mode)
{
    int descriptor = -1;

    do
    {
        descriptor = open(path, mode, NATIVE_FILE_MODE);
    } while (descriptor < 0 && errno == EINTR);
    return descriptor;
}

static uint64_t native_write_file(const char *path, const unsigned char *block, size_t block_size,
                                  size_t blocks)
{
    const int descriptor = native_open(path, O_WRONLY | O_CREAT | O_TRUNC);
    uint64_t total = 0;

    if (descriptor < 0)
    {
        return 0;
    }
    for (size_t index = 0; index < blocks; index++)
    {
        const ssize_t written = write(descriptor, block, block_size);

        if (written <= 0)
        {
            break;
        }
        total += (uint64_t)written;
    }
    (void)close(descriptor);
    return total;
}

static uint64_t native_read_file(const char *path, unsigned char *block, size_t block_size)
{
    const int descriptor = native_open(path, O_RDONLY);
    uint64_t total = 0;

    if (descriptor < 0)
    {
        return 0;
    }
    for (;;)
    {
        const ssize_t count = read(descriptor, block, block_size);

        if (count <= 0)
        {
            break;
        }
        total += (uint64_t)count;
    }
    (void)close(descriptor);
    return total;
}

static uint64_t native_commit_memory(size_t count, size_t size)
{
    uint64_t sum = 0;

    for (size_t index = 0; index < count; index++)
    {
        void *const address = mmap(NULL, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

        if (address == MAP_FAILED)
        {
            continue;
        }
        (void)mprotect(address, size, PROT_READ | PROT_WRITE);
        sum += (uintptr_t)address >> 12;
        (void)munmap(address, size);
    }
    return sum;
}

/* The system's regular expressions: POSIX's, which match leftmost-longest
 * with an engine of each C library's own. */
static void *native_compile_regex(const char *pattern)
{
    regex_t *const regex = (regex_t *)tb_malloc(sizeof(regex_t));

    if (regcomp(regex, pattern, REG_EXTENDED) != 0)
    {
        tb_free(regex);
        return NULL;
    }
    return regex;
}

static uint64_t native_count_matches(void *regex, const char *text, size_t length)
{
    uint64_t count = 0;
    size_t position = 0;

    while (position <= length)
    {
        regmatch_t match = {0};
        const int flags = position > 0 ? REG_NOTBOL : 0;

        if (regexec((const regex_t *)regex, text + position, 1, &match, flags) != 0)
        {
            break;
        }
        count++;
        /* An empty match moves on a byte, as the patterns measured are ASCII. */
        if (match.rm_eo == match.rm_so)
        {
            position += (size_t)match.rm_eo + 1;
        }
        else
        {
            position += (size_t)match.rm_eo;
        }
    }
    return count;
}

static void native_free_regex(void *regex)
{
    regfree((regex_t *)regex);
    tb_free(regex);
}

const tb_bench_native_table *tb_bench_native_get(void)
{
    static const tb_bench_native_table native = {
        .platform = tb_bench_posix_platform,
        .mutex_name = "pthread_mutex",
        .lock_mutex = native_lock_mutex,
        .clock_name = tb_bench_posix_clock,
        .read_clock = tb_bench_posix_read_clock,
        .thread_name = "pthread_create",
        .run_threads = native_run_threads,
        .file_name = "write and read",
        .write_file = native_write_file,
        .read_file = native_read_file,
        .memory_name = "mmap and mprotect",
        .commit_memory = native_commit_memory,
        .regex_name = "regcomp and regexec",
        .compile_regex = native_compile_regex,
        .count_matches = native_count_matches,
        .free_regex = native_free_regex,
    };

    return &native;
}
