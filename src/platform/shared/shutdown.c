/* The front of the shutdown interface, the same on every platform that has
 * a driver: the requests recorded, the threads that wait for one, and the
 * listeners. A request is recorded in atomics, which is all a signal's
 * handler may touch, and announced afterwards from a thread, under the
 * lock. */
#include "shutdown.h"

#include "badger/assert.h"
#include "badger/platform.h"
#include "badger/thread.h"

typedef struct tb_shutdown_listening
{
    tb_shutdown_listener *listener;
    void *context;
} tb_shutdown_listening;

/* Written by tb_shutdown_note(), from a signal's handler: atomics only. */
static tb_platform_atomic_u32 tb_shutdown_first;
static tb_platform_atomic_size tb_shutdown_count;
static tb_platform_atomic_size tb_shutdown_taken;
static tb_platform_atomic_size tb_shutdown_limit;
/* Whether the interface is held: 1 from the end of the first acquire to the
 * start of the last release. */
static tb_platform_atomic_size tb_shutdown_held;

/* Serializes acquiring and releasing, the driver's install and remove
 * included. Never taken by an announcement, so that removing a driver can
 * wait for its thread. */
static tb_mutex tb_shutdown_transition;
static size_t tb_shutdown_holders;

/* Guards the waiters and the listeners. Held while the listeners run. */
static tb_mutex tb_shutdown_lock;
static tb_condition tb_shutdown_arrived;
static tb_shutdown_listening tb_shutdown_listeners[TB_SHUTDOWN_LISTENER_LIMIT];
static size_t tb_shutdown_listener_count;

static void tb_shutdown_record(tb_shutdown_reason reason)
{
    uint32_t none = (uint32_t)TB_SHUTDOWN_NONE;
    (void)tb_platform_atomic_u32_compare_exchange(&tb_shutdown_first, &none, (uint32_t)reason);
    (void)tb_platform_atomic_size_add(&tb_shutdown_count, 1);
}

static void tb_shutdown_forget(void)
{
    tb_platform_atomic_u32_store(&tb_shutdown_first, (uint32_t)TB_SHUTDOWN_NONE);
    tb_platform_atomic_size_store(&tb_shutdown_count, 0);
    tb_platform_atomic_size_store(&tb_shutdown_taken, 0);
}

bool tb_shutdown_note(tb_shutdown_reason reason)
{
    const size_t limit = tb_platform_atomic_size_load(&tb_shutdown_limit);
    const size_t taken = tb_platform_atomic_size_add(&tb_shutdown_taken, 1);
    if (limit != 0 && taken > limit)
    {
        return false;
    }
    tb_shutdown_record(reason);
    return true;
}

void tb_shutdown_announce(tb_shutdown_reason reason)
{
    tb_mutex_lock(&tb_shutdown_lock);
    tb_condition_wake_all(&tb_shutdown_arrived);
    for (size_t index = 0; index < tb_shutdown_listener_count; index++)
    {
        tb_shutdown_listeners[index].listener(reason, tb_shutdown_listeners[index].context);
    }
    tb_mutex_unlock(&tb_shutdown_lock);
}

tb_shutdown_result tb_shutdown_acquire(void)
{
    tb_shutdown_result result = TB_SHUTDOWN_OK;

    tb_mutex_lock(&tb_shutdown_transition);
    if (tb_shutdown_holders == 0)
    {
        tb_shutdown_forget();
        tb_platform_atomic_size_store(&tb_shutdown_limit, 0);
        result = tb_shutdown_driver_install();
    }
    if (result == TB_SHUTDOWN_OK)
    {
        tb_shutdown_holders += 1;
        tb_platform_atomic_size_store(&tb_shutdown_held, 1);
    }
    tb_mutex_unlock(&tb_shutdown_transition);
    return result;
}

void tb_shutdown_release(void)
{
    tb_mutex_lock(&tb_shutdown_transition);
    TB_ASSERT_MSG(tb_shutdown_holders > 0, "the shutdown interface is not held");
    tb_shutdown_holders -= 1;
    if (tb_shutdown_holders == 0)
    {
        tb_platform_atomic_size_store(&tb_shutdown_held, 0);
        tb_shutdown_driver_remove();
        tb_mutex_lock(&tb_shutdown_lock);
        tb_shutdown_listener_count = 0;
        /* A thread still waiting, against the contract, is let go. */
        tb_condition_wake_all(&tb_shutdown_arrived);
        tb_mutex_unlock(&tb_shutdown_lock);
        tb_shutdown_forget();
    }
    tb_mutex_unlock(&tb_shutdown_transition);
}

