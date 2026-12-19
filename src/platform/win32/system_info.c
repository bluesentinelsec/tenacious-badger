#include "badger/system.h"

#include "badger/assert.h"
#include "badger/library.h"

#include "../shared/system_text.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

/* K32GetProcessMemoryInfo is kernel32's own export of the function, which
 * version 2 of the header declares; version 1 names the one in psapi.dll. */
#define PSAPI_VERSION 2
#include <psapi.h>

#include <tlhelp32.h>

/* Windows counts times in units of 100 nanoseconds. */
#define TB_WIN32_NANOSECONDS_PER_TICK UINT64_C(100)

#define TB_WIN32_NANOSECONDS_PER_MILLISECOND UINT64_C(1000000)

/* A processor group holds at most 64 logical processors. */
#define TB_WIN32_GROUP_PROCESSORS_MAX 64

/* Room for a process's file name as UTF-8: Windows keeps at most MAX_PATH
 * UTF-16 units of it, and one unit is at most three bytes of UTF-8. */
#define TB_WIN32_PROCESS_NAME_BYTES (MAX_PATH * 3 + 1)

/* ---------------------------------------------------------------------------
 * Units.
 * ------------------------------------------------------------------------- */

static uint64_t tb_win32_filetime_ticks(const FILETIME *value)
{
    return ((uint64_t)value->dwHighDateTime << 32) | (uint64_t)value->dwLowDateTime;
}

static uint64_t tb_win32_ticks_to_nanoseconds(uint64_t ticks)
{
    return tb_native_system_scale(ticks, TB_WIN32_NANOSECONDS_PER_TICK, 1);
}

static uint64_t tb_win32_filetime_nanoseconds(const FILETIME *value)
{
    return tb_win32_ticks_to_nanoseconds(tb_win32_filetime_ticks(value));
}

/* Why a call failed, from the system's last error. */
/* coverage-off: needs a call that the system refuses a process about itself or its machine */
static tb_system_result tb_win32_system_last_result(void)
{
    switch (GetLastError())
    {
    case ERROR_ACCESS_DENIED:
        return TB_SYSTEM_ACCESS;
    case ERROR_NOT_ENOUGH_MEMORY:
    case ERROR_OUTOFMEMORY:
    case ERROR_NO_SYSTEM_RESOURCES:
    case ERROR_TOO_MANY_OPEN_FILES:
        return TB_SYSTEM_NO_MEMORY;
    default:
        return TB_SYSTEM_OS_ERROR;
    }
}
/* coverage-on */

/* ---------------------------------------------------------------------------
 * ntdll.dll: what kernel32.dll does not offer. It is loaded through the
 * engine's interface, as every library but the base system's is, and a
 * system that lacks one of its functions goes without what the function
 * says.
 * ------------------------------------------------------------------------- */

/* NtQuerySystemInformation's class for the times of each processor. */
#define TB_WIN32_PROCESSOR_PERFORMANCE_CLASS 8

/* What that class gives for one processor, in units of 100 nanoseconds.
 * The kernel's time includes the idle time, and the last two are parts of
 * the kernel's time. */
typedef struct tb_win32_processor_performance
{
    LARGE_INTEGER idle_time;
    LARGE_INTEGER kernel_time;
    LARGE_INTEGER user_time;
    LARGE_INTEGER dpc_time;
    LARGE_INTEGER interrupt_time;
    ULONG interrupt_count;
} tb_win32_processor_performance;

TB_STATIC_ASSERT(sizeof(tb_win32_processor_performance) == 48,
                 "the record is laid out as the system writes it");

typedef LONG(NTAPI *tb_win32_query_system)(ULONG information_class, void *information, ULONG size,
                                           ULONG *returned);
typedef LONG(NTAPI *tb_win32_query_system_ex)(ULONG information_class, void *input,
                                              ULONG input_size, void *information, ULONG size,
                                              ULONG *returned);
typedef LONG(NTAPI *tb_win32_get_version)(RTL_OSVERSIONINFOW *version);

typedef struct tb_win32_ntdll
{
    tb_library *library;
    tb_win32_query_system query_system;       /* NULL where the system lacks it. */
    tb_win32_query_system_ex query_system_ex; /* NULL where the system lacks it. */
    tb_win32_get_version get_version;         /* NULL where the system lacks it. */
} tb_win32_ntdll;

