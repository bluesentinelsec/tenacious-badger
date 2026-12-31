/* An effect of particles as numbers: how many are born and when, where they set out for, how
 * they move, change and die, and that the same seed and updates give the same. */
#include "badger/particles.h"

#include "badger/test.h"

#include <math.h>
#include <string.h>

#define NEAR 1e-3f

/* Steady particles of a second's life, that go straight up at a meter a second. */
static const tb_particle_effect steady = {.rate = 10.0f,
                                          .most = 64u,
                                          .life_least = 1.0f,
                                          .life_most = 1.0f,
                                          .speed_least = 1.0f,
                                          .speed_most = 1.0f,
                                          .size_least = 0.5f,
                                          .size_most = 0.5f,
                                          .grows = 3.0f,
                                          .colors = {{1, 0, 0, 0}, {0, 1, 0, 1}, {0, 0, 1, 0}},
                                          .look = {.columns = 2u, .rows = 2u}};

static size_t alive_in(const tb_particles *particles)
{
    size_t count = 0;

    (void)tb_particles_alive(particles, &count);
    return count;
}

TB_TEST(particles, the_rate_gives_as_many_however_time_is_cut)
{
    static const int steps[] = {1, 3, 50};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(steps); index++)
    {
        tb_particles *const particles = tb_particles_create(&steady, NULL);

        TB_TEST_CONTEXT("%d steps", steps[index]);
        TB_TEST_EXPECT_UINT(alive_in(particles), ==, 0u);
        for (int step = 0; step < steps[index]; step++)
        {
            tb_particles_update(particles, 0.75f / (float)steps[index]);
        }
        TB_TEST_EXPECT_UINT(alive_in(particles), ==, 7u);
        tb_particles_destroy(particles);
    }
}

TB_TEST(particles, each_sets_out_at_its_own_moment)
{
    tb_particles *const particles = tb_particles_create(&steady, NULL);
    const tb_particle *alive = NULL;
    size_t count = 0;

    tb_particles_update(particles, 0.45f);
    alive = tb_particles_alive(particles, &count);
    TB_TEST_REQUIRE_UINT(count, ==, 4u);
    for (size_t index = 0; index < count; index++)
    {
        TB_TEST_EXPECT_FLOAT_NEAR(alive[index].position.y, 0.35f - 0.1f * (float)index, NEAR);
    }
    tb_particles_destroy(particles);
}

