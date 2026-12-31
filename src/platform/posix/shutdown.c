#if !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#define _DARWIN_C_SOURCE
/* The shutdown driver of Linux and macOS: SIGINT, SIGTERM and SIGHUP, each
 * caught by a handler that records the request in atomics and writes one
 * byte to a pipe, and a thread that reads the pipe and announces the
 * request, since a handler may neither lock nor call a listener. */
#include "../shared/shutdown.h"

#include "badger/platform.h"
#include "badger/thread.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <unistd.h>

/* The signals that ask a program to stop, and the reason each one is. */
static const int tb_posix_shutdown_signals[] = {SIGINT, SIGTERM, SIGHUP};
static const tb_shutdown_reason tb_posix_shutdown_reasons[] = {
    TB_SHUTDOWN_INTERRUPT, TB_SHUTDOWN_TERMINATE, TB_SHUTDOWN_HANGUP};
#define TB_POSIX_SHUTDOWN_SIGNAL_COUNT                                                             \
    (sizeof(tb_posix_shutdown_signals) / sizeof(tb_posix_shutdown_signals[0]))

/* The byte that tells the thread to end. A reason is never zero. */
#define TB_POSIX_SHUTDOWN_STOP ((unsigned char)TB_SHUTDOWN_NONE)

/* Bytes the thread reads at a time. */
#define TB_POSIX_SHUTDOWN_READ_SIZE 16

/* The handler that each signal had, and whether ours replaced it: a signal
 * that was ignored is left ignored. */
static struct sigaction tb_posix_shutdown_previous[TB_POSIX_SHUTDOWN_SIGNAL_COUNT];
static bool tb_posix_shutdown_caught[TB_POSIX_SHUTDOWN_SIGNAL_COUNT];

/* Whether the driver is installed: read by the handler, which may outlive
 * it as the handler another one calls on. */
static tb_platform_atomic_size tb_posix_shutdown_active;

/* The pipe from the handler to the thread. It is made once and kept for
 * the life of the process, so that a handler that runs as the driver is
 * removed never writes to a descriptor that was closed and given to
 * something else. */
static int tb_posix_shutdown_pipe[2] = {-1, -1};
static tb_thread tb_posix_shutdown_thread;

/* ---------------------------------------------------------------------------
 * The handler: only async-signal-safe calls.
 * ------------------------------------------------------------------------- */

static size_t tb_posix_shutdown_signal_index(int number)
{
    for (size_t index = 0; index < TB_POSIX_SHUTDOWN_SIGNAL_COUNT; index++)
    {
        if (tb_posix_shutdown_signals[index] == number)
        {
            return index;
        }
    }
    return TB_POSIX_SHUTDOWN_SIGNAL_COUNT;
}

/* Give a signal back to the handler that was there before, which gets it
 * once this handler has returned: unless a program set one, it ends the
 * process. */
static void tb_posix_shutdown_give_back(int number, size_t index)
{
    (void)sigaction(number, &tb_posix_shutdown_previous[index], NULL);
    (void)raise(number);
}

static void tb_posix_shutdown_on_signal(int number, siginfo_t *information, void *context)
{
    const int saved_errno = errno;
    const size_t index = tb_posix_shutdown_signal_index(number);

    (void)information;
    (void)context;
    if (index < TB_POSIX_SHUTDOWN_SIGNAL_COUNT)
    {
        const tb_shutdown_reason reason = tb_posix_shutdown_reasons[index];
        if (tb_platform_atomic_size_load(&tb_posix_shutdown_active) == 0 ||
            !tb_shutdown_note(reason))
        {
            tb_posix_shutdown_give_back(number, index);
        }
        else
        {
            /* A full pipe loses the announcement and keeps the record:
             * tb_shutdown_requested() answers either way. */
            const unsigned char byte = (unsigned char)reason;
            const ssize_t written = write(tb_posix_shutdown_pipe[1], &byte, 1);
            (void)written;
        }
    }
    errno = saved_errno;
}

/* ---------------------------------------------------------------------------
 * The thread that announces what the handler recorded.
 * ------------------------------------------------------------------------- */

static void tb_posix_shutdown_watch(void *argument)
{
    (void)argument;
    for (;;)
    {
        struct pollfd waited = {0};
        unsigned char bytes[TB_POSIX_SHUTDOWN_READ_SIZE] = {0};

        waited.fd = tb_posix_shutdown_pipe[0];
        waited.events = POLLIN;
        if (poll(&waited, 1, -1) < 0 && errno != EINTR)
        {
            /* coverage-off: poll fails on an open pipe only when the system
             * is out of memory; requests are still recorded, and asked for */
            return;
            /* coverage-on */
        }
        const ssize_t count = read(tb_posix_shutdown_pipe[0], bytes, sizeof(bytes));
        for (ssize_t index = 0; index < count; index++)
        {
            if (bytes[index] == TB_POSIX_SHUTDOWN_STOP)
            {
                return;
            }
            tb_shutdown_announce((tb_shutdown_reason)bytes[index]);
        }
    }
}

