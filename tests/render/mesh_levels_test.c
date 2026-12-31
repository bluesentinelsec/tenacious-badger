/* Meshes made simpler, and the level of detail that each draw is drawn in, with no GPU: on
 * plain triangles, and on the null backend by what the renderer chose. */
#include "badger/base64.h"
#include "badger/geometry.h"
#include "badger/material.h"
#include "badger/memory.h"
#include "badger/mesh_levels.h"
#include "badger/render_model.h"
#include "badger/renderer.h"
#include "badger/window.h"
#include "render/renderer_internal.h"

#include "badger/test.h"

#include <math.h>
#include <string.h>

typedef struct triangles
{
    tb_mesh_vertex *vertices;
    size_t vertex_count;
    uint32_t *indices;
    size_t index_count;
} triangles;

static triangles make_shape(tb_mesh_shape shape, uint32_t detail)
{
    triangles made = {0};

    tb_mesh_generate(shape, detail, &made.vertices, &made.vertex_count, &made.indices,
                     &made.index_count);
    return made;
}

/* A square of `side` by `side` cells in XZ, a meter a cell, as high as `height` says; with
 * a seam in its texture coordinates down the middle, where `split`. */
static triangles make_field(uint32_t side, float (*height)(float x, float z), bool split)
{
    const uint32_t across = side + 1u + (split ? 1u : 0u);
    triangles made = {.vertex_count = (size_t)across * (side + 1u),
                      .index_count = (size_t)side * side * 6u};
    size_t used = 0;

    made.vertices = (tb_mesh_vertex *)tb_calloc(made.vertex_count, sizeof(*made.vertices));
    made.indices = (uint32_t *)tb_calloc(made.index_count, sizeof(*made.indices));
    for (uint32_t row = 0; row <= side; row++)
    {
        for (uint32_t column = 0; column < across; column++)
        {
            const bool right = split && column > side / 2u;
            const float x = (float)(right ? column - 1u : column);
            const float z = (float)row;
            made.vertices[row * across + column] = TB_LITERAL(tb_mesh_vertex){
                .position = {x, height == NULL ? 0.0f : height(x, z), z},
                .normal = {0, 1, 0},
                .uv = {x / (float)side + (right ? 5.0f : 0.0f), z / (float)side}};
        }
    }
    for (uint32_t row = 0; row < side; row++)
    {
        for (uint32_t cell = 0; cell < side; cell++)
        {
            const uint32_t column = split && cell >= side / 2u ? cell + 1u : cell;
            const uint32_t corner = row * across + column;
            const uint32_t two[6] = {corner,      corner + across, corner + 1u,
                                     corner + 1u, corner + across, corner + across + 1u};
            memcpy(&made.indices[used], two, sizeof(two));
            used += 6u;
        }
    }
    return made;
}

static void free_triangles(triangles *made)
{
    tb_free(made->vertices);
    tb_free(made->indices);
    *made = TB_LITERAL(triangles){0};
}

static tb_vec3 between(tb_vec3 a, tb_vec3 b, tb_vec3 c, float of_b, float of_c)
{
    return tb_vec3_add(a, tb_vec3_add(tb_vec3_scale(tb_vec3_sub(b, a), of_b),
                                      tb_vec3_scale(tb_vec3_sub(c, a), of_c)));
}

/* How far a point is from a triangle: from its plane, where it is over the triangle, or from
 * the nearest of its sides. */
static float distance_to(const tb_vec3 corners[3], tb_vec3 point)
{
    const tb_vec3 normal = tb_vec3_normalize(
        tb_vec3_cross(tb_vec3_sub(corners[1], corners[0]), tb_vec3_sub(corners[2], corners[0])));
    float best = INFINITY;
    bool over = true;

    for (int side = 0; side < 3; side++)
    {
        const tb_vec3 along = tb_vec3_sub(corners[(side + 1) % 3], corners[side]);
        const tb_vec3 to = tb_vec3_sub(point, corners[side]);
        const float at = tb_vec3_dot(to, along) / tb_vec3_length_squared(along);
        const tb_vec3 found = tb_vec3_scale(along, fminf(fmaxf(at, 0.0f), 1.0f));
        best = fminf(best, tb_vec3_length(tb_vec3_sub(to, found)));
        over = over && tb_vec3_dot(tb_vec3_cross(along, to), normal) >= 0.0f;
    }
    return over ? fabsf(tb_vec3_dot(tb_vec3_sub(point, corners[0]), normal)) : best;
}

