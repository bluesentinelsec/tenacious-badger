/* The shutdown driver of Windows, with console control events the test
 * gives the handler itself: a real one would reach every process of the
 * console the tests run in. Each event is recorded and told with its
 * reason; those that end the process hold the handler's thread first. */
#include "shutdown_win32.h"

#include "badger/platform.h"
#include "badger/shutdown.h"

#include "badger/test.h"

#include <stddef.h>
#include <stdint.h>

/* How long the handler holds its thread in these cases, in place of the
 * four seconds a program is given. */
#define TEST_GRACE_MILLISECONDS 30u
#define NANOSECONDS_PER_MILLISECOND ((uint64_t)1000000)

typedef struct told
{
    size_t calls;
    tb_shutdown_reason reason;
} told;

static void tell(tb_shutdown_reason reason, void *context)
{
    told *listener = (told *)context;
    listener->calls += 1;
    listener->reason = reason;
}

/* Ctrl+C and Ctrl+Break are taken: the handler says so, which keeps the
 * system from ending the process, and the request is recorded and told
 * before it returns. */
TB_TEST(platform_shutdown_win32, an_interrupt_and_a_break_are_taken_and_told)
{
    static const struct
    {
        DWORD type;
        tb_shutdown_reason reason;
    } rows[] = {
        {CTRL_C_EVENT, TB_SHUTDOWN_INTERRUPT},
        {CTRL_BREAK_EVENT, TB_SHUTDOWN_TERMINATE},
    };

    for (size_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row++)
    {
        told listener = {0};
        TB_TEST_CONTEXT("event %lu", (unsigned long)rows[row].type);
        TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
        TB_TEST_REQUIRE_UINT(tb_shutdown_listen(tell, &listener), ==, TB_SHUTDOWN_OK);
        TB_TEST_EXPECT(tb_win32_shutdown_on_control(rows[row].type) == TRUE);
        TB_TEST_EXPECT_UINT(tb_shutdown_requested(), ==, rows[row].reason);
        TB_TEST_EXPECT_UINT(tb_shutdown_wait(0), ==, rows[row].reason);
        TB_TEST_EXPECT_UINT(listener.calls, ==, 1);
        TB_TEST_EXPECT_UINT(listener.reason, ==, rows[row].reason);
        tb_shutdown_release();
    }
}

/* Windows ends the process when the handler of a close, a logoff or a
 * shutdown returns. The handler tells the program at once, holds its thread
 * for the grace the program stops in, and then hands the event to the
 * handlers before it, which a raw terminal's is: it returns FALSE. */
TB_TEST(platform_shutdown_win32, an_event_that_ends_the_process_is_told_then_held_then_handed_on)
{
    static const struct
    {
        DWORD type;
        tb_shutdown_reason reason;
    } rows[] = {
        {CTRL_CLOSE_EVENT, TB_SHUTDOWN_HANGUP},
        {CTRL_LOGOFF_EVENT, TB_SHUTDOWN_SESSION_END},
        {CTRL_SHUTDOWN_EVENT, TB_SHUTDOWN_SESSION_END},
    };
    const uint32_t grace = tb_win32_shutdown_set_grace(TEST_GRACE_MILLISECONDS);

    TB_TEST_EXPECT_UINT(grace, ==, TB_SHUTDOWN_WINDOWS_GRACE_MILLISECONDS);
    for (size_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row++)
    {
        told listener = {0};
        TB_TEST_CONTEXT("event %lu", (unsigned long)rows[row].type);
        TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
        TB_TEST_REQUIRE_UINT(tb_shutdown_listen(tell, &listener), ==, TB_SHUTDOWN_OK);
        const uint64_t start = tb_platform_clock_nanoseconds();
        TB_TEST_EXPECT(tb_win32_shutdown_on_control(rows[row].type) == FALSE);
        TB_TEST_EXPECT_UINT(tb_platform_clock_nanoseconds() - start, >=,
                            TEST_GRACE_MILLISECONDS * NANOSECONDS_PER_MILLISECOND);
        TB_TEST_EXPECT_UINT(tb_shutdown_requested(), ==, rows[row].reason);
        TB_TEST_EXPECT_UINT(listener.calls, ==, 1);
        tb_shutdown_release();
    }
    (void)tb_win32_shutdown_set_grace(grace);
}

/* With a limit of one, the first Ctrl+C asks and the second is handed to
 * the handlers before this one, the last of which ends the process: the
 * way out of a program that does not stop. */
TB_TEST(platform_shutdown_win32, an_event_past_the_limit_is_handed_on)
{
    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    tb_shutdown_set_limit(1);
    TB_TEST_EXPECT(tb_win32_shutdown_on_control(CTRL_C_EVENT) == TRUE);
    TB_TEST_EXPECT(tb_win32_shutdown_on_control(CTRL_C_EVENT) == FALSE);
    TB_TEST_EXPECT_UINT(tb_shutdown_request_count(), ==, 1);
    tb_shutdown_release();
}

/* A handler the system still calls after the interface was released, or
 * for an event that is none of these, takes nothing and records nothing. */
TB_TEST(platform_shutdown_win32, an_event_is_handed_on_when_the_interface_is_not_held)
{
    TB_TEST_EXPECT(tb_win32_shutdown_on_control(CTRL_C_EVENT) == FALSE);
    TB_TEST_EXPECT_UINT(tb_shutdown_requested(), ==, TB_SHUTDOWN_NONE);
    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    TB_TEST_EXPECT(tb_win32_shutdown_on_control(0xFFFFu) == FALSE);
    TB_TEST_EXPECT_UINT(tb_shutdown_requested(), ==, TB_SHUTDOWN_NONE);
    tb_shutdown_release();
}
