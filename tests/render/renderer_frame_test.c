/* The renderer, on every backend: a mesh and debug lines land on the pixels they should.
 * */
#include "badger/log.h"
#include "badger/renderer.h"
#include "badger/window.h"

#include "badger/test.h"
#include "display_color.h"
#include "golden.h"

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
} screen;

/* A window and a renderer on it, or a skipped case where there is none. */
static void open_screen(screen *opened, tb_rhi_backend backend)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_renderer_options options = {0};

    *opened = TB_LITERAL(screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(opened->system,
                         TB_TEMPORARY(tb_window_options, .title = "renderer", .width = 160,
                                      .height = 120, .fixed_size = true),
                         &opened->window, NULL),
        ==, TB_WINDOW_OK);
    options.window = opened->window;
    options.log = golden_log();
    options.device = TB_LITERAL(tb_rhi_device_options){
        .backend = backend, .adapter = golden_adapter(), .validation = true};
    /* The full path at the output's resolution, without temporal
     * anti-aliasing, so that each pixel is the scene where the camera puts
     * it: WARP would take the low profile by itself. */
    options.profile = TB_RENDERER_PROFILE_FULL;
    if (tb_renderer_create(&options, &opened->renderer, &error) != TB_RHI_OK)
    {
        tb_window_destroy(opened->window);
        tb_window_system_close(opened->system);
        (void)tb_log_shutdown();
        TB_TEST_SKIP("no renderer: %s", error.message);
    }
    tb_renderer_set_quality(opened->renderer,
                            TB_TEMPORARY(tb_renderer_quality, .render_scale = 1.0f,
                                         .temporal_aa = false, .max_lights = 256,
                                         .reflections = true));
}

static void close_screen(screen *opened)
{
    tb_renderer_destroy(opened->renderer);
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
    (void)tb_log_shutdown();
}

/* Draw a frame: a red flat cube in the middle, a green line on top across
 * the top of the view, and a blue line hidden behind the cube. */
