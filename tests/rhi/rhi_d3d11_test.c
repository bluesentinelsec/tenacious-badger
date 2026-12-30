/* What the D3D11 backend has of its own, on WARP: what it says of itself, its swap chains,
 * the copy it cannot make, and that `graphics.renderer` chooses it. What it does as every
 * backend does is in rhi_draw_test.c. */
#include "badger/engine_settings.h"
#include "badger/log.h"
#include "badger/rhi.h"
#include "badger/str.h"
#include "badger/window.h"
#include "rhi_rig.h"

#include "badger/test.h"

#include <string.h>

/* WARP says what it is, and what D3D11 has: heap indices bound before each
 * draw, not Shader Model 6.6's bindless resources, nor ray tracing. */
TB_TEST(rhi_d3d11, warp_describes_itself)
{
    rig opened = {0};

    rig_open(&opened, TB_RHI_BACKEND_D3D11);
    TB_TEST_EXPECT_UINT(opened.info.backend, ==, TB_RHI_BACKEND_D3D11);
    TB_TEST_EXPECT(opened.info.software);
    TB_TEST_EXPECT(!opened.info.integrated); /* no GPU at all */
    TB_TEST_EXPECT(opened.info.adapter[0] != '\0');
    TB_TEST_EXPECT_UINT(opened.info.shader_model, ==, 50);
    TB_TEST_EXPECT_UINT(opened.info.max_texture_size, ==, 16384);
    TB_TEST_EXPECT((opened.info.features & TB_RHI_FEATURE_HEAP_INDICES) != 0);
    TB_TEST_EXPECT((opened.info.features & TB_RHI_FEATURE_BINDLESS) == 0);
    TB_TEST_EXPECT((opened.info.features & TB_RHI_FEATURE_RAY_QUERY) == 0);
    TB_TEST_EXPECT((opened.info.features & TB_RHI_FEATURE_MESH_SHADER) == 0);
    rig_close(&opened);
}

/* A swap chain on a window clears and presents its images, which it turns
 * through, with and without vsync, and resizes. */
