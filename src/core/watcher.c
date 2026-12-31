/* The watcher: settled changes, from the events of a watch.
 *
 * Each path that has had an event waits in a list, in the order of its last
 * event, with what that event said became of it. An event about a path that
 * waits already moves it to the end. The path at the front is therefore the
 * one that has been quiet longest, and it is reported once its quiet period
 * has passed. A table finds a waiting path by its name. */
#include "badger/watcher.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/platform.h"
#include "badger/table.h"

#include <string.h>

/* A path that waits for its quiet period. */
typedef struct tb_watcher_pending tb_watcher_pending;
struct tb_watcher_pending
{
    tb_watcher_pending *previous;
    tb_watcher_pending *next;
    /* When its last event was read, on the watcher's clock. */
    uint64_t time;
    size_t length;
    bool is_removed;
    /* The path and its NUL, in the same allocation, after the structure. */
    char *path;
};

struct tb_watcher
{
    tb_watch *watch;
    tb_watcher_clock *clock;
    void *clock_context;
    uint64_t quiet;
    size_t pending_limit;
    /* The paths that wait, by name, and in the order of their last events. */
    tb_table *by_path;
    tb_watcher_pending *first;
    tb_watcher_pending *last;
    /* Whether a rescan is to be reported before anything else. */
    bool is_rescan_due;
    /* The path of the change given out last. */
    char *current;
    size_t current_capacity;
    /* Why the watcher reports nothing more, or TB_WATCH_OK while it does. */
    tb_watch_result ended;
};

static uint64_t tb_watcher_engine_clock(void *context)
{
    (void)context;
    return tb_platform_clock_nanoseconds();
}

/* ---------------------------------------------------------------------------
 * The paths that wait.
 * ------------------------------------------------------------------------- */

static void tb_watcher_unlink(tb_watcher *watcher, tb_watcher_pending *pending)
{
    if (pending->previous != NULL)
    {
        pending->previous->next = pending->next;
    }
    else
    {
        watcher->first = pending->next;
    }
    if (pending->next != NULL)
    {
        pending->next->previous = pending->previous;
    }
    else
    {
        watcher->last = pending->previous;
    }
    pending->previous = NULL;
    pending->next = NULL;
}

static void tb_watcher_append(tb_watcher *watcher, tb_watcher_pending *pending)
{
    pending->previous = watcher->last;
    pending->next = NULL;
    if (watcher->last != NULL)
    {
        watcher->last->next = pending;
    }
    else
    {
        watcher->first = pending;
    }
    watcher->last = pending;
}

static void tb_watcher_drop_all(tb_watcher *watcher)
{
    tb_watcher_pending *pending = watcher->first;

    while (pending != NULL)
    {
        tb_watcher_pending *const next = pending->next;

        tb_free(pending);
        pending = next;
    }
    watcher->first = NULL;
    watcher->last = NULL;
    tb_table_clear(watcher->by_path);
}

/* Changes were lost: what waits is no longer the whole of what changed. */
static void tb_watcher_ask_for_rescan(tb_watcher *watcher)
{
    tb_watcher_drop_all(watcher);
    watcher->is_rescan_due = true;
}

/* Notes an event about a path: it waits from now, with what the event said
 * became of it. */
static void tb_watcher_note(tb_watcher *watcher, tb_path_view path, bool is_removed, uint64_t now)
{
    tb_watcher_pending *pending = NULL;

    /* A rescan is waiting to be reported: it covers this path as well. */
    if (watcher->is_rescan_due)
    {
        return;
    }
    pending = (tb_watcher_pending *)tb_table_get(watcher->by_path, path.data);
    if (pending != NULL)
    {
        tb_watcher_unlink(watcher, pending);
    }
    else
    {
        if (tb_table_length(watcher->by_path) >= watcher->pending_limit)
        {
            tb_watcher_ask_for_rescan(watcher);
            return;
        }
        pending = (tb_watcher_pending *)tb_calloc(1, sizeof(*pending) + path.length + 1);
        pending->path = (char *)(pending + 1);
        memcpy(pending->path, path.data, path.length);
        pending->length = path.length;
        (void)tb_table_put(watcher->by_path, pending->path, pending);
    }
    pending->is_removed = is_removed;
    pending->time = now;
    tb_watcher_append(watcher, pending);
}

