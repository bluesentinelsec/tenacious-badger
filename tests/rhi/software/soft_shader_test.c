/* What shaders written as C give, for values known beforehand. The shaders are
 * tests/data/soft/Game/SoftTest.hlsl's, written as C in shaders/ beside this. */
#include "shaders/soft_shaders.h"

#include "badger/test.h"

#include <math.h>

/* A pixel shader's inputs: the position, A and B, each of four. */
#define INPUTS 12
#define MOST_OUTPUTS 8

typedef struct push_constants
{
    uint32_t image, sampler, buffer, cube;
    float scale[4];
    uint32_t counts[4];
} push_constants;

typedef struct block_constants
{
    float matrix[16];
    float rows[16];
    float table[4][4];
} block_constants;

/* What a quad is drawn with, and what it gives. */
typedef struct quad
{
    float a[4][4];    /* A's components, a lane to each of a component's four */
    uint32_t b[4][4]; /* B's */
    push_constants push;
    block_constants block;
    tb_soft_context context;
    float out[MOST_OUTPUTS][4];
    uint32_t bits[MOST_OUTPUTS][4];
} quad;

static quad make_quad(void)
{
    static const quad made = {.a = {{1.0f, 2.0f, 3.0f, 4.0f},
                                    {-0.5f, 1.25f, 2.5f, 3.75f},
                                    {0.25f, 0.5f, 0.75f, 1.5f},
                                    {1.0f, 1.0f, 1.0f, 1.0f}},
                              .b = {{0u, 1u, 2u, 5u}, {3u, 0u, 5u, 255u}}};

    return made;
}

static void run(const tb_soft_shader *shader, quad *q)
{
    tb_lanes in[INPUTS] = {0};
    tb_lanes out[MOST_OUTPUTS] = {0};

    for (int part = 0; part < 4; part++)
    {
        uint32_t bits[4] = {0};
        in[part] = tb_lanes_bits(0u);
        memcpy(bits, q->a[part], sizeof(bits));
        in[4 + part] = tb_lanes_load(bits);
        in[8 + part] = tb_lanes_load(q->b[part]);
    }
    q->context.constants[0] = (const uint8_t *)&q->push;
    q->context.constant_sizes[0] = sizeof(q->push);
    q->context.constants[1] = (const uint8_t *)&q->block;
    q->context.constant_sizes[1] = sizeof(q->block);
    TB_TEST_REQUIRE_UINT(shader->input_count, <=, INPUTS);
    TB_TEST_REQUIRE_UINT(shader->output_count, <, MOST_OUTPUTS);
    shader->run(&q->context, 1, in, out);
    for (int part = 0; part < MOST_OUTPUTS; part++)
    {
        tb_lanes_store(q->bits[part], out[part]);
        memcpy(q->out[part], q->bits[part], sizeof(q->out[part]));
    }
}

/* Compare a quad's color with four lanes of red, green, blue and alpha. */
/* What each lane of four parts is to be. */
typedef struct colors
{
    float of[4][4];
} colors;

static void expect(const quad *q, const colors *wanted, double apart)
{
    for (int part = 0; part < 4; part++)
    {
        for (int lane = 0; lane < 4; lane++)
        {
            TB_TEST_CONTEXT("component %d of lane %d", part, lane);
            TB_TEST_EXPECT_FLOAT_NEAR((double)q->out[part][lane], (double)wanted->of[part][lane],
                                      apart);
        }
    }
}

TB_TEST(soft_shader, lanes_part_at_branches_and_loops)
{
    colors wanted = {{{100.0f, -1.0f, 1.0f, 11.0f},
                      {200.0f, 0.0f, 5.0f, 0.0f},
                      {300.0f, 1.0f, 1.0f, 3.0f},
                      {400.0f, 0.0f, 3.0f, 8.0f}}};
    quad q = make_quad();

    run(&tb_soft_shader_SoftTest_ControlPS, &q);
    expect(&q, &wanted, 0.0);
}

