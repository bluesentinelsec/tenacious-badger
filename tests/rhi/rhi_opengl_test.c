/* The OpenGL backend on whatever driver the machine has, drawn offscreen: its
 * pipelines, its copies, and the constants of its draws. */
#include "badger/rhi.h"
#include "badger/str.h"

#include "badger/test.h"

#include <string.h>

enum
{
    SIDE = 8,
    PITCH = 256
};

static tb_rhi_shader make_shader(tb_rhi_device *device, tb_rhi_stage stage, const char *source)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_shader shader = {0};
    const tb_rhi_result result =
        tb_rhi_shader_create(device,
                             TB_TEMPORARY(tb_rhi_shader_desc, .stage = stage, .code = source,
                                          .size = tb_str_length(source), .entry = "main"),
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
    tb_rhi_graphics_pipeline_desc desc = TB_ZERO;
    tb_rhi_pass pass = TB_ZERO;
    uint64_t submission = 0;
    uint8_t pixels[SIDE * PITCH] = {0};
    size_t covered = 0;

    if (tb_rhi_device_create(TB_TEMPORARY(tb_rhi_device_options, .backend = TB_RHI_BACKEND_OPENGL),
                             &device, &error) != TB_RHI_OK)
    {
        TB_TEST_SKIP("no OpenGL device: %s", error.message);
    }
    TB_TEST_REQUIRE_UINT(
        tb_rhi_texture_create(
            device,
            TB_TEMPORARY(tb_rhi_texture_desc, .format = TB_RHI_FORMAT_R8G8B8A8_UNORM, .width = SIDE,
                         .height = SIDE,
                         .usage = TB_RHI_TEXTURE_RENDER_TARGET | TB_RHI_TEXTURE_SAMPLED),
            &color, NULL),
        ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_texture_create(device,
                              TB_TEMPORARY(tb_rhi_texture_desc, .format = TB_RHI_FORMAT_D32_FLOAT,
                                           .width = SIDE, .height = SIDE,
                                           .usage = TB_RHI_TEXTURE_DEPTH),
                              &depth, NULL),
        ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(
        tb_rhi_buffer_create(device,
                             TB_TEMPORARY(tb_rhi_buffer_desc, .size = sizeof(pixels),
                                          .memory = TB_RHI_MEMORY_READBACK),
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
    pass.depth = TB_LITERAL(tb_rhi_depth_target){.texture = depth, .load = TB_RHI_LOAD_CLEAR};
    tb_rhi_cmd_begin_pass(list, &pass);
    tb_rhi_cmd_pipeline(list, alone);
    tb_rhi_cmd_draw(list, 3, 1, 0, 0);
    tb_rhi_cmd_end_pass(list);
    pass.depth.load = TB_RHI_LOAD_KEEP;
    pass.colors[0] = TB_LITERAL(tb_rhi_color_target){.texture = color, .load = TB_RHI_LOAD_CLEAR};
    pass.color_count = 1;
    tb_rhi_cmd_begin_pass(list, &pass);
    tb_rhi_cmd_pipeline(list, equal);
    tb_rhi_cmd_draw(list, 3, 1, 0, 0);
    tb_rhi_cmd_end_pass(list);
    tb_rhi_cmd_copy_texture_to_buffer(list, TB_TEMPORARY(tb_rhi_texture_copy, .buffer = readback,
                                                         .row_pitch = PITCH, .texture = color));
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

enum
{
    COPIED = 20000, /* bytes, more than a copy through the CPU takes at once */
    SKIPPED = TB_RHI_TEXTURE_COPY_OFFSET_ALIGNMENT,
    STRIPES = 4, /* draws, a column two pixels wide each */
    PADDING = 0xA5
};

static tb_rhi_device *open_device(void)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_device *device = NULL;

    if (tb_rhi_device_create(TB_TEMPORARY(tb_rhi_device_options, .backend = TB_RHI_BACKEND_OPENGL,
                                          .validation = true),
                             &device, &error) != TB_RHI_OK)
    {
        TB_TEST_SKIP("no OpenGL device: %s", error.message);
    }
    return device;
}

static tb_rhi_buffer make_buffer(tb_rhi_device *device, uint64_t size, uint32_t usage,
                                 tb_rhi_memory memory)
{
    const tb_rhi_buffer_desc desc = {.size = size, .usage = usage, .memory = memory};
    tb_rhi_buffer made = {0};

    TB_TEST_REQUIRE_UINT(tb_rhi_buffer_create(device, &desc, &made, NULL), ==, TB_RHI_OK);
    return made;
}

static tb_rhi_texture make_color(tb_rhi_device *device)
{
    const tb_rhi_texture_desc desc = {.format = TB_RHI_FORMAT_R8G8B8A8_UNORM,
                                      .width = SIDE,
                                      .height = SIDE,
                                      .usage =
                                          TB_RHI_TEXTURE_RENDER_TARGET | TB_RHI_TEXTURE_SAMPLED};
    tb_rhi_texture made = {0};

    TB_TEST_REQUIRE_UINT(tb_rhi_texture_create(device, &desc, &made, NULL), ==, TB_RHI_OK);
    return made;
}

static void submit(tb_rhi_device *device, tb_rhi_command_list *list)
{
    uint64_t submission = 0;

    TB_TEST_REQUIRE_UINT(tb_rhi_submit(device, &list, 1, &submission), ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_rhi_wait(device, submission), ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(tb_rhi_completed(device), >=, submission);
}

/* Bytes go from upload memory through two buffers of the GPU's and a region of a
 * texture, whose rows are farther apart in a buffer than they are long, and
 * back; what lies between the rows is left alone. */
TB_TEST(rhi_opengl, copies_go_through_the_gpu)
{
    static uint8_t sent[COPIED] = {0};
    static uint8_t received[COPIED] = {0};
    uint8_t padding[SIDE * PITCH] = {0};
    uint8_t pixels[SIDE * PITCH] = {0};
    const tb_rhi_rect region = {.x = 2, .y = 3, .width = 5, .height = 4};
    tb_rhi_device *const device = open_device();
    const tb_rhi_buffer upload = make_buffer(device, COPIED, 0, TB_RHI_MEMORY_UPLOAD);
    const tb_rhi_buffer first =
        make_buffer(device, COPIED, TB_RHI_BUFFER_VERTEX, TB_RHI_MEMORY_GPU);
    const tb_rhi_buffer second =
        make_buffer(device, COPIED, TB_RHI_BUFFER_VERTEX, TB_RHI_MEMORY_GPU);
    const tb_rhi_buffer readback = make_buffer(device, COPIED, 0, TB_RHI_MEMORY_READBACK);
    const tb_rhi_buffer blank = make_buffer(device, sizeof(padding), 0, TB_RHI_MEMORY_UPLOAD);
    const tb_rhi_buffer image = make_buffer(device, sizeof(pixels), 0, TB_RHI_MEMORY_READBACK);
    const tb_rhi_texture color = make_color(device);

    for (size_t index = 0; index < COPIED; index++)
    {
        sent[index] = (uint8_t)(index * 7u + index / 256u);
    }
    memset(padding, PADDING, sizeof(padding));
    /* Written in two parts, the later first. */
    tb_rhi_buffer_write(device, upload, COPIED / 2, sent + COPIED / 2, COPIED / 2);
    tb_rhi_buffer_write(device, upload, 0, sent, COPIED / 2);
    tb_rhi_buffer_write(device, blank, 0, padding, sizeof(padding));

    tb_rhi_command_list *const list = tb_rhi_command_list_begin(device);
    tb_rhi_cmd_copy_buffer(list, first, 0, upload, 0, COPIED);
    tb_rhi_cmd_copy_buffer(list, second, 4, first, 0, COPIED - 4);
    tb_rhi_cmd_copy_buffer(list, readback, 0, second, 4, COPIED - 4);
    tb_rhi_cmd_copy_buffer(list, image, 0, blank, 0, sizeof(padding));
    tb_rhi_cmd_copy_buffer_to_texture(list, TB_TEMPORARY(tb_rhi_texture_copy, .buffer = first,
                                                         .offset = SKIPPED, .row_pitch = PITCH,
                                                         .texture = color, .region = region));
    tb_rhi_cmd_copy_texture_to_buffer(list, TB_TEMPORARY(tb_rhi_texture_copy, .buffer = image,
                                                         .row_pitch = PITCH, .texture = color,
                                                         .region = region));
    submit(device, list);
    tb_rhi_buffer_read(device, readback, 0, received, COPIED - 4);
    tb_rhi_buffer_read(device, image, 0, pixels, sizeof(pixels));
    TB_TEST_EXPECT(memcmp(sent, received, COPIED - 4) == 0);
    for (size_t y = 0; y < region.height; y++)
    {
        TB_TEST_CONTEXT("row %zu", y);
        TB_TEST_EXPECT(memcmp(pixels + y * PITCH, sent + SKIPPED + y * PITCH, region.width * 4u) ==
                       0);
        TB_TEST_EXPECT_UINT(pixels[y * PITCH + region.width * 4u], ==, PADDING);
    }

    tb_rhi_texture_destroy(device, color);
    tb_rhi_buffer_destroy(device, image);
    tb_rhi_buffer_destroy(device, blank);
    tb_rhi_buffer_destroy(device, readback);
    tb_rhi_buffer_destroy(device, second);
    tb_rhi_buffer_destroy(device, first);
    tb_rhi_buffer_destroy(device, upload);
    tb_rhi_device_destroy(device);
}

/* Each draw of a list has the constants it was recorded with: push constants of
 * its own, and the buffer an index names in a constant buffer that the GPU's
 * copies filled. So it is in a target made after another was destroyed. */
TB_TEST(rhi_opengl, each_draw_has_its_own_constants)
{
    static const char vertex[] =
        "#version 410 core\n"
        "const vec2 points[3] = vec2[3](vec2(-1,-1),vec2(3,-1),vec2(-1,3));\n"
        "void main(){gl_Position=vec4(points[gl_VertexID],0,1);}\n";
    static const char pixel[] = "#version 410 core\n"
                                "// gl_bind 0 1 4 0\n"
                                "layout(std140) uniform tb_fb0 { uvec4 push; };\n"
                                "layout(std140) uniform tb_fb1 { uvec4 constants; };\n"
                                "uniform usamplerBuffer tb_fh0[1];\n"
                                "out vec4 color;\n"
                                "void main(){color=vec4(float(push.x)/255.0,\n"
                                "  float(texelFetch(tb_fh0[0],0).x)/255.0,\n"
                                "  float(constants.x)/255.0,1);}\n";
    tb_rhi_device *const device = open_device();
    const tb_rhi_buffer upload = make_buffer(device, 256, 0, TB_RHI_MEMORY_UPLOAD);
    const tb_rhi_buffer between = make_buffer(device, 256, TB_RHI_BUFFER_VERTEX, TB_RHI_MEMORY_GPU);
    const tb_rhi_buffer constants =
        make_buffer(device, 256, TB_RHI_BUFFER_CONSTANT, TB_RHI_MEMORY_GPU);
    const tb_rhi_buffer named =
        make_buffer(device, 16, TB_RHI_BUFFER_SHADER_READ, TB_RHI_MEMORY_UPLOAD);
    const tb_rhi_buffer readback = make_buffer(device, SIDE * PITCH, 0, TB_RHI_MEMORY_READBACK);
    tb_rhi_graphics_pipeline_desc desc = {
        .colors = {TB_RHI_FORMAT_R8G8B8A8_UNORM}, .color_count = 1, .name = "constants"};
    const uint32_t green = 77;

    desc.vertex = make_shader(device, TB_RHI_STAGE_VERTEX, vertex);
    desc.pixel = make_shader(device, TB_RHI_STAGE_PIXEL, pixel);
    const tb_rhi_pipeline pipeline = make_pipeline(device, &desc);
    tb_rhi_buffer_write(device, named, 0, &green, sizeof(green));
    for (uint32_t round = 0; round < 2; round++)
    {
        const uint32_t values[4] = {100u + round, tb_rhi_buffer_index(device, named)};
        const tb_rhi_texture color = make_color(device);
        const tb_rhi_pass pass = {.colors = {{.texture = color, .load = TB_RHI_LOAD_CLEAR}},
                                  .color_count = 1};
        uint8_t pixels[SIDE * PITCH] = {0};

        tb_rhi_buffer_write(device, upload, 0, values, sizeof(values));
        tb_rhi_command_list *const list = tb_rhi_command_list_begin(device);
        /* Straight from upload memory, then by way of the GPU's. */
        tb_rhi_cmd_copy_buffer(list, between, 0, upload, 0, sizeof(values));
        tb_rhi_cmd_copy_buffer(list, constants, 0, round == 0 ? upload : between, 0,
                               sizeof(values));
        tb_rhi_cmd_begin_pass(list, &pass);
        tb_rhi_cmd_pipeline(list, pipeline);
        tb_rhi_cmd_constant_buffer(list, 0, constants, 0);
        for (uint32_t stripe = 0; stripe < STRIPES; stripe++)
        {
            const uint32_t push = 10u * (stripe + 1u) + round;
            tb_rhi_cmd_scissor(list, TB_LITERAL(tb_rhi_rect){
                                         .x = (int32_t)stripe * 2, .width = 2, .height = SIDE});
            tb_rhi_cmd_push_constants(list, &push, sizeof(push));
            tb_rhi_cmd_draw(list, 3, 1, 0, 0);
        }
        tb_rhi_cmd_end_pass(list);
        tb_rhi_cmd_copy_texture_to_buffer(list,
                                          TB_TEMPORARY(tb_rhi_texture_copy, .buffer = readback,
                                                       .row_pitch = PITCH, .texture = color));
        submit(device, list);
        tb_rhi_buffer_read(device, readback, 0, pixels, sizeof(pixels));
        for (uint32_t stripe = 0; stripe < STRIPES; stripe++)
        {
            const uint8_t *const seen = pixels + PITCH + (size_t)stripe * 8u;
            TB_TEST_CONTEXT("round %u, stripe %u", round, stripe);
            TB_TEST_EXPECT_UINT(seen[0], ==, 10u * (stripe + 1u) + round);
            TB_TEST_EXPECT_UINT(seen[1], ==, green);
            TB_TEST_EXPECT_UINT(seen[2], ==, 100u + round);
        }
        tb_rhi_texture_destroy(device, color);
    }

    tb_rhi_pipeline_destroy(device, pipeline);
    tb_rhi_shader_destroy(device, desc.pixel);
    tb_rhi_shader_destroy(device, desc.vertex);
    tb_rhi_buffer_destroy(device, readback);
    tb_rhi_buffer_destroy(device, named);
    tb_rhi_buffer_destroy(device, constants);
    tb_rhi_buffer_destroy(device, between);
    tb_rhi_buffer_destroy(device, upload);
    tb_rhi_device_destroy(device);
}
