/* CLOCK_BOOTTIME is Linux's own clock; request it, and the POSIX functions
 * used here, from the strict C17 headers. */
#if !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif

#include "badger/system.h"

#include "badger/assert.h"

#include "../shared/system_text.h"
#include "system_proc.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

/* What the machine and its processes are doing is what the kernel writes
 * under /proc. Reading that text is in system_proc.c, which touches nothing;
 * fetching it is here. */

#define TB_LINUX_NANOSECONDS_PER_SECOND UINT64_C(1000000000)
#define TB_LINUX_NANOSECONDS_PER_MICROSECOND UINT64_C(1000)

/* The kernel's ticks in a second, where it will not say: what it has been on
 * every architecture the engine runs on. */
#define TB_LINUX_TICKS_PER_SECOND_DEFAULT UINT64_C(100)

/* The bytes of a page, where the system will not say. */
#define TB_LINUX_PAGE_BYTES_DEFAULT UINT64_C(4096)

/* Room for the start of a file that is read for a few of its first lines:
 * /proc/meminfo, /proc/self/status, the first line of /proc/stat, and
 * /etc/os-release. */
#define TB_LINUX_TEXT_CAPACITY ((size_t)8192)

/* Room for /proc/<id>/stat: a name of at most 64 bytes and 51 numbers. */
#define TB_LINUX_PROCESS_STAT_CAPACITY ((size_t)2048)

/* Room for "/proc/", the 20 digits of an id, "/stat" and a terminator. */
#define TB_LINUX_PROCESS_PATH_CAPACITY ((size_t)40)

/* How many ids the list of processes has room for at first, and how many
 * bytes of /proc/stat are read at first; each doubles when it is too
 * small. */
#define TB_LINUX_ID_CAPACITY_START ((size_t)1024)
#define TB_LINUX_STAT_CAPACITY_START ((size_t)16384)

/* ---------------------------------------------------------------------------
 * Fetching the kernel's text.
 * ------------------------------------------------------------------------- */

/* Why a file or a directory could not be opened or read. */
/* coverage-off: needs a file of /proc that cannot be opened or read */
static tb_system_result tb_linux_system_result_of(int error)
{
    switch (error)
    {
    case ENOENT:
    case ENOTDIR:
        /* No /proc here, or a kernel that does not write this file. */
        return TB_SYSTEM_UNAVAILABLE;
    case EACCES:
    case EPERM:
        return TB_SYSTEM_ACCESS;
    case EMFILE:
    case ENFILE:
    case ENOMEM:
        return TB_SYSTEM_NO_MEMORY;
    default:
        return TB_SYSTEM_OS_ERROR;
    }
}
/* coverage-on */

/* Reads the start of a file into `buffer`, of `capacity` bytes: as much as
 * fits, which for the files read this way is all that is asked of them.
 * `length` receives the bytes read. `error` receives the system's reason
 * for a failure, or 0. */
static tb_system_result tb_linux_read_start(const char *path, char *buffer, size_t capacity,
                                            size_t *length, int *error)
{
    FILE *const file = fopen(path, "r");

    *length = 0;
    *error = 0;
    /* coverage-off: needs a file that is not there, or a process that ends while it is read */
    if (file == NULL)
    {
        *error = errno;
        return tb_linux_system_result_of(*error);
    }
    /* coverage-on */
    *length = fread(buffer, 1, capacity, file);
    /* coverage-off: as above */
    if (ferror(file) != 0)
    {
        *error = errno;
        *length = 0;
    }
    /* coverage-on */
    (void)fclose(file);
    /* coverage-off: as above */
    if (*error != 0)
    {
        return tb_linux_system_result_of(*error);
    }
    /* coverage-on */
    return TB_SYSTEM_OK;
}

/* Reads the whole of a file into memory of the C library's, which the caller
 * frees. The kernel does not say how long a file of /proc is, so the room
 * doubles until the file ends inside it. */
