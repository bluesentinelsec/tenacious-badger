/* The software renderer as a device: what it says of itself and refuses, its constants,
 * its depth, its colors and its copies. No window and no GPU. */
#include "soft_easel.h"

#include "badger/str.h"

#include "badger/test.h"
#include "rhi/software/soft_internal.h"

#include <math.h>

static const float red[4] = {1.0f, 0.0f, 0.0f, 1.0f};
static const float green[4] = {0.0f, 1.0f, 0.0f, 1.0f};
static const float dim[4] = {0.25f, 0.5f, 0.0f, 0.5f};

static void expect_reason(const tb_rhi_error *error, const char *part)
{
    const size_t length = tb_str_length(error->message);

    TB_TEST_CONTEXT("the reason: %s", error->message);
    TB_TEST_EXPECT(tb_str_find(error->message, 0, length, part) < length);
}

/* It is a renderer that runs on the CPU, with bindless resources and a clock, without
 * compute or rays; and what it lacks it refuses with a reason. */
TB_TEST(soft_device, it_says_what_it_is_and_what_it_lacks)
{
    static const tb_rhi_shader_desc unknown = {
        .stage = TB_RHI_STAGE_PIXEL, .code = "?", .size = 1, .name = "odd one"};
    static const tb_rhi_shader_desc compute = {
        .stage = TB_RHI_STAGE_COMPUTE, .code = "?", .size = 1};
    static const tb_rhi_texture_desc many = {.format = TB_RHI_FORMAT_R8G8B8A8_UNORM,
                                             .width = 8,
                                             .height = 8,
                                             .samples = 4,
                                             .usage = TB_RHI_TEXTURE_RENDER_TARGET};
    easel *const e = easel_open();
    tb_rhi_device_info info = TB_ZERO;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_rhi_shader shader = {0};
    tb_rhi_pipeline pipeline = {0};
    tb_rhi_texture texture = {0};

    tb_rhi_device_info_of(e->device, &info);
    TB_TEST_EXPECT_UINT(info.backend, ==, TB_RHI_BACKEND_SOFTWARE);
    TB_TEST_EXPECT(info.software);
    TB_TEST_EXPECT((info.features & TB_RHI_FEATURE_HEAP_INDICES) != 0);
    TB_TEST_EXPECT((info.features & TB_RHI_FEATURE_RASTER_ONLY) != 0);
    TB_TEST_EXPECT((info.features & TB_RHI_FEATURE_RAY_QUERY) == 0);
    TB_TEST_EXPECT_UINT(info.timestamp_frequency, ==, TB_SOFT_TICKS);

    TB_TEST_EXPECT_UINT(tb_rhi_shader_create(e->device, &unknown, &shader, &error), ==,
                        TB_RHI_UNAVAILABLE);
    expect_reason(&error, "odd one");
    TB_TEST_EXPECT_UINT(tb_rhi_shader_create(e->device, &compute, &shader, &error), ==,
                        TB_RHI_UNAVAILABLE);
    expect_reason(&error, "compute");
    TB_TEST_EXPECT_UINT(tb_rhi_texture_create(e->device, &many, &texture, &error), ==,
                        TB_RHI_UNAVAILABLE);
    expect_reason(&error, "sample");

    tb_rhi_graphics_pipeline_desc desc = easel_describe(e, VS_THROUGH, PS_COLOR);
    desc.samples = 4;
    TB_TEST_EXPECT_UINT(tb_rhi_graphics_pipeline_create(e->device, &desc, &pipeline, &error), ==,
                        TB_RHI_UNAVAILABLE);
    desc = easel_describe(e, VS_THROUGH, PS_COLOR);
    desc.attribute_count = 1;
    TB_TEST_EXPECT_UINT(tb_rhi_graphics_pipeline_create(e->device, &desc, &pipeline, &error), ==,
                        TB_RHI_SYSTEM_ERROR);
    expect_reason(&error, "COLOR");
    desc = easel_describe(e, VS_THROUGH, PS_COLOR);
    desc.vertex = e->shaders[VS_NO_POSITION];
    TB_TEST_EXPECT_UINT(tb_rhi_graphics_pipeline_create(e->device, &desc, &pipeline, &error), ==,
                        TB_RHI_SYSTEM_ERROR);
    expect_reason(&error, "SV_Position");
    easel_close(e);
}

