/* The grid that says which lights may reach a pixel. What must hold is that a
 * light which reaches a pixel is in the masks of the pixel's column, row and slice,
 * or it would go dark there; and what makes it worth having is that most lights
 * that do not reach a pixel are missing from one of them. */
#include "render/light_grid.h"

#include "badger/memory.h"

#include "badger/test.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define LIGHTS 100u
#define POINTS 4000

typedef struct grid
{
    tb_light_view view;
    tb_packed_light lights[LIGHTS];
    size_t count;
    uint32_t *masks;
    tb_light_slicing slicing;
} grid;

static float between(float low, float high)
{
    return low + (high - low) * (float)tb_test_random_below(1u << 20) / (float)(1u << 20);
}

static tb_vec3 place(float reach)
{
    return TB_LITERAL(tb_vec3){between(-reach, reach), between(-reach, reach),
                               between(-reach, reach)};
}

static tb_light_view view_of(tb_camera camera)
{
    return TB_LITERAL(tb_light_view){
        .clip =
            tb_mat4_mul(tb_camera_projection_of(&camera, 16.0f / 9.0f), tb_camera_view(&camera)),
        .position = camera.position,
        .orientation = camera.orientation,
        .perspective = camera.projection == TB_CAMERA_PERSPECTIVE};
}

static void make(grid *made)
{
    made->masks = (uint32_t *)tb_calloc(TB_LIGHT_MASKS * tb_light_grid_words(made->count),
                                        sizeof(*made->masks));
    tb_light_grid_make(&made->view, made->lights, made->count, made->masks, &made->slicing);
}

/* Whether a light is in the masks of a point, found as Lighting.hlsli finds them;
 * `seen` is false for a point out of view. */
static bool has(const grid *made, size_t light, tb_vec3 point, bool *seen)
{
    const size_t words = tb_light_grid_words(made->count);
    const tb_vec3 forward = tb_quat_rotate(made->view.orientation, TB_LITERAL(tb_vec3){0, 0, -1});
    const tb_vec4 clip =
        tb_mat4_transform(made->view.clip, TB_LITERAL(tb_vec4){point.x, point.y, point.z, 1.0f});
    const float depth = tb_vec3_dot(tb_vec3_sub(point, made->view.position), forward);
    const float across = clip.x / clip.w * 0.5f + 0.5f;
    const float down = 0.5f - clip.y / clip.w * 0.5f;
    const uint32_t bit = 1u << (light % 32u);
    size_t cells[3] = {0};
    bool there = true;

    *seen = clip.w > 0.0f && across >= 0.0f && across < 1.0f && down >= 0.0f && down < 1.0f &&
            clip.z >= 0.0f && clip.z <= clip.w;
    if (!*seen)
    {
        return false;
    }
    cells[0] = (size_t)(across * (float)TB_LIGHT_COLUMNS);
    cells[1] = TB_LIGHT_FIRST_ROW + (size_t)(down * (float)TB_LIGHT_ROWS);
    cells[2] = TB_LIGHT_FIRST_SLICE +
               (size_t)fminf(fmaxf(log2f(fmaxf(depth + made->slicing.shift, made->slicing.least)) *
                                           made->slicing.scale +
                                       made->slicing.bias,
                                   0.0f),
                             (float)(TB_LIGHT_SLICES - 1u));
    for (size_t cell = 0; cell < TB_TEST_COUNT_OF(cells); cell++)
    {
        there = there && (made->masks[cells[cell] * words + light / 32u] & bit) != 0;
    }
    return there;
}

static bool reaches(const tb_light *light, tb_vec3 point)
{
    const tb_vec3 way = tb_vec3_sub(point, light->position);
    const float distance = tb_vec3_length(way);

    if (distance >= light->range)
    {
        return false;
    }
    return light->kind == TB_LIGHT_POINT || tb_vec3_dot(way, tb_vec3_normalize(light->direction)) >
                                                distance * cosf(light->outer_angle);
}

static tb_light any_light(size_t index)
{
    tb_light light = TB_LIGHT_INIT;

    light.kind = index % 2u == 0u ? TB_LIGHT_POINT : TB_LIGHT_SPOT;
    light.position = place(12.0f);
    light.range = between(0.5f, 7.0f);
    light.direction = tb_vec3_add(place(1.0f), TB_LITERAL(tb_vec3){0.0f, 0.001f, 0.0f});
    light.outer_angle = between(0.1f, 1.5f);
    light.inner_angle = light.outer_angle * 0.5f;
    return light;
}