static void tb_watcher_fold(tb_watcher *watcher, const tb_watch_event *event, uint64_t now)
{
    switch (event->kind)
    {
    case TB_WATCH_CREATED:
    case TB_WATCH_MODIFIED:
        tb_watcher_note(watcher, event->path, false, now);
        break;
    case TB_WATCH_REMOVED:
        tb_watcher_note(watcher, event->path, true, now);
        break;
    case TB_WATCH_RENAMED:
        tb_watcher_note(watcher, event->old_path, true, now);
        tb_watcher_note(watcher, event->path, false, now);
        break;
    case TB_WATCH_OVERFLOW:
        tb_watcher_ask_for_rescan(watcher);
        break;
    }
}

/* Reads every event the system has ready, without waiting. Returns
 * TB_WATCH_OK, or the failure that ended the watch. */
static tb_watch_result tb_watcher_read_ready(tb_watcher *watcher)
{
    for (;;)
    {
        tb_watch_event event = TB_ZERO;
        const tb_watch_result result = tb_watch_next(watcher->watch, 0, &event);

        if (result == TB_WATCH_TIMEOUT)
        {
            return TB_WATCH_OK;
        }
        if (result != TB_WATCH_OK)
        {
            return result;
        }
        tb_watcher_fold(watcher, &event, watcher->clock(watcher->clock_context));
    }
}

/* Gives out the change that is due, if one is. */
static bool tb_watcher_take(tb_watcher *watcher, uint64_t now, tb_watcher_change *change)
{
    tb_watcher_pending *const pending = watcher->first;

    if (watcher->is_rescan_due)
    {
        watcher->is_rescan_due = false;
        if (watcher->current_capacity == 0)
        {
            watcher->current = (char *)tb_malloc(1);
            watcher->current_capacity = 1;
        }
        watcher->current[0] = '\0';
        change->kind = TB_WATCHER_RESCAN;
        change->path = TB_LITERAL(tb_path_view){watcher->current, 0};
        return true;
    }
    if (pending == NULL || now - pending->time < watcher->quiet)
    {
        return false;
    }
    if (pending->length + 1 > watcher->current_capacity)
    {
        watcher->current = (char *)tb_realloc(watcher->current, pending->length + 1);
        watcher->current_capacity = pending->length + 1;
    }
    memcpy(watcher->current, pending->path, pending->length + 1);
    change->kind = pending->is_removed ? TB_WATCHER_REMOVED : TB_WATCHER_CHANGED;
    change->path = TB_LITERAL(tb_path_view){watcher->current, pending->length};
    tb_watcher_unlink(watcher, pending);
    (void)tb_table_remove(watcher->by_path, pending->path, NULL);
    tb_free(pending);
    return true;
}

/* ---------------------------------------------------------------------------
 * The public functions.
 * ------------------------------------------------------------------------- */

tb_watch_result tb_watcher_open(tb_path_view directory, const tb_watcher_options *options,
                                tb_watcher **watcher)
{
    tb_watcher_options chosen = {0};
    tb_watch_options watch_options = {0};
    tb_watch_result result = TB_WATCH_OK;
    tb_watch *watch = NULL;

    TB_ASSERT(watcher != NULL);
    *watcher = NULL;
    if (options != NULL)
    {
        chosen = *options;
    }
    if (chosen.quiet_nanoseconds == 0)
    {
        chosen.quiet_nanoseconds = TB_WATCHER_QUIET_DEFAULT;
    }
    if (chosen.pending_limit == 0)
    {
        chosen.pending_limit = TB_WATCHER_PENDING_LIMIT_DEFAULT;
    }
    if (chosen.clock == NULL)
    {
        chosen.clock = tb_watcher_engine_clock;
        chosen.clock_context = NULL;
    }
    watch_options.recursive = chosen.recursive;
    watch_options.buffer_size = chosen.buffer_size;
    result = tb_watch_open(directory, &watch_options, &watch);
    if (result != TB_WATCH_OK)
    {
        return result;
    }
    *watcher = (tb_watcher *)tb_calloc(1, sizeof(**watcher));
    (*watcher)->watch = watch;
    (*watcher)->clock = chosen.clock;
    (*watcher)->clock_context = chosen.clock_context;
    (*watcher)->quiet = chosen.quiet_nanoseconds;
    (*watcher)->pending_limit = chosen.pending_limit;
    (*watcher)->by_path = tb_table_create(NULL, 0, tb_table_string_hash, tb_table_string_equal);
    return TB_WATCH_OK;
}