TB_TEST(rhi_d3d11, a_swap_chain_presents)
{
    static const float colors[3][4] = {{1, 0, 0, 1}, {0, 1, 0, 1}, {0, 0, 1, 1}};
    rig opened = {0};
    tb_window_system *system = NULL;
    tb_window *window = NULL;
    tb_rhi_swap_chain *chain = NULL;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_texture_desc desc = TB_ZERO;
    tb_rhi_texture first = {0};

    if (tb_window_system_open(NULL, &system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(tb_window_create(system,
                                          TB_TEMPORARY(tb_window_options, .title = "d3d11",
                                                       .width = 320, .height = 180),
                                          &window, NULL),
                         ==, TB_WINDOW_OK);
    rig_open(&opened, TB_RHI_BACKEND_D3D11);
    TB_TEST_REQUIRE_UINT(tb_rhi_swap_chain_create(
                             opened.device, window,
                             TB_TEMPORARY(tb_rhi_swap_chain_desc, .vsync = false), &chain, &error),
                         ==, TB_RHI_OK);
    first = tb_rhi_swap_chain_current(chain);
    for (int frame = 0; frame < 6; frame++)
    {
        tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened.device);
        const tb_rhi_texture image = tb_rhi_swap_chain_current(chain);
        tb_rhi_pass pass = {.color_count = 1};
        tb_rhi_cmd_barrier(list, TB_TEMPORARY(tb_rhi_barrier, .texture = image,
                                              .before = TB_RHI_STATE_PRESENT,
                                              .after = TB_RHI_STATE_RENDER_TARGET));
        pass.colors[0] =
            TB_LITERAL(tb_rhi_color_target){.texture = image, .load = TB_RHI_LOAD_CLEAR};
        memcpy(pass.colors[0].clear, colors[frame % 3], sizeof(colors[0]));
        tb_rhi_cmd_begin_pass(list, &pass);
        tb_rhi_cmd_end_pass(list);
        TB_TEST_EXPECT_UINT(tb_rhi_submit(opened.device, &list, 1, TB_TEMPORARY_ZERO(uint64_t)), ==,
                            TB_RHI_OK);
        TB_TEST_EXPECT_UINT(tb_rhi_swap_chain_present(chain), ==, TB_RHI_OK);
        if (frame == 0)
        {
            const tb_rhi_texture next = tb_rhi_swap_chain_current(chain);
            TB_TEST_EXPECT(next.index != first.index || next.generation != first.generation);
        }
        if (frame == 2)
        {
            TB_TEST_REQUIRE_UINT(tb_rhi_swap_chain_resize(chain, 200, 100, true, &error), ==,
                                 TB_RHI_OK);
            tb_rhi_texture_desc_of(opened.device, tb_rhi_swap_chain_current(chain), &desc);
            TB_TEST_EXPECT_UINT(desc.width, ==, 200);
            TB_TEST_EXPECT_UINT(desc.height, ==, 100);
        }
    }
    TB_TEST_EXPECT_UINT(tb_rhi_wait_idle(opened.device), ==, TB_RHI_OK);
    tb_rhi_swap_chain_destroy(chain);
    rig_close(&opened);
    tb_window_destroy(window);
    tb_window_system_close(system);
}

/* Asked for a GPU of its own, the backend makes a device on one of feature
 * level 11_0, or, on a machine with none, such as a CI runner, is
 * unavailable and says so: never WARP in its place. */
TB_TEST(rhi_d3d11, a_hardware_device_or_a_reason)
{
    tb_rhi_device_options options = {.backend = TB_RHI_BACKEND_D3D11,
                                     .adapter = TB_RHI_ADAPTER_HIGH_PERFORMANCE};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_device *device = NULL;
    tb_rhi_device_info info = TB_ZERO;
    const tb_rhi_result result = tb_rhi_device_create(&options, &device, &error);

    if (result != TB_RHI_OK)
    {
        TB_TEST_EXPECT_UINT(result, ==, TB_RHI_UNAVAILABLE);
        TB_TEST_EXPECT(tb_str_starts_with(error.message, "d3d11: "));
        return;
    }
    tb_rhi_device_info_of(device, &info);
    TB_TEST_EXPECT(!info.software);
    TB_TEST_EXPECT_UINT(info.backend, ==, TB_RHI_BACKEND_D3D11);
    tb_rhi_device_destroy(device);
}

/* What D3D11 cannot do, a copy into a texture from the GPU's memory, is
 * said once in the log, as a warning, and nothing else happens. */
typedef struct warnings
{
    size_t count;
} warnings;

static bool count_warnings(void *context, const tb_log_record *record, const char *text,
                           size_t text_length)
{
    (void)text;
    (void)text_length;
    warnings *const heard = (warnings *)context;
    heard->count += record->level == TB_LOG_WARNING ? 1u : 0u;
    return true;
}

TB_TEST(rhi_d3d11, what_it_cannot_copy_is_said_once)
{
    rig opened = {0};
    warnings heard = {0};
    tb_log_handler *counter = NULL;
    tb_rhi_buffer source = {0};
    tb_rhi_texture texture = {0};

    rig_open(&opened, TB_RHI_BACKEND_D3D11);
    counter = tb_log_handler_create(count_warnings, NULL, &heard);
    TB_TEST_REQUIRE_UINT(tb_log_set_propagate(opened.log, false), ==, TB_LOG_OK);
    TB_TEST_REQUIRE_UINT(tb_log_add_handler(opened.log, counter), ==, TB_LOG_OK);
    tb_log_handler_release(counter);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_buffer_create(
            opened.device,
            TB_TEMPORARY(tb_rhi_buffer_desc, .size = RIG_PITCH * 4, .usage = TB_RHI_BUFFER_STORAGE),
            &source, NULL),
        ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_texture_create(opened.device,
                              TB_TEMPORARY(tb_rhi_texture_desc,
                                           .format = TB_RHI_FORMAT_R8G8B8A8_UNORM, .width = 4,
                                           .height = 4, .usage = TB_RHI_TEXTURE_SAMPLED),
                              &texture, NULL),
        ==, TB_RHI_OK);
    for (int round = 0; round < 2; round++)
    {
        tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened.device);
        tb_rhi_cmd_copy_buffer_to_texture(list,
                                          TB_TEMPORARY(tb_rhi_texture_copy, .buffer = source,
                                                       .row_pitch = RIG_PITCH, .texture = texture));
        rig_run(&opened, list);
    }
    TB_TEST_EXPECT_UINT(heard.count, ==, 1);
    tb_rhi_texture_destroy(opened.device, texture);
    tb_rhi_buffer_destroy(opened.device, source);
    rig_close(&opened);
}

/* `graphics.renderer=d3d11` makes a D3D11 device. */
TB_TEST(rhi_d3d11, the_renderer_setting_names_d3d11)
{
    tb_settings *const settings = tb_settings_create();
    tb_engine_settings engine = {0};
    tb_rhi_device_options options = {.adapter = TB_RHI_ADAPTER_SOFTWARE};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_device *device = NULL;
    tb_rhi_device_info info = TB_ZERO;

    tb_engine_settings_add(settings, NULL, &engine);
    TB_TEST_REQUIRE_UINT(tb_settings_set(settings, TB_SETTING_LAYER_COMMAND_LINE,
                                         "graphics.renderer", "d3d11", NULL),
                         ==, TB_SETTING_OK);
    tb_engine_settings_device_options(&engine, &options);
    tb_settings_destroy(settings);
    TB_TEST_EXPECT_UINT(options.backend, ==, TB_RHI_BACKEND_D3D11);
    if (tb_rhi_device_create(&options, &device, &error) != TB_RHI_OK)
    {
        TB_TEST_SKIP("no WARP device: %s", error.message);
    }
    tb_rhi_device_info_of(device, &info);
    TB_TEST_EXPECT_UINT(info.backend, ==, TB_RHI_BACKEND_D3D11);
    tb_rhi_device_destroy(device);
}