/* Each draw has the constants that were set before it. */
TB_TEST(soft_device, each_draw_has_its_own_constants)
{
    enum
    {
        STRIPES = 4,
        STRIPE = 30
    };
    easel *const e = easel_open();
    const tb_rhi_graphics_pipeline_desc desc = easel_describe(e, VS_EVERYWHERE, PS_CONSTANTS);
    const tb_rhi_pipeline pipeline = easel_pipeline(e, &desc);
    const tb_rhi_buffer constants =
        easel_buffer(e, 512, TB_RHI_BUFFER_CONSTANT, TB_RHI_MEMORY_UPLOAD);

    for (uint32_t place = 0; place < 2; place++)
    {
        const float values[2] = {3.0f + (float)place, 5.0f + (float)place};
        tb_rhi_buffer_write(e->device, constants, (uint64_t)place * 256u, values, sizeof(values));
    }
    easel_begin(e, -1.0f);
    tb_rhi_cmd_pipeline(e->list, pipeline);
    for (uint32_t stripe = 0; stripe < STRIPES; stripe++)
    {
        const float push = 10.0f + (float)stripe;
        tb_rhi_cmd_scissor(e->list, TB_LITERAL(tb_rhi_rect){.x = (int32_t)stripe * STRIPE,
                                                            .width = STRIPE,
                                                            .height = EASEL_HIGH});
        tb_rhi_cmd_push_constants(e->list, &push, sizeof(push));
        tb_rhi_cmd_constant_buffer(e->list, 0, constants, (uint64_t)(stripe % 2u) * 256u);
        tb_rhi_cmd_draw(e->list, 3, 1, 0, 0);
    }
    easel_finish(e);
    for (uint32_t stripe = 0; stripe < STRIPES; stripe++)
    {
        const float *const pixel = e->pixels[40][stripe * STRIPE + 15u];
        TB_TEST_CONTEXT("stripe %u", stripe);
        TB_TEST_EXPECT_FLOAT_NEAR(pixel[0], 10.0f + (float)stripe, 1.0e-6f);
        TB_TEST_EXPECT_FLOAT_NEAR(pixel[1], 3.0f + (float)(stripe % 2u), 1.0e-6f);
        TB_TEST_EXPECT_FLOAT_NEAR(pixel[2], 5.0f + (float)(stripe % 2u), 1.0e-6f);
    }
    tb_rhi_buffer_destroy(e->device, constants);
    tb_rhi_pipeline_destroy(e->device, pipeline);
    easel_close(e);
}

/* ---------------------------------------------------------------------------
 * Depth.
 * ------------------------------------------------------------------------- */

/* Each comparison keeps what it says, of depths less than, equal to and greater than
 * what is there. */
TB_TEST(soft_device, depth_is_compared_as_the_pipeline_says)
{
    static const struct
    {
        tb_rhi_compare compare;
        float kept[3]; /* of the less, the equal and the greater */
    } cases[] = {{TB_RHI_COMPARE_NEVER, {0, 0, 0}},         {TB_RHI_COMPARE_LESS, {1, 0, 0}},
                 {TB_RHI_COMPARE_EQUAL, {0, 1, 0}},         {TB_RHI_COMPARE_LESS_EQUAL, {1, 1, 0}},
                 {TB_RHI_COMPARE_GREATER, {0, 0, 1}},       {TB_RHI_COMPARE_NOT_EQUAL, {1, 0, 1}},
                 {TB_RHI_COMPARE_GREATER_EQUAL, {0, 1, 1}}, {TB_RHI_COMPARE_ALWAYS, {1, 1, 1}}};
    easel *const e = easel_open();
    easel_vertex corners[18] = TB_ZERO;

    for (size_t part = 0; part < 3; part++)
    {
        const float left = 50.0f * (float)part;
        easel_rectangle(&corners[part * 6u], left, 0, left + 50.0f, EASEL_HIGH,
                        0.25f + 0.25f * (float)part, red);
    }
    easel_set_vertices(e, corners, 18);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(cases); index++)
    {
        tb_rhi_graphics_pipeline_desc desc = easel_describe(e, VS_THROUGH, PS_COLOR);
        desc.depth = TB_RHI_FORMAT_D32_FLOAT;
        desc.depth_test = true;
        desc.depth_compare = cases[index].compare;
        const tb_rhi_pipeline pipeline = easel_pipeline(e, &desc);
        easel_begin(e, 0.5f);
        easel_draw(e, pipeline, 0, 18);
        easel_finish(e);
        for (size_t part = 0; part < 3; part++)
        {
            TB_TEST_CONTEXT("comparison %zu, part %zu", index, part);
            TB_TEST_EXPECT_FLOAT_NEAR(e->pixels[60][part * 50u + 25u][0], cases[index].kept[part],
                                      1.0e-6f);
        }
        tb_rhi_pipeline_destroy(e->device, pipeline);
    }
    easel_close(e);
}