/* Opens ntdll.dll and finds its functions, each of which may be missing.
 * False when the library itself cannot be had. The caller closes it. */
static bool tb_win32_ntdll_open(tb_win32_ntdll *ntdll)
{
    tb_library_function functions[3] = {0};
    const tb_library_binding bindings[3] = {
        {.name = "NtQuerySystemInformation", .function = &functions[0], .required = false},
        {.name = "NtQuerySystemInformationEx", .function = &functions[1], .required = false},
        {.name = "RtlGetVersion", .function = &functions[2], .required = false},
    };

    ntdll->library = NULL;
    ntdll->query_system = NULL;
    ntdll->query_system_ex = NULL;
    ntdll->get_version = NULL;
    /* coverage-off: every Windows process has ntdll.dll */
    if (tb_library_open("ntdll.dll", TB_LIBRARY_SEARCH_SYSTEM, &ntdll->library, NULL) !=
        TB_LIBRARY_OK)
    {
        return false;
    }
    /* coverage-on */
    (void)tb_library_bind(ntdll->library, bindings, 3, NULL);
    ntdll->query_system = (tb_win32_query_system)functions[0];
    ntdll->query_system_ex = (tb_win32_query_system_ex)functions[1];
    ntdll->get_version = (tb_win32_get_version)functions[2];
    return true;
}

static void tb_win32_ntdll_close(tb_win32_ntdll *ntdll)
{
    tb_library_close(ntdll->library);
    ntdll->library = NULL;
}

/* ---------------------------------------------------------------------------
 * Processors.
 * ------------------------------------------------------------------------- */

tb_system_result tb_system_get_processor_times(tb_system_processor_times *times)
{
    FILETIME idle = {0};
    FILETIME kernel = {0};
    FILETIME user = {0};
    uint64_t idle_ticks = 0;
    uint64_t kernel_ticks = 0;

    TB_ASSERT(times != NULL);
    /* coverage-off: the call has no way to fail with three places to write to */
    if (!GetSystemTimes(&idle, &kernel, &user))
    {
        return tb_win32_system_last_result();
    }
    /* coverage-on */
    idle_ticks = tb_win32_filetime_ticks(&idle);
    kernel_ticks = tb_win32_filetime_ticks(&kernel);
    /* Windows counts the idle time as the kernel's. The two are read at
     * moments that differ by a little, so one can be ahead of the other. */
    if (kernel_ticks < idle_ticks)
    {
        kernel_ticks = idle_ticks;
    }
    times->user_nanoseconds = tb_win32_filetime_nanoseconds(&user);
    times->system_nanoseconds = tb_win32_ticks_to_nanoseconds(kernel_ticks - idle_ticks);
    times->idle_nanoseconds = tb_win32_ticks_to_nanoseconds(idle_ticks);
    return TB_SYSTEM_OK;
}

static uint64_t tb_win32_large_ticks(LARGE_INTEGER value)
{
    if (value.QuadPart < 0)
    {
        return 0;
    }
    return (uint64_t)value.QuadPart;
}

/* Reads the times of the processors of `group` into `records`, of
 * TB_WIN32_GROUP_PROCESSORS_MAX entries, and says how many there are.
 * False where the system does not say. */
static bool tb_win32_read_group_times(const tb_win32_ntdll *ntdll, USHORT group, size_t group_count,
                                      tb_win32_processor_performance *records, size_t *record_count)
{
    const ULONG size = (ULONG)(TB_WIN32_GROUP_PROCESSORS_MAX * sizeof(*records));
    ULONG returned = 0;
    LONG status = -1;

    if (ntdll->query_system_ex != NULL)
    {
        status = ntdll->query_system_ex(TB_WIN32_PROCESSOR_PERFORMANCE_CLASS, &group,
                                        (ULONG)sizeof(group), records, size, &returned);
    }
    /* coverage-off: needs a system without the newer function, as Wine may be */
    if (status < 0 && group_count == 1 && ntdll->query_system != NULL)
    {
        /* The older function says it for the group of the calling thread,
         * which is the only group there is. */
        returned = 0;
        status =
            ntdll->query_system(TB_WIN32_PROCESSOR_PERFORMANCE_CLASS, records, size, &returned);
    }
    if (status < 0)
    {
        return false;
    }
    /* coverage-on */
    *record_count = (size_t)returned / sizeof(*records);
    return true;
}

