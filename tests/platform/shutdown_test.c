/* The shutdown interface, on every platform, with requests the test raises
 * itself through tb_shutdown_request(): what is recorded, who is woken and
 * who is told. The system's own requests, a signal or a console event, are
 * raised by tests/platform/posix/shutdown_test.c and
 * tests/platform/win32/shutdown_test.c. */
#include "badger/shutdown.h"

#include "badger/assert.h"
#include "badger/platform.h"
#include "badger/thread.h"

#include "badger/test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* A wait that is meant to pass with nothing asked. */
#define SHORT_WAIT_NANOSECONDS ((uint64_t)20000000)

/* A held interface starts with nothing asked, and a wait that asks only
 * returns at once: a program's loop begins by running. */
TB_TEST(platform_shutdown, nothing_is_asked_until_something_asks)
{
    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    TB_TEST_EXPECT_UINT(tb_shutdown_requested(), ==, TB_SHUTDOWN_NONE);
    TB_TEST_EXPECT_UINT(tb_shutdown_request_count(), ==, 0);
    TB_TEST_EXPECT_UINT(tb_shutdown_wait(0), ==, TB_SHUTDOWN_NONE);
    tb_shutdown_release();
}

/* The first reason is the one a program acts on, however many follow, and
 * each is counted: a user who interrupts twice is impatient. */
TB_TEST(platform_shutdown, the_first_reason_is_kept_and_every_request_is_counted)
{
    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    tb_shutdown_request(TB_SHUTDOWN_INTERRUPT);
    tb_shutdown_request(TB_SHUTDOWN_TERMINATE);
    TB_TEST_EXPECT_UINT(tb_shutdown_requested(), ==, TB_SHUTDOWN_INTERRUPT);
    TB_TEST_EXPECT_UINT(tb_shutdown_request_count(), ==, 2);
    TB_TEST_EXPECT_UINT(tb_shutdown_wait(TB_SHUTDOWN_WAIT_FOREVER), ==, TB_SHUTDOWN_INTERRUPT);
    tb_shutdown_release();
}

/* A program that hears a request and goes on forgets it, and hears the
 * next one as the first. */
TB_TEST(platform_shutdown, clearing_forgets_the_requests)
{
    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    tb_shutdown_request(TB_SHUTDOWN_HANGUP);
    tb_shutdown_clear();
    TB_TEST_EXPECT_UINT(tb_shutdown_requested(), ==, TB_SHUTDOWN_NONE);
    TB_TEST_EXPECT_UINT(tb_shutdown_request_count(), ==, 0);
    tb_shutdown_request(TB_SHUTDOWN_SESSION_END);
    TB_TEST_EXPECT_UINT(tb_shutdown_requested(), ==, TB_SHUTDOWN_SESSION_END);
    tb_shutdown_release();
}

/* What one holder was asked is not left for the next: a request made
 * before a release is gone, and so is one from before an acquire. */
TB_TEST(platform_shutdown, a_release_leaves_nothing_asked)
{
    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    tb_shutdown_request(TB_SHUTDOWN_REQUESTED);
    tb_shutdown_release();
    TB_TEST_EXPECT_UINT(tb_shutdown_requested(), ==, TB_SHUTDOWN_NONE);
    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    TB_TEST_EXPECT_UINT(tb_shutdown_requested(), ==, TB_SHUTDOWN_NONE);
    TB_TEST_EXPECT_UINT(tb_shutdown_request_count(), ==, 0);
    tb_shutdown_release();
}

/* A library and the program that uses it each hold the interface: the
 * first release leaves it working for the other. */
TB_TEST(platform_shutdown, the_interface_is_held_until_its_last_holder_releases_it)
{
    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    tb_shutdown_release();
    tb_shutdown_request(TB_SHUTDOWN_TERMINATE);
    TB_TEST_EXPECT_UINT(tb_shutdown_requested(), ==, TB_SHUTDOWN_TERMINATE);
    tb_shutdown_release();
    TB_TEST_EXPECT_UINT(tb_shutdown_requested(), ==, TB_SHUTDOWN_NONE);
}

static void release_it(void *context)
{
    (void)context;
    tb_shutdown_release();
}

/* Releasing what is not held would put back handlers that were never
 * saved. */
TB_TEST(platform_shutdown, releasing_what_is_not_held_is_a_contract_violation)
{
    if (!tb_assert_library_enabled())
    {
        TB_TEST_SKIP("the platform adapter was built without assertions");
    }
    TB_TEST_EXPECT_TRAP(release_it, NULL, "the shutdown interface is not held");
}

/* A wait with a time ends when the time has passed, with nothing asked. */
TB_TEST(platform_shutdown, a_wait_ends_when_its_time_has_passed)
{
    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    const uint64_t start = tb_platform_clock_nanoseconds();
    TB_TEST_EXPECT_UINT(tb_shutdown_wait(SHORT_WAIT_NANOSECONDS), ==, TB_SHUTDOWN_NONE);
    TB_TEST_EXPECT_UINT(tb_platform_clock_nanoseconds() - start, >=, SHORT_WAIT_NANOSECONDS);
    tb_shutdown_release();
}

typedef struct waiter
{
    tb_platform_atomic_size started;
    tb_shutdown_reason woken_by;
} waiter;

static void wait_for_a_request(void *argument)
{
    waiter *waiting = (waiter *)argument;
    tb_platform_atomic_size_store(&waiting->started, 1);
    waiting->woken_by = tb_shutdown_wait(TB_SHUTDOWN_WAIT_FOREVER);
}

/* A daemon's main thread waits while its workers work: every thread that
 * waits is woken by one request, and told its reason. */
