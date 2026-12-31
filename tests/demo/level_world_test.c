/* The level designer demo's world: the ground between its heights, rays
 * that meet it, each brush, the actors placed on it, and the game played
 * in it: moving, collecting, being caught, and finishing. */
#include "level_world.h"

#include "badger/memory.h"
#include "badger/str.h"

#include "badger/test.h"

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
    level_world_free(&world);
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
    level_world_free(&world);
}

/* A ray from above meets the ground where it is, on a slope too; one that
 * looks away, or past the terrain's edge, meets nothing. */
TB_TEST(level_world, a_ray_meets_the_ground)
{
    static level_world world;
    tb_vec3 hit = {0};

    open_flat(&world);
    TB_TEST_REQUIRE(level_ray_terrain(
        &world, TB_LITERAL(tb_ray){{2.0f, 10.0f, 3.0f}, {0.0f, -1.0f, 0.0f}}, &hit));
    TB_TEST_EXPECT_FLOAT_NEAR(hit.x, 2.0f, 1e-3f);
    TB_TEST_EXPECT_FLOAT_NEAR(hit.y, 0.0f, 1e-3f);
    TB_TEST_EXPECT_FLOAT_NEAR(hit.z, 3.0f, 1e-3f);
    /* Slanting: down one for each one across. */
    TB_TEST_REQUIRE(level_ray_terrain(
        &world,
        TB_LITERAL(tb_ray){{0.0f, 5.0f, 0.0f},
                           tb_vec3_normalize(TB_LITERAL(tb_vec3){1.0f, -1.0f, 0.0f})},
        &hit));
    TB_TEST_EXPECT_FLOAT_NEAR(hit.x, 5.0f, 0.01f);
    TB_TEST_EXPECT_FLOAT_NEAR(hit.y, 0.0f, 1e-3f);
    /* Onto a hill: where the ray reaches the hill's height. */
    level_sculpt(&world, 5.0f, 0.0f, 6.0f, 4.0f, LEVEL_BRUSH_RAISE, 1.0f);
    TB_TEST_REQUIRE(level_ray_terrain(
        &world, TB_LITERAL(tb_ray){{5.0f, 20.0f, 0.0f}, {0.0f, -1.0f, 0.0f}}, &hit));
    TB_TEST_EXPECT_FLOAT_NEAR(hit.y, level_height_at(&world, 5.0f, 0.0f), 1e-3f);
    TB_TEST_EXPECT(hit.y > 3.0f);
    TB_TEST_EXPECT(!level_ray_terrain(
        &world, TB_LITERAL(tb_ray){{0.0f, 5.0f, 0.0f}, {0.0f, 1.0f, 0.0f}}, &hit));
    TB_TEST_EXPECT(!level_ray_terrain(
        &world, TB_LITERAL(tb_ray){{LEVEL_SIZE, 5.0f, 0.0f}, {0.0f, -1.0f, 0.0f}}, &hit));
    level_world_free(&world);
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
    level_world_free(&world);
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
    level_world_free(&world);
}

/* Actors are added, named, found, moved onto the terrain, and removed; a
 * level has one player and one finish. */