static tb_vec3 span_of(const tb_mesh_vertex *vertices, const uint32_t *triangle)
{
    const tb_vec3 a = vertices[triangle[0]].position;

    return tb_vec3_cross(tb_vec3_sub(vertices[triangle[1]].position, a),
                         tb_vec3_sub(vertices[triangle[2]].position, a));
}

/* The farthest that a point of one surface, each corner and middle of its triangles, is from
 * the other. */
static float farthest(const tb_mesh_vertex *vertices, const uint32_t *from, size_t from_count,
                      const uint32_t *to, size_t to_count)
{
    float most = 0.0f;

    for (size_t index = 0; index < from_count; index += 3)
    {
        const tb_vec3 a = vertices[from[index]].position;
        const tb_vec3 b = vertices[from[index + 1]].position;
        const tb_vec3 c = vertices[from[index + 2]].position;
        const tb_vec3 points[2] = {a, between(a, b, c, 1.0f / 3.0f, 1.0f / 3.0f)};
        for (size_t point = 0; point < 2; point++)
        {
            float nearest = INFINITY;
            for (size_t at = 0; at < to_count; at += 3)
            {
                const tb_vec3 corners[3] = {vertices[to[at]].position,
                                            vertices[to[at + 1]].position,
                                            vertices[to[at + 2]].position};
                if (tb_vec3_length(span_of(vertices, &to[at])) > 0.0f)
                {
                    nearest = fminf(nearest, distance_to(corners, points[point]));
                }
            }
            most = fmaxf(most, nearest);
        }
    }
    return most;
}

static bool same_place(const tb_mesh_vertex *vertices, uint32_t left, uint32_t right)
{
    return tb_vec3_length(tb_vec3_sub(vertices[left].position, vertices[right].position)) <= 0.0f;
}

/* How many sides of triangles have none on their other side: holes, and the borders. */
static size_t open_sides(const tb_mesh_vertex *vertices, const uint32_t *indices, size_t count)
{
    size_t open = 0;

    for (size_t side = 0; side < count; side++)
    {
        const uint32_t from = indices[side];
        const uint32_t to = indices[side % 3 == 2 ? side - 2 : side + 1];
        size_t others = 0;
        for (size_t other = 0; other < count; other++)
        {
            const uint32_t other_to = indices[other % 3 == 2 ? other - 2 : other + 1];
            others +=
                same_place(vertices, from, other_to) && same_place(vertices, to, indices[other])
                    ? 1u
                    : 0u;
        }
        open += others == 1u ? 0u : 1u;
    }
    return open;
}

static size_t without_area(const tb_mesh_vertex *vertices, const uint32_t *indices, size_t count)
{
    size_t flat = 0;

    for (size_t index = 0; index < count; index += 3)
    {
        flat += tb_vec3_length(span_of(vertices, &indices[index])) <= 0.0f ? 1u : 0u;
    }
    return flat;
}

/* What is flat is shown by as few triangles as its outline needs, and exactly. */
TB_TEST(mesh_levels, a_flat_field_comes_down_to_two_triangles)
{
    triangles field = make_field(16, NULL, false);
    uint32_t *const simple = (uint32_t *)tb_calloc(field.index_count, sizeof(*simple));
    float error = -1.0f;
    float area = 0.0f;
    const size_t count = tb_mesh_simplify(field.vertices, field.vertex_count, field.indices,
                                          field.index_count, 6, simple, &error);

    TB_TEST_REQUIRE_UINT(count, ==, 6u);
    TB_TEST_EXPECT_FLOAT_NEAR(error, 0.0f, 0.0001f);
    for (size_t index = 0; index < count; index += 3)
    {
        const tb_vec3 span = span_of(field.vertices, &simple[index]);
        TB_TEST_EXPECT_FLOAT(span.y, >, 0.0f); /* it still faces up */
        area += span.y * 0.5f;
    }
    TB_TEST_EXPECT_FLOAT_NEAR(area, 256.0f, 0.01f);
    tb_free(simple);
    free_triangles(&field);
}

