/* Directory watching on macOS: FSEvents, with CoreServices and
 * CoreFoundation loaded at run time from /System/Library/Frameworks, and
 * the dispatch functions found in libSystem.
 *
 * The engine builds against no framework headers, so the part of FSEvents it
 * calls is declared below, from the SDK's FSEvents/FSEvents.h. A stream
 * watches one directory and all beneath it, and reports each changed path
 * with flags that say what happened to it. The system delivers them on a
 * dispatch queue of the watch's own, where the callback turns them into
 * events and leaves them, behind a lock, for the thread that reads the
 * watch. The engine starts no thread: the queue's work runs on one of the
 * system's.
 *
 * FSEvents merges what happened to one path within a moment into one report
 * whose flags may say "created", "modified" and "removed" at once. Whether
 * the path is there now decides which of them is told: a path that is gone
 * was removed, whatever else happened to it first.
 *
 * A rename is two reports, one for each name, with the same flag. The name
 * that is gone is the old one. When the report that follows it is a renamed
 * path that is there, the two are one rename. */
#define _DARWIN_C_SOURCE
#include "../shared/watch.h"

#include "badger/assert.h"
#include "badger/library.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/thread.h"

#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* kCFStringEncodingUTF8 */
#define TB_FSE_UTF8 0x08000100u
/* kFSEventStreamEventIdSinceNow */
#define TB_FSE_SINCE_NOW UINT64_MAX

/* kFSEventStreamCreateFlagNoDefer, WatchRoot and FileEvents: the first
 * change is delivered at once, the watched directory's own disappearance is
 * reported, and events name files, not only their directories. */
#define TB_FSE_CREATE_NO_DEFER 0x00000002u
#define TB_FSE_CREATE_WATCH_ROOT 0x00000004u
#define TB_FSE_CREATE_FILE_EVENTS 0x00000010u

/* kFSEventStreamEventFlag*, of one reported path. */
#define TB_FSE_MUST_SCAN_SUBDIRS 0x00000001u
#define TB_FSE_USER_DROPPED 0x00000002u
#define TB_FSE_KERNEL_DROPPED 0x00000004u
#define TB_FSE_EVENT_IDS_WRAPPED 0x00000008u
#define TB_FSE_HISTORY_DONE 0x00000010u
#define TB_FSE_ROOT_CHANGED 0x00000020u
#define TB_FSE_MOUNT 0x00000040u
#define TB_FSE_UNMOUNT 0x00000080u
#define TB_FSE_ITEM_CREATED 0x00000100u
#define TB_FSE_ITEM_REMOVED 0x00000200u
#define TB_FSE_ITEM_RENAMED 0x00000800u
#define TB_FSE_ITEM_MODIFIED 0x00001000u
#define TB_FSE_ITEM_IS_DIRECTORY 0x00020000u

/* Seconds the system gathers changes for before it delivers them, after
 * the first, which is delivered at once. */
#define TB_FSE_LATENCY_SECONDS 0.02

/* The label of a watch's dispatch queue, as debuggers show it. */
#define TB_MACOS_WATCH_QUEUE_LABEL "io.github.bluesentinelsec.badger.watch"

typedef const void *tb_cf_ref;

/* FSEventStreamContext */
typedef struct tb_fse_context
{
    long version;
    void *info;
    const void *(*retain)(const void *info);
    void (*release)(const void *info);
    tb_cf_ref (*describe)(const void *info);
} tb_fse_context;

/* FSEventStreamCallback, for a stream whose paths are C strings. */
typedef void tb_fse_callback(const void *stream, void *info, size_t count, void *paths,
                             const uint32_t *flags, const uint64_t *identifiers);

