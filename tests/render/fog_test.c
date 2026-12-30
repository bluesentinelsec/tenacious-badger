/* The fog as numbers: fogs between two, the cells a view is cut in, where in a cell each
 * frame looks, and what of it a device and a player's settings leave. */
#include "badger/engine_settings.h"
#include "badger/fog.h"
#include "render/renderer_internal.h"

#include "badger/test.h"

#define NEAR 1e-4f

TB_TEST(fog, a_fog_begins_as_none)
{
    const tb_fog fog = TB_FOG_INIT;
    const tb_fog mist = TB_FOG_MIST_INIT;

    TB_TEST_EXPECT_FLOAT(fog.density, ==, 0.0f);
    TB_TEST_EXPECT(mist.density > 0.0f && mist.falloff > 0.0f && mist.reach > 0.0f);
}

TB_TEST(fog, a_mix_is_between_in_every_member)
{
    const tb_fog from = {0};
    const tb_fog to = {.density = 0.2f,
                       .height = 4.0f,
                       .falloff = 0.6f,
                       .start = 8.0f,
                       .color = {0.2f, 0.4f, 0.6f},
                       .glow = {2.0f, 4.0f, 6.0f},
                       .sky_light = 1.0f,
                       .forward = -0.8f,
                       .over_sky = 0.5f,
                       .reach = 100.0f};
    const tb_fog half = tb_fog_mix(&from, &to, 0.5f);
    const tb_fog all = tb_fog_mix(&from, &to, 1.0f);

    TB_TEST_EXPECT_FLOAT_NEAR(half.density, 0.1f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(half.height, 2.0f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(half.falloff, 0.3f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(half.start, 4.0f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(half.color.y, 0.2f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(half.glow.z, 3.0f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(half.sky_light, 0.5f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(half.forward, -0.4f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(half.over_sky, 0.25f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(half.reach, 50.0f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(all.density, to.density, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(all.reach, to.reach, NEAR);
}

/* Cells are about as wide as high in a view of any shape, and every slice has a place in
 * the texture that holds them side by side. */
TB_TEST(fog, cells_fit_the_view_and_their_texture)
{
    static const uint32_t sizes[][2] = {{1280, 800}, {3840, 2160}, {600, 1200}, {10000, 10}};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(sizes); index++)
    {
        for (uint32_t slices = 1; slices <= TB_RENDERER_MAX_FOG_SLICES; slices++)
        {
            const tb_fog_grid grid = tb_fog_grid_of(slices, sizes[index][0], sizes[index][1]);
            TB_TEST_CONTEXT("%u slices of size %d", slices, (int)index);
            TB_TEST_EXPECT_UINT(grid.slices, ==, slices);
            TB_TEST_EXPECT_UINT(grid.rows, ==, slices * 2u);
            TB_TEST_EXPECT_UINT(grid.columns, >=, 1u);
            TB_TEST_EXPECT_UINT(grid.side_by_side * grid.side_by_side, >=, slices);
            /* What every backend's textures may be. */
            TB_TEST_EXPECT_UINT(grid.columns * grid.side_by_side, <=, 8192u);
            TB_TEST_EXPECT_UINT(grid.rows * grid.side_by_side, <=, 8192u);
        }
    }
    TB_TEST_EXPECT_UINT(tb_fog_grid_of(48, 1600, 900).columns, ==, 171u);
    TB_TEST_EXPECT_UINT(tb_fog_grid_of(0, 1600, 900).slices, ==, 0u);
}

/* Any run of frames looks all over a cell: in one half about as often as in the other. */
TB_TEST(fog, frames_look_all_over_a_cell)
{
    for (uint32_t first = 0; first < 5000u; first += 1000u)
    {
        int over[3] = {0};
        for (uint32_t frame = first; frame < first + 20u; frame++)
        {
            const tb_vec3 at = tb_fog_within(frame);
            TB_TEST_EXPECT(at.x >= 0.0f && at.x < 1.0f && at.y >= 0.0f && at.y < 1.0f &&
                           at.z >= 0.0f && at.z < 1.0f);
            over[0] += at.x >= 0.5f;
            over[1] += at.y >= 0.5f;
            over[2] += at.z >= 0.5f;
        }
        for (int way = 0; way < 3; way++)
        {
            TB_TEST_CONTEXT("from frame %u, way %d", first, way);
            TB_TEST_EXPECT_INT(over[way], >=, 6);
            TB_TEST_EXPECT_INT(over[way], <=, 14);
        }
    }
}