static tb_system_result tb_linux_read_whole(const char *path, char **text, size_t *length)
{
    FILE *const file = fopen(path, "r");
    size_t capacity = TB_LINUX_STAT_CAPACITY_START;
    char *buffer = NULL;
    size_t used = 0;
    tb_system_result result = TB_SYSTEM_OK;

    *text = NULL;
    *length = 0;
    if (file == NULL)
    {
        return tb_linux_system_result_of(errno);
    }
    buffer = (char *)malloc(capacity);
    /* coverage-off: memory for a file of a few kilobytes, and a read of /proc that fails */
    if (buffer == NULL)
    {
        result = TB_SYSTEM_NO_MEMORY;
    }
    /* coverage-on */
    while (result == TB_SYSTEM_OK)
    {
        char *larger = NULL;

        used += fread(buffer + used, 1, capacity - used, file);
        /* coverage-off: as above */
        if (ferror(file) != 0)
        {
            result = tb_linux_system_result_of(errno);
            break;
        }
        /* coverage-on */
        if (used < capacity)
        {
            /* The read stopped short of its room: the file ended. */
            break;
        }
        /* coverage-off: as above */
        if (capacity > SIZE_MAX / 2)
        {
            result = TB_SYSTEM_NO_MEMORY;
            break;
        }
        /* coverage-on */
        capacity *= 2;
        larger = (char *)realloc(buffer, capacity);
        /* coverage-off: as above */
        if (larger == NULL)
        {
            result = TB_SYSTEM_NO_MEMORY;
            break;
        }
        /* coverage-on */
        buffer = larger;
    }
    (void)fclose(file);
    /* coverage-off: as above */
    if (result != TB_SYSTEM_OK)
    {
        free(buffer);
        return result;
    }
    /* coverage-on */
    *text = buffer;
    *length = used;
    return TB_SYSTEM_OK;
}

/* ---------------------------------------------------------------------------
 * Units.
 * ------------------------------------------------------------------------- */

static uint64_t tb_linux_ticks_per_second(void)
{
    const long ticks = sysconf(_SC_CLK_TCK);

    /* coverage-off: every Linux says */
    if (ticks < 1)
    {
        return TB_LINUX_TICKS_PER_SECOND_DEFAULT;
    }
    /* coverage-on */
    return (uint64_t)ticks;
}

static uint64_t tb_linux_page_bytes(void)
{
    const long bytes = sysconf(_SC_PAGESIZE);

    /* coverage-off: every Linux says */
    if (bytes < 1)
    {
        return TB_LINUX_PAGE_BYTES_DEFAULT;
    }
    /* coverage-on */
    return (uint64_t)bytes;
}

static uint64_t tb_linux_ticks_to_nanoseconds(uint64_t ticks, uint64_t ticks_per_second)
{
    return tb_native_system_scale(ticks, TB_LINUX_NANOSECONDS_PER_SECOND, ticks_per_second);
}

static uint64_t tb_linux_timeval_nanoseconds(const struct timeval *value)
{
    uint64_t nanoseconds = 0;

    if (value->tv_sec > 0)
    {
        nanoseconds = (uint64_t)value->tv_sec * TB_LINUX_NANOSECONDS_PER_SECOND;
    }
    if (value->tv_usec > 0)
    {
        nanoseconds += (uint64_t)value->tv_usec * TB_LINUX_NANOSECONDS_PER_MICROSECOND;
    }
    return nanoseconds;
}

/* How long ago the system started, the time it slept included. */
static tb_system_result tb_linux_read_uptime(uint64_t *nanoseconds)
{
    struct timespec now = {0};

    /* coverage-off: every Linux the engine supports has the clock */
    if (clock_gettime(CLOCK_BOOTTIME, &now) != 0)
    {
        if (errno == EINVAL)
        {
            return TB_SYSTEM_UNAVAILABLE;
        }
        return TB_SYSTEM_OS_ERROR;
    }
    /* coverage-on */
    *nanoseconds = (uint64_t)now.tv_sec * TB_LINUX_NANOSECONDS_PER_SECOND + (uint64_t)now.tv_nsec;
    return TB_SYSTEM_OK;
}

