/* Decals as numbers: where one that lies on a surface is, and marks that are kept, fade, go
 * and make room for others. */
#include "badger/decals.h"

#include "badger/test.h"

#include <math.h>

#define NEAR 1e-5

/* Marks never look into their material, so that any address stands for one. */
static const int some_material = 0;

static tb_decal mark_at(float x)
{
    tb_decal decal = TB_DECAL_INIT;

    decal.material = (const tb_material *)(const void *)&some_material;
    decal.transform = tb_mat4_translation(TB_LITERAL(tb_vec3){x, 0, 0});
    return decal;
}

static void expect_way(tb_vec4 found, float x, float y, float z)
{
    TB_TEST_EXPECT_FLOAT_NEAR(found.x, x, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(found.y, y, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(found.z, z, NEAR);
}

/* Its Z goes out of the surface; its top is up on a wall, and away from +Z on a floor. */
TB_TEST(decals, one_lies_on_its_surface_with_its_top_up)
{
    static const struct
    {
        tb_vec3 normal;
        float turn;
        tb_vec3 right;
        tb_vec3 up;
    } cases[] = {{{0, 0, 1}, 0.0f, {1, 0, 0}, {0, 1, 0}},
                 {{0, 0, -1}, 0.0f, {-1, 0, 0}, {0, 1, 0}},
                 {{1, 0, 0}, 0.0f, {0, 0, -1}, {0, 1, 0}},
                 {{0, 1, 0}, 0.0f, {1, 0, 0}, {0, 0, -1}},
                 {{0, -1, 0}, 0.0f, {-1, 0, 0}, {0, 0, -1}},
                 {{0, 0, 1}, TB_PI * 0.5f, {0, 1, 0}, {-1, 0, 0}}};
    const tb_vec3 size = {2.0f, 3.0f, 0.5f};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(cases); index++)
    {
        const tb_vec3 right = cases[index].right;
        const tb_vec3 up = cases[index].up;
        const tb_vec3 normal = cases[index].normal;
        const tb_mat4 on =
            tb_decal_on(TB_LITERAL(tb_vec3){4, 5, 6}, normal, cases[index].turn, size);

        TB_TEST_CONTEXT("case %d", (int)index);
        expect_way(on.columns[0], right.x * 2.0f, right.y * 2.0f, right.z * 2.0f);
        expect_way(on.columns[1], up.x * 3.0f, up.y * 3.0f, up.z * 3.0f);
        expect_way(on.columns[2], normal.x * 0.5f, normal.y * 0.5f, normal.z * 0.5f);
        expect_way(on.columns[3], 4.0f, 5.0f, 6.0f);
        TB_TEST_EXPECT_FLOAT(on.columns[3].w, ==, 1.0f);
    }
}

/* One more than there is room for takes the oldest's place, again and again. */
TB_TEST(decals, the_oldest_makes_room)
{
    tb_decals *const decals = tb_decals_create(3, NULL);

    TB_TEST_EXPECT_UINT(tb_decals_count(decals), ==, 0);
    for (int added = 0; added < 8; added++)
    {
        const tb_decal decal = mark_at((float)added);
        const size_t wanted = added < 3 ? (size_t)added + 1u : 3u;

        tb_decals_add(decals, &decal, 0.0f);
        TB_TEST_CONTEXT("%d added", added + 1);
        TB_TEST_REQUIRE_UINT(tb_decals_count(decals), ==, wanted);
        for (size_t index = 0; index < wanted; index++)
        {
            const float x = tb_decals_at(decals, index).transform.columns[3].x;
            TB_TEST_EXPECT_FLOAT(x, ==, (float)(added + 1 - (int)wanted + (int)index));
        }
    }
    tb_decals_clear(decals);
    TB_TEST_EXPECT_UINT(tb_decals_count(decals), ==, 0);
    tb_decals_destroy(decals);
    tb_decals_destroy(NULL);
}

/* A mark is whole for three quarters of its time, fades, and goes; one with no time stays;
 * and those that are left keep their order, though the ring has gone round. */
TB_TEST(decals, a_mark_fades_and_goes)
{
    tb_decals *const decals = tb_decals_create(3, NULL);
    tb_decal decal = mark_at(0.0f);

    tb_decals_add(decals, &decal, 0.0f);
    tb_decals_add(decals, &decal, 0.0f);
    decal = mark_at(1.0f);
    tb_decals_add(decals, &decal, 0.0f);
    decal = mark_at(2.0f);
    decal.opacity = 0.5f;
    tb_decals_add(decals, &decal, 8.0f);
    decal = mark_at(3.0f);
    tb_decals_add(decals, &decal, 0.0f);

    tb_decals_update(decals, 6.0f);
    TB_TEST_REQUIRE_UINT(tb_decals_count(decals), ==, 3);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_decals_at(decals, 1).opacity, 0.5, NEAR);
    tb_decals_update(decals, 1.0f);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_decals_at(decals, 1).opacity, 0.25, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_decals_at(decals, 0).opacity, 1.0, NEAR);
    tb_decals_update(decals, 1.0f);
    TB_TEST_REQUIRE_UINT(tb_decals_count(decals), ==, 2);
    TB_TEST_EXPECT_FLOAT(tb_decals_at(decals, 0).transform.columns[3].x, ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(tb_decals_at(decals, 1).transform.columns[3].x, ==, 3.0f);
    tb_decals_destroy(decals);
}
