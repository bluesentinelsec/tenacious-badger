/* Levels of detail as they are seen, on every backend there is and the software renderer: the
 * level that is chosen is the one that is drawn, by the camera and in shadows, and a scene
 * drawn in levels a pixel off at most looks as it does in full. */
#include "badger/light.h"
#include "badger/memory.h"
#include "badger/mesh_levels.h"
#include "badger/renderer.h"
#include "badger/window.h"
#include "engine_test.h"

#include "golden.h"
#include "tb_test.h"

#include <stdlib.h>
#include <string.h>

#define PIXELS ((size_t)GOLDEN_WIDTH * GOLDEN_HEIGHT)

static tb_rhi_backend tb_test_backend = TB_RHI_BACKEND_D3D12;

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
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
    tb_renderer_destroy(opened->renderer);
    (void)tb_log_shutdown();
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

static void open_screen(screen *opened)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_renderer_options options = {.profile = TB_RENDERER_PROFILE_FULL};

    *opened = (screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    opened->window = golden_window(opened->system, "levels");
    opened->log = tb_engine_test_log("test.levels", hear, NULL);
    options.window = opened->window;
    options.log = opened->log;
    options.device =
        (tb_rhi_device_options){.backend = tb_test_backend,
                                .adapter = tb_test_backend == TB_RHI_BACKEND_D3D12 ||
                                                   tb_test_backend == TB_RHI_BACKEND_D3D11
                                               ? TB_RHI_ADAPTER_SOFTWARE
                                               : TB_RHI_ADAPTER_HIGH_PERFORMANCE,
                                .validation = true};
    if (tb_renderer_create(&options, &opened->renderer, &error) != TB_RHI_OK)
    {
        (void)tb_log_shutdown();
        tb_window_destroy(opened->window);
        tb_window_system_close(opened->system);
        TB_TEST_SKIP("no renderer: %s", error.message);
    }
}

static const uint8_t *finish(screen *opened)
{
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;

    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(opened->renderer), ==, TB_RHI_OK);
    pixels = tb_renderer_captured(opened->renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    return pixels;
}

static void allow(const screen *opened, float pixels)
{
    tb_renderer_set_quality(opened->renderer, &(tb_renderer_quality){.render_scale = 1.0f,
                                                                     .max_lights = 4,
                                                                     .shadow_size = 512,
                                                                     .shadow_distance = 60.0f,
                                                                     .mesh_error = pixels});
}

/* A square of 4 meters, whose coarser level is half of it, the upper left: how many pixels
 * are lit of that half, or of the other. */
static size_t draw_square(screen *opened, float pixels, bool upper)
{
    static const tb_mesh_vertex corners[4] = {{{-2, -2, 0}, {0, 0, 1}, {0, 1}},
                                              {{2, -2, 0}, {0, 0, 1}, {1, 1}},
                                              {{2, 2, 0}, {0, 0, 1}, {1, 0}},
                                              {{-2, 2, 0}, {0, 0, 1}, {0, 0}}};
    static const uint32_t whole[6] = {0, 1, 2, 0, 2, 3};
    static const uint32_t half[3] = {0, 2, 3};
    const tb_mesh_level levels[2] = {{whole, 6, 0.0f}, {half, 3, 0.2f}};
    tb_camera camera = tb_camera_perspective(tb_radians(50.0f));
    tb_mesh *const square = tb_mesh_create_levels(opened->renderer, corners, 4, levels, 2);
    const uint8_t *seen = NULL;
    size_t lit = 0;

    camera.position = (tb_vec3){0, 0, 10};
    allow(opened, pixels);
    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(tb_renderer_begin_frame(opened->renderer, &camera, (tb_vec4){0, 0, 0, 1}));
    tb_renderer_draw_mesh_shaded(opened->renderer, square, tb_mat4_identity(),
                                 (tb_vec4){1, 1, 1, 1}, TB_MESH_FLAT);
    seen = finish(opened);
    for (size_t index = 0; index < PIXELS; index++)
    {
        const size_t column = index % GOLDEN_WIDTH;
        const size_t row = index / GOLDEN_WIDTH;
        const bool above = column * GOLDEN_HEIGHT + row * GOLDEN_HEIGHT <
                           GOLDEN_HEIGHT * (GOLDEN_WIDTH + GOLDEN_HEIGHT) / 2u;
        lit += (upper == above) && seen[index * 4u] > 64u ? 1u : 0u;
    }
    tb_mesh_destroy(opened->renderer, square);
    return lit;
}

/* Shapes near and far on a floor that their shadows fall on. */
static const uint8_t *draw_field(screen *opened, tb_mesh *const *meshes, const tb_mesh *floor,
                                 float pixels)
{
    tb_camera camera = tb_camera_perspective(tb_radians(50.0f));

    camera.position = (tb_vec3){0, 5, 4};
    camera.orientation = tb_quat_from_axis_angle((tb_vec3){1, 0, 0}, -0.35f);
    allow(opened, pixels);
    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(tb_renderer_begin_frame(opened->renderer, &camera, (tb_vec4){0, 0, 0, 1}));
    tb_renderer_draw_mesh(opened->renderer, floor, tb_mat4_scaling((tb_vec3){60, 1, 60}),
                          (tb_vec4){0.5f, 0.5f, 0.5f, 1});
    for (int index = 0; index < 35; index++)
    {
        const tb_vec3 at = {(float)(index % 7 - 3) * 2.2f, 1.2f, -(float)(index / 7) * 5.0f};
        tb_renderer_draw_mesh(opened->renderer, meshes[index % 3], tb_mat4_translation(at),
                              (tb_vec4){0.9f, 0.3f + 0.1f * (float)(index % 5), 0.3f, 1});
    }
    return finish(opened);
}

