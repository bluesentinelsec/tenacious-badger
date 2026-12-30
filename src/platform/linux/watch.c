/* Directory watching on Linux: inotify.
 *
 * inotify watches one directory, and names each watch by a descriptor. A
 * recursive watch is therefore a watch on every directory beneath the one
 * that was asked for, kept in step with the tree: a directory that appears
 * is watched, one that is moved keeps its watch under its new name, and one
 * that leaves has its watch removed. The table below says which path each
 * descriptor stands for.
 *
 * A directory can be filled before its watch is in place: what is made
 * inside it in that moment raises no event. So a new directory is listed
 * once it is watched, and what is found is reported as created. A file may
 * then be reported twice, and one that came and went in between is never
 * reported; badger/watch.h says so.
 *
 * A rename is two events with one cookie, the name that left and the name
 * that came, which inotify queues one after the other. They are paired when
 * one read hands over both. */
#if !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include "../shared/watch.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>

/* What each directory is watched for. */
#define TB_LINUX_WATCH_MASK                                                                        \
    (IN_CREATE | IN_DELETE | IN_MODIFY | IN_MOVED_FROM | IN_MOVED_TO | IN_DELETE_SELF |            \
     IN_MOVE_SELF | IN_ONLYDIR)

/* One watched directory. */
typedef struct tb_linux_watched
{
    int descriptor;
    /* Relative to the root, with no separator at either end; empty for the
     * root itself. Owned. */
    char *path;
    size_t length;
} tb_linux_watched;

typedef struct tb_linux_watch
{
    int inotify;
    /* The directory that was asked for, as it was given. */
    char *root;
    size_t root_length;
    /* The watched directories, in the order of their descriptors. */
    tb_linux_watched *watched;
    size_t watched_count;
    size_t watched_capacity;
    int root_descriptor;
    /* What one read takes from inotify. */
    char *buffer;
    size_t buffer_size;
    /* A full path built from the root and a relative one. */
    char *full;
    size_t full_capacity;
    /* The name that left, of a rename whose other half has not been read. */
    char *moved;
    size_t moved_length;
    size_t moved_capacity;
    uint32_t moved_cookie;
    bool moved_is_directory;
    bool has_moved;
    bool is_recursive;
    bool is_gone;
} tb_linux_watch;

static tb_watch_result tb_linux_watch_failure(int error)
{
    switch (error)
    {
    case ENOENT:
        return TB_WATCH_NOT_FOUND;
    case ENOTDIR:
        return TB_WATCH_NOT_DIRECTORY;
    /* coverage-off: needs a directory the process may not read, or a system out of watches */
    case EACCES:
    case EPERM:
        return TB_WATCH_ACCESS;
    case ENAMETOOLONG:
    case EINVAL:
        return TB_WATCH_INVALID;
    case ENOSPC:
    case ENOMEM:
    case EMFILE:
    case ENFILE:
        return TB_WATCH_NO_MEMORY;
    default:
        return TB_WATCH_OS_ERROR;
        /* coverage-on */
    }
}

/* ---------------------------------------------------------------------------
 * Paths.
 * ------------------------------------------------------------------------- */

/* `directory` and `name` joined by a separator, or `name` alone when the
 * directory is the root. The caller frees the result. */
static char *tb_linux_watch_join(const char *directory, size_t directory_length, const char *name,
                                 size_t name_length, size_t *length)
{
    char *joined = NULL;
    size_t offset = 0;

    joined = (char *)tb_malloc(directory_length + 1 + name_length + 1);
    if (directory_length != 0)
    {
        memcpy(joined, directory, directory_length);
        joined[directory_length] = '/';
        offset = directory_length + 1;
    }
    memcpy(joined + offset, name, name_length);
    joined[offset + name_length] = '\0';
    *length = offset + name_length;
    return joined;
}

/* The path the system knows a relative path by. Valid until the next call. */
static const char *tb_linux_watch_full(tb_linux_watch *watch, const char *path, size_t length)
{
    const size_t needed = watch->root_length + 1 + length + 1;

    if (needed > watch->full_capacity)
    {
        watch->full = (char *)tb_realloc(watch->full, needed);
        watch->full_capacity = needed;
    }
    memcpy(watch->full, watch->root, watch->root_length);
    if (length == 0)
    {
        watch->full[watch->root_length] = '\0';
        return watch->full;
    }
    watch->full[watch->root_length] = '/';
    memcpy(watch->full + watch->root_length + 1, path, length);
    watch->full[watch->root_length + 1 + length] = '\0';
    return watch->full;
}

