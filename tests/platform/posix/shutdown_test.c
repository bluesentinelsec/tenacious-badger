#if !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#define _DARWIN_C_SOURCE
/* The shutdown driver of Linux and macOS, with signals the test raises at
 * its own process: each is recorded and told with its reason in place of
 * ending the process, and the handlers that were there are kept, called on
 * past the limit, and put back. */
#include "badger/shutdown.h"

#include "badger/platform.h"

#include "badger/test.h"

#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* How long a case waits for the driver's thread to tell a listener. */
#define PATIENCE_NANOSECONDS ((uint64_t)5000000000)
#define STEP_NANOSECONDS ((uint64_t)1000000)

typedef struct told
{
    tb_platform_atomic_size calls;
    tb_platform_atomic_u32 reason;
} told;

static void tell(tb_shutdown_reason reason, void *context)
{
    told *listener = (told *)context;
    tb_platform_atomic_u32_store(&listener->reason, (uint32_t)reason);
    (void)tb_platform_atomic_size_add(&listener->calls, 1);
}

/* Wait for the driver's thread to have called a listener `calls` times. */
static bool told_times(const told *listener, size_t calls)
{
    const uint64_t start = tb_platform_clock_nanoseconds();
    while (tb_platform_atomic_size_load(&listener->calls) < calls)
    {
        if (tb_platform_clock_nanoseconds() - start > PATIENCE_NANOSECONDS)
        {
            return false;
        }
        tb_platform_sleep(STEP_NANOSECONDS);
    }
    return true;
}

/* The signals the interface catches. A test's process may have been started
 * with one ignored, as a shell starts a job in the background: each case
 * gives them the default first, and puts back what they had. */
static const int caught_signals[] = {SIGINT, SIGTERM, SIGHUP};
#define CAUGHT_SIGNAL_COUNT (sizeof(caught_signals) / sizeof(caught_signals[0]))

static void make_default(struct sigaction saved[CAUGHT_SIGNAL_COUNT])
{
    struct sigaction standard = TB_ZERO;
    standard.sa_handler = SIG_DFL;
    (void)sigemptyset(&standard.sa_mask);
    for (size_t index = 0; index < CAUGHT_SIGNAL_COUNT; index++)
    {
        (void)sigaction(caught_signals[index], &standard, &saved[index]);
    }
}

static void put_back(const struct sigaction saved[CAUGHT_SIGNAL_COUNT])
{
    for (size_t index = 0; index < CAUGHT_SIGNAL_COUNT; index++)
    {
        (void)sigaction(caught_signals[index], &saved[index], NULL);
    }
}

static bool handler_is_default(int number)
{
    struct sigaction current = TB_ZERO;
    return sigaction(number, NULL, &current) == 0 && (current.sa_flags & SA_SIGINFO) == 0 &&
           current.sa_handler == SIG_DFL;
}

/* Each signal that asks a program to stop is recorded by the time raise()
 * returns, which is what a loop asks, and told to a listener from the
 * driver's thread, never from the handler; the process is not ended. */
TB_TEST(platform_shutdown_posix, each_signal_is_recorded_and_told_with_its_reason)
{
    static const struct
    {
        int number;
        tb_shutdown_reason reason;
    } rows[] = {
        {SIGINT, TB_SHUTDOWN_INTERRUPT},
        {SIGTERM, TB_SHUTDOWN_TERMINATE},
        {SIGHUP, TB_SHUTDOWN_HANGUP},
    };

    struct sigaction saved[CAUGHT_SIGNAL_COUNT] = TB_ZERO;

    make_default(saved);
    for (size_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row++)
    {
        told listener = TB_ZERO;
        TB_TEST_CONTEXT("signal %d", rows[row].number);
        TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
        TB_TEST_REQUIRE_UINT(tb_shutdown_listen(tell, &listener), ==, TB_SHUTDOWN_OK);
        TB_TEST_REQUIRE(raise(rows[row].number) == 0);
        TB_TEST_EXPECT_UINT(tb_shutdown_requested(), ==, rows[row].reason);
        TB_TEST_EXPECT_UINT(tb_shutdown_request_count(), ==, 1);
        TB_TEST_EXPECT_UINT(tb_shutdown_wait(PATIENCE_NANOSECONDS), ==, rows[row].reason);
        TB_TEST_EXPECT(told_times(&listener, 1));
        TB_TEST_EXPECT_UINT(tb_platform_atomic_u32_load(&listener.reason), ==, rows[row].reason);
        tb_shutdown_release();
    }
    put_back(saved);
}

/* Releasing gives each signal back what it had: here the default, which a
 * later signal would end the process by. */
TB_TEST(platform_shutdown_posix, releasing_puts_the_handlers_back)
{
    struct sigaction saved[CAUGHT_SIGNAL_COUNT] = TB_ZERO;

    make_default(saved);
    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    TB_TEST_EXPECT(!handler_is_default(SIGINT) && !handler_is_default(SIGTERM) &&
                   !handler_is_default(SIGHUP));
    tb_shutdown_release();
    TB_TEST_EXPECT(handler_is_default(SIGINT) && handler_is_default(SIGTERM) &&
                   handler_is_default(SIGHUP));
    put_back(saved);
}