/* Two surfaces that cross are each seen where they are nearer; what is discarded leaves
 * no depth; a bias moves a depth; and a pass of depth alone hides what comes after. */
TB_TEST(soft_device, the_nearer_of_two_surfaces_is_seen)
{
    enum
    {
        SLOPE = 0,
        DISCARDED = 6,
        MIDDLE = 12
    };
    easel *const e = easel_open();
    const float wide = EASEL_WIDE;
    const float high = EASEL_HIGH;
    tb_rhi_graphics_pipeline_desc desc = easel_describe(e, VS_THROUGH, PS_DISCARD);
    /* Its depth goes from 0.1 on the left to 0.9 on the right; greater is nearer. */
    easel_vertex corners[18] = {
        easel_corner(0, 0, 0.1f, 1, red),    easel_corner(0, high, 0.1f, 1, red),
        easel_corner(wide, 0, 0.9f, 1, red), easel_corner(wide, 0, 0.9f, 1, red),
        easel_corner(0, high, 0.1f, 1, red), easel_corner(wide, high, 0.9f, 1, red)};

    easel_rectangle(&corners[DISCARDED], 0, 0, wide, high, 0.95f, green);
    easel_rectangle(&corners[MIDDLE], 0, 0, wide, high, 0.5f, dim);
    easel_set_vertices(e, corners, 18);
    desc.depth = TB_RHI_FORMAT_D32_FLOAT;
    desc.depth_test = true;
    desc.depth_write = true;
    desc.depth_compare = TB_RHI_COMPARE_GREATER;
    const tb_rhi_pipeline discards = easel_pipeline(e, &desc);
    desc.pixel = e->shaders[PS_COLOR];
    const tb_rhi_pipeline keeps = easel_pipeline(e, &desc);
    desc.depth_bias = 4.0e6f;
    const tb_rhi_pipeline nearer = easel_pipeline(e, &desc);
    desc.depth_bias = 0.0f;
    desc.pixel = TB_LITERAL(tb_rhi_shader){0};
    desc.color_count = 0;
    desc.colors[0] = TB_RHI_FORMAT_UNKNOWN;
    const tb_rhi_pipeline depth_alone = easel_pipeline(e, &desc);

    easel_begin(e, 0.0f);
    easel_draw(e, discards, DISCARDED, 6);
    easel_draw(e, keeps, SLOPE, 6);
    easel_draw(e, keeps, MIDDLE, 6);
    easel_finish(e);
    const size_t halves = easel_count(e, 0, dim[0]);
    TB_TEST_EXPECT_FLOAT_NEAR(e->pixels[50][20][0], dim[0], 1.0e-6f);
    TB_TEST_EXPECT_FLOAT_NEAR(e->pixels[50][130][0], red[0], 1.0e-6f);
    TB_TEST_EXPECT_UINT(easel_count(e, 0, 0.0f), ==, 0);

    easel_begin(e, 0.0f);
    easel_draw(e, keeps, SLOPE, 6);
    easel_draw(e, nearer, MIDDLE, 6);
    easel_finish(e);
    TB_TEST_EXPECT_UINT(easel_count(e, 0, dim[0]), >, halves + 1000u);

    e->list = tb_rhi_command_list_begin(e->device);
    tb_rhi_pass pass = {.depth = {.texture = e->depth, .load = TB_RHI_LOAD_CLEAR}};
    tb_rhi_cmd_begin_pass(e->list, &pass);
    easel_draw(e, depth_alone, SLOPE, 6);
    tb_rhi_cmd_end_pass(e->list);
    pass.depth.load = TB_RHI_LOAD_KEEP;
    pass.colors[0] =
        TB_LITERAL(tb_rhi_color_target){.texture = e->color, .load = TB_RHI_LOAD_CLEAR};
    pass.color_count = 1;
    tb_rhi_cmd_begin_pass(e->list, &pass);
    easel_draw(e, keeps, MIDDLE, 6);
    easel_finish(e);
    TB_TEST_EXPECT_UINT(easel_count(e, 0, dim[0]), ==, halves);
    TB_TEST_EXPECT_FLOAT_NEAR(e->pixels[50][130][0], 0.0f, 1.0e-6f);

    tb_rhi_pipeline_destroy(e->device, depth_alone);
    tb_rhi_pipeline_destroy(e->device, nearer);
    tb_rhi_pipeline_destroy(e->device, keeps);
    tb_rhi_pipeline_destroy(e->device, discards);
    easel_close(e);
}

