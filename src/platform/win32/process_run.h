/* Private to the Windows adapter, and to its tests: the command line that
 * CreateProcessW is given for a program and its arguments. */
#ifndef TB_WIN32_PROCESS_RUN_H
#define TB_WIN32_PROCESS_RUN_H

#include <stdbool.h>
#include <stddef.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

/* The command line, from malloc, that CommandLineToArgvW and the C runtime
 * split back into `program` then each of `arguments`, exactly: each quoted
 * when it is empty or holds a space, a tab, a newline or a quote, with the
 * backslashes before a quote, or before the closing quote, doubled, and each
 * quote escaped. NULL when the system is out of memory or the result would
 * exceed the 32767 characters a command line may hold. */
WCHAR *tb_win32_command_line(const WCHAR *program, const WCHAR *const *arguments, size_t count);

#endif