TB_TEST(soft_shader, functions_structures_and_arrays_keep_lanes_apart)
{
    colors wanted = {{{0.5f, 2.25f, 0.125f, 4.125f},
                      {6.0f, 12.0f, 18.0f, 24.0f},
                      {0.0f, 2.25f, 3.5f, 4.75f},
                      {2.0f, 3.0f, 30.0f, 40.0f}}};
    quad q = make_quad();

    run(&tb_soft_shader_SoftTest_ValuesPS, &q);
    expect(&q, &wanted, 1.0e-6);
}

TB_TEST(soft_shader, matrices_are_read_by_columns_or_rows)
{
    colors wanted = {{{0.0f}}};
    quad q = make_quad();

    for (int index = 0; index < 16; index++)
    {
        q.block.matrix[index] = (float)(index + 1);
        q.block.rows[index] = (float)(3 * index % 7);
    }
    for (int lane = 0; lane < 4; lane++)
    {
        for (int part = 0; part < 4; part++)
        {
            for (int with = 0; with < 4; with++)
            {
                wanted.of[part][lane] += q.block.matrix[with * 4 + part] * q.a[with][lane];
                wanted.of[part][lane] += q.block.rows[with * 4 + part] * q.a[with][lane] * 100.0f;
            }
            wanted.of[part][lane] += part < 3 ? q.block.matrix[part] * 10000.0f : 0.0f;
        }
    }
    run(&tb_soft_shader_SoftTest_MatricesPS, &q);
    expect(&q, &wanted, 0.01);
}

TB_TEST(soft_shader, integers_are_signed_where_hlsl_says)
{
    colors wanted = {{{-3.0f, -3.0f, 14.0f, -536870912.0f},
                      {-1.0f, 1.0f, 2.0f, 0.0f},
                      {14996.0f, 3.0f, 50.0f, -1073733824.0f},
                      {130.0f, 103.0f, 3.0f, 201.0f}}};
    static const uint32_t left[4] = {0xfffffff9u, 7u, 100u, 0x80000000u};
    static const uint32_t right[4] = {2u, 0xfffffffeu, 7u, 4u};
    quad q = make_quad();

    memcpy(q.b[0], left, sizeof(left));
    memcpy(q.b[1], right, sizeof(right));
    run(&tb_soft_shader_SoftTest_IntegersPS, &q);
    expect(&q, &wanted, 0.0);
}

TB_TEST(soft_shader, intrinsics_are_hlsls)
{
    colors wanted = {{{0.0f}}};
    quad q = make_quad();

    for (int lane = 0; lane < 4; lane++)
    {
        const float x = q.a[0][lane];
        const float y = q.a[1][lane];
        const float z = q.a[2][lane];
        const float along = x / 4.0f;
        const float sign = y > 2.0f ? 1.0f : -1.0f;
        wanted.of[0][lane] = x * x - y * y + z * z;
        wanted.of[1][lane] = 10.0f * x - z;
        wanted.of[2][lane] = along * along * (3.0f - 2.0f * along) + (x >= 2.0f ? 1.0f : 0.0f);
        wanted.of[3][lane] = 1.0f + 2.0f * along + sign + (z - floorf(z));
    }
    run(&tb_soft_shader_SoftTest_IntrinsicsPS, &q);
    expect(&q, &wanted, 1.0e-5);
}

TB_TEST(soft_shader, constants_are_read_at_an_index_of_each_lane)
{
    colors wanted = {{{7.0f, 27.0f, 47.0f, 27.0f},
                      {10.0f, 40.0f, 70.0f, 40.0f},
                      {15.0f, 55.0f, 95.0f, 55.0f},
                      {22.0f, 72.0f, 122.0f, 72.0f}}};
    quad q = make_quad();

    for (int row = 0; row < 4; row++)
    {
        for (int part = 0; part < 4; part++)
        {
            q.block.table[row][part] = (float)(row * 10 + part);
            q.push.scale[part] = (float)(part + 2);
        }
    }
    q.push.counts[1] = 7u;
    run(&tb_soft_shader_SoftTest_ConstantsPS, &q);
    expect(&q, &wanted, 0.0);
    /* A buffer too small gives zeros, never what is past it. */
    q.context.constants[1] = NULL;
    TB_TEST_EXPECT_UINT(tb_soft_word(&q.context, 2, 0), ==, 0u);
    TB_TEST_EXPECT_UINT(tb_soft_word(&q.context, 0, sizeof(q.push)), ==, 0u);
}

