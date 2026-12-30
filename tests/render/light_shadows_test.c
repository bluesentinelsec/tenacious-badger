/* The maps of point and spot lights with no GPU: that tiles never lie over each other,
 * that a tile sees what is before it and no more, which lights have tiles and of what
 * size, and that a tile is drawn again only when what it shows has changed. */
#include "badger/light.h"
#include "badger/renderer.h"
#include "badger/window.h"
#include "render/renderer_internal.h"

#include "badger/test.h"

#include <math.h>

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_mesh *quad;
} screen;

static void open_screen(screen *opened)
{
    static const tb_mesh_vertex vertices[3] = {{{-1, -1, 0}, {0, 0, 1}, {0, 0}},
                                               {{1, -1, 0}, {0, 0, 1}, {1, 0}},
                                               {{0, 1, 0}, {0, 0, 1}, {0, 1}}};
    static const uint32_t indices[3] = {0, 1, 2};
    tb_renderer_options options = {.profile = TB_RENDERER_PROFILE_FULL};

    *opened = TB_LITERAL(screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(opened->system,
                         TB_TEMPORARY(tb_window_options, .title = "lights", .width = 160,
                                      .height = 120, .fixed_size = true),
                         &opened->window, NULL),
        ==, TB_WINDOW_OK);
    options.window = opened->window;
    options.device.backend = TB_RHI_BACKEND_NULL;
    TB_TEST_REQUIRE_UINT(tb_renderer_create(&options, &opened->renderer, NULL), ==, TB_RHI_OK);
    opened->quad = tb_mesh_create(opened->renderer, vertices, 3, indices, 3);
}

