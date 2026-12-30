/* The least of a graphics API, the same on every backend that a GPU's driver is behind:
 * targets clear, buffers and textures copy through the GPU, triangles cover what they
 * should with depth and culling, shaders reach textures, samplers and buffers by the heap
 * indices their constants hold, a compute shader writes a buffer, and the GPU's clock is
 * read. Each case reads back what the GPU made. What only one backend has is in its own
 * file; the software renderer's cases, whose shaders are C, are in tests/rhi/software. */
#include "rhi_rig.h"

#include "badger/test.h"

#include <string.h>

static const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};

/* A pipeline of a shader file's two entries onto one target of RGBA8, to change before it
 * is made. */
static tb_rhi_graphics_pipeline_desc describe(const rig *opened, const char *shader)
{
    return (tb_rhi_graphics_pipeline_desc){.vertex =
                                               rig_shader(opened, shader, TB_RHI_STAGE_VERTEX),
                                           .pixel = rig_shader(opened, shader, TB_RHI_STAGE_PIXEL),
                                           .colors = {TB_RHI_FORMAT_R8G8B8A8_UNORM},
                                           .color_count = 1,
                                           .name = shader};
}

/* Make a pipeline, whose shaders may go once it is made. */
static tb_rhi_pipeline make_pipeline(const rig *opened, const tb_rhi_graphics_pipeline_desc *desc)
{
    tb_rhi_pipeline made = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    const tb_rhi_result result =
        tb_rhi_graphics_pipeline_create(opened->device, desc, &made, &error);

    TB_TEST_CONTEXT("%s: %s", desc->name, error.message);
    TB_TEST_REQUIRE_UINT(result, ==, TB_RHI_OK);
    tb_rhi_shader_destroy(opened->device, desc->vertex);
    tb_rhi_shader_destroy(opened->device, desc->pixel);
    return made;
}

static tb_rhi_texture make_texture(const rig *opened, const tb_rhi_texture_desc *desc)
{
    tb_rhi_texture made = {0};

    TB_TEST_REQUIRE_UINT(tb_rhi_texture_create(opened->device, desc, &made, NULL), ==, TB_RHI_OK);
    return made;
}

/* ------------------------------------------------------------------------- */

static void clear_a_target(tb_rhi_backend backend)
{
    static const float clear[4] = {0.25f, 0.5f, 0.75f, 1.0f};
    rig opened = {0};

    rig_open(&opened, backend);
    const rig_target drawn = rig_target_make(&opened, 8, 4);
    tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened.device);
    tb_rhi_cmd_begin_marker(list, "clear");
    rig_target_begin(list, &drawn, clear);
    tb_rhi_cmd_end_pass(list);
    rig_target_copy_back(list, &drawn);
    tb_rhi_cmd_end_marker(list);
    rig_run(&opened, list);
    TB_TEST_EXPECT(rig_near_pixel(rig_target_pixel(&opened, &drawn, 0, 0), 0xFFBF8040u));
    TB_TEST_EXPECT(rig_near_pixel(rig_target_pixel(&opened, &drawn, 7, 3), 0xFFBF8040u));
    rig_target_free(&opened, &drawn);
    rig_close(&opened);
}

/* Bytes written in two halves go to the GPU's memory and come back through two copies; a
 * list discarded unsubmitted does nothing. */