TB_TEST(particles, they_change_through_their_lives_and_die)
{
    tb_particle_effect effect = steady;
    tb_particles *particles = NULL;
    const tb_particle *one = NULL;
    size_t count = 0;

    effect.plays = true;
    particles = tb_particles_create(&effect, NULL);
    tb_particles_set_emitting(particles, false);
    TB_TEST_EXPECT_UINT(tb_particles_burst(particles, 1), ==, 1u);
    tb_particles_update(particles, 0.25f);
    one = tb_particles_alive(particles, &count);
    TB_TEST_REQUIRE_UINT(count, ==, 1u);
    TB_TEST_EXPECT_FLOAT_NEAR(one->color.x, 0.5f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(one->color.w, 0.5f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(one->size, 0.75f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(one->frame, 0.75f, NEAR);
    tb_particles_update(particles, 0.5f);
    TB_TEST_EXPECT_FLOAT_NEAR(one->color.z, 0.5f, NEAR);
    tb_particles_update(particles, 0.3f);
    TB_TEST_EXPECT_UINT(alive_in(particles), ==, 0u);
    tb_particles_destroy(particles);
}

TB_TEST(particles, no_more_live_than_there_is_room_for)
{
    tb_particle_effect effect = steady;
    tb_particles *particles = NULL;

    effect.most = 5;
    particles = tb_particles_create(&effect, NULL);
    TB_TEST_EXPECT_UINT(tb_particles_burst(particles, 3), ==, 3u);
    TB_TEST_EXPECT_UINT(tb_particles_burst(particles, 3), ==, 2u);
    tb_particles_update(particles, 0.9f);
    TB_TEST_EXPECT_UINT(alive_in(particles), ==, 5u);
    tb_particles_destroy(particles);
}

TB_TEST(particles, they_set_out_within_the_spread_of_where_it_faces)
{
    tb_particle_effect effect = steady;
    tb_particles *particles = NULL;
    const tb_particle *alive = NULL;
    size_t count = 0;

    effect.most = 200;
    effect.spread = 0.5f;
    effect.box = TB_LITERAL(tb_vec3){0.0f, 2.0f, 0.0f};
    particles = tb_particles_create(&effect, NULL);
    /* Its up is the world's +X. */
    tb_particles_place(particles, TB_LITERAL(tb_vec3){10, 0, 0},
                       tb_quat_from_axis_angle(TB_LITERAL(tb_vec3){0, 0, 1}, -TB_PI * 0.5f));
    TB_TEST_EXPECT_UINT(tb_particles_burst(particles, 200), ==, 200u);
    alive = tb_particles_alive(particles, &count);
    for (size_t index = 0; index < count; index++)
    {
        TB_TEST_EXPECT_FLOAT(alive[index].velocity.x, >=, cosf(0.5f) - NEAR);
        TB_TEST_EXPECT_FLOAT(fabsf(alive[index].position.x - 10.0f), <=, 2.0f + NEAR);
        TB_TEST_EXPECT_FLOAT_NEAR(alive[index].position.y, 0.0f, NEAR);
    }
    tb_particles_destroy(particles);
}

TB_TEST(particles, what_moves_leaves_a_trail)
{
    tb_particle_effect effect = steady;
    tb_particles *particles = NULL;
    const tb_particle *alive = NULL;
    size_t count = 0;

    effect.speed_least = 0.0f;
    effect.speed_most = 0.0f;
    particles = tb_particles_create(&effect, NULL);
    tb_particles_place(particles, TB_LITERAL(tb_vec3){5, 0, 0}, tb_quat_identity());
    tb_particles_place(particles, TB_LITERAL(tb_vec3){10, 0, 0}, tb_quat_identity());
    tb_particles_update(particles, 0.5f);
    alive = tb_particles_alive(particles, &count);
    TB_TEST_REQUIRE_UINT(count, ==, 5u);
    for (size_t index = 0; index < count; index++)
    {
        TB_TEST_EXPECT_FLOAT_NEAR(alive[index].position.x, 6.0f + (float)index, 0.01f);
    }
    tb_particles_destroy(particles);
}

TB_TEST(particles, they_fall_as_far_as_a_steady_pull_takes_them)
{
    tb_particle_effect effect = steady;
    tb_particles *particles = NULL;
    const tb_particle *one = NULL;
    size_t count = 0;

    effect.rate = 0.0f;
    effect.pull = TB_LITERAL(tb_vec3){0, -10.0f, 0};
    particles = tb_particles_create(&effect, NULL);
    (void)tb_particles_burst(particles, 1);
    for (int step = 0; step < 8; step++)
    {
        tb_particles_update(particles, 0.0625f);
    }
    one = tb_particles_alive(particles, &count);
    TB_TEST_REQUIRE_UINT(count, ==, 1u);
    TB_TEST_EXPECT_FLOAT_NEAR(one->position.y, 0.5f - 5.0f * 0.25f, NEAR);
    tb_particles_destroy(particles);
}

TB_TEST(particles, drag_gives_them_the_airs_velocity)
{
    tb_particle_effect effect = steady;
    tb_particles *particles = NULL;
    const tb_particle *one = NULL;
    size_t count = 0;

    effect.rate = 0.0f;
    effect.wind = TB_LITERAL(tb_vec3){3, 0, 0};
    effect.drag = 20.0f;
    particles = tb_particles_create(&effect, NULL);
    (void)tb_particles_burst(particles, 1);
    tb_particles_update(particles, 0.9f);
    one = tb_particles_alive(particles, &count);
    TB_TEST_REQUIRE_UINT(count, ==, 1u);
    TB_TEST_EXPECT_FLOAT_NEAR(one->velocity.x, 3.0f, 0.01f);
    TB_TEST_EXPECT_FLOAT_NEAR(one->velocity.y, 0.0f, 0.01f);
    tb_particles_destroy(particles);
}

TB_TEST(particles, one_seed_is_one_effect)
{
    const tb_particle_effect ready[] = {TB_PARTICLE_SMOKE_INIT, TB_PARTICLE_FIRE_INIT,
                                        TB_PARTICLE_SPARKS_INIT, TB_PARTICLE_DUST_INIT};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(ready); index++)
    {
        tb_particle_effect other = ready[index];
        tb_particles *made[3] = {0};
        const tb_particle *alive[3] = {0};
        size_t count[3] = {0};

        TB_TEST_CONTEXT("effect %d", (int)index);
        other.seed = 7;
        for (int which = 0; which < 3; which++)
        {
            made[which] = tb_particles_create(which == 2 ? &other : &ready[index], NULL);
            for (int step = 0; step < 60; step++)
            {
                tb_particles_update(made[which], 1.0f / 60.0f);
            }
            alive[which] = tb_particles_alive(made[which], &count[which]);
        }
        TB_TEST_EXPECT_UINT(count[0], >, 0u);
        TB_TEST_EXPECT_UINT(count[0], <=, ready[index].most);
        TB_TEST_REQUIRE_UINT(count[0], ==, count[1]);
        TB_TEST_EXPECT(memcmp(alive[0], alive[1], count[0] * sizeof(*alive[0])) == 0);
        TB_TEST_EXPECT(memcmp(alive[0], alive[2], sizeof(*alive[0])) != 0);
        for (int which = 0; which < 3; which++)
        {
            tb_particles_destroy(made[which]);
        }
    }
    tb_particles_destroy(NULL);
}