/* Whether `path` is `prefix` or is beneath it. */
static bool tb_linux_watch_is_within(const char *path, size_t length, const char *prefix,
                                     size_t prefix_length)
{
    if (length < prefix_length || memcmp(path, prefix, prefix_length) != 0)
    {
        return false;
    }
    return length == prefix_length || path[prefix_length] == '/';
}

/* ---------------------------------------------------------------------------
 * The table of watched directories.
 * ------------------------------------------------------------------------- */

/* Where a descriptor is in the table, or where it would go. */
static size_t tb_linux_watch_position(const tb_linux_watch *watch, int descriptor)
{
    size_t low = 0;
    size_t high = watch->watched_count;

    while (low < high)
    {
        const size_t middle = low + (high - low) / 2;

        if (watch->watched[middle].descriptor < descriptor)
        {
            low = middle + 1;
        }
        else
        {
            high = middle;
        }
    }
    return low;
}

static tb_linux_watched *tb_linux_watch_find(tb_linux_watch *watch, int descriptor)
{
    const size_t position = tb_linux_watch_position(watch, descriptor);

    if (position < watch->watched_count && watch->watched[position].descriptor == descriptor)
    {
        return &watch->watched[position];
    }
    return NULL;
}

/* Records that `descriptor` stands for `path`, which is copied. A
 * descriptor that is in the table already gets the new path: the system
 * gives one descriptor to one directory, whatever it is called. */
static void tb_linux_watch_record(tb_linux_watch *watch, int descriptor, const char *path,
                                  size_t length)
{
    const size_t position = tb_linux_watch_position(watch, descriptor);
    char *const copy = (char *)tb_malloc(length + 1);
    tb_linux_watched *entry = NULL;

    memcpy(copy, path, length);
    copy[length] = '\0';
    if (position < watch->watched_count && watch->watched[position].descriptor == descriptor)
    {
        entry = &watch->watched[position];
        tb_free(entry->path);
        entry->path = copy;
        entry->length = length;
        return;
    }
    if (watch->watched_count == watch->watched_capacity)
    {
        size_t capacity = 16;

        if (watch->watched_capacity != 0)
        {
            capacity = watch->watched_capacity * 2;
        }
        watch->watched = (tb_linux_watched *)tb_realloc_array(watch->watched, capacity,
                                                              sizeof(tb_linux_watched));
        watch->watched_capacity = capacity;
    }
    memmove(&watch->watched[position + 1], &watch->watched[position],
            (watch->watched_count - position) * sizeof(tb_linux_watched));
    watch->watched_count++;
    entry = &watch->watched[position];
    entry->descriptor = descriptor;
    entry->path = copy;
    entry->length = length;
}

static void tb_linux_watch_forget_at(tb_linux_watch *watch, size_t position)
{
    tb_free(watch->watched[position].path);
    memmove(&watch->watched[position], &watch->watched[position + 1],
            (watch->watched_count - position - 1) * sizeof(tb_linux_watched));
    watch->watched_count--;
}

/* Stops watching a directory that has left the tree, and all beneath it. */
static void tb_linux_watch_remove_tree(tb_linux_watch *watch, const char *path, size_t length)
{
    size_t position = watch->watched_count;

    while (position > 0)
    {
        const tb_linux_watched *const entry = &watch->watched[position - 1];

        position--;
        if (entry->descriptor != watch->root_descriptor &&
            tb_linux_watch_is_within(entry->path, entry->length, path, length))
        {
            (void)inotify_rm_watch(watch->inotify, entry->descriptor);
            tb_linux_watch_forget_at(watch, position);
        }
    }
}

/* Gives the directories that were at `from`, and beneath it, their names
 * under `to`: a moved directory keeps its watches. */
static void tb_linux_watch_rename_tree(tb_linux_watch *watch, const char *from, size_t from_length,
                                       const char *to, size_t to_length)
{
    for (size_t index = 0; index < watch->watched_count; index++)
    {
        tb_linux_watched *const entry = &watch->watched[index];
        char *renamed = NULL;
        size_t rest = 0;

        if (entry->descriptor == watch->root_descriptor ||
            !tb_linux_watch_is_within(entry->path, entry->length, from, from_length))
        {
            continue;
        }
        /* What follows the old name, its separator included. */
        rest = entry->length - from_length;
        renamed = (char *)tb_malloc(to_length + rest + 1);
        memcpy(renamed, to, to_length);
        memcpy(renamed + to_length, entry->path + from_length, rest);
        renamed[to_length + rest] = '\0';
        tb_free(entry->path);
        entry->path = renamed;
        entry->length = to_length + rest;
    }
}