tb_system_result tb_system_list_processor_times(tb_system_processor_times *times, size_t capacity,
                                                size_t *count)
{
    tb_win32_processor_performance records[TB_WIN32_GROUP_PROCESSORS_MAX] = {0};
    const WORD group_count = GetActiveProcessorGroupCount();
    tb_win32_ntdll ntdll = {0};
    size_t processor_count = 0;
    size_t listed = 0;
    tb_system_result result = TB_SYSTEM_OK;

    TB_ASSERT(times != NULL || capacity == 0);
    TB_ASSERT(count != NULL);
    /* coverage-off: every Windows process has ntdll.dll */
    if (!tb_win32_ntdll_open(&ntdll))
    {
        return TB_SYSTEM_UNAVAILABLE;
    }
    /* coverage-on */
    /* Every group is read once to count its processors, before anything is
     * written or said: a system that will not say gives the same answer
     * whatever room the caller has, and an array that is too small is left
     * alone. */
    for (WORD group = 0; group < group_count; group++)
    {
        size_t record_count = 0;

        /* coverage-off: needs a system that will not say */
        if (!tb_win32_read_group_times(&ntdll, group, group_count, records, &record_count))
        {
            result = TB_SYSTEM_UNAVAILABLE;
            goto cleanup;
        }
        /* coverage-on */
        processor_count += record_count;
    }
    if (processor_count > capacity)
    {
        *count = processor_count;
        result = TB_SYSTEM_BUFFER_TOO_SMALL;
        goto cleanup;
    }
    for (WORD group = 0; group < group_count; group++)
    {
        size_t record_count = 0;

        /* coverage-off: needs a system that stops saying, or a processor added, during the call */
        if (!tb_win32_read_group_times(&ntdll, group, group_count, records, &record_count))
        {
            result = TB_SYSTEM_UNAVAILABLE;
            goto cleanup;
        }
        if (record_count > capacity - listed)
        {
            record_count = capacity - listed;
        }
        /* coverage-on */
        for (size_t index = 0; index < record_count; index++)
        {
            const uint64_t idle_ticks = tb_win32_large_ticks(records[index].idle_time);
            uint64_t kernel_ticks = tb_win32_large_ticks(records[index].kernel_time);

            /* As tb_system_get_processor_times(): the kernel's time
             * includes the idle time. */
            if (kernel_ticks < idle_ticks)
            {
                kernel_ticks = idle_ticks;
            }
            times[listed].user_nanoseconds =
                tb_win32_ticks_to_nanoseconds(tb_win32_large_ticks(records[index].user_time));
            times[listed].system_nanoseconds =
                tb_win32_ticks_to_nanoseconds(kernel_ticks - idle_ticks);
            times[listed].idle_nanoseconds = tb_win32_ticks_to_nanoseconds(idle_ticks);
            listed++;
        }
    }
    *count = listed;
cleanup:
    tb_win32_ntdll_close(&ntdll);
    return result;
}

/* ---------------------------------------------------------------------------
 * Memory.
 * ------------------------------------------------------------------------- */

tb_system_result tb_system_get_memory(tb_system_memory *memory)
{
    MEMORYSTATUSEX status = {0};

    TB_ASSERT(memory != NULL);
    status.dwLength = (DWORD)sizeof(status);
    /* coverage-off: the call has no way to fail with a record of the right size */
    if (!GlobalMemoryStatusEx(&status))
    {
        return tb_win32_system_last_result();
    }
    /* coverage-on */
    memory->total_bytes = (uint64_t)status.ullTotalPhys;
    memory->available_bytes = (uint64_t)status.ullAvailPhys;
    if (memory->available_bytes > memory->total_bytes)
    {
        memory->available_bytes = memory->total_bytes;
    }
    return TB_SYSTEM_OK;
}

/* ---------------------------------------------------------------------------
 * This process.
 * ------------------------------------------------------------------------- */

