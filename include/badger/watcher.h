/** @file watcher.h
 * @brief A watched directory whose changes have settled: one change for a
 * burst of events about one path.
 *
 * A program that loads a file again when it changes does not want every
 * event the system has about it. An editor that saves a file writes it
 * several times, or writes another file and renames it over the first; a
 * tool that makes a hundred files makes them one after another. A watcher
 * waits until a path has been left alone for a while, the **quiet period**,
 * and then says once what became of it: it is there, new or with new
 * contents, or it is gone.
 *
 * @code
 * tb_watcher *watcher = NULL;
 * tb_watcher_change change = {0};
 *
 * if (tb_watcher_open(directory, NULL, &watcher) != TB_WATCH_OK)
 * {
 *     return;
 * }
 * // Once in each turn of the program's loop: what has settled since?
 * while (tb_watcher_next(watcher, 0, &change) == TB_WATCH_OK)
 * {
 *     if (change.kind == TB_WATCHER_CHANGED)
 *     {
 *         load_again(change.path.data);
 *     }
 * }
 * tb_watcher_close(watcher);
 * @endcode
 *
 * **This is the productivity layer of directory watching.** It is built
 * from the primitive layer, tb_watch (`badger/watch.h`), and a clock, and
 * from nothing else, so a program that wants another policy writes it over
 * the same primitives. Its opinions are fields of tb_watcher_options:
 *
 * | Opinion | Default | Replaced by |
 * | --- | --- | --- |
 * | A path is reported once it has been quiet for a time | 100 ms | `quiet_nanoseconds` |
 * | Time is the engine's monotonic clock | tb_platform_clock_nanoseconds() | `clock` |
 * | No more than so many paths wait at once; beyond that, a rescan | 16384 | `pending_limit` |
 * | A rename is the old path gone and the new path changed | | Use tb_watch_next() |
 *
 * **What a change says** is what the last event about its path said. By the
 * time the change is read the path may have changed again, as with any
 * report about a file system; and a directory that is removed is one
 * change, which stands for everything that was beneath it.
 *
 * No thread is started: events are read and folded by the thread that calls
 * tb_watcher_next().
 *
 * @par Threading
 * tb_watcher_open() is thread-safe. A watcher is externally synchronized:
 * the caller serializes every call that names the same watcher. Different
 * watchers are independent.
 */
#ifndef TB_WATCHER_H
#define TB_WATCHER_H

#include "badger/api.h"
#include "badger/watch.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief A watched directory that reports settled changes. Opaque. */
typedef struct tb_watcher tb_watcher;

/** @brief What became of a path. */
typedef enum tb_watcher_change_kind
{
    /** The path is there, and is new or has new contents: it was created,
     * modified, moved in, or another path was renamed to it. */
    TB_WATCHER_CHANGED,
    /** The path is gone: it was removed, moved out, or renamed to another
     * path. */
    TB_WATCHER_REMOVED,
    /** Changes were lost, by the system or because more paths were waiting
     * than the watcher keeps. Anything beneath the directory may have
     * changed: scan it again. `path` is empty. */
    TB_WATCHER_RESCAN
} tb_watcher_change_kind;

/** @brief One settled change, as tb_watcher_next() gives it. */
typedef struct tb_watcher_change
{
    tb_watcher_change_kind kind; /**< What became of the path. */
    /** The path, relative to the watched directory, with `/` between names,
     * NUL-terminated after `length` bytes; empty for TB_WATCHER_RESCAN.
     * Borrowed from the watcher: valid until the next call that names it. */
    tb_path_view path;
} tb_watcher_change;

/**
 * @brief A clock for a watcher: nanoseconds that never go back.
 * @param context The pointer given beside the function.
 * @return The time now, on any monotonic scale.
 */
typedef uint64_t tb_watcher_clock(void *context);

/** @brief The quiet period of a watcher whose options leave it to the
 * engine: a tenth of a second. */
#define TB_WATCHER_QUIET_DEFAULT UINT64_C(100000000)

/** @brief The paths a watcher keeps waiting when its options leave the
 * limit to the engine. */
#define TB_WATCHER_PENDING_LIMIT_DEFAULT ((size_t)16384)

/** @brief How a watcher is made. Zero-initialized, it asks for the
 * defaults. */
typedef struct tb_watcher_options
{
    /** As tb_watch_options: watch everything beneath the directory too. */
    bool recursive;
    /** As tb_watch_options: bytes of the system's buffer, or 0 for 65536. */
    size_t buffer_size;
    /** How long a path must have had no event before its change is
     * reported, or 0 for #TB_WATCHER_QUIET_DEFAULT. Any other value is
     * taken as it is: 1 reports each change as soon as it is read, still
     * folded with the events read with it. */
    uint64_t quiet_nanoseconds;
    /** The most paths that wait for their quiet period at once, or 0 for
     * #TB_WATCHER_PENDING_LIMIT_DEFAULT. When one more arrives, all of them
     * are dropped and one TB_WATCHER_RESCAN is reported: this bounds the
     * memory of a watcher whose directory changes faster than it is read. */
    size_t pending_limit;
    /** The clock that says when a path has been quiet, or NULL for
     * tb_platform_clock_nanoseconds(). A test gives its own, and polls with
     * a wait of zero. The wait of tb_watcher_next() itself is always the
     * system's. */
    tb_watcher_clock *clock;
    /** Passed to `clock`; may be NULL. It must stay valid until the watcher
     * is closed. */
    void *clock_context;
} tb_watcher_options;

