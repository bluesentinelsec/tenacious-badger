/* Cases that move the probe's own standard streams, which the cases of
 * tb_tests cannot do; tests/tools/output_file_test.py runs each in its own
 * process, in an empty working directory, and reads what they wrote. */
#include "badger/fmt.h"
#include "badger/platform.h"
#include "badger/process.h"
#include "badger/stream.h"
#include "badger/test.h"

/* Every way the engine writes to the two streams, interleaved, so that the
 * file shows they arrive in the order they were written. */
TB_TEST(process_probe, both_streams_go_to_the_file)
{
    static const char native[] = "native error 3\n";

    TB_TEST_REQUIRE(tb_process_write_output_to("output.log"));
    (void)tb_fmt_print("output 1\n");
    (void)tb_fmt_print_error("error 2\n");
    tb_platform_write_error(native, sizeof(native) - 1);
    (void)tb_fmt_print("output 4\n");
}

/* Standard input, read to its end in small pieces, is written back to
 * standard output after a line of tb_fmt_print(), in order; and a line goes
 * to standard error. A character of UTF-8 is written whole. */
TB_TEST(process_probe, standard_input_is_echoed_to_standard_output)
{
    static const char error[] = "to standard error\n";
    char bytes[16] = {0};
    size_t length = 0;

    (void)tb_fmt_print("before the input\n");
    /* The C runtime's buffer goes first, as tb_process_write() asks. */
    TB_TEST_REQUIRE(tb_fmt_flush());
    for (;;)
    {
        TB_TEST_REQUIRE(tb_process_read_input(bytes, sizeof(bytes), &length));
        if (length == 0)
        {
            break;
        }
        TB_TEST_REQUIRE(tb_process_write(TB_PROCESS_OUTPUT, bytes, length));
    }
    TB_TEST_REQUIRE(tb_process_write(TB_PROCESS_OUTPUT, "", 0));
    TB_TEST_REQUIRE(tb_process_write(TB_PROCESS_ERROR, error, sizeof(error) - 1));
}

/* The standard streams as streams: standard input read three bytes at a
 * time, fewer than one read of the process's input takes, comes back on
 * standard output byte for byte, and a line goes to standard error. A read
 * for no bytes reads nothing. */
TB_TEST(process_probe, the_standard_streams_carry_input_to_output)
{
    static const char said[] = "by the error stream\n";
    tb_stream input = {0};
    tb_stream output = {0};
    tb_stream error = {0};
    unsigned char bytes[3] = {0};
    size_t length = 0;

    tb_stream_open_standard(TB_STREAM_STANDARD_INPUT, &input);
    tb_stream_open_standard(TB_STREAM_STANDARD_OUTPUT, &output);
    tb_stream_open_standard(TB_STREAM_STANDARD_ERROR, &error);
    TB_TEST_REQUIRE(input.functions->read_bytes(input.state, bytes, 0, &length) == TB_STREAM_OK);
    TB_TEST_REQUIRE(length == 0);
    for (;;)
    {
        TB_TEST_REQUIRE(tb_stream_read(&input, bytes, sizeof(bytes), &length) == TB_STREAM_OK);
        if (length == 0)
        {
            break;
        }
        TB_TEST_REQUIRE(tb_stream_write_all(&output, bytes, length) == TB_STREAM_OK);
    }
    TB_TEST_REQUIRE(tb_stream_write_all(&error, said, sizeof(said) - 1) == TB_STREAM_OK);
    TB_TEST_REQUIRE(tb_stream_close(&input) == TB_STREAM_OK);
    TB_TEST_REQUIRE(tb_stream_close(&output) == TB_STREAM_OK);
    TB_TEST_REQUIRE(tb_stream_close(&error) == TB_STREAM_OK);
}

/* A file that cannot be made leaves both streams where they were. */
TB_TEST(process_probe, a_file_that_cannot_be_made_moves_nothing)
{
    TB_TEST_REQUIRE(!tb_process_write_output_to("missing/output.log"));
    (void)tb_fmt_print("still on standard output\n");
    (void)tb_fmt_print_error("still on standard error\n");
}
