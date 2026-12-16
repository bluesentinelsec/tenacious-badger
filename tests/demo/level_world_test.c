/* The level designer demo's world: the ground between its heights, rays
 * that meet it, each brush, the actors placed on it, and the game played
 * in it: moving, collecting, being caught, and finishing. */
#include "level_world.h"

#include "tb_test.h"

#include <math.h>

/* A flat world with no actors. */
static void open_flat(level_world *world)
{
    level_world_init(world);
    level_clear_actors(world);
    level_flatten(world);
}

/* The world a designer starts from has a level that can be played. */
TB_TEST(level_world, the_first_world_has_a_level_to_play)
{
    static level_world world;

    level_world_init(&world);
    TB_TEST_EXPECT_UINT(level_count_of(&world, LEVEL_PLAYER), ==, 1);
    TB_TEST_EXPECT_UINT(level_count_of(&world, LEVEL_FINISH), ==, 1);
    TB_TEST_EXPECT(level_count_of(&world, LEVEL_ENEMY) > 0);
    TB_TEST_EXPECT(level_count_of(&world, LEVEL_PICKUP) > 0);
    TB_TEST_EXPECT_STRING(level_kind_name(LEVEL_PICKUP), ==, "Pickup");
    TB_TEST_EXPECT_STRING(level_kind_name(LEVEL_KIND_COUNT), ==, "Actor");
    /* Its ground is hills, the same each time. */
    const float height = level_height_at(&world, 3.0f, -2.0f);
    level_hills(&world, 7u);
    TB_TEST_EXPECT_FLOAT(level_height_at(&world, 3.0f, -2.0f), ==, height);
    level_hills(&world, 8u);
    TB_TEST_EXPECT(level_height_at(&world, 3.0f, -2.0f) != height);
}

/* The ground is between the grid's heights, and a point off the terrain is
 * the nearest on it. */
TB_TEST(level_world, the_ground_is_between_its_heights)
{
    static level_world world;
    const float cell = LEVEL_SIZE / (float)(LEVEL_GRID - 1u);
    const float half = LEVEL_SIZE * 0.5f;

    open_flat(&world);
    /* One vertex raised: a tent over its four cells. */
    world.heights[5u * LEVEL_GRID + 7u] = 2.0f;
    const float x = 7.0f * cell - half;
    const float z = 5.0f * cell - half;
    TB_TEST_EXPECT_FLOAT_NEAR(level_height_at(&world, x, z), 2.0f, 1e-5f);
    TB_TEST_EXPECT_FLOAT_NEAR(level_height_at(&world, x + cell * 0.5f, z), 1.0f, 1e-5f);
    TB_TEST_EXPECT_FLOAT_NEAR(level_height_at(&world, x + cell, z), 0.0f, 1e-5f);
    TB_TEST_EXPECT_FLOAT_NEAR(level_height_at(&world, x + cell * 0.5f, z + cell * 0.5f), 0.5f,
                              1e-5f);
    TB_TEST_EXPECT(level_on_terrain(half, -half));
    TB_TEST_EXPECT(!level_on_terrain(half + 0.1f, 0.0f));
    world.heights[0] = 3.0f;
    TB_TEST_EXPECT_FLOAT_NEAR(level_height_at(&world, -half - 50.0f, -half - 50.0f), 3.0f, 1e-5f);
}

/* A ray from above meets the ground where it is, on a slope too; one that
 * looks away, or past the terrain's edge, meets nothing. */