/**
 * @brief Start watching a directory for settled changes.
 *
 * Of the productivity layer: it opens a tb_watch with tb_watch_open(), which
 * is its primitive, and keeps it until tb_watcher_close().
 *
 * @param directory The directory, as for tb_watch_open(). Borrowed for the
 * call.
 * @param options How to watch, or NULL for the defaults. Borrowed for the
 * call, except `clock_context`.
 * @param[out] watcher Receives the watcher on success, and NULL on failure.
 * Required non-null. The caller owns it and releases it with
 * tb_watcher_close().
 * @return TB_WATCH_OK, or the result of tb_watch_open() that says why the directory is not
 * watched, unchanged: TB_WATCH_NOT_FOUND, TB_WATCH_NOT_DIRECTORY, TB_WATCH_ACCESS,
 * TB_WATCH_INVALID, TB_WATCH_NO_MEMORY, TB_WATCH_UNAVAILABLE or TB_WATCH_OS_ERROR.
 * @par Threading Thread-safe.
 */
TB_API tb_watch_result tb_watcher_open(tb_path_view directory, const tb_watcher_options *options,
                                       tb_watcher **watcher);

/**
 * @brief Stop watching, and release the watcher.
 *
 * Changes that had not settled, or were not read, are dropped.
 *
 * @param watcher The watcher, or NULL, which does nothing.
 * @par Threading Externally synchronized: no other thread may use the
 * watcher during or after the call.
 */
TB_API void tb_watcher_close(tb_watcher *watcher);

/**
 * @brief Take the next settled change, waiting up to a time for one.
 *
 * It reads the events the system has, folds them into the paths that wait,
 * and reports the path that has been quiet longest, once its quiet period
 * has passed. With a time of zero it does not wait, which is how a program
 * with a loop of its own asks once in each turn.
 *
 * Of the productivity layer; its primitive is tb_watch_next().
 *
 * @param watcher Required non-null.
 * @param nanoseconds The longest to wait, or #TB_WATCH_WAIT_FOREVER.
 * @param[out] change Receives the change on TB_WATCH_OK, and is zeroed
 * otherwise. Required non-null. Its path is valid until the next call that
 * names the watcher.
 * @return TB_WATCH_OK with a change; TB_WATCH_TIMEOUT when none settled in
 * time; or the failure of tb_watch_next(), after which the watcher reports
 * nothing more and what was waiting is dropped.
 * @par Threading Externally synchronized with every call that names the
 * watcher.
 */
TB_API tb_watch_result tb_watcher_next(tb_watcher *watcher, uint64_t nanoseconds,
                                       tb_watcher_change *change);

/**
 * @brief How many paths wait for their quiet period.
 *
 * A program that is about to stop, or that shows whether it is busy, asks
 * whether changes are still settling. It counts what has been read: call
 * tb_watcher_next() first to read what the system has.
 *
 * @param watcher Required non-null.
 * @return The number of paths whose change has not been reported yet; a
 * rescan that waits to be reported counts as one.
 * @par Threading Externally synchronized with every call that names the
 * watcher.
 */
TB_API size_t tb_watcher_pending_count(const tb_watcher *watcher);

/**
 * @brief Whether a path has changed and has not settled yet.
 *
 * A program that has read a file because it changed asks whether the file
 * changed again meanwhile: if so, what was read may be half of what is being
 * written, and the watcher will report the path once it is quiet. It answers
 * from what has been read, as tb_watcher_pending_count() does: call
 * tb_watcher_next() first to read what the system has.
 *
 * Of the productivity layer; the primitive, tb_watch_next(), gives each event
 * as it comes, and knows of no settling.
 *
 * @param watcher Required non-null.
 * @param path The path as the watcher reports it, relative to the watched
 * directory, with `/` between names. Required non-null, NUL-terminated, and
 * borrowed for the call. It is compared byte for byte: another spelling of
 * the same file is another path.
 * @return Whether its change waits to be reported; true for every path while
 * a rescan waits.
 * @par Threading Externally synchronized with every call that names the
 * watcher.
 */
TB_API bool tb_watcher_is_pending(const tb_watcher *watcher, const char *path);

/**
 * @brief Name a kind of change, for a log or a message.
 * @param kind A kind of change.
 * @return A word in lower case, with static storage duration: "changed", "removed", "rescan". A
 * value that is no kind is "unknown change". Never NULL.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_watcher_change_kind_name(tb_watcher_change_kind kind);

#endif
