#include "badger/terminal.h"

#include "not_implemented.h"

/* Standard C has no terminals: whether a stream is one, and how its modes
 * change, is each system's own. A virtual terminal needs no system, and is
 * the runtime's on every platform. */

bool tb_terminal_stream_is_terminal(tb_terminal_stream stream)
{
    (void)stream;
    tb_default_not_implemented("platform.terminal", "tb_terminal_stream_is_terminal");
}

tb_terminal_result tb_terminal_open(const tb_terminal_options *options, tb_terminal **terminal,
                                    tb_terminal_error *error)
{
    (void)options;
    (void)terminal;
    (void)error;
    tb_default_not_implemented("platform.terminal", "tb_terminal_open");
}
