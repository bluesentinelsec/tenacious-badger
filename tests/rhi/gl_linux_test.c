#include "badger/str.h"
#include "badger/test.h"
#include "badger/window.h"
#include "gl_test.h"

static void check_window(tb_window_backend backend)
{
    tb_window_system *system = NULL;
    if (tb_window_system_open(TB_TEMPORARY(tb_window_system_options, .backend = backend), &system,
                              NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no native display");
    }
    tb_window *window = NULL;
    tb_window_options size = {.width = 96, .height = 80};
    TB_TEST_REQUIRE_UINT(tb_window_create(system, &size, &window, NULL), ==, TB_WINDOW_OK);
    tb_gl_context *context = NULL;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    const tb_rhi_result opened = tb_gl_context_open(window, false, &context, &error);
    if (opened == TB_RHI_UNAVAILABLE &&
        tb_str_find(error.message, 0, TB_STR_END, "4.1 or later required") != TB_STR_NOT_FOUND)
    {
        tb_window_destroy(window);
        tb_window_system_close(system);
        TB_TEST_SKIP("%s", error.message);
    }
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_REQUIRE_UINT(opened, ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(tb_gl_context_update(context, &error), ==, TB_RHI_UNAVAILABLE);
    TB_TEST_REQUIRE_UINT(tb_gl_context_attach(context, window, &error), ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(tb_gl_context_attach(context, window, &error), ==, TB_RHI_UNAVAILABLE);
    for (unsigned frame = 0; frame < 2; frame++)
    {
        TB_TEST_REQUIRE_UINT(tb_gl_context_update(context, &error), ==, TB_RHI_OK);
        TB_TEST_REQUIRE_UINT(tb_gl_context_vsync(context, frame != 0, &error), ==, TB_RHI_OK);
        tb_gl_current saved = {0};
        TB_TEST_REQUIRE_UINT(tb_gl_context_enter(context, &saved, &error), ==, TB_RHI_OK);
        tb_test_gl_triangle(context, false);
        TB_TEST_REQUIRE_UINT(tb_gl_context_present(context, &error), ==, TB_RHI_OK);
        TB_TEST_REQUIRE_UINT(tb_gl_context_leave(context, &saved, &error), ==, TB_RHI_OK);
        if (!frame)
        {
            size.width = 128;
            size.height = 96;
            TB_TEST_REQUIRE_UINT(tb_window_configure(window, &size, NULL), ==, TB_WINDOW_OK);
        }
    }
    tb_gl_context_detach(context);
    TB_TEST_REQUIRE_UINT(tb_gl_context_attach(context, window, &error), ==, TB_RHI_OK);
    tb_gl_context_close(context);
    tb_window_destroy(window);
    tb_window_system_close(system);
}
TB_TEST(rhi_opengl, x11_drawable_presents_and_resizes)
{
    check_window(TB_WINDOW_BACKEND_X11);
}
TB_TEST(rhi_opengl, wayland_drawable_presents_and_resizes)
{
    check_window(TB_WINDOW_BACKEND_WAYLAND);
}

/* Validation asks for a debug context, whose driver reports misuse through
 * GL_KHR_debug; without it the driver need not check. */
TB_TEST(rhi_opengl, validation_asks_for_a_debug_context)
{
    tb_test_gl_debug_context(true);
    tb_test_gl_debug_context(false);
}