/* ---------------------------------------------------------------------------
 * Color.
 * ------------------------------------------------------------------------- */

static float factor_of(tb_rhi_blend_factor which, float from, float from_alpha, float there,
                       float there_alpha)
{
    const float values[] = {
        0.0f,  1.0f,         from,        1.0f - from,       from_alpha, 1.0f - from_alpha,
        there, 1.0f - there, there_alpha, 1.0f - there_alpha};

    return values[which];
}

/* `a` drawn over `b`, each times its factor. */
static float combined(tb_rhi_blend_op op, float a, float factor_a, float b, float factor_b)
{
    switch (op)
    {
    case TB_RHI_BLEND_SUBTRACT:
        return a * factor_a - b * factor_b;
    case TB_RHI_BLEND_REVERSE_SUBTRACT:
        return b * factor_b - a * factor_a;
    case TB_RHI_BLEND_MIN:
        return fminf(a, b);
    case TB_RHI_BLEND_MAX:
        return fmaxf(a, b);
    case TB_RHI_BLEND_ADD:
    default:
        return a * factor_a + b * factor_b;
    }
}

/* Draw one rectangle over the other, blended, and expect a color. */
static void expect_blended(easel *e, tb_rhi_pipeline under, const tb_rhi_blend *blend,
                           const float expected[4])
{
    tb_rhi_graphics_pipeline_desc desc = easel_describe(e, VS_THROUGH, PS_COLOR);

    desc.blend[0] = *blend;
    const tb_rhi_pipeline over = easel_pipeline(e, &desc);
    easel_begin(e, -1.0f);
    easel_draw(e, under, 0, 6);
    easel_draw(e, over, 6, 6);
    easel_finish(e);
    for (size_t part = 0; part < 4; part++)
    {
        TB_TEST_CONTEXT("source %u, operation %u, channel %zu", (unsigned)blend->color_source,
                        (unsigned)blend->color_op, part);
        TB_TEST_EXPECT_FLOAT_NEAR(e->pixels[33][44][part], expected[part], 1.0e-5f);
    }
    tb_rhi_pipeline_destroy(e->device, over);
}

/* Every factor and every operation, for color and for alpha apart, is what its name
 * says of what is drawn and what is there. */