static void draw_frame(tb_renderer *renderer, tb_mesh *cube)
{
    tb_camera camera = tb_camera_perspective(tb_radians(60.0f));

    TB_TEST_REQUIRE(
        tb_camera_look_at(&camera, TB_LITERAL(tb_vec3){0, 0, 3}, TB_LITERAL(tb_vec3){0, 0, 0}));
    TB_TEST_REQUIRE(tb_renderer_begin_frame(renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    tb_renderer_draw_mesh_shaded(renderer, cube, tb_mat4_identity(),
                                 TB_LITERAL(tb_vec4){1, 0, 0, 1}, TB_MESH_FLAT);
    tb_renderer_draw_mesh(renderer, cube, tb_mat4_translation(TB_LITERAL(tb_vec3){100, 0, 0}),
                          TB_LITERAL(tb_vec4){1, 1, 1, 1});
    tb_debug_line(renderer, TB_LITERAL(tb_vec3){-5, 1.2f, 0}, TB_LITERAL(tb_vec3){5, 1.2f, 0},
                  TB_LITERAL(tb_vec4){0, 1, 0, 1}, TB_DEBUG_ON_TOP);
    tb_debug_line(renderer, TB_LITERAL(tb_vec3){-0.25f, 0, -2}, TB_LITERAL(tb_vec3){0.25f, 0, -2},
                  TB_LITERAL(tb_vec4){0, 0, 1, 1}, 0);
    tb_debug_box(renderer, tb_mat4_identity(), TB_LITERAL(tb_vec3){2, 2, 2},
                 TB_LITERAL(tb_vec4){1, 1, 0, 1}, 0);
    tb_debug_sphere(renderer, TB_LITERAL(tb_vec3){0, 0, 0}, 3.0f, TB_LITERAL(tb_vec4){1, 1, 1, 1},
                    0);
    tb_debug_grid(renderer, TB_LITERAL(tb_vec3){0, -3, 0}, 10.0f, 4,
                  TB_LITERAL(tb_vec4){0.5f, 0.5f, 0.5f, 1}, 0);
    tb_debug_axes(renderer, tb_mat4_translation(TB_LITERAL(tb_vec3){0, 0, 50}), 1.0f, 0);
    tb_debug_arrow(renderer, TB_LITERAL(tb_vec3){0, 0, 60}, TB_LITERAL(tb_vec3){0, 1, 60},
                   TB_LITERAL(tb_vec4){1, 1, 1, 1}, 0);
    tb_debug_arrow(renderer, TB_LITERAL(tb_vec3){0, 0, 60}, TB_LITERAL(tb_vec3){1, 0, 60},
                   TB_LITERAL(tb_vec4){1, 1, 1, 1}, 0);
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(renderer), ==, TB_RHI_OK);
}

static uint32_t pixel_at(const uint8_t *pixels, uint32_t width, uint32_t x, uint32_t y)
{
    const uint8_t *const bgra = &pixels[((size_t)y * width + x) * 4u];
    return (uint32_t)bgra[0] | (uint32_t)bgra[1] << 8 | (uint32_t)bgra[2] << 16 |
           (uint32_t)bgra[3] << 24;
}

/* A design twice as wide as it is tall, kept in the 4:3 window: the scene
 * is letterboxed to the window's width and half that height, centered, and
 * the bars above and below are the policy's color, as written; the cube is
 * in the middle of the viewport, and the clear color at its corner. */
static void the_scene_is_letterboxed_between_bars_case(void)
{
    screen opened = {0};
    tb_mesh *cube = NULL;
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;
    tb_viewport_policy policy = TB_VIEWPORT_POLICY_INIT;

    open_screen(&opened, golden_backend());
    policy.design_width = 320;
    policy.design_height = 160;
    policy.aspect = TB_VIEWPORT_ASPECT_KEEP;
    TB_TEST_REQUIRE(tb_viewport_parse_color("#204060", &policy.bar_color));
    tb_renderer_set_viewport_policy(opened.renderer, &policy, 0.0f);
    cube = tb_mesh_create_shape(opened.renderer, TB_MESH_CUBE, 0);
    tb_renderer_capture_next_frame(opened.renderer);
    draw_frame(opened.renderer, cube);
    pixels = tb_renderer_captured(opened.renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    const tb_viewport viewport = tb_renderer_viewport(opened.renderer);
    TB_TEST_REQUIRE_UINT(viewport.width, ==, width);
    TB_TEST_REQUIRE_UINT(viewport.height, ==, width / 2u);
    TB_TEST_REQUIRE_UINT(viewport.y, ==, (height - viewport.height) / 2u);
    TB_TEST_REQUIRE_UINT(viewport.y, >, 1u);
    const uint32_t top = viewport.y;
    const uint32_t bottom = viewport.y + viewport.height;
    /* The bars, every pixel of their first and last rows. */
    for (uint32_t x = 0; x < width; x++)
    {
        TB_TEST_REQUIRE_HEX(pixel_at(pixels, width, x, 0), ==, 0xFF204060u);
        TB_TEST_REQUIRE_HEX(pixel_at(pixels, width, x, top - 1u), ==, 0xFF204060u);
        TB_TEST_REQUIRE_HEX(pixel_at(pixels, width, x, bottom), ==, 0xFF204060u);
        TB_TEST_REQUIRE_HEX(pixel_at(pixels, width, x, height - 1u), ==, 0xFF204060u);
    }
    /* The scene: the cube in the middle, the clear color at the viewport's
     * corner. */
    TB_TEST_EXPECT_HEX(pixel_at(pixels, width, width / 2u, top + viewport.height / 2u), ==,
                       0xFF000000u | display_rgb(1, 0, 0));
    TB_TEST_EXPECT_HEX(pixel_at(pixels, width, 1, bottom - 2u), ==, 0xFF000000u);
    tb_mesh_destroy(opened.renderer, cube);
    close_screen(&opened);
}

TB_TEST(renderer_frame, the_scene_is_letterboxed_between_bars_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, the_scene_is_letterboxed_between_bars_case);
}

TB_TEST(renderer_frame, the_scene_is_letterboxed_between_bars_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, the_scene_is_letterboxed_between_bars_case);
}

TB_TEST(renderer_frame, the_scene_is_letterboxed_between_bars_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, the_scene_is_letterboxed_between_bars_case);
}

TB_TEST(renderer_frame, the_scene_is_letterboxed_between_bars_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, the_scene_is_letterboxed_between_bars_case);
}

TB_TEST(renderer_frame, the_scene_is_letterboxed_between_bars_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, the_scene_is_letterboxed_between_bars_case);
}

TB_TEST(renderer_frame, the_scene_is_letterboxed_between_bars_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, the_scene_is_letterboxed_between_bars_case);
}

