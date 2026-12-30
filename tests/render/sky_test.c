/* Skies on the null backend, which every platform runs: a procedural sky,
 * a cube map's, and none, through perspective and orthographic cameras; a
 * cube texture has six faces and its mip chain. */
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/material.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/sky.h"
#include "badger/str.h"
#include "badger/window.h"

#include "badger/test.h"

#include <string.h>

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
} screen;

/* A window and a renderer on the null backend, or a skipped case where
 * there is no windowing. */
static void open_screen(screen *opened)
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
                         TB_TEMPORARY(tb_window_options, .title = "sky", .width = 160,
                                      .height = 120, .fixed_size = true),
                         &opened->window, NULL),
        ==, TB_WINDOW_OK);
    options.window = opened->window;
    options.device = TB_LITERAL(tb_rhi_device_options){.backend = TB_RHI_BACKEND_NULL};
    TB_TEST_REQUIRE_UINT(tb_renderer_create(&options, &opened->renderer, &error), ==, TB_RHI_OK);
}

static void close_screen(screen *opened)
{
    tb_renderer_destroy(opened->renderer);
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

static void draw_frame(tb_renderer *renderer, const tb_camera *camera)
{
    TB_TEST_REQUIRE(tb_renderer_begin_frame(renderer, camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(renderer), ==, TB_RHI_OK);
}

/* A cube texture is six square faces, with the mip chain of one. */
TB_TEST(sky_texture, a_cube_texture_has_six_faces_and_a_mip_chain)
{
    screen opened = {0};
    const size_t size = (size_t)8 * 8 * 4u * 6u;
    uint8_t *pixels = NULL;
    tb_texture *cube = NULL;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t mips = 0;

    open_screen(&opened);
    pixels = (uint8_t *)tb_calloc(size, 1);
    cube = tb_texture_create_cube(
        opened.renderer, TB_TEMPORARY(tb_texture_desc, .width = 8, .height = 8), pixels, size);
    tb_texture_size(cube, &width, &height, &mips);
    TB_TEST_EXPECT_UINT(width, ==, 8);
    TB_TEST_EXPECT_UINT(height, ==, 8);
    TB_TEST_EXPECT_UINT(mips, ==, 4);
    tb_texture_destroy(opened.renderer, cube);
    tb_free(pixels);
    close_screen(&opened);
}

/* Frames draw under a procedural sky, a sunless one, a cube map's and
 * none, through a perspective camera and an orthographic one. */
TB_TEST(sky_frame, skies_draw_on_the_null_backend)
{
    screen opened = {0};
    const size_t size = (size_t)4 * 4 * 4u * 6u;
    uint8_t *pixels = NULL;
    tb_texture *cube = NULL;
    tb_sky sky = TB_SKY_PROCEDURAL_INIT;
    tb_camera perspective = tb_camera_perspective(tb_radians(70.0f));
    const tb_camera orthographic = tb_camera_orthographic(4.0f);

    open_screen(&opened);
    pixels = (uint8_t *)tb_calloc(size, 1);
    TB_TEST_REQUIRE(tb_camera_look_at(&perspective, TB_LITERAL(tb_vec3){0, 1, 4},
                                      TB_LITERAL(tb_vec3){0, 0, 0}));
    cube = tb_texture_create_cube(
        opened.renderer, TB_TEMPORARY(tb_texture_desc, .width = 4, .height = 4, .no_mipmaps = true),
        pixels, size);
    draw_frame(opened.renderer, &perspective);
    tb_renderer_set_sky(opened.renderer, &sky);
    draw_frame(opened.renderer, &perspective);
    draw_frame(opened.renderer, &orthographic);
    sky.sun_radius = 0.0f;
    tb_renderer_set_sky(opened.renderer, &sky);
    draw_frame(opened.renderer, &perspective);
    tb_renderer_set_sky(opened.renderer, TB_TEMPORARY(tb_sky, .kind = TB_SKY_CUBE, .cube = cube));
    draw_frame(opened.renderer, &perspective);
    tb_renderer_set_sky(opened.renderer, TB_TEMPORARY_ZERO(tb_sky));
    draw_frame(opened.renderer, &perspective);
    tb_renderer_set_sky(opened.renderer, NULL);
    draw_frame(opened.renderer, &perspective);
    tb_texture_destroy(opened.renderer, cube);
    tb_free(pixels);
    close_screen(&opened);
}

/* A camera's picture placed in a rectangle of the viewport: the renderer
 * says where as fractions of the viewport, draws the scene and its sky
 * through it, and goes back to the whole viewport when asked. */
TB_TEST(sky_frame, a_picture_in_a_rectangle_draws_under_a_sky)
{
    screen opened = {0};
    tb_sky sky = TB_SKY_PROCEDURAL_INIT;
    tb_camera perspective = tb_camera_perspective(tb_radians(70.0f));
    const tb_camera orthographic = tb_camera_orthographic(4.0f);

    open_screen(&opened);
    TB_TEST_REQUIRE(tb_camera_look_at(&perspective, TB_LITERAL(tb_vec3){0, 1, 4},
                                      TB_LITERAL(tb_vec3){0, 0, 0}));
    draw_frame(opened.renderer, &perspective);
    const tb_viewport viewport = tb_renderer_viewport(opened.renderer);
    tb_camera_rect rect = tb_renderer_camera_rect(opened.renderer);

    TB_TEST_EXPECT_FLOAT(rect.x, ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(rect.width, ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(rect.height, ==, 1.0f);
    /* The right half of the viewport, and its lower three quarters. */
    tb_renderer_set_camera_rect(opened.renderer, viewport.size.x * 0.5f, viewport.size.y * 0.25f,
                                viewport.size.x * 0.5f, viewport.size.y * 0.75f);
    rect = tb_renderer_camera_rect(opened.renderer);
    TB_TEST_EXPECT_FLOAT_NEAR(rect.x, 0.5f, 1e-5f);
    TB_TEST_EXPECT_FLOAT_NEAR(rect.y, 0.25f, 1e-5f);
    TB_TEST_EXPECT_FLOAT_NEAR(rect.width, 0.5f, 1e-5f);
    TB_TEST_EXPECT_FLOAT_NEAR(rect.height, 0.75f, 1e-5f);
    tb_renderer_set_sky(opened.renderer, &sky);
    draw_frame(opened.renderer, &perspective);
    draw_frame(opened.renderer, &orthographic);
    /* A rectangle of no size is the whole viewport again. */
    tb_renderer_set_camera_rect(opened.renderer, 10.0f, 10.0f, 0.0f, 20.0f);
    rect = tb_renderer_camera_rect(opened.renderer);
    TB_TEST_EXPECT_FLOAT(rect.x, ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(rect.width, ==, 1.0f);
    draw_frame(opened.renderer, &perspective);
    tb_renderer_set_sky(opened.renderer, NULL);
    close_screen(&opened);
}

/* A panorama of a dim sky and one pixel of sun is a cube of light and a
 * directional light; with the sun kept, a cube alone; and a file that is not
 * there is named. */
TB_TEST(sky_load, a_panorama_becomes_a_sky_and_its_sun)
{
    static char root[32768];
    static char path[33000];
    char file[1024] = {0};
    screen opened = {0};
    tb_sky_image image = TB_ZERO;
    tb_bitmap_error error = TB_ZERO;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t mips = 0;

    open_screen(&opened);
    size_t length =
        tb_fmt_buffer(file, sizeof(file), "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 8 +X 16\n");
    for (size_t pixel = 0; pixel < 128; pixel++)
    {
        /* The sun is in the second row, right of the middle. */
        const uint8_t texel[4] = {128, 128, 64, (uint8_t)(pixel == 28 ? 145 : 129)};
        memcpy(&file[length], texel, sizeof(texel));
        length += sizeof(texel);
    }
    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, root, sizeof(root)), ==,
                         TB_FS_OK);
    (void)tb_fmt_buffer(path, sizeof(path), "%s/sky.hdr", root);
    TB_TEST_REQUIRE_UINT(
        tb_fs_write_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, file, length), ==,
        TB_FS_OK);

    TB_TEST_REQUIRE_UINT(tb_sky_load(opened.renderer, NULL, path, NULL, &image, &error), ==,
                         TB_BITMAP_OK);
    TB_TEST_REQUIRE(image.has_sun);
    TB_TEST_EXPECT_UINT(image.sun.kind, ==, TB_LIGHT_DIRECTIONAL);
    TB_TEST_EXPECT(image.sun.casts_shadow);
    TB_TEST_EXPECT_FLOAT(image.sun.direction.y, <, -0.7f);
    TB_TEST_EXPECT_FLOAT(image.sun.direction.x, <, -0.1f);
    TB_TEST_EXPECT_FLOAT_NEAR(image.sun.color.x, 1.0f, 1e-3f);
    TB_TEST_EXPECT_FLOAT_NEAR(image.sun.color.z, 0.5f, 1e-3f);
    const float bright = image.sun.intensity;
    tb_texture_size(image.cube, &width, &height, &mips);
    TB_TEST_EXPECT_UINT(width, ==, 4);
    TB_TEST_EXPECT_UINT(mips, ==, 3);
    tb_renderer_set_sky(opened.renderer, &image.sky);
    const tb_camera camera = tb_camera_perspective(tb_radians(70.0f));
    draw_frame(opened.renderer, &camera);
    tb_renderer_set_sky(opened.renderer, NULL);
    tb_sky_unload(opened.renderer, &image);

    const tb_sky_load_options half = {.side = 8, .brightness = 0.5f};
    TB_TEST_REQUIRE_UINT(tb_sky_load(opened.renderer, NULL, path, &half, &image, &error), ==,
                         TB_BITMAP_OK);
    TB_TEST_EXPECT_FLOAT_NEAR(image.sun.intensity, bright * 0.5f, bright * 1e-3f);
    /* A quarter turn counterclockwise from above takes -Z to -X, and -X to
     * +Z: the sun goes round with the sky, as high as it was. */
    const tb_vec3 before = image.sun.direction;
    tb_sky_unload(opened.renderer, &image);
    const tb_sky_load_options turned = {.turn = TB_PI * 0.5f};
    TB_TEST_REQUIRE_UINT(tb_sky_load(opened.renderer, NULL, path, &turned, &image, &error), ==,
                         TB_BITMAP_OK);
    TB_TEST_EXPECT_FLOAT_NEAR(image.sun.direction.x, before.z, 1e-3f);
    TB_TEST_EXPECT_FLOAT_NEAR(image.sun.direction.y, before.y, 1e-3f);
    TB_TEST_EXPECT_FLOAT_NEAR(image.sun.direction.z, -before.x, 1e-3f);
    tb_sky_unload(opened.renderer, &image);
    const tb_sky_load_options kept = {.keep_sun = true};
    TB_TEST_REQUIRE_UINT(tb_sky_load(opened.renderer, NULL, path, &kept, &image, &error), ==,
                         TB_BITMAP_OK);
    TB_TEST_EXPECT(!image.has_sun);
    tb_sky_unload(opened.renderer, &image);

    (void)tb_fs_remove(TB_LITERAL(tb_path_view){path, tb_str_length(path)});
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){root, tb_str_length(root)});
    TB_TEST_EXPECT_UINT(tb_sky_load(opened.renderer, NULL, path, NULL, &image, &error), ==,
                        TB_BITMAP_NOT_FOUND);
    TB_TEST_EXPECT(image.cube == NULL);
    tb_sky_unload(opened.renderer, &image);
    close_screen(&opened);
}
