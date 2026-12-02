#include "badger/log.h"
#include "tb_test.h"
/* With nothing configured, a record reaches standard error through the root. */
TB_TEST(log_probe, stderr_record)
{
    tb_log *const log = tb_log_get("probe");
    TB_TEST_REQUIRE_UINT(tb_log_info(log, "value %u", 42U), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}
/* A standard error that cannot be written fails the record, and the flush of
 * shutdown, with IO. */
TB_TEST(log_probe, stderr_failure)
{
    tb_log *const log = tb_log_get("probe");
    TB_TEST_REQUIRE_UINT(tb_log_info(log, "value"), ==, TB_LOG_IO);
    TB_TEST_REQUIRE_UINT(tb_log_shutdown(), ==, TB_LOG_IO);
}
/* The same through a handler of its own on standard output, with a format. */
TB_TEST(log_probe, stdout_record)
{
    tb_log *const log = tb_log_get("probe");
    tb_log_handler *const handler = tb_log_handler_create_stdout();
    TB_TEST_REQUIRE_UINT(tb_log_handler_set_format(handler, "{level}:{name}:{message}"), ==,
                         TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_set_propagate(log, false), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(log, handler), ==, TB_LOG_OK);
    tb_log_handler_release(handler);
    TB_TEST_REQUIRE_UINT(tb_log_warning(log, "value %u", 7U), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}