/* On D3D12, the cube is red in the middle, as the output transform shows
 * it; the line on top is green over everything, as given, since lines are
 * drawn over the tone-mapped frame; and the corners are the clear color. */
static void a_mesh_and_lines_land_where_they_should_case(void)
{
    screen opened = {0};
    tb_mesh *cube = NULL;
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;
    tb_camera camera = tb_camera_perspective(tb_radians(60.0f));
    tb_vec4 clip = {0};
    uint32_t line_y = 0;

    open_screen(&opened, golden_backend());
    cube = tb_mesh_create_shape(opened.renderer, TB_MESH_CUBE, 0);
    tb_renderer_capture_next_frame(opened.renderer);
    draw_frame(opened.renderer, cube);
    pixels = tb_renderer_captured(opened.renderer, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    TB_TEST_EXPECT_HEX(pixel_at(pixels, width, width / 2, height / 2), ==,
                       0xFF000000u | display_rgb(1, 0, 0));
    TB_TEST_EXPECT_HEX(pixel_at(pixels, width, 1, height - 2), ==, 0xFF000000u);
    /* Where the line on top crosses the middle of the view. */
    TB_TEST_REQUIRE(
        tb_camera_look_at(&camera, TB_LITERAL(tb_vec3){0, 0, 3}, TB_LITERAL(tb_vec3){0, 0, 0}));
    clip = tb_mat4_transform(
        tb_mat4_mul(tb_camera_projection_of(&camera, (float)width / (float)height),
                    tb_camera_view(&camera)),
        TB_LITERAL(tb_vec4){0, 1.2f, 0, 1});
    line_y = (uint32_t)((1.0f - clip.y / clip.w) * 0.5f * (float)height);
    TB_TEST_EXPECT_HEX(pixel_at(pixels, width, width / 2, line_y) & 0xFF00FF00u, ==, 0xFF00FF00u);
    tb_mesh_destroy(opened.renderer, cube);
    close_screen(&opened);
}

TB_TEST(renderer_frame, a_mesh_and_lines_land_where_they_should_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, a_mesh_and_lines_land_where_they_should_case);
}

TB_TEST(renderer_frame, a_mesh_and_lines_land_where_they_should_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, a_mesh_and_lines_land_where_they_should_case);
}

TB_TEST(renderer_frame, a_mesh_and_lines_land_where_they_should_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL, a_mesh_and_lines_land_where_they_should_case);
}

TB_TEST(renderer_frame, a_mesh_and_lines_land_where_they_should_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN, a_mesh_and_lines_land_where_they_should_case);
}

TB_TEST(renderer_frame, a_mesh_and_lines_land_where_they_should_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, a_mesh_and_lines_land_where_they_should_case);
}

TB_TEST(renderer_frame, a_mesh_and_lines_land_where_they_should_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE, a_mesh_and_lines_land_where_they_should_case);
}

/* Red pixels of a capture in its columns from `left` up to `right`. */
static size_t red_pixels(const uint8_t *pixels, uint32_t width, uint32_t height, uint32_t left,
                         uint32_t right)
{
    const uint32_t red = 0xFF000000u | display_rgb(1, 0, 0);
    size_t count = 0;

    for (uint32_t y = 0; y < height; y++)
    {
        for (uint32_t x = left; x < right; x++)
        {
            count += pixel_at(pixels, width, x, y) == red ? 1u : 0u;
        }
    }
    return count;
}

/* Draw a frame of a cube on either side of the view, just inside the
 * horizontal edges of the design's 16:9 view of a 60 degree camera, and
 * keep its pixels. */