static void copy_buffers(tb_rhi_backend backend)
{
    rig opened = {0};
    uint32_t written[64] = {0};
    uint32_t read[64] = {0};

    rig_open(&opened, backend);
    for (uint32_t index = 0; index < 64; index++)
    {
        written[index] = index * 2654435761u;
    }
    const tb_rhi_buffer upload =
        rig_buffer(&opened, sizeof(written), TB_RHI_BUFFER_VERTEX, TB_RHI_MEMORY_UPLOAD);
    const tb_rhi_buffer middle =
        rig_buffer(&opened, sizeof(written), TB_RHI_BUFFER_SHADER_READ | TB_RHI_BUFFER_STORAGE,
                   TB_RHI_MEMORY_GPU);
    const tb_rhi_buffer readback = rig_buffer(&opened, sizeof(written), 0, TB_RHI_MEMORY_READBACK);
    tb_rhi_buffer_write(opened.device, upload, 0, written, sizeof(written) / 2);
    tb_rhi_buffer_write(opened.device, upload, sizeof(written) / 2, written + 32,
                        sizeof(written) / 2);
    tb_rhi_command_list_discard(tb_rhi_command_list_begin(opened.device));
    tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened.device);
    tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.buffer = middle,
                                               .before = TB_RHI_STATE_COMMON,
                                               .after = TB_RHI_STATE_COPY_DEST});
    tb_rhi_cmd_copy_buffer(list, middle, 0, upload, 0, sizeof(written));
    tb_rhi_cmd_barriers(
        list,
        (const tb_rhi_barrier[]){
            {.buffer = middle, .before = TB_RHI_STATE_COPY_DEST, .after = TB_RHI_STATE_COPY_SOURCE},
            {.buffer = readback,
             .before = TB_RHI_STATE_COPY_DEST,
             .after = TB_RHI_STATE_COPY_DEST}},
        2);
    tb_rhi_cmd_copy_buffer(list, readback, 0, middle, 0, sizeof(written));
    rig_run(&opened, list);
    tb_rhi_buffer_read(opened.device, readback, 0, read, sizeof(read));
    TB_TEST_EXPECT_BYTES(read, written, sizeof(read));
    tb_rhi_buffer_destroy(opened.device, upload);
    tb_rhi_buffer_destroy(opened.device, middle);
    tb_rhi_buffer_destroy(opened.device, readback);
    rig_close(&opened);
}

/* Texels uploaded to the second level of a texture's second layer come back from it. */
static void copy_a_texture_level(tb_rhi_backend backend)
{
    enum
    {
        ROWS = 4
    };
    rig opened = {0};
    uint8_t texels[RIG_PITCH * ROWS] = {0};
    uint8_t read[RIG_PITCH * ROWS] = {0};

    rig_open(&opened, backend);
    for (size_t index = 0; index < sizeof(texels); index++)
    {
        texels[index] = (uint8_t)(index * 7u);
    }
    const tb_rhi_buffer staging = rig_buffer(&opened, sizeof(texels), 0, TB_RHI_MEMORY_UPLOAD);
    const tb_rhi_buffer readback = rig_buffer(&opened, sizeof(read), 0, TB_RHI_MEMORY_READBACK);
    const tb_rhi_texture texture =
        make_texture(&opened, &(tb_rhi_texture_desc){.format = TB_RHI_FORMAT_R8G8B8A8_UNORM,
                                                     .width = 8,
                                                     .height = 8,
                                                     .layers = 2,
                                                     .mips = 2,
                                                     .usage = TB_RHI_TEXTURE_SAMPLED});
    tb_rhi_texture_copy copy = {
        .buffer = staging, .row_pitch = RIG_PITCH, .texture = texture, .mip = 1, .layer = 1};
    tb_rhi_buffer_write(opened.device, staging, 0, texels, sizeof(texels));
    tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened.device);
    tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.texture = texture,
                                               .before = TB_RHI_STATE_COMMON,
                                               .after = TB_RHI_STATE_COPY_DEST});
    tb_rhi_cmd_copy_buffer_to_texture(list, &copy);
    tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.texture = texture,
                                               .before = TB_RHI_STATE_COPY_DEST,
                                               .after = TB_RHI_STATE_COPY_SOURCE});
    copy.buffer = readback;
    tb_rhi_cmd_copy_texture_to_buffer(list, &copy);
    rig_run(&opened, list);
    tb_rhi_buffer_read(opened.device, readback, 0, read, sizeof(read));
    for (size_t row = 0; row < ROWS; row++)
    {
        TB_TEST_CONTEXT("row %zu", row);
        TB_TEST_EXPECT_BYTES(&read[row * RIG_PITCH], &texels[row * RIG_PITCH], 16);
    }
    tb_rhi_texture_destroy(opened.device, texture);
    tb_rhi_buffer_destroy(opened.device, staging);
    tb_rhi_buffer_destroy(opened.device, readback);
    rig_close(&opened);
}

/* A triangle that covers the target paints every pixel the color its push constants
 * give. */