tb_shutdown_reason tb_shutdown_requested(void)
{
    return (tb_shutdown_reason)tb_platform_atomic_u32_load(&tb_shutdown_first);
}

size_t tb_shutdown_request_count(void)
{
    return tb_platform_atomic_size_load(&tb_shutdown_count);
}

static bool tb_shutdown_is_held(void)
{
    return tb_platform_atomic_size_load(&tb_shutdown_held) != 0;
}

tb_shutdown_reason tb_shutdown_wait(uint64_t nanoseconds)
{
    const uint64_t start = tb_platform_clock_nanoseconds();
    tb_shutdown_reason reason = TB_SHUTDOWN_NONE;

    TB_ASSERT_MSG(tb_shutdown_is_held(), "the shutdown interface is not held");
    tb_mutex_lock(&tb_shutdown_lock);
    for (;;)
    {
        reason = tb_shutdown_requested();
        if (reason != TB_SHUTDOWN_NONE || !tb_shutdown_is_held())
        {
            break;
        }
        if (nanoseconds == TB_SHUTDOWN_WAIT_FOREVER)
        {
            tb_condition_wait(&tb_shutdown_arrived, &tb_shutdown_lock);
            continue;
        }
        const uint64_t passed = tb_platform_clock_nanoseconds() - start;
        if (passed >= nanoseconds)
        {
            break;
        }
        (void)tb_condition_wait_for(&tb_shutdown_arrived, &tb_shutdown_lock, nanoseconds - passed);
    }
    tb_mutex_unlock(&tb_shutdown_lock);
    return reason;
}

void tb_shutdown_request(tb_shutdown_reason reason)
{
    TB_ASSERT_MSG(reason != TB_SHUTDOWN_NONE, "a request has a reason");
    TB_ASSERT_MSG(tb_shutdown_is_held(), "the shutdown interface is not held");
    tb_shutdown_record(reason);
    tb_shutdown_announce(reason);
}

void tb_shutdown_clear(void)
{
    TB_ASSERT_MSG(tb_shutdown_is_held(), "the shutdown interface is not held");
    tb_shutdown_forget();
}

void tb_shutdown_set_limit(size_t requests)
{
    TB_ASSERT_MSG(tb_shutdown_is_held(), "the shutdown interface is not held");
    tb_platform_atomic_size_store(&tb_shutdown_limit, requests);
}

tb_shutdown_result tb_shutdown_listen(tb_shutdown_listener *listener, void *context)
{
    tb_shutdown_result result = TB_SHUTDOWN_TOO_MANY;

    TB_ASSERT(listener != NULL);
    TB_ASSERT_MSG(tb_shutdown_is_held(), "the shutdown interface is not held");
    tb_mutex_lock(&tb_shutdown_lock);
    if (tb_shutdown_listener_count < TB_SHUTDOWN_LISTENER_LIMIT)
    {
        tb_shutdown_listeners[tb_shutdown_listener_count].listener = listener;
        tb_shutdown_listeners[tb_shutdown_listener_count].context = context;
        tb_shutdown_listener_count += 1;
        result = TB_SHUTDOWN_OK;
    }
    tb_mutex_unlock(&tb_shutdown_lock);
    return result;
}

void tb_shutdown_unlisten(tb_shutdown_listener *listener, void *context)
{
    TB_ASSERT(listener != NULL);
    tb_mutex_lock(&tb_shutdown_lock);
    for (size_t index = 0; index < tb_shutdown_listener_count; index++)
    {
        if (tb_shutdown_listeners[index].listener != listener ||
            tb_shutdown_listeners[index].context != context)
        {
            continue;
        }
        /* The others keep their order: they are told in the order they came. */
        for (size_t next = index + 1; next < tb_shutdown_listener_count; next++)
        {
            tb_shutdown_listeners[next - 1] = tb_shutdown_listeners[next];
        }
        tb_shutdown_listener_count -= 1;
        break;
    }
    tb_mutex_unlock(&tb_shutdown_lock);
}