/* A program started under nohup has SIGHUP ignored, and means it: the
 * interface leaves an ignored signal ignored, and hears nothing of it. */
TB_TEST(platform_shutdown_posix, an_ignored_signal_stays_ignored)
{
    struct sigaction ignore = TB_ZERO;
    struct sigaction before = TB_ZERO;
    struct sigaction during = TB_ZERO;

    ignore.sa_handler = SIG_IGN;
    (void)sigemptyset(&ignore.sa_mask);
    TB_TEST_REQUIRE(sigaction(SIGHUP, &ignore, &before) == 0);
    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    TB_TEST_REQUIRE(sigaction(SIGHUP, NULL, &during) == 0);
    TB_TEST_EXPECT(during.sa_handler == SIG_IGN);
    TB_TEST_REQUIRE(raise(SIGHUP) == 0);
    TB_TEST_EXPECT_UINT(tb_shutdown_requested(), ==, TB_SHUTDOWN_NONE);
    tb_shutdown_release();
    TB_TEST_REQUIRE(sigaction(SIGHUP, NULL, &during) == 0);
    TB_TEST_EXPECT(during.sa_handler == SIG_IGN);
    TB_TEST_REQUIRE(sigaction(SIGHUP, &before, NULL) == 0);
}

static tb_platform_atomic_size earlier_handler_calls;

static void earlier_handler(int number)
{
    (void)number;
    (void)tb_platform_atomic_size_add(&earlier_handler_calls, 1);
}

/* With a limit of one, the first request asks and the second is given back
 * to the handler that was there before the interface was acquired: the way
 * out of a program that does not stop. Here that handler is the test's own,
 * where a program would have the default, which ends it. */
TB_TEST(platform_shutdown_posix, a_request_past_the_limit_goes_to_the_handler_that_was_there)
{
    struct sigaction earlier = TB_ZERO;
    struct sigaction before = TB_ZERO;
    struct sigaction after = TB_ZERO;

    earlier.sa_handler = earlier_handler;
    (void)sigemptyset(&earlier.sa_mask);
    tb_platform_atomic_size_store(&earlier_handler_calls, 0);
    TB_TEST_REQUIRE(sigaction(SIGTERM, &earlier, &before) == 0);
    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    tb_shutdown_set_limit(1);

    TB_TEST_REQUIRE(raise(SIGTERM) == 0);
    TB_TEST_EXPECT_UINT(tb_shutdown_request_count(), ==, 1);
    TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&earlier_handler_calls), ==, 0);

    TB_TEST_REQUIRE(raise(SIGTERM) == 0);
    TB_TEST_EXPECT_UINT(tb_shutdown_request_count(), ==, 1);
    TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&earlier_handler_calls), ==, 1);

    tb_shutdown_release();
    /* The earlier handler is the one installed, by the handing back or by
     * the release. */
    TB_TEST_REQUIRE(sigaction(SIGTERM, NULL, &after) == 0);
    TB_TEST_EXPECT(after.sa_handler == earlier_handler);
    TB_TEST_REQUIRE(sigaction(SIGTERM, &before, NULL) == 0);
}

/* A handler installed over the interface's, as a raw terminal's is, keeps
 * the interface's as the one it calls on. The interface leaves that
 * handler alone when it is released, and when its own is then called on,
 * it passes the signal to the handler it replaced, as though it had never
 * been there. */
TB_TEST(platform_shutdown_posix, a_handler_installed_since_is_left_and_called_on_through)
{
    struct sigaction earlier = TB_ZERO;
    struct sigaction before = TB_ZERO;
    struct sigaction ours = TB_ZERO;
    struct sigaction later = TB_ZERO;
    struct sigaction current = TB_ZERO;

    earlier.sa_handler = earlier_handler;
    (void)sigemptyset(&earlier.sa_mask);
    tb_platform_atomic_size_store(&earlier_handler_calls, 0);
    TB_TEST_REQUIRE(sigaction(SIGTERM, &earlier, &before) == 0);
    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);

    /* Another handler takes the interface's place, keeping it. */
    later.sa_handler = SIG_IGN;
    (void)sigemptyset(&later.sa_mask);
    TB_TEST_REQUIRE(sigaction(SIGTERM, &later, &ours) == 0);
    tb_shutdown_release();
    TB_TEST_REQUIRE(sigaction(SIGTERM, NULL, &current) == 0);
    TB_TEST_EXPECT(current.sa_handler == SIG_IGN);

    /* It calls on the interface's handler, as a chain does. */
    TB_TEST_REQUIRE(sigaction(SIGTERM, &ours, NULL) == 0);
    TB_TEST_REQUIRE(raise(SIGTERM) == 0);
    TB_TEST_EXPECT_UINT(tb_platform_atomic_size_load(&earlier_handler_calls), ==, 1);
    TB_TEST_EXPECT_UINT(tb_shutdown_requested(), ==, TB_SHUTDOWN_NONE);
    TB_TEST_REQUIRE(sigaction(SIGTERM, &before, NULL) == 0);
}
