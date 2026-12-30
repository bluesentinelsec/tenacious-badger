/* What the software renderer's rasterizer covers, and in what order, pixel by pixel. */
#include "soft_easel.h"

#include "badger/memory.h"

#include "badger/test.h"

#include <math.h>

static const float red[4] = {1.0f, 0.0f, 0.0f, 1.0f};
static const float green[4] = {0.0f, 1.0f, 0.0f, 1.0f};

/* Triangles that share edges cover each pixel of what they make together exactly once,
 * wherever their corners are: a fan about a point, added up, is 1 everywhere. */
TB_TEST(soft_raster, triangles_that_share_edges_meet_with_no_gap_and_no_overlap)
{
    enum
    {
        SPOKES = 40,
        ROUNDS = 8
    };
    easel *const e = easel_open();
    tb_rhi_graphics_pipeline_desc desc = easel_describe(e, VS_THROUGH, PS_COLOR);
    uint32_t noise = 12345;

    desc.blend[0] = TB_LITERAL(tb_rhi_blend){.enabled = true,
                                             .color_source = TB_RHI_BLEND_ONE,
                                             .color_dest = TB_RHI_BLEND_ONE,
                                             .alpha_source = TB_RHI_BLEND_ONE,
                                             .alpha_dest = TB_RHI_BLEND_ONE};
    const tb_rhi_pipeline pipeline = easel_pipeline(e, &desc);
    for (uint32_t round = 0; round < ROUNDS; round++)
    {
        easel_vertex fan[SPOKES * 3] = TB_ZERO;
        float middle[2] = {0};
        for (size_t part = 0; part < 2; part++)
        {
            noise = noise * 1664525u + 1013904223u;
            middle[part] = 0.2f + 0.6f * (float)(noise >> 16) / 65535.0f;
        }
        for (uint32_t spoke = 0; spoke < SPOKES; spoke++)
        {
            fan[spoke * 3u] =
                easel_corner(middle[0] * EASEL_WIDE, middle[1] * EASEL_HIGH, 0.5f, 1.0f, red);
            for (uint32_t end = 0; end < 2; end++)
            {
                /* Far outside of the target, so that it is wholly covered. */
                const float turn = (float)((spoke + end) % SPOKES) * 6.2831853f / (float)SPOKES;
                fan[spoke * 3u + 1u + end] =
                    easel_corner(EASEL_WIDE * 0.5f + 400.0f * cosf(turn),
                                 EASEL_HIGH * 0.5f + 400.0f * sinf(turn), 0.5f, 1.0f, red);
            }
        }
        easel_set_vertices(e, fan, TB_TEST_COUNT_OF(fan));
        easel_begin(e, -1.0f);
        easel_draw(e, pipeline, 0, SPOKES * 3);
        easel_finish(e);
        TB_TEST_CONTEXT("round %u", round);
        TB_TEST_EXPECT_UINT(easel_count(e, 0, 1.0f), ==, EASEL_PIXELS);
    }
    tb_rhi_pipeline_destroy(e->device, pipeline);
    easel_close(e);
}

/* A pixel is covered when its middle is: an edge through middles gives them to the
 * triangle whose left or top it is. */
TB_TEST(soft_raster, a_rectangle_covers_the_pixels_whose_middles_it_holds)
{
    easel *const e = easel_open();
    const tb_rhi_graphics_pipeline_desc desc = easel_describe(e, VS_THROUGH, PS_COLOR);
    const tb_rhi_pipeline pipeline = easel_pipeline(e, &desc);
    easel_vertex both[12] = TB_ZERO;

    easel_rectangle(both, 10.5f, 20.5f, 90.5f, 70.5f, 0.5f, red);
    easel_rectangle(both + 6, 100.2f, 3.4f, 103.6f, 4.6f, 0.5f, green);
    easel_set_vertices(e, both, 12);
    easel_begin(e, -1.0f);
    easel_draw(e, pipeline, 0, 12);
    easel_finish(e);
    TB_TEST_EXPECT_UINT(easel_count(e, 0, 1.0f), ==, 80 * 50);
    TB_TEST_EXPECT_FLOAT_NEAR(e->pixels[20][10][0], 1.0f, 1.0e-4f);
    TB_TEST_EXPECT_FLOAT_NEAR(e->pixels[70][10][0], 0.0f, 1.0e-4f);
    TB_TEST_EXPECT_FLOAT_NEAR(e->pixels[20][90][0], 0.0f, 1.0e-4f);
    /* Columns 100 to 103, and the two rows whose middles are from 3.4 to 4.6. */
    TB_TEST_EXPECT_UINT(easel_count(e, 1, 1.0f), ==, 4 * 2);
    tb_rhi_pipeline_destroy(e->device, pipeline);
    easel_close(e);
}

