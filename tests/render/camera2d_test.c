/* badger/camera2d.h says which part of a world is on the screen. A camera
 * that maps a point one way and not back puts the mouse beside what it
 * points at; one that follows by the frame speeds up at a high frame rate;
 * one that shakes from a clock breaks a replay. These cases need no
 * renderer: a camera is a value, and its views and points are arithmetic. */
#include "badger/camera2d.h"

#include "badger/test.h"

#include <math.h>
#include <string.h>

#define TOLERANCE 1e-4f

/* A camera over a design of 320 by 180, at twice the world's size. */
static tb_camera2d make_camera(void)
{
    const tb_camera2d camera = {
        .position = {100.0f, 50.0f}, .zoom = 2.0f, .viewport = {0.0f, 0.0f, 320.0f, 180.0f}};

    return camera;
}

/* ---------------------------------------------------------------------------
 * The camera itself.
 * ------------------------------------------------------------------------- */

/* Its position is shown at the viewport's middle, a unit of the world is
 * `zoom` units of the screen, and a point goes to the screen and back. */
TB_TEST(camera2d, a_point_goes_to_the_screen_and_back)
{
    tb_camera2d camera = make_camera();
    tb_vec2 screen = tb_camera2d_to_screen(&camera, TB_LITERAL(tb_vec2){100.0f, 50.0f});

    TB_TEST_EXPECT_FLOAT(screen.x, ==, 160.0f);
    TB_TEST_EXPECT_FLOAT(screen.y, ==, 90.0f);
    screen = tb_camera2d_to_screen(&camera, TB_LITERAL(tb_vec2){110.0f, 45.0f});
    TB_TEST_EXPECT_FLOAT(screen.x, ==, 180.0f);
    TB_TEST_EXPECT_FLOAT(screen.y, ==, 80.0f);
    tb_vec2 world = tb_camera2d_to_world(&camera, TB_LITERAL(tb_vec2){0.0f, 0.0f});
    TB_TEST_EXPECT_FLOAT(world.x, ==, 20.0f);
    TB_TEST_EXPECT_FLOAT(world.y, ==, 5.0f);

    /* A zoom of zero, as a zeroed camera has, is one; an offset moves what
     * is shown; a viewport elsewhere moves its middle. */
    camera.zoom = 0.0f;
    camera.offset = TB_LITERAL(tb_vec2){3.0f, -2.0f};
    camera.viewport = TB_LITERAL(tb_canvas_rect){160.0f, 0.0f, 160.0f, 180.0f};
    screen = tb_camera2d_to_screen(&camera, TB_LITERAL(tb_vec2){101.0f, 50.0f});
    TB_TEST_EXPECT_FLOAT(screen.x, ==, 244.0f);
    TB_TEST_EXPECT_FLOAT(screen.y, ==, 88.0f);

    /* Turned a quarter clockwise, what was to the right of the camera is
     * above it; and any camera maps a point there and back. */
    camera = make_camera();
    camera.rotation = TB_PI * 0.5f;
    screen = tb_camera2d_to_screen(&camera, TB_LITERAL(tb_vec2){110.0f, 50.0f});
    TB_TEST_EXPECT_FLOAT_NEAR(screen.x, 160.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(screen.y, 70.0f, TOLERANCE);
    for (size_t round = 0; round < 500; round++)
    {
        const tb_camera2d any = {.position = {(float)tb_test_random_between(-500, 500),
                                              (float)tb_test_random_between(-500, 500)},
                                 .zoom = 0.25f + (float)tb_test_random_below(16) * 0.25f,
                                 .rotation = (float)tb_test_random_between(-314, 314) / 100.0f,
                                 .viewport = {(float)tb_test_random_below(100),
                                              (float)tb_test_random_below(100),
                                              1.0f + (float)tb_test_random_below(640),
                                              1.0f + (float)tb_test_random_below(360)},
                                 .offset = {(float)tb_test_random_between(-20, 20),
                                            (float)tb_test_random_between(-20, 20)}};
        const tb_vec2 point = {(float)tb_test_random_between(-800, 800),
                               (float)tb_test_random_between(-800, 800)};

        TB_TEST_CONTEXT("round %zu", round);
        world = tb_camera2d_to_world(&any, tb_camera2d_to_screen(&any, point));
        TB_TEST_EXPECT_FLOAT_NEAR(world.x, point.x, 0.01f);
        TB_TEST_EXPECT_FLOAT_NEAR(world.y, point.y, 0.01f);
    }
}

/* The view made from a camera draws a point of the world on the pixel the
 * camera says, in a base view of any scale, and clips to the viewport's
 * pixels within the base's own. */
TB_TEST(camera2d, its_view_draws_the_world_where_the_camera_says)
{
    tb_camera2d camera = make_camera();
    /* The design at three pixels a unit, 10 pixels in, clipped to itself. */
    const tb_canvas_view base = {
        .origin = {10.0f, 20.0f}, .scale = 3.0f, .clip = {10, 20, 960, 540}};
    tb_canvas_view view = tb_camera2d_view(&camera, &base);

    TB_TEST_EXPECT_FLOAT(view.scale, ==, 6.0f);
    const tb_vec2 points[] = {{100.0f, 50.0f}, {20.0f, 5.0f}, {137.5f, 81.25f}};
    for (size_t index = 0; index < TB_TEST_COUNT_OF(points); index++)
    {
        const tb_vec2 through_view = tb_canvas_view_to_pixels(&view, points[index]);
        const tb_vec2 through_camera =
            tb_canvas_view_to_pixels(&base, tb_camera2d_to_screen(&camera, points[index]));

        TB_TEST_CONTEXT("point %zu", index);
        TB_TEST_EXPECT_FLOAT_NEAR(through_view.x, through_camera.x, TOLERANCE);
        TB_TEST_EXPECT_FLOAT_NEAR(through_view.y, through_camera.y, TOLERANCE);
    }
    TB_TEST_EXPECT_INT(view.clip.x, ==, 10);
    TB_TEST_EXPECT_INT(view.clip.y, ==, 20);
    TB_TEST_EXPECT_UINT(view.clip.width, ==, 960);
    TB_TEST_EXPECT_UINT(view.clip.height, ==, 540);

    /* The right half of the screen, for a second player. */
    camera.viewport = TB_LITERAL(tb_canvas_rect){160.0f, 0.0f, 160.0f, 180.0f};
    view = tb_camera2d_view(&camera, &base);
    TB_TEST_EXPECT_INT(view.clip.x, ==, 490);
    TB_TEST_EXPECT_UINT(view.clip.width, ==, 480);
    TB_TEST_EXPECT_FLOAT(tb_canvas_view_to_pixels(&view, camera.position).x, ==, 730.0f);

    /* A viewport past the base's clip is cut to it; one wholly outside
     * draws nothing, and never the whole target, as a clip of no size
     * would. */
    camera.viewport = TB_LITERAL(tb_canvas_rect){300.0f, 170.0f, 100.0f, 100.0f};
    view = tb_camera2d_view(&camera, &base);
    TB_TEST_EXPECT_INT(view.clip.x, ==, 910);
    TB_TEST_EXPECT_UINT(view.clip.width, ==, 60);
    TB_TEST_EXPECT_UINT(view.clip.height, ==, 30);
    camera.viewport = TB_LITERAL(tb_canvas_rect){900.0f, 0.0f, 100.0f, 100.0f};
    view = tb_camera2d_view(&camera, &base);
    TB_TEST_EXPECT(view.clip.width > 0 && view.clip.x < 0);

    /* A viewport of no size clips as the base does; a stretched base
     * stretches the world with it. */
    camera.viewport = TB_LITERAL(tb_canvas_rect){0};
    view = tb_camera2d_view(&camera, &base);
    TB_TEST_EXPECT_UINT(view.clip.width, ==, 960);
    const tb_canvas_view stretched = {.scale = 1.0f, .stretch = {2.0f, 1.0f}};
    view = tb_camera2d_view(&camera, &stretched);
    TB_TEST_EXPECT_FLOAT(view.stretch.x, ==, 4.0f);
    TB_TEST_EXPECT_FLOAT(view.stretch.y, ==, 2.0f);
    TB_TEST_EXPECT_FLOAT(tb_canvas_view_to_pixels(&view, TB_LITERAL(tb_vec2){101.0f, 50.0f}).x, ==,
                         4.0f);
}

/* A camera that is turned draws its sprites one by one: placed, scaled and
 * turned against it. */
TB_TEST(camera2d, a_sprite_of_the_world_is_placed_as_the_camera_sees_it)
{
    tb_camera2d camera = make_camera();
    const tb_canvas_sprite crate = {.source = {0, 0, 16, 8},
                                    .position = {110.0f, 45.0f},
                                    .pivot = {0.5f, 0.5f},
                                    .rotation = 0.25f,
                                    .tint = {1, 1, 1, 1}};

    camera.rotation = 1.0f;
    tb_canvas_sprite shown = tb_camera2d_sprite(&camera, &crate);
    const tb_vec2 expected = tb_camera2d_to_screen(&camera, crate.position);
    TB_TEST_EXPECT_FLOAT(shown.position.x, ==, expected.x);
    TB_TEST_EXPECT_FLOAT(shown.position.y, ==, expected.y);
    /* No size given: its source's texels, twice as large. */
    TB_TEST_EXPECT_FLOAT(shown.size.x, ==, 32.0f);
    TB_TEST_EXPECT_FLOAT(shown.size.y, ==, 16.0f);
    TB_TEST_EXPECT_FLOAT(shown.rotation, ==, -0.75f);
    TB_TEST_EXPECT_FLOAT(shown.pivot.x, ==, 0.5f);

    /* A size of its own, mirrored; and a solid color of one unit. */
    tb_canvas_sprite other = crate;
    other.size = TB_LITERAL(tb_vec2){-10.0f, 4.0f};
    shown = tb_camera2d_sprite(&camera, &other);
    TB_TEST_EXPECT_FLOAT(shown.size.x, ==, -20.0f);
    TB_TEST_EXPECT_FLOAT(shown.size.y, ==, 8.0f);
    other = TB_LITERAL(tb_canvas_sprite){.position = {100.0f, 50.0f}, .tint = {1, 0, 0, 1}};
    shown = tb_camera2d_sprite(&camera, &other);
    TB_TEST_EXPECT_FLOAT(shown.size.x, ==, 2.0f);
}

/* What a camera shows, to draw no more than that. */
TB_TEST(camera2d, it_says_which_rectangle_of_the_world_it_shows)
{
    tb_camera2d camera = make_camera();
    tb_canvas_rect bounds = tb_camera2d_bounds(&camera);

    TB_TEST_EXPECT_FLOAT(bounds.x, ==, 20.0f);
    TB_TEST_EXPECT_FLOAT(bounds.y, ==, 5.0f);
    TB_TEST_EXPECT_FLOAT(bounds.width, ==, 160.0f);
    TB_TEST_EXPECT_FLOAT(bounds.height, ==, 90.0f);
    /* An offset shows what is to the other side. */
    camera.offset = TB_LITERAL(tb_vec2){20.0f, 0.0f};
    bounds = tb_camera2d_bounds(&camera);
    TB_TEST_EXPECT_FLOAT(bounds.x, ==, 10.0f);
    /* Turned a quarter, it shows a rectangle as tall as it was wide. */
    camera.offset = TB_LITERAL(tb_vec2){0};
    camera.rotation = TB_PI * 0.5f;
    bounds = tb_camera2d_bounds(&camera);
    TB_TEST_EXPECT_FLOAT_NEAR(bounds.width, 90.0f, 0.001f);
    TB_TEST_EXPECT_FLOAT_NEAR(bounds.height, 160.0f, 0.001f);
    TB_TEST_EXPECT_FLOAT_NEAR(bounds.x, 55.0f, 0.001f);
}

/* ---------------------------------------------------------------------------
 * Following.
 * ------------------------------------------------------------------------- */

/* With nothing asked, the camera is on its target at once; with a dead
 * zone, it moves only as far as brings the target back inside it. */
TB_TEST(camera2d_follow, it_goes_to_the_target_and_leaves_it_room_in_a_dead_zone)
{
    tb_camera2d camera = make_camera();

    tb_camera2d_follow(&camera, TB_LITERAL(tb_vec2){300.0f, -40.0f}, NULL, 0.0);
    TB_TEST_EXPECT_FLOAT(camera.position.x, ==, 300.0f);
    TB_TEST_EXPECT_FLOAT(camera.position.y, ==, -40.0f);

    const tb_camera2d_follow_desc zone = {.dead_zone = {40.0f, 20.0f}};
    tb_camera2d_follow(&camera, TB_LITERAL(tb_vec2){315.0f, -48.0f}, &zone, 0.016);
    TB_TEST_EXPECT_FLOAT(camera.position.x, ==, 300.0f);
    TB_TEST_EXPECT_FLOAT(camera.position.y, ==, -40.0f);
    tb_camera2d_follow(&camera, TB_LITERAL(tb_vec2){330.0f, -55.0f}, &zone, 0.016);
    TB_TEST_EXPECT_FLOAT(camera.position.x, ==, 310.0f);
    TB_TEST_EXPECT_FLOAT(camera.position.y, ==, -45.0f);
    tb_camera2d_follow(&camera, TB_LITERAL(tb_vec2){250.0f, -45.0f}, &zone, 0.016);
    TB_TEST_EXPECT_FLOAT(camera.position.x, ==, 270.0f);
}

/* Smoothed, it closes half the distance every half life, and is in the
 * same place after a second however that second was divided. */
TB_TEST(camera2d_follow, it_moves_the_same_at_any_frame_rate)
{
    const tb_camera2d_follow_desc smooth = {.half_life = 0.25};
    const tb_vec2 target = {200.0f, -30.0f};
    tb_camera2d once = make_camera();
    tb_camera2d slow = make_camera();
    tb_camera2d fast = make_camera();

    tb_camera2d_follow(&once, target, &smooth, 0.25);
    TB_TEST_EXPECT_FLOAT_NEAR(once.position.x, 150.0f, TOLERANCE);
    TB_TEST_EXPECT_FLOAT_NEAR(once.position.y, 10.0f, TOLERANCE);
    tb_camera2d_follow(&once, target, &smooth, 0.75);
    for (size_t frame = 0; frame < 30; frame++)
    {
        tb_camera2d_follow(&slow, target, &smooth, 1.0 / 30.0);
    }
    for (size_t frame = 0; frame < 240; frame++)
    {
        tb_camera2d_follow(&fast, target, &smooth, 1.0 / 240.0);
    }
    TB_TEST_EXPECT_FLOAT_NEAR(once.position.x, 193.75f, 0.001f);
    TB_TEST_EXPECT_FLOAT_NEAR(slow.position.x, once.position.x, 0.01f);
    TB_TEST_EXPECT_FLOAT_NEAR(fast.position.x, once.position.x, 0.01f);
    TB_TEST_EXPECT_FLOAT_NEAR(fast.position.y, slow.position.y, 0.01f);

    /* No time moves nothing. */
    const tb_vec2 before = fast.position;
    tb_camera2d_follow(&fast, target, &smooth, 0.0);
    tb_camera2d_follow(&fast, target, &smooth, -1.0);
    TB_TEST_EXPECT_FLOAT(fast.position.x, ==, before.x);
}

/* A camera kept inside a level shows nothing past its edges; a level
 * smaller than the view is centered. */
TB_TEST(camera2d_follow, it_stays_inside_a_level)
{
    tb_camera2d camera = make_camera();
    const tb_canvas_rect level = {0.0f, 0.0f, 1000.0f, 60.0f};

    /* It shows 160 by 90 of the world: its position is from 80 to 920
     * across, and the level, 60 high, is centered down. */
    camera.position = TB_LITERAL(tb_vec2){10.0f, 500.0f};
    tb_camera2d_clamp(&camera, level);
    TB_TEST_EXPECT_FLOAT(camera.position.x, ==, 80.0f);
    TB_TEST_EXPECT_FLOAT(camera.position.y, ==, 30.0f);
    camera.position.x = 5000.0f;
    tb_camera2d_clamp(&camera, level);
    TB_TEST_EXPECT_FLOAT(camera.position.x, ==, 920.0f);
    camera.position.x = 400.0f;
    tb_camera2d_clamp(&camera, level);
    TB_TEST_EXPECT_FLOAT(camera.position.x, ==, 400.0f);
    const tb_canvas_rect shown = tb_camera2d_bounds(&camera);
    TB_TEST_EXPECT_FLOAT(shown.x, >=, level.x);
    TB_TEST_EXPECT_FLOAT(shown.x + shown.width, <=, level.x + level.width);
}

/* Snapped for pixel art, the world's whole units are on whole pixels, and
 * the camera moved by less than a pixel; the camera given keeps its
 * fractions. */
TB_TEST(camera2d_follow, it_is_snapped_to_whole_pixels_for_drawing)
{
    const tb_canvas_view base = {.origin = {7.0f, 3.0f}, .scale = 3.0f};

    for (size_t round = 0; round < 200; round++)
    {
        tb_camera2d camera = make_camera();
        camera.position =
            TB_LITERAL(tb_vec2){(float)tb_test_random_between(-90000, 90000) / 317.0f,
                                (float)tb_test_random_between(-90000, 90000) / 291.0f};
        camera.offset = TB_LITERAL(tb_vec2){(float)tb_test_random_between(-500, 500) / 37.0f, 0.0f};
        camera.viewport.width = 321.0f;
        const tb_camera2d before = camera;
        const tb_camera2d snapped = tb_camera2d_snapped(&camera, base.scale);
        const tb_canvas_view view = tb_camera2d_view(&snapped, &base);
        const tb_vec2 pixel = tb_canvas_view_to_pixels(&view, TB_LITERAL(tb_vec2){12.0f, -7.0f});

        TB_TEST_CONTEXT("round %zu", round);
        TB_TEST_EXPECT_FLOAT_NEAR(pixel.x, roundf(pixel.x), 0.01f);
        TB_TEST_EXPECT_FLOAT_NEAR(pixel.y, roundf(pixel.y), 0.01f);
        /* A pixel is a sixth of a unit of the world here. */
        TB_TEST_EXPECT_FLOAT(fabsf(snapped.position.x - camera.position.x), <=,
                             0.5f / 6.0f + 0.001f);
        TB_TEST_EXPECT_FLOAT(fabsf(snapped.position.y - camera.position.y), <=,
                             0.5f / 6.0f + 0.001f);
        TB_TEST_EXPECT(memcmp(&camera, &before, sizeof(camera)) == 0);
    }
}

/* ---------------------------------------------------------------------------
 * Shaking.
 * ------------------------------------------------------------------------- */

/* A shake moves the camera no farther than its amplitude, less and less,
 * and not at all once its time is up; a zeroed one is no shake. */
TB_TEST(camera2d_shake, it_jitters_within_its_amplitude_and_dies_away)
{
    tb_camera2d_shake shake = {0};
    float early = 0.0f;
    float late = 0.0f;

    TB_TEST_EXPECT(!tb_camera2d_shake_active(&shake));
    TB_TEST_EXPECT_FLOAT(tb_vec2_length(tb_camera2d_shake_offset(&shake)), ==, 0.0f);
    tb_camera2d_shake_start(&shake, 42, 8.0f, 0.5);
    TB_TEST_EXPECT(tb_camera2d_shake_active(&shake));
    /* Ticks of a 64th of a second add up exactly: half a second is 32. */
    for (size_t tick = 0; tick < 64; tick++)
    {
        const tb_vec2 offset = tb_camera2d_shake_offset(&shake);
        const float farthest = fmaxf(fabsf(offset.x), fabsf(offset.y));

        TB_TEST_CONTEXT("tick %zu", tick);
        TB_TEST_EXPECT_FLOAT(farthest, <=, 8.0f);
        if (tick < 10)
        {
            early = fmaxf(early, farthest);
        }
        if (tick >= 22 && tick < 32)
        {
            late = fmaxf(late, farthest);
        }
        if (tick >= 32)
        {
            TB_TEST_EXPECT_FLOAT(farthest, ==, 0.0f);
            TB_TEST_EXPECT(!tb_camera2d_shake_active(&shake));
        }
        tb_camera2d_shake_advance(&shake, 1.0 / 64.0);
    }
    TB_TEST_EXPECT_FLOAT(early, >, 1.0f);
    TB_TEST_EXPECT_FLOAT(late, <, early);
    TB_TEST_EXPECT_FLOAT(late, <=, 8.0f * 0.32f * 0.32f);

    /* A shake of no length never starts. */
    tb_camera2d_shake_start(&shake, 42, 8.0f, 0.0);
    TB_TEST_EXPECT(!tb_camera2d_shake_active(&shake));
}

/* What a replay needs: the same seed and the same time give the same
 * offset to the last bit, however the time was divided; another seed
 * shakes another way. */
TB_TEST(camera2d_shake, the_same_seed_and_time_shake_the_same)
{
    tb_camera2d_shake first = {0};
    tb_camera2d_shake second = {0};
    tb_camera2d_shake other = {0};
    size_t differing = 0;

    tb_camera2d_shake_start(&first, 0xbadbadu, 6.0f, 2.0);
    tb_camera2d_shake_start(&second, 0xbadbadu, 6.0f, 2.0);
    tb_camera2d_shake_start(&other, 0xbadbaeu, 6.0f, 2.0);
    for (size_t tick = 0; tick < 100; tick++)
    {
        tb_camera2d_shake_advance(&first, 1.0 / 64.0);
        /* The second gets the same time in four parts, and a pause. */
        for (size_t part = 0; part < 4; part++)
        {
            tb_camera2d_shake_advance(&second, 1.0 / 256.0);
        }
        tb_camera2d_shake_advance(&second, 0.0);
        tb_camera2d_shake_advance(&other, 1.0 / 64.0);
        const tb_vec2 a = tb_camera2d_shake_offset(&first);
        const tb_vec2 b = tb_camera2d_shake_offset(&second);
        const tb_vec2 c = tb_camera2d_shake_offset(&other);

        TB_TEST_CONTEXT("tick %zu", tick);
        TB_TEST_EXPECT(memcmp(&a, &b, sizeof(a)) == 0);
        if (a.x != c.x)
        {
            differing++;
        }
    }
    TB_TEST_EXPECT_UINT(differing, >, 90);

    /* A slower shake changes direction less often: between two of its
     * steps it glides, and is never still. */
    tb_camera2d_shake slow = {.seed = 7, .amplitude = 4.0f, .frequency = 2.0f, .seconds = 10.0};
    tb_camera2d_shake_advance(&slow, 0.1);
    const tb_vec2 at_tenth = tb_camera2d_shake_offset(&slow);
    tb_camera2d_shake_advance(&slow, 0.1);
    const tb_vec2 at_fifth = tb_camera2d_shake_offset(&slow);
    TB_TEST_EXPECT(at_tenth.x != at_fifth.x || at_tenth.y != at_fifth.y);
    TB_TEST_EXPECT_FLOAT(tb_vec2_distance(at_tenth, at_fifth), <, 8.0f);
}