TB_TEST(soft_shader, discarded_lanes_are_given_after_the_color)
{
    const tb_soft_shader *const shader = &tb_soft_shader_SoftTest_DiscardPS;
    quad q = make_quad();

    TB_TEST_REQUIRE(shader->discards);
    TB_TEST_EXPECT(!tb_soft_shader_SoftTest_ControlPS.discards);
    run(shader, &q);
    TB_TEST_EXPECT_UINT(q.bits[shader->output_count][0], ==, UINT32_MAX);
    TB_TEST_EXPECT_UINT(q.bits[shader->output_count][1], ==, 0u);
    TB_TEST_EXPECT_UINT(q.bits[shader->output_count][2], ==, 0u);
    TB_TEST_EXPECT_UINT(q.bits[shader->output_count][3], ==, UINT32_MAX);
    TB_TEST_EXPECT_FLOAT((double)q.out[0][1], ==, 2.0);
}

TB_TEST(soft_shader, steps_are_between_a_quads_pixels)
{
    colors wanted = {
        {{1.0f, 1.0f, 1.0f, 1.0f}, {2.0f, 2.0f, 2.0f, 2.0f}, {5.0f, 9.0f, 9.0f, 13.0f}, {0.0f}}};
    static const float squares[4] = {0.0f, 1.0f, 4.0f, 9.0f};
    quad q = make_quad();

    memcpy(q.a[1], squares, sizeof(squares));
    run(&tb_soft_shader_SoftTest_StepsPS, &q);
    expect(&q, &wanted, 0.0);
}

TB_TEST(soft_shader, a_vertex_shader_says_what_it_takes_and_gives)
{
    const tb_soft_shader *const shader = &tb_soft_shader_SoftTest_CornersVS;
    static const uint32_t ids[4] = {0u, 1u, 2u, 3u};
    const tb_soft_context context = TB_ZERO;
    tb_lanes in[4] = {tb_lanes_load(ids), tb_lanes_number(1.0f), tb_lanes_number(2.0f),
                      tb_lanes_number(3.0f)};
    tb_lanes out[7] = {0};
    float x[4] = {0};
    uint32_t id[4] = {0};

    TB_TEST_EXPECT(!shader->pixel);
    TB_TEST_REQUIRE_UINT(shader->input_part_count, ==, 2u);
    TB_TEST_REQUIRE_UINT(shader->output_part_count, ==, 3u);
    TB_TEST_REQUIRE_UINT(shader->input_count, ==, 4u);
    TB_TEST_REQUIRE_UINT(shader->output_count, ==, 7u);
    TB_TEST_EXPECT_STRING(shader->inputs[0].semantic, ==, "SV_VertexID");
    TB_TEST_EXPECT_STRING(shader->inputs[1].semantic, ==, "POSITION");
    TB_TEST_EXPECT_UINT(shader->inputs[1].count, ==, 3u);
    TB_TEST_EXPECT(!shader->outputs[1].flat);
    TB_TEST_EXPECT(shader->outputs[2].flat);
    shader->run(&context, 1, in, out);
    tb_lanes_store(id, out[0]);
    memcpy(x, id, sizeof(x));
    tb_lanes_store(id, out[6]);
    TB_TEST_EXPECT_FLOAT((double)x[0], ==, 1.0);
    TB_TEST_EXPECT_FLOAT((double)x[1], ==, 3.0);
    TB_TEST_EXPECT_FLOAT((double)x[2], ==, 1.0);
    TB_TEST_EXPECT_UINT(id[3], ==, 21u);
}

/* ---------------------------------------------------------------------------
 * Textures and buffers.
 * ------------------------------------------------------------------------- */