/* Watches one directory. Returns zero, or the system's error. */
static int tb_linux_watch_add(tb_linux_watch *watch, const char *path, size_t length,
                              int *descriptor)
{
    const int added = inotify_add_watch(watch->inotify, tb_linux_watch_full(watch, path, length),
                                        TB_LINUX_WATCH_MASK);

    if (added < 0)
    {
        return errno;
    }
    tb_linux_watch_record(watch, added, path, length);
    if (descriptor != NULL)
    {
        *descriptor = added;
    }
    return 0;
}

static bool tb_linux_watch_is_dot(const char *name)
{
    return name[0] == '.' && (name[1] == '\0' || (name[1] == '.' && name[2] == '\0'));
}

/* Watches a directory and every directory beneath it. With a queue, what is
 * found inside is reported as created: the directory is new, and may have
 * been filled before it was watched. Returns zero, or the error of a
 * directory that the system would not watch for want of room; a directory
 * that is gone again, or that may not be read, is passed over. */
static int tb_linux_watch_add_tree(tb_linux_watch *watch, const char *path, size_t length,
                                   tb_watch_queue *queue)
{
    DIR *directory = NULL;
    int failure = 0;
    int error = tb_linux_watch_add(watch, path, length, NULL);

    /* coverage-off: needs a system out of watches, or a directory that goes as it is added */
    if (error == ENOSPC || error == ENOMEM)
    {
        return error;
    }
    if (error != 0)
    {
        return 0;
    }
    directory = opendir(tb_linux_watch_full(watch, path, length));
    if (directory == NULL)
    {
        return 0;
    }
    /* coverage-on */
    for (struct dirent *entry = readdir(directory); entry != NULL; entry = readdir(directory))
    {
        struct stat status = {0};
        char *child = NULL;
        size_t child_length = 0;

        if (tb_linux_watch_is_dot(entry->d_name))
        {
            continue;
        }
        child = tb_linux_watch_join(path, length, entry->d_name, tb_str_length(entry->d_name),
                                    &child_length);
        if (queue != NULL)
        {
            tb_watch_queue_push(queue, TB_WATCH_CREATED, child, child_length, NULL, 0);
        }
        /* A link to a directory is not followed. */
        if (lstat(tb_linux_watch_full(watch, child, child_length), &status) == 0 &&
            S_ISDIR(status.st_mode))
        {
            error = tb_linux_watch_add_tree(watch, child, child_length, queue);
            /* coverage-off: needs a system out of watches */
            if (error != 0)
            {
                failure = error;
            }
            /* coverage-on */
        }
        tb_free(child);
    }
    (void)closedir(directory);
    return failure;
}

/* ---------------------------------------------------------------------------
 * Opening and closing.
 * ------------------------------------------------------------------------- */

static void tb_linux_watch_release(tb_linux_watch *watch)
{
    if (watch->inotify >= 0)
    {
        /* Closing it removes every watch. */
        (void)close(watch->inotify);
    }
    for (size_t index = 0; index < watch->watched_count; index++)
    {
        tb_free(watch->watched[index].path);
    }
    tb_free(watch->watched);
    tb_free(watch->root);
    tb_free(watch->buffer);
    tb_free(watch->full);
    tb_free(watch->moved);
    tb_free(watch);
}

tb_watch_result tb_watch_native_open(tb_path_view directory, const tb_watch_options *options,
                                     void **native)
{
    /* One event with the longest name a directory entry can have. */
    const size_t smallest = sizeof(struct inotify_event) + NAME_MAX + 1;
    tb_linux_watch *const watch = (tb_linux_watch *)tb_calloc(1, sizeof(*watch));
    tb_watch_result result = TB_WATCH_OK;
    int error = 0;

    *native = NULL;
    watch->inotify = -1;
    watch->is_recursive = options->recursive;
    watch->root_length = directory.length;
    /* A separator at the end would double the one that joins a name on. */
    while (watch->root_length > 1 && directory.data[watch->root_length - 1] == '/')
    {
        watch->root_length--;
    }
    watch->root = (char *)tb_malloc(watch->root_length + 1);
    memcpy(watch->root, directory.data, watch->root_length);
    watch->root[watch->root_length] = '\0';
    watch->buffer_size = options->buffer_size;
    if (watch->buffer_size < smallest)
    {
        watch->buffer_size = smallest;
    }
    watch->buffer = (char *)tb_malloc(watch->buffer_size);

    watch->inotify = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    /* coverage-off: needs a user out of inotify instances, or a process out of descriptors */
    if (watch->inotify < 0)
    {
        result = tb_linux_watch_failure(errno);
        goto failure;
    }
    /* coverage-on */
    error = tb_linux_watch_add(watch, "", 0, &watch->root_descriptor);
    if (error != 0)
    {
        result = tb_linux_watch_failure(error);
        goto failure;
    }
    if (watch->is_recursive)
    {
        error = tb_linux_watch_add_tree(watch, "", 0, NULL);
        /* coverage-off: needs a system out of watches */
        if (error != 0)
        {
            result = tb_linux_watch_failure(error);
            goto failure;
        }
        /* coverage-on */
    }
    *native = watch;
    return TB_WATCH_OK;

failure:
    tb_linux_watch_release(watch);
    return result;
}