static void cover_with_a_triangle(tb_rhi_backend backend)
{
    static const float green[4] = {0.0f, 1.0f, 0.0f, 1.0f};
    rig opened = {0};

    rig_open(&opened, backend);
    const rig_target drawn = rig_target_make(&opened, 16, 16);
    const tb_rhi_graphics_pipeline_desc desc = describe(&opened, "triangle");
    const tb_rhi_pipeline pipeline = make_pipeline(&opened, &desc);
    tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened.device);
    rig_target_begin(list, &drawn, black);
    tb_rhi_cmd_pipeline(list, pipeline);
    tb_rhi_cmd_push_constants(list, green, sizeof(green));
    tb_rhi_cmd_draw(list, 3, 1, 0, 0);
    tb_rhi_cmd_end_pass(list);
    rig_target_copy_back(list, &drawn);
    rig_run(&opened, list);
    for (uint32_t y = 0; y < 16; y += 5)
    {
        for (uint32_t x = 0; x < 16; x += 5)
        {
            TB_TEST_EXPECT_HEX(rig_target_pixel(&opened, &drawn, x, y), ==, 0xFF00FF00u);
        }
    }
    tb_rhi_pipeline_destroy(opened.device, pipeline);
    rig_target_free(&opened, &drawn);
    rig_close(&opened);
}

typedef struct vertex
{
    float position[3];
    float color[4];
} vertex;

/* Indexed vertices draw two quads, wound clockwise as D3D sees them and culled at their
 * backs; the nearer, drawn first, hides the farther where they overlap, by reversed depth,
 * and the left one is at the left. The depth reads back too. */