TB_TEST(soft_device, colors_blend_by_every_factor_and_operation)
{
    enum
    {
        FACTORS = TB_RHI_BLEND_ONE_MINUS_DEST_ALPHA + 1,
        OPERATIONS = TB_RHI_BLEND_MAX + 1
    };
    static const float there[4] = {0.75f, 0.125f, 0.5f, 0.25f};
    easel *const e = easel_open();
    const tb_rhi_graphics_pipeline_desc plain = easel_describe(e, VS_THROUGH, PS_COLOR);
    const tb_rhi_pipeline under = easel_pipeline(e, &plain);
    easel_vertex corners[12] = TB_ZERO;

    easel_rectangle(corners, 0, 0, EASEL_WIDE, EASEL_HIGH, 0.5f, there);
    easel_rectangle(corners + 6, 0, 0, EASEL_WIDE, EASEL_HIGH, 0.5f, dim);
    easel_set_vertices(e, corners, 12);
    for (int factor = 0; factor < FACTORS; factor++)
    {
        /* Each factor with an operation, which between them are every one of either. */
        const tb_rhi_blend_op op = (tb_rhi_blend_op)(factor % OPERATIONS);
        const tb_rhi_blend blend = {.enabled = true,
                                    .color_source = (tb_rhi_blend_factor)factor,
                                    .color_dest = TB_RHI_BLEND_ONE,
                                    .color_op = op,
                                    .alpha_source = TB_RHI_BLEND_ONE,
                                    .alpha_dest = (tb_rhi_blend_factor)factor,
                                    .alpha_op = op};
        float expected[4] = {0};
        for (size_t part = 0; part < 4; part++)
        {
            const float value =
                factor_of((tb_rhi_blend_factor)factor, dim[part], dim[3], there[part], there[3]);
            expected[part] = combined(op, dim[part], part < 3 ? value : 1.0f, there[part],
                                      part < 3 ? 1.0f : value);
        }
        expect_blended(e, under, &blend, expected);
    }
    /* Channels kept from being written. */
    const tb_rhi_blend some = {.write_mask_off = 0x5u};
    const float masked[4] = {there[0], dim[1], there[2], dim[3]};
    expect_blended(e, under, &some, masked);
    tb_rhi_pipeline_destroy(e->device, under);
    easel_close(e);
}

/* Two targets at once each take their own color. */
TB_TEST(soft_device, a_pass_writes_more_than_one_target)
{
    easel *const e = easel_open();
    tb_rhi_graphics_pipeline_desc desc = easel_describe(e, VS_THROUGH, PS_TWO);
    const tb_rhi_texture other =
        easel_target(e, TB_RHI_FORMAT_R32G32B32A32_FLOAT, TB_RHI_TEXTURE_RENDER_TARGET);
    easel_vertex corners[6] = TB_ZERO;

    desc.colors[1] = TB_RHI_FORMAT_R32G32B32A32_FLOAT;
    desc.color_count = 2;
    const tb_rhi_pipeline pipeline = easel_pipeline(e, &desc);
    easel_rectangle(corners, 0, 0, EASEL_WIDE, EASEL_HIGH, 0.5f, dim);
    easel_set_vertices(e, corners, 6);
    for (size_t round = 0; round < 2; round++)
    {
        const tb_rhi_pass pass = {.colors = {{.texture = e->color, .load = TB_RHI_LOAD_CLEAR},
                                             {.texture = other, .load = TB_RHI_LOAD_CLEAR}},
                                  .color_count = 2};
        e->list = tb_rhi_command_list_begin(e->device);
        tb_rhi_cmd_begin_pass(e->list, &pass);
        easel_draw(e, pipeline, 0, 6);
        easel_finish_from(e, round == 0 ? e->color : other);
        TB_TEST_CONTEXT("target %zu", round);
        TB_TEST_EXPECT_UINT(easel_count(e, 0, round == 0 ? 0.25f : 0.75f), ==, EASEL_PIXELS);
        TB_TEST_EXPECT_UINT(easel_count(e, 2, round == 0 ? 0.0f : 1.0f), ==, EASEL_PIXELS);
    }
    tb_rhi_pipeline_destroy(e->device, pipeline);
    tb_rhi_texture_destroy(e->device, other);
    easel_close(e);
}

typedef struct format_case
{
    tb_rhi_format format;
    uint32_t channels;
    float precision;
    bool srgb;
} format_case;

/* A channel of a texel that was read back, as light. */
static float channel_of(const format_case *made, const uint32_t words[4], uint32_t channel)
{
    const tb_lanes raw[4] = {tb_lanes_bits(words[0]), tb_lanes_bits(words[1]),
                             tb_lanes_bits(words[2]), tb_lanes_bits(words[3])};
    const tb_lanes4 texel = tb_soft_decode(made->format, raw);
    uint32_t bits[4] = {0};
    float value = 0.0f;

    tb_lanes_store(bits, texel.part[channel]);
    memcpy(&value, bits, sizeof(value));
    return made->srgb && channel < 3 ? powf((value + 0.055f) / 1.055f, 2.4f) : value;
}

/* Draw a color, the color added to what the target was cleared to, and nothing, side by
 * side on a target of a format, and expect each. */