void tb_watch_native_close(void *native)
{
    tb_linux_watch_release((tb_linux_watch *)native);
}

/* ---------------------------------------------------------------------------
 * Events.
 * ------------------------------------------------------------------------- */

/* A name that left and whose other half never came has left the watched
 * directories: it is gone, and so are the watches beneath it. */
static void tb_linux_watch_flush_moved(tb_linux_watch *watch, tb_watch_queue *queue)
{
    if (!watch->has_moved)
    {
        return;
    }
    watch->has_moved = false;
    tb_watch_queue_push(queue, TB_WATCH_REMOVED, watch->moved, watch->moved_length, NULL, 0);
    if (watch->moved_is_directory)
    {
        tb_linux_watch_remove_tree(watch, watch->moved, watch->moved_length);
    }
}

static void tb_linux_watch_keep_moved(tb_linux_watch *watch, const char *path, size_t length,
                                      uint32_t cookie, bool is_directory)
{
    if (length + 1 > watch->moved_capacity)
    {
        watch->moved = (char *)tb_realloc(watch->moved, length + 1);
        watch->moved_capacity = length + 1;
    }
    memcpy(watch->moved, path, length + 1);
    watch->moved_length = length;
    watch->moved_cookie = cookie;
    watch->moved_is_directory = is_directory;
    watch->has_moved = true;
}

/* A directory appeared: watch it and what it holds. When the system has no
 * room for the watches, changes beneath it will be missed, which is what an
 * overflow says. */
static void tb_linux_watch_take_directory(tb_linux_watch *watch, const char *path, size_t length,
                                          tb_watch_queue *queue)
{
    if (!watch->is_recursive)
    {
        return;
    }
    /* coverage-off: needs a system out of watches */
    if (tb_linux_watch_add_tree(watch, path, length, queue) != 0)
    {
        tb_watch_queue_push_overflow(queue);
    }
    /* coverage-on */
}

/* One event about a name inside a watched directory. `path` is the name's
 * path from the root. */
static void tb_linux_watch_take_name(tb_linux_watch *watch, uint32_t mask, uint32_t cookie,
                                     const char *path, size_t length, tb_watch_queue *queue)
{
    const bool is_directory = (mask & IN_ISDIR) != 0;

    if ((mask & IN_MOVED_TO) != 0 && watch->has_moved && watch->moved_cookie == cookie)
    {
        watch->has_moved = false;
        tb_watch_queue_push(queue, TB_WATCH_RENAMED, path, length, watch->moved,
                            watch->moved_length);
        if (is_directory)
        {
            tb_linux_watch_rename_tree(watch, watch->moved, watch->moved_length, path, length);
        }
        return;
    }
    tb_linux_watch_flush_moved(watch, queue);
    if ((mask & IN_MOVED_FROM) != 0)
    {
        tb_linux_watch_keep_moved(watch, path, length, cookie, is_directory);
        return;
    }
    if ((mask & (IN_CREATE | IN_MOVED_TO)) != 0)
    {
        tb_watch_queue_push(queue, TB_WATCH_CREATED, path, length, NULL, 0);
        if (is_directory)
        {
            tb_linux_watch_take_directory(watch, path, length, queue);
        }
        return;
    }
    if ((mask & IN_DELETE) != 0)
    {
        tb_watch_queue_push(queue, TB_WATCH_REMOVED, path, length, NULL, 0);
        return;
    }
    if ((mask & IN_MODIFY) != 0 && !is_directory)
    {
        tb_watch_queue_push(queue, TB_WATCH_MODIFIED, path, length, NULL, 0);
    }
}

