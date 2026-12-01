/* The terminal driver of Linux and macOS, beyond badger/terminal.h: a
 * terminal opened on descriptors of the caller's choosing, as a test opens
 * one on the pseudo-terminal it made. */
#ifndef TB_PLATFORM_POSIX_TERMINAL_H
#define TB_PLATFORM_POSIX_TERMINAL_H

#include "badger/terminal.h"

/* Open a terminal that reads `input` and writes `output`, which must be
 * descriptors of a terminal that outlive it. As tb_terminal_open(), which
 * opens descriptors 0 and 1 with this. */
tb_terminal_result tb_posix_terminal_open_descriptors(int input, int output,
                                                      const tb_terminal_options *options,
                                                      tb_terminal **terminal,
                                                      tb_terminal_error *error);

#endif