/* Each side of a seam keeps texture coordinates of its own, and the seam stays shut. */
TB_TEST(mesh_levels, a_seam_moves_only_along_itself)
{
    triangles field = make_field(16, NULL, true);
    uint32_t *const simple = (uint32_t *)tb_calloc(field.index_count, sizeof(*simple));
    float error = -1.0f;
    const size_t count = tb_mesh_simplify(field.vertices, field.vertex_count, field.indices,
                                          field.index_count, 12, simple, &error);

    TB_TEST_EXPECT_UINT(count, ==, 12u); /* two triangles a side */
    TB_TEST_EXPECT_FLOAT_NEAR(error, 0.0f, 0.001f);
    for (size_t index = 0; index < count; index += 3)
    {
        float least = INFINITY;
        float most = -INFINITY;
        for (size_t corner = 0; corner < 3; corner++)
        {
            const float u = field.vertices[simple[index + corner]].uv.x;
            least = fminf(least, u);
            most = fmaxf(most, u);
        }
        TB_TEST_EXPECT_FLOAT(most - least, <=, 0.5f);
    }
    tb_free(simple);
    free_triangles(&field);
}

static float ridge(float x, float z)
{
    (void)z;
    return x == 8.0f ? 3.0f : 0.0f;
}

/* A mesh asked for fewer triangles than its form has loses the form, and says how much. */
TB_TEST(mesh_levels, what_is_lost_is_told)
{
    triangles field = make_field(16, ridge, false);
    uint32_t *const simple = (uint32_t *)tb_calloc(field.index_count, sizeof(*simple));
    float kept = -1.0f;
    float lost = -1.0f;

    /* The ridge needs four strips of two triangles. */
    TB_TEST_EXPECT_UINT(tb_mesh_simplify(field.vertices, field.vertex_count, field.indices,
                                         field.index_count, 24, simple, &kept),
                        ==, 24u);
    TB_TEST_EXPECT_FLOAT_NEAR(kept, 0.0f, 0.001f);
    (void)tb_mesh_simplify(field.vertices, field.vertex_count, field.indices, field.index_count, 6,
                           simple, &lost);
    TB_TEST_EXPECT_FLOAT(lost, >, 0.5f);
    tb_free(simple);
    free_triangles(&field);
}

/* Every shape's levels are whole surfaces, each of fewer triangles than the last, and no
 * farther from the full one than they say. */
TB_TEST(mesh_levels, levels_are_whole_and_as_near_as_they_say)
{
    static const struct
    {
        tb_mesh_shape shape;
        size_t least; /* levels, the full one among them */
    } shapes[] = {{TB_MESH_SPHERE, 4}, {TB_MESH_CYLINDER, 1}, {TB_MESH_CONE, 1},
                  {TB_MESH_TORUS, 4},  {TB_MESH_CAPSULE, 4},  {TB_MESH_CUBE, 1}};

    for (size_t at = 0; at < TB_TEST_COUNT_OF(shapes); at++)
    {
        triangles full = make_shape(shapes[at].shape, 16);
        tb_mesh_levels levels = TB_MESH_LEVELS_INIT;

        tb_mesh_levels_make(full.vertices, full.vertex_count, full.indices, full.index_count,
                            &levels);
        TB_TEST_CONTEXT("shape %zu, %zu levels", at, levels.count);
        TB_TEST_EXPECT_UINT(levels.count, >=, shapes[at].least);
        TB_TEST_EXPECT_UINT(levels.levels[0].index_count, ==, full.index_count);
        TB_TEST_EXPECT_BYTES(levels.levels[0].indices, full.indices,
                             full.index_count * sizeof(*full.indices));
        for (size_t index = 1; index < levels.count; index++)
        {
            const tb_mesh_level *const level = &levels.levels[index];
            const tb_mesh_level *const last = &levels.levels[index - 1];
            const float out = farthest(full.vertices, level->indices, level->index_count,
                                       full.indices, full.index_count);
            const float in = farthest(full.vertices, full.indices, full.index_count, level->indices,
                                      level->index_count);
            TB_TEST_CONTEXT("shape %zu, level %zu: %zu triangles, error %g, measured %g and %g", at,
                            index, level->index_count / 3, (double)level->error, (double)out,
                            (double)in);
            TB_TEST_EXPECT_UINT(level->index_count, <=, last->index_count * 4 / 5);
            TB_TEST_EXPECT_FLOAT(level->error, >=, last->error);
            TB_TEST_EXPECT_UINT(open_sides(full.vertices, level->indices, level->index_count), ==,
                                0u);
            TB_TEST_EXPECT_UINT(without_area(full.vertices, level->indices, level->index_count), ==,
                                0u);
            TB_TEST_EXPECT_FLOAT(fmaxf(in, out), <=, level->error * 1.1f + 0.0005f);
        }
        tb_mesh_levels_release(&levels);
        TB_TEST_EXPECT_UINT(levels.count, ==, 0u);
        TB_TEST_EXPECT_POINTER(levels.indices, ==, NULL);
        free_triangles(&full);
    }
}

