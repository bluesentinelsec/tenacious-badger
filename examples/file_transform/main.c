/* file_transform: a file transformation utility, the reference application
 * of the console profile (library benchmark F).
 *
 * This file is all that the process is to the program: its arguments, its
 * standard streams, and what asks it to stop. What the program does is in
 * transform.c, which is given these and nothing else of the process, so
 * that tests.c runs the same program on streams in memory. */
#include "transform.h"

#include "badger/cancel.h"
#include "badger/fmt.h"
#include "badger/process.h"
#include "badger/shutdown.h"
#include "badger/stream.h"

int main(int count, char **values)
{
    tb_arguments arguments = TB_ARGUMENTS_INIT;
    tb_stream input = {0};
    tb_stream output = {0};
    tb_cancel *cancel = NULL;
    ft_application application = {0};
    int status = FT_FAILED;

    if (!tb_process_get_arguments(count, values, &arguments))
    {
        (void)tb_fmt_print_error(FT_PROGRAM_NAME ": error: the command line could not be read\n");
        return FT_FAILED;
    }
    tb_stream_open_standard(TB_STREAM_STANDARD_INPUT, &input);
    tb_stream_open_standard(TB_STREAM_STANDARD_OUTPUT, &output);
    /* Ctrl+C, a request to terminate and a closed terminal cancel the token,
     * which every copy asks between blocks; a second request ends a program
     * that has not stopped. Without the token the program still runs: it is
     * then ended where it stands, as any program is. */
    const tb_shutdown_result listening = tb_cancel_create_for_shutdown(NULL, &cancel);
    if (listening != TB_SHUTDOWN_OK)
    {
        (void)tb_fmt_print_error(FT_PROGRAM_NAME
                                 ": warning: an interrupt will not be handled cleanly: %s\n",
                                 tb_shutdown_result_name(listening));
    }

    application.input = &input;
    application.output = &output;
    application.cancel = cancel;
    status = ft_main(&application, arguments.count, arguments.values, NULL);

    tb_cancel_destroy(cancel);
    (void)tb_stream_close(&output);
    (void)tb_stream_close(&input);
    tb_process_release_arguments(&arguments);
    return status;
}