static const uint8_t *draw_edges(tb_renderer *renderer, tb_mesh *cube,
                                 tb_camera_axis_constraint constraint, uint32_t *width,
                                 uint32_t *height)
{
    /* Ten units ahead, the design's view is 10.26 units either side of the
     * middle (tan 30 degrees by 16:9); a 16:10 view that keeps the
     * vertical field of view, 9.24. The cubes, 0.8 wide and thin, so that
     * their sides do not reach past their faces, lie between. */
    const float distance = 10.0f;
    const float across = 9.75f;
    const tb_mat4 size = tb_mat4_scaling(TB_LITERAL(tb_vec3){0.8f, 0.8f, 0.05f});
    tb_camera camera = tb_camera_perspective(tb_radians(60.0f));

    camera.axis_constraint = constraint;
    tb_renderer_capture_next_frame(renderer);
    TB_TEST_REQUIRE(tb_renderer_begin_frame(renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    tb_renderer_draw_mesh_shaded(
        renderer, cube,
        tb_mat4_mul(tb_mat4_translation(TB_LITERAL(tb_vec3){-across, 0, -distance}), size),
        TB_LITERAL(tb_vec4){1, 0, 0, 1}, TB_MESH_FLAT);
    tb_renderer_draw_mesh_shaded(
        renderer, cube,
        tb_mat4_mul(tb_mat4_translation(TB_LITERAL(tb_vec3){across, 0, -distance}), size),
        TB_LITERAL(tb_vec4){1, 0, 0, 1}, TB_MESH_FLAT);
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(renderer), ==, TB_RHI_OK);
    return tb_renderer_captured(renderer, width, height);
}

/* A 16:9 design expanded on a 16:10 frame, the default policy: the camera
 * holds the whole design view, so a cube at its left and right edges is
 * still on screen; a camera that keeps its vertical field of view instead
 * crops the sides, and both are off it. */
static void expand_keeps_the_design_view_whole_on_a_taller_frame_case(void)
{
    screen opened = {0};
    tb_mesh *cube = NULL;
    const uint8_t *pixels = NULL;
    uint32_t width = 0;
    uint32_t height = 0;
    const tb_viewport_policy policy = TB_VIEWPORT_POLICY_INIT;

    open_screen(&opened, golden_backend());
    /* The player's 16:10 narrows any frame to that shape first, so the
     * viewport is 16:10 whatever size the window is given. */
    tb_renderer_set_viewport_policy(opened.renderer, &policy, 1.6f);
    cube = tb_mesh_create_shape(opened.renderer, TB_MESH_CUBE, 0);
    pixels = draw_edges(opened.renderer, cube, TB_CAMERA_AXIS_DESIGN, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    const tb_viewport viewport = tb_renderer_viewport(opened.renderer);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_viewport_aspect_of(&viewport), 1.6f, 0.02f);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_viewport_design_aspect(&viewport), 16.0f / 9.0f, 1e-4f);
    const uint32_t middle = viewport.x + viewport.width / 2u;
    const uint32_t right = viewport.x + viewport.width;
    TB_TEST_EXPECT_UINT(red_pixels(pixels, width, height, viewport.x, middle), >, 0u);
    TB_TEST_EXPECT_UINT(red_pixels(pixels, width, height, middle, right), >, 0u);

    pixels = draw_edges(opened.renderer, cube, TB_CAMERA_AXIS_VERTICAL, &width, &height);
    TB_TEST_REQUIRE(pixels != NULL);
    TB_TEST_EXPECT_UINT(red_pixels(pixels, width, height, 0, width), ==, 0u);
    tb_mesh_destroy(opened.renderer, cube);
    close_screen(&opened);
}

TB_TEST(renderer_frame, expand_keeps_the_design_view_whole_on_a_taller_frame_on_d3d12)
{
    golden_draw_on(TB_RHI_BACKEND_D3D12, expand_keeps_the_design_view_whole_on_a_taller_frame_case);
}

TB_TEST(renderer_frame, expand_keeps_the_design_view_whole_on_a_taller_frame_on_d3d11)
{
    golden_draw_on(TB_RHI_BACKEND_D3D11, expand_keeps_the_design_view_whole_on_a_taller_frame_case);
}

TB_TEST(renderer_frame, expand_keeps_the_design_view_whole_on_a_taller_frame_on_opengl)
{
    golden_draw_on(TB_RHI_BACKEND_OPENGL,
                   expand_keeps_the_design_view_whole_on_a_taller_frame_case);
}

TB_TEST(renderer_frame, expand_keeps_the_design_view_whole_on_a_taller_frame_on_vulkan)
{
    golden_draw_on(TB_RHI_BACKEND_VULKAN,
                   expand_keeps_the_design_view_whole_on_a_taller_frame_case);
}

TB_TEST(renderer_frame, expand_keeps_the_design_view_whole_on_a_taller_frame_on_metal)
{
    golden_draw_on(TB_RHI_BACKEND_METAL, expand_keeps_the_design_view_whole_on_a_taller_frame_case);
}

TB_TEST(renderer_frame, expand_keeps_the_design_view_whole_on_a_taller_frame_on_software)
{
    golden_draw_on(TB_RHI_BACKEND_SOFTWARE,
                   expand_keeps_the_design_view_whole_on_a_taller_frame_case);
}