/* ---------------------------------------------------------------------------
 * Processors.
 * ------------------------------------------------------------------------- */

tb_system_result tb_system_get_processor_times(tb_system_processor_times *times)
{
    char text[TB_LINUX_TEXT_CAPACITY] = {0};
    tb_system_processor_times total = {0};
    size_t length = 0;
    size_t count = 0;
    int error = 0;
    tb_system_result result = TB_SYSTEM_OK;

    TB_ASSERT(times != NULL);
    result = tb_linux_read_start("/proc/stat", text, sizeof(text), &length, &error);
    /* coverage-off: needs a Linux without /proc */
    if (result != TB_SYSTEM_OK)
    {
        return result;
    }
    /* coverage-on */
    /* The line about all the processors is the file's first. The lines
     * about each of them follow it and may be cut where the buffer ends, so
     * only the first is given to be read. */
    for (size_t index = 0; index < length; index++)
    {
        if (text[index] == '\n')
        {
            length = index + 1;
            break;
        }
    }
    /* coverage-off: every kernel writes the line */
    if (!tb_linux_proc_parse_cpu_times(text, length, tb_linux_ticks_per_second(), &total, NULL, 0,
                                       &count))
    {
        return TB_SYSTEM_UNAVAILABLE;
    }
    /* coverage-on */
    *times = total;
    return TB_SYSTEM_OK;
}

tb_system_result tb_system_list_processor_times(tb_system_processor_times *times, size_t capacity,
                                                size_t *count)
{
    const uint64_t ticks_per_second = tb_linux_ticks_per_second();
    char *text = NULL;
    size_t length = 0;
    size_t found = 0;
    tb_system_result result = TB_SYSTEM_OK;

    TB_ASSERT(times != NULL || capacity == 0);
    TB_ASSERT(count != NULL);
    /* The whole file is read once, so that the processors are counted and
     * then listed from one reading of them. */
    result = tb_linux_read_whole("/proc/stat", &text, &length);
    /* coverage-off: needs a Linux without /proc */
    if (result != TB_SYSTEM_OK)
    {
        return result;
    }
    /* coverage-on */
    /* coverage-off: every kernel writes the lines */
    if (!tb_linux_proc_parse_cpu_times(text, length, ticks_per_second, NULL, NULL, 0, &found))
    {
        free(text);
        return TB_SYSTEM_UNAVAILABLE;
    }
    /* coverage-on */
    *count = found;
    if (found > capacity)
    {
        free(text);
        return TB_SYSTEM_BUFFER_TOO_SMALL;
    }
    (void)tb_linux_proc_parse_cpu_times(text, length, ticks_per_second, NULL, times, capacity,
                                        &found);
    free(text);
    return TB_SYSTEM_OK;
}

/* ---------------------------------------------------------------------------
 * Memory.
 * ------------------------------------------------------------------------- */

tb_system_result tb_system_get_memory(tb_system_memory *memory)
{
    char text[TB_LINUX_TEXT_CAPACITY] = {0};
    size_t length = 0;
    int error = 0;
    uint64_t total_bytes = 0;
    uint64_t available_bytes = 0;
    tb_system_result result = TB_SYSTEM_OK;

    TB_ASSERT(memory != NULL);
    result = tb_linux_read_start("/proc/meminfo", text, sizeof(text), &length, &error);
    /* coverage-off: needs a Linux without /proc */
    if (result != TB_SYSTEM_OK)
    {
        return result;
    }
    if (!tb_linux_proc_parse_memory(text, length, &total_bytes, &available_bytes))
    {
        return TB_SYSTEM_UNAVAILABLE;
    }
    /* coverage-on */
    memory->total_bytes = total_bytes;
    memory->available_bytes = available_bytes;
    return TB_SYSTEM_OK;
}

/* ---------------------------------------------------------------------------
 * This process.
 * ------------------------------------------------------------------------- */

