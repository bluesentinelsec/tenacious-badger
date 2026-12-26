/* The OpenGL backend's pipelines, on whatever driver the machine has, drawn
 * offscreen: one with no pixel shader writes depth, on every driver. */
#include "badger/rhi.h"
#include "badger/str.h"

#include "tb_test.h"

enum
{
    SIDE = 8,
    PITCH = 256
};

static tb_rhi_shader make_shader(tb_rhi_device *device, tb_rhi_stage stage, const char *source)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_shader shader = {0};
    const tb_rhi_result result = tb_rhi_shader_create(
        device,
        &(tb_rhi_shader_desc){
            .stage = stage, .code = source, .size = tb_str_length(source), .entry = "main"},
        &shader, &error);

    TB_TEST_CONTEXT("shader: %s", error.message);
    TB_TEST_REQUIRE_UINT(result, ==, TB_RHI_OK);
    return shader;
}

static tb_rhi_pipeline make_pipeline(tb_rhi_device *device,
                                     const tb_rhi_graphics_pipeline_desc *desc)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_pipeline pipeline = {0};
    const tb_rhi_result result = tb_rhi_graphics_pipeline_create(device, desc, &pipeline, &error);

    TB_TEST_CONTEXT("pipeline: %s", error.message);
    TB_TEST_REQUIRE_UINT(result, ==, TB_RHI_OK);
    return pipeline;
}

/* A triangle drawn with no pixel shader leaves its depth, and nothing else:
 * drawn again in green wherever the depth is its own, it is all there. */
TB_TEST(rhi_opengl, a_pipeline_without_a_pixel_shader_writes_depth)
{
    static const char vertex[] =
        "#version 410 core\n"
        "const vec2 points[3] = vec2[3](vec2(-1,-1),vec2(1,-1),vec2(-1,1));\n"
        "void main(){gl_Position=vec4(points[gl_VertexID],0,1);}\n";
    static const char green[] =
        "#version 410 core\nout vec4 color;\nvoid main(){color=vec4(0,1,0,1);}\n";
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_device *device = NULL;
    tb_rhi_texture color = {0};
    tb_rhi_texture depth = {0};
    tb_rhi_buffer readback = {0};
    tb_rhi_graphics_pipeline_desc desc = {0};
    tb_rhi_pass pass = {0};
    uint64_t submission = 0;
    uint8_t pixels[SIDE * PITCH] = {0};
    size_t covered = 0;

    if (tb_rhi_device_create(&(tb_rhi_device_options){.backend = TB_RHI_BACKEND_OPENGL}, &device,
                             &error) != TB_RHI_OK)
    {
        TB_TEST_SKIP("no OpenGL device: %s", error.message);
    }
    TB_TEST_REQUIRE_UINT(
        tb_rhi_texture_create(
            device,
            &(tb_rhi_texture_desc){.format = TB_RHI_FORMAT_R8G8B8A8_UNORM,
                                   .width = SIDE,
                                   .height = SIDE,
                                   .usage = TB_RHI_TEXTURE_RENDER_TARGET | TB_RHI_TEXTURE_SAMPLED},
            &color, NULL),
        ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_texture_create(device,
                              &(tb_rhi_texture_desc){.format = TB_RHI_FORMAT_D32_FLOAT,
                                                     .width = SIDE,
                                                     .height = SIDE,
                                                     .usage = TB_RHI_TEXTURE_DEPTH},
                              &depth, NULL),
        ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_buffer_create(
            device, &(tb_rhi_buffer_desc){.size = sizeof(pixels), .memory = TB_RHI_MEMORY_READBACK},
            &readback, NULL),
        ==, TB_RHI_OK);
    desc.vertex = make_shader(device, TB_RHI_STAGE_VERTEX, vertex);
    desc.depth_test = true;
    desc.depth_write = true;
    desc.depth_compare = TB_RHI_COMPARE_GREATER;
    desc.depth = TB_RHI_FORMAT_D32_FLOAT;
    desc.name = "depth alone";
    const tb_rhi_pipeline alone = make_pipeline(device, &desc);
    desc.pixel = make_shader(device, TB_RHI_STAGE_PIXEL, green);
    desc.depth_write = false;
    desc.depth_compare = TB_RHI_COMPARE_EQUAL;
    desc.colors[0] = TB_RHI_FORMAT_R8G8B8A8_UNORM;
    desc.color_count = 1;
    desc.name = "where depth is equal";
    const tb_rhi_pipeline equal = make_pipeline(device, &desc);

    tb_rhi_command_list *list = tb_rhi_command_list_begin(device);
    pass.depth = (tb_rhi_depth_target){.texture = depth, .load = TB_RHI_LOAD_CLEAR};
    tb_rhi_cmd_begin_pass(list, &pass);
    tb_rhi_cmd_pipeline(list, alone);
    tb_rhi_cmd_draw(list, 3, 1, 0, 0);
    tb_rhi_cmd_end_pass(list);
    pass.depth.load = TB_RHI_LOAD_KEEP;
    pass.colors[0] = (tb_rhi_color_target){.texture = color, .load = TB_RHI_LOAD_CLEAR};
    pass.color_count = 1;
    tb_rhi_cmd_begin_pass(list, &pass);
    tb_rhi_cmd_pipeline(list, equal);
    tb_rhi_cmd_draw(list, 3, 1, 0, 0);
    tb_rhi_cmd_end_pass(list);
    tb_rhi_cmd_copy_texture_to_buffer(
        list, &(tb_rhi_texture_copy){.buffer = readback, .row_pitch = PITCH, .texture = color});
    TB_TEST_REQUIRE_UINT(tb_rhi_submit(device, &list, 1, &submission), ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_wait(device, submission), ==, TB_RHI_OK);
    tb_rhi_buffer_read(device, readback, 0, pixels, sizeof(pixels));
    for (size_t y = 0; y < SIDE; y++)
    {
        for (size_t x = 0; x < SIDE; x++)
        {
            covered += pixels[y * PITCH + x * 4u + 1u] == 255u ? 1u : 0u;
        }
    }
    /* Half the target, give or take the pixels on its diagonal. */
    TB_TEST_EXPECT_UINT(covered, >=, 28);
    TB_TEST_EXPECT_UINT(covered, <=, 36);

    tb_rhi_pipeline_destroy(device, equal);
    tb_rhi_pipeline_destroy(device, alone);
    tb_rhi_shader_destroy(device, desc.pixel);
    tb_rhi_shader_destroy(device, desc.vertex);
    tb_rhi_buffer_destroy(device, readback);
    tb_rhi_texture_destroy(device, depth);
    tb_rhi_texture_destroy(device, color);
    tb_rhi_device_destroy(device);
}