tb_system_result tb_system_get_process_usage(tb_system_process_usage *usage)
{
    const HANDLE process = GetCurrentProcess();
    PROCESS_MEMORY_COUNTERS memory = {0};
    FILETIME created = {0};
    FILETIME exited = {0};
    FILETIME kernel = {0};
    FILETIME user = {0};
    FILETIME now = {0};
    uint64_t created_ticks = 0;
    uint64_t now_ticks = 0;
    uint64_t running_ticks = 0;

    TB_ASSERT(usage != NULL);
    /* coverage-off: neither call has a way to fail for the calling process */
    if (!K32GetProcessMemoryInfo(process, &memory, (DWORD)sizeof(memory)))
    {
        return tb_win32_system_last_result();
    }
    if (!GetProcessTimes(process, &created, &exited, &kernel, &user))
    {
        return tb_win32_system_last_result();
    }
    /* coverage-on */
    /* Both are times of day, so a clock that was set back in between leaves
     * no time at all. */
    GetSystemTimeAsFileTime(&now);
    created_ticks = tb_win32_filetime_ticks(&created);
    now_ticks = tb_win32_filetime_ticks(&now);
    if (now_ticks > created_ticks)
    {
        running_ticks = now_ticks - created_ticks;
    }

    usage->id = (uint64_t)GetCurrentProcessId();
    usage->resident_bytes = (uint64_t)memory.WorkingSetSize;
    usage->peak_resident_bytes = (uint64_t)memory.PeakWorkingSetSize;
    if (usage->peak_resident_bytes < usage->resident_bytes)
    {
        usage->peak_resident_bytes = usage->resident_bytes;
    }
    usage->user_nanoseconds = tb_win32_filetime_nanoseconds(&user);
    usage->system_nanoseconds = tb_win32_filetime_nanoseconds(&kernel);
    usage->running_nanoseconds = tb_win32_ticks_to_nanoseconds(running_ticks);
    return TB_SYSTEM_OK;
}

/* ---------------------------------------------------------------------------
 * The processes.
 * ------------------------------------------------------------------------- */

/* Counts the processes of a snapshot. */
static size_t tb_win32_count_processes(HANDLE snapshot)
{
    PROCESSENTRY32W entry = {0};
    size_t count = 0;
    BOOL has_entry = FALSE;

    entry.dwSize = (DWORD)sizeof(entry);
    has_entry = Process32FirstW(snapshot, &entry);
    while (has_entry)
    {
        count++;
        has_entry = Process32NextW(snapshot, &entry);
    }
    return count;
}

/* Fits a process's file name, which is UTF-16, into an entry's name. */
static void tb_win32_copy_process_name(const WCHAR *wide, tb_system_process *process)
{
    char name[TB_WIN32_PROCESS_NAME_BYTES] = {0};
    /* A unit that is half of a pair, which a file name may hold, is
     * converted to the replacement character. */
    const int length =
        WideCharToMultiByte(CP_UTF8, 0, wide, -1, name, (int)sizeof(name) - 1, NULL, NULL);

    /* coverage-off: a name of MAX_PATH units fits the buffer */
    if (length <= 0)
    {
        return;
    }
    /* coverage-on */
    if (tb_native_system_copy_text(process->name, sizeof(process->name), name, (size_t)length) > 0)
    {
        process->known |= (uint32_t)TB_SYSTEM_PROCESS_NAME;
    }
}

/* Adds what Windows tells any process about another: its memory and its
 * times. It refuses them for the processes it protects, which stay without
 * them. */
static void tb_win32_read_process_details(tb_system_process *process)
{
    const HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)process->id);
    PROCESS_MEMORY_COUNTERS memory = {0};
    FILETIME created = {0};
    FILETIME exited = {0};
    FILETIME kernel = {0};
    FILETIME user = {0};

    if (handle == NULL)
    {
        return;
    }
    if (K32GetProcessMemoryInfo(handle, &memory, (DWORD)sizeof(memory)))
    {
        process->resident_bytes = (uint64_t)memory.WorkingSetSize;
        process->known |= (uint32_t)TB_SYSTEM_PROCESS_MEMORY;
    }
    if (GetProcessTimes(handle, &created, &exited, &kernel, &user))
    {
        process->user_nanoseconds = tb_win32_filetime_nanoseconds(&user);
        process->system_nanoseconds = tb_win32_filetime_nanoseconds(&kernel);
        process->known |= (uint32_t)TB_SYSTEM_PROCESS_TIMES;
    }
    (void)CloseHandle(handle);
}

