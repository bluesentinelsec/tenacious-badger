/* Windows itself, without the engine: what the process has cost, and the
 * calls the engine's platform interfaces wrap, each doing the work of one
 * benchmark case. Every call here is the one the adapter in
 * src/platform/win32 makes, with the same arguments, so that the difference
 * between a case and its rival is the interface and nothing else. */
#include "native.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

/* GetProcessMemoryInfo is in kernel32 under this name since Windows 7, so
 * that nothing but the base system is linked. */
#define PSAPI_VERSION 2
#include <psapi.h>

/* A FILETIME counts intervals of 100 nanoseconds. */
#define NATIVE_NANOSECONDS_PER_FILETIME UINT64_C(100)

/* The longest path Windows takes, in UTF-16 units. */
#define NATIVE_PATH_CAPACITY 32768

uint64_t tb_bench_native_peak_memory(void)
{
    PROCESS_MEMORY_COUNTERS counters = {0};

    counters.cb = sizeof(counters);
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
    {
        return 0;
    }
    return (uint64_t)counters.PeakWorkingSetSize;
}

static uint64_t native_filetime(FILETIME time)
{
    ULARGE_INTEGER whole = {0};

    whole.LowPart = time.dwLowDateTime;
    whole.HighPart = time.dwHighDateTime;
    return whole.QuadPart * NATIVE_NANOSECONDS_PER_FILETIME;
}

uint64_t tb_bench_native_processor_nanoseconds(void)
{
    FILETIME created = {0};
    FILETIME exited = {0};
    FILETIME kernel = {0};
    FILETIME user = {0};

    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user))
    {
        return 0;
    }
    return native_filetime(kernel) + native_filetime(user);
}

/* A UTF-8 path as the wide functions take it. Returns false when it does
 * not fit or is not UTF-8. */
static bool native_wide_path(const char *path, WCHAR *wide, int capacity)
{
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, capacity) > 0;
}

uint64_t tb_bench_native_disk_free(const char *directory)
{
    WCHAR wide[NATIVE_PATH_CAPACITY] = {0};
    ULARGE_INTEGER available = {0};

    if (!native_wide_path(directory, wide, NATIVE_PATH_CAPACITY) ||
        !GetDiskFreeSpaceExW(wide, &available, NULL, NULL))
    {
        return UINT64_MAX;
    }
    return available.QuadPart;
}

/* The lock and what it guards are in memory together, as the engine's case
 * has them, so that neither loop keeps its count in a register. */
typedef struct native_guarded
{
    SRWLOCK lock;
    uint64_t count;
} native_guarded;

static uint64_t native_lock_mutex(size_t count)
{
    static native_guarded guarded = {SRWLOCK_INIT, 0};

    guarded.count = 0;
    for (size_t round = 0; round < count; round++)
    {
        AcquireSRWLockExclusive(&guarded.lock);
        guarded.count++;
        ReleaseSRWLockExclusive(&guarded.lock);
    }
    return guarded.count;
}

static uint64_t native_read_clock(size_t count)
{
    uint64_t sum = 0;

    for (size_t index = 0; index < count; index++)
    {
        LARGE_INTEGER counter = {0};

        (void)QueryPerformanceCounter(&counter);
        sum += (uint64_t)counter.QuadPart;
    }
    return sum;
}

static DWORD WINAPI native_thread_entry(LPVOID argument)
{
    (void)argument;
    return 0;
}

static uint64_t native_run_threads(size_t count)
{
    uint64_t started = 0;

    for (size_t index = 0; index < count; index++)
    {
        const HANDLE thread = CreateThread(NULL, 0, native_thread_entry, NULL, 0, NULL);

        if (thread == NULL)
        {
            continue;
        }
        (void)WaitForSingleObject(thread, INFINITE);
        (void)CloseHandle(thread);
        started++;
    }
    return started;
}

/* A file opened as tb_file_open() opens one. */
static HANDLE native_open(const char *path, DWORD access, DWORD creation)
{
    WCHAR wide[NATIVE_PATH_CAPACITY] = {0};

    if (!native_wide_path(path, wide, NATIVE_PATH_CAPACITY))
    {
        return INVALID_HANDLE_VALUE;
    }
    return CreateFileW(wide, access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       creation, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_BACKUP_SEMANTICS, NULL);
}

static uint64_t native_write_file(const char *path, const unsigned char *block, size_t block_size,
                                  size_t blocks)
{
    const HANDLE file = native_open(path, GENERIC_WRITE, CREATE_ALWAYS);
    uint64_t total = 0;

    if (file == INVALID_HANDLE_VALUE)
    {
        return 0;
    }
    for (size_t index = 0; index < blocks; index++)
    {
        DWORD written = 0;

        if (!WriteFile(file, block, (DWORD)block_size, &written, NULL))
        {
            break;
        }
        total += written;
    }
    (void)CloseHandle(file);
    return total;
}

static uint64_t native_read_file(const char *path, unsigned char *block, size_t block_size)
{
    const HANDLE file = native_open(path, GENERIC_READ, OPEN_EXISTING);
    uint64_t total = 0;

    if (file == INVALID_HANDLE_VALUE)
    {
        return 0;
    }
    for (;;)
    {
        DWORD read = 0;

        if (!ReadFile(file, block, (DWORD)block_size, &read, NULL) || read == 0)
        {
            break;
        }
        total += read;
    }
    (void)CloseHandle(file);
    return total;
}

static uint64_t native_commit_memory(size_t count, size_t size)
{
    uint64_t sum = 0;

    for (size_t index = 0; index < count; index++)
    {
        void *const address = VirtualAlloc(NULL, size, MEM_RESERVE, PAGE_NOACCESS);

        if (address == NULL)
        {
            continue;
        }
        (void)VirtualAlloc(address, size, MEM_COMMIT, PAGE_READWRITE);
        sum += (uintptr_t)address >> 16;
        (void)VirtualFree(address, 0, MEM_RELEASE);
    }
    return sum;
}

const tb_bench_native_table *tb_bench_native_get(void)
{
    static const tb_bench_native_table native = {
        .platform = "win32",
        .mutex_name = "SRWLOCK",
        .lock_mutex = native_lock_mutex,
        .clock_name = "QueryPerformanceCounter",
        .read_clock = native_read_clock,
        .thread_name = "CreateThread",
        .run_threads = native_run_threads,
        .file_name = "WriteFile and ReadFile",
        .write_file = native_write_file,
        .read_file = native_read_file,
        .memory_name = "VirtualAlloc",
        .commit_memory = native_commit_memory,
    };

    return &native;
}