/* What crosses the eye's plane, or reaches past any number a rasterizer counts to, is
 * cut to what is seen; what is behind, or farther than the farthest, is not drawn. */
TB_TEST(soft_raster, what_is_out_of_view_is_cut_away)
{
    easel *const e = easel_open();
    const tb_rhi_graphics_pipeline_desc desc = easel_describe(e, VS_THROUGH, PS_COLOR);
    const tb_rhi_pipeline pipeline = easel_pipeline(e, &desc);
    const float wide = EASEL_WIDE;
    const float high = EASEL_HIGH;
    easel_vertex all[18] = TB_ZERO;

    /* One far past every edge, one before the near plane, one past the far one. */
    easel_rectangle(all, -4.0e6f, -3.0e6f, 5.0e6f, 2.0e6f, 0.5f, red);
    easel_rectangle(all + 6, 0.0f, 0.0f, wide, high, -0.5f, green);
    easel_rectangle(all + 12, 0.0f, 0.0f, wide, high, 1.5f, green);
    easel_set_vertices(e, all, 18);
    easel_begin(e, -1.0f);
    easel_draw(e, pipeline, 0, 18);
    easel_finish(e);
    TB_TEST_EXPECT_UINT(easel_count(e, 0, 1.0f), ==, EASEL_PIXELS);
    TB_TEST_EXPECT_UINT(easel_count(e, 1, 0.0f), ==, EASEL_PIXELS);

    /* From before the near plane to beyond it: the seam is where depth is 0. */
    const easel_vertex slope[6] = {
        easel_corner(0, 0, -1, 1, red),    easel_corner(0, high, -1, 1, red),
        easel_corner(wide, 0, 1, 1, red),  easel_corner(wide, 0, 1, 1, red),
        easel_corner(0, high, -1, 1, red), easel_corner(wide, high, 1, 1, red)};
    easel_set_vertices(e, slope, 6);
    easel_begin(e, -1.0f);
    easel_draw(e, pipeline, 0, 6);
    easel_finish(e);
    TB_TEST_EXPECT_FLOAT_NEAR(e->pixels[50][EASEL_WIDE / 2 - 2][0], 0.0f, 1.0e-4f);
    TB_TEST_EXPECT_FLOAT_NEAR(e->pixels[50][EASEL_WIDE / 2 + 2][0], 1.0f, 1.0e-4f);

    /* A floor from behind the eye to a line across the view: below the line it is all
     * there, and above it there is none. */
    const easel_vertex under[6] = {
        {{-90, -1, 0.1f, -1}, {1, 0, 0, 1}}, {{90, -1, 0.1f, -1}, {1, 0, 0, 1}},
        {{-90, -1, 0.1f, 4}, {1, 0, 0, 1}},  {{-90, -1, 0.1f, 4}, {1, 0, 0, 1}},
        {{90, -1, 0.1f, -1}, {1, 0, 0, 1}},  {{90, -1, 0.1f, 4}, {1, 0, 0, 1}}};
    easel_set_vertices(e, under, 6);
    easel_begin(e, -1.0f);
    easel_draw(e, pipeline, 0, 6);
    easel_finish(e);
    /* Four away, a floor one below the eye is a quarter of the way down from the middle. */
    const float line = high * (1.0f + 0.25f) * 0.5f;
    for (size_t row = 0; row < EASEL_HIGH; row++)
    {
        const float middle = (float)row + 0.5f;
        if (fabsf(middle - line) > 1.0f)
        {
            TB_TEST_CONTEXT("row %zu", row);
            TB_TEST_EXPECT_FLOAT_NEAR(e->pixels[row][75][0], middle > line ? 1.0f : 0.0f, 1.0e-4f);
        }
    }
    tb_rhi_pipeline_destroy(e->device, pipeline);
    easel_close(e);
}

