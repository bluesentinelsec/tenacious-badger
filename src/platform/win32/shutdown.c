/* The shutdown driver of Windows: the console's control handler, which the
 * system calls on a thread of its own for Ctrl+C, Ctrl+Break, a console
 * that is closed, a logoff and a shutdown. That thread is an ordinary one,
 * so it records the request and announces it itself. */
#include "shutdown_win32.h"

#include "../shared/shutdown.h"

#include "badger/platform.h"

#include <stdbool.h>

/* How often the handler looks at the clock while it holds its thread. */
#define TB_WIN32_SHUTDOWN_POLL_NANOSECONDS ((uint64_t)10000000)
#define TB_WIN32_NANOSECONDS_PER_MILLISECOND ((uint64_t)1000000)

/* Whether the driver is installed, and how long the handler holds its
 * thread, in milliseconds: read by the handler's thread. */
static tb_platform_atomic_size tb_win32_shutdown_active;
static tb_platform_atomic_u32 tb_win32_shutdown_grace = {TB_SHUTDOWN_WINDOWS_GRACE_MILLISECONDS};

static tb_shutdown_reason tb_win32_shutdown_reason(DWORD type)
{
    switch (type)
    {
    case CTRL_C_EVENT:
        return TB_SHUTDOWN_INTERRUPT;
    case CTRL_BREAK_EVENT:
        return TB_SHUTDOWN_TERMINATE;
    case CTRL_CLOSE_EVENT:
        return TB_SHUTDOWN_HANGUP;
    case CTRL_LOGOFF_EVENT:
    case CTRL_SHUTDOWN_EVENT:
        return TB_SHUTDOWN_SESSION_END;
    default:
        return TB_SHUTDOWN_NONE;
    }
}

/* Whether the system ends the process once the handler returns, whatever it
 * returns. */
static bool tb_win32_shutdown_ends_process(DWORD type)
{
    return type == CTRL_CLOSE_EVENT || type == CTRL_LOGOFF_EVENT || type == CTRL_SHUTDOWN_EVENT;
}

BOOL WINAPI tb_win32_shutdown_on_control(DWORD type)
{
    const tb_shutdown_reason reason = tb_win32_shutdown_reason(type);

    if (reason == TB_SHUTDOWN_NONE || tb_platform_atomic_size_load(&tb_win32_shutdown_active) == 0)
    {
        return FALSE;
    }
    if (!tb_shutdown_note(reason))
    {
        /* Past the limit: the handlers before this one have it, and the
         * last of them ends the process. */
        return FALSE;
    }
    tb_shutdown_announce(reason);
    if (!tb_win32_shutdown_ends_process(type))
    {
        return TRUE;
    }
    /* The process is ended when this returns. Hold the thread while the
     * program stops and returns from main, which ends the process with a
     * status of its own; then let the handlers before this one run, as a
     * raw terminal's does to put the console back. */
    const uint64_t grace = (uint64_t)tb_platform_atomic_u32_load(&tb_win32_shutdown_grace) *
                           TB_WIN32_NANOSECONDS_PER_MILLISECOND;
    const uint64_t start = tb_platform_clock_nanoseconds();
    while (tb_platform_clock_nanoseconds() - start < grace)
    {
        tb_platform_sleep(TB_WIN32_SHUTDOWN_POLL_NANOSECONDS);
    }
    return FALSE;
}

uint32_t tb_win32_shutdown_set_grace(uint32_t milliseconds)
{
    return tb_platform_atomic_u32_exchange(&tb_win32_shutdown_grace, milliseconds);
}

tb_shutdown_result tb_shutdown_driver_install(void)
{
    tb_platform_atomic_size_store(&tb_win32_shutdown_active, 1);
    if (!SetConsoleCtrlHandler(tb_win32_shutdown_on_control, TRUE))
    {
        /* coverage-off: adding a handler fails only when the system is out of memory */
        tb_platform_atomic_size_store(&tb_win32_shutdown_active, 0);
        return TB_SHUTDOWN_OS_ERROR;
        /* coverage-on */
    }
    return TB_SHUTDOWN_OK;
}

void tb_shutdown_driver_remove(void)
{
    tb_platform_atomic_size_store(&tb_win32_shutdown_active, 0);
    (void)SetConsoleCtrlHandler(tb_win32_shutdown_on_control, FALSE);
}