/* ---------------------------------------------------------------------------
 * The driver.
 * ------------------------------------------------------------------------- */

static bool tb_posix_shutdown_set_flags(int descriptor)
{
    const int flags = fcntl(descriptor, F_GETFL);
    return flags >= 0 && fcntl(descriptor, F_SETFL, flags | O_NONBLOCK) == 0 &&
           fcntl(descriptor, F_SETFD, FD_CLOEXEC) == 0;
}

static bool tb_posix_shutdown_make_pipe(void)
{
    int made[2] = {-1, -1};

    if (tb_posix_shutdown_pipe[0] >= 0)
    {
        return true;
    }
    if (pipe(made) != 0)
    {
        return false;
    }
    if (!tb_posix_shutdown_set_flags(made[0]) || !tb_posix_shutdown_set_flags(made[1]))
    {
        /* coverage-off: fcntl fails on a new pipe only for a bad descriptor */
        (void)close(made[0]);
        (void)close(made[1]);
        return false;
        /* coverage-on */
    }
    tb_posix_shutdown_pipe[0] = made[0];
    tb_posix_shutdown_pipe[1] = made[1];
    return true;
}

/* Take out what an earlier installation left in the pipe. */
static void tb_posix_shutdown_drain(void)
{
    unsigned char bytes[TB_POSIX_SHUTDOWN_READ_SIZE] = {0};
    while (read(tb_posix_shutdown_pipe[0], bytes, sizeof(bytes)) > 0)
    {
    }
}

static bool tb_posix_shutdown_handler_is_ours(int number)
{
    struct sigaction current = TB_ZERO;
    if (sigaction(number, NULL, &current) != 0)
    {
        return false;
    }
    return (current.sa_flags & SA_SIGINFO) != 0 &&
           current.sa_sigaction == tb_posix_shutdown_on_signal;
}

static bool tb_posix_shutdown_is_ignored(int number)
{
    struct sigaction current = TB_ZERO;
    if (sigaction(number, NULL, &current) != 0)
    {
        return false;
    }
    return (current.sa_flags & SA_SIGINFO) == 0 && current.sa_handler == SIG_IGN;
}

/* Give each signal back the handler it had, unless another has replaced
 * ours since: that one keeps ours as the handler it calls on, and ours
 * gives the signal back when the driver is not installed. */
static void tb_posix_shutdown_release_signals(void)
{
    for (size_t index = 0; index < TB_POSIX_SHUTDOWN_SIGNAL_COUNT; index++)
    {
        const int number = tb_posix_shutdown_signals[index];
        if (tb_posix_shutdown_caught[index] && tb_posix_shutdown_handler_is_ours(number))
        {
            (void)sigaction(number, &tb_posix_shutdown_previous[index], NULL);
        }
        tb_posix_shutdown_caught[index] = false;
    }
}

tb_shutdown_result tb_shutdown_driver_install(void)
{
    struct sigaction action = TB_ZERO;

    if (!tb_posix_shutdown_make_pipe())
    {
        return TB_SHUTDOWN_NO_MEMORY;
    }
    tb_posix_shutdown_drain();
    action.sa_sigaction = tb_posix_shutdown_on_signal;
    /* A call the signal interrupts is started again: the program goes on,
     * so nothing of it should fail because it was asked to stop. */
    action.sa_flags = SA_SIGINFO | SA_RESTART;
    (void)sigemptyset(&action.sa_mask);
    tb_platform_atomic_size_store(&tb_posix_shutdown_active, 1);
    for (size_t index = 0; index < TB_POSIX_SHUTDOWN_SIGNAL_COUNT; index++)
    {
        const int number = tb_posix_shutdown_signals[index];
        if (tb_posix_shutdown_is_ignored(number))
        {
            continue;
        }
        if (sigaction(number, &action, &tb_posix_shutdown_previous[index]) != 0)
        {
            /* coverage-off: sigaction fails only for a signal that is not one */
            tb_platform_atomic_size_store(&tb_posix_shutdown_active, 0);
            tb_posix_shutdown_release_signals();
            return TB_SHUTDOWN_OS_ERROR;
            /* coverage-on */
        }
        tb_posix_shutdown_caught[index] = true;
    }
    tb_thread_create(&tb_posix_shutdown_thread, tb_posix_shutdown_watch, NULL);
    return TB_SHUTDOWN_OK;
}

void tb_shutdown_driver_remove(void)
{
    const unsigned char stop = TB_POSIX_SHUTDOWN_STOP;

    tb_platform_atomic_size_store(&tb_posix_shutdown_active, 0);
    tb_posix_shutdown_release_signals();
    /* The pipe has room unless thousands of requests wait in it, and the
     * thread is emptying it. */
    while (write(tb_posix_shutdown_pipe[1], &stop, 1) != 1)
    {
        tb_thread_yield();
    }
    tb_thread_join(&tb_posix_shutdown_thread);
}