/* Faces are left out by how they are wound, and a pixel shader learns which it is on
 * and where. */
TB_TEST(soft_raster, faces_are_told_by_their_winding)
{
    static const struct
    {
        tb_rhi_cull cull;
        bool clockwise;
        bool seen, front;
    } cases[] = {{TB_RHI_CULL_NONE, false, true, true},   {TB_RHI_CULL_NONE, true, true, false},
                 {TB_RHI_CULL_BACK, false, true, true},   {TB_RHI_CULL_BACK, true, false, false},
                 {TB_RHI_CULL_FRONT, false, false, true}, {TB_RHI_CULL_FRONT, true, true, false}};
    easel *const e = easel_open();
    easel_vertex corners[6] = TB_ZERO;

    easel_rectangle(corners, 0.0f, 0.0f, EASEL_WIDE, EASEL_HIGH, 0.25f, red);
    easel_set_vertices(e, corners, 6);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(cases); index++)
    {
        tb_rhi_graphics_pipeline_desc desc = easel_describe(e, VS_THROUGH, PS_PLACE);
        desc.cull = cases[index].cull;
        desc.clockwise_front = cases[index].clockwise;
        const tb_rhi_pipeline pipeline = easel_pipeline(e, &desc);
        easel_begin(e, -1.0f);
        easel_draw(e, pipeline, 0, 6);
        easel_finish(e);
        const float *const pixel = e->pixels[31][77];
        const float seen = cases[index].seen ? 1.0f : 0.0f;
        const float front = cases[index].front ? 1.0f : 0.0f;
        TB_TEST_CONTEXT("case %zu", index);
        TB_TEST_EXPECT_FLOAT_NEAR(pixel[0], 77.5f * seen, 1.0e-3f);
        TB_TEST_EXPECT_FLOAT_NEAR(pixel[1], 31.5f * seen, 1.0e-3f);
        TB_TEST_EXPECT_FLOAT_NEAR(pixel[2], 0.25f * seen, 1.0e-4f);
        TB_TEST_EXPECT_FLOAT_NEAR(pixel[3], front * seen, 1.0e-4f);
        tb_rhi_pipeline_destroy(e->device, pipeline);
    }
    easel_close(e);
}

/* A value goes from corner to corner as it does in the scene, not on the screen, and
 * one that is flat is one corner's all over. */
