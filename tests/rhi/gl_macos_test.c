#include "badger/test.h"
#include "badger/window.h"
#include "gl_test.h"

TB_TEST(rhi_opengl, metal_and_opengl_present_in_the_same_cocoa_window)
{
    tb_window_system *system = NULL;
    if (tb_window_system_open(NULL, &system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no window system");
    }
    tb_window *window = NULL;
    TB_TEST_REQUIRE_UINT(
        tb_window_create(system, &(tb_window_options){.width = 80, .height = 60}, &window, NULL),
        ==, TB_WINDOW_OK);
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_gl_context *gl = NULL;
    tb_rhi_device *metal = NULL;
    tb_rhi_result opened = tb_gl_context_open(NULL, false, &gl, &error);
    if (opened == TB_RHI_OK)
    {
        opened = tb_rhi_device_create(&(tb_rhi_device_options){.backend = TB_RHI_BACKEND_METAL},
                                      &metal, &error);
    }
    if (opened == TB_RHI_UNAVAILABLE)
    {
        tb_gl_context_close(gl);
        tb_window_destroy(window);
        tb_window_system_close(system);
        TB_TEST_SKIP("%s", error.message);
    }
    TB_TEST_REQUIRE_UINT(opened, ==, TB_RHI_OK);
    for (unsigned frame = 0; frame < 3; frame++)
    {
        if (frame == 1)
        {
            TB_TEST_EXPECT_UINT(tb_gl_context_present(gl, &error), ==, TB_RHI_UNAVAILABLE);
            tb_rhi_result attached = tb_gl_context_attach(gl, window, &error);
            TB_TEST_CONTEXT("%s", error.message);
            TB_TEST_REQUIRE_UINT(attached, ==, TB_RHI_OK);
            TB_TEST_EXPECT_UINT(tb_gl_context_attach(gl, window, &error), ==, TB_RHI_UNAVAILABLE);
            tb_gl_current previous = {0};
            TB_TEST_REQUIRE_UINT(tb_gl_context_enter(gl, &previous, &error), ==, TB_RHI_OK);
            tb_test_gl_triangle(gl, false);
            TB_TEST_REQUIRE_UINT(tb_gl_context_present(gl, &error), ==, TB_RHI_OK);
            TB_TEST_REQUIRE_UINT(tb_gl_context_leave(gl, &previous, &error), ==, TB_RHI_OK);
            tb_gl_context_detach(gl);
            TB_TEST_EXPECT_UINT(tb_gl_context_update(gl, &error), ==, TB_RHI_UNAVAILABLE);
            continue;
        }
        tb_rhi_swap_chain *chain = NULL;
        TB_TEST_REQUIRE_UINT(tb_rhi_swap_chain_create(metal, window,
                                                      &(tb_rhi_swap_chain_desc){.images = 2},
                                                      &chain, &error),
                             ==, TB_RHI_OK);
        const tb_rhi_texture target = tb_rhi_swap_chain_current(chain);
        tb_rhi_command_list *const list = tb_rhi_command_list_begin(metal);
        tb_rhi_cmd_begin_pass(list, &(tb_rhi_pass){.color_count = 1,
                                                   .colors = {{.texture = target,
                                                               .load = TB_RHI_LOAD_CLEAR,
                                                               .clear = {0, 0, 1, 1}}}});
        tb_rhi_cmd_end_pass(list);
        uint64_t submission = 0;
        TB_TEST_REQUIRE_UINT(tb_rhi_submit(metal, &list, 1, &submission), ==, TB_RHI_OK);
        TB_TEST_REQUIRE_UINT(tb_rhi_wait(metal, submission), ==, TB_RHI_OK);
        TB_TEST_REQUIRE_UINT(tb_rhi_swap_chain_present(chain), ==, TB_RHI_OK);
        tb_rhi_swap_chain_destroy(chain);
    }
    tb_gl_context_close(gl);
    tb_rhi_device_destroy(metal);
    tb_window_destroy(window);
    tb_window_system_close(system);
}