tb_system_result tb_system_get_process_usage(tb_system_process_usage *usage)
{
    char text[TB_LINUX_TEXT_CAPACITY] = {0};
    const uint64_t ticks_per_second = tb_linux_ticks_per_second();
    tb_linux_process_stat fields = {0};
    struct rusage self = TB_ZERO;
    size_t length = 0;
    int error = 0;
    uint64_t resident_bytes = 0;
    uint64_t peak_bytes = 0;
    uint64_t uptime = 0;
    uint64_t started = 0;
    uint64_t running = 0;
    tb_system_result result = TB_SYSTEM_OK;

    TB_ASSERT(usage != NULL);
    result = tb_linux_read_start("/proc/self/status", text, sizeof(text), &length, &error);
    /* coverage-off: needs a Linux without /proc */
    if (result != TB_SYSTEM_OK)
    {
        return result;
    }
    if (!tb_linux_proc_find_kilobytes(text, length, "VmRSS", &resident_bytes))
    {
        return TB_SYSTEM_UNAVAILABLE;
    }
    /* coverage-on */
    /* The most it has been is at least what it is: the kernel updates the
     * two at different moments. */
    (void)tb_linux_proc_find_kilobytes(text, length, "VmHWM", &peak_bytes);
    if (peak_bytes < resident_bytes)
    {
        peak_bytes = resident_bytes;
    }

    /* coverage-off: the call has no way to fail for the calling process */
    if (getrusage(RUSAGE_SELF, &self) != 0)
    {
        return TB_SYSTEM_OS_ERROR;
    }
    /* coverage-on */

    /* The kernel says when the process started, in ticks after the system
     * did. */
    result = tb_linux_read_start("/proc/self/stat", text, sizeof(text), &length, &error);
    /* coverage-off: needs a Linux without /proc */
    if (result != TB_SYSTEM_OK)
    {
        return result;
    }
    if (!tb_linux_proc_parse_process_stat(text, length, &fields))
    {
        return TB_SYSTEM_UNAVAILABLE;
    }
    /* coverage-on */
    result = tb_linux_read_uptime(&uptime);
    /* coverage-off: as tb_linux_read_uptime() */
    if (result != TB_SYSTEM_OK)
    {
        return result;
    }
    /* coverage-on */
    started = tb_linux_ticks_to_nanoseconds(fields.start_ticks, ticks_per_second);
    if (uptime > started)
    {
        running = uptime - started;
    }

    usage->id = (uint64_t)getpid();
    usage->resident_bytes = resident_bytes;
    usage->peak_resident_bytes = peak_bytes;
    usage->user_nanoseconds = tb_linux_timeval_nanoseconds(&self.ru_utime);
    usage->system_nanoseconds = tb_linux_timeval_nanoseconds(&self.ru_stime);
    usage->running_nanoseconds = running;
    return TB_SYSTEM_OK;
}

/* ---------------------------------------------------------------------------
 * The processes.
 * ------------------------------------------------------------------------- */

/* The ids of the processes there are, at one reading of /proc, in memory of
 * the C library's that the caller frees. Every process has a directory
 * there, named by its id. */
