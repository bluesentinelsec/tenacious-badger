/** @file watch.h
 * @brief Directory watching: what changed beneath a directory, as events.
 *
 * A watch is one directory, or one directory and everything beneath it. The
 * operating system records what is created, modified, removed and renamed
 * there, and the caller reads those records as events, when it chooses to:
 *
 * @code
 * tb_watch *watch = NULL;
 * tb_watch_event event = {0};
 * const tb_watch_options options = {.recursive = true};
 *
 * if (tb_watch_open(directory, &options, &watch) != TB_WATCH_OK)
 * {
 *     return;
 * }
 * while (tb_watch_next(watch, TB_WATCH_WAIT_FOREVER, &event) == TB_WATCH_OK)
 * {
 *     if (event.kind == TB_WATCH_OVERFLOW)
 *     {
 *         scan_everything_again();
 *         continue;
 *     }
 *     note_change(event.kind, event.path.data);
 * }
 * tb_watch_close(watch);
 * @endcode
 *
 * **This is the primitive layer.** It reports what the system reported, in
 * the order it came, and decides nothing: an editor that writes a file three
 * times is three events, and a rename is one event or two as the system has
 * it. Its counterpart in the productivity layer is tb_watcher
 * (`badger/watcher.h`), which is built from these functions alone and gives
 * one change for a burst of events about one path.
 *
 * **No thread is started.** Events are read from the system by the thread
 * that calls tb_watch_next(), which waits as long as it is told to. On
 * macOS the system delivers FSEvents on a dispatch queue of its own; what it
 * delivers waits in the watch until the caller asks.
 *
 * **An overflow says to scan again.** Every system keeps the changes it has
 * not yet handed over in a buffer of limited size. When more happens than
 * the buffer holds, changes are lost, and the system says so: that is a
 * TB_WATCH_OVERFLOW event. After it, anything beneath the directory may
 * differ from what the events before it said.
 *
 * **What the systems do differently:**
 * - **Renames.** A rename inside the watched directories is one
 *   TB_WATCH_RENAMED event with both names, where the system gives both
 *   together: always on Windows; on Linux when inotify hands over the two
 *   halves in one read, which is the rule; on macOS when FSEvents reports the
 *   two names one after the other. Otherwise it is a TB_WATCH_REMOVED of the
 *   old name and a TB_WATCH_CREATED of the new one. A file moved in from
 *   outside is created, and one moved out is removed.
 * - **Subdirectories on Linux.** inotify watches one directory, so a
 *   recursive watch is a watch on each directory beneath, added as the
 *   directories appear. Between a directory's creation and the watch on it,
 *   what is made inside raises no event; the adapter lists the new directory
 *   once it is watched and reports what it finds as created. So a file may
 *   be reported created twice, and one that was made and removed in that
 *   moment is never reported. A subdirectory that the process may not read
 *   is not watched. When the system refuses another watch
 *   (`fs.inotify.max_user_watches`), opening fails with TB_WATCH_NO_MEMORY,
 *   and a directory that appears later and cannot be watched is reported as
 *   an overflow.
 * - **Modification.** TB_WATCH_MODIFIED is about a file's contents and size.
 *   Linux reports one for each write, Windows one or more for each write or
 *   close, macOS one for a burst. A change of a file's times alone is
 *   reported by Windows only, and a directory is never reported modified.
 * - **Names** are given as the system gives them: Windows may report a file
 *   by its short (8.3) name when the change was made through it.
 *
 * Paths are UTF-8, as everywhere in the engine. See docs/platforms.md.
 *
 * @par Threading
 * tb_watch_open() and the functions that name no watch are thread-safe. A
 * watch is externally synchronized: the caller serializes every call that
 * names the same watch, and closing it must not race any other use of it.
 * Different watches are independent, and a watch may be opened on one thread
 * and read on another.
 */
#ifndef TB_WATCH_H
#define TB_WATCH_H

#include "badger/api.h"
#include "badger/path.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief A watched directory. Opaque. */
typedef struct tb_watch tb_watch;

/** @brief What a call of this interface came to. */
typedef enum tb_watch_result
{
    TB_WATCH_OK, /**< Success. */
    /** Nothing changed in the time given. Not a failure: ask again. */
    TB_WATCH_TIMEOUT,
    /** The directory does not exist; or, from tb_watch_next(), it has been
     * removed, unmounted, or renamed where the system says so (Linux and
     * macOS). The watch reports nothing more: close it. */
    TB_WATCH_NOT_FOUND,
    TB_WATCH_NOT_DIRECTORY, /**< The path names something that is not a directory. */
    TB_WATCH_ACCESS,        /**< The process may not read the directory. */
    /** The path is empty, holds a NUL, or is not valid UTF-8. */
    TB_WATCH_INVALID,
    /** The system refused another watch: out of handles or descriptors, or,
     * on Linux, of inotify watches (`fs.inotify.max_user_watches`) or
     * instances. */
    TB_WATCH_NO_MEMORY,
    /** The system's watching service could not be reached: on macOS, the
     * CoreServices framework could not be loaded. Fall back to looking at
     * the directory from time to time. */
    TB_WATCH_UNAVAILABLE,
    TB_WATCH_OS_ERROR /**< A failure of the system that no other result names. */
} tb_watch_result;