/* Look about from a place among lights, with a camera, and see that every point
 * a light reaches has it; the share of the others that have it is `spare`. */
static void check_views(bool perspective, double *spare)
{
    size_t reached = 0;
    size_t others = 0;
    size_t kept = 0;

    for (int turn = 0; turn < 12; turn++)
    {
        tb_light lights[LIGHTS] = TB_ZERO;
        grid made = {.count = LIGHTS};
        tb_camera camera = perspective ? tb_camera_perspective(between(0.4f, 1.9f))
                                       : tb_camera_orthographic(between(4.0f, 20.0f));
        (void)tb_camera_look_at(&camera, place(10.0f), place(6.0f));
        made.view = view_of(camera);
        for (size_t index = 0; index < LIGHTS; index++)
        {
            lights[index] = any_light(index);
            made.lights[index] = tb_light_pack(&lights[index]);
        }
        make(&made);
        for (int point = 0; point < POINTS; point++)
        {
            const tb_vec3 at = place(14.0f);
            for (size_t index = 0; index < LIGHTS; index++)
            {
                bool seen = false;
                const bool there = has(&made, index, at, &seen);
                const bool lit = seen && reaches(&lights[index], at);
                reached += lit;
                others += seen && !lit;
                kept += seen && !lit && there;
                if (lit && !there)
                {
                    TB_TEST_FAIL("turn %d: light %u is missing where it shines", turn,
                                 (unsigned)index);
                }
            }
        }
        tb_free(made.masks);
    }
    TB_TEST_EXPECT(reached > 1000);
    *spare = (double)kept / (double)others;
}

TB_TEST(render_light_grid, a_light_is_wherever_it_shines_in_perspective)
{
    double spare = 1.0;

    check_views(true, &spare);
    TB_TEST_EXPECT(spare < 0.15);
}

TB_TEST(render_light_grid, a_light_is_wherever_it_shines_in_an_orthographic_view)
{
    double spare = 1.0;

    check_views(false, &spare);
    TB_TEST_EXPECT(spare < 0.15);
}

/* A directional light has no range, and is at every pixel; and a grid of it
 * alone has no slices to tell apart. */
TB_TEST(render_light_grid, a_directional_light_is_everywhere)
{
    tb_light sun = TB_LIGHT_INIT;
    grid made = {.count = 1};

    sun.kind = TB_LIGHT_DIRECTIONAL;
    made.view = view_of(tb_camera_perspective(1.0f));
    made.lights[0] = tb_light_pack(&sun);
    make(&made);
    for (size_t cell = 0; cell < TB_LIGHT_MASKS; cell++)
    {
        TB_TEST_EXPECT_UINT(made.masks[cell], ==, 1u);
    }
    TB_TEST_EXPECT_FLOAT(made.slicing.scale, ==, 0.0f);
    tb_free(made.masks);
}

/* What is behind the eye lights nothing seen, and is in no mask; past the first
 * 32 lights, a mask has another word. */
TB_TEST(render_light_grid, a_light_behind_the_eye_is_nowhere)
{
    grid made = {.count = 33};
    tb_light light = TB_LIGHT_INIT;

    made.view = view_of(tb_camera_perspective(1.0f));
    light.range = 2.0f;
    for (size_t index = 0; index < made.count; index++)
    {
        light.position = TB_LITERAL(tb_vec3){0.0f, 0.0f, index == 32u ? -5.0f : 5.0f};
        made.lights[index] = tb_light_pack(&light);
    }
    TB_TEST_REQUIRE_UINT(tb_light_grid_words(made.count), ==, 2u);
    make(&made);
    uint32_t last = 0;
    for (size_t cell = 0; cell < TB_LIGHT_MASKS; cell++)
    {
        TB_TEST_EXPECT_UINT(made.masks[cell * 2u], ==, 0u);
        last |= made.masks[cell * 2u + 1u];
    }
    TB_TEST_EXPECT_UINT(last, ==, 1u);
    tb_free(made.masks);
}