static void levels_are_drawn_and_not_seen_case(void)
{
    static const tb_mesh_shape shapes[3] = {TB_MESH_SPHERE, TB_MESH_TORUS, TB_MESH_CAPSULE};
    static uint8_t full[GOLDEN_WIDTH * GOLDEN_HEIGHT * 4u];
    const tb_light sun = {.kind = TB_LIGHT_DIRECTIONAL,
                          .color = {1, 1, 1},
                          .intensity = 1.0f,
                          .direction = {-0.5f, -1, -0.3f},
                          .casts_shadow = true};
    tb_mesh *meshes[3] = {0};
    const uint8_t *pixels = NULL;
    double off = 0.0;
    size_t wrong = 0;
    screen opened;

    open_screen(&opened);
    /* The error is about 4 pixels of the frame's 180. */
    TB_TEST_EXPECT_UINT(draw_square(&opened, 1.0f, true), >, 1500u);
    TB_TEST_EXPECT_UINT(draw_square(&opened, 1.0f, false), >, 1500u);
    TB_TEST_EXPECT_UINT(draw_square(&opened, 40.0f, true), >, 1500u);
    TB_TEST_EXPECT_UINT(draw_square(&opened, 40.0f, false), <, 150u);

    (void)tb_renderer_add_light(opened.renderer, &sun);
    tb_mesh *const floor = tb_mesh_create_shape(opened.renderer, TB_MESH_PLANE, 0);
    for (size_t index = 0; index < 3u; index++)
    {
        tb_mesh_vertex *vertices = NULL;
        uint32_t *indices = NULL;
        size_t vertex_count = 0;
        size_t index_count = 0;
        tb_mesh_levels levels = TB_MESH_LEVELS_INIT;
        tb_mesh_generate(shapes[index], 32, &vertices, &vertex_count, &indices, &index_count);
        tb_mesh_levels_make(vertices, vertex_count, indices, index_count, &levels);
        meshes[index] = tb_mesh_create_levels(opened.renderer, vertices, vertex_count,
                                              levels.levels, levels.count);
        tb_mesh_levels_release(&levels);
        tb_free(vertices);
        tb_free(indices);
    }
    memcpy(full, draw_field(&opened, meshes, floor, 0.0f), sizeof(full));
    pixels = draw_field(&opened, meshes, floor, 1.0f);
    for (size_t index = 0; index < sizeof(full); index++)
    {
        const int here = abs((int)pixels[index] - (int)full[index]);
        off += here;
        wrong += here > 48 ? 1u : 0u;
    }
    TB_TEST_CONTEXT("off by %.3f a channel, %zu of them much", off / (double)sizeof(full), wrong);
    TB_TEST_EXPECT_FLOAT((float)(off / (double)sizeof(full)), <=, 1.0f);
    TB_TEST_EXPECT_FLOAT((float)off, >, 0.0f); /* fewer triangles are not quite the same */
    TB_TEST_EXPECT_UINT(wrong, <=, sizeof(full) / 100u);
    for (size_t index = 0; index < 3u; index++)
    {
        tb_mesh_destroy(opened.renderer, meshes[index]);
    }
    tb_mesh_destroy(opened.renderer, floor);
    close_screen(&opened);
}

TB_TEST(mesh_levels_frame, are_drawn_and_not_seen_on_d3d12)
{
    tb_test_backend = TB_RHI_BACKEND_D3D12;
    golden_skip_without_backend(tb_test_backend);
    levels_are_drawn_and_not_seen_case();
}

TB_TEST(mesh_levels_frame, are_drawn_and_not_seen_on_d3d11)
{
    tb_test_backend = TB_RHI_BACKEND_D3D11;
    golden_skip_without_backend(tb_test_backend);
    levels_are_drawn_and_not_seen_case();
}

TB_TEST(mesh_levels_frame, are_drawn_and_not_seen_on_opengl)
{
    tb_test_backend = TB_RHI_BACKEND_OPENGL;
    golden_skip_without_backend(tb_test_backend);
    levels_are_drawn_and_not_seen_case();
}

TB_TEST(mesh_levels_frame, are_drawn_and_not_seen_on_vulkan)
{
    tb_test_backend = TB_RHI_BACKEND_VULKAN;
    golden_skip_without_backend(tb_test_backend);
    levels_are_drawn_and_not_seen_case();
}

TB_TEST(mesh_levels_frame, are_drawn_and_not_seen_on_metal)
{
    tb_test_backend = TB_RHI_BACKEND_METAL;
    golden_skip_without_backend(tb_test_backend);
    levels_are_drawn_and_not_seen_case();
}

TB_TEST(mesh_levels_frame, are_drawn_and_not_seen_on_software)
{
    tb_test_backend = TB_RHI_BACKEND_SOFTWARE;
    levels_are_drawn_and_not_seen_case();
}