/* Point a shader's slots at what the push constants would name. */
static void bind(const tb_soft_shader *shader, quad *q, const tb_soft_texture *texture,
                 const tb_rhi_sampler_desc *sampler, const void *bytes, uint32_t size)
{
    for (size_t index = 0; index < shader->slot_count; index++)
    {
        const tb_soft_slot *const slot = &shader->slots[index];
        tb_soft_resource *const bound = &q->context.slots[index];
        TB_TEST_EXPECT_UINT(slot->buffer, ==, 0u);
        TB_TEST_EXPECT(slot->sampler == (slot->offset == offsetof(push_constants, sampler)));
        if (slot->sampler)
        {
            bound->sampler = sampler;
        }
        else if (slot->offset == offsetof(push_constants, buffer))
        {
            bound->bytes = (const uint8_t *)bytes;
            bound->size = size;
        }
        else
        {
            bound->texture = texture;
        }
    }
}

/* Red across, green down: 0 and 1 at the middles of two by two texels. */
static const uint8_t four_texels[2][8] = {{0, 0, 0, 255, 255, 0, 0, 255},
                                          {0, 255, 0, 255, 255, 255, 0, 255}};
static const tb_soft_level four_level = {four_texels[0], 2, 2, 8};
static const tb_soft_texture four_texture = {TB_RHI_FORMAT_R8G8B8A8_UNORM, 1, 1, &four_level};

TB_TEST(soft_shader, a_texture_is_filtered_and_addressed)
{
    const tb_soft_shader *const shader = &tb_soft_shader_SoftTest_SampleLevelPS;
    static const float u[4] = {0.25f, 0.5f, 0.75f, 1.0f};
    static const float v[4] = {0.25f, 0.25f, 0.75f, 0.5f};
    static const colors clamped = {
        {{0.0f, 0.5f, 1.0f, 1.0f}, {0.0f, 0.0f, 1.0f, 0.5f}, {0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}}};
    /* At the right edge a tiled texture is half its first column. */
    static const colors tiled = {
        {{0.0f, 0.5f, 1.0f, 0.5f}, {0.0f, 0.0f, 1.0f, 0.5f}, {0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}}};
    static const colors nearest = {
        {{0.0f, 1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 1.0f, 1.0f}, {0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}}};
    /* And one with a border is half transparent. */
    static const colors bordered = {
        {{0.0f, 0.5f, 1.0f, 0.5f}, {0.0f, 0.0f, 1.0f, 0.25f}, {0.0f}, {1.0f, 1.0f, 1.0f, 0.5f}}};
    tb_rhi_sampler_desc sampler = {.address_u = TB_RHI_ADDRESS_CLAMP,
                                   .address_v = TB_RHI_ADDRESS_CLAMP};
    quad q = make_quad();

    memcpy(q.a[0], u, sizeof(u));
    memcpy(q.a[1], v, sizeof(v));
    bind(shader, &q, &four_texture, &sampler, NULL, 0);
    run(shader, &q);
    expect(&q, &clamped, 1.0e-6);
    sampler.address_u = TB_RHI_ADDRESS_MIRROR;
    run(shader, &q);
    expect(&q, &clamped, 1.0e-6);
    sampler.address_u = TB_RHI_ADDRESS_REPEAT;
    run(shader, &q);
    expect(&q, &tiled, 1.0e-6);
    sampler.address_u = TB_RHI_ADDRESS_BORDER;
    sampler.address_v = TB_RHI_ADDRESS_BORDER;
    run(shader, &q);
    expect(&q, &bordered, 1.0e-6);
    sampler.address_u = TB_RHI_ADDRESS_CLAMP;
    sampler.address_v = TB_RHI_ADDRESS_CLAMP;
    sampler.min_filter = TB_RHI_FILTER_NEAREST;
    sampler.mag_filter = TB_RHI_FILTER_NEAREST;
    run(shader, &q);
    expect(&q, &nearest, 1.0e-6);
}

