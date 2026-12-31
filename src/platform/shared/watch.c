/* The shared front of directory watching: the public functions, over the
 * driver of the platform. It keeps the events a driver read and the caller
 * has not taken, the strings of the event it gave out last, and the failure
 * that ended the watch, so that each driver only translates what its system
 * reports. */
#include "watch.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/platform.h"

#include <string.h>

/* Events a queue has room for when it first grows. */
#define TB_WATCH_QUEUE_ITEMS_FIRST ((size_t)32)
/* Bytes of text a queue has room for when it first grows. */
#define TB_WATCH_QUEUE_TEXT_FIRST ((size_t)1024)

struct tb_watch
{
    void *native;
    tb_watch_queue queue;
    /* The paths of the event given out last: the path, a NUL, the old path,
     * a NUL. */
    char *current;
    size_t current_capacity;
    /* Why the watch reports nothing more, or TB_WATCH_OK while it does. */
    tb_watch_result ended;
};

/* ---------------------------------------------------------------------------
 * The queue.
 * ------------------------------------------------------------------------- */

/* Room for `length` more bytes of text and a NUL; returns where they go.
 * The text of events that wait is far from the largest size, so the sums
 * here cannot overflow before tb_realloc() has refused. */
static size_t tb_watch_queue_reserve_text(tb_watch_queue *queue, size_t length)
{
    const size_t offset = queue->text_length;
    const size_t needed = offset + length + 1;
    size_t capacity = queue->text_capacity;

    if (needed > capacity)
    {
        if (capacity == 0)
        {
            capacity = TB_WATCH_QUEUE_TEXT_FIRST;
        }
        while (capacity < needed)
        {
            capacity *= 2;
        }
        queue->text = (char *)tb_realloc(queue->text, capacity);
        queue->text_capacity = capacity;
    }
    queue->text_length = needed;
    return offset;
}

static size_t tb_watch_queue_copy_text(tb_watch_queue *queue, const char *text, size_t length)
{
    const size_t offset = tb_watch_queue_reserve_text(queue, length);

    if (length != 0)
    {
        memcpy(queue->text + offset, text, length);
    }
    queue->text[offset + length] = '\0';
    return offset;
}

static tb_watch_queued *tb_watch_queue_add(tb_watch_queue *queue)
{
    if (queue->count == queue->capacity)
    {
        size_t capacity = TB_WATCH_QUEUE_ITEMS_FIRST;

        if (queue->capacity != 0)
        {
            capacity = queue->capacity * 2;
        }
        queue->items =
            (tb_watch_queued *)tb_realloc_array(queue->items, capacity, sizeof(tb_watch_queued));
        queue->capacity = capacity;
    }
    queue->items[queue->count] = TB_LITERAL(tb_watch_queued) TB_ZERO;
    queue->count++;
    return &queue->items[queue->count - 1];
}

void tb_watch_queue_push(tb_watch_queue *queue, tb_watch_event_kind kind, const char *path,
                         size_t path_length, const char *old_path, size_t old_path_length)
{
    /* The text first: adding the record gives a pointer that growing the
     * text does not move, but the order keeps each step simple. */
    const size_t path_offset = tb_watch_queue_copy_text(queue, path, path_length);
    size_t old_path_offset = 0;
    tb_watch_queued *item = NULL;

    if (old_path != NULL)
    {
        old_path_offset = tb_watch_queue_copy_text(queue, old_path, old_path_length);
    }
    item = tb_watch_queue_add(queue);
    item->kind = kind;
    item->path_offset = path_offset;
    item->path_length = path_length;
    if (old_path != NULL)
    {
        item->has_old_path = true;
        item->old_path_offset = old_path_offset;
        item->old_path_length = old_path_length;
    }
}

void tb_watch_queue_push_overflow(tb_watch_queue *queue)
{
    if (queue->count > queue->first && queue->items[queue->count - 1].kind == TB_WATCH_OVERFLOW)
    {
        return;
    }
    tb_watch_queue_push(queue, TB_WATCH_OVERFLOW, "", 0, NULL, 0);
}

size_t tb_watch_queue_length(const tb_watch_queue *queue)
{
    return queue->count - queue->first;
}

size_t tb_watch_queue_size(const tb_watch_queue *queue)
{
    return tb_watch_queue_length(queue) * sizeof(tb_watch_queued) + queue->text_length;
}

void tb_watch_queue_clear(tb_watch_queue *queue)
{
    queue->first = 0;
    queue->count = 0;
    queue->text_length = 0;
}

void tb_watch_queue_move(tb_watch_queue *destination, tb_watch_queue *source)
{
    for (size_t index = source->first; index < source->count; index++)
    {
        const tb_watch_queued *const item = &source->items[index];
        const char *old_path = NULL;

        if (item->kind == TB_WATCH_OVERFLOW)
        {
            tb_watch_queue_push_overflow(destination);
            continue;
        }
        if (item->has_old_path)
        {
            old_path = source->text + item->old_path_offset;
        }
        tb_watch_queue_push(destination, item->kind, source->text + item->path_offset,
                            item->path_length, old_path, item->old_path_length);
    }
    tb_watch_queue_clear(source);
}