TB_TEST(level_world, a_ray_meets_the_ground)
{
    static level_world world;
    tb_vec3 hit = {0};

    open_flat(&world);
    TB_TEST_REQUIRE(
        level_ray_terrain(&world, (tb_ray){{2.0f, 10.0f, 3.0f}, {0.0f, -1.0f, 0.0f}}, &hit));
    TB_TEST_EXPECT_FLOAT_NEAR(hit.x, 2.0f, 1e-3f);
    TB_TEST_EXPECT_FLOAT_NEAR(hit.y, 0.0f, 1e-3f);
    TB_TEST_EXPECT_FLOAT_NEAR(hit.z, 3.0f, 1e-3f);
    /* Slanting: down one for each one across. */
    TB_TEST_REQUIRE(level_ray_terrain(
        &world, (tb_ray){{0.0f, 5.0f, 0.0f}, tb_vec3_normalize((tb_vec3){1.0f, -1.0f, 0.0f})},
        &hit));
    TB_TEST_EXPECT_FLOAT_NEAR(hit.x, 5.0f, 0.01f);
    TB_TEST_EXPECT_FLOAT_NEAR(hit.y, 0.0f, 1e-3f);
    /* Onto a hill: where the ray reaches the hill's height. */
    level_sculpt(&world, 5.0f, 0.0f, 6.0f, 4.0f, LEVEL_BRUSH_RAISE, 1.0f);
    TB_TEST_REQUIRE(
        level_ray_terrain(&world, (tb_ray){{5.0f, 20.0f, 0.0f}, {0.0f, -1.0f, 0.0f}}, &hit));
    TB_TEST_EXPECT_FLOAT_NEAR(hit.y, level_height_at(&world, 5.0f, 0.0f), 1e-3f);
    TB_TEST_EXPECT(hit.y > 3.0f);
    TB_TEST_EXPECT(
        !level_ray_terrain(&world, (tb_ray){{0.0f, 5.0f, 0.0f}, {0.0f, 1.0f, 0.0f}}, &hit));
    TB_TEST_EXPECT(
        !level_ray_terrain(&world, (tb_ray){{LEVEL_SIZE, 5.0f, 0.0f}, {0.0f, -1.0f, 0.0f}}, &hit));
}

/* Each brush moves the heights under it, most in its middle and not at all
 * beyond its edge, and never past the highest or the lowest. */
