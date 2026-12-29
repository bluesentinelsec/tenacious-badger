/* The shadows of point and spot lights as they are seen, on D3D12, D3D11, OpenGL and the
 * software renderer: a light beside a small square before a wall darkens the wall where
 * the square is in its way and nowhere else, whichever way the wall is; the shadow
 * follows the square; and what is seen through has it too. */
#include "badger/light.h"
#include "badger/material.h"
#include "badger/renderer.h"
#include "badger/window.h"
#include "engine_test.h"

#include "golden.h"
#include "tb_test.h"

/* The view's height, in meters. */
#define VIEW 4.0f

static tb_rhi_backend tb_test_backend = TB_RHI_BACKEND_D3D12;

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_mesh *quad;
    tb_material *white;
    tb_material *glass;
    tb_log *log;
} screen;

/* What validation warns of fails the case. */
static bool hear(void *context, const tb_log_record *record, const char *text, size_t text_length)
{
    (void)text;
    (void)text_length;
    (void)context;
    if (record->level >= TB_LOG_WARNING)
    {
        TB_TEST_FAIL("validation: %.*s", (int)record->length, record->message);
    }
    return true;
}

static void close_screen(screen *opened)
{
    tb_material_destroy(opened->renderer, opened->white);
    tb_material_destroy(opened->renderer, opened->glass);
    tb_mesh_destroy(opened->renderer, opened->quad);
    tb_renderer_destroy(opened->renderer);
    (void)tb_log_shutdown();
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

static void ask(screen *opened, uint32_t light_shadows)
{
    tb_renderer_set_quality(opened->renderer, &(tb_renderer_quality){.render_scale = 1.0f,
                                                                     .max_lights = 16,
                                                                     .light_shadows = light_shadows,
                                                                     .light_shadow_size = 2048});
}

static void open_screen(screen *opened)
{
    static const tb_mesh_vertex vertices[4] = {{{-1, 1, 0}, {0, 0, 1}, {0, 0}},
                                               {{1, 1, 0}, {0, 0, 1}, {1, 0}},
                                               {{-1, -1, 0}, {0, 0, 1}, {0, 1}},
                                               {{1, -1, 0}, {0, 0, 1}, {1, 1}}};
    static const uint32_t indices[6] = {0, 2, 1, 1, 2, 3};
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_renderer_options options = {.profile = TB_RENDERER_PROFILE_FULL};
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;

    *opened = (screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    opened->window = golden_window(opened->system, "light shadows");
    opened->log = tb_engine_test_log("test.light_shadows", hear, NULL);
    options.window = opened->window;
    options.log = opened->log;
    options.device = (tb_rhi_device_options){.backend = tb_test_backend,
                                             .adapter = tb_test_backend == TB_RHI_BACKEND_OPENGL
                                                            ? TB_RHI_ADAPTER_HIGH_PERFORMANCE
                                                            : TB_RHI_ADAPTER_SOFTWARE,
                                             .validation = true};
    if (tb_renderer_create(&options, &opened->renderer, &error) != TB_RHI_OK)
    {
        (void)tb_log_shutdown();
        tb_window_destroy(opened->window);
        tb_window_system_close(opened->system);
        TB_TEST_SKIP("no renderer: %s", error.message);
    }
    opened->quad = tb_mesh_create(opened->renderer, vertices, 4, indices, 6);
    desc.double_sided = true;
    opened->white = tb_material_create(opened->renderer, &desc);
    desc.blended = true;
    opened->glass = tb_material_create(opened->renderer, &desc);
    tb_renderer_set_ambient(opened->renderer, (tb_vec3){0}, (tb_vec3){0});
    ask(opened, 4);
}

/* Draw the wall and the square before it, all of it turned: the pixels, the renderer's
 * until its next frame. */
static const uint8_t *draw(screen *opened, tb_quat turn, tb_vec3 square, tb_material *wall)
{
    const tb_mat4 turned = tb_mat4_rotation(turn);
    tb_camera camera = tb_camera_orthographic(VIEW);
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;

    camera.position = tb_quat_rotate(turn, (tb_vec3){0, 0, 5});
    camera.orientation = turn;
    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(tb_renderer_begin_frame(opened->renderer, &camera, (tb_vec4){0, 0, 0, 1}));
    tb_renderer_draw_mesh_material(
        opened->renderer, opened->quad,
        tb_mat4_mul(turned, tb_mat4_scaling((tb_vec3){4.0f, 4.0f, 1.0f})), wall);
    tb_renderer_draw_mesh_material(
        opened->renderer, opened->quad,
        tb_mat4_mul(turned, tb_mat4_mul(tb_mat4_translation(square),
                                        tb_mat4_scaling((tb_vec3){0.15f, 0.15f, 1.0f}))),
        opened->white);
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    pixels = tb_renderer_captured(opened->renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    return pixels;
}

/* The green of the wall at a place of it, in meters from its middle. */
static int wall_at(const uint8_t *pixels, float x, float y)
{
    const float scale = (float)GOLDEN_HEIGHT / VIEW;
    const size_t across = (size_t)((float)GOLDEN_WIDTH * 0.5f + x * scale);
    const size_t down = (size_t)((float)GOLDEN_HEIGHT * 0.5f - y * scale);

    return pixels[(down * GOLDEN_WIDTH + across) * 4u + 1u];
}

/* A light at (-1, 0, 2) and a square at (0, y, 1) before the wall: the shadow is at
 * (1, 2y), twice as large as the square. */
static void shadow_is_at(const uint8_t *pixels, float y)
{
    const float clear[4][2] = {{1.0f, 0.6f}, {1.0f, -0.6f}, {1.5f, 0.0f}, {0.5f, 0.0f}};

    TB_TEST_EXPECT_INT(wall_at(pixels, 1.0f, 2.0f * y), <=, 2);
    TB_TEST_EXPECT_INT(wall_at(pixels, 1.15f, 2.0f * y + 0.15f), <=, 2);
    TB_TEST_EXPECT_INT(wall_at(pixels, 0.85f, 2.0f * y - 0.15f), <=, 2);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(clear); index++)
    {
        TB_TEST_CONTEXT("beside the shadow, %d", (int)index);
        TB_TEST_EXPECT_INT(wall_at(pixels, clear[index][0], 2.0f * y + clear[index][1]), >, 60);
    }
}

static void a_shadow_falls_away_from_a_light_case(void)
{
    const tb_vec3 middle = {0, 0, 1};
    const tb_vec3 higher = {0, 0.4f, 1};
    /* The way the wall is from the light: the six faces of a cube, each once. */
    const tb_quat turns[6] = {tb_quat_from_axis_angle((tb_vec3){0, 1, 0}, 0.0f),
                              tb_quat_from_axis_angle((tb_vec3){0, 1, 0}, TB_PI),
                              tb_quat_from_axis_angle((tb_vec3){0, 1, 0}, TB_PI * 0.5f),
                              tb_quat_from_axis_angle((tb_vec3){0, 1, 0}, TB_PI * -0.5f),
                              tb_quat_from_axis_angle((tb_vec3){1, 0, 0}, TB_PI * 0.5f),
                              tb_quat_from_axis_angle((tb_vec3){1, 0, 0}, TB_PI * -0.5f)};
    screen opened = {0};
    tb_light light = TB_LIGHT_INIT;
    tb_light_id id = {0};

    open_screen(&opened);
    light.kind = TB_LIGHT_POINT;
    light.intensity = 6.0f;
    light.range = 20.0f;
    light.inner_angle = 0.9f;
    light.outer_angle = 1.0f;
    light.position = (tb_vec3){-1, 0, 2};
    id = tb_renderer_add_light(opened.renderer, &light);
    for (int spot = 0; spot < 2; spot++)
    {
        light.kind = spot != 0 ? TB_LIGHT_SPOT : TB_LIGHT_POINT;
        for (int turn = 0; turn < 6; turn++)
        {
            TB_TEST_CONTEXT("spot %d, turn %d", spot, turn);
            light.position = tb_quat_rotate(turns[turn], (tb_vec3){-1, 0, 2});
            light.direction = tb_quat_rotate(turns[turn], (tb_vec3){1, 0, -1});
            TB_TEST_REQUIRE(tb_renderer_set_light(opened.renderer, id, &light));
            shadow_is_at(draw(&opened, turns[turn], middle, opened.white), 0.0f);
        }
        /* The shadow is where the square has gone, and not where it was. */
        TB_TEST_CONTEXT("spot %d, moved", spot);
        shadow_is_at(draw(&opened, turns[5], higher, opened.white), 0.4f);
        /* What is seen through has it too. */
        TB_TEST_CONTEXT("spot %d, on glass", spot);
        shadow_is_at(draw(&opened, turns[5], higher, opened.glass), 0.4f);
    }
    /* What is inside the light's own radius is the lamp, which shades nothing. */
    light.kind = TB_LIGHT_POINT;
    light.source_radius = 0.4f;
    light.position = tb_quat_rotate(turns[5], (tb_vec3){0, 0, 1.2f});
    TB_TEST_REQUIRE(tb_renderer_set_light(opened.renderer, id, &light));
    TB_TEST_EXPECT_INT(wall_at(draw(&opened, turns[5], middle, opened.white), 0.6f, 0.0f), >, 60);
    light.source_radius = 0.0f;
    TB_TEST_REQUIRE(tb_renderer_set_light(opened.renderer, id, &light));
    TB_TEST_EXPECT_INT(wall_at(draw(&opened, turns[5], middle, opened.white), 0.6f, 0.0f), <=, 2);
    light.position = tb_quat_rotate(turns[5], (tb_vec3){-1, 0, 2});
    TB_TEST_REQUIRE(tb_renderer_set_light(opened.renderer, id, &light));
    /* Without: a quality that has none. */
    ask(&opened, 0);
    TB_TEST_EXPECT_INT(wall_at(draw(&opened, turns[5], middle, opened.white), 1.0f, 0.0f), >, 60);
    ask(&opened, 4);
    shadow_is_at(draw(&opened, turns[5], middle, opened.white), 0.0f);
    close_screen(&opened);
}

TB_TEST(light_shadow_frame, a_shadow_falls_away_from_a_light_on_d3d12)
{
    tb_test_backend = TB_RHI_BACKEND_D3D12;
    golden_skip_without_backend(tb_test_backend);
    a_shadow_falls_away_from_a_light_case();
}

TB_TEST(light_shadow_frame, a_shadow_falls_away_from_a_light_on_d3d11)
{
    tb_test_backend = TB_RHI_BACKEND_D3D11;
    golden_skip_without_backend(tb_test_backend);
    a_shadow_falls_away_from_a_light_case();
}

TB_TEST(light_shadow_frame, a_shadow_falls_away_from_a_light_on_opengl)
{
    tb_test_backend = TB_RHI_BACKEND_OPENGL;
    golden_skip_without_backend(tb_test_backend);
    a_shadow_falls_away_from_a_light_case();
}

TB_TEST(light_shadow_frame, a_shadow_falls_away_from_a_light_on_software)
{
    tb_test_backend = TB_RHI_BACKEND_SOFTWARE;
    a_shadow_falls_away_from_a_light_case();
}