void tb_watch_queue_release(tb_watch_queue *queue)
{
    tb_free(queue->items);
    tb_free(queue->text);
    *queue = TB_LITERAL(tb_watch_queue){0};
}

/* ---------------------------------------------------------------------------
 * The public functions.
 * ------------------------------------------------------------------------- */

tb_watch_result tb_watch_open(tb_path_view directory, const tb_watch_options *options,
                              tb_watch **watch)
{
    tb_watch_options chosen = {0};
    tb_watch_result result = TB_WATCH_OK;
    void *native = NULL;

    TB_ASSERT(watch != NULL);
    TB_ASSERT(directory.data != NULL || directory.length == 0);
    *watch = NULL;
    if (options != NULL)
    {
        chosen = *options;
    }
    if (chosen.buffer_size == 0)
    {
        chosen.buffer_size = TB_WATCH_BUFFER_SIZE_DEFAULT;
    }
    if (directory.length == 0 || memchr(directory.data, '\0', directory.length) != NULL)
    {
        return TB_WATCH_INVALID;
    }
    result = tb_watch_native_open(directory, &chosen, &native);
    if (result != TB_WATCH_OK)
    {
        return result;
    }
    *watch = (tb_watch *)tb_calloc(1, sizeof(**watch));
    (*watch)->native = native;
    return TB_WATCH_OK;
}

void tb_watch_close(tb_watch *watch)
{
    if (watch == NULL)
    {
        return;
    }
    tb_watch_native_close(watch->native);
    tb_watch_queue_release(&watch->queue);
    tb_free(watch->current);
    tb_free(watch);
}

/* Takes the oldest event of the queue, if there is one. Its paths are
 * copied out of the queue, which the next push may move. */
static bool tb_watch_take(tb_watch *watch, tb_watch_event *event)
{
    tb_watch_queue *const queue = &watch->queue;
    const tb_watch_queued *item = NULL;
    size_t needed = 0;

    if (queue->first == queue->count)
    {
        return false;
    }
    item = &queue->items[queue->first];
    /* Each path and its NUL. The sum of two lengths of text that is in
     * memory cannot overflow. */
    needed = item->path_length + 1 + item->old_path_length + 1;
    if (needed > watch->current_capacity)
    {
        watch->current = (char *)tb_realloc(watch->current, needed);
        watch->current_capacity = needed;
    }
    memcpy(watch->current, queue->text + item->path_offset, item->path_length + 1);
    event->kind = item->kind;
    event->path = TB_LITERAL(tb_path_view){watch->current, item->path_length};
    event->old_path = TB_LITERAL(tb_path_view){0};
    if (item->has_old_path)
    {
        char *const old_path = watch->current + item->path_length + 1;

        memcpy(old_path, queue->text + item->old_path_offset, item->old_path_length + 1);
        event->old_path = TB_LITERAL(tb_path_view){old_path, item->old_path_length};
    }
    queue->first++;
    if (queue->first == queue->count)
    {
        tb_watch_queue_clear(queue);
    }
    return true;
}

tb_watch_result tb_watch_next(tb_watch *watch, uint64_t nanoseconds, tb_watch_event *event)
{
    uint64_t start = 0;
    uint64_t remaining = nanoseconds;
    const bool is_timed = nanoseconds != 0 && nanoseconds != TB_WATCH_WAIT_FOREVER;

    TB_ASSERT(watch != NULL);
    TB_ASSERT(event != NULL);
    *event = TB_LITERAL(tb_watch_event) TB_ZERO;
    if (is_timed)
    {
        start = tb_platform_clock_nanoseconds();
    }
    for (;;)
    {
        tb_watch_result result = TB_WATCH_OK;

        if (tb_watch_take(watch, event))
        {
            return TB_WATCH_OK;
        }
        if (watch->ended != TB_WATCH_OK)
        {
            return watch->ended;
        }
        result = tb_watch_native_receive(watch->native, remaining, &watch->queue);
        if (result != TB_WATCH_OK && result != TB_WATCH_TIMEOUT)
        {
            /* What was read before the failure is given first. */
            watch->ended = result;
            continue;
        }
        if (tb_watch_queue_length(&watch->queue) != 0)
        {
            continue;
        }
        if (result == TB_WATCH_TIMEOUT)
        {
            return TB_WATCH_TIMEOUT;
        }
        /* Something was read that came to no event. A poll has had its one
         * look; a wait goes on for what is left of its time. */
        if (nanoseconds == 0)
        {
            return TB_WATCH_TIMEOUT;
        }
        if (is_timed)
        {
            const uint64_t elapsed = tb_platform_clock_nanoseconds() - start;

            if (elapsed >= nanoseconds)
            {
                return TB_WATCH_TIMEOUT;
            }
            remaining = nanoseconds - elapsed;
        }
    }
}