/* A normal that a level gets wrong is an error though the surface has not moved. */
TB_TEST(mesh_levels, wrong_light_and_a_slid_texture_are_errors)
{
    triangles field = make_field(8, NULL, false);
    uint32_t *const simple = (uint32_t *)tb_calloc(field.index_count, sizeof(*simple));
    const size_t middle = 4 * 9 + 4;
    float error = -1.0f;

    field.vertices[middle].normal = TB_LITERAL(tb_vec3){1, 0, 0};
    (void)tb_mesh_simplify(field.vertices, field.vertex_count, field.indices, field.index_count, 6,
                           simple, &error);
    TB_TEST_EXPECT_FLOAT(error, >, 0.5f);

    field.vertices[middle].normal = TB_LITERAL(tb_vec3){0, 1, 0};
    field.vertices[middle].uv.x += 0.125f; /* a cell */
    (void)tb_mesh_simplify(field.vertices, field.vertex_count, field.indices, field.index_count, 6,
                           simple, &error);
    TB_TEST_EXPECT_FLOAT(error, >, 0.5f);
    tb_free(simple);
    free_triangles(&field);
}

/* Meshes that are not surfaces: they come out no worse than they went in. */
TB_TEST(mesh_levels, broken_meshes_are_taken_as_they_are)
{
    const tb_mesh_vertex vertices[7] = {
        {{0, 0, 0}, {0, 0, 1}, {0, 0}},  {{1, 0, 0}, {0, 0, 1}, {0, 0}},
        {{0, 1, 0}, {0, 0, 1}, {0, 0}},  {{0, 0, 1}, {0, 0, 1}, {0, 0}},
        {{0, -1, 0}, {0, 0, 1}, {0, 0}}, {{1, 0, 0}, {0, 0, 1}, {0, 0}},
        {{2, 0, 0}, {0, 0, 1}, {0, 0}}};
    static const uint32_t no_area[6] = {0, 1, 1, 1, 5, 0};
    static const uint32_t in_line[3] = {0, 1, 6};
    static const uint32_t fan[9] = {0, 1, 2, 0, 1, 3, 0, 1, 4}; /* three on one edge */
    uint32_t simple[9] = {0};
    float error = -1.0f;

    TB_TEST_EXPECT_UINT(tb_mesh_simplify(vertices, 7, no_area, 6, 0, simple, &error), ==, 0u);
    TB_TEST_EXPECT_FLOAT(error, ==, 0.0f);
    TB_TEST_EXPECT_UINT(tb_mesh_simplify(vertices, 7, in_line, 3, 0, simple, NULL), ==, 3u);
    TB_TEST_EXPECT_UINT(tb_mesh_simplify(vertices, 7, fan, 9, 0, simple, &error), ==, 9u);
    TB_TEST_EXPECT_BYTES(simple, fan, sizeof(fan));
    TB_TEST_EXPECT_FLOAT(error, ==, 0.0f);
}

/* ---------------------------------------------------------------------------
 * What the renderer draws.
 * ------------------------------------------------------------------------- */

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_mesh *mesh;
} screen;

