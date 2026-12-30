/* What the command queue has been given and has not been seen to finish.
 *
 * Metal says of each command buffer whether it is done, so those committed are
 * kept, oldest first, and are settled whenever somebody asks how far the GPU is. */
#include "badger/assert.h"
#include "metal_internal.h"

enum
{
    METAL_STATUS_COMPLETED = 4, /* MTLCommandBufferStatusCompleted */
    METAL_STATUS_ERROR = 5      /* MTLCommandBufferStatusError */
};

/* A committed command buffer, or NULL where a submission had none. */
typedef struct metal_running
{
    void *commands;          /* retained */
    tb_metal_timing *timing; /* NULL for none */
    uint64_t completes;      /* the submission that is done with it; 0 for none */
} metal_running;

void tb_metal_queue_open(tb_metal_device *d)
{
    d->running = TB_ARRAY_CREATE(NULL, metal_running);
}

void tb_metal_queue_close(tb_metal_device *d)
{
    if (d->running == NULL)
    {
        return;
    }
    for (size_t i = 0; i < tb_array_length(d->running); i++)
    {
        const metal_running *const entry = TB_ARRAY_AT(d->running, metal_running, i);
        tb_metal_timing_destroy(d, entry->timing);
        tb_metal_release(d, entry->commands);
    }
    tb_array_destroy(d->running);
    d->running = NULL;
}

void tb_metal_queue_commit(tb_metal_device *d, void *commands, tb_metal_timing *timing,
                           uint64_t completes)
{
    const metal_running entry = {
        .commands = tb_metal_get(d, commands, "retain"), .timing = timing, .completes = completes};
    /* Under the lock, so that they are kept in the order the queue has them. */
    tb_mutex_lock(&d->lock);
    tb_metal_call(d, commands, "commit");
    (void)tb_array_push(d->running, &entry);
    tb_mutex_unlock(&d->lock);
}

static void log_failure(tb_metal_device *d, void *commands)
{
    void *const pool = d->pool_push();
    if (d->log != NULL)
    {
        /* Messages to nil answer nil, so an absent error has no reason. */
        void *const failure = tb_metal_get(d, commands, "error");
        const char *const why = (const char *)tb_metal_get(
            d, tb_metal_get(d, failure, "localizedDescription"), "UTF8String");
        const long code = ((long (*)(void *, void *))d->send)(failure, d->selector("code"));
        (void)tb_log_error(d->log, "Metal did not finish a command buffer (error %ld): %s", code,
                           why != NULL ? why : "no reason given");
    }
    d->pool_pop(pool);
}

/* Take what the GPU has finished off the front. Called under the lock. Gives the
 * command buffer that failed, retained, where one did: the device is then lost,
 * and no submission after it is ever said to be complete. */
static void *settle(tb_metal_device *d)
{
    while (!d->lost && tb_array_length(d->running) > 0)
    {
        const metal_running oldest = *TB_ARRAY_AT(d->running, metal_running, 0);
        if (oldest.commands != NULL)
        {
            const unsigned long status = ((unsigned long (*)(void *, void *))d->send)(
                oldest.commands, d->selector("status"));
            if (status < METAL_STATUS_COMPLETED)
            {
                return NULL;
            }
            if (status == METAL_STATUS_ERROR)
            {
                d->lost = true;
                return tb_metal_get(d, oldest.commands, "retain");
            }
            if (oldest.timing != NULL)
            {
                tb_metal_timing_finish(d, oldest.timing);
            }
            tb_metal_release(d, oldest.commands);
        }
        tb_array_remove(d->running, 0, NULL);
        if (oldest.completes != 0)
        {
            d->completed = oldest.completes;
        }
    }
    return NULL;
}

/* Settle, and say what failed once the lock is let go. */
static void unlock_settled(tb_metal_device *d, void *failed)
{
    tb_mutex_unlock(&d->lock);
    if (failed != NULL)
    {
        log_failure(d, failed);
        tb_metal_release(d, failed);
    }
}

bool tb_metal_queue_lost(tb_metal_device *d)
{
    tb_mutex_lock(&d->lock);
    void *const failed = settle(d);
    const bool lost = d->lost;
    unlock_settled(d, failed);
    return lost;
}

uint64_t tb_metal_completed(void *state)
{
    tb_metal_device *const d = (tb_metal_device *)state;
    tb_mutex_lock(&d->lock);
    void *const failed = settle(d);
    const uint64_t completed = d->completed;
    unlock_settled(d, failed);
    return completed;
}

tb_rhi_result tb_metal_wait(void *state, uint64_t submission)
{
    tb_metal_device *const d = (tb_metal_device *)state;
    for (;;)
    {
        void *oldest = NULL;
        tb_mutex_lock(&d->lock);
        void *const failed = settle(d);
        const bool lost = d->lost;
        const bool complete = d->completed >= submission;
        if (!lost && !complete)
        {
            TB_ASSERT_MSG(tb_array_length(d->running) > 0, "waiting for a submission not made");
            oldest = tb_metal_get(d, TB_ARRAY_AT(d->running, metal_running, 0)->commands, "retain");
        }
        unlock_settled(d, failed);
        if (lost || complete)
        {
            return lost ? TB_RHI_DEVICE_LOST : TB_RHI_OK;
        }
        /* Without the lock, so that others record, submit and ask meanwhile. */
        void *const pool = d->pool_push();
        tb_metal_call(d, oldest, "waitUntilCompleted");
        tb_metal_release(d, oldest);
        d->pool_pop(pool);
    }
}