typedef struct tb_macos_watch
{
    tb_library *system;
    tb_library *foundation;
    tb_library *services;
    void *(*queue_create)(const char *label, void *attributes);
    void (*queue_sync)(void *queue, void *context, void (*work)(void *context));
    void (*queue_release)(void *object);
    tb_cf_ref (*string_create)(tb_cf_ref allocator, const char *text, uint32_t encoding);
    tb_cf_ref (*array_create)(tb_cf_ref allocator, const void **values, long count,
                              const void *callbacks);
    void (*release)(tb_cf_ref object);
    void *(*stream_create)(tb_cf_ref allocator, tb_fse_callback *callback, tb_fse_context *context,
                           tb_cf_ref paths, uint64_t since, double latency, uint32_t flags);
    void (*stream_set_queue)(void *stream, void *queue);
    unsigned char (*stream_start)(void *stream);
    void (*stream_stop)(void *stream);
    void (*stream_invalidate)(void *stream);
    void (*stream_release)(void *stream);
    /* kCFTypeArrayCallBacks */
    void *array_callbacks;

    void *stream;
    void *queue;
    /* Whether the stream has its queue, and only then can be invalidated. */
    bool is_scheduled;
    bool has_started;
    /* The watched directory with its links resolved, as FSEvents names it,
     * and with no separator at its end unless it is "/". */
    char root[PATH_MAX];
    size_t root_length;
    bool is_recursive;
    /* Bytes that the events the caller has not read may take. */
    size_t staged_limit;

    /* Written by the callback alone, on the watch's dispatch queue. */
    tb_watch_queue incoming;
    char *renamed;
    size_t renamed_length;
    size_t renamed_capacity;
    bool has_renamed;
    bool has_seen_root_go;

    /* Guards what the callback hands to the reader. */
    tb_mutex lock;
    tb_condition arrived;
    tb_watch_queue staged;
    bool is_gone;
} tb_macos_watch;

static tb_watch_result tb_macos_watch_failure(int error)
{
    switch (error)
    {
    case ENOENT:
        return TB_WATCH_NOT_FOUND;
    case ENOTDIR:
        return TB_WATCH_NOT_DIRECTORY;
    case EACCES:
    case EPERM:
        return TB_WATCH_ACCESS;
    case ENAMETOOLONG:
    case EINVAL:
    case ELOOP:
        return TB_WATCH_INVALID;
    case ENOMEM:
    case EMFILE:
    case ENFILE:
        return TB_WATCH_NO_MEMORY;
    default:
        return TB_WATCH_OS_ERROR;
    }
}

/* ---------------------------------------------------------------------------
 * The callback: reports become events.
 * ------------------------------------------------------------------------- */

/* A reported path, relative to the watched directory, or NULL when it is
 * the directory itself or is not beneath it. */
static const char *tb_macos_watch_relative(const tb_macos_watch *watch, const char *path,
                                           size_t *length)
{
    const size_t path_length = tb_str_length(path);
    size_t offset = watch->root_length;

    if (path_length <= watch->root_length || memcmp(path, watch->root, watch->root_length) != 0)
    {
        return NULL;
    }
    /* "/" ends with the separator that every other root is followed by. */
    if (watch->root_length != 1)
    {
        if (path[offset] != '/')
        {
            return NULL;
        }
        offset++;
    }
    if (offset == path_length)
    {
        return NULL;
    }
    *length = path_length - offset;
    return path + offset;
}

/* An old name whose new name never came is a name that is gone. */
static void tb_macos_watch_flush_renamed(tb_macos_watch *watch)
{
    if (!watch->has_renamed)
    {
        return;
    }
    watch->has_renamed = false;
    tb_watch_queue_push(&watch->incoming, TB_WATCH_REMOVED, watch->renamed, watch->renamed_length,
                        NULL, 0);
}

static void tb_macos_watch_keep_renamed(tb_macos_watch *watch, const char *path, size_t length)
{
    if (length + 1 > watch->renamed_capacity)
    {
        watch->renamed = (char *)tb_realloc(watch->renamed, length + 1);
        watch->renamed_capacity = length + 1;
    }
    memcpy(watch->renamed, path, length);
    watch->renamed[length] = '\0';
    watch->renamed_length = length;
    watch->has_renamed = true;
}

/* One reported path of a renamed item: the old name when it is gone, the
 * new one when it is there. */
static void tb_macos_watch_take_renamed(tb_macos_watch *watch, const char *path, size_t length,
                                        bool exists)
{
    if (!exists)
    {
        tb_macos_watch_flush_renamed(watch);
        tb_macos_watch_keep_renamed(watch, path, length);
        return;
    }
    if (watch->has_renamed)
    {
        watch->has_renamed = false;
        tb_watch_queue_push(&watch->incoming, TB_WATCH_RENAMED, path, length, watch->renamed,
                            watch->renamed_length);
        return;
    }
    /* Moved in from outside, or its old name was reported apart from it. */
    tb_watch_queue_push(&watch->incoming, TB_WATCH_CREATED, path, length, NULL, 0);
}