#define SCREEN_HEIGHT 120u

/* A mesh whose levels are off by 0.01, 0.1 and 1, of the same square each. */
static void open_screen(screen *opened)
{
    static const tb_mesh_vertex corners[4] = {{{-0.5f, -0.5f, 0}, {0, 0, 1}, {0, 1}},
                                              {{0.5f, -0.5f, 0}, {0, 0, 1}, {1, 1}},
                                              {{0.5f, 0.5f, 0}, {0, 0, 1}, {1, 0}},
                                              {{-0.5f, 0.5f, 0}, {0, 0, 1}, {0, 0}}};
    static const uint32_t indices[12] = {0, 1, 2, 0, 2, 3, 0, 1, 3, 1, 2, 3};
    const tb_mesh_level levels[4] = {
        {indices, 12, 0.0f}, {indices, 9, 0.01f}, {indices, 6, 0.1f}, {&indices[6], 3, 1.0f}};
    tb_renderer_options options = {.profile = TB_RENDERER_PROFILE_FULL};

    *opened = TB_LITERAL(screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(opened->system,
                         TB_TEMPORARY(tb_window_options, .title = "levels", .width = 160,
                                      .height = SCREEN_HEIGHT, .fixed_size = true),
                         &opened->window, NULL),
        ==, TB_WINDOW_OK);
    options.window = opened->window;
    options.device.backend = TB_RHI_BACKEND_NULL;
    TB_TEST_REQUIRE_UINT(tb_renderer_create(&options, &opened->renderer, NULL), ==, TB_RHI_OK);
    opened->mesh = tb_mesh_create_levels(opened->renderer, corners, 4, levels, 4);
}

