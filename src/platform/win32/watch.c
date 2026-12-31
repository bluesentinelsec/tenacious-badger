/* Directory watching on Windows: ReadDirectoryChangesW with overlapped I/O.
 *
 * A read is always outstanding on the directory's handle. The system fills
 * the watch's buffer with records of what changed and signals an event; the
 * caller's thread waits on that event for as long as it was told to, turns
 * the records into events, and starts the next read. Between two reads the
 * system keeps what happens in a buffer of its own, of the same size, and
 * when that is too small it says so: the read completes with no records, or
 * with ERROR_NOTIFY_ENUM_DIR, which is an overflow.
 *
 * A rename is two records, the old name and then the new one. They may be
 * the last of one buffer and the first of the next, so the old name is kept
 * until the record after it has been seen. */
#include "../shared/watch.h"

#include "badger/assert.h"
#include "badger/memory.h"

#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <windows.h>

/* What the directory is watched for: names that come and go, and files
 * whose contents or size change. */
#define TB_WIN32_WATCH_FILTER                                                                      \
    (FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE |  \
     FILE_NOTIFY_CHANGE_SIZE)

/* The smallest buffer that holds one record with the longest name. */
#define TB_WIN32_WATCH_BUFFER_MIN ((size_t)4096)

/* Bytes of UTF-8 that one UTF-16 unit can become. */
#define TB_WIN32_WATCH_BYTES_PER_UNIT ((size_t)3)

/* The prefixes of a path that the system takes as it is, of any length. */
#define TB_WIN32_WATCH_VERBATIM L"\\\\?\\"
#define TB_WIN32_WATCH_VERBATIM_UNC L"\\\\?\\UNC\\"
#define TB_WIN32_WATCH_VERBATIM_LENGTH ((size_t)4)
#define TB_WIN32_WATCH_VERBATIM_UNC_LENGTH ((size_t)8)

typedef struct tb_win32_watch
{
    HANDLE directory;
    /* Signalled when the outstanding read has completed. */
    HANDLE signal;
    OVERLAPPED overlapped;
    void *buffer;
    DWORD buffer_size;
    /* The watched directory, absolute and verbatim, with no separator at its
     * end unless it is a drive's root. */
    WCHAR *root;
    size_t root_length;
    /* The full path of one changed item, to ask the system what it is. */
    WCHAR *item;
    size_t item_capacity;
    /* The name of the record being read, in UTF-8. */
    char *name;
    size_t name_capacity;
    /* The old name of a rename whose new name has not been read yet. */
    char *old_name;
    size_t old_name_length;
    size_t old_name_capacity;
    bool has_old_name;
    bool is_recursive;
    bool is_reading;
} tb_win32_watch;

static tb_watch_result tb_win32_watch_failure(DWORD error)
{
    switch (error)
    {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
    case ERROR_INVALID_DRIVE:
    case ERROR_BAD_NETPATH:
    case ERROR_BAD_NET_NAME:
        return TB_WATCH_NOT_FOUND;
    case ERROR_DIRECTORY:
        return TB_WATCH_NOT_DIRECTORY;
    case ERROR_ACCESS_DENIED:
    case ERROR_SHARING_VIOLATION:
        return TB_WATCH_ACCESS;
    case ERROR_INVALID_NAME:
    case ERROR_NO_UNICODE_TRANSLATION:
        return TB_WATCH_INVALID;
    case ERROR_NOT_ENOUGH_MEMORY:
    case ERROR_OUTOFMEMORY:
    case ERROR_TOO_MANY_OPEN_FILES:
    case ERROR_NO_SYSTEM_RESOURCES:
        return TB_WATCH_NO_MEMORY;
    default:
        return TB_WATCH_OS_ERROR;
    }
}

/* Why a read on a directory that was open failed. The system refuses
 * access to a directory that has been removed while a handle was open. */
static tb_watch_result tb_win32_watch_read_failure(DWORD error)
{
    if (error == ERROR_ACCESS_DENIED || error == ERROR_FILE_NOT_FOUND ||
        error == ERROR_PATH_NOT_FOUND || error == ERROR_INVALID_HANDLE ||
        error == ERROR_DELETE_PENDING)
    {
        return TB_WATCH_NOT_FOUND;
    }
    return TB_WATCH_OS_ERROR;
}

/* The directory as the system takes it: UTF-16, absolute, and verbatim, so
 * that its length is not limited. On success the caller owns `*root`. */
