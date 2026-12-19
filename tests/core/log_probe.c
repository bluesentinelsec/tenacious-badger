#include "badger/color.h"
#include "badger/log.h"
#include "tb_test.h"
/* With nothing configured, info reaches standard output through the root. */
TB_TEST(log_probe, stdout_default)
{
    tb_log *const log = tb_log_get("probe");
    TB_TEST_REQUIRE_UINT(tb_log_debug(log, "detail"), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_info(log, "value %u", 42U), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_warning(log, "slow"), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}
/* An error reaches standard error through the same default handler. */
TB_TEST(log_probe, stderr_record)
{
    tb_log *const log = tb_log_get("probe");
    TB_TEST_REQUIRE_UINT(tb_log_error(log, "failed %u", 7U), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}
/* A standard error that cannot be written fails an error record, and the
 * flush of shutdown, with IO. */
TB_TEST(log_probe, stderr_failure)
{
    tb_log *const log = tb_log_get("probe");
    TB_TEST_REQUIRE_UINT(tb_log_error(log, "value"), ==, TB_LOG_IO);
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
    (void)tb_log_handler_release(handler);
    TB_TEST_REQUIRE_UINT(tb_log_warning(log, "value %u", 7U), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
}
/* With color forced on, standard error's levels are colored by the nearest
 * standard level at or below them; a styler replaces the color. */
static void plain_level(void *context, tb_log_level level, const char **before, const char **after)
{
    (void)context;
    (void)level;
    *before = "";
    *after = "";
}
/* A handler that keeps failing is said on standard error once, however
 * often it fails within the interval, and every failure is counted. */
static bool fail_to_write(void *context, const tb_log_record *record, const char *text,
                          size_t length)
{
    (void)context;
    (void)record;
    (void)text;
    (void)length;
    return false;
}
static bool fail_to_flush(void *context)
{
    (void)context;
    return false;
}
TB_TEST(log_probe, failures_are_reported_once)
{
    tb_log *const log = tb_log_get("disk");
    tb_log_handler *const handler = tb_log_handler_create(fail_to_write, fail_to_flush, NULL);
    TB_TEST_REQUIRE_UINT(tb_log_set_propagate(log, false), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(log, handler), ==, TB_LOG_OK);
    for (int index = 0; index < 1000; index++)
    {
        TB_TEST_REQUIRE_UINT(tb_log_info(log, "record %d", index), ==, TB_LOG_IO);
    }
    TB_TEST_REQUIRE_UINT(tb_log_handler_flush(handler), ==, TB_LOG_IO);
    TB_TEST_REQUIRE_UINT(tb_log_handler_failures(handler), ==, 1001);
    (void)tb_log_handler_release(handler);
    TB_TEST_REQUIRE_UINT(tb_log_shutdown(), ==, TB_LOG_IO);
}
TB_TEST(log_probe, colored_record)
{
    tb_log *const root = tb_log_get("");
    tb_log *const plain = tb_log_get("plain");
    tb_log_handler *const handler = tb_log_handler_create_stderr();
    tb_color_set_when(TB_COLOR_ALWAYS);
    TB_TEST_REQUIRE_UINT(tb_log_clear_handlers(root), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_handler_set_format(handler, "{level}|{message}"), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(root, handler), ==, TB_LOG_OK);
    (void)tb_log_handler_release(handler);
    TB_TEST_REQUIRE_UINT(tb_log_add_level(35, "NOTICE"), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_log(root, TB_LOG_TRACE, "t"), ==, TB_LOG_FILTERED);
    TB_TEST_REQUIRE_UINT(tb_log_set_level(root, TB_LOG_TRACE), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_log(root, TB_LOG_TRACE, "t"), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_debug(root, "d"), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_info(root, "i"), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_warning(root, "w"), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_log(root, 35, "n"), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_error(root, "e"), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_log(root, TB_LOG_FATAL, "f"), ==, TB_LOG_OK);
    {
        tb_log_handler *const styled = tb_log_handler_create_stderr();
        TB_TEST_REQUIRE_UINT(tb_log_handler_set_styler(styled, plain_level, NULL), ==, TB_LOG_OK);
        TB_TEST_REQUIRE_UINT(tb_log_handler_set_format(styled, "{level}|{message}"), ==, TB_LOG_OK);
        TB_TEST_REQUIRE_UINT(tb_log_set_propagate(plain, false), ==, TB_LOG_OK);
        TB_TEST_REQUIRE_UINT(tb_log_add_handler(plain, styled), ==, TB_LOG_OK);
        (void)tb_log_handler_release(styled);
    }
    TB_TEST_REQUIRE_UINT(tb_log_error(plain, "styled away"), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_shutdown(), ==, TB_LOG_OK);
    tb_color_set_when(TB_COLOR_AUTO);
}