TB_TEST(soft_shader, a_missing_texture_or_sampler_reads_as_zeros)
{
    static const colors zeros = {{{0.0f}}};
    const tb_soft_shader *const shaders[] = {
        &tb_soft_shader_SoftTest_SamplePS, &tb_soft_shader_SoftTest_SampleLevelPS,
        &tb_soft_shader_SoftTest_SampleGradPS, &tb_soft_shader_SoftTest_CubePS};
    const tb_rhi_sampler_desc sampler = TB_ZERO;

    for (size_t index = 0; index < TB_TEST_COUNT_OF(shaders); index++)
    {
        quad q = make_quad();
        run(shaders[index], &q);
        expect(&q, &zeros, 0.0);
        /* A texture that is no cube, sampled as one, is none either. */
        bind(shaders[index], &q, index == 3 ? &four_texture : NULL, &sampler, NULL, 0);
        run(shaders[index], &q);
        expect(&q, &zeros, 0.0);
    }
}

TB_TEST(soft_shader, a_quads_steps_choose_the_level)
{
    static const uint8_t whole[4][4] = {
        {10, 10, 10, 10}, {10, 10, 10, 10}, {10, 10, 10, 10}, {10, 10, 10, 10}};
    static const uint8_t half[2][2] = {{20, 20}, {20, 20}};
    static const uint8_t last[1] = {30};
    const tb_soft_level levels[3] = {{whole[0], 4, 4, 4}, {half[0], 2, 2, 2}, {last, 1, 1, 1}};
    const tb_soft_texture texture = {TB_RHI_FORMAT_R8_UNORM, 3, 1, levels};
    const float steps[4] = {0.25f, 0.5f, 1.0f, 8.0f};
    const float wanted[4] = {10.0f, 20.0f, 30.0f, 30.0f};
    const tb_soft_shader *const shader = &tb_soft_shader_SoftTest_SamplePS;
    tb_rhi_sampler_desc sampler = TB_ZERO;

    for (int index = 0; index < 4; index++)
    {
        const float step = steps[index];
        const float across[4] = {0.0f, step, 0.0f, step};
        const float down[4] = {0.0f, 0.0f, step, step};
        quad q = make_quad();
        memcpy(q.a[0], across, sizeof(across));
        memcpy(q.a[1], down, sizeof(down));
        bind(shader, &q, &texture, &sampler, NULL, 0);
        sampler.mip_bias = 0.0f;
        run(shader, &q);
        TB_TEST_EXPECT_FLOAT_NEAR((double)q.out[0][2] * 255.0, (double)wanted[index], 1.0e-4);
        sampler.mip_bias = -8.0f;
        run(shader, &q);
        TB_TEST_EXPECT_FLOAT_NEAR((double)q.out[0][2] * 255.0, 10.0, 1.0e-4);
        sampler.mip_bias = 0.0f;
        sampler.anisotropy = 16;
        run(shader, &q);
        TB_TEST_EXPECT_FLOAT_NEAR((double)q.out[0][2] * 255.0, (double)wanted[index], 1.0e-4);
        sampler.anisotropy = 0;
    }
}

/* The steps given choose it, whatever the quad's own are: here, none. */
TB_TEST(soft_shader, steps_given_choose_the_level)
{
    static const uint8_t whole[4][4] = {
        {10, 10, 10, 10}, {10, 10, 10, 10}, {10, 10, 10, 10}, {10, 10, 10, 10}};
    static const uint8_t half[2][2] = {{20, 20}, {20, 20}};
    static const uint8_t last[1] = {30};
    const tb_soft_level levels[3] = {{whole[0], 4, 4, 4}, {half[0], 2, 2, 2}, {last, 1, 1, 1}};
    const tb_soft_texture texture = {TB_RHI_FORMAT_R8_UNORM, 3, 1, levels};
    /* Across, and down, a lane each. */
    static const float across[4] = {0.25f, 0.5f, 0.25f, 1.0f};
    static const float down[4] = {0.25f, 0.25f, 1.0f, 8.0f};
    static const float wanted[4] = {10.0f, 20.0f, 30.0f, 30.0f};
    const tb_soft_shader *const shader = &tb_soft_shader_SoftTest_SampleGradPS;
    const tb_rhi_sampler_desc sampler = TB_ZERO;
    quad q = make_quad();

    memset(q.a, 0, sizeof(q.a));
    memcpy(q.a[2], across, sizeof(across));
    memcpy(q.a[3], down, sizeof(down));
    bind(shader, &q, &texture, &sampler, NULL, 0);
    run(shader, &q);
    for (int lane = 0; lane < 4; lane++)
    {
        TB_TEST_CONTEXT("lane %d", lane);
        TB_TEST_EXPECT_FLOAT_NEAR((double)q.out[0][lane] * 255.0, (double)wanted[lane], 1.0e-4);
    }
}