static void close_screen(screen *opened)
{
    tb_mesh_destroy(opened->renderer, opened->quad);
    tb_renderer_destroy(opened->renderer);
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

/* Draw a frame of the triangle at a place, seen from the origin: the tiles it drew. */
static size_t draw(screen *opened, tb_vec3 at)
{
    const tb_camera camera = tb_camera_perspective(tb_radians(60.0f));

    TB_TEST_REQUIRE(
        tb_renderer_begin_frame(opened->renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    tb_renderer_draw_mesh(opened->renderer, opened->quad, tb_mat4_translation(at),
                          TB_LITERAL(tb_vec4){1, 1, 1, 1});
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    return opened->renderer->light_shadows.drawn_count;
}

static size_t tiles_taken(const tb_renderer *renderer)
{
    size_t taken = 0;

    for (size_t tile = 0; tile < TB_LIGHT_TILES; tile++)
    {
        taken += renderer->light_shadows.tiles[tile].taken;
    }
    return taken;
}

/* Every tile is inside the texture, and no two of them share a texel. */
TB_TEST(light_shadows, tiles_lie_beside_each_other)
{
    const uint32_t side = 1024;
    uint64_t area = 0;

    for (uint32_t tile = 0; tile < TB_LIGHT_TILES; tile++)
    {
        const tb_rhi_rect a = tb_light_tile_rect(tile, side);
        area += (uint64_t)a.width * a.height;
        TB_TEST_REQUIRE((uint32_t)a.x + a.width <= side && (uint32_t)a.y + a.height <= side);
        for (uint32_t other = 0; other < tile; other++)
        {
            const tb_rhi_rect b = tb_light_tile_rect(other, side);
            const bool apart = a.x + (int32_t)a.width <= b.x || b.x + (int32_t)b.width <= a.x ||
                               a.y + (int32_t)a.height <= b.y || b.y + (int32_t)b.height <= a.y;
            TB_TEST_CONTEXT("tiles %d and %d", (int)tile, (int)other);
            TB_TEST_REQUIRE(apart);
        }
    }
    TB_TEST_EXPECT_UINT(area, ==, (uint64_t)side * side);
}

/* Each way from a point light is seen by one face, inside its border; what is behind a
 * face or past the light's range is not reached by it. */
TB_TEST(light_shadows, the_faces_of_a_cube_see_every_way)
{
    const tb_light light = {
        .kind = TB_LIGHT_POINT, .position = {1, 2, 3}, .range = 10.0f, .casts_shadow = true};
    const tb_vec3 ways[] = {{1, 0.9f, -0.9f}, {-1, 0, 0.5f},     {0.3f, 1, 0.8f},
                            {0, -1, 0},       {0.99f, 0.99f, 1}, {-0.5f, 0.5f, -1}};

    TB_TEST_EXPECT_UINT(tb_light_tile_count(&light), ==, 6);
    for (uint32_t way = 0; way < TB_TEST_COUNT_OF(ways); way++)
    {
        const tb_vec3 at = tb_vec3_add(light.position, tb_vec3_scale(ways[way], 3.0f));
        for (uint32_t face = 0; face < 6; face++)
        {
            const tb_light_tile_view view = tb_light_tile_view_of(&light, face, 128);
            const tb_vec4 clip = tb_mat4_transform(tb_light_tile_clip(&view),
                                                   TB_LITERAL(tb_vec4){at.x, at.y, at.z, 1});
            const bool inside = clip.w > 0.0f && fabsf(clip.x) <= clip.w && fabsf(clip.y) <= clip.w;
            TB_TEST_CONTEXT("way %d, face %d", (int)way, (int)face);
            TB_TEST_EXPECT(inside == (face == way) || (face != way && inside));
            if (face == way)
            {
                TB_TEST_EXPECT(inside);
                TB_TEST_EXPECT_FLOAT_NEAR(clip.w, 3.0f, 1e-4f);
                TB_TEST_EXPECT(clip.z > 0.0f && clip.z < clip.w);
                TB_TEST_EXPECT(tb_light_tile_reaches(&view, at, 0.01f));
            }
        }
    }
    const tb_light_tile_view right = tb_light_tile_view_of(&light, 0, 128);
    TB_TEST_EXPECT(!tb_light_tile_reaches(&right, TB_LITERAL(tb_vec3){-1, 2, 3}, 0.5f));
    TB_TEST_EXPECT(!tb_light_tile_reaches(&right, TB_LITERAL(tb_vec3){14, 2, 3}, 0.5f));
    TB_TEST_EXPECT(!tb_light_tile_reaches(&right, TB_LITERAL(tb_vec3){2, 8, 3}, 0.5f));
    TB_TEST_EXPECT(tb_light_tile_reaches(&right, TB_LITERAL(tb_vec3){2, 8, 3}, 5.0f));
}

/* A spot has one tile, as wide as its cone; one too wide for a tile has a cube. */
TB_TEST(light_shadows, a_spot_is_seen_through_its_cone)
{
    tb_light light = {.kind = TB_LIGHT_SPOT,
                      .direction = {0, -2, 0},
                      .range = 10.0f,
                      .outer_angle = tb_radians(30.0f)};
    const tb_light_tile_view view = tb_light_tile_view_of(&light, 0, 256);
    const float rim = tanf(light.outer_angle) * 4.0f;
    const tb_vec4 edge =
        tb_mat4_transform(tb_light_tile_clip(&view), TB_LITERAL(tb_vec4){rim, -4, 0, 1});

    TB_TEST_EXPECT_UINT(tb_light_tile_count(&light), ==, 1);
    TB_TEST_EXPECT_FLOAT_NEAR(edge.w, 4.0f, 1e-4f);
    TB_TEST_EXPECT_FLOAT_NEAR(fmaxf(fabsf(edge.x), fabsf(edge.y)) / edge.w, 248.0f / 256.0f, 1e-3f);
    light.outer_angle = tb_radians(80.0f);
    TB_TEST_EXPECT_UINT(tb_light_tile_count(&light), ==, 6);
}

/* What is still is drawn once; what moves is drawn again by the lights that reach it, and
 * a light that goes gives its tiles back. */
TB_TEST(light_shadows, a_tile_is_drawn_again_when_what_it_shows_changes)
{
    screen opened = {0};
    tb_light light = {.kind = TB_LIGHT_POINT,
                      .color = {1, 1, 1},
                      .intensity = 1.0f,
                      .position = {0, 0, -5},
                      .range = 4.0f,
                      .casts_shadow = true};
    tb_light_id point = {0};
    tb_light_id spot = {0};
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;

    open_screen(&opened);
    TB_TEST_EXPECT_UINT(draw(&opened, TB_LITERAL(tb_vec3){0, 0, -8}), ==, 0);
    point = tb_renderer_add_light(opened.renderer, &light);
    TB_TEST_EXPECT_UINT(draw(&opened, TB_LITERAL(tb_vec3){0, 0, -8}), ==, 6);
    TB_TEST_EXPECT_UINT(draw(&opened, TB_LITERAL(tb_vec3){0, 0, -8}), ==, 0);
    TB_TEST_EXPECT_UINT(tiles_taken(opened.renderer), ==, 6);
    /* It is wholly in the face that looks away from the camera, before and after. */
    TB_TEST_EXPECT_UINT(draw(&opened, TB_LITERAL(tb_vec3){0, 0, -8.25f}), ==, 1);
    /* Out of the light's reach, it leaves that face, and then nothing changes. */
    TB_TEST_EXPECT_UINT(draw(&opened, TB_LITERAL(tb_vec3){0, 0, -40}), ==, 1);
    TB_TEST_EXPECT_UINT(draw(&opened, TB_LITERAL(tb_vec3){0, 0, -41}), ==, 0);

    /* The texture goes with its device, and everything in it is drawn again. */
    tb_rhi_device_report_loss(opened.renderer->device);
    TB_TEST_REQUIRE_UINT(tb_renderer_recover_device(opened.renderer, NULL), ==, TB_RHI_OK);
    TB_TEST_EXPECT_UINT(draw(&opened, TB_LITERAL(tb_vec3){0, 0, -41}), ==, 6);
    TB_TEST_EXPECT_UINT(draw(&opened, TB_LITERAL(tb_vec3){0, 0, -41}), ==, 0);

    light.position.y = 0.25f;
    TB_TEST_REQUIRE(tb_renderer_set_light(opened.renderer, point, &light));
    TB_TEST_EXPECT_UINT(draw(&opened, TB_LITERAL(tb_vec3){0, 0, -41}), ==, 6);

    light.kind = TB_LIGHT_SPOT;
    light.direction = TB_LITERAL(tb_vec3){0, 0, -1};
    light.inner_angle = 0.2f;
    light.outer_angle = 0.4f;
    spot = tb_renderer_add_light(opened.renderer, &light);
    TB_TEST_EXPECT_UINT(draw(&opened, TB_LITERAL(tb_vec3){0, 0, -41}), ==, 1);
    TB_TEST_EXPECT_UINT(tiles_taken(opened.renderer), ==, 7);
    tb_renderer_remove_light(opened.renderer, point);
    TB_TEST_EXPECT_UINT(draw(&opened, TB_LITERAL(tb_vec3){0, 0, -41}), ==, 0);
    TB_TEST_EXPECT_UINT(tiles_taken(opened.renderer), ==, 1);

    /* None for a light behind the camera, one that casts none, or a quality without. */
    light.position.z = 30.0f;
    TB_TEST_REQUIRE(tb_renderer_set_light(opened.renderer, spot, &light));
    (void)draw(&opened, TB_LITERAL(tb_vec3){0, 0, -41});
    TB_TEST_EXPECT_UINT(tiles_taken(opened.renderer), ==, 0);
    light.position.z = -5.0f;
    light.casts_shadow = false;
    TB_TEST_REQUIRE(tb_renderer_set_light(opened.renderer, spot, &light));
    TB_TEST_EXPECT_UINT(draw(&opened, TB_LITERAL(tb_vec3){0, 0, -41}), ==, 0);
    light.casts_shadow = true;
    TB_TEST_REQUIRE(tb_renderer_set_light(opened.renderer, spot, &light));
    quality.light_shadows = 0;
    tb_renderer_set_quality(opened.renderer, &quality);
    TB_TEST_EXPECT_UINT(draw(&opened, TB_LITERAL(tb_vec3){0, 0, -41}), ==, 0);
    close_screen(&opened);
}

/* With more lights than tiles, those that are largest in the view have them, the largest
 * the largest; and no more lights than the quality says. */
TB_TEST(light_shadows, the_largest_in_the_view_come_first)
{
    screen opened = {0};
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    const tb_light_map *maps = NULL;
    uint32_t nearest = UINT32_MAX;
    uint32_t farthest = 0;
    size_t held = 0;

    open_screen(&opened);
    quality.light_shadows = TB_RENDERER_MAX_LIGHT_SHADOWS;
    quality.light_shadow_size = 1024;
    tb_renderer_set_quality(opened.renderer, &quality);
    for (int index = 0; index < 80; index++)
    {
        const tb_light light = {.kind = TB_LIGHT_POINT,
                                .color = {1, 1, 1},
                                .intensity = 1.0f,
                                .position = {0, 0, -3.0f - 2.0f * (float)index},
                                .range = 2.0f,
                                .casts_shadow = true};
        (void)tb_renderer_add_light(opened.renderer, &light);
    }
    (void)draw(&opened, TB_LITERAL(tb_vec3){0, 0, -7});
    maps = opened.renderer->light_shadows.maps;
    for (size_t index = 0; index < TB_RENDERER_MAX_LIGHT_SHADOWS; index++)
    {
        if (maps[index].tile_count > 0)
        {
            held++;
            TB_TEST_EXPECT_UINT(maps[index].slot, <, 64);
            nearest = maps[index].slot == 0 ? maps[index].kind : nearest;
            farthest = maps[index].kind > farthest ? maps[index].kind : farthest;
        }
    }
    /* 5 lights' six in the largest tiles, 10 in the next, and 42 in the last. */
    TB_TEST_EXPECT_UINT(held, ==, 57);
    TB_TEST_EXPECT_UINT(farthest, ==, 2);
    TB_TEST_EXPECT_UINT(nearest, <=, 1);

    quality.light_shadows = 3;
    tb_renderer_set_quality(opened.renderer, &quality);
    (void)draw(&opened, TB_LITERAL(tb_vec3){0, 0, -7});
    TB_TEST_EXPECT_UINT(tiles_taken(opened.renderer), ==, 18);
    close_screen(&opened);
}