TB_TEST(platform_shutdown, a_request_wakes_every_thread_that_waits)
{
    waiter waiters[3] = TB_ZERO;
    tb_thread threads[3] = TB_ZERO;

    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    for (size_t index = 0; index < 3; index++)
    {
        tb_thread_create(&threads[index], wait_for_a_request, &waiters[index]);
    }
    for (size_t index = 0; index < 3; index++)
    {
        while (tb_platform_atomic_size_load(&waiters[index].started) == 0)
        {
            tb_thread_yield();
        }
    }
    tb_shutdown_request(TB_SHUTDOWN_TERMINATE);
    for (size_t index = 0; index < 3; index++)
    {
        tb_thread_join(&threads[index]);
        TB_TEST_EXPECT_UINT(waiters[index].woken_by, ==, TB_SHUTDOWN_TERMINATE);
    }
    tb_shutdown_release();
}

typedef struct heard
{
    size_t calls;
    tb_shutdown_reason last;
    size_t *order;   /* Shared by the listeners of one case. */
    size_t heard_at; /* The value of *order when this one was called. */
} heard;

static void hear(tb_shutdown_reason reason, void *context)
{
    heard *listener = (heard *)context;
    listener->calls += 1;
    listener->last = reason;
    if (listener->order != NULL)
    {
        *listener->order += 1;
        listener->heard_at = *listener->order;
    }
}

/* Listeners are how a request reaches what cannot ask: each is told every
 * request, with its reason, in the order they were added, before
 * tb_shutdown_request() returns. */
TB_TEST(platform_shutdown, listeners_are_told_each_request_in_the_order_they_were_added)
{
    size_t order = 0;
    heard first = {.order = &order};
    heard second = {.order = &order};

    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    TB_TEST_REQUIRE_UINT(tb_shutdown_listen(hear, &first), ==, TB_SHUTDOWN_OK);
    TB_TEST_REQUIRE_UINT(tb_shutdown_listen(hear, &second), ==, TB_SHUTDOWN_OK);
    tb_shutdown_request(TB_SHUTDOWN_INTERRUPT);
    TB_TEST_EXPECT_UINT(first.calls, ==, 1);
    TB_TEST_EXPECT_UINT(first.last, ==, TB_SHUTDOWN_INTERRUPT);
    TB_TEST_EXPECT_UINT(first.heard_at, ==, 1);
    TB_TEST_EXPECT_UINT(second.heard_at, ==, 2);
    tb_shutdown_request(TB_SHUTDOWN_HANGUP);
    TB_TEST_EXPECT_UINT(first.calls, ==, 2);
    TB_TEST_EXPECT_UINT(second.last, ==, TB_SHUTDOWN_HANGUP);
    tb_shutdown_release();
}

/* A listener that was removed is not called again, the others still are,
 * and removing one that is not listening does nothing. */
TB_TEST(platform_shutdown, a_listener_removed_is_told_nothing_more)
{
    heard first = {0};
    heard second = {0};

    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    TB_TEST_REQUIRE_UINT(tb_shutdown_listen(hear, &first), ==, TB_SHUTDOWN_OK);
    TB_TEST_REQUIRE_UINT(tb_shutdown_listen(hear, &second), ==, TB_SHUTDOWN_OK);
    tb_shutdown_unlisten(hear, &first);
    tb_shutdown_unlisten(hear, &first);
    tb_shutdown_request(TB_SHUTDOWN_TERMINATE);
    TB_TEST_EXPECT_UINT(first.calls, ==, 0);
    TB_TEST_EXPECT_UINT(second.calls, ==, 1);
    tb_shutdown_release();
}

/* The table of listeners is fixed: one too many is refused and told
 * nothing, and the last release empties the table for the next holder. */
TB_TEST(platform_shutdown, one_listener_too_many_is_refused)
{
    heard listeners[TB_SHUTDOWN_LISTENER_LIMIT + 1] = TB_ZERO;

    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    for (size_t index = 0; index < TB_SHUTDOWN_LISTENER_LIMIT; index++)
    {
        TB_TEST_REQUIRE_UINT(tb_shutdown_listen(hear, &listeners[index]), ==, TB_SHUTDOWN_OK);
    }
    TB_TEST_EXPECT_UINT(tb_shutdown_listen(hear, &listeners[TB_SHUTDOWN_LISTENER_LIMIT]), ==,
                        TB_SHUTDOWN_TOO_MANY);
    tb_shutdown_request(TB_SHUTDOWN_REQUESTED);
    TB_TEST_EXPECT_UINT(listeners[TB_SHUTDOWN_LISTENER_LIMIT - 1].calls, ==, 1);
    TB_TEST_EXPECT_UINT(listeners[TB_SHUTDOWN_LISTENER_LIMIT].calls, ==, 0);
    tb_shutdown_release();

    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    tb_shutdown_request(TB_SHUTDOWN_REQUESTED);
    TB_TEST_EXPECT_UINT(listeners[0].calls, ==, 1);
    tb_shutdown_release();
}

/* A program's own request is never given to the system, whatever the
 * limit: only the system's requests count toward it. */
TB_TEST(platform_shutdown, a_program_asking_itself_is_never_past_the_limit)
{
    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    tb_shutdown_set_limit(1);
    tb_shutdown_request(TB_SHUTDOWN_REQUESTED);
    tb_shutdown_request(TB_SHUTDOWN_REQUESTED);
    tb_shutdown_request(TB_SHUTDOWN_REQUESTED);
    TB_TEST_EXPECT_UINT(tb_shutdown_request_count(), ==, 3);
    tb_shutdown_release();
}