TB_TEST(soft_raster, values_follow_the_surface)
{
    static const float from[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    easel *const e = easel_open();
    const float wide = EASEL_WIDE;
    const float high = EASEL_HIGH;
    /* Its right side is four times as far as its left. */
    const easel_vertex leaning[6] = {
        easel_corner(0, 0, 0.5f, 1, from),    easel_corner(0, high, 0.5f, 1, from),
        easel_corner(wide, 0, 0.5f, 4, red),  easel_corner(wide, 0, 0.5f, 4, red),
        easel_corner(0, high, 0.5f, 1, from), easel_corner(wide, high, 0.5f, 4, red)};

    easel_set_vertices(e, leaning, 6);
    for (size_t round = 0; round < 2; round++)
    {
        const bool smooth = round == 0;
        const tb_rhi_graphics_pipeline_desc desc =
            easel_describe(e, VS_THROUGH, smooth ? PS_COLOR : PS_FLAT);
        const tb_rhi_pipeline pipeline = easel_pipeline(e, &desc);
        easel_begin(e, -1.0f);
        easel_draw(e, pipeline, 0, 6);
        easel_finish(e);
        for (size_t column = 0; column < EASEL_WIDE; column += 15)
        {
            const float across = ((float)column + 0.5f) / wide;
            const float share = (across / 4.0f) / (1.0f - across + across / 4.0f);
            /* On the row through the middle, the first triangle is left of the middle. */
            const float corner = column < EASEL_WIDE / 2 ? 0.0f : 1.0f;
            TB_TEST_CONTEXT("column %zu", column);
            TB_TEST_EXPECT_FLOAT_NEAR(e->pixels[50][column][0], smooth ? share : corner, 2.0e-3f);
        }
        tb_rhi_pipeline_destroy(e->device, pipeline);
    }
    easel_close(e);
}

/* Strips, lists by index of either width, lines and points draw what they say. */
TB_TEST(soft_raster, primitives_are_put_together_as_their_topology_says)
{
    static const uint16_t narrow[6] = {0, 1, 2, 2, 1, 3};
    static const uint32_t whole[6] = {1, 2, 3, 3, 2, 4};
    static const tb_rhi_topology topologies[] = {
        TB_RHI_TOPOLOGY_TRIANGLES, TB_RHI_TOPOLOGY_TRIANGLE_STRIP, TB_RHI_TOPOLOGY_LINES,
        TB_RHI_TOPOLOGY_LINE_STRIP, TB_RHI_TOPOLOGY_POINTS};
    easel *const e = easel_open();
    /* The first is of no use to anything, and out of view. */
    const easel_vertex corners[5] = {{{9, 9, 9, 1}, {0, 0, 0, 0}},
                                     easel_corner(20.25f, 10.25f, 0.5f, 1, red),
                                     easel_corner(20.25f, 60.25f, 0.5f, 1, red),
                                     easel_corner(80.25f, 10.25f, 0.5f, 1, red),
                                     easel_corner(80.25f, 60.25f, 0.5f, 1, red)};
    tb_rhi_pipeline pipelines[TB_TEST_COUNT_OF(topologies)] = TB_ZERO;
    size_t drawn[TB_TEST_COUNT_OF(topologies)] = {0};

    easel_set_vertices(e, corners, 5);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(topologies); index++)
    {
        tb_rhi_graphics_pipeline_desc desc = easel_describe(e, VS_THROUGH, PS_COLOR);
        desc.cull = TB_RHI_CULL_BACK;
        desc.topology = topologies[index];
        pipelines[index] = easel_pipeline(e, &desc);
        easel_begin(e, -1.0f);
        easel_draw(e, pipelines[index], 1, topologies[index] == TB_RHI_TOPOLOGY_TRIANGLES ? 3 : 4);
        easel_finish(e);
        drawn[index] = easel_count(e, 0, 1.0f);
    }
    TB_TEST_EXPECT_UINT(drawn[0], >=, 60 * 50 / 2 - 30);
    TB_TEST_EXPECT_UINT(drawn[0], <=, 60 * 50 / 2 + 30);
    TB_TEST_EXPECT_UINT(drawn[1], ==, 60 * 50);
    /* Two lines down, and a third that slants up between them. */
    TB_TEST_EXPECT_UINT(drawn[2], >=, 98);
    TB_TEST_EXPECT_UINT(drawn[2], <=, 102);
    TB_TEST_EXPECT_UINT(drawn[3], >=, 150);
    TB_TEST_EXPECT_UINT(drawn[3], <=, 170);
    TB_TEST_EXPECT_UINT(drawn[4], ==, 4);

    /* From a place in the indices, each index moved on by one; and as they are. */
    tb_rhi_buffer_write(e->device, e->indices, 4, narrow, sizeof(narrow));
    tb_rhi_buffer_write(e->device, e->indices, 256, whole, sizeof(whole));
    for (size_t round = 0; round < 2; round++)
    {
        easel_begin(e, -1.0f);
        tb_rhi_cmd_pipeline(e->list, pipelines[0]);
        tb_rhi_cmd_vertex_buffer(e->list, 0, e->vertices, 0);
        tb_rhi_cmd_index_buffer(e->list, e->indices, round == 0 ? 0 : 256,
                                round == 0 ? TB_RHI_FORMAT_R16_UINT : TB_RHI_FORMAT_R32_UINT);
        tb_rhi_cmd_draw_indexed(e->list, 6, 1, round == 0 ? 2 : 0, round == 0 ? 1 : 0, 0);
        easel_finish(e);
        TB_TEST_CONTEXT("round %zu", round);
        TB_TEST_EXPECT_UINT(easel_count(e, 0, 1.0f), ==, 60 * 50);
    }
    for (size_t index = 0; index < TB_TEST_COUNT_OF(topologies); index++)
    {
        tb_rhi_pipeline_destroy(e->device, pipelines[index]);
    }
    easel_close(e);
}