tb_system_result tb_system_list_processes(tb_system_process *processes, size_t capacity,
                                          size_t *count)
{
    HANDLE snapshot = INVALID_HANDLE_VALUE;
    PROCESSENTRY32W entry = {0};
    size_t process_count = 0;
    size_t listed = 0;
    BOOL has_entry = FALSE;

    TB_ASSERT(processes != NULL || capacity == 0);
    TB_ASSERT(count != NULL);
    /* The snapshot is the processes of one moment, so they are counted and
     * then listed from the same reading. */
    snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    /* coverage-off: needs a system that refuses the snapshot, or has no memory for it */
    if (snapshot == INVALID_HANDLE_VALUE)
    {
        return tb_win32_system_last_result();
    }
    /* coverage-on */
    process_count = tb_win32_count_processes(snapshot);
    if (process_count > capacity)
    {
        (void)CloseHandle(snapshot);
        *count = process_count;
        return TB_SYSTEM_BUFFER_TOO_SMALL;
    }
    entry.dwSize = (DWORD)sizeof(entry);
    has_entry = Process32FirstW(snapshot, &entry);
    while (has_entry && listed < capacity)
    {
        const tb_system_process none = {0};
        tb_system_process *const process = &processes[listed];

        *process = none;
        process->id = (uint64_t)entry.th32ProcessID;
        process->parent_id = (uint64_t)entry.th32ParentProcessID;
        process->known = (uint32_t)TB_SYSTEM_PROCESS_PARENT;
        tb_win32_copy_process_name(entry.szExeFile, process);
        tb_win32_read_process_details(process);
        listed++;
        has_entry = Process32NextW(snapshot, &entry);
    }
    (void)CloseHandle(snapshot);
    *count = listed;
    return TB_SYSTEM_OK;
}

/* ---------------------------------------------------------------------------
 * The operating system.
 * ------------------------------------------------------------------------- */

tb_system_result tb_system_get_os(tb_system_os *os)
{
    static const char name[] = "Windows";
    tb_system_os found = {0};
    tb_win32_ntdll ntdll = {0};
    RTL_OSVERSIONINFOW version = {0};

    TB_ASSERT(os != NULL);
    (void)tb_native_system_copy_text(found.name, sizeof(found.name), name, sizeof(name) - 1);
    /* The kernel's own account of its version. The functions of kernel32.dll
     * that give a version answer by the program's manifest: to a program
     * that does not declare the Windows it was written for, they say
     * Windows 8. Where the kernel's function cannot be had, no version is
     * given rather than that one. */
    version.dwOSVersionInfoSize = (DWORD)sizeof(version);
    /* coverage-off: every Windows process has ntdll.dll, and it has the function */
    if (!tb_win32_ntdll_open(&ntdll))
    {
        *os = found;
        return TB_SYSTEM_OK;
    }
    /* coverage-on */
    if (ntdll.get_version != NULL && ntdll.get_version(&version) >= 0)
    {
        const uint64_t numbers[TB_NATIVE_SYSTEM_VERSION_NUMBERS] = {
            (uint64_t)version.dwMajorVersion, (uint64_t)version.dwMinorVersion,
            (uint64_t)version.dwBuildNumber};

        found.major = (uint32_t)version.dwMajorVersion;
        found.minor = (uint32_t)version.dwMinorVersion;
        found.patch = (uint32_t)version.dwBuildNumber;
        (void)tb_native_system_format_numbers(found.version, sizeof(found.version), numbers,
                                              TB_NATIVE_SYSTEM_VERSION_NUMBERS);
    }
    tb_win32_ntdll_close(&ntdll);
    *os = found;
    return TB_SYSTEM_OK;
}

/* ---------------------------------------------------------------------------
 * Uptime.
 * ------------------------------------------------------------------------- */

tb_system_result tb_system_get_uptime(uint64_t *nanoseconds)
{
    TB_ASSERT(nanoseconds != NULL);
    /* Milliseconds since the system started, the time it slept included. */
    *nanoseconds =
        tb_native_system_scale((uint64_t)GetTickCount64(), TB_WIN32_NANOSECONDS_PER_MILLISECOND, 1);
    return TB_SYSTEM_OK;
}