/* A format's texel, and what it reads as. */
typedef struct format_case
{
    tb_rhi_format format;
    uint32_t words[4];
    float color[4];
} format_case;

TB_TEST(soft_shader, each_format_is_decoded)
{
    static const format_case cases[] = {
        {TB_RHI_FORMAT_R8_UNORM, {0xffu}, {1.0f, 0.0f, 0.0f, 1.0f}},
        {TB_RHI_FORMAT_R8G8_UNORM, {0x33ffu}, {1.0f, 0.2f, 0.0f, 1.0f}},
        {TB_RHI_FORMAT_R8G8B8A8_UNORM, {0x330066ffu}, {1.0f, 0.4f, 0.0f, 0.2f}},
        {TB_RHI_FORMAT_B8G8R8A8_UNORM, {0x330066ffu}, {0.0f, 0.4f, 1.0f, 0.2f}},
        {TB_RHI_FORMAT_R8G8B8A8_SRGB, {0x330080ffu}, {1.0f, 0.2158605f, 0.0f, 0.2f}},
        {TB_RHI_FORMAT_B8G8R8A8_SRGB, {0x330080ffu}, {0.0f, 0.2158605f, 1.0f, 0.2f}},
        {TB_RHI_FORMAT_R10G10B10A2_UNORM, {0xc00003ffu}, {1.0f, 0.0f, 0.0f, 1.0f}},
        {TB_RHI_FORMAT_R11G11B10_FLOAT, {0x3c0u | (0x400u << 11)}, {1.0f, 2.0f, 0.0f, 1.0f}},
        {TB_RHI_FORMAT_R16_FLOAT, {0xc000u}, {-2.0f, 0.0f, 0.0f, 1.0f}},
        {TB_RHI_FORMAT_R16G16_FLOAT, {0x00013800u}, {0.5f, 5.9604645e-8f, 0.0f, 1.0f}},
        {TB_RHI_FORMAT_R16G16B16A16_FLOAT, {0x3c003800u, 0x42004000u}, {0.5f, 1.0f, 2.0f, 3.0f}},
        {TB_RHI_FORMAT_R32_FLOAT, {0x40400000u}, {3.0f, 0.0f, 0.0f, 1.0f}},
        {TB_RHI_FORMAT_D32_FLOAT, {0x3f000000u}, {0.5f, 0.0f, 0.0f, 1.0f}},
        {TB_RHI_FORMAT_D24_UNORM_S8_UINT, {0x11ffffffu}, {1.0f, 0.0f, 0.0f, 1.0f}},
        {TB_RHI_FORMAT_R32G32_FLOAT, {0x3f800000u, 0x40000000u}, {1.0f, 2.0f, 0.0f, 1.0f}},
        {TB_RHI_FORMAT_R32G32B32_FLOAT,
         {0x3f800000u, 0x40000000u, 0x40400000u},
         {1.0f, 2.0f, 3.0f, 1.0f}},
        {TB_RHI_FORMAT_R32G32B32A32_FLOAT,
         {0x3f800000u, 0x40000000u, 0x40400000u, 0x40800000u},
         {1.0f, 2.0f, 3.0f, 4.0f}}};
    const tb_soft_shader *const shader = &tb_soft_shader_SoftTest_LoadPS;

    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++)
    {
        const tb_soft_level level = {(const uint8_t *)cases[index].words, 1, 1, 16};
        const tb_soft_texture texture = {cases[index].format, 1, 1, &level};
        quad q = make_quad();
        memset(q.b, 0, sizeof(q.b));
        bind(shader, &q, &texture, NULL, NULL, 0);
        run(shader, &q);
        TB_TEST_CONTEXT("format %d", (int)cases[index].format);
        for (int part = 0; part < 4; part++)
        {
            /* The curve of sRGB is within half a hundredth. */
            TB_TEST_EXPECT_FLOAT_NEAR((double)q.out[part][3], (double)cases[index].color[part],
                                      part == 1 ? 0.005 : 1.0e-6);
        }
    }
}

