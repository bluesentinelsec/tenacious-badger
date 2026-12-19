/* Private to Win32 windowing: the clipboard, and what it needs of the
 * window system. */
#ifndef TB_WIN32_WINDOW_CLIPBOARD_H
#define TB_WIN32_WINDOW_CLIPBOARD_H

#include "../shared/window.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

/* The Win32 clipboard, for tb_window_system::clipboard. */
extern const tb_clipboard_ops tb_win32_clipboard_ops;

/* The window the clipboard is opened for, which Windows names as the
 * clipboard's owner: the window system's hidden window, which lives as long
 * as the window system does. Defined with the window system. */
HWND tb_win32_clipboard_owner(const tb_window_system *system);

/* A copy of clipboard text as UTF-8, with a NUL after it: `units` code
 * units of UTF-16, up to the first NUL among them, with a surrogate that
 * has no partner read as U+FFFD, which Windows lets a program put there.
 * From tb_malloc(). */
char *tb_win32_clipboard_narrow(const wchar_t *text, size_t units, size_t *length);

#endif
