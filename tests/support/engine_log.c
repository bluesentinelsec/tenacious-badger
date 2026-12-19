#include "engine_test.h"

#include "tb_test.h"

tb_log *tb_engine_test_log(const char *name, tb_log_handler_write *write, void *context)
{
    tb_log *const log = tb_log_get(name);
    tb_log_handler *const handler = tb_log_handler_create(write, NULL, context);

    TB_TEST_REQUIRE_POINTER(log, !=, NULL);
    TB_TEST_REQUIRE_UINT(tb_log_set_level(log, TB_LOG_TRACE), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_set_propagate(log, false), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(log, handler), ==, TB_LOG_OK);
    (void)tb_log_handler_release(handler);
    return log;
}