static void draw_indexed_with_depth(tb_rhi_backend backend)
{
    /* The left half red and near; all of it blue and far. */
    static const vertex vertices[8] = {
        {{-1, 1, 0.75f}, {1, 0, 0, 1}}, {{0, 1, 0.75f}, {1, 0, 0, 1}},
        {{0, -1, 0.75f}, {1, 0, 0, 1}}, {{-1, -1, 0.75f}, {1, 0, 0, 1}},
        {{-1, 1, 0.25f}, {0, 0, 1, 1}}, {{1, 1, 0.25f}, {0, 0, 1, 1}},
        {{1, -1, 0.25f}, {0, 0, 1, 1}}, {{-1, -1, 0.25f}, {0, 0, 1, 1}}};
    static const uint16_t indices[12] = {0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7};
    static const tb_rhi_vertex_attribute attributes[2] = {
        {.semantic = "POSITION", .format = TB_RHI_FORMAT_R32G32B32_FLOAT},
        {.semantic = "COLOR", .format = TB_RHI_FORMAT_R32G32B32A32_FLOAT, .offset = 12}};
    rig opened = {0};
    tb_rhi_pass pass = {.color_count = 1};
    float near_depth = 0.0f;

    rig_open(&opened, backend);
    const rig_target drawn = rig_target_make(&opened, 16, 16);
    const tb_rhi_texture depth = make_texture(
        &opened, &(tb_rhi_texture_desc){.format = TB_RHI_FORMAT_D32_FLOAT,
                                        .width = 16,
                                        .height = 16,
                                        .usage = TB_RHI_TEXTURE_DEPTH | TB_RHI_TEXTURE_SAMPLED});
    const tb_rhi_buffer geometry =
        rig_buffer(&opened, sizeof(vertices), TB_RHI_BUFFER_VERTEX, TB_RHI_MEMORY_UPLOAD);
    const tb_rhi_buffer index_buffer =
        rig_buffer(&opened, sizeof(indices), TB_RHI_BUFFER_INDEX, TB_RHI_MEMORY_UPLOAD);
    const tb_rhi_buffer depth_back =
        rig_buffer(&opened, (uint64_t)RIG_PITCH * 16, 0, TB_RHI_MEMORY_READBACK);
    tb_rhi_buffer_write(opened.device, geometry, 0, vertices, sizeof(vertices));
    tb_rhi_buffer_write(opened.device, index_buffer, 0, indices, sizeof(indices));
    tb_rhi_graphics_pipeline_desc desc = describe(&opened, "vertex_color");
    desc.attributes = attributes;
    desc.attribute_count = 2;
    desc.buffers[0] = (tb_rhi_vertex_buffer_layout){.stride = sizeof(vertex)};
    desc.buffer_count = 1;
    desc.cull = TB_RHI_CULL_BACK;
    desc.clockwise_front = true;
    desc.depth_test = true;
    desc.depth_write = true;
    desc.depth_compare = TB_RHI_COMPARE_GREATER;
    desc.depth = TB_RHI_FORMAT_D32_FLOAT;
    const tb_rhi_pipeline pipeline = make_pipeline(&opened, &desc);

    tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened.device);
    tb_rhi_cmd_barriers(
        list,
        (const tb_rhi_barrier[]){
            {.texture = drawn.texture,
             .before = TB_RHI_STATE_COMMON,
             .after = TB_RHI_STATE_RENDER_TARGET},
            {.texture = depth, .before = TB_RHI_STATE_COMMON, .after = TB_RHI_STATE_DEPTH_WRITE}},
        2);
    pass.colors[0] = (tb_rhi_color_target){.texture = drawn.texture, .load = TB_RHI_LOAD_CLEAR};
    memcpy(pass.colors[0].clear, black, sizeof(black));
    pass.depth = (tb_rhi_depth_target){.texture = depth, .load = TB_RHI_LOAD_CLEAR, .clear = 0.0f};
    tb_rhi_cmd_begin_pass(list, &pass);
    tb_rhi_cmd_viewport(list, 0.0f, 0.0f, 16.0f, 16.0f, 0.0f, 1.0f);
    tb_rhi_cmd_scissor(list, (tb_rhi_rect){0, 0, 16, 16});
    tb_rhi_cmd_pipeline(list, pipeline);
    tb_rhi_cmd_vertex_buffer(list, 0, geometry, 0);
    tb_rhi_cmd_index_buffer(list, index_buffer, 0, TB_RHI_FORMAT_R16_UINT);
    tb_rhi_cmd_draw_indexed(list, 12, 1, 0, 0, 0);
    tb_rhi_cmd_end_pass(list);
    rig_target_copy_back(list, &drawn);
    tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.texture = depth,
                                               .before = TB_RHI_STATE_DEPTH_WRITE,
                                               .after = TB_RHI_STATE_COPY_SOURCE});
    tb_rhi_cmd_copy_texture_to_buffer(
        list,
        &(tb_rhi_texture_copy){.buffer = depth_back, .row_pitch = RIG_PITCH, .texture = depth});
    rig_run(&opened, list);
    TB_TEST_EXPECT_HEX(rig_target_pixel(&opened, &drawn, 2, 8), ==, 0xFF0000FFu);
    TB_TEST_EXPECT_HEX(rig_target_pixel(&opened, &drawn, 13, 8), ==, 0xFFFF0000u);
    tb_rhi_buffer_read(opened.device, depth_back, (uint64_t)8 * RIG_PITCH + 2 * 4, &near_depth,
                       sizeof(near_depth));
    TB_TEST_EXPECT_FLOAT(near_depth, ==, 0.75f);

    tb_rhi_pipeline_destroy(opened.device, pipeline);
    tb_rhi_buffer_destroy(opened.device, geometry);
    tb_rhi_buffer_destroy(opened.device, index_buffer);
    tb_rhi_buffer_destroy(opened.device, depth_back);
    tb_rhi_texture_destroy(opened.device, depth);
    rig_target_free(&opened, &drawn);
    rig_close(&opened);
}

/* A shader samples a texture through the heap indices of the texture and of a point sampler
 * that its push constants hold, so each pixel is its texel, the top row of the texture at
 * the top of the target. */
