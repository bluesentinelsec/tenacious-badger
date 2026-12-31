/* A switch from OpenGL, which makes mips on the CPU, to Direct3D, which
 * makes them in a compute pass. The destination must make the levels it
 * would have made had the game started on it: the paused-scene round trip
 * requires the same image after OpenGL as before. */
#include "badger/material.h"
#include "badger/shader_library.h"
#include "badger/test.h"
#include "badger/vfs.h"
#include "badger/window.h"
#include "render/renderer_internal.h"

enum
{
    SIDE = 64,
    LEVEL_SIDE = SIDE / 2, /* the second level */
    LEVEL_ROW = LEVEL_SIDE * 4,
    LEVEL_BYTES = LEVEL_ROW * LEVEL_SIDE,
    ROW_PITCH = 256
};

/* Noise, so that the sRGB averages of the second level cover many values:
 * enough that the CPU's rounding and a GPU's differ somewhere. */
static void fill_noise(uint8_t pixels[SIDE * SIDE * 4])
{
    uint32_t state = 0x9e3779b9u;
    for (size_t i = 0; i < SIDE * SIDE * 4; i++)
    {
        state = state * 1664525u + 1013904223u;
        pixels[i] = (uint8_t)(state >> 24);
    }
}

static void read_second_level(tb_rhi_device *device, tb_rhi_texture texture,
                              uint8_t level[LEVEL_BYTES])
{
    tb_rhi_buffer readback = {0};
    const tb_rhi_buffer_desc desc = {.size = ROW_PITCH * LEVEL_SIDE,
                                     .memory = TB_RHI_MEMORY_READBACK};
    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(device, &desc, &readback, NULL), ==, TB_RHI_OK);
    tb_rhi_command_list *const list = tb_rhi_command_list_begin(device);
    tb_rhi_cmd_barrier(list, TB_TEMPORARY(tb_rhi_barrier, .texture = texture,
                                          .before = TB_RHI_STATE_SHADER_READ,
                                          .after = TB_RHI_STATE_COPY_SOURCE));
    tb_rhi_cmd_copy_texture_to_buffer(list, TB_TEMPORARY(tb_rhi_texture_copy, .buffer = readback,
                                                         .row_pitch = ROW_PITCH, .texture = texture,
                                                         .mip = 1));
    uint64_t submission = 0;
    TB_TEST_REQUIRE_UINT(tb_rhi_submit(device, &list, 1, &submission), ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_wait(device, submission), ==, TB_RHI_OK);
    for (size_t row = 0; row < LEVEL_SIDE; row++)
    {
        tb_rhi_buffer_read(device, readback, row * ROW_PITCH, level + row * LEVEL_ROW, LEVEL_ROW);
    }
    tb_rhi_buffer_destroy(device, readback);
}

/* A renderer on `backend` holding one mipmapped color texture. */
static tb_renderer *open_renderer(tb_window *window, tb_vfs *vfs, tb_rhi_backend backend,
                                  tb_rhi_adapter_preference adapter, tb_texture **texture,
                                  tb_rhi_texture *handle)
{
    const tb_renderer_options options = {
        .window = window,
        .device = {.backend = backend, .adapter = adapter, .validation = true},
        .shader_vfs = vfs,
        .shader_library_only = true};
    tb_renderer *renderer = NULL;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    if (tb_renderer_create(&options, &renderer, &error) != TB_RHI_OK)
    {
        return NULL;
    }
    uint8_t pixels[SIDE * SIDE * 4] = {0};
    fill_noise(pixels);
    *texture = tb_texture_create(
        renderer,
        TB_TEMPORARY(tb_texture_desc, .width = SIDE, .height = SIDE, .content = TB_TEXTURE_COLOR),
        pixels, sizeof(pixels));
    *handle = TB_LIST_ENTRY(tb_list_last(&renderer->sources), tb_renderer_source, link)->texture;
    return renderer;
}

TB_TEST(renderer_staging, direct3d_staged_from_opengl_makes_the_mips_it_makes_itself)
{
    tb_window_system *system = NULL;
    if (tb_window_system_open(NULL, &system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no window system");
    }
    tb_vfs *const vfs = tb_vfs_create(NULL);
    TB_TEST_REQUIRE_UINT(tb_vfs_mount_directory(vfs, "", 0, TB_TEST_SHADER_DIRECTORY, 0), ==,
                         TB_VFS_OK);
    tb_window *window = NULL;
    TB_TEST_REQUIRE_UINT(
        tb_window_create(system, TB_TEMPORARY(tb_window_options, .width = 64, .height = 48),
                         &window, NULL),
        ==, TB_WINDOW_OK);
    tb_texture *texture = NULL;
    tb_rhi_texture handle = {0};
    tb_renderer *const opengl = open_renderer(window, vfs, TB_RHI_BACKEND_OPENGL,
                                              TB_RHI_ADAPTER_HIGH_PERFORMANCE, &texture, &handle);
    if (opengl == NULL)
    {
        tb_window_destroy(window);
        tb_vfs_destroy(vfs);
        tb_window_system_close(system);
        TB_TEST_SKIP("no OpenGL 4.1 core driver");
    }
    TB_TEST_REQUIRE((opengl->info.features & TB_RHI_FEATURE_RASTER_ONLY) != 0);

    tb_shader_library *library = NULL;
    TB_TEST_REQUIRE_UINT(tb_shader_library_load(vfs, "Shaders/d3d11.tbsl", 18, &library), ==,
                         TB_SHADER_LIBRARY_OK);
    const tb_rhi_device_options destination = {
        .backend = TB_RHI_BACKEND_D3D11, .adapter = TB_RHI_ADAPTER_SOFTWARE, .validation = true};
    tb_rhi_device *staged = NULL;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    const tb_rhi_result result =
        tb_renderer_stage_resources(opengl, &destination, library, &staged, &error);
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_REQUIRE_UINT(result, ==, TB_RHI_OK);
    uint8_t from_opengl[LEVEL_BYTES] = {0};
    read_second_level(staged, handle, from_opengl);
    tb_rhi_device_destroy(staged);
    tb_shader_library_close(library);
    tb_texture_destroy(opengl, texture);
    tb_renderer_destroy(opengl);

    tb_renderer *const direct3d = open_renderer(window, vfs, TB_RHI_BACKEND_D3D11,
                                                TB_RHI_ADAPTER_SOFTWARE, &texture, &handle);
    TB_TEST_REQUIRE_POINTER(direct3d, !=, NULL);
    uint8_t native[LEVEL_BYTES] = {0};
    read_second_level(direct3d->device, handle, native);
    TB_TEST_EXPECT_BYTES(from_opengl, native, sizeof(native));
    tb_texture_destroy(direct3d, texture);
    tb_renderer_destroy(direct3d);
    tb_vfs_destroy(vfs);
    tb_window_destroy(window);
    tb_window_system_close(system);
}