TB_TEST(soft_shader, loads_outside_give_zeros)
{
    static const float words[6] = {1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f};
    static const uint32_t columns[4] = {1u, 2u, 0xffffffffu, 0u};
    static const uint32_t levels[4] = {0u, 0u, 0u, 1u};
    static const uint32_t offsets[4] = {0u, 8u, 16u, 400u};
    const tb_soft_shader *const shader = &tb_soft_shader_SoftTest_LoadPS;
    /* The texel, then the words from each lane's offset. */
    colors wanted = {{{2.0f, 3.0f, 5.0f, 0.0f},
                      {2.0f, 4.0f, 6.0f, 0.0f},
                      {3.0f, 5.0f, 0.0f, 0.0f},
                      {5.0f, 6.0f, 0.0f, 0.0f}}};
    quad q = make_quad();

    memcpy(q.b[0], columns, sizeof(columns));
    memset(q.b[1], 0, sizeof(q.b[1]));
    memcpy(q.b[2], levels, sizeof(levels));
    memcpy(q.b[3], offsets, sizeof(offsets));
    bind(shader, &q, &four_texture, NULL, words, sizeof(words));
    run(shader, &q);
    expect(&q, &wanted, 1.0e-6);
}

TB_TEST(soft_shader, a_cube_is_read_on_the_face_a_direction_meets)
{
    /* Each face is two by two: ten times its number, and one and two more to the
     * right and down. */
    float faces[6][4] = {{0.0f}};
    tb_soft_level levels[6] = {{0}};
    const tb_soft_texture texture = {TB_RHI_FORMAT_R32_FLOAT, 1, 6, levels};
    const tb_rhi_sampler_desc nearest = {.min_filter = TB_RHI_FILTER_NEAREST,
                                         .mag_filter = TB_RHI_FILTER_NEAREST};
    /* The way to the lower right quarter of each face. */
    static const float ways[6][3] = {{1.0f, -0.5f, -0.5f}, {-1.0f, -0.5f, 0.5f},
                                     {0.5f, 1.0f, 0.5f},   {0.5f, -1.0f, -0.5f},
                                     {0.5f, -0.5f, 1.0f},  {-0.5f, -0.5f, -1.0f}};
    const tb_soft_shader *const shader = &tb_soft_shader_SoftTest_CubePS;

    for (int face = 0; face < 6; face++)
    {
        for (int texel = 0; texel < 4; texel++)
        {
            faces[face][texel] = (float)(face * 10 + texel);
        }
        levels[face] = TB_LITERAL(tb_soft_level){(const uint8_t *)faces[face], 2, 2, 8};
    }
    for (int face = 0; face < 6; face++)
    {
        quad q = make_quad();
        for (int part = 0; part < 3; part++)
        {
            for (int lane = 0; lane < 4; lane++)
            {
                q.a[part][lane] = ways[face][part] * (float)(lane + 1);
            }
        }
        bind(shader, &q, &texture, &nearest, NULL, 0);
        run(shader, &q);
        TB_TEST_CONTEXT("face %d", face);
        TB_TEST_EXPECT_FLOAT((double)q.out[0][0], ==, (double)(face * 10 + 3));
        TB_TEST_EXPECT_FLOAT((double)q.out[0][3], ==, (double)(face * 10 + 3));
    }
}