static void check_format(easel *e, const format_case *made, const float color[4],
                         const float clear[4])
{
    static const uint32_t columns[3] = {21, 71, 121};
    const tb_rhi_texture target = easel_target(e, made->format, TB_RHI_TEXTURE_RENDER_TARGET);
    const uint32_t bytes = tb_rhi_format_size(made->format);
    const uint32_t pitch = (EASEL_WIDE * bytes + 255u) / 256u * 256u;
    const tb_rhi_texture_copy copy = {.buffer = e->readback, .row_pitch = pitch, .texture = target};
    tb_rhi_graphics_pipeline_desc desc = easel_describe(e, VS_THROUGH, PS_COLOR);
    tb_rhi_pass pass = {.colors = {{.texture = target, .load = TB_RHI_LOAD_CLEAR}},
                        .color_count = 1};
    uint64_t submission = 0;

    desc.colors[0] = made->format;
    const tb_rhi_pipeline plain = easel_pipeline(e, &desc);
    desc.blend[0] = TB_LITERAL(tb_rhi_blend){.enabled = true,
                                             .color_source = TB_RHI_BLEND_ONE,
                                             .color_dest = TB_RHI_BLEND_ONE,
                                             .alpha_source = TB_RHI_BLEND_ONE,
                                             .alpha_dest = TB_RHI_BLEND_ONE};
    const tb_rhi_pipeline added = easel_pipeline(e, &desc);
    memcpy(pass.colors[0].clear, clear, sizeof(pass.colors[0].clear));
    e->list = tb_rhi_command_list_begin(e->device);
    tb_rhi_cmd_begin_pass(e->list, &pass);
    easel_draw(e, plain, 0, 6);
    easel_draw(e, added, 6, 6);
    tb_rhi_cmd_end_pass(e->list);
    tb_rhi_cmd_copy_texture_to_buffer(e->list, &copy);
    TB_TEST_REQUIRE_UINT(tb_rhi_submit(e->device, &e->list, 1, &submission), ==, TB_RHI_OK);
    for (uint32_t part = 0; part < 3; part++)
    {
        uint32_t words[4] = {0};
        tb_rhi_buffer_read(e->device, e->readback, 40u * (uint64_t)pitch + columns[part] * bytes,
                           words, bytes);
        for (uint32_t channel = 0; channel < made->channels; channel++)
        {
            const float expected =
                (part < 2 ? color[channel] : 0.0f) + (part > 0 ? clear[channel] : 0.0f);
            TB_TEST_CONTEXT("format %u, channel %u, column %u", (unsigned)made->format, channel,
                            columns[part]);
            TB_TEST_EXPECT_FLOAT_NEAR(channel_of(made, words, channel), expected, made->precision);
        }
    }
    tb_rhi_pipeline_destroy(e->device, added);
    tb_rhi_pipeline_destroy(e->device, plain);
    tb_rhi_texture_destroy(e->device, target);
}

/* A color is kept as each format keeps it, within the format's precision, and what is
 * blended with an sRGB color is light. */
TB_TEST(soft_device, every_format_that_is_drawn_to_keeps_its_color)
{
    static const format_case cases[] = {{TB_RHI_FORMAT_R8_UNORM, 1, 0.003f, false},
                                        {TB_RHI_FORMAT_R8G8_UNORM, 2, 0.003f, false},
                                        {TB_RHI_FORMAT_R8G8B8A8_UNORM, 4, 0.003f, false},
                                        {TB_RHI_FORMAT_R8G8B8A8_SRGB, 4, 0.008f, true},
                                        {TB_RHI_FORMAT_B8G8R8A8_UNORM, 4, 0.003f, false},
                                        {TB_RHI_FORMAT_B8G8R8A8_SRGB, 4, 0.008f, true},
                                        {TB_RHI_FORMAT_R11G11B10_FLOAT, 3, 0.02f, false},
                                        {TB_RHI_FORMAT_R16_FLOAT, 1, 0.001f, false},
                                        {TB_RHI_FORMAT_R16G16_FLOAT, 2, 0.001f, false},
                                        {TB_RHI_FORMAT_R16G16B16A16_FLOAT, 4, 0.001f, false},
                                        {TB_RHI_FORMAT_R32_FLOAT, 1, 0.00001f, false},
                                        {TB_RHI_FORMAT_R32G32_FLOAT, 2, 0.00001f, false}};
    static const float color[4] = {0.5f, 0.25f, 0.75f, 0.5f};
    static const float clear[4] = {0.125f, 0.25f, 0.125f, 0.25f};
    easel *const e = easel_open();
    easel_vertex corners[12] = TB_ZERO;

    easel_rectangle(corners, 0, 0, 50, EASEL_HIGH, 0.5f, color);
    easel_rectangle(corners + 6, 50, 0, 100, EASEL_HIGH, 0.5f, color);
    easel_set_vertices(e, corners, 12);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(cases); index++)
    {
        check_format(e, &cases[index], color, clear);
    }
    easel_close(e);
}

