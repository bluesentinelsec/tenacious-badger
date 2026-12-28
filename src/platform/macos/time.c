/* clock_gettime_nsec_np and kevent64 are Apple functions; request them from the strict C17 headers.
 */
#define _DARWIN_C_SOURCE

#include "badger/fatal.h"
#include "badger/platform.h"

#include "../shared/wait.h"

#include <sys/event.h>
#include <time.h>
#include <unistd.h>

#define TB_MACOS_NANOSECONDS_PER_SECOND UINT64_C(1000000000)

/* The longest sleep that is asked of the system at one time: 31 years. */
#define TB_MACOS_SLEEP_SECONDS_MAX UINT64_C(1000000000)

/* How late a critical timer may wake on a machine that is not busy.
 * tb_platform_wait_until() stays awake for this long before its deadline. */
#define TB_MACOS_TIMER_SLACK_NANOSECONDS UINT64_C(250000)

/* The longest a critical timer is set for at one time. */
#define TB_MACOS_TIMER_NANOSECONDS_MAX (UINT64_C(3600) * TB_MACOS_NANOSECONDS_PER_SECOND)

uint64_t tb_platform_clock_nanoseconds(void)
{
    /* CLOCK_UPTIME_RAW is the counter that mach_absolute_time reads, already
     * converted to nanoseconds. It is never set, and stops while the system
     * is asleep. The function returns zero when it fails. */
    const uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);

    /* coverage-off: the clock exists on every macOS the engine supports */
    if (now == 0)
    {
        tb_fatal_message(
            "platform.time: tb_platform_clock_nanoseconds on macos: clock_gettime_nsec_np "
            "failed\n");
    }
    /* coverage-on */
    return now;
}

int64_t tb_platform_utc_nanoseconds(void)
{
    /* CLOCK_REALTIME is the time of day, already in nanoseconds since 1970.
     * The function returns zero when it fails. */
    const uint64_t now = clock_gettime_nsec_np(CLOCK_REALTIME);

    /* coverage-off: the clock exists on every macOS the engine supports */
    if (now == 0)
    {
        tb_fatal_message("platform.time: tb_platform_utc_nanoseconds on macos: "
                         "clock_gettime_nsec_np failed\n");
    }
    /* coverage-on */
    return (int64_t)now;
}

void tb_platform_sleep(uint64_t nanoseconds)
{
    uint64_t start = 0;
    uint64_t waited = 0;

    if (nanoseconds == 0)
    {
        return;
    }
    start = tb_platform_clock_nanoseconds();
    /* nanosleep counts time as the clock above does, and returns early when
     * a signal interrupts it. The clock says how much is left either way. */
    while (waited < nanoseconds)
    {
        const uint64_t left = nanoseconds - waited;
        struct timespec request = {0};
        uint64_t seconds = left / TB_MACOS_NANOSECONDS_PER_SECOND;
        uint64_t rest = left % TB_MACOS_NANOSECONDS_PER_SECOND;

        if (seconds >= TB_MACOS_SLEEP_SECONDS_MAX)
        {
            seconds = TB_MACOS_SLEEP_SECONDS_MAX;
            rest = 0;
        }
        request.tv_sec = (time_t)seconds;
        request.tv_nsec = (long)rest;
        (void)nanosleep(&request, NULL);
        waited = tb_platform_clock_nanoseconds() - start;
    }
}

/* Sleep by a timer the system does not gather with others, as it does those of
 * nanosleep(), which wake late by up to a quarter of what they are asked. Such
 * timers cost power, so only a wait for a moment uses one. Returns false where
 * the process can have no queue for it. */
static bool tb_macos_sleep_critically(int queue, uint64_t nanoseconds)
{
    const struct kevent64_s timer = {
        .ident = 1,
        .filter = EVFILT_TIMER,
        .flags = EV_ADD | EV_ONESHOT,
        .fflags = NOTE_NSECONDS | NOTE_CRITICAL,
        .data = (int64_t)(nanoseconds < TB_MACOS_TIMER_NANOSECONDS_MAX
                              ? nanoseconds
                              : TB_MACOS_TIMER_NANOSECONDS_MAX),
    };
    struct kevent64_s fired = {0};

    /* A signal ends it early with an error too, and the caller's clock says how
     * much is left. */
    return kevent64(queue, &timer, 1, &fired, 1, 0, NULL) == 1;
}

void tb_platform_wait_until(uint64_t deadline)
{
    uint64_t now = tb_platform_clock_nanoseconds();

    if (deadline > now && deadline - now > TB_MACOS_TIMER_SLACK_NANOSECONDS)
    {
        const int queue = kqueue();
        bool slept = queue >= 0;

        while (slept && deadline > now && deadline - now > TB_MACOS_TIMER_SLACK_NANOSECONDS)
        {
            slept =
                tb_macos_sleep_critically(queue, deadline - now - TB_MACOS_TIMER_SLACK_NANOSECONDS);
            now = tb_platform_clock_nanoseconds();
        }
        if (queue >= 0)
        {
            (void)close(queue);
        }
    }
    /* What is left, all of it where there was no timer. */
    tb_shared_wait_until(deadline, TB_MACOS_TIMER_SLACK_NANOSECONDS);
}