static void tb_macos_watch_take(tb_macos_watch *watch, const char *path, uint32_t flags)
{
    struct stat status = {0};
    const char *relative = NULL;
    size_t length = 0;
    bool exists = false;

    if ((flags & (TB_FSE_MUST_SCAN_SUBDIRS | TB_FSE_USER_DROPPED | TB_FSE_KERNEL_DROPPED)) != 0)
    {
        /* A rename that was half reported is among what was lost. */
        watch->has_renamed = false;
        tb_watch_queue_push_overflow(&watch->incoming);
        return;
    }
    if ((flags & TB_FSE_ROOT_CHANGED) != 0)
    {
        /* The watched directory, or one above it, was renamed or removed. */
        if (lstat(watch->root, &status) != 0 || !S_ISDIR(status.st_mode))
        {
            watch->has_seen_root_go = true;
        }
        return;
    }
    if ((flags &
         (TB_FSE_EVENT_IDS_WRAPPED | TB_FSE_HISTORY_DONE | TB_FSE_MOUNT | TB_FSE_UNMOUNT)) != 0)
    {
        return;
    }
    relative = tb_macos_watch_relative(watch, path, &length);
    if (relative == NULL)
    {
        return;
    }
    /* FSEvents always watches a whole tree. */
    if (!watch->is_recursive && memchr(relative, '/', length) != NULL)
    {
        return;
    }
    exists = lstat(path, &status) == 0;
    if ((flags & TB_FSE_ITEM_RENAMED) != 0)
    {
        tb_macos_watch_take_renamed(watch, relative, length, exists);
        return;
    }
    tb_macos_watch_flush_renamed(watch);
    if (!exists)
    {
        tb_watch_queue_push(&watch->incoming, TB_WATCH_REMOVED, relative, length, NULL, 0);
        return;
    }
    if ((flags & (TB_FSE_ITEM_CREATED | TB_FSE_ITEM_REMOVED)) != 0)
    {
        /* Made; or removed and made again, which only the second shows. */
        tb_watch_queue_push(&watch->incoming, TB_WATCH_CREATED, relative, length, NULL, 0);
    }
    if ((flags & TB_FSE_ITEM_MODIFIED) != 0 && (flags & TB_FSE_ITEM_IS_DIRECTORY) == 0)
    {
        tb_watch_queue_push(&watch->incoming, TB_WATCH_MODIFIED, relative, length, NULL, 0);
    }
}

/* Runs on the watch's dispatch queue, one call at a time. */
static void tb_macos_watch_callback(const void *stream, void *info, size_t count, void *paths,
                                    const uint32_t *flags, const uint64_t *identifiers)
{
    tb_macos_watch *const watch = (tb_macos_watch *)info;
    char *const *const names = (char *const *)paths;

    (void)stream;
    (void)identifiers;
    for (size_t index = 0; index < count; index++)
    {
        tb_macos_watch_take(watch, names[index], flags[index]);
    }
    /* The two names of a rename are reported together. */
    tb_macos_watch_flush_renamed(watch);

    tb_mutex_lock(&watch->lock);
    tb_watch_queue_move(&watch->staged, &watch->incoming);
    if (tb_watch_queue_size(&watch->staged) > watch->staged_limit)
    {
        /* The reader has fallen behind by more than it allowed for. */
        tb_watch_queue_clear(&watch->staged);
        tb_watch_queue_push_overflow(&watch->staged);
    }
    if (watch->has_seen_root_go)
    {
        watch->is_gone = true;
    }
    tb_condition_wake_all(&watch->arrived);
    tb_mutex_unlock(&watch->lock);
}

/* ---------------------------------------------------------------------------
 * Opening and closing.
 * ------------------------------------------------------------------------- */

static void tb_macos_watch_nothing(void *context)
{
    (void)context;
}

