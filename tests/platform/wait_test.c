/* The wait every platform's tb_platform_wait_until() ends with: it never returns early. */
#include "platform/shared/wait.h"

#include "badger/platform.h"
#include "badger/test.h"

#define MILLISECOND UINT64_C(1000000)

/* Asleep for the most of a wait longer than the slack, and then watching the clock. */
TB_TEST(platform_shared_wait, a_wait_ends_at_its_deadline_and_not_before)
{
    const uint64_t deadline = tb_platform_clock_nanoseconds() + 5 * MILLISECOND;

    tb_shared_wait_until(deadline, MILLISECOND);
    TB_TEST_EXPECT_UINT(tb_platform_clock_nanoseconds(), >=, deadline);
}

/* All of a wait no longer than the slack is spent watching the clock. */
TB_TEST(platform_shared_wait, a_wait_within_the_slack_ends_at_its_deadline)
{
    const uint64_t deadline = tb_platform_clock_nanoseconds() + MILLISECOND;

    tb_shared_wait_until(deadline, 2 * MILLISECOND);
    TB_TEST_EXPECT_UINT(tb_platform_clock_nanoseconds(), >=, deadline);
}