static void sample_by_index(tb_rhi_backend backend)
{
    static const uint32_t texels[4] = {0xFF0000FFu, 0xFF00FF00u, 0xFFFF0000u, 0xFFFFFFFFu};
    rig opened = {0};
    tb_rhi_sampler sampler = {0};

    rig_open(&opened, backend);
    if ((opened.info.features & TB_RHI_FEATURE_HEAP_INDICES) == 0)
    {
        rig_close(&opened);
        TB_TEST_SKIP("this device has no heap indices");
    }
    const rig_target drawn = rig_target_make(&opened, 2, 2);
    const tb_rhi_texture texture =
        make_texture(&opened, &(tb_rhi_texture_desc){.format = TB_RHI_FORMAT_R8G8B8A8_UNORM,
                                                     .width = 2,
                                                     .height = 2,
                                                     .usage = TB_RHI_TEXTURE_SAMPLED});
    TB_TEST_REQUIRE_UINT(
        tb_rhi_sampler_create(opened.device,
                              &(tb_rhi_sampler_desc){.min_filter = TB_RHI_FILTER_NEAREST,
                                                     .mag_filter = TB_RHI_FILTER_NEAREST,
                                                     .mip_filter = TB_RHI_FILTER_NEAREST,
                                                     .address_u = TB_RHI_ADDRESS_CLAMP,
                                                     .address_v = TB_RHI_ADDRESS_CLAMP},
                              &sampler, NULL),
        ==, TB_RHI_OK);
    const tb_rhi_buffer staging = rig_buffer(&opened, RIG_PITCH * 2, 0, TB_RHI_MEMORY_UPLOAD);
    tb_rhi_buffer_write(opened.device, staging, 0, &texels[0], 8);
    tb_rhi_buffer_write(opened.device, staging, RIG_PITCH, &texels[2], 8);
    const tb_rhi_graphics_pipeline_desc desc = describe(&opened, "textured");
    const tb_rhi_pipeline pipeline = make_pipeline(&opened, &desc);
    const uint32_t draw[2] = {tb_rhi_texture_index(opened.device, texture),
                              tb_rhi_sampler_index(opened.device, sampler)};

    tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened.device);
    tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.texture = texture,
                                               .before = TB_RHI_STATE_COMMON,
                                               .after = TB_RHI_STATE_COPY_DEST});
    tb_rhi_cmd_copy_buffer_to_texture(
        list,
        &(tb_rhi_texture_copy){.buffer = staging, .row_pitch = RIG_PITCH, .texture = texture});
    tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.texture = texture,
                                               .before = TB_RHI_STATE_COPY_DEST,
                                               .after = TB_RHI_STATE_SHADER_READ});
    rig_target_begin(list, &drawn, black);
    tb_rhi_cmd_pipeline(list, pipeline);
    tb_rhi_cmd_push_constants(list, draw, sizeof(draw));
    tb_rhi_cmd_draw(list, 3, 1, 0, 0);
    tb_rhi_cmd_end_pass(list);
    rig_target_copy_back(list, &drawn);
    rig_run(&opened, list);
    TB_TEST_EXPECT_HEX(rig_target_pixel(&opened, &drawn, 0, 0), ==, texels[0]);
    TB_TEST_EXPECT_HEX(rig_target_pixel(&opened, &drawn, 1, 0), ==, texels[1]);
    TB_TEST_EXPECT_HEX(rig_target_pixel(&opened, &drawn, 0, 1), ==, texels[2]);
    TB_TEST_EXPECT_HEX(rig_target_pixel(&opened, &drawn, 1, 1), ==, texels[3]);

    tb_rhi_pipeline_destroy(opened.device, pipeline);
    tb_rhi_sampler_destroy(opened.device, sampler);
    tb_rhi_texture_destroy(opened.device, texture);
    tb_rhi_buffer_destroy(opened.device, staging);
    rig_target_free(&opened, &drawn);
    rig_close(&opened);
}

/* A compute shader writes a buffer it reaches by the index its push constants hold, scaled
 * by a value from a constant buffer, bound at an offset. */
