/* file_transform: what the program does, apart from its `main`.
 *
 * The program is a set of commands, each of which reads a file or its
 * standard input, transforms the bytes, and writes a file or its standard
 * output, through streams, in memory that does not grow with the input:
 *
 *     file_transform lines --to crlf notes.txt -o notes-windows.txt
 *     file_transform compress < big.log > big.log.gz
 *     file_transform decompress big.log.gz | file_transform checksum
 *     file_transform base64 --decode token.txt -o token.bin
 *
 * Everything the program touches outside its own code is given to it in an
 * ft_application: where its input comes from, where its output goes, what
 * tells it to stop, and where its progress is drawn. `main` gives it the
 * process's own; a test gives it streams in memory, a token it cancels and
 * a virtual terminal, and calls the same entry, so the whole program is
 * tested in the process that tests it. */
#ifndef FILE_TRANSFORM_H
#define FILE_TRANSFORM_H

#include "badger/cancel.h"
#include "badger/command.h"
#include "badger/progress.h"
#include "badger/stream.h"

#include <stddef.h>

/* The program's name, as its help and its errors give it. */
#define FT_PROGRAM_NAME "file_transform"
#define FT_PROGRAM_VERSION "0.1.0"

/* The status the program exits with: what a script that runs it tells
 * apart. It is an int, as what `main` returns and what a command returns
 * are, so that one passes for the other without a conversion. */
typedef int ft_status;
enum
{
    FT_OK = 0,         /* The transformation was done, and the output is whole. */
    FT_FAILED = 1,     /* It failed in a way no other status names. */
    FT_USAGE = 2,      /* The command line is wrong. */
    FT_INPUT = 3,      /* The input could not be opened or read. */
    FT_OUTPUT = 4,     /* The output could not be made or written. */
    FT_DATA = 5,       /* The input is not what the command reads: not gzip, not Base64. */
    FT_CANCELLED = 130 /* It was asked to stop, as a shell reports an interrupt. */
};

/* What the program is given. Every pointer is borrowed for the call. */
typedef struct ft_application
{
    /* Where a command reads when it names no input file, or "-": the
     * process's standard input. Required. */
    tb_stream *input;
    /* Where a command writes when it names no output file, or "-": the
     * process's standard output. Required. */
    tb_stream *output;
    /* Cancelled when the program is asked to stop; NULL for a program that
     * cannot be. */
    const tb_cancel *cancel;
    /* Where progress is drawn, and how. With no sink, the program draws on
     * the process's standard error when that is a terminal, and nowhere
     * when it is not. */
    tb_fmt_sink *progress_sink;
    void *progress_context;
    tb_progress_mode progress_mode;
    /* The clock progress is measured by; NULL for the system's. */
    tb_progress_clock *clock;
    void *clock_context;
} ft_application;

/* Run the program: find the command its command line names and run it.
 * `arguments` are the program's, its own name first, as `main` receives
 * them; `io` is where its messages go and may be NULL for the process's
 * streams. Returns the status to exit with, an ft_status. */
int ft_main(const ft_application *application, size_t count, const char *const *arguments,
            const tb_command_io *io);

#endif