static void tb_linux_watch_take_event(tb_linux_watch *watch, const struct inotify_event *event,
                                      const char *name, tb_watch_queue *queue)
{
    const tb_linux_watched *entry = NULL;
    char *path = NULL;
    size_t length = 0;

    /* coverage-off: needs more events than the system's queue holds, 16384 by default */
    if ((event->mask & IN_Q_OVERFLOW) != 0)
    {
        /* A rename that was half read is among what was lost. */
        watch->has_moved = false;
        tb_watch_queue_push_overflow(queue);
        return;
    }
    /* coverage-on */
    if (event->wd == watch->root_descriptor &&
        (event->mask & (IN_DELETE_SELF | IN_MOVE_SELF | IN_IGNORED | IN_UNMOUNT)) != 0)
    {
        watch->is_gone = true;
        return;
    }
    if ((event->mask & IN_IGNORED) != 0)
    {
        /* The system has dropped the watch: its directory is gone. */
        const size_t position = tb_linux_watch_position(watch, event->wd);

        if (position < watch->watched_count && watch->watched[position].descriptor == event->wd)
        {
            tb_linux_watch_forget_at(watch, position);
        }
        return;
    }
    entry = tb_linux_watch_find(watch, event->wd);
    if (entry == NULL || event->len == 0 || name[0] == '\0')
    {
        /* A watch that was removed, or an event about a directory itself,
         * which its parent's event already says. */
        return;
    }
    path = tb_linux_watch_join(entry->path, entry->length, name, tb_str_length(name), &length);
    tb_linux_watch_take_name(watch, event->mask, event->cookie, path, length, queue);
    tb_free(path);
}

/* A wait of poll(), in milliseconds, for one of the interface's, in
 * nanoseconds: rounded up, so that a short wait is not no wait. */
static int tb_linux_watch_milliseconds(uint64_t nanoseconds)
{
    const uint64_t per_millisecond = 1000000;
    uint64_t milliseconds = 0;

    if (nanoseconds == TB_WATCH_WAIT_FOREVER)
    {
        return -1;
    }
    milliseconds = nanoseconds / per_millisecond;
    if (nanoseconds % per_millisecond != 0)
    {
        milliseconds++;
    }
    /* coverage-off: a wait of more than three weeks */
    if (milliseconds > (uint64_t)INT_MAX)
    {
        return INT_MAX;
    }
    /* coverage-on */
    return (int)milliseconds;
}

tb_watch_result tb_watch_native_receive(void *native, uint64_t nanoseconds, tb_watch_queue *queue)
{
    tb_linux_watch *const watch = (tb_linux_watch *)native;
    struct pollfd waited = {.fd = watch->inotify, .events = POLLIN};
    ssize_t got = 0;
    size_t offset = 0;
    int ready = 0;

    if (watch->is_gone)
    {
        return TB_WATCH_NOT_FOUND;
    }
    ready = poll(&waited, 1, tb_linux_watch_milliseconds(nanoseconds));
    if (ready == 0)
    {
        return TB_WATCH_TIMEOUT;
    }
    /* coverage-off: needs a signal in the middle of a wait, or a read that the system fails */
    if (ready < 0)
    {
        /* A signal ended the wait: the caller's time goes on. */
        return errno == EINTR ? TB_WATCH_OK : TB_WATCH_OS_ERROR;
    }
    got = read(watch->inotify, watch->buffer, watch->buffer_size);
    if (got < 0)
    {
        return (errno == EAGAIN || errno == EINTR) ? TB_WATCH_OK : TB_WATCH_OS_ERROR;
    }
    /* coverage-on */
    while (offset + sizeof(struct inotify_event) <= (size_t)got)
    {
        /* Copied out: the buffer holds events one after another, each as
         * long as its name makes it. */
        struct inotify_event event = {0};
        const char *const name = watch->buffer + offset + sizeof(struct inotify_event);

        memcpy(&event, watch->buffer + offset, sizeof(event));
        /* coverage-off: the system hands over whole events */
        if (event.len > (size_t)got - offset - sizeof(struct inotify_event))
        {
            break;
        }
        /* coverage-on */
        tb_linux_watch_take_event(watch, &event, name, queue);
        offset += sizeof(struct inotify_event) + event.len;
    }
    /* The two halves of a rename come in one read. A half that is alone at
     * the end of one is a name that left. */
    tb_linux_watch_flush_moved(watch, queue);
    return TB_WATCH_OK;
}