static void tb_macos_watch_release(tb_macos_watch *watch)
{
    if (watch->stream != NULL)
    {
        if (watch->has_started)
        {
            watch->stream_stop(watch->stream);
        }
        if (watch->is_scheduled)
        {
            watch->stream_invalidate(watch->stream);
        }
        watch->stream_release(watch->stream);
    }
    if (watch->queue != NULL)
    {
        /* A callback that was on its way has run before the queue goes. */
        watch->queue_sync(watch->queue, NULL, tb_macos_watch_nothing);
        watch->queue_release(watch->queue);
    }
    tb_watch_queue_release(&watch->incoming);
    tb_watch_queue_release(&watch->staged);
    tb_free(watch->renamed);
    tb_library_close(watch->services);
    tb_library_close(watch->foundation);
    tb_library_close(watch->system);
    tb_free(watch);
}

static tb_library_result tb_macos_watch_load(const char *name, tb_library **library,
                                             const tb_library_binding *bindings, size_t count)
{
    const tb_library_result result = tb_library_open(name, TB_LIBRARY_SEARCH_SYSTEM, library, NULL);

    if (result != TB_LIBRARY_OK)
    {
        return result;
    }
    return tb_library_bind(*library, bindings, count, NULL);
}

/* Finds everything the watch calls. */
static bool tb_macos_watch_load_all(tb_macos_watch *watch)
{
    const tb_library_binding system[] = {
        {"dispatch_queue_create", (tb_library_function *)&watch->queue_create, true},
        {"dispatch_sync_f", (tb_library_function *)&watch->queue_sync, true},
        {"dispatch_release", (tb_library_function *)&watch->queue_release, true},
    };
    const tb_library_binding foundation[] = {
        {"CFStringCreateWithCString", (tb_library_function *)&watch->string_create, true},
        {"CFArrayCreate", (tb_library_function *)&watch->array_create, true},
        {"CFRelease", (tb_library_function *)&watch->release, true},
    };
    const tb_library_binding services[] = {
        {"FSEventStreamCreate", (tb_library_function *)&watch->stream_create, true},
        {"FSEventStreamSetDispatchQueue", (tb_library_function *)&watch->stream_set_queue, true},
        {"FSEventStreamStart", (tb_library_function *)&watch->stream_start, true},
        {"FSEventStreamStop", (tb_library_function *)&watch->stream_stop, true},
        {"FSEventStreamInvalidate", (tb_library_function *)&watch->stream_invalidate, true},
        {"FSEventStreamRelease", (tb_library_function *)&watch->stream_release, true},
    };

    if (tb_macos_watch_load("libSystem.B.dylib", &watch->system, system,
                            sizeof(system) / sizeof(system[0])) != TB_LIBRARY_OK ||
        tb_macos_watch_load("CoreFoundation.framework/CoreFoundation", &watch->foundation,
                            foundation,
                            sizeof(foundation) / sizeof(foundation[0])) != TB_LIBRARY_OK ||
        tb_macos_watch_load("CoreServices.framework/CoreServices", &watch->services, services,
                            sizeof(services) / sizeof(services[0])) != TB_LIBRARY_OK)
    {
        return false;
    }
    return tb_library_find_data(watch->foundation, "kCFTypeArrayCallBacks", &watch->array_callbacks,
                                NULL) == TB_LIBRARY_OK;
}

/* Resolves the directory as FSEvents will name it. */
static tb_watch_result tb_macos_watch_resolve(tb_macos_watch *watch, tb_path_view directory)
{
    struct stat status = {0};
    char *const given = (char *)tb_malloc(directory.length + 1);
    tb_watch_result result = TB_WATCH_OK;

    memcpy(given, directory.data, directory.length);
    given[directory.length] = '\0';
    if (realpath(given, watch->root) == NULL)
    {
        result = tb_macos_watch_failure(errno);
    }
    else if (stat(watch->root, &status) != 0)
    {
        result = tb_macos_watch_failure(errno);
    }
    else if (!S_ISDIR(status.st_mode))
    {
        result = TB_WATCH_NOT_DIRECTORY;
    }
    tb_free(given);
    if (result != TB_WATCH_OK)
    {
        return result;
    }
    watch->root_length = tb_str_length(watch->root);
    while (watch->root_length > 1 && watch->root[watch->root_length - 1] == '/')
    {
        watch->root_length--;
        watch->root[watch->root_length] = '\0';
    }
    return TB_WATCH_OK;
}