static tb_watch_result tb_win32_watch_root(tb_path_view directory, WCHAR **root, size_t *length)
{
    tb_watch_result result = TB_WATCH_OK;
    WCHAR *given = NULL;
    WCHAR *absolute = NULL;
    WCHAR *verbatim = NULL;
    const WCHAR *rest = NULL;
    const WCHAR *prefix = TB_WIN32_WATCH_VERBATIM;
    size_t prefix_length = TB_WIN32_WATCH_VERBATIM_LENGTH;
    size_t rest_length = 0;
    int units = 0;
    DWORD needed = 0;
    DWORD written = 0;

    *root = NULL;
    *length = 0;
    if (directory.length > (size_t)INT_MAX)
    {
        return TB_WATCH_INVALID;
    }
    units = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, directory.data,
                                (int)directory.length, NULL, 0);
    if (units <= 0)
    {
        return TB_WATCH_INVALID;
    }
    given = (WCHAR *)tb_calloc((size_t)units + 1, sizeof(WCHAR));
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, directory.data, (int)directory.length,
                            given, units) != units)
    {
        result = TB_WATCH_INVALID;
        goto cleanup;
    }
    for (int index = 0; index < units; index++)
    {
        if (given[index] == L'/')
        {
            given[index] = L'\\';
        }
    }
    needed = GetFullPathNameW(given, 0, NULL, NULL);
    if (needed == 0)
    {
        result = tb_win32_watch_failure(GetLastError());
        goto cleanup;
    }
    absolute = (WCHAR *)tb_calloc((size_t)needed + 1, sizeof(WCHAR));
    written = GetFullPathNameW(given, needed, absolute, NULL);
    if (written == 0 || written >= needed)
    {
        result = TB_WATCH_OS_ERROR;
        goto cleanup;
    }
    /* A path that is verbatim already, or names a device, is kept. A share's
     * path has its own verbatim form. */
    rest = absolute;
    rest_length = written;
    if (written >= 4 && absolute[0] == L'\\' && absolute[1] == L'\\' &&
        (absolute[2] == L'?' || absolute[2] == L'.') && absolute[3] == L'\\')
    {
        prefix_length = 0;
    }
    else if (written >= 2 && absolute[0] == L'\\' && absolute[1] == L'\\')
    {
        prefix = TB_WIN32_WATCH_VERBATIM_UNC;
        prefix_length = TB_WIN32_WATCH_VERBATIM_UNC_LENGTH;
        rest = absolute + 2;
        rest_length = (size_t)written - 2;
    }
    /* A separator at the end is dropped, except a drive's own: "C:\". */
    while (rest_length > 1 && rest[rest_length - 1] == L'\\' && rest[rest_length - 2] != L':')
    {
        rest_length--;
    }
    /* Zeroed, so the copy ends with a NUL. */
    verbatim = (WCHAR *)tb_calloc(prefix_length + rest_length + 1, sizeof(WCHAR));
    for (size_t index = 0; index < prefix_length; index++)
    {
        verbatim[index] = prefix[index];
    }
    for (size_t index = 0; index < rest_length; index++)
    {
        verbatim[prefix_length + index] = rest[index];
    }
    *length = prefix_length + rest_length;
    *root = verbatim;

cleanup:
    tb_free(absolute);
    tb_free(given);
    return result;
}

static void tb_win32_watch_release(tb_win32_watch *watch)
{
    if (watch->signal != NULL)
    {
        (void)CloseHandle(watch->signal);
    }
    if (watch->directory != NULL && watch->directory != INVALID_HANDLE_VALUE)
    {
        (void)CloseHandle(watch->directory);
    }
    tb_free(watch->buffer);
    tb_free(watch->root);
    tb_free(watch->item);
    tb_free(watch->name);
    tb_free(watch->old_name);
    tb_free(watch);
}

/* Starts the read that the watch waits on. */
static tb_watch_result tb_win32_watch_start(tb_win32_watch *watch)
{
    watch->overlapped = TB_LITERAL(OVERLAPPED){0};
    watch->overlapped.hEvent = watch->signal;
    (void)ResetEvent(watch->signal);
    if (!ReadDirectoryChangesW(watch->directory, watch->buffer, watch->buffer_size,
                               watch->is_recursive ? TRUE : FALSE, TB_WIN32_WATCH_FILTER, NULL,
                               &watch->overlapped, NULL))
    {
        return tb_win32_watch_read_failure(GetLastError());
    }
    watch->is_reading = true;
    return TB_WATCH_OK;
}