static void compute_by_index(tb_rhi_backend backend)
{
    enum
    {
        WORDS = 100,
        OFFSET = 256 /* what every backend can bind a constant buffer at */
    };
    const uint32_t scale = 3;
    rig opened = {0};
    tb_rhi_pipeline pipeline = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    uint32_t read[WORDS] = {0};

    rig_open(&opened, backend);
    if ((opened.info.features & TB_RHI_FEATURE_HEAP_INDICES) == 0 ||
        (opened.info.features & TB_RHI_FEATURE_RASTER_ONLY) != 0)
    {
        rig_close(&opened);
        TB_TEST_SKIP("this device has no compute shaders that reach a buffer by its index");
    }
    const tb_rhi_buffer output =
        rig_buffer(&opened, sizeof(read), TB_RHI_BUFFER_STORAGE, TB_RHI_MEMORY_GPU);
    const tb_rhi_buffer constants =
        rig_buffer(&opened, 2 * OFFSET, TB_RHI_BUFFER_CONSTANT, TB_RHI_MEMORY_UPLOAD);
    const tb_rhi_buffer readback = rig_buffer(&opened, sizeof(read), 0, TB_RHI_MEMORY_READBACK);
    tb_rhi_buffer_write(opened.device, constants, OFFSET, &scale, sizeof(scale));
    const tb_rhi_compute_pipeline_desc desc = {
        .compute = rig_shader(&opened, "fill", TB_RHI_STAGE_COMPUTE), .name = "fill"};
    const tb_rhi_result made =
        tb_rhi_compute_pipeline_create(opened.device, &desc, &pipeline, &error);
    TB_TEST_CONTEXT("%s", error.message);
    TB_TEST_REQUIRE_UINT(made, ==, TB_RHI_OK);
    const uint32_t dispatch[2] = {tb_rhi_buffer_storage_index(opened.device, output), WORDS};

    tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened.device);
    tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.buffer = output,
                                               .before = TB_RHI_STATE_COMMON,
                                               .after = TB_RHI_STATE_STORAGE});
    tb_rhi_cmd_pipeline(list, pipeline);
    tb_rhi_cmd_push_constants(list, dispatch, sizeof(dispatch));
    tb_rhi_cmd_constant_buffer(list, 0, constants, OFFSET);
    tb_rhi_cmd_dispatch(list, 2, 1, 1);
    tb_rhi_cmd_barriers(
        list,
        (const tb_rhi_barrier[]){
            {.buffer = output, .before = TB_RHI_STATE_STORAGE, .after = TB_RHI_STATE_STORAGE},
            {.buffer = output, .before = TB_RHI_STATE_STORAGE, .after = TB_RHI_STATE_COPY_SOURCE}},
        2);
    tb_rhi_cmd_copy_buffer(list, readback, 0, output, 0, sizeof(read));
    rig_run(&opened, list);
    tb_rhi_buffer_read(opened.device, readback, 0, read, sizeof(read));
    TB_TEST_EXPECT_UINT(read[0], ==, 0);
    TB_TEST_EXPECT_UINT(read[1], ==, 3);
    TB_TEST_EXPECT_UINT(read[99], ==, 297);

    tb_rhi_pipeline_destroy(opened.device, pipeline);
    tb_rhi_shader_destroy(opened.device, desc.compute);
    tb_rhi_buffer_destroy(opened.device, output);
    tb_rhi_buffer_destroy(opened.device, constants);
    tb_rhi_buffer_destroy(opened.device, readback);
    rig_close(&opened);
}

/* What is no shader in the backend's language is refused, with a reason. */
static void refuse_what_is_no_shader(tb_rhi_backend backend)
{
    static const char bytes[] = "this is no shader";
    rig opened = {0};
    tb_rhi_shader shader = {0};
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    rig_open(&opened, backend);
    TB_TEST_EXPECT_UINT(tb_rhi_shader_create(opened.device,
                                             &(tb_rhi_shader_desc){.stage = TB_RHI_STAGE_PIXEL,
                                                                   .code = bytes,
                                                                   .size = sizeof(bytes) - 1},
                                             &shader, &error),
                        ==, TB_RHI_SYSTEM_ERROR);
    TB_TEST_EXPECT(error.message[0] != '\0');
    rig_close(&opened);
}

/* The GPU writes its clock where it is asked to, in a pass and out of one, the later the
 * greater; a list made again begins again. */
static void stamp_in_order(tb_rhi_backend backend)
{
    rig opened = {0};

    rig_open(&opened, backend);
    if ((opened.info.features & TB_RHI_FEATURE_TIMESTAMPS) == 0)
    {
        rig_close(&opened);
        TB_TEST_SKIP("this device has no timestamps");
    }
    const rig_target drawn = rig_target_make(&opened, 8, 4);
    const tb_rhi_buffer stamps =
        rig_buffer(&opened, 5 * sizeof(uint64_t), 0, TB_RHI_MEMORY_READBACK);
    TB_TEST_REQUIRE_UINT(opened.info.timestamp_frequency, >, 0);
    for (int round = 0; round < 2; round++)
    {
        uint64_t ticks[5] = {0};
        tb_rhi_command_list *const list = tb_rhi_command_list_begin(opened.device);
        tb_rhi_cmd_timestamp(list, stamps, 0);
        rig_target_begin(list, &drawn, black);
        tb_rhi_cmd_timestamp(list, stamps, 8);
        tb_rhi_cmd_end_pass(list);
        tb_rhi_cmd_timestamp(list, stamps, 32);
        rig_run(&opened, list);
        tb_rhi_buffer_read(opened.device, stamps, 0, ticks, sizeof(ticks));
        TB_TEST_CONTEXT("round %d", round);
        TB_TEST_EXPECT_UINT(ticks[0], >, 0);
        TB_TEST_EXPECT_UINT(ticks[1], >=, ticks[0]);
        TB_TEST_EXPECT_UINT(ticks[4], >=, ticks[1]);
    }
    tb_rhi_buffer_destroy(opened.device, stamps);
    rig_target_free(&opened, &drawn);
    rig_close(&opened);
}

