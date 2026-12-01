/* The terminal driver of Windows, beyond badger/terminal.h: a terminal
 * opened on console handles of the caller's choosing, and the translation of
 * a console's input records, which a test gives records of its own. */
#ifndef TB_PLATFORM_WIN32_TERMINAL_CONSOLE_H
#define TB_PLATFORM_WIN32_TERMINAL_CONSOLE_H

#include "../shared/terminal_driver.h"

#include "badger/terminal.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdbool.h>
#include <stddef.h>

/* What translating records remembers from one batch to the next. */
typedef struct tb_win32_console_input
{
    /* The console sends keys as VT sequences: Alt is in the sequence, and
     * is not added. */
    bool virtual_terminal_input;
    /* The first half of a character beyond U+FFFF, awaiting its second. */
    WCHAR high_surrogate;
    /* The mouse buttons held, as the console's last mouse record said. */
    DWORD buttons;
    /* The console's visible window: its top row in the buffer, for the
     * mouse, and its size, as last reported. */
    SHORT window_top;
    tb_terminal_size size;
    /* The console's output, to ask the window's size on a resize; NULL to
     * take the size the record gives. */
    HANDLE output;
} tb_win32_console_input;

/* Hand the input records to `input`: the characters of keys pressed as
 * bytes for the decoder, and keys without characters, the mouse, focus and
 * resizes as events. Key releases and menu records are dropped. */
void tb_win32_console_translate(tb_win32_console_input *state, const INPUT_RECORD *records,
                                size_t count, const tb_terminal_input *input);

/* Open a terminal on a console's input and output handles, which must
 * outlive it. As tb_terminal_open(), which opens the standard handles with
 * this. */
tb_terminal_result tb_win32_terminal_open_handles(HANDLE input, HANDLE output,
                                                  const tb_terminal_options *options,
                                                  tb_terminal **terminal, tb_terminal_error *error);

/* Put the console's modes back as if the process were ending in raw mode:
 * what the exit, Ctrl, and abort handlers do. */
void tb_win32_terminal_restore_for_exit(void);

#endif