/** @brief What happened to a path. */
typedef enum tb_watch_event_kind
{
    /** A file or a directory appeared: it was made, or moved in from outside
     * the watched directories. */
    TB_WATCH_CREATED,
    /** A file's contents or size changed. */
    TB_WATCH_MODIFIED,
    /** A file or a directory is gone: removed, or moved out of the watched
     * directories. */
    TB_WATCH_REMOVED,
    /** A file or a directory has a new name inside the watched directories.
     * `path` is the new name and `old_path` the one it had. */
    TB_WATCH_RENAMED,
    /** Changes were lost. Anything beneath the watched directory may have
     * changed: scan it again. `path` is empty. */
    TB_WATCH_OVERFLOW
} tb_watch_event_kind;

/** @brief One change, as tb_watch_next() gives it.
 *
 * The paths are relative to the watched directory, with `/` between names
 * on every system, in UTF-8, and NUL-terminated after `length` bytes. They
 * are borrowed from the watch, and stay valid until the next call that names
 * it. */
typedef struct tb_watch_event
{
    tb_watch_event_kind kind; /**< What happened. */
    /** What it happened to; empty for TB_WATCH_OVERFLOW. */
    tb_path_view path;
    /** For TB_WATCH_RENAMED, the name it had before; empty, with NULL data,
     * for every other kind. */
    tb_path_view old_path;
} tb_watch_event;

/** @brief How a directory is watched. Zero-initialized, it asks for the
 * directory alone and the default buffer. */
typedef struct tb_watch_options
{
    /** Watch everything beneath the directory as well, at any depth, and the
     * directories that appear there later. Links are not followed. */
    bool recursive;
    /** Bytes of the buffer that holds what the system has not yet handed
     * over, or 0 for 65536. A watch that overflows wants a larger one, or a
     * caller that reads more often.
     * - **Windows:** the buffer of `ReadDirectoryChangesW`; a directory on a
     *   network share takes no more than 65536.
     * - **Linux:** what one read takes from inotify. The system's own queue
     *   is `fs.inotify.max_queued_events` events long, whatever this is.
     * - **macOS:** how much the watch keeps of what FSEvents delivered while
     *   the caller was not reading. */
    size_t buffer_size;
} tb_watch_options;

/** @brief As a timeout of tb_watch_next(): wait until something changes. */
#define TB_WATCH_WAIT_FOREVER UINT64_MAX

/**
 * @brief Start watching a directory.
 *
 * Changes are recorded from the moment this returns. What was in the
 * directory before is not reported: list it with tb_directory_open() after
 * opening the watch, so that nothing falls between the two.
 *
 * A primitive: its counterpart in the productivity layer is
 * tb_watcher_open().
 *
 * @param directory The directory, as a UTF-8 path, absolute or relative to
 * the working directory. Borrowed for the call.
 * @param options How to watch it, or NULL for the defaults. Borrowed for the
 * call.
 * @param[out] watch Receives the watch on success, and NULL on failure.
 * Required non-null. The caller owns it and releases it with
 * tb_watch_close().
 * @return TB_WATCH_OK, or why the directory is not watched:
 * TB_WATCH_NOT_FOUND, TB_WATCH_NOT_DIRECTORY, TB_WATCH_ACCESS,
 * TB_WATCH_INVALID, TB_WATCH_NO_MEMORY, TB_WATCH_UNAVAILABLE or
 * TB_WATCH_OS_ERROR.
 * @par Threading Thread-safe.
 */
TB_API tb_watch_result tb_watch_open(tb_path_view directory, const tb_watch_options *options,
                                     tb_watch **watch);

/**
 * @brief Stop watching, and release the watch.
 *
 * Events that were not read are dropped, and the paths of the last event
 * are no longer valid.
 *
 * @param watch The watch, or NULL, which does nothing.
 * @par Threading Externally synchronized: no other thread may use the watch
 * during or after the call.
 */
TB_API void tb_watch_close(tb_watch *watch);

/**
 * @brief Take the next event, waiting up to a time for one.
 *
 * With a time of zero it does not wait: it reports an event that the system
 * has ready, or TB_WATCH_TIMEOUT. That is how a program with a loop of its
 * own polls a watch once in each turn.
 *
 * A primitive: its counterpart in the productivity layer is
 * tb_watcher_next().
 *
 * @param watch Required non-null.
 * @param nanoseconds The longest to wait, or #TB_WATCH_WAIT_FOREVER. The
 * systems wait in milliseconds, so a wait is rounded up to one.
 * @param[out] event Receives the event on TB_WATCH_OK, and is zeroed
 * otherwise. Required non-null. Its paths are valid until the next call that
 * names the watch.
 * @return TB_WATCH_OK with an event; TB_WATCH_TIMEOUT when none came in
 * time; TB_WATCH_NOT_FOUND once the watched directory is gone; or
 * TB_WATCH_OS_ERROR. Events that were read before a failure are given first,
 * and the failure is then returned by every later call.
 * @par Threading Externally synchronized with every call that names the
 * watch.
 */
TB_API tb_watch_result tb_watch_next(tb_watch *watch, uint64_t nanoseconds, tb_watch_event *event);

/**
 * @brief Name a result, for a log or a message.
 * @param result A result of this interface.
 * @return A short phrase in lower case, with static storage duration: "ok", "timeout", "not
 * found". A value that is no result of the interface is "unknown result". Never NULL.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_watch_result_name(tb_watch_result result);

/**
 * @brief Name a kind of event, for a log or a message.
 * @param kind A kind of event.
 * @return A word in lower case, with static storage duration: "created", "modified", "removed",
 * "renamed", "overflow". A value that is no kind is "unknown event". Never NULL.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_watch_event_kind_name(tb_watch_event_kind kind);

#endif