void tb_watcher_close(tb_watcher *watcher)
{
    if (watcher == NULL)
    {
        return;
    }
    tb_watcher_drop_all(watcher);
    tb_table_destroy(watcher->by_path);
    tb_watch_close(watcher->watch);
    tb_free(watcher->current);
    tb_free(watcher);
}

/* How long to wait for the next event: until the path at the front is due,
 * and no longer than is left of the caller's time. */
static uint64_t tb_watcher_wait_time(const tb_watcher *watcher, uint64_t now, uint64_t remaining)
{
    uint64_t until_due = TB_WATCH_WAIT_FOREVER;

    if (watcher->first != NULL)
    {
        const uint64_t waited = now - watcher->first->time;

        /* Not due, or the caller would have been given it. */
        until_due = watcher->quiet - waited;
    }
    if (until_due < remaining)
    {
        return until_due;
    }
    return remaining;
}

tb_watch_result tb_watcher_next(tb_watcher *watcher, uint64_t nanoseconds,
                                tb_watcher_change *change)
{
    /* The caller's time is the system's, whatever clock says what is quiet:
     * it is the system that waits. */
    const bool is_timed = nanoseconds != 0 && nanoseconds != TB_WATCH_WAIT_FOREVER;
    uint64_t start = 0;
    uint64_t remaining = nanoseconds;

    TB_ASSERT(watcher != NULL);
    TB_ASSERT(change != NULL);
    *change = TB_LITERAL(tb_watcher_change) TB_ZERO;
    if (watcher->ended != TB_WATCH_OK)
    {
        return watcher->ended;
    }
    if (is_timed)
    {
        start = tb_platform_clock_nanoseconds();
    }
    for (;;)
    {
        tb_watch_event event = TB_ZERO;
        tb_watch_result result = tb_watcher_read_ready(watcher);
        uint64_t now = 0;

        if (result == TB_WATCH_OK)
        {
            now = watcher->clock(watcher->clock_context);
            if (tb_watcher_take(watcher, now, change))
            {
                return TB_WATCH_OK;
            }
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
            result = tb_watch_next(watcher->watch, tb_watcher_wait_time(watcher, now, remaining),
                                   &event);
        }
        if (result == TB_WATCH_OK)
        {
            tb_watcher_fold(watcher, &event, watcher->clock(watcher->clock_context));
            continue;
        }
        if (result != TB_WATCH_TIMEOUT)
        {
            /* The watch has ended; what waited was about a directory that
             * is no longer watched. */
            tb_watcher_drop_all(watcher);
            watcher->is_rescan_due = false;
            watcher->ended = result;
            return result;
        }
    }
}

size_t tb_watcher_pending_count(const tb_watcher *watcher)
{
    TB_ASSERT(watcher != NULL);
    if (watcher->is_rescan_due)
    {
        return 1;
    }
    return tb_table_length(watcher->by_path);
}

bool tb_watcher_is_pending(const tb_watcher *watcher, const char *path)
{
    TB_ASSERT(watcher != NULL);
    TB_ASSERT(path != NULL);
    return watcher->is_rescan_due || tb_table_get(watcher->by_path, path) != NULL;
}

const char *tb_watcher_change_kind_name(tb_watcher_change_kind kind)
{
    switch (kind)
    {
    case TB_WATCHER_CHANGED:
        return "changed";
    case TB_WATCHER_REMOVED:
        return "removed";
    case TB_WATCHER_RESCAN:
        return "rescan";
    }
    return "unknown change";
}
