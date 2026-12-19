/* What the shared front of directory watching (watch.c beside this file) and
 * each platform's driver share: the queue a driver puts events into, and the
 * three functions a driver implements. The front checks arguments, keeps the
 * queue and the strings of the event it last gave out, and remembers a
 * failure; a driver only turns what its system reports into events. */
#ifndef TB_PLATFORM_SHARED_WATCH_H
#define TB_PLATFORM_SHARED_WATCH_H

#include "badger/watch.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Bytes of a watch's buffer when its options leave it to the engine. */
#define TB_WATCH_BUFFER_SIZE_DEFAULT ((size_t)65536)

/* One event that waits in a queue. Its paths are ranges of the queue's
 * text, each followed by a NUL. */
typedef struct tb_watch_queued
{
    tb_watch_event_kind kind;
    size_t path_offset;
    size_t path_length;
    size_t old_path_offset;
    size_t old_path_length;
    bool has_old_path;
} tb_watch_queued;

/* Events in the order they came. Zero-initialized, it is empty and owns
 * nothing. Not synchronized: a driver that fills one from another thread
 * guards it. */
typedef struct tb_watch_queue
{
    tb_watch_queued *items;
    size_t first; /* The next to take. */
    size_t count; /* One past the last. */
    size_t capacity;
    char *text;
    size_t text_length;
    size_t text_capacity;
} tb_watch_queue;

/* Add an event. `path` is relative to the watched directory, with `/`
 * between names, `path_length` bytes long with no NUL among them; `old_path`
 * is NULL except for a rename. Both are copied. */
void tb_watch_queue_push(tb_watch_queue *queue, tb_watch_event_kind kind, const char *path,
                         size_t path_length, const char *old_path, size_t old_path_length);

/* Add an overflow, unless the event that came last is one already. */
void tb_watch_queue_push_overflow(tb_watch_queue *queue);

/* How many events wait. */
size_t tb_watch_queue_length(const tb_watch_queue *queue);

/* Bytes the waiting events take: their records and their text. */
size_t tb_watch_queue_size(const tb_watch_queue *queue);

/* Move every event of `source` to the end of `destination`, in order, and
 * leave `source` empty. */
void tb_watch_queue_move(tb_watch_queue *destination, tb_watch_queue *source);

/* Drop every event, and keep the storage. */
void tb_watch_queue_clear(tb_watch_queue *queue);

/* Release the storage, and leave the queue zeroed. */
void tb_watch_queue_release(tb_watch_queue *queue);

/* A driver. Each platform with an adapter defines the three.
 *
 * tb_watch_native_open: watch `directory` as `options` say (never NULL here,
 * and its buffer size is not zero), and give the driver's own state in
 * `*native`. On failure `*native` is NULL and nothing is kept.
 *
 * tb_watch_native_receive: wait up to `nanoseconds`, or forever for
 * TB_WATCH_WAIT_FOREVER, or not at all for zero, for the system to report
 * something, and push what it reports. TB_WATCH_OK when something was read,
 * though it may have come to no event; TB_WATCH_TIMEOUT when nothing was;
 * TB_WATCH_NOT_FOUND once the watched directory is gone; TB_WATCH_OS_ERROR.
 * Events pushed before a failure are still given to the caller.
 *
 * tb_watch_native_close: stop, and release the state. */
tb_watch_result tb_watch_native_open(tb_path_view directory, const tb_watch_options *options,
                                     void **native);
tb_watch_result tb_watch_native_receive(void *native, uint64_t nanoseconds, tb_watch_queue *queue);
void tb_watch_native_close(void *native);

#endif
