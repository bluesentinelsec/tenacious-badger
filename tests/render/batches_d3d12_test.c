/* Draws put together, and draws out of view, as they are seen on every backend there is and
 * the software renderer: a field of meshes drawn as one looks as it does with each drawn
 * alone, and what the camera does not see still casts its shadow into view. */
#include "badger/light.h"
#include "badger/renderer.h"
#include "badger/window.h"
#include "engine_test.h"

#include "golden.h"
#include "tb_test.h"

#include <stdlib.h>
#include <string.h>

/* What a level may be off by, of 255: a rounding or two. */
#define NEAR 2

static tb_rhi_backend tb_test_backend = TB_RHI_BACKEND_D3D12;

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
    tb_mesh *cube;
    tb_mesh *floor;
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
    tb_mesh_destroy(opened->renderer, opened->cube);
    tb_mesh_destroy(opened->renderer, opened->floor);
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
    opened->window = golden_window(opened->system, "batches");
    opened->log = tb_engine_test_log("test.batches", hear, NULL);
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
    opened->cube = tb_mesh_create_shape(opened->renderer, TB_MESH_CUBE, 0);
    opened->floor = tb_mesh_create_shape(opened->renderer, TB_MESH_PLANE, 0);
    tb_renderer_set_quality(opened->renderer, &(tb_renderer_quality){.render_scale = 1.0f,
                                                                     .max_lights = 4,
                                                                     .shadow_size = 512,
                                                                     .shadow_distance = 40.0f});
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

/* Seen from above, and from ahead. */
static tb_camera camera_of(void)
{
    tb_camera camera = tb_camera_perspective(tb_radians(50.0f));

    camera.position = (tb_vec3){0, 6, 9};
    camera.orientation = tb_quat_from_axis_angle((tb_vec3){1, 0, 0}, -0.55f);
    return camera;
}

static void begin(screen *opened)
{
    const tb_camera camera = camera_of();

    tb_renderer_capture_next_frame(opened->renderer);
    TB_TEST_REQUIRE(tb_renderer_begin_frame(opened->renderer, &camera, (tb_vec4){0, 0, 0, 1}));
    tb_renderer_draw_mesh(opened->renderer, opened->floor, tb_mat4_scaling((tb_vec3){40, 1, 40}),
                          (tb_vec4){0.6f, 0.6f, 0.6f, 1});
}

/* A field of cubes, turned and stretched each its own way and every fourth turned over. With
 * `apart`, each is of a color no eye or screen tells from the others', and is drawn alone. */
static void field(screen *opened, bool apart)
{
    for (int index = 0; index < 35; index++)
    {
        const float turned = (float)index * 0.4f;
        const float tall = 0.5f + 0.1f * (float)(index % 5);
        const tb_vec3 at = {(float)(index % 7) * 1.5f - 4.5f, 0.5f,
                            (float)(index / 7) * 1.5f - 3.0f};
        const tb_mat4 shape =
            tb_mat4_mul(tb_mat4_rotation(tb_quat_from_axis_angle((tb_vec3){0, 1, 0}, turned)),
                        tb_mat4_scaling((tb_vec3){index % 4 == 0 ? -0.8f : 0.8f, tall, 0.6f}));
        const float shade = 0.5f + (apart ? (float)index * 1e-6f : 0.0f);
        tb_renderer_draw_mesh(opened->renderer, opened->cube,
                              tb_mat4_mul(tb_mat4_translation(at), shape),
                              (tb_vec4){shade, 0.3f, 0.2f, 1});
    }
}

static tb_light sun_to(tb_vec3 direction)
{
    return (tb_light){.kind = TB_LIGHT_DIRECTIONAL,
                      .color = {1, 1, 1},
                      .intensity = 1.0f,
                      .direction = direction,
                      .casts_shadow = true};
}

/* Draws put together show what each alone does, and so do their shadows. */
static void draws_put_together_look_as_each_alone_case(void)
{
    static uint8_t alone[GOLDEN_WIDTH * GOLDEN_HEIGHT * 4u];
    const tb_light sun = sun_to((tb_vec3){-0.5f, -1, -0.3f});
    const uint8_t *pixels = NULL;
    int most = 0;
    int cubes = 0;
    screen opened;

    open_screen(&opened);
    (void)tb_renderer_add_light(opened.renderer, &sun);
    begin(&opened);
    field(&opened, true);
    memcpy(alone, finish(&opened), sizeof(alone));
    begin(&opened);
    field(&opened, false);
    pixels = finish(&opened);
    for (size_t index = 0; index < sizeof(alone); index++)
    {
        const int off = abs((int)pixels[index] - (int)alone[index]);
        most = off > most ? off : most;
    }
    for (size_t index = 0; index < sizeof(alone); index += 4u)
    {
        cubes += pixels[index + 2u] > pixels[index] + 20;
    }
    TB_TEST_EXPECT_INT(most, <=, NEAR);
    TB_TEST_EXPECT_INT(cubes, >, 2000);
    close_screen(&opened);
}