/* ------------------------------------------------------------------------- */

TB_TEST(rhi_draw, a_cleared_target_reads_back_on_d3d12)
{
    clear_a_target(TB_RHI_BACKEND_D3D12);
}

TB_TEST(rhi_draw, a_cleared_target_reads_back_on_d3d11)
{
    clear_a_target(TB_RHI_BACKEND_D3D11);
}

TB_TEST(rhi_draw, a_cleared_target_reads_back_on_vulkan)
{
    clear_a_target(TB_RHI_BACKEND_VULKAN);
}

TB_TEST(rhi_draw, a_cleared_target_reads_back_on_metal)
{
    clear_a_target(TB_RHI_BACKEND_METAL);
}

TB_TEST(rhi_draw, a_cleared_target_reads_back_on_opengl)
{
    clear_a_target(TB_RHI_BACKEND_OPENGL);
}

TB_TEST(rhi_draw, buffers_copy_through_the_gpu_on_d3d12)
{
    copy_buffers(TB_RHI_BACKEND_D3D12);
}

TB_TEST(rhi_draw, buffers_copy_through_the_gpu_on_d3d11)
{
    copy_buffers(TB_RHI_BACKEND_D3D11);
}

TB_TEST(rhi_draw, buffers_copy_through_the_gpu_on_vulkan)
{
    copy_buffers(TB_RHI_BACKEND_VULKAN);
}

TB_TEST(rhi_draw, buffers_copy_through_the_gpu_on_metal)
{
    copy_buffers(TB_RHI_BACKEND_METAL);
}

TB_TEST(rhi_draw, buffers_copy_through_the_gpu_on_opengl)
{
    copy_buffers(TB_RHI_BACKEND_OPENGL);
}

TB_TEST(rhi_draw, a_texture_level_uploads_and_reads_back_on_d3d12)
{
    copy_a_texture_level(TB_RHI_BACKEND_D3D12);
}

TB_TEST(rhi_draw, a_texture_level_uploads_and_reads_back_on_d3d11)
{
    copy_a_texture_level(TB_RHI_BACKEND_D3D11);
}

TB_TEST(rhi_draw, a_texture_level_uploads_and_reads_back_on_vulkan)
{
    copy_a_texture_level(TB_RHI_BACKEND_VULKAN);
}

TB_TEST(rhi_draw, a_texture_level_uploads_and_reads_back_on_metal)
{
    copy_a_texture_level(TB_RHI_BACKEND_METAL);
}

TB_TEST(rhi_draw, a_texture_level_uploads_and_reads_back_on_opengl)
{
    copy_a_texture_level(TB_RHI_BACKEND_OPENGL);
}

TB_TEST(rhi_draw, a_triangle_covers_the_target_on_d3d12)
{
    cover_with_a_triangle(TB_RHI_BACKEND_D3D12);
}

TB_TEST(rhi_draw, a_triangle_covers_the_target_on_d3d11)
{
    cover_with_a_triangle(TB_RHI_BACKEND_D3D11);
}

TB_TEST(rhi_draw, a_triangle_covers_the_target_on_vulkan)
{
    cover_with_a_triangle(TB_RHI_BACKEND_VULKAN);
}

TB_TEST(rhi_draw, a_triangle_covers_the_target_on_metal)
{
    cover_with_a_triangle(TB_RHI_BACKEND_METAL);
}

TB_TEST(rhi_draw, a_triangle_covers_the_target_on_opengl)
{
    cover_with_a_triangle(TB_RHI_BACKEND_OPENGL);
}