static tb_system_result tb_linux_read_process_ids(uint64_t **ids, size_t *count)
{
    DIR *const directory = opendir("/proc");
    size_t capacity = TB_LINUX_ID_CAPACITY_START;
    uint64_t *list = NULL;
    size_t found = 0;
    tb_system_result result = TB_SYSTEM_OK;

    *ids = NULL;
    *count = 0;
    /* coverage-off: needs a Linux without /proc, or no memory for a few kilobytes */
    if (directory == NULL)
    {
        return tb_linux_system_result_of(errno);
    }
    list = (uint64_t *)malloc(capacity * sizeof(*list));
    if (list == NULL)
    {
        result = TB_SYSTEM_NO_MEMORY;
    }
    /* coverage-on */
    while (result == TB_SYSTEM_OK)
    {
        const struct dirent *entry = NULL;
        uint64_t id = 0;

        errno = 0;
        entry = readdir(directory);
        if (entry == NULL)
        {
            /* coverage-off: the kernel does not fail to list /proc */
            if (errno != 0)
            {
                result = tb_linux_system_result_of(errno);
            }
            /* coverage-on */
            break;
        }
        if (!tb_linux_proc_parse_id(entry->d_name, &id))
        {
            continue;
        }
        if (found == capacity)
        {
            uint64_t *larger = NULL;

            /* coverage-off: needs more processes than a machine has, or no memory */
            if (capacity > SIZE_MAX / (2 * sizeof(*list)))
            {
                result = TB_SYSTEM_NO_MEMORY;
                break;
            }
            /* coverage-on */
            capacity *= 2;
            larger = (uint64_t *)realloc(list, capacity * sizeof(*list));
            /* coverage-off: as above */
            if (larger == NULL)
            {
                result = TB_SYSTEM_NO_MEMORY;
                break;
            }
            /* coverage-on */
            list = larger;
        }
        list[found] = id;
        found++;
    }
    (void)closedir(directory);
    /* coverage-off: as above */
    if (result != TB_SYSTEM_OK)
    {
        free(list);
        return result;
    }
    /* coverage-on */
    *ids = list;
    *count = found;
    return TB_SYSTEM_OK;
}

/* Writes "/proc/<id>/stat" into `path`, of TB_LINUX_PROCESS_PATH_CAPACITY
 * bytes. */
static void tb_linux_write_stat_path(uint64_t id, char *path)
{
    static const char prefix[] = "/proc/";
    static const char suffix[] = "/stat";
    size_t length = 0;

    for (size_t index = 0; prefix[index] != '\0'; index++)
    {
        path[length] = prefix[index];
        length++;
    }
    length += tb_native_system_format_numbers(path + length,
                                              TB_LINUX_PROCESS_PATH_CAPACITY - length, &id, 1);
    for (size_t index = 0; suffix[index] != '\0'; index++)
    {
        path[length] = suffix[index];
        length++;
    }
    path[length] = '\0';
}

/* Describes the process `id` from what the kernel writes about it. Returns
 * false when the process has ended, and is to be left out. A process whose
 * file the kernel will not let this one read is described by its id
 * alone. */
static bool tb_linux_describe_process(uint64_t id, uint64_t ticks_per_second, uint64_t page_bytes,
                                      tb_system_process *process)
{
    const tb_system_process none = {0};
    char path[TB_LINUX_PROCESS_PATH_CAPACITY] = {0};
    char text[TB_LINUX_PROCESS_STAT_CAPACITY] = {0};
    tb_linux_process_stat fields = {0};
    size_t length = 0;
    int error = 0;

    *process = none;
    process->id = id;
    tb_linux_write_stat_path(id, path);
    if (tb_linux_read_start(path, text, sizeof(text), &length, &error) != TB_SYSTEM_OK)
    {
        /* Its directory went, or its file would not be read to the end:
         * the process ended. Anything else is the kernel refusing. */
        return error != ENOENT && error != ESRCH;
    }
    /* coverage-off: the kernel writes the line whole */
    if (!tb_linux_proc_parse_process_stat(text, length, &fields))
    {
        return true;
    }
    /* coverage-on */
    process->parent_id = fields.parent_id;
    process->resident_bytes = tb_native_system_scale(fields.resident_pages, page_bytes, 1);
    process->user_nanoseconds = tb_linux_ticks_to_nanoseconds(fields.user_ticks, ticks_per_second);
    process->system_nanoseconds =
        tb_linux_ticks_to_nanoseconds(fields.system_ticks, ticks_per_second);
    process->known = (uint32_t)TB_SYSTEM_PROCESS_PARENT | (uint32_t)TB_SYSTEM_PROCESS_MEMORY |
                     (uint32_t)TB_SYSTEM_PROCESS_TIMES;
    /* A process may have given itself no name at all. */
    if (tb_native_system_copy_text(process->name, sizeof(process->name), fields.name,
                                   fields.name_length) > 0)
    {
        process->known |= (uint32_t)TB_SYSTEM_PROCESS_NAME;
    }
    return true;
}

