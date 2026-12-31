#define WIN32_LEAN_AND_MEAN
#include "badger/test.h"
#include "badger/window.h"
#include "gl_test.h"
#include <windows.h>

TB_TEST(rhi_opengl, wgl_presents_resizes_and_releases_its_game_window)
{
    tb_window_system *system = NULL;
    TB_TEST_REQUIRE_UINT(tb_window_system_open(NULL, &system, NULL), ==, TB_WINDOW_OK);
    tb_window *window = NULL;
    tb_window_options size = {.width = 96, .height = 80};
    TB_TEST_REQUIRE_UINT(tb_window_create(system, &size, &window, NULL), ==, TB_WINDOW_OK);
    tb_gl_context *context = NULL;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    const tb_rhi_result opened = tb_gl_context_open(window, false, &context, &error);
    if (opened == TB_RHI_UNAVAILABLE)
    {
        tb_window_destroy(window);
        tb_window_system_close(system);
        TB_TEST_SKIP("%s", error.message);
    }
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_REQUIRE_UINT(opened, ==, TB_RHI_OK);
    tb_window_native native = TB_ZERO;
    tb_window_native_of(window, &native);
    TB_TEST_EXPECT_UINT(tb_gl_context_update(context, &error), ==, TB_RHI_UNAVAILABLE);
    TB_TEST_EXPECT_UINT(tb_gl_context_present(context, &error), ==, TB_RHI_UNAVAILABLE);
    for (unsigned attachment = 0; attachment < 2; ++attachment)
    {
        TB_TEST_REQUIRE_UINT(tb_gl_context_attach(context, window, &error), ==, TB_RHI_OK);
        TB_TEST_EXPECT_UINT(tb_gl_context_attach(context, window, &error), ==, TB_RHI_UNAVAILABLE);
        size.width += 32;
        size.height += 16;
        TB_TEST_REQUIRE_UINT(tb_window_configure(window, &size, NULL), ==, TB_WINDOW_OK);
        TB_TEST_REQUIRE_UINT(tb_gl_context_update(context, &error), ==, TB_RHI_OK);
        RECT parent = {0}, child = {0};
        TB_TEST_REQUIRE(GetClientRect((HWND)native.window, &parent));
        TB_TEST_REQUIRE(GetClientRect(GetWindow((HWND)native.window, GW_CHILD), &child));
        TB_TEST_EXPECT_BYTES(&parent, &child, sizeof(parent));
        TB_TEST_REQUIRE_UINT(tb_gl_context_vsync(context, attachment == 0, &error), ==, TB_RHI_OK);
        tb_gl_current saved = {0};
        TB_TEST_REQUIRE_UINT(tb_gl_context_enter(context, &saved, &error), ==, TB_RHI_OK);
        tb_test_gl_triangle(context, false);
        TB_TEST_REQUIRE_UINT(tb_gl_context_present(context, &error), ==, TB_RHI_OK);
        TB_TEST_REQUIRE_UINT(tb_gl_context_leave(context, &saved, &error), ==, TB_RHI_OK);
        tb_gl_context_detach(context);
        TB_TEST_EXPECT_POINTER(GetWindow((HWND)native.window, GW_CHILD), ==, NULL);
    }
    tb_gl_context_close(context);
    tb_window_destroy(window);
    tb_window_system_close(system);
}

/* Validation asks for a debug context, whose driver reports misuse through
 * GL_KHR_debug; without it the driver need not check. */
TB_TEST(rhi_opengl, validation_asks_for_a_debug_context)
{
    tb_test_gl_debug_context(true);
    tb_test_gl_debug_context(false);
}
