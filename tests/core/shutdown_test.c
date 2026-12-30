/* The shutdown interface through the library, as a program has it: its
 * names, and one request from acquiring to releasing. What the interface
 * does in detail is tested with the platform adapter, in
 * tests/platform/shutdown_test.c. */
#include "badger/shutdown.h"

#include "badger/test.h"

/* A message names what asked and what went wrong, so every value has a
 * name, and a value that is none says so. */
TB_TEST(core_shutdown, reasons_and_results_have_names)
{
    TB_TEST_EXPECT_STRING(tb_shutdown_reason_name(TB_SHUTDOWN_NONE), ==, "not asked");
    TB_TEST_EXPECT_STRING(tb_shutdown_reason_name(TB_SHUTDOWN_INTERRUPT), ==, "interrupted");
    TB_TEST_EXPECT_STRING(tb_shutdown_reason_name(TB_SHUTDOWN_TERMINATE), ==, "terminated");
    TB_TEST_EXPECT_STRING(tb_shutdown_reason_name(TB_SHUTDOWN_HANGUP), ==, "hung up");
    TB_TEST_EXPECT_STRING(tb_shutdown_reason_name(TB_SHUTDOWN_SESSION_END), ==, "session ended");
    TB_TEST_EXPECT_STRING(tb_shutdown_reason_name(TB_SHUTDOWN_REQUESTED), ==, "requested");
    TB_TEST_EXPECT_STRING(tb_shutdown_reason_name((tb_shutdown_reason)99), ==, "unknown reason");

    TB_TEST_EXPECT_STRING(tb_shutdown_result_name(TB_SHUTDOWN_OK), ==, "ok");
    TB_TEST_EXPECT_STRING(tb_shutdown_result_name(TB_SHUTDOWN_NO_MEMORY), ==, "out of memory");
    TB_TEST_EXPECT_STRING(tb_shutdown_result_name(TB_SHUTDOWN_TOO_MANY), ==, "too many listeners");
    TB_TEST_EXPECT_STRING(tb_shutdown_result_name(TB_SHUTDOWN_OS_ERROR), ==,
                          "operating system error");
    TB_TEST_EXPECT_STRING(tb_shutdown_result_name((tb_shutdown_result)99), ==, "unknown result");
}

/* A program that links the library holds the interface, stops itself, and
 * finds the request where its loop asks. */
TB_TEST(core_shutdown, a_program_that_asks_itself_to_stop_is_told)
{
    TB_TEST_REQUIRE_UINT(tb_shutdown_acquire(), ==, TB_SHUTDOWN_OK);
    TB_TEST_EXPECT_UINT(tb_shutdown_requested(), ==, TB_SHUTDOWN_NONE);
    tb_shutdown_request(TB_SHUTDOWN_REQUESTED);
    TB_TEST_EXPECT_UINT(tb_shutdown_requested(), ==, TB_SHUTDOWN_REQUESTED);
    TB_TEST_EXPECT_UINT(tb_shutdown_wait(TB_SHUTDOWN_WAIT_FOREVER), ==, TB_SHUTDOWN_REQUESTED);
    tb_shutdown_release();
}