/* A wall behind the camera is not seen, and its shadow on the floor before it is. */
static void what_is_out_of_view_casts_shadows_case(void)
{
    const size_t middle = (GOLDEN_HEIGHT / 2u * GOLDEN_WIDTH + GOLDEN_WIDTH / 2u) * 4u;
    const tb_light sun = sun_to((tb_vec3){0, -1, -1});
    const tb_mat4 wall = tb_mat4_mul(tb_mat4_translation((tb_vec3){0, 12, 12}),
                                     tb_mat4_scaling((tb_vec3){12, 8, 0.5f}));
    int lit = 0;
    int shaded = 0;
    screen opened;

    open_screen(&opened);
    (void)tb_renderer_add_light(opened.renderer, &sun);
    begin(&opened);
    lit = finish(&opened)[middle];
    begin(&opened);
    tb_renderer_draw_mesh(opened.renderer, opened.cube, wall, (tb_vec4){1, 1, 1, 1});
    shaded = finish(&opened)[middle];
    TB_TEST_EXPECT_INT(lit, >, shaded + 40);
    close_screen(&opened);
}

TB_TEST(batches_frame, draws_put_together_look_as_each_alone_on_d3d12)
{
    tb_test_backend = TB_RHI_BACKEND_D3D12;
    golden_skip_without_backend(tb_test_backend);
    draws_put_together_look_as_each_alone_case();
}

TB_TEST(batches_frame, draws_put_together_look_as_each_alone_on_d3d11)
{
    tb_test_backend = TB_RHI_BACKEND_D3D11;
    golden_skip_without_backend(tb_test_backend);
    draws_put_together_look_as_each_alone_case();
}

TB_TEST(batches_frame, draws_put_together_look_as_each_alone_on_opengl)
{
    tb_test_backend = TB_RHI_BACKEND_OPENGL;
    golden_skip_without_backend(tb_test_backend);
    draws_put_together_look_as_each_alone_case();
}

TB_TEST(batches_frame, draws_put_together_look_as_each_alone_on_vulkan)
{
    tb_test_backend = TB_RHI_BACKEND_VULKAN;
    golden_skip_without_backend(tb_test_backend);
    draws_put_together_look_as_each_alone_case();
}

TB_TEST(batches_frame, draws_put_together_look_as_each_alone_on_metal)
{
    tb_test_backend = TB_RHI_BACKEND_METAL;
    golden_skip_without_backend(tb_test_backend);
    draws_put_together_look_as_each_alone_case();
}

TB_TEST(batches_frame, draws_put_together_look_as_each_alone_on_software)
{
    tb_test_backend = TB_RHI_BACKEND_SOFTWARE;
    draws_put_together_look_as_each_alone_case();
}

TB_TEST(batches_frame, what_is_out_of_view_casts_shadows_on_d3d12)
{
    tb_test_backend = TB_RHI_BACKEND_D3D12;
    golden_skip_without_backend(tb_test_backend);
    what_is_out_of_view_casts_shadows_case();
}

TB_TEST(batches_frame, what_is_out_of_view_casts_shadows_on_d3d11)
{
    tb_test_backend = TB_RHI_BACKEND_D3D11;
    golden_skip_without_backend(tb_test_backend);
    what_is_out_of_view_casts_shadows_case();
}

TB_TEST(batches_frame, what_is_out_of_view_casts_shadows_on_opengl)
{
    tb_test_backend = TB_RHI_BACKEND_OPENGL;
    golden_skip_without_backend(tb_test_backend);
    what_is_out_of_view_casts_shadows_case();
}

TB_TEST(batches_frame, what_is_out_of_view_casts_shadows_on_vulkan)
{
    tb_test_backend = TB_RHI_BACKEND_VULKAN;
    golden_skip_without_backend(tb_test_backend);
    what_is_out_of_view_casts_shadows_case();
}

TB_TEST(batches_frame, what_is_out_of_view_casts_shadows_on_metal)
{
    tb_test_backend = TB_RHI_BACKEND_METAL;
    golden_skip_without_backend(tb_test_backend);
    what_is_out_of_view_casts_shadows_case();
}

TB_TEST(batches_frame, what_is_out_of_view_casts_shadows_on_software)
{
    tb_test_backend = TB_RHI_BACKEND_SOFTWARE;
    what_is_out_of_view_casts_shadows_case();
}