TB_TEST(level_world, actors_are_placed_on_the_terrain)
{
    static level_world world;

    open_flat(&world);
    const uint64_t version = world.actors_version;
    const level_actor *const added = level_add_actor(&world, LEVEL_ENEMY, 1.0f, 2.0f);
    TB_TEST_REQUIRE(added != NULL);
    const uint32_t first_id = added->id;
    level_actor *const second = level_add_actor(&world, LEVEL_ENEMY, 3.0f, 4.0f);
    TB_TEST_REQUIRE(second != NULL);
    /* A pointer is good until the next actor is added: found again. */
    level_actor *const first = level_find_actor(&world, first_id);
    TB_TEST_REQUIRE(first != NULL);
    TB_TEST_EXPECT(world.actors_version > version);
    TB_TEST_EXPECT_STRING(first->name, ==, "Enemy 1");
    TB_TEST_EXPECT_STRING(second->name, ==, "Enemy 2");
    TB_TEST_EXPECT(first->id != second->id);
    TB_TEST_EXPECT(level_find_actor(&world, second->id) == second);
    TB_TEST_EXPECT(level_find_actor(&world, 0) == NULL);

    /* An enemy begins with what its kind has. */
    TB_TEST_EXPECT_FLOAT(first->speed, >, 0.0f);
    TB_TEST_EXPECT_FLOAT(first->sight, >, 0.0f);
    TB_TEST_EXPECT_INT(first->mood, ==, LEVEL_MOOD_CHASES);
    TB_TEST_EXPECT_UINT(first->parent, ==, 0);

    /* A second player is the first, moved. */
    const level_actor *const player = level_add_actor(&world, LEVEL_PLAYER, 0.0f, 0.0f);
    const level_actor *const again = level_add_actor(&world, LEVEL_PLAYER, 5.0f, 6.0f);
    TB_TEST_EXPECT(again == player);
    TB_TEST_EXPECT_UINT(level_count_of(&world, LEVEL_PLAYER), ==, 1);
    TB_TEST_EXPECT_FLOAT(player->x, ==, 5.0f);
    TB_TEST_EXPECT_STRING(player->name, ==, "Player");

    /* Off the terrain is its edge, less a margin. */
    level_actor *const moved = level_find_actor(&world, first_id);
    level_actor *const sized = level_find_actor(&world, first_id + 1u);
    TB_TEST_REQUIRE(moved != NULL && sized != NULL);
    level_move_actor(&world, moved, 1000.0f, -1000.0f);
    TB_TEST_EXPECT(moved->x < LEVEL_SIZE * 0.5f);
    TB_TEST_EXPECT(moved->z > -LEVEL_SIZE * 0.5f);
    TB_TEST_EXPECT(level_on_terrain(moved->x, moved->z));

    /* Its middle is its radius above the ground under it. */
    level_sculpt(&world, 3.0f, 4.0f, 3.0f, 2.0f, LEVEL_BRUSH_RAISE, 1.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(level_actor_center(&world, sized).y,
                              level_height_at(&world, 3.0f, 4.0f) + level_actor_radius(sized),
                              1e-5f);
    /* And as far above that as it is lifted. */
    sized->lift = 1.5f;
    TB_TEST_EXPECT_FLOAT_NEAR(
        level_actor_center(&world, sized).y,
        level_height_at(&world, 3.0f, 4.0f) + level_actor_radius(sized) + 1.5f, 1e-5f);
    sized->size = 2.0f;
    TB_TEST_EXPECT_FLOAT_NEAR(level_actor_radius(sized), 2.0f * level_actor_radius(moved), 1e-5f);

    const uint32_t gone = first_id;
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
    level_world_free(&world);
}

/* A ray picks the nearest actor it meets, and passes over hidden ones. */
TB_TEST(level_world, a_ray_picks_the_nearest_actor)
{
    static level_world world;

    open_flat(&world);
    (void)level_add_actor(&world, LEVEL_CRATE, 0.0f, 4.0f);
    (void)level_add_actor(&world, LEVEL_CRATE, 0.0f, 0.0f);
    level_actor *const near_one = &world.actors[0];
    const level_actor *const far_one = &world.actors[1];
    const tb_ray along = {{0.0f, level_actor_radius(near_one), 10.0f}, {0.0f, 0.0f, -1.0f}};
    const tb_ray away = {{0.0f, 20.0f, 10.0f}, {0.0f, 0.0f, -1.0f}};

    TB_TEST_REQUIRE(near_one != NULL && far_one != NULL);
    TB_TEST_EXPECT(level_pick_actor(&world, along) == near_one);
    near_one->hidden = true;
    TB_TEST_EXPECT(level_pick_actor(&world, along) == far_one);
    TB_TEST_EXPECT(level_pick_actor(&world, away) == NULL);
    /* One in a group that is hidden is passed over too, and a group is
     * nothing to pick. */
    near_one->hidden = false;
    const uint32_t near_id = near_one->id;
    const uint32_t far_id = far_one->id;
    const level_actor *const group = level_add_actor(&world, LEVEL_GROUP, 0.0f, 4.0f);
    TB_TEST_REQUIRE(group != NULL);
    const uint32_t group_id = group->id;
    TB_TEST_REQUIRE(level_reparent(&world, near_id, group_id, 0));
    TB_TEST_EXPECT(level_pick_actor(&world, along) == level_find_actor(&world, near_id));
    level_find_actor(&world, group_id)->hidden = true;
    TB_TEST_EXPECT(!level_actor_shown(&world, level_find_actor(&world, near_id)));
    TB_TEST_EXPECT(level_pick_actor(&world, along) == level_find_actor(&world, far_id));
    level_world_free(&world);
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
    (void)level_add_actor(&world, LEVEL_PLAYER, 0.0f, 0.0f);
    (void)level_add_actor(&world, LEVEL_PICKUP, 4.0f, 0.0f);
    (void)level_add_actor(&world, LEVEL_FINISH, 0.0f, -8.0f);
    (void)level_add_actor(&world, LEVEL_ENEMY, -6.0f, 0.0f);
    level_actor *const player = level_first_of(&world, LEVEL_PLAYER);
    level_actor *const pickup = level_first_of(&world, LEVEL_PICKUP);
    const level_actor *const finish = level_first_of(&world, LEVEL_FINISH);
    level_actor *const enemy = level_first_of(&world, LEVEL_ENEMY);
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
    TB_TEST_EXPECT_INT(world.score, ==, pickup->value);
    TB_TEST_EXPECT(pickup->taken);
    TB_TEST_EXPECT_UINT(level_play_step(&world, 0.0f, 0.0f, 0.01f), ==, LEVEL_PLAY_NOTHING);
    /* A pickup taken is no longer there to pick. */
    TB_TEST_EXPECT(level_pick_actor(&world, TB_LITERAL(tb_ray){{4.0f, 10.0f, 0.0f},
                                                               {0.0f, -1.0f, 0.0f}}) != pickup);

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

    /* One that guards walks home when the player is out of its sight, and
     * one that sleeps stays wherever it is. */
    enemy->mood = LEVEL_MOOD_GUARDS;
    (void)level_play_step(&world, 0.0f, 0.0f, 0.1f);
    TB_TEST_EXPECT(enemy->x > far_away);
    enemy->mood = LEVEL_MOOD_SLEEPS;
    level_move_actor(&world, player, enemy->x + 3.0f, 0.0f);
    const float asleep = enemy->x;
    (void)level_play_step(&world, 0.0f, 0.0f, 0.1f);
    TB_TEST_EXPECT_FLOAT(enemy->x, ==, asleep);
    /* A player moves at its own speed. */
    level_move_actor(&world, player, 0.0f, 5.0f);
    player->speed = 2.0f;
    (void)level_play_step(&world, 1.0f, 0.0f, 0.5f);
    TB_TEST_EXPECT_FLOAT_NEAR(player->x, 1.0f, 1e-4f);

    /* The finish ends it, as near as it reaches. */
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
    level_world_free(&world);
}

/* Actors are in a hierarchy: one is moved into another and among its
 * siblings, never into itself or what is in it; removing one removes what
 * is in it; and the children of each are listed in the level's order. */
TB_TEST(level_world, actors_are_in_a_hierarchy)
{
    static level_world world;
    size_t first[8] = {0};
    size_t next[8] = {0};
    uint32_t ids[8] = {0};

    level_world_init_empty(&world);
    const uint32_t group = level_add_actor(&world, LEVEL_GROUP, 0.0f, 0.0f)->id;
    const uint32_t a = level_add_actor(&world, LEVEL_CRATE, 1.0f, 0.0f)->id;
    const uint32_t b = level_add_actor(&world, LEVEL_CRATE, 2.0f, 0.0f)->id;
    const uint32_t c = level_add_actor(&world, LEVEL_CRATE, 3.0f, 0.0f)->id;
    const uint64_t version = world.actors_version;

    /* Into the group, each at the end. */
    TB_TEST_EXPECT(level_reparent(&world, a, group, SIZE_MAX));
    TB_TEST_EXPECT(level_reparent(&world, b, group, SIZE_MAX));
    TB_TEST_EXPECT(world.actors_version > version);
    TB_TEST_EXPECT_UINT(level_find_actor(&world, a)->parent, ==, group);
    TB_TEST_EXPECT(level_is_inside(&world, a, group));
    TB_TEST_EXPECT(level_is_inside(&world, group, group));
    TB_TEST_EXPECT(!level_is_inside(&world, group, a));
    TB_TEST_EXPECT(!level_is_inside(&world, c, group));
    /* The third goes before the first of them. */
    TB_TEST_EXPECT(level_reparent(&world, c, group, 0));
    level_children(&world, first, next);
    /* The top has the group alone; the group has c, a, b in that order. */
    const size_t top = first[world.actor_count];
    TB_TEST_REQUIRE(top != SIZE_MAX);
    TB_TEST_EXPECT_UINT(world.actors[top].id, ==, group);
    TB_TEST_EXPECT(next[top] == SIZE_MAX);
    size_t child = first[top];
    TB_TEST_REQUIRE(child != SIZE_MAX);
    TB_TEST_EXPECT_UINT(world.actors[child].id, ==, c);
    child = next[child];
    TB_TEST_REQUIRE(child != SIZE_MAX);
    TB_TEST_EXPECT_UINT(world.actors[child].id, ==, a);
    child = next[child];
    TB_TEST_REQUIRE(child != SIZE_MAX);
    TB_TEST_EXPECT_UINT(world.actors[child].id, ==, b);
    TB_TEST_EXPECT(next[child] == SIZE_MAX);
    /* Among its siblings: b before a. */
    TB_TEST_EXPECT(level_reparent(&world, b, group, 1));
    level_children(&world, first, next);
    child = next[first[level_index_of(&world, group)]];
    TB_TEST_EXPECT_UINT(world.actors[child].id, ==, b);
    /* Not into itself, into what is in it, or into what is not there. */
    TB_TEST_EXPECT(!level_reparent(&world, group, group, 0));
    TB_TEST_EXPECT(!level_reparent(&world, group, a, 0));
    TB_TEST_EXPECT(!level_reparent(&world, a, 999, 0));
    TB_TEST_EXPECT(!level_reparent(&world, 999, 0, 0));
    /* A place by its index puts an actor back exactly. */
    const size_t was = level_index_of(&world, a);
    TB_TEST_EXPECT(level_reparent(&world, a, 0, 0));
    TB_TEST_EXPECT_UINT(level_index_of(&world, a), ==, 0);
    TB_TEST_EXPECT(level_place_actor(&world, a, group, was));
    TB_TEST_EXPECT_UINT(level_index_of(&world, a), ==, was);
    TB_TEST_EXPECT_UINT(level_find_actor(&world, a)->parent, ==, group);
    /* The group and all in it. */
    TB_TEST_EXPECT_UINT(level_subtree(&world, group, ids, 8), ==, 4);
    TB_TEST_EXPECT_UINT(level_subtree(&world, a, ids, 8), ==, 1);
    TB_TEST_EXPECT_UINT(ids[0], ==, a);
    TB_TEST_EXPECT_UINT(level_subtree(&world, 999, ids, 8), ==, 0);
    /* A copy of the group is beside it, with copies of what is in it. */
    const level_actor *const copy = level_duplicate(&world, group);
    TB_TEST_REQUIRE(copy != NULL);
    TB_TEST_EXPECT_STRING(copy->name, ==, "Group 1 copy");
    TB_TEST_EXPECT_UINT(copy->parent, ==, 0);
    TB_TEST_EXPECT_UINT(world.actor_count, ==, 8);
    TB_TEST_EXPECT_UINT(level_subtree(&world, copy->id, ids, 8), ==, 4);
    /* A level has one player: it is not copied, nor a group that holds it. */
    const uint32_t player = level_add_actor(&world, LEVEL_PLAYER, 0.0f, 0.0f)->id;
    TB_TEST_EXPECT(level_duplicate(&world, player) == NULL);
    TB_TEST_EXPECT(level_reparent(&world, player, group, 0));
    TB_TEST_EXPECT(level_duplicate(&world, group) == NULL);
    /* Removing the group removes all in it, and nothing else. */
    TB_TEST_EXPECT(level_remove_actor(&world, group));
    TB_TEST_EXPECT_UINT(world.actor_count, ==, 4);
    TB_TEST_EXPECT(level_find_actor(&world, a) == NULL);
    TB_TEST_EXPECT(level_find_actor(&world, player) == NULL);
    for (size_t index = 0; index < world.actor_count; index++)
    {
        TB_TEST_EXPECT_UINT(level_index_of(&world, world.actors[index].id), ==, index);
    }
    /* An actor is renamed, its name cut to what a name holds. */
    level_actor *const left = &world.actors[0];
    level_rename_actor(&world, left, "A name that is far longer than a name may be", 44);
    TB_TEST_EXPECT_UINT(tb_str_length(left->name), ==, LEVEL_NAME_CAPACITY - 1u);
    level_world_free(&world);
}

/* An actor's keys put it somewhere at every time: at a key at its time,
 * between two keys between their places, and at the nearest before the
 * first and after the last. */
TB_TEST(level_world, keys_move_an_actor_over_time)
{
    static level_world world;
    float x = 0.0f;
    float z = 0.0f;
    size_t first = 0;

    level_world_init_empty(&world);
    const uint32_t crate = level_add_actor(&world, LEVEL_CRATE, 5.0f, 5.0f)->id;
    const uint32_t other = level_add_actor(&world, LEVEL_CRATE, -5.0f, -5.0f)->id;

    TB_TEST_EXPECT(!level_sample(&world, crate, 1.0f, &x, &z));
    /* Put out of order, and kept in the order of their times. */
    const uint32_t late = level_put_key(
        &world, TB_TEMPORARY(level_key, .actor = crate, .time = 2.0f, .x = 4.0f, .z = 0.0f));
    const uint32_t early = level_put_key(
        &world, TB_TEMPORARY(level_key, .actor = crate, .time = 1.0f, .x = 0.0f, .z = 2.0f));
    TB_TEST_REQUIRE(late != 0 && early != 0 && late != early);
    TB_TEST_EXPECT_UINT(level_put_key(&world, TB_TEMPORARY(level_key, .actor = 999)), ==, 0);
    TB_TEST_EXPECT_UINT(level_keys_of(&world, crate, &first), ==, 2);
    TB_TEST_EXPECT_UINT(world.keys[first].id, ==, early);
    TB_TEST_EXPECT_UINT(level_keys_of(&world, other, &first), ==, 0);
    TB_TEST_REQUIRE(level_sample(&world, crate, 1.5f, &x, &z));
    TB_TEST_EXPECT_FLOAT_NEAR(x, 2.0f, 1e-5f);
    TB_TEST_EXPECT_FLOAT_NEAR(z, 1.0f, 1e-5f);
    TB_TEST_REQUIRE(level_sample(&world, crate, 0.0f, &x, &z));
    TB_TEST_EXPECT_FLOAT(x, ==, 0.0f);
    TB_TEST_REQUIRE(level_sample(&world, crate, 9.0f, &x, &z));
    TB_TEST_EXPECT_FLOAT(x, ==, 4.0f);
    TB_TEST_EXPECT(level_key_at(&world, crate, 1.0f) == level_find_key(&world, early));
    TB_TEST_EXPECT(level_key_at(&world, crate, 1.2f) == NULL);
    /* Showing a time moves the actors that have keys, and no other. */
    level_set_time(&world, 1.75f);
    TB_TEST_EXPECT_FLOAT_NEAR(level_find_actor(&world, crate)->x, 3.0f, 1e-5f);
    TB_TEST_EXPECT_FLOAT(level_find_actor(&world, other)->x, ==, -5.0f);
    /* A key put again with its id is the same key, changed: here, later
     * than the other, so it comes after it. */
    const uint64_t version = world.keys_version;
    TB_TEST_EXPECT_UINT(level_put_key(&world, TB_TEMPORARY(level_key, .id = early, .actor = crate,
                                                           .time = 3.0f, .x = 8.0f, .z = 0.0f)),
                        ==, early);
    TB_TEST_EXPECT(world.keys_version > version);
    TB_TEST_EXPECT_UINT(level_keys_of(&world, crate, &first), ==, 2);
    TB_TEST_EXPECT_UINT(world.keys[first].id, ==, late);
    /* A key past the animation's end makes it longer. */
    TB_TEST_EXPECT_FLOAT(world.length, >=, 3.0f);
    (void)level_put_key(&world, TB_TEMPORARY(level_key, .actor = crate, .time = 30.0f));
    TB_TEST_EXPECT_FLOAT(world.length, ==, 30.0f);
    /* A copy of an actor has copies of its keys. */
    const level_actor *const copy = level_duplicate(&world, crate);
    TB_TEST_REQUIRE(copy != NULL);
    TB_TEST_EXPECT_UINT(level_keys_of(&world, copy->id, &first), ==, 3);
    TB_TEST_EXPECT_UINT(world.key_count, ==, 6);
    /* A key is removed; and an actor's keys go with it. */
    TB_TEST_EXPECT(level_remove_key(&world, late));
    TB_TEST_EXPECT(!level_remove_key(&world, late));
    TB_TEST_EXPECT(level_remove_actor(&world, crate));
    TB_TEST_EXPECT_UINT(world.key_count, ==, 3);
    TB_TEST_EXPECT(level_find_key(&world, early) == NULL);
    level_world_free(&world);
}

/* A generated level has as many actors as asked for, in groups, each
 * found by its id: what a long hierarchy is tested with. */
TB_TEST(level_world, a_generated_level_has_ten_thousand_actors_in_groups)
{
    static level_world world;

    level_world_init(&world);
    level_generate(&world, 10000, 25);
    TB_TEST_EXPECT_UINT(level_count_of(&world, LEVEL_GROUP), ==, 400 + 16);
    TB_TEST_EXPECT_UINT(world.actor_count, ==, 10000 + 400 + 16);
    TB_TEST_EXPECT_UINT(level_count_of(&world, LEVEL_PLAYER), ==, 0);
    size_t *const first = (size_t *)tb_calloc(world.actor_count + 1u, sizeof(*first));
    size_t *const next = (size_t *)tb_calloc(world.actor_count, sizeof(*next));
    size_t regions = 0;
    level_children(&world, first, next);
    for (size_t at = first[world.actor_count]; at != SIZE_MAX; at = next[at])
    {
        TB_TEST_EXPECT_UINT(world.actors[at].kind, ==, LEVEL_GROUP);
        regions++;
    }
    TB_TEST_EXPECT_UINT(regions, ==, 16);
    /* The first region has 25 groups, and the first of those 25 actors. */
    size_t groups = 0;
    size_t leaves = 0;
    const size_t region = first[world.actor_count];
    for (size_t at = first[region]; at != SIZE_MAX; at = next[at])
    {
        groups++;
    }
    for (size_t at = first[first[region]]; at != SIZE_MAX; at = next[at])
    {
        leaves++;
    }
    TB_TEST_EXPECT_UINT(groups, ==, 25);
    TB_TEST_EXPECT_UINT(leaves, ==, 25);
    for (size_t index = 0; index < world.actor_count; index += 997)
    {
        TB_TEST_EXPECT(level_find_actor(&world, world.actors[index].id) == &world.actors[index]);
    }
    tb_free(first);
    tb_free(next);
    level_world_free(&world);
}