/* Instances are drawn in turn, each knowing its number, and what is outside of the
 * scissor is left alone. */
TB_TEST(soft_raster, instances_are_drawn_in_order_within_the_scissor)
{
    easel *const e = easel_open();
    const tb_rhi_graphics_pipeline_desc desc = easel_describe(e, VS_EVERYWHERE, PS_COLOR);
    const tb_rhi_pipeline pipeline = easel_pipeline(e, &desc);

    easel_begin(e, -1.0f);
    tb_rhi_cmd_pipeline(e->list, pipeline);
    tb_rhi_cmd_scissor(e->list, TB_LITERAL(tb_rhi_rect){.x = 7, .y = 9, .width = 80, .height = 70});
    tb_rhi_cmd_draw(e->list, 3, 5, 0, 0);
    tb_rhi_cmd_scissor(e->list,
                       TB_LITERAL(tb_rhi_rect){.x = 100, .y = 90, .width = 51, .height = 11});
    tb_rhi_cmd_draw(e->list, 3, 3, 0, 0);
    easel_finish(e);
    TB_TEST_EXPECT_UINT(easel_count(e, 2, 4.0f), ==, 80 * 70);
    TB_TEST_EXPECT_UINT(easel_count(e, 2, 2.0f), ==, 51 * 11);
    TB_TEST_EXPECT_UINT(easel_count(e, 2, 0.0f), ==, EASEL_PIXELS - 80 * 70 - 51 * 11);
    tb_rhi_pipeline_destroy(e->device, pipeline);
    easel_close(e);
}

/* What is drawn later is over what was drawn before, however many triangles there are
 * and whichever threads set them up. */
TB_TEST(soft_raster, many_triangles_are_drawn_in_their_order)
{
    enum
    {
        SHEETS = EASEL_VERTICES / 6
    };
    easel *const e = easel_open();
    const tb_rhi_graphics_pipeline_desc desc = easel_describe(e, VS_THROUGH, PS_COLOR);
    const tb_rhi_pipeline pipeline = easel_pipeline(e, &desc);
    easel_vertex *const corners = (easel_vertex *)tb_calloc((size_t)SHEETS * 6u, sizeof(*corners));

    for (size_t sheet = 0; sheet < SHEETS; sheet++)
    {
        const float color[4] = {(float)(sheet + 1u), 0.0f, 0.0f, 1.0f};
        easel_rectangle(&corners[sheet * 6u], 0.0f, 0.0f, EASEL_WIDE, EASEL_HIGH, 0.5f, color);
    }
    easel_set_vertices(e, corners, (size_t)SHEETS * 6u);
    easel_begin(e, -1.0f);
    easel_draw(e, pipeline, 0, SHEETS * 6);
    easel_finish(e);
    TB_TEST_EXPECT_UINT(easel_count(e, 0, (float)SHEETS), ==, EASEL_PIXELS);
    tb_free(corners);
    tb_rhi_pipeline_destroy(e->device, pipeline);
    easel_close(e);
}

/* A draw that blends has under it what was drawn before, though an opaque triangle is
 * shaded only where nothing opaque covers it, and one that discards leaves it. */