TB_TEST(rhi_draw, indexed_vertices_draw_with_depth_on_d3d12)
{
    draw_indexed_with_depth(TB_RHI_BACKEND_D3D12);
}

TB_TEST(rhi_draw, indexed_vertices_draw_with_depth_on_d3d11)
{
    draw_indexed_with_depth(TB_RHI_BACKEND_D3D11);
}

TB_TEST(rhi_draw, indexed_vertices_draw_with_depth_on_vulkan)
{
    draw_indexed_with_depth(TB_RHI_BACKEND_VULKAN);
}

TB_TEST(rhi_draw, indexed_vertices_draw_with_depth_on_metal)
{
    draw_indexed_with_depth(TB_RHI_BACKEND_METAL);
}

TB_TEST(rhi_draw, indexed_vertices_draw_with_depth_on_opengl)
{
    draw_indexed_with_depth(TB_RHI_BACKEND_OPENGL);
}

TB_TEST(rhi_draw, shaders_sample_textures_by_index_on_d3d12)
{
    sample_by_index(TB_RHI_BACKEND_D3D12);
}

TB_TEST(rhi_draw, shaders_sample_textures_by_index_on_d3d11)
{
    sample_by_index(TB_RHI_BACKEND_D3D11);
}

TB_TEST(rhi_draw, shaders_sample_textures_by_index_on_vulkan)
{
    sample_by_index(TB_RHI_BACKEND_VULKAN);
}

TB_TEST(rhi_draw, shaders_sample_textures_by_index_on_metal)
{
    sample_by_index(TB_RHI_BACKEND_METAL);
}

TB_TEST(rhi_draw, shaders_sample_textures_by_index_on_opengl)
{
    sample_by_index(TB_RHI_BACKEND_OPENGL);
}

TB_TEST(rhi_draw, compute_writes_a_buffer_by_index_on_d3d12)
{
    compute_by_index(TB_RHI_BACKEND_D3D12);
}

TB_TEST(rhi_draw, compute_writes_a_buffer_by_index_on_d3d11)
{
    compute_by_index(TB_RHI_BACKEND_D3D11);
}

TB_TEST(rhi_draw, compute_writes_a_buffer_by_index_on_vulkan)
{
    compute_by_index(TB_RHI_BACKEND_VULKAN);
}

TB_TEST(rhi_draw, compute_writes_a_buffer_by_index_on_metal)
{
    compute_by_index(TB_RHI_BACKEND_METAL);
}

TB_TEST(rhi_draw, what_is_no_shader_is_refused_on_d3d12)
{
    refuse_what_is_no_shader(TB_RHI_BACKEND_D3D12);
}

TB_TEST(rhi_draw, what_is_no_shader_is_refused_on_d3d11)
{
    refuse_what_is_no_shader(TB_RHI_BACKEND_D3D11);
}

TB_TEST(rhi_draw, what_is_no_shader_is_refused_on_vulkan)
{
    refuse_what_is_no_shader(TB_RHI_BACKEND_VULKAN);
}

TB_TEST(rhi_draw, what_is_no_shader_is_refused_on_metal)
{
    refuse_what_is_no_shader(TB_RHI_BACKEND_METAL);
}

TB_TEST(rhi_draw, what_is_no_shader_is_refused_on_opengl)
{
    refuse_what_is_no_shader(TB_RHI_BACKEND_OPENGL);
}

TB_TEST(rhi_draw, timestamps_are_written_in_order_on_d3d12)
{
    stamp_in_order(TB_RHI_BACKEND_D3D12);
}

TB_TEST(rhi_draw, timestamps_are_written_in_order_on_d3d11)
{
    stamp_in_order(TB_RHI_BACKEND_D3D11);
}

TB_TEST(rhi_draw, timestamps_are_written_in_order_on_vulkan)
{
    stamp_in_order(TB_RHI_BACKEND_VULKAN);
}

TB_TEST(rhi_draw, timestamps_are_written_in_order_on_metal)
{
    stamp_in_order(TB_RHI_BACKEND_METAL);
}

TB_TEST(rhi_draw, timestamps_are_written_in_order_on_opengl)
{
    stamp_in_order(TB_RHI_BACKEND_OPENGL);
}