tb_system_result tb_system_list_processes(tb_system_process *processes, size_t capacity,
                                          size_t *count)
{
    const uint64_t ticks_per_second = tb_linux_ticks_per_second();
    const uint64_t page_bytes = tb_linux_page_bytes();
    uint64_t *ids = NULL;
    size_t id_count = 0;
    size_t listed = 0;
    tb_system_result result = TB_SYSTEM_OK;

    TB_ASSERT(processes != NULL || capacity == 0);
    TB_ASSERT(count != NULL);
    result = tb_linux_read_process_ids(&ids, &id_count);
    /* coverage-off: as tb_linux_read_process_ids() */
    if (result != TB_SYSTEM_OK)
    {
        return result;
    }
    /* coverage-on */
    if (id_count > capacity)
    {
        free(ids);
        *count = id_count;
        return TB_SYSTEM_BUFFER_TOO_SMALL;
    }
    for (size_t index = 0; index < id_count; index++)
    {
        if (tb_linux_describe_process(ids[index], ticks_per_second, page_bytes, &processes[listed]))
        {
            listed++;
        }
    }
    free(ids);
    *count = listed;
    return TB_SYSTEM_OK;
}

/* ---------------------------------------------------------------------------
 * The operating system.
 * ------------------------------------------------------------------------- */

/* The distribution's name for people, from the file that says it, which is
 * at the first of two places; left empty where neither is there. */
static void tb_linux_read_distribution(char *distribution, size_t capacity)
{
    static const char *const paths[] = {"/etc/os-release", "/usr/lib/os-release"};
    char text[TB_LINUX_TEXT_CAPACITY] = {0};

    distribution[0] = '\0';
    for (size_t index = 0; index < sizeof(paths) / sizeof(paths[0]); index++)
    {
        size_t length = 0;
        int error = 0;

        if (tb_linux_read_start(paths[index], text, sizeof(text), &length, &error) != TB_SYSTEM_OK)
        {
            continue;
        }
        if (tb_linux_proc_find_os_release(text, length, "PRETTY_NAME", distribution, capacity) ||
            tb_linux_proc_find_os_release(text, length, "NAME", distribution, capacity))
        {
            return;
        }
    }
}

tb_system_result tb_system_get_os(tb_system_os *os)
{
    static const char name[] = "Linux";
    tb_system_os found = TB_ZERO;
    struct utsname names = TB_ZERO;
    uint32_t numbers[TB_NATIVE_SYSTEM_VERSION_NUMBERS] = {0};
    size_t release_length = 0;

    TB_ASSERT(os != NULL);
    (void)tb_native_system_copy_text(found.name, sizeof(found.name), name, sizeof(name) - 1);
    /* The kernel's release, as "6.8.0-45-generic". */
    if (uname(&names) == 0)
    {
        while (release_length < sizeof(names.release) && names.release[release_length] != '\0')
        {
            release_length++;
        }
        (void)tb_native_system_copy_text(found.version, sizeof(found.version), names.release,
                                         release_length);
        tb_native_system_parse_version(found.version, numbers);
    }
    found.major = numbers[0];
    found.minor = numbers[1];
    found.patch = numbers[2];
    tb_linux_read_distribution(found.distribution, sizeof(found.distribution));
    *os = found;
    return TB_SYSTEM_OK;
}

/* ---------------------------------------------------------------------------
 * Uptime.
 * ------------------------------------------------------------------------- */

tb_system_result tb_system_get_uptime(uint64_t *nanoseconds)
{
    uint64_t uptime = 0;
    tb_system_result result = TB_SYSTEM_OK;

    TB_ASSERT(nanoseconds != NULL);
    result = tb_linux_read_uptime(&uptime);
    /* coverage-off: as tb_linux_read_uptime() */
    if (result != TB_SYSTEM_OK)
    {
        return result;
    }
    /* coverage-on */
    *nanoseconds = uptime;
    return TB_SYSTEM_OK;
}
