/* Cancellation tokens. A token's reason is an atomic, so asking it takes no
 * lock. Its lock guards its waiters and the list of the tokens made from
 * it, and is taken before a child's, never after: cancelling walks down. */
#include "badger/cancel.h"

#include "badger/assert.h"
#include "badger/platform.h"
#include "badger/thread.h"

struct tb_cancel
{
    tb_allocator allocator;
    /* A tb_cancel_reason; TB_CANCEL_NONE until it is cancelled, then never
     * changed. */
    tb_platform_atomic_u32 reason;
    tb_mutex lock;
    tb_condition cancelled;
    /* The token this one was made from, and its place among that token's
     * children: guarded by the parent's lock. */
    tb_cancel *parent;
    tb_cancel *previous;
    tb_cancel *next;
    tb_cancel *first_child; /* Guarded by this token's lock. */
    /* Whether it holds and listens to the shutdown interface. */
    bool for_shutdown;
};

/* The limit a token for shutdown sets when its options name none. */
#define TB_CANCEL_SHUTDOWN_DEFAULT_LIMIT ((size_t)1)

tb_cancel *tb_cancel_create(const tb_cancel_options *options)
{
    const tb_cancel_options defaults = TB_CANCEL_OPTIONS_INIT;
    const tb_cancel_options *chosen = options != NULL ? options : &defaults;
    const tb_allocator allocator = tb_allocator_resolve(chosen->allocator);
    tb_cancel *token = TB_ALLOCATOR_NEW(&allocator, tb_cancel);
    tb_cancel *parent = chosen->parent;

    token->allocator = allocator;
    token->parent = parent;
    if (parent == NULL)
    {
        return token;
    }
    tb_mutex_lock(&parent->lock);
    /* Under the parent's lock, so that a cancel of the parent either sees
     * this child or has already left its reason to be copied. */
    tb_platform_atomic_u32_store(&token->reason, tb_platform_atomic_u32_load(&parent->reason));
    token->next = parent->first_child;
    if (parent->first_child != NULL)
    {
        parent->first_child->previous = token;
    }
    parent->first_child = token;
    tb_mutex_unlock(&parent->lock);
    return token;
}

static void tb_cancel_on_shutdown(tb_shutdown_reason reason, void *context)
{
    (void)reason;
    (void)tb_cancel_request((tb_cancel *)context, TB_CANCEL_SHUTDOWN);
}

void tb_cancel_destroy(tb_cancel *token)
{
    if (token == NULL)
    {
        return;
    }
    if (token->for_shutdown)
    {
        tb_shutdown_unlisten(tb_cancel_on_shutdown, token);
        tb_shutdown_release();
    }
    TB_ASSERT_MSG(token->first_child == NULL, "a token is destroyed after the tokens made from it");
    tb_cancel *parent = token->parent;
    if (parent != NULL)
    {
        tb_mutex_lock(&parent->lock);
        if (token->previous != NULL)
        {
            token->previous->next = token->next;
        }
        else
        {
            parent->first_child = token->next;
        }
        if (token->next != NULL)
        {
            token->next->previous = token->previous;
        }
        tb_mutex_unlock(&parent->lock);
    }
    const tb_allocator allocator = token->allocator;
    TB_ALLOCATOR_DELETE(&allocator, tb_cancel, token);
}

bool tb_cancel_request(tb_cancel *token, tb_cancel_reason reason)
{
    TB_ASSERT(token != NULL);
    TB_ASSERT_MSG(reason != TB_CANCEL_NONE, "a token is cancelled with a reason");
    tb_mutex_lock(&token->lock);
    if (tb_platform_atomic_u32_load(&token->reason) != (uint32_t)TB_CANCEL_NONE)
    {
        tb_mutex_unlock(&token->lock);
        return false;
    }
    tb_platform_atomic_u32_store(&token->reason, (uint32_t)reason);
    tb_condition_wake_all(&token->cancelled);
    for (tb_cancel *child = token->first_child; child != NULL; child = child->next)
    {
        (void)tb_cancel_request(child, reason);
    }
    tb_mutex_unlock(&token->lock);
    return true;
}

bool tb_cancel_is_cancelled(const tb_cancel *token)
{
    return tb_cancel_reason_of(token) != TB_CANCEL_NONE;
}

tb_cancel_reason tb_cancel_reason_of(const tb_cancel *token)
{
    if (token == NULL)
    {
        return TB_CANCEL_NONE;
    }
    return (tb_cancel_reason)tb_platform_atomic_u32_load(&token->reason);
}

bool tb_cancel_wait(tb_cancel *token, uint64_t nanoseconds)
{
    const uint64_t start = tb_platform_clock_nanoseconds();
    bool cancelled = false;

    TB_ASSERT(token != NULL);
    tb_mutex_lock(&token->lock);
    for (;;)
    {
        cancelled = tb_cancel_is_cancelled(token);
        if (cancelled)
        {
            break;
        }
        if (nanoseconds == TB_CANCEL_WAIT_FOREVER)
        {
            tb_condition_wait(&token->cancelled, &token->lock);
            continue;
        }
        const uint64_t passed = tb_platform_clock_nanoseconds() - start;
        if (passed >= nanoseconds)
        {
            break;
        }
        (void)tb_condition_wait_for(&token->cancelled, &token->lock, nanoseconds - passed);
    }
    tb_mutex_unlock(&token->lock);
    return cancelled;
}

tb_shutdown_result tb_cancel_create_for_shutdown(const tb_cancel_shutdown_options *options,
                                                 tb_cancel **token)
{
    const tb_cancel_shutdown_options defaults = TB_CANCEL_SHUTDOWN_OPTIONS_INIT;
    const tb_cancel_shutdown_options *chosen = options != NULL ? options : &defaults;
    tb_shutdown_result result = TB_SHUTDOWN_OK;
    size_t limit = chosen->limit;

    TB_ASSERT(token != NULL);
    *token = NULL;
    result = tb_shutdown_acquire();
    if (result != TB_SHUTDOWN_OK)
    {
        return result;
    }
    tb_cancel *made = tb_cancel_create(&chosen->token);
    result = tb_shutdown_listen(tb_cancel_on_shutdown, made);
    if (result != TB_SHUTDOWN_OK)
    {
        tb_cancel_destroy(made);
        tb_shutdown_release();
        return result;
    }
    made->for_shutdown = true;
    if (limit == 0)
    {
        limit = TB_CANCEL_SHUTDOWN_DEFAULT_LIMIT;
    }
    else if (limit == TB_CANCEL_SHUTDOWN_NO_LIMIT)
    {
        limit = 0;
    }
    tb_shutdown_set_limit(limit);
    /* A request that came before the listener was added was not told. */
    if (tb_shutdown_requested() != TB_SHUTDOWN_NONE)
    {
        (void)tb_cancel_request(made, TB_CANCEL_SHUTDOWN);
    }
    *token = made;
    return TB_SHUTDOWN_OK;
}

const char *tb_cancel_reason_name(tb_cancel_reason reason)
{
    switch (reason)
    {
    case TB_CANCEL_NONE:
        return "not cancelled";
    case TB_CANCEL_REQUESTED:
        return "cancelled";
    case TB_CANCEL_SHUTDOWN:
        return "asked to stop";
    case TB_CANCEL_TIMEOUT:
        return "timed out";
    case TB_CANCEL_FAILED:
        return "abandoned";
    case TB_CANCEL_APPLICATION:
        break;
    }
    if ((uint32_t)reason >= (uint32_t)TB_CANCEL_APPLICATION)
    {
        return "application reason";
    }
    return "unknown reason";
}
