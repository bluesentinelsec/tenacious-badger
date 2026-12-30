/* Which of a frame's draws are drawn as one and which of them a view sees, with no GPU: on
 * the null backend, by the batches and lists the renderer makes. */
#include "badger/material.h"
#include "badger/memory.h"
#include "badger/renderer.h"
#include "badger/skinning.h"
#include "badger/window.h"
#include "render/renderer_internal.h"

#include "badger/test.h"

#include <math.h>

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_mesh *cube;
    tb_mesh *ball;
} screen;

static const tb_vec4 WHITE = {1, 1, 1, 1};

static void open_screen(screen *opened)
{
    tb_renderer_options options = {.profile = TB_RENDERER_PROFILE_FULL};

    *opened = TB_LITERAL(screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(opened->system,
                         TB_TEMPORARY(tb_window_options, .title = "batches", .width = 160,
                                      .height = 120, .fixed_size = true),
                         &opened->window, NULL),
        ==, TB_WINDOW_OK);
    options.window = opened->window;
    options.device.backend = TB_RHI_BACKEND_NULL;
    TB_TEST_REQUIRE_UINT(tb_renderer_create(&options, &opened->renderer, NULL), ==, TB_RHI_OK);
    opened->cube = tb_mesh_create_shape(opened->renderer, TB_MESH_CUBE, 0);
    opened->ball = tb_mesh_create_shape(opened->renderer, TB_MESH_SPHERE, 0);
}

