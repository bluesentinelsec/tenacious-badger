/* The shutdown driver of Windows, beyond badger/shutdown.h: the console's
 * control handler, which a test calls with events of its own, since a real
 * one would reach every process of the console, and how long it holds its
 * thread after an event that ends the process. */
#ifndef TB_PLATFORM_WIN32_SHUTDOWN_H
#define TB_PLATFORM_WIN32_SHUTDOWN_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdint.h>

/* What the system calls for a console control event, on a thread it makes:
 * CTRL_C_EVENT and the rest. Returns TRUE when the event was taken and the
 * process goes on; FALSE to hand it to the handler registered before this
 * one, the last of which ends the process. */
BOOL WINAPI tb_win32_shutdown_on_control(DWORD type);

/* How long the handler holds its thread after a console is closed, a user
 * logs off or the system shuts down: TB_SHUTDOWN_WINDOWS_GRACE_MILLISECONDS
 * unless a test sets less. Returns what it was. */
uint32_t tb_win32_shutdown_set_grace(uint32_t milliseconds);

#endif