TB_TEST(level_world, each_brush_shapes_the_ground_under_it)
{
    static level_world world;

    open_flat(&world);
    const uint64_t version = world.terrain_version;
    level_sculpt(&world, 0.0f, 0.0f, 4.0f, 2.0f, LEVEL_BRUSH_RAISE, 0.5f);
    TB_TEST_EXPECT(world.terrain_version > version);
    TB_TEST_EXPECT_FLOAT_NEAR(level_height_at(&world, 0.0f, 0.0f), 1.0f, 1e-4f);
    TB_TEST_EXPECT(level_height_at(&world, 2.0f, 0.0f) > 0.0f);
    TB_TEST_EXPECT(level_height_at(&world, 2.0f, 0.0f) < 1.0f);
    TB_TEST_EXPECT_FLOAT(level_height_at(&world, 5.0f, 0.0f), ==, 0.0f);

    level_sculpt(&world, 0.0f, 0.0f, 4.0f, 2.0f, LEVEL_BRUSH_LOWER, 1.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(level_height_at(&world, 0.0f, 0.0f), -1.0f, 1e-4f);

    /* Smoothing brings a peak toward its neighbors. */
    level_flatten(&world);
    world.heights[(LEVEL_GRID / 2u) * LEVEL_GRID + LEVEL_GRID / 2u] = 4.0f;
    level_sculpt(&world, 0.0f, 0.0f, 3.0f, 1.0f, LEVEL_BRUSH_SMOOTH, 0.5f);
    TB_TEST_EXPECT(level_height_at(&world, 0.0f, 0.0f) < 4.0f);
    TB_TEST_EXPECT(level_height_at(&world, 0.0f, 0.0f) > 0.0f);

    /* Flattening brings the ground around toward the height under it. */
    level_flatten(&world);
    level_sculpt(&world, 0.0f, 0.0f, 6.0f, 3.0f, LEVEL_BRUSH_RAISE, 1.0f);
    const float middle = level_height_at(&world, 0.0f, 0.0f);
    const float beside = level_height_at(&world, 3.0f, 0.0f);
    level_sculpt(&world, 0.0f, 0.0f, 6.0f, 8.0f, LEVEL_BRUSH_FLATTEN, 1.0f);
    TB_TEST_EXPECT(level_height_at(&world, 3.0f, 0.0f) > beside);
    TB_TEST_EXPECT_FLOAT_NEAR(level_height_at(&world, 0.0f, 0.0f), middle, 1e-4f);

    /* The limits hold. */
    level_sculpt(&world, 0.0f, 0.0f, 4.0f, 1000.0f, LEVEL_BRUSH_RAISE, 1.0f);
    TB_TEST_EXPECT_FLOAT(level_height_at(&world, 0.0f, 0.0f), ==, LEVEL_HIGHEST);
    level_sculpt(&world, 0.0f, 0.0f, 4.0f, 1000.0f, LEVEL_BRUSH_LOWER, 1.0f);
    TB_TEST_EXPECT_FLOAT(level_height_at(&world, 0.0f, 0.0f), ==, LEVEL_LOWEST);
    /* A brush of no size, or no time, changes nothing. */
    const uint64_t still = world.terrain_version;
    level_sculpt(&world, 0.0f, 0.0f, 0.0f, 2.0f, LEVEL_BRUSH_RAISE, 1.0f);
    level_sculpt(&world, 0.0f, 0.0f, 4.0f, 2.0f, LEVEL_BRUSH_RAISE, 0.0f);
    TB_TEST_EXPECT_UINT(world.terrain_version, ==, still);
}

/* The terrain's mesh has a vertex for each height, normals that lean away
 * from a slope, and triangles that face up. */
TB_TEST(level_world, the_mesh_follows_the_heights)
{
    static level_world world;
    static tb_mesh_vertex vertices[LEVEL_VERTEX_COUNT];
    static uint32_t indices[LEVEL_INDEX_COUNT];

    open_flat(&world);
    level_build_mesh(&world, vertices, indices);
    TB_TEST_EXPECT_FLOAT(vertices[0].position.x, ==, -LEVEL_SIZE * 0.5f);
    TB_TEST_EXPECT_FLOAT(vertices[LEVEL_VERTEX_COUNT - 1u].position.z, ==, LEVEL_SIZE * 0.5f);
    TB_TEST_EXPECT_FLOAT(vertices[100].normal.y, ==, 1.0f);
    for (size_t index = 0; index < LEVEL_INDEX_COUNT; index += 3)
    {
        const tb_vec3 a = vertices[indices[index]].position;
        const tb_vec3 b = vertices[indices[index + 1]].position;
        const tb_vec3 c = vertices[indices[index + 2]].position;
        const tb_vec3 facing = tb_vec3_cross(tb_vec3_sub(b, a), tb_vec3_sub(c, a));
        if (!(facing.y > 0.0f))
        {
            TB_TEST_EXPECT(facing.y > 0.0f);
            break;
        }
    }
    /* A slope that rises along X leans its normals back along it. */
    for (uint32_t row = 0; row < LEVEL_GRID; row++)
    {
        for (uint32_t column = 0; column < LEVEL_GRID; column++)
        {
            world.heights[(size_t)row * LEVEL_GRID + column] = (float)column;
        }
    }
    level_build_mesh(&world, vertices, indices);
    TB_TEST_EXPECT(vertices[LEVEL_GRID + 5u].normal.x < 0.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_vec3_length(vertices[LEVEL_GRID + 5u].normal), 1.0f, 1e-5f);
}

/* Actors are added, named, found, moved onto the terrain, and removed; a
 * level has one player and one finish. */
TB_TEST(level_world, actors_are_placed_on_the_terrain)
{
    static level_world world;

    open_flat(&world);
    const uint64_t version = world.actors_version;
    level_actor *const first = level_add_actor(&world, LEVEL_ENEMY, 1.0f, 2.0f);
    level_actor *const second = level_add_actor(&world, LEVEL_ENEMY, 3.0f, 4.0f);
    TB_TEST_REQUIRE(first != NULL && second != NULL);
    TB_TEST_EXPECT(world.actors_version > version);
    TB_TEST_EXPECT_STRING(first->name, ==, "Enemy 1");
    TB_TEST_EXPECT_STRING(second->name, ==, "Enemy 2");
    TB_TEST_EXPECT(first->id != second->id);
    TB_TEST_EXPECT(level_find_actor(&world, second->id) == second);
    TB_TEST_EXPECT(level_find_actor(&world, 0) == NULL);

    /* A second player is the first, moved. */
    const level_actor *const player = level_add_actor(&world, LEVEL_PLAYER, 0.0f, 0.0f);
    const level_actor *const again = level_add_actor(&world, LEVEL_PLAYER, 5.0f, 6.0f);
    TB_TEST_EXPECT(again == player);
    TB_TEST_EXPECT_UINT(level_count_of(&world, LEVEL_PLAYER), ==, 1);
    TB_TEST_EXPECT_FLOAT(player->x, ==, 5.0f);
    TB_TEST_EXPECT_STRING(player->name, ==, "Player");

    /* Off the terrain is its edge, less a margin. */
    level_move_actor(&world, first, 1000.0f, -1000.0f);
    TB_TEST_EXPECT(first->x < LEVEL_SIZE * 0.5f);
    TB_TEST_EXPECT(first->z > -LEVEL_SIZE * 0.5f);
    TB_TEST_EXPECT(level_on_terrain(first->x, first->z));

    /* Its middle is its radius above the ground under it. */
    level_sculpt(&world, 3.0f, 4.0f, 3.0f, 2.0f, LEVEL_BRUSH_RAISE, 1.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(level_actor_center(&world, second).y,
                              level_height_at(&world, 3.0f, 4.0f) + level_actor_radius(second),
                              1e-5f);
    second->size = 2.0f;
    TB_TEST_EXPECT_FLOAT_NEAR(level_actor_radius(second), 2.0f * level_actor_radius(first), 1e-5f);

    const uint32_t gone = first->id;
    TB_TEST_EXPECT(level_remove_actor(&world, gone));
    TB_TEST_EXPECT(!level_remove_actor(&world, gone));
    TB_TEST_EXPECT(level_find_actor(&world, gone) == NULL);
    TB_TEST_EXPECT_UINT(level_count_of(&world, LEVEL_ENEMY), ==, 1);

    /* A full world takes no more. */
    while (world.actor_count < LEVEL_MOST_ACTORS)
    {
        TB_TEST_REQUIRE(level_add_actor(&world, LEVEL_CRATE, 0.0f, 0.0f) != NULL);
    }
    TB_TEST_EXPECT(level_add_actor(&world, LEVEL_CRATE, 0.0f, 0.0f) == NULL);
    level_clear_actors(&world);
    TB_TEST_EXPECT_UINT(world.actor_count, ==, 0);
}

/* A ray picks the nearest actor it meets, and passes over hidden ones. */
TB_TEST(level_world, a_ray_picks_the_nearest_actor)
{
    static level_world world;

    open_flat(&world);
    level_actor *const near_one = level_add_actor(&world, LEVEL_CRATE, 0.0f, 4.0f);
    const level_actor *const far_one = level_add_actor(&world, LEVEL_CRATE, 0.0f, 0.0f);
    const tb_ray along = {{0.0f, level_actor_radius(near_one), 10.0f}, {0.0f, 0.0f, -1.0f}};
    const tb_ray away = {{0.0f, 20.0f, 10.0f}, {0.0f, 0.0f, -1.0f}};

    TB_TEST_REQUIRE(near_one != NULL && far_one != NULL);
    TB_TEST_EXPECT(level_pick_actor(&world, along) == near_one);
    near_one->hidden = true;
    TB_TEST_EXPECT(level_pick_actor(&world, along) == far_one);
    TB_TEST_EXPECT(level_pick_actor(&world, away) == NULL);
}

/* Play: the player moves as it is steered, takes the pickups it touches,
 * is sent back by an enemy, and ends the level at the finish; stopping
 * puts every actor back where it was placed. */
TB_TEST(level_world, a_level_is_played_to_its_finish)
{
    static level_world world;

    open_flat(&world);
    /* Without a player, nothing is played. */
    TB_TEST_EXPECT(!level_play_begin(&world));
    level_actor *const player = level_add_actor(&world, LEVEL_PLAYER, 0.0f, 0.0f);
    level_actor *const pickup = level_add_actor(&world, LEVEL_PICKUP, 4.0f, 0.0f);
    level_actor *const finish = level_add_actor(&world, LEVEL_FINISH, 0.0f, -8.0f);
    level_actor *const enemy = level_add_actor(&world, LEVEL_ENEMY, -6.0f, 0.0f);
    TB_TEST_REQUIRE(player != NULL && pickup != NULL && finish != NULL && enemy != NULL);
    TB_TEST_EXPECT_UINT(level_play_step(&world, 1.0f, 0.0f, 0.1f), ==, LEVEL_PLAY_NOTHING);
    TB_TEST_REQUIRE(level_play_begin(&world));
    TB_TEST_EXPECT(!level_play_begin(&world));

    /* Right is along X, as fast along a diagonal as along an axis. */
    TB_TEST_EXPECT_UINT(level_play_step(&world, 1.0f, 0.0f, 0.1f), ==, LEVEL_PLAY_NOTHING);
    const float step = player->x;
    TB_TEST_EXPECT(step > 0.0f);
    TB_TEST_EXPECT_FLOAT(player->z, ==, 0.0f);
    level_move_actor(&world, player, 0.0f, 0.0f);
    (void)level_play_step(&world, 1.0f, 1.0f, 0.1f);
    TB_TEST_EXPECT_FLOAT_NEAR(hypotf(player->x, player->z), step, 1e-4f);
    /* Forward is away, along -Z. */
    TB_TEST_EXPECT(player->z < 0.0f);

    /* Touching the pickup takes it, once. */
    level_move_actor(&world, player, 3.8f, 0.0f);
    TB_TEST_EXPECT_UINT(level_play_step(&world, 0.0f, 0.0f, 0.01f), ==, LEVEL_PLAY_COLLECTED);
    TB_TEST_EXPECT_UINT(world.collected, ==, 1);
    TB_TEST_EXPECT(pickup->taken);
    TB_TEST_EXPECT_UINT(level_play_step(&world, 0.0f, 0.0f, 0.01f), ==, LEVEL_PLAY_NOTHING);
    /* A pickup taken is no longer there to pick. */
    TB_TEST_EXPECT(level_pick_actor(&world, (tb_ray){{4.0f, 10.0f, 0.0f}, {0.0f, -1.0f, 0.0f}}) !=
                   pickup);

    /* An enemy near gives chase, and sends the player back when it touches. */
    level_move_actor(&world, player, -2.0f, 0.0f);
    (void)level_play_step(&world, 0.0f, 0.0f, 0.1f);
    TB_TEST_EXPECT(enemy->x > -6.0f);
    level_move_actor(&world, player, enemy->x + 0.3f, 0.0f);
    TB_TEST_EXPECT_UINT(level_play_step(&world, 0.0f, 0.0f, 0.01f), ==, LEVEL_PLAY_CAUGHT);
    TB_TEST_EXPECT_FLOAT(player->x, ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(enemy->x, ==, -6.0f);
    /* One far away stays where it is. */
    level_move_actor(&world, enemy, -15.0f, 0.0f);
    const float far_away = enemy->x;
    (void)level_play_step(&world, 0.0f, 0.0f, 0.1f);
    TB_TEST_EXPECT_FLOAT(enemy->x, ==, far_away);

    /* The finish ends it. */
    level_move_actor(&world, player, 0.0f, -7.5f);
    TB_TEST_EXPECT_UINT(level_play_step(&world, 0.0f, 0.0f, 0.01f), ==, LEVEL_PLAY_FINISHED);
    level_play_end(&world);
    TB_TEST_EXPECT(!world.playing);
    TB_TEST_EXPECT_FLOAT(player->x, ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(player->z, ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(enemy->x, ==, -6.0f);
    TB_TEST_EXPECT(!pickup->taken);
    /* Stopping twice is stopping once. */
    level_play_end(&world);
    TB_TEST_EXPECT(!world.playing);
}