static void close_screen(screen *opened)
{
    tb_mesh_destroy(opened->renderer, opened->cube);
    tb_mesh_destroy(opened->renderer, opened->ball);
    tb_renderer_destroy(opened->renderer);
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

/* Seen from the origin, down -Z. */
static void begin(const screen *opened)
{
    const tb_camera camera = tb_camera_perspective(tb_radians(60.0f));

    TB_TEST_REQUIRE(
        tb_renderer_begin_frame(opened->renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
}

static void end(const screen *opened)
{
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
}

static void draw_at(const screen *opened, const tb_mesh *mesh, float x, float z, tb_vec4 color)
{
    tb_renderer_draw_mesh(opened->renderer, mesh, tb_mat4_translation(TB_LITERAL(tb_vec3){x, 0, z}),
                          color);
}

static bool sees_all(const void *context, const tb_renderer *renderer, uint32_t draw)
{
    (void)context;
    (void)renderer;
    (void)draw;
    return true;
}

static bool sees_odd(const void *context, const tb_renderer *renderer, uint32_t draw)
{
    (void)context;
    (void)renderer;
    return (draw & 1u) != 0;
}

/* Only draws that nothing but their place tells apart share a call. */
TB_TEST(batches, what_is_alike_is_drawn_as_one)
{
    screen opened;
    const tb_batches *batches = NULL;
    const tb_mat4 mirrored = tb_mat4_scaling(TB_LITERAL(tb_vec3){-1, 1, 1});

    open_screen(&opened);
    batches = &opened.renderer->batches;
    begin(&opened);
    draw_at(&opened, opened.cube, 0, -5, WHITE);
    draw_at(&opened, opened.ball, 0, -5, WHITE);
    draw_at(&opened, opened.cube, 1, -5, WHITE);
    draw_at(&opened, opened.cube, 2, -5, TB_LITERAL(tb_vec4){1, 0, 0, 1});
    tb_renderer_draw_mesh(opened.renderer, opened.cube, mirrored, WHITE);
    draw_at(&opened, opened.ball, 1, -5, WHITE);
    draw_at(&opened, opened.cube, 3, -5, WHITE);
    tb_renderer_batches_prepare(opened.renderer);

    TB_TEST_REQUIRE_UINT(batches->count, ==, 4u);
    TB_TEST_EXPECT_UINT(batches->batches[0].draw, ==, 0u);
    TB_TEST_EXPECT_UINT(batches->batches[0].count, ==, 3u);
    TB_TEST_EXPECT_UINT(batches->batches[1].draw, ==, 1u);
    TB_TEST_EXPECT_UINT(batches->batches[1].count, ==, 2u);
    TB_TEST_EXPECT_UINT(batches->batches[2].count, ==, 1u);
    TB_TEST_EXPECT_UINT(batches->batches[3].draw, ==, 4u);
    /* The first batch's, in the order they were drawn. */
    TB_TEST_EXPECT_UINT(batches->order[0], ==, 0u);
    TB_TEST_EXPECT_UINT(batches->order[1], ==, 2u);
    TB_TEST_EXPECT_UINT(batches->order[2], ==, 6u);
    end(&opened);
    close_screen(&opened);
}

/* A material that is seen through is drawn by its distance, so its draws stay apart. */
TB_TEST(batches, materials_part_draws_and_glass_is_alone)
{
    screen opened;
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;
    tb_material *solid = NULL;
    tb_material *glass = NULL;

    open_screen(&opened);
    solid = tb_material_create(opened.renderer, &desc);
    desc.blended = true;
    glass = tb_material_create(opened.renderer, &desc);
    begin(&opened);
    for (int index = 0; index < 3; index++)
    {
        const tb_mat4 at = tb_mat4_translation(TB_LITERAL(tb_vec3){(float)index, 0, -5});
        tb_renderer_draw_mesh_material(opened.renderer, opened.cube, at, solid);
        tb_renderer_draw_mesh_material(opened.renderer, opened.cube, at, glass);
    }
    tb_renderer_batches_prepare(opened.renderer);
    TB_TEST_EXPECT_UINT(opened.renderer->batches.count, ==, 4u);
    end(&opened);
    tb_material_destroy(opened.renderer, solid);
    tb_material_destroy(opened.renderer, glass);
    close_screen(&opened);
}

/* A view lists what it sees and nothing else, whatever another saw of the same batches. */
TB_TEST(batches, each_view_has_a_list_of_its_own)
{
    screen opened;
    tb_batch_view all = {0};
    tb_batch_view odd = {0};

    open_screen(&opened);
    begin(&opened);
    for (int index = 0; index < 7; index++)
    {
        draw_at(&opened, index < 4 ? opened.cube : opened.ball, (float)index, -5, WHITE);
    }
    tb_renderer_batches_prepare(opened.renderer);
    all = tb_renderer_batches_see(opened.renderer, sees_all, NULL);
    odd = tb_renderer_batches_see(opened.renderer, sees_odd, NULL);

    TB_TEST_EXPECT_UINT(all.draw_count, ==, 7u);
    TB_TEST_REQUIRE_UINT(all.run_count, ==, 2u);
    TB_TEST_EXPECT_UINT(tb_renderer_batch_run(opened.renderer, &all, 1)->first, ==, 4u);
    TB_TEST_EXPECT_UINT(odd.draw_count, ==, 3u); /* 1 and 3, then 5 */
    TB_TEST_REQUIRE_UINT(odd.run_count, ==, 2u);
    TB_TEST_EXPECT_UINT(tb_renderer_batch_run(opened.renderer, &odd, 0)->count, ==, 2u);
    TB_TEST_EXPECT_UINT(tb_renderer_batch_run(opened.renderer, &odd, 1)->count, ==, 1u);
    TB_TEST_EXPECT_UINT(tb_renderer_batch_run(opened.renderer, &all, 0)->count, ==, 4u);
    TB_TEST_EXPECT(all.list != odd.list);
    end(&opened);
    close_screen(&opened);
}

/* The camera sees what is before it, and what only reaches into its view; what is beside
 * it or behind is left out, and is still followed from frame to frame. */
TB_TEST(batches, what_the_camera_does_not_see_has_no_constants)
{
    static const struct
    {
        float x;
        float z;
        bool seen;
    } places[] = {{0, -5, true}, {0, 5, false}, {30, -5, false}, {-30, -5, false}, {0, 0, true}};
    screen opened;

    open_screen(&opened);
    begin(&opened);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(places); index++)
    {
        /* Each of a color of its own, so that each has constants of its own. */
        draw_at(&opened, opened.cube, places[index].x, places[index].z,
                TB_LITERAL(tb_vec4){(float)index * 0.1f, 0, 0, 1});
    }
    end(&opened);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(places); index++)
    {
        TB_TEST_CONTEXT("place %d", (int)index);
        TB_TEST_EXPECT((opened.renderer->draws[index].constants != UINT64_MAX) ==
                       places[index].seen);
    }
    close_screen(&opened);
}

/* More than the frame's uploads hold is left out, and nothing is written past them. */
TB_TEST(batches, more_than_there_is_room_for_is_left_out)
{
    enum
    {
        MANY = 200000
    };
    screen opened;
    tb_batch_view all = {0};

    open_screen(&opened);
    begin(&opened);
    for (int index = 0; index < MANY; index++)
    {
        draw_at(&opened, opened.cube, 0, -5, WHITE);
    }
    tb_renderer_batches_prepare(opened.renderer);
    all = tb_renderer_batches_see(opened.renderer, sees_all, NULL);
    TB_TEST_EXPECT_UINT(all.draw_count, >, 0u);
    TB_TEST_EXPECT_UINT(all.draw_count, <, (size_t)MANY);
    while (tb_renderer_batches_see(opened.renderer, sees_all, NULL).run_count > 0)
    {
        /* until a view's list has no room either */
    }
    end(&opened);
    close_screen(&opened);
}

/* However a clip moves, turns or stretches its joints, every vertex is in the bounds. */
TB_TEST(batches, a_poses_bounds_hold_every_vertex)
{
    static const tb_skinned_vertex vertices[3] = {
        {.position = {-1, 0, 0}, .normal = {0, 0, 1}, .joints = {0, 1}, .weights = {1, 0}},
        {.position = {1, 0, 0}, .normal = {0, 0, 1}, .joints = {0, 1}, .weights = {0.5f, 0.5f}},
        {.position = {0, 2, 0}, .normal = {0, 0, 1}, .joints = {0, 1}, .weights = {0, 1}}};
    static const uint32_t indices[3] = {0, 1, 2};
    const tb_mat4 poses[][2] = {{tb_mat4_identity(), tb_mat4_identity()},
                                {tb_mat4_translation(TB_LITERAL(tb_vec3){40, 0, 0}),
                                 tb_mat4_translation(TB_LITERAL(tb_vec3){40, 3, 0})},
                                {tb_mat4_identity(), tb_mat4_scaling(TB_LITERAL(tb_vec3){1, 6, 1})},
                                {tb_mat4_translation(TB_LITERAL(tb_vec3){0, 0, -9}),
                                 tb_mat4_translation(TB_LITERAL(tb_vec3){0, 0, 9})}};
    screen opened;
    tb_skinned_mesh *mesh = NULL;

    open_screen(&opened);
    mesh = tb_skinned_mesh_create(opened.renderer, vertices, 3, indices, 3);
    for (size_t pose = 0; pose < TB_TEST_COUNT_OF(poses); pose++)
    {
        const tb_mat4 transform = tb_mat4_translation(TB_LITERAL(tb_vec3){0, 1, -20});
        begin(&opened);
        tb_renderer_draw_skinned(
            opened.renderer, TB_TEMPORARY(tb_skinned_draw, .mesh = mesh, .transform = transform,
                                          .joints = poses[pose], .joint_count = 2, .color = WHITE));
        TB_TEST_REQUIRE_UINT(opened.renderer->draw_count, ==, 1u);
        for (size_t index = 0; index < TB_TEST_COUNT_OF(vertices); index++)
        {
            const tb_shadow_sphere bounds = opened.renderer->draws[0].bounds;
            const tb_vec3 a = tb_mat4_transform_point(poses[pose][0], vertices[index].position);
            const tb_vec3 b = tb_mat4_transform_point(poses[pose][1], vertices[index].position);
            const tb_vec3 at = tb_mat4_transform_point(
                transform, tb_vec3_add(tb_vec3_scale(a, vertices[index].weights[0]),
                                       tb_vec3_scale(b, vertices[index].weights[1])));
            TB_TEST_CONTEXT("pose %d, vertex %d", (int)pose, (int)index);
            TB_TEST_EXPECT(tb_vec3_length(tb_vec3_sub(at, bounds.center)) <= bounds.radius + 1e-3f);
        }
        end(&opened);
    }
    tb_skinned_mesh_destroy(opened.renderer, mesh);
    close_screen(&opened);
}