/* Makes the stream, gives it its queue, and starts it. */
static tb_watch_result tb_macos_watch_start(tb_macos_watch *watch)
{
    tb_fse_context context = {.info = watch};
    const void *values[1] = {NULL};
    tb_cf_ref path = NULL;
    tb_cf_ref paths = NULL;

    path = watch->string_create(NULL, watch->root, TB_FSE_UTF8);
    if (path == NULL)
    {
        /* The name is not UTF-8. */
        return TB_WATCH_INVALID;
    }
    values[0] = path;
    paths = watch->array_create(NULL, values, 1, watch->array_callbacks);
    if (paths != NULL)
    {
        watch->stream = watch->stream_create(NULL, tb_macos_watch_callback, &context, paths,
                                             TB_FSE_SINCE_NOW, TB_FSE_LATENCY_SECONDS,
                                             TB_FSE_CREATE_NO_DEFER | TB_FSE_CREATE_WATCH_ROOT |
                                                 TB_FSE_CREATE_FILE_EVENTS);
        watch->release(paths);
    }
    watch->release(path);
    if (watch->stream == NULL)
    {
        return TB_WATCH_OS_ERROR;
    }
    watch->queue = watch->queue_create(TB_MACOS_WATCH_QUEUE_LABEL, NULL);
    if (watch->queue == NULL)
    {
        return TB_WATCH_NO_MEMORY;
    }
    watch->stream_set_queue(watch->stream, watch->queue);
    watch->is_scheduled = true;
    if (watch->stream_start(watch->stream) == 0)
    {
        return TB_WATCH_OS_ERROR;
    }
    watch->has_started = true;
    return TB_WATCH_OK;
}

tb_watch_result tb_watch_native_open(tb_path_view directory, const tb_watch_options *options,
                                     void **native)
{
    tb_macos_watch *const watch = (tb_macos_watch *)tb_calloc(1, sizeof(*watch));
    tb_watch_result result = TB_WATCH_OK;

    *native = NULL;
    watch->is_recursive = options->recursive;
    watch->staged_limit = options->buffer_size;
    result = tb_macos_watch_resolve(watch, directory);
    if (result != TB_WATCH_OK)
    {
        goto failure;
    }
    if (!tb_macos_watch_load_all(watch))
    {
        result = TB_WATCH_UNAVAILABLE;
        goto failure;
    }
    result = tb_macos_watch_start(watch);
    if (result != TB_WATCH_OK)
    {
        goto failure;
    }
    *native = watch;
    return TB_WATCH_OK;

failure:
    /* Only what was found is called: a stream needs its own functions, and
     * a queue the system's. */
    tb_macos_watch_release(watch);
    return result;
}

void tb_watch_native_close(void *native)
{
    tb_macos_watch_release((tb_macos_watch *)native);
}

tb_watch_result tb_watch_native_receive(void *native, uint64_t nanoseconds, tb_watch_queue *queue)
{
    tb_macos_watch *const watch = (tb_macos_watch *)native;
    bool was_woken = false;
    bool has_events = false;
    bool is_gone = false;

    tb_mutex_lock(&watch->lock);
    if (nanoseconds == TB_WATCH_WAIT_FOREVER)
    {
        while (tb_watch_queue_length(&watch->staged) == 0 && !watch->is_gone)
        {
            tb_condition_wait(&watch->arrived, &watch->lock);
        }
    }
    else if (nanoseconds != 0 && tb_watch_queue_length(&watch->staged) == 0 && !watch->is_gone)
    {
        was_woken = tb_condition_wait_for(&watch->arrived, &watch->lock, nanoseconds);
    }
    has_events = tb_watch_queue_length(&watch->staged) != 0;
    tb_watch_queue_move(queue, &watch->staged);
    is_gone = watch->is_gone;
    tb_mutex_unlock(&watch->lock);

    if (has_events)
    {
        return TB_WATCH_OK;
    }
    if (is_gone)
    {
        return TB_WATCH_NOT_FOUND;
    }
    /* Woken with nothing to show for it: the caller's time goes on. */
    return was_woken ? TB_WATCH_OK : TB_WATCH_TIMEOUT;
}