static void close_screen(screen *opened)
{
    tb_mesh_destroy(opened->renderer, opened->mesh);
    tb_renderer_destroy(opened->renderer);
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

/* One that sees as high as it is far, whatever the window's shape. */
static tb_camera square_camera(void)
{
    tb_camera camera = tb_camera_perspective(tb_radians(90.0f));

    camera.axis_constraint = TB_CAMERA_AXIS_VERTICAL;
    return camera;
}

/* The level that the mesh is drawn in, `away` meters from the camera and `scale` as large. */
static uint32_t level_at(const screen *opened, const tb_camera *camera, float away, float scale)
{
    const tb_mat4 at = tb_mat4_mul(tb_mat4_translation(TB_LITERAL(tb_vec3){0, 0, -away}),
                                   tb_mat4_scaling(TB_LITERAL(tb_vec3){scale, scale, scale}));
    uint32_t level = 0;

    TB_TEST_REQUIRE(
        tb_renderer_begin_frame(opened->renderer, camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    tb_renderer_draw_mesh(opened->renderer, opened->mesh, at, TB_LITERAL(tb_vec4){1, 1, 1, 1});
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    level = opened->renderer->draws[0].level;
    TB_TEST_EXPECT_UINT(tb_renderer_draw_part(&opened->renderer->draws[0]).index_count, ==,
                        12u - 3u * level);
    return level;
}

static void allow(const screen *opened, float pixels)
{
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;

    quality.mesh_error = pixels;
    tb_renderer_set_quality(opened->renderer, &quality);
}

/* Drawn is the coarsest level whose error is no more than the pixels allowed: with a view of
 * 90 degrees, half the output's pixels are as high as it is far. */
TB_TEST(mesh_levels, a_mesh_is_drawn_as_coarse_as_cannot_be_seen)
{
    const tb_camera camera = square_camera();
    const float half = sqrtf(0.5f); /* the mesh's own size, which the camera may be nearer by */
    screen opened;

    open_screen(&opened);
    TB_TEST_EXPECT_UINT(tb_mesh_level_count(opened.mesh), ==, 4u);
    allow(&opened, 1.0f);
    (void)level_at(&opened, &camera, 1, 1); /* the output has a size once a frame is drawn */
    /* How far away the first level that is not the full mesh is a pixel off. */
    const float seen = 0.01f * 0.5f * (float)opened.renderer->scene_rect.height;
    TB_TEST_EXPECT_UINT(level_at(&opened, &camera, 0.1f, 1), ==, 0u);
    TB_TEST_EXPECT_UINT(level_at(&opened, &camera, half + seen * 0.98f, 1), ==, 0u);
    TB_TEST_EXPECT_UINT(level_at(&opened, &camera, half + seen * 1.02f, 1), ==, 1u);
    TB_TEST_EXPECT_UINT(level_at(&opened, &camera, half + seen * 9.8f, 1), ==, 1u);
    TB_TEST_EXPECT_UINT(level_at(&opened, &camera, half + seen * 10.2f, 1), ==, 2u);
    TB_TEST_EXPECT_UINT(level_at(&opened, &camera, half + seen * 102.0f, 1), ==, 3u);
    /* What is larger is seen better, and what is behind casts shadows as it would before. */
    TB_TEST_EXPECT_UINT(level_at(&opened, &camera, half * 10 + seen * 102.0f, 10), ==, 2u);
    TB_TEST_EXPECT_UINT(level_at(&opened, &camera, -(half + seen * 10.2f), 1), ==, 2u);
    TB_TEST_EXPECT_UINT(level_at(&opened, &camera, 10, 0), ==, 0u);

    allow(&opened, 10.0f);
    TB_TEST_EXPECT_UINT(level_at(&opened, &camera, half + seen * 1.02f, 1), ==, 2u);
    allow(&opened, 0.0f);
    TB_TEST_EXPECT_UINT(level_at(&opened, &camera, 1000, 1), ==, 0u);
    close_screen(&opened);
}

/* Without a perspective, how far away it is does not matter. */
TB_TEST(mesh_levels, an_orthographic_camera_sees_one_size)
{
    tb_camera camera = square_camera();
    screen opened;

    open_screen(&opened);
    allow(&opened, 1.0f);
    camera.projection = TB_CAMERA_ORTHOGRAPHIC;
    camera.height = 6.0f;
    camera.far_plane = 100.0f;
    (void)level_at(&opened, &camera, 2, 1);
    /* A pixel is a 20th of a meter, and then a half. */
    camera.height = 0.05f * (float)opened.renderer->scene_rect.height;
    TB_TEST_EXPECT_UINT(level_at(&opened, &camera, 2, 1), ==, 1u);
    TB_TEST_EXPECT_UINT(level_at(&opened, &camera, 50, 1), ==, 1u);
    camera.height *= 10.0f;
    TB_TEST_EXPECT_UINT(level_at(&opened, &camera, 2, 1), ==, 2u);
    close_screen(&opened);
}

/* Draws of two levels are two calls. */
TB_TEST(mesh_levels, levels_part_a_batch)
{
    const tb_camera camera = square_camera();
    screen opened;

    open_screen(&opened);
    allow(&opened, 1.0f);
    TB_TEST_REQUIRE(
        tb_renderer_begin_frame(opened.renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    for (int index = 0; index < 6; index++)
    {
        tb_renderer_draw_mesh(
            opened.renderer, opened.mesh,
            tb_mat4_translation(TB_LITERAL(tb_vec3){0, 0, index < 4 ? -0.8f : -3000.0f}),
            TB_LITERAL(tb_vec4){1, 1, 1, 1});
    }
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened.renderer), ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(opened.renderer->batches.count, ==, 2u);
    TB_TEST_EXPECT_UINT(opened.renderer->batches.batches[0].count, ==, 4u);
    TB_TEST_EXPECT_UINT(opened.renderer->batches.batches[1].count, ==, 2u);
    close_screen(&opened);
}

/* While rays trace, a level is off by less than what they leave a surface by. */
TB_TEST(mesh_levels, rays_meet_a_surface_near_the_one_drawn)
{
    const tb_camera camera = square_camera();
    screen opened;

    open_screen(&opened);
    allow(&opened, 1000.0f);
    TB_TEST_REQUIRE(
        tb_renderer_begin_frame(opened.renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    for (int index = 0; index < 2; index++)
    {
        tb_renderer_draw_mesh(
            opened.renderer, opened.mesh,
            tb_mat4_translation(TB_LITERAL(tb_vec3){0, 0, index == 0 ? -10.0f : -100.0f}),
            TB_LITERAL(tb_vec4){1, 1, 1, 1});
    }
    tb_renderer_choose_levels(opened.renderer);
    TB_TEST_EXPECT_UINT(opened.renderer->draws[0].level, ==, 3u);
    opened.renderer->quality.ray_shadows = true;
    tb_renderer_choose_levels(opened.renderer);
    TB_TEST_EXPECT_UINT(opened.renderer->draws[0].level, ==, 0u); /* half a centimeter */
    TB_TEST_EXPECT_UINT(opened.renderer->draws[1].level, ==, 1u); /* five */
    opened.renderer->quality.ray_shadows = false;
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened.renderer), ==, TB_RHI_OK);
    close_screen(&opened);
}

/* A model of a flat field of 8 by 8 cells. */
static tb_model *field_model(void)
{
    static const char before[] =
        "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
        "\"nodes\":[{\"mesh\":0}],\"meshes\":[{\"primitives\":[{\"attributes\":"
        "{\"POSITION\":0,\"NORMAL\":1},\"indices\":2}]}],\"accessors\":["
        "{\"bufferView\":0,\"componentType\":5126,\"count\":81,\"type\":\"VEC3\"},"
        "{\"bufferView\":1,\"componentType\":5126,\"count\":81,\"type\":\"VEC3\"},"
        "{\"bufferView\":2,\"componentType\":5125,\"count\":384,\"type\":\"SCALAR\"}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteLength\":972},"
        "{\"buffer\":0,\"byteOffset\":972,\"byteLength\":972},"
        "{\"buffer\":0,\"byteOffset\":1944,\"byteLength\":1536}],"
        "\"buffers\":[{\"byteLength\":3480,\"uri\":\"data:application/octet-stream;base64,";
    static const char after[] = "\"}]}";
    static uint8_t bytes[3480];
    static char file[8192];
    triangles field = make_field(8, NULL, false);
    tb_model *model = NULL;
    size_t length = sizeof(before) - 1u;
    size_t written = 0;

    for (size_t index = 0; index < field.vertex_count; index++)
    {
        memcpy(&bytes[index * 12u], &field.vertices[index].position, 12u);
        memcpy(&bytes[972u + index * 12u], &field.vertices[index].normal, 12u);
    }
    memcpy(&bytes[1944], field.indices, 1536u);
    free_triangles(&field);
    memcpy(file, before, length);
    TB_TEST_REQUIRE_UINT(
        tb_base64_encode(bytes, sizeof(bytes), 0, &file[length], sizeof(file) - length, &written),
        ==, TB_BASE64_OK);
    length += written;
    memcpy(&file[length], after, sizeof(after) - 1u);
    length += sizeof(after) - 1u;
    TB_TEST_REQUIRE_UINT(tb_model_decode(file, length, NULL, NULL, NULL, &model, NULL), ==,
                         TB_MODEL_OK);
    return model;
}

/* A model's meshes have levels unless its maker wants them in full. */
TB_TEST(mesh_levels, a_model_has_them_unless_told)
{
    const tb_camera camera = square_camera();
    screen opened;

    open_screen(&opened);
    tb_model *const source = field_model();
    for (int full = 0; full < 2; full++)
    {
        const tb_render_model_options options = {.full_meshes = full == 1};
        tb_render_model *model = NULL;
        TB_TEST_REQUIRE_UINT(
            tb_render_model_create(opened.renderer, source, &options, &model, NULL), ==,
            TB_MODEL_OK);
        TB_TEST_REQUIRE(
            tb_renderer_begin_frame(opened.renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
        tb_renderer_draw_model(opened.renderer, TB_TEMPORARY(tb_render_model_draw, .model = model,
                                                             .transform = tb_mat4_identity()));
        TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened.renderer), ==, TB_RHI_OK);
        TB_TEST_REQUIRE_UINT(opened.renderer->draw_count, ==, 1u);
        const size_t count = tb_mesh_level_count(opened.renderer->draws[0].mesh);
        TB_TEST_EXPECT(full == 1 ? count == 1u : count > 1u);
        tb_render_model_destroy(opened.renderer, model);
    }
    tb_model_destroy(source);
    close_screen(&opened);
}
