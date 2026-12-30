/* The foundry's map: it is closed, everywhere in it is reached on foot, someone who walks
 * keeps out of its walls and comes back from its lava, and its camera's way is clear. */
#include "badger/test.h"

#include "foundry_map.h"

#include <math.h>
#include <string.h>

#define TICK (1.0f / 60.0f)

/* Mark all that is reached on foot from a cell. */
static void reach(bool reached[FOUNDRY_ROWS][FOUNDRY_COLUMNS], int column, int row)
{
    static const int across[4] = {1, -1, 0, 0};
    static const int down[4] = {0, 0, 1, -1};
    const foundry_sector *const here = foundry_sector_at(column, row);

    reached[row][column] = true;
    for (int side = 0; side < 4; side++)
    {
        const int next_column = column + across[side];
        const int next_row = row + down[side];
        const foundry_sector *const next = foundry_sector_at(next_column, next_row);
        if (next != NULL && next->ground != FOUNDRY_LAVA && !reached[next_row][next_column] &&
            fabsf(next->floor - here->floor) <= FOUNDRY_STEP)
        {
            reach(reached, next_column, next_row);
        }
    }
}

TB_TEST(foundry_map, everywhere_is_reached_on_foot)
{
    bool reached[FOUNDRY_ROWS][FOUNDRY_COLUMNS] = {0};
    float yaw = 0.0f;
    const foundry_walker start = foundry_start(&yaw);

    reach(reached, (int)(start.feet.x / FOUNDRY_CELL), (int)(start.feet.z / FOUNDRY_CELL));
    for (int row = 0; row < FOUNDRY_ROWS; row++)
    {
        for (int column = 0; column < FOUNDRY_COLUMNS; column++)
        {
            const foundry_sector *const sector = foundry_sector_at(column, row);
            TB_TEST_CONTEXT("column %d of row %d", column, row);
            TB_TEST_EXPECT(sector == NULL || sector->ground == FOUNDRY_LAVA ||
                           reached[row][column]);
            /* Solid all round, so that nothing is seen out of. */
            TB_TEST_EXPECT(sector == NULL || (row > 0 && row < FOUNDRY_ROWS - 1 && column > 0 &&
                                              column < FOUNDRY_COLUMNS - 1));
        }
    }
}

/* The faces close the map: the flow through a closed surface of a field that grows by one a
 * meter each way is three times the volume within it. */
TB_TEST(foundry_map, its_faces_close_it)
{
    double volume = 0.0;
    double flow = 0.0;

    for (int row = 0; row < FOUNDRY_ROWS; row++)
    {
        for (int column = 0; column < FOUNDRY_COLUMNS; column++)
        {
            const foundry_sector *const sector = foundry_sector_at(column, row);
            foundry_face faces[FOUNDRY_CELL_FACES] = {0};
            const size_t count = foundry_cell_faces(column, row, faces);
            TB_TEST_REQUIRE(count <= FOUNDRY_CELL_FACES);
            for (size_t index = 0; index < count; index++)
            {
                const tb_vec3 *const at = faces[index].corners;
                const tb_vec3 area =
                    tb_vec3_cross(tb_vec3_sub(at[1], at[0]), tb_vec3_sub(at[3], at[0]));
                /* It is wound the way it faces. */
                TB_TEST_REQUIRE(tb_vec3_dot(area, faces[index].normal) > 0.0f);
                /* Inward, since it is seen from within. */
                flow -= (double)tb_vec3_dot(area, at[0]);
            }
            if (sector != NULL)
            {
                volume += (double)(FOUNDRY_CELL * FOUNDRY_CELL * (sector->ceiling - sector->floor));
            }
        }
    }
    TB_TEST_EXPECT_FLOAT_NEAR((float)(flow / 3.0 / volume), 1.0f, 0.0001f);
}

