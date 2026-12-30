/* Bloom on the null backend: the picture that is set, the sizes light is spread in, and
 * that its passes run only while the picture asks for them and the quality lets it. */
#include "badger/picture.h"
#include "badger/renderer.h"
#include "badger/rhi.h"
#include "badger/window.h"
#include "render/renderer_internal.h"

#include "badger/test.h"

typedef struct screen
{
    tb_window_system *system;
    tb_window *window;
    tb_renderer *renderer;
} screen;

static void open_screen(screen *opened, tb_renderer_profile profile)
{
    tb_renderer_options options = {.profile = profile};

    *opened = TB_LITERAL(screen){0};
    if (tb_window_system_open(NULL, &opened->system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no windowing here");
    }
    TB_TEST_REQUIRE_UINT(
        tb_window_create(opened->system,
                         TB_TEMPORARY(tb_window_options, .title = "bloom", .width = 160,
                                      .height = 120, .fixed_size = true),
                         &opened->window, NULL),
        ==, TB_WINDOW_OK);
    options.window = opened->window;
    options.device.backend = TB_RHI_BACKEND_NULL;
    TB_TEST_REQUIRE_UINT(tb_renderer_create(&options, &opened->renderer, NULL), ==, TB_RHI_OK);
}

static void close_screen(screen *opened)
{
    tb_renderer_destroy(opened->renderer);
    tb_window_destroy(opened->window);
    tb_window_system_close(opened->system);
}

/* Draw a frame, and return whether it had bloom. */
static bool draw_blooms(tb_renderer *renderer)
{
    const tb_camera camera = tb_camera_perspective(tb_radians(60.0f));

    TB_TEST_REQUIRE(tb_renderer_begin_frame(renderer, &camera, TB_LITERAL(tb_vec4){0, 0, 0, 1}));
    TB_TEST_REQUIRE_UINT(tb_renderer_end_frame(renderer), ==, TB_RHI_OK);
    return tb_renderer_blooms(renderer);
}

/* A renderer begins with none, keeps what it is given, and NULL is what it began with. */
TB_TEST(bloom, a_picture_is_what_was_set)
{
    screen opened = {0};
    tb_picture picture = {.bloom = 1.0f};

    open_screen(&opened, TB_RENDERER_PROFILE_FULL);
    tb_renderer_picture_of(opened.renderer, &picture);
    TB_TEST_EXPECT_FLOAT(picture.bloom, ==, 0.0f);
    picture.bloom = 0.25f;
    picture.bloom_width = 0.5f;
    tb_renderer_set_picture(opened.renderer, &picture);
    picture = TB_LITERAL(tb_picture){0};
    tb_renderer_picture_of(opened.renderer, &picture);
    TB_TEST_EXPECT_FLOAT(picture.bloom, ==, 0.25f);
    TB_TEST_EXPECT_FLOAT(picture.bloom_width, ==, 0.5f);
    tb_renderer_set_picture(opened.renderer, NULL);
    tb_renderer_picture_of(opened.renderer, &picture);
    TB_TEST_EXPECT_FLOAT(picture.bloom, ==, 0.0f);
    close_screen(&opened);
}

/* A scene has bloom where its picture has a share for it and its quality lets it, and
 * never in the low profile. */
TB_TEST(bloom, a_frame_has_it_where_the_picture_and_the_quality_do)
{
    screen opened = {0};
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    const tb_picture picture = {.bloom = 0.1f, .bloom_width = 0.8f};

    open_screen(&opened, TB_RENDERER_PROFILE_FULL);
    TB_TEST_EXPECT(!draw_blooms(opened.renderer));
    tb_renderer_set_picture(opened.renderer, &picture);
    TB_TEST_EXPECT(draw_blooms(opened.renderer));
    quality.bloom = false;
    tb_renderer_set_quality(opened.renderer, &quality);
    TB_TEST_EXPECT(!draw_blooms(opened.renderer));
    close_screen(&opened);

    open_screen(&opened, TB_RENDERER_PROFILE_LOW);
    tb_renderer_set_picture(opened.renderer, &picture);
    TB_TEST_EXPECT(!draw_blooms(opened.renderer));
    close_screen(&opened);
}

/* Each level is half the one before, down to a few pixels, and a scene too small to
 * spread light over has none. */
TB_TEST(bloom, light_is_spread_in_levels_of_half_the_size)
{
    tb_bloom_size sizes[TB_BLOOM_LEVELS] = TB_ZERO;

    TB_TEST_EXPECT_UINT(tb_bloom_levels(1280, 800, sizes), ==, 6);
    TB_TEST_EXPECT_UINT(sizes[0].width, ==, 640);
    TB_TEST_EXPECT_UINT(sizes[0].height, ==, 400);
    TB_TEST_EXPECT_UINT(sizes[5].width, ==, 20);
    TB_TEST_EXPECT_UINT(sizes[5].height, ==, 12);
    TB_TEST_EXPECT_UINT(tb_bloom_levels(15360, 8640, sizes), ==, TB_BLOOM_LEVELS);
    TB_TEST_EXPECT_UINT(tb_bloom_levels(200, 15, sizes), ==, 0);
}
