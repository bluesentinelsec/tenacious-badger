/* The process's standard streams as streams, over the process interface's
 * reads and writes, which are unbuffered and pass bytes as they are where
 * the stream is no terminal. */
#include "badger/assert.h"
#include "badger/process.h"
#include "badger/stream.h"

#include <string.h>

/* The least room tb_process_read_input() reads into: a character typed at a
 * console may be four bytes of UTF-8. */
#define TB_STREAM_STANDARD_LEAST_READ 8

/* Bytes read for a caller whose buffer was smaller than a read needs, and
 * not given to it yet. Standard input is read by one thread at a time, so
 * they need no lock. */
typedef struct tb_stream_standard_input
{
    unsigned char held[TB_STREAM_STANDARD_LEAST_READ];
    size_t held_count;
    size_t held_given;
} tb_stream_standard_input;

static tb_stream_standard_input tb_stream_standard_input_state;

static tb_stream_result tb_stream_standard_read(void *state, void *bytes, size_t capacity,
                                                size_t *transferred)
{
    tb_stream_standard_input *input = (tb_stream_standard_input *)state;
    size_t count = {0};

    *transferred = 0;
    if (capacity == 0)
    {
        return TB_STREAM_OK;
    }
    if (input->held_given == input->held_count)
    {
        if (capacity >= TB_STREAM_STANDARD_LEAST_READ)
        {
            if (!tb_process_read_input(bytes, capacity, transferred))
            {
                /* coverage-off: no test's standard input fails to be read */
                return TB_STREAM_OS_ERROR;
                /* coverage-on */
            }
            return TB_STREAM_OK;
        }
        input->held_given = 0;
        input->held_count = 0;
        if (!tb_process_read_input(input->held, sizeof(input->held), &input->held_count))
        {
            /* coverage-off: no test's standard input fails to be read */
            return TB_STREAM_OS_ERROR;
            /* coverage-on */
        }
    }
    count = input->held_count - input->held_given;
    if (count > capacity)
    {
        count = capacity;
    }
    memcpy(bytes, input->held + input->held_given, count);
    input->held_given += count;
    *transferred = count;
    return TB_STREAM_OK;
}

static tb_stream_result tb_stream_standard_write(tb_process_stream which, const void *bytes,
                                                 size_t length, size_t *transferred)
{
    *transferred = 0;
    if (!tb_process_write(which, bytes, length))
    {
        /* coverage-off: no test's standard output or error refuses a write */
        return TB_STREAM_OS_ERROR;
        /* coverage-on */
    }
    *transferred = length;
    return TB_STREAM_OK;
}

static tb_stream_result tb_stream_standard_write_output(void *state, const void *bytes,
                                                        size_t length, size_t *transferred)
{
    (void)state;
    return tb_stream_standard_write(TB_PROCESS_OUTPUT, bytes, length, transferred);
}

static tb_stream_result tb_stream_standard_write_error(void *state, const void *bytes,
                                                       size_t length, size_t *transferred)
{
    (void)state;
    return tb_stream_standard_write(TB_PROCESS_ERROR, bytes, length, transferred);
}

/* Nothing is held back, and nothing is owned. */
static tb_stream_result tb_stream_standard_nothing(void *state)
{
    (void)state;
    return TB_STREAM_OK;
}

static const tb_stream_functions tb_stream_standard_input_functions = {
    .read_bytes = tb_stream_standard_read, .release = tb_stream_standard_nothing};
static const tb_stream_functions tb_stream_standard_output_functions = {
    .write_bytes = tb_stream_standard_write_output,
    .flush = tb_stream_standard_nothing,
    .release = tb_stream_standard_nothing};
static const tb_stream_functions tb_stream_standard_error_functions = {
    .write_bytes = tb_stream_standard_write_error,
    .flush = tb_stream_standard_nothing,
    .release = tb_stream_standard_nothing};

void tb_stream_open_standard(tb_stream_standard which, tb_stream *stream)
{
    TB_ASSERT(stream != NULL);
    TB_ASSERT_MSG(stream->functions == NULL, "the stream is zero before it is opened");
    switch (which)
    {
    case TB_STREAM_STANDARD_INPUT:
        stream->functions = &tb_stream_standard_input_functions;
        stream->state = &tb_stream_standard_input_state;
        return;
    case TB_STREAM_STANDARD_OUTPUT:
        stream->functions = &tb_stream_standard_output_functions;
        stream->state = NULL;
        return;
    case TB_STREAM_STANDARD_ERROR:
        stream->functions = &tb_stream_standard_error_functions;
        stream->state = NULL;
        return;
    }
    /* coverage-off: reached only by a value that is no standard stream */
    TB_ASSERT_MSG(false, "which is a standard stream");
    /* coverage-on */
}

bool tb_stream_standard_is_terminal(tb_stream_standard which)
{
    switch (which)
    {
    case TB_STREAM_STANDARD_INPUT:
        return tb_process_input_is_terminal();
    case TB_STREAM_STANDARD_OUTPUT:
        return tb_process_output_is_terminal();
    case TB_STREAM_STANDARD_ERROR:
        return tb_process_error_is_terminal();
    }
    /* coverage-off: reached only by a value that is no standard stream */
    return false;
    /* coverage-on */
}