/* Someone who walks one way and another for a long time is never in a wall or under a floor. */
TB_TEST(foundry_map, a_walker_keeps_out_of_walls)
{
    float yaw = 0.0f;
    foundry_walker walker = foundry_start(&yaw);
    uint32_t dice = 12345u;
    tb_vec2 way = {0};
    int burns = 0;

    for (int tick = 0; tick < 60000; tick++)
    {
        if (tick % 45 == 0)
        {
            dice = dice * 1664525u + 1013904223u;
            const float turn = (float)(dice >> 16u) / 65536.0f * 6.2831853f;
            way = TB_LITERAL(tb_vec2){cosf(turn) * 6.0f * TICK, sinf(turn) * 6.0f * TICK};
        }
        foundry_walk(&walker, way, TICK);
        burns += walker.burned ? 1 : 0;
        const foundry_sector *const sector = foundry_sector_at((int)(walker.feet.x / FOUNDRY_CELL),
                                                               (int)(walker.feet.z / FOUNDRY_CELL));
        TB_TEST_REQUIRE(sector != NULL);
        TB_TEST_REQUIRE(walker.feet.y >= sector->floor - 0.001f);
        TB_TEST_REQUIRE(walker.feet.y + 1.8f <= sector->ceiling + 0.001f);
    }
    TB_TEST_EXPECT_INT(burns, >, 0);
}

TB_TEST(foundry_map, a_walker_climbs_the_steps)
{
    foundry_walker walker = {.feet = {8.0f, 0.0f, 27.0f}, .safe = {8.0f, 0.0f, 27.0f}};

    for (int tick = 0; tick < 240; tick++)
    {
        foundry_walk(&walker, TB_LITERAL(tb_vec2){0.0f, -4.0f * TICK}, TICK);
    }
    TB_TEST_EXPECT_FLOAT_NEAR(walker.feet.y, 1.6f, 0.001f);
}

TB_TEST(foundry_map, lava_takes_a_walker_back)
{
    foundry_walker walker = {.feet = {21.0f, 0.0f, 29.0f}, .safe = {21.0f, 0.0f, 29.0f}};
    bool burned = false;

    for (int tick = 0; tick < 120 && !burned; tick++)
    {
        foundry_walk(&walker, TB_LITERAL(tb_vec2){4.0f * TICK, 0.0f}, TICK);
        burned = walker.burned;
    }
    TB_TEST_REQUIRE(burned);
    TB_TEST_EXPECT_FLOAT(walker.feet.y, ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(walker.feet.x, <, 23.0f);
}

/* The camera keeps half a meter from what is solid, and moves no faster than one can follow. */
TB_TEST(foundry_map, the_cameras_way_is_clear)
{
    tb_vec3 last = {0};
    tb_vec3 target = {0};

    foundry_tour(0.0, &last, &target);
    for (int tick = 1; tick <= (int)(FOUNDRY_TOUR_SECONDS * 60.0); tick++)
    {
        tb_vec3 eye = {0};
        foundry_tour((double)tick / 60.0, &eye, &target);
        TB_TEST_CONTEXT("at %.2f seconds: %.2f %.2f %.2f", (double)tick / 60.0, (double)eye.x,
                        (double)eye.y, (double)eye.z);
        for (int corner = 0; corner < 4; corner++)
        {
            const foundry_sector *const sector = foundry_sector_at(
                (int)floorf((eye.x + (corner % 2 == 0 ? -0.5f : 0.5f)) / FOUNDRY_CELL),
                (int)floorf((eye.z + (corner / 2 == 0 ? -0.5f : 0.5f)) / FOUNDRY_CELL));
            TB_TEST_REQUIRE(sector != NULL);
            TB_TEST_REQUIRE(eye.y > sector->floor + 0.5f && eye.y < sector->ceiling - 0.3f);
        }
        TB_TEST_REQUIRE(tb_vec3_distance(eye, last) < 8.0f * TICK);
        TB_TEST_REQUIRE(tb_vec3_distance(eye, target) > 0.1f);
        last = eye;
    }
}

/* Every lamp hangs in the open, and gives light. */
TB_TEST(foundry_map, its_lamps_are_in_the_open)
{
    size_t count = 0;
    const foundry_lamp *const lamps = foundry_lamps(&count);

    for (size_t index = 0; index < count; index++)
    {
        const tb_vec3 at = lamps[index].position;
        const foundry_sector *const sector =
            foundry_sector_at((int)(at.x / FOUNDRY_CELL), (int)(at.z / FOUNDRY_CELL));
        TB_TEST_CONTEXT("lamp %zu", index);
        TB_TEST_REQUIRE(sector != NULL);
        TB_TEST_EXPECT(at.y > sector->floor && at.y < sector->ceiling);
        for (int moment = 0; moment < 500; moment++)
        {
            const float level = foundry_lamp_level(index, (double)moment * 0.13);
            TB_TEST_REQUIRE(level > 0.0f && level < 1.2f);
        }
    }
}