tb_watch_result tb_watch_native_open(tb_path_view directory, const tb_watch_options *options,
                                     void **native)
{
    tb_win32_watch *const watch = (tb_win32_watch *)tb_calloc(1, sizeof(*watch));
    BY_HANDLE_FILE_INFORMATION information = {0};
    tb_watch_result result = TB_WATCH_OK;
    size_t buffer_size = options->buffer_size;

    *native = NULL;
    result = tb_win32_watch_root(directory, &watch->root, &watch->root_length);
    if (result != TB_WATCH_OK)
    {
        goto failure;
    }
    watch->directory = CreateFileW(
        watch->root, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, NULL);
    if (watch->directory == INVALID_HANDLE_VALUE)
    {
        result = tb_win32_watch_failure(GetLastError());
        goto failure;
    }
    /* The flags that open a directory open a file as well. */
    if (!GetFileInformationByHandle(watch->directory, &information))
    {
        result = tb_win32_watch_failure(GetLastError());
        goto failure;
    }
    if ((information.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
    {
        result = TB_WATCH_NOT_DIRECTORY;
        goto failure;
    }
    watch->signal = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (watch->signal == NULL)
    {
        result = TB_WATCH_NO_MEMORY;
        goto failure;
    }
    if (buffer_size < TB_WIN32_WATCH_BUFFER_MIN)
    {
        buffer_size = TB_WIN32_WATCH_BUFFER_MIN;
    }
    if (buffer_size > (size_t)MAXDWORD)
    {
        buffer_size = (size_t)MAXDWORD;
    }
    /* A multiple of four: the records are aligned to a DWORD. */
    buffer_size &= ~(size_t)3;
    watch->buffer = tb_malloc(buffer_size);
    watch->buffer_size = (DWORD)buffer_size;
    watch->is_recursive = options->recursive;
    /* The system keeps changes for a handle only from its first read on. */
    result = tb_win32_watch_start(watch);
    if (result != TB_WATCH_OK)
    {
        goto failure;
    }
    *native = watch;
    return TB_WATCH_OK;

failure:
    tb_win32_watch_release(watch);
    return result;
}

void tb_watch_native_close(void *native)
{
    tb_win32_watch *const watch = (tb_win32_watch *)native;

    if (watch->is_reading)
    {
        DWORD transferred = 0;

        /* The read ends before its buffer and its OVERLAPPED are released. */
        if (CancelIoEx(watch->directory, &watch->overlapped) || GetLastError() != ERROR_NOT_FOUND)
        {
            (void)GetOverlappedResult(watch->directory, &watch->overlapped, &transferred, TRUE);
        }
    }
    tb_win32_watch_release(watch);
}

/* A record's name as UTF-8 in `watch->name`, with `/` between its parts.
 * Returns its length. A name that is not valid UTF-16 has U+FFFD where the
 * system's conversion puts it. */
static size_t tb_win32_watch_name(tb_win32_watch *watch, const WCHAR *name, size_t units)
{
    const size_t needed = units * TB_WIN32_WATCH_BYTES_PER_UNIT + 1;
    int written = 0;

    if (needed > watch->name_capacity)
    {
        watch->name = (char *)tb_realloc(watch->name, needed);
        watch->name_capacity = needed;
    }
    if (units != 0)
    {
        written = WideCharToMultiByte(CP_UTF8, 0, name, (int)units, watch->name, (int)(needed - 1),
                                      NULL, NULL);
    }
    if (written < 0)
    {
        written = 0;
    }
    for (int index = 0; index < written; index++)
    {
        if (watch->name[index] == '\\')
        {
            watch->name[index] = '/';
        }
    }
    watch->name[written] = '\0';
    return (size_t)written;
}

/* Whether the item a record names is a directory now. One that is gone is
 * not. */
static bool tb_win32_watch_is_directory(tb_win32_watch *watch, const WCHAR *name, size_t units)
{
    const size_t needed = watch->root_length + 1 + units + 1;
    size_t length = watch->root_length;
    DWORD attributes = 0;

    if (needed > watch->item_capacity)
    {
        watch->item = (WCHAR *)tb_realloc_array(watch->item, needed, sizeof(WCHAR));
        watch->item_capacity = needed;
    }
    memcpy(watch->item, watch->root, watch->root_length * sizeof(WCHAR));
    if (length == 0 || watch->item[length - 1] != L'\\')
    {
        watch->item[length] = L'\\';
        length++;
    }
    memcpy(watch->item + length, name, units * sizeof(WCHAR));
    watch->item[length + units] = L'\0';
    attributes = GetFileAttributesW(watch->item);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

static void tb_win32_watch_keep_old_name(tb_win32_watch *watch, size_t length)
{
    if (length + 1 > watch->old_name_capacity)
    {
        watch->old_name = (char *)tb_realloc(watch->old_name, length + 1);
        watch->old_name_capacity = length + 1;
    }
    memcpy(watch->old_name, watch->name, length + 1);
    watch->old_name_length = length;
    watch->has_old_name = true;
}

/* An old name whose new name never came is a name that is gone. */
static void tb_win32_watch_flush_old_name(tb_win32_watch *watch, tb_watch_queue *queue)
{
    if (!watch->has_old_name)
    {
        return;
    }
    tb_watch_queue_push(queue, TB_WATCH_REMOVED, watch->old_name, watch->old_name_length, NULL, 0);
    watch->has_old_name = false;
}

static void tb_win32_watch_take_record(tb_win32_watch *watch, DWORD action, const WCHAR *name,
                                       size_t units, tb_watch_queue *queue)
{
    const size_t length = tb_win32_watch_name(watch, name, units);

    if (action == FILE_ACTION_RENAMED_NEW_NAME && watch->has_old_name)
    {
        tb_watch_queue_push(queue, TB_WATCH_RENAMED, watch->name, length, watch->old_name,
                            watch->old_name_length);
        watch->has_old_name = false;
        return;
    }
    tb_win32_watch_flush_old_name(watch, queue);
    switch (action)
    {
    case FILE_ACTION_ADDED:
    case FILE_ACTION_RENAMED_NEW_NAME:
        tb_watch_queue_push(queue, TB_WATCH_CREATED, watch->name, length, NULL, 0);
        break;
    case FILE_ACTION_REMOVED:
        tb_watch_queue_push(queue, TB_WATCH_REMOVED, watch->name, length, NULL, 0);
        break;
    case FILE_ACTION_MODIFIED:
        /* A directory's time of writing changes with every name that comes
         * or goes inside it, which the event for that name already says. */
        if (!tb_win32_watch_is_directory(watch, name, units))
        {
            tb_watch_queue_push(queue, TB_WATCH_MODIFIED, watch->name, length, NULL, 0);
        }
        break;
    case FILE_ACTION_RENAMED_OLD_NAME:
        tb_win32_watch_keep_old_name(watch, length);
        break;
    default:
        break;
    }
}

/* Turns the records of a completed read into events. */
static void tb_win32_watch_take_records(tb_win32_watch *watch, DWORD transferred,
                                        tb_watch_queue *queue)
{
    const size_t header = offsetof(FILE_NOTIFY_INFORMATION, FileName);
    const BYTE *const bytes = (const BYTE *)watch->buffer;
    size_t offset = 0;

    for (;;)
    {
        FILE_NOTIFY_INFORMATION record = {0};
        const WCHAR *name = NULL;

        if (offset > transferred || transferred - offset < header)
        {
            return;
        }
        /* Copied out: only the start of the record is read, which the
         * structure's own size may pass. */
        memcpy(&record, bytes + offset, header);
        if (record.FileNameLength > transferred - offset - header)
        {
            return;
        }
        /* Aligned as the system wrote it: each record starts on a DWORD,
         * and the name follows three of them. */
        name = (const WCHAR *)(const void *)(bytes + offset + header);
        tb_win32_watch_take_record(watch, record.Action, name,
                                   record.FileNameLength / sizeof(WCHAR), queue);
        if (record.NextEntryOffset == 0)
        {
            return;
        }
        offset += record.NextEntryOffset;
    }
}

/* A wait of the system's, in milliseconds, for one of the interface's, in
 * nanoseconds: rounded up, so that a short wait is not no wait. */
static DWORD tb_win32_watch_milliseconds(uint64_t nanoseconds)
{
    const uint64_t per_millisecond = 1000000;
    uint64_t milliseconds = 0;

    if (nanoseconds == TB_WATCH_WAIT_FOREVER)
    {
        return INFINITE;
    }
    milliseconds = nanoseconds / per_millisecond;
    if (nanoseconds % per_millisecond != 0)
    {
        milliseconds++;
    }
    if (milliseconds >= (uint64_t)INFINITE)
    {
        return INFINITE - 1;
    }
    return (DWORD)milliseconds;
}

tb_watch_result tb_watch_native_receive(void *native, uint64_t nanoseconds, tb_watch_queue *queue)
{
    tb_win32_watch *const watch = (tb_win32_watch *)native;
    DWORD transferred = 0;
    DWORD waited = 0;

    if (!watch->is_reading)
    {
        const tb_watch_result started = tb_win32_watch_start(watch);

        if (started != TB_WATCH_OK)
        {
            return started;
        }
    }
    waited = WaitForSingleObject(watch->signal, tb_win32_watch_milliseconds(nanoseconds));
    if (waited == WAIT_TIMEOUT)
    {
        return TB_WATCH_TIMEOUT;
    }
    if (waited != WAIT_OBJECT_0)
    {
        return TB_WATCH_OS_ERROR;
    }
    watch->is_reading = false;
    if (!GetOverlappedResult(watch->directory, &watch->overlapped, &transferred, FALSE))
    {
        const DWORD error = GetLastError();

        if (error != ERROR_NOTIFY_ENUM_DIR)
        {
            return tb_win32_watch_read_failure(error);
        }
        transferred = 0;
    }
    if (transferred == 0)
    {
        /* More changed than the system's buffer held. A rename that was
         * half read is among what was lost. */
        watch->has_old_name = false;
        tb_watch_queue_push_overflow(queue);
    }
    else
    {
        tb_win32_watch_take_records(watch, transferred, queue);
    }
    /* The buffer has been read, and is the next read's. */
    return tb_win32_watch_start(watch);
}