TB_TEST(soft_raster, what_blends_and_what_discards_find_what_was_drawn_before)
{
    enum
    {
        LEFT = 0,
        RIGHT = 6,
        ADDED = 12,
        GRAY = 18,
        DISCARDED = 24,
        LAST = 30,
        CORNERS = 36
    };
    static const float one_red[4] = {1.0f, 0.0f, 0.0f, 1.0f};
    static const float one_green[4] = {0.0f, 1.0f, 0.0f, 1.0f};
    static const float one_blue[4] = {0.0f, 0.0f, 1.0f, 1.0f};
    static const float gray[4] = {0.5f, 0.5f, 0.5f, 1.0f};
    static const float four_blue[4] = {0.0f, 0.0f, 4.0f, 1.0f};
    static const struct
    {
        int x, y;
        float color[3];
    } expected[] = {
        {10, 10, {0.5f, 0.5f, 0.5f}}, {30, 10, {1.0f, 0.0f, 1.0f}}, {30, 80, {1.0f, 0.0f, 0.0f}},
        {80, 10, {0.0f, 1.0f, 1.0f}}, {80, 80, {0.0f, 1.0f, 0.0f}}, {145, 10, {0.0f, 0.0f, 4.0f}},
    };
    easel *const e = easel_open();
    easel_vertex corners[CORNERS] = TB_ZERO;
    tb_rhi_graphics_pipeline_desc desc = easel_describe(e, VS_THROUGH, PS_COLOR);
    const tb_rhi_pipeline smooth = easel_pipeline(e, &desc);

    desc.pixel = e->shaders[PS_FLAT];
    const tb_rhi_pipeline flat = easel_pipeline(e, &desc);
    desc.pixel = e->shaders[PS_DISCARD];
    const tb_rhi_pipeline discards = easel_pipeline(e, &desc);
    desc.pixel = e->shaders[PS_COLOR];
    desc.blend[0] = TB_LITERAL(tb_rhi_blend){.enabled = true,
                                             .color_source = TB_RHI_BLEND_ONE,
                                             .color_dest = TB_RHI_BLEND_ONE,
                                             .alpha_source = TB_RHI_BLEND_ONE,
                                             .alpha_dest = TB_RHI_BLEND_ONE};
    const tb_rhi_pipeline adds = easel_pipeline(e, &desc);
    easel_rectangle(&corners[LEFT], 0, 0, 100, EASEL_HIGH, 0.5f, one_red);
    easel_rectangle(&corners[RIGHT], 50, 0, EASEL_WIDE, EASEL_HIGH, 0.5f, one_green);
    easel_rectangle(&corners[ADDED], 0, 0, EASEL_WIDE, 50, 0.5f, one_blue);
    easel_rectangle(&corners[GRAY], 0, 0, 20, EASEL_HIGH, 0.5f, gray);
    /* Of no red, so that all of it is discarded. */
    easel_rectangle(&corners[DISCARDED], 0, 0, EASEL_WIDE, EASEL_HIGH, 0.5f, one_green);
    easel_rectangle(&corners[LAST], 140, 0, EASEL_WIDE, EASEL_HIGH, 0.5f, four_blue);
    easel_set_vertices(e, corners, CORNERS);

    easel_begin(e, -1.0f);
    easel_draw(e, smooth, LEFT, 6);
    easel_draw(e, flat, RIGHT, 6);
    easel_draw(e, adds, ADDED, 6);
    easel_draw(e, discards, GRAY, 12);
    easel_draw(e, smooth, LAST, 6);
    easel_finish(e);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(expected); index++)
    {
        const float *const pixel = e->pixels[expected[index].y][expected[index].x];
        TB_TEST_CONTEXT("(%d, %d)", expected[index].x, expected[index].y);
        for (size_t channel = 0; channel < 3; channel++)
        {
            TB_TEST_EXPECT_FLOAT_NEAR(pixel[channel], expected[index].color[channel], 1.0e-6f);
        }
    }
    tb_rhi_pipeline_destroy(e->device, smooth);
    tb_rhi_pipeline_destroy(e->device, flat);
    tb_rhi_pipeline_destroy(e->device, discards);
    tb_rhi_pipeline_destroy(e->device, adds);
    easel_close(e);
}