/* ---------------------------------------------------------------------------
 * Copies and the clock.
 * ------------------------------------------------------------------------- */

/* Bytes go through buffers and a part of a texture's level and come back, and the times
 * a list writes never go back. */
TB_TEST(soft_device, copies_and_times_are_made_in_order)
{
    enum
    {
        ROWS = 3,
        COLUMNS = 5,
        PITCH = 256
    };
    static const tb_rhi_texture_desc desc = {.format = TB_RHI_FORMAT_R8G8B8A8_UNORM,
                                             .width = 16,
                                             .height = 16,
                                             .layers = 2,
                                             .mips = 2,
                                             .usage = TB_RHI_TEXTURE_SAMPLED};
    easel *const e = easel_open();
    const tb_rhi_buffer upload = easel_buffer(e, 4096, 0, TB_RHI_MEMORY_UPLOAD);
    const tb_rhi_buffer between = easel_buffer(e, 4096, 0, TB_RHI_MEMORY_GPU);
    tb_rhi_texture texture = {0};
    uint8_t bytes[ROWS * PITCH] = {0};
    uint8_t seen[ROWS * PITCH] = {0};
    uint64_t times[3] = {0};
    uint64_t submission = 0;

    TB_TEST_REQUIRE_UINT(tb_rhi_texture_create(e->device, &desc, &texture, NULL), ==, TB_RHI_OK);
    for (size_t index = 0; index < sizeof(bytes); index++)
    {
        bytes[index] = (uint8_t)(index * 7u + index / PITCH);
    }
    tb_rhi_buffer_write(e->device, upload, 0, bytes, sizeof(bytes));
    tb_rhi_texture_copy copy = {.buffer = between,
                                .offset = TB_RHI_TEXTURE_COPY_OFFSET_ALIGNMENT,
                                .row_pitch = PITCH,
                                .texture = texture,
                                .mip = 1,
                                .layer = 1,
                                .region = {.x = 2, .y = 4, .width = COLUMNS, .height = ROWS}};
    tb_rhi_command_list *list = tb_rhi_command_list_begin(e->device);
    tb_rhi_cmd_timestamp(list, e->readback, 0);
    tb_rhi_cmd_copy_buffer(list, between, copy.offset, upload, 0, sizeof(bytes));
    tb_rhi_cmd_copy_buffer_to_texture(list, &copy);
    tb_rhi_cmd_timestamp(list, e->readback, 8);
    copy.buffer = e->readback;
    tb_rhi_cmd_copy_texture_to_buffer(list, &copy);
    tb_rhi_cmd_timestamp(list, e->readback, 16);
    TB_TEST_REQUIRE_UINT(tb_rhi_submit(e->device, &list, 1, &submission), ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(tb_rhi_completed(e->device), >=, submission);
    tb_rhi_buffer_read(e->device, e->readback, copy.offset, seen, sizeof(seen));
    tb_rhi_buffer_read(e->device, e->readback, 0, times, sizeof(times));
    for (size_t row = 0; row < ROWS; row++)
    {
        TB_TEST_CONTEXT("row %zu", row);
        TB_TEST_EXPECT_INT(memcmp(&seen[row * PITCH], &bytes[row * PITCH], COLUMNS * 4), ==, 0);
    }
    TB_TEST_EXPECT(times[0] > 0);
    TB_TEST_EXPECT(times[0] <= times[1]);
    TB_TEST_EXPECT(times[1] <= times[2]);
    tb_rhi_texture_destroy(e->device, texture);
    tb_rhi_buffer_destroy(e->device, between);
    tb_rhi_buffer_destroy(e->device, upload);
    easel_close(e);
}
