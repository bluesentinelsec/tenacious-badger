/* The picture as numbers: what the output transform is given for a grade, what of it the
 * quality leaves out, and pictures between two. */
#include "badger/picture.h"
#include "render/renderer_internal.h"

#include "badger/test.h"

#define NEAR 1e-4f

static float luminance(tb_vec3 color)
{
    return 0.2126f * color.x + 0.7152f * color.y + 0.0722f * color.z;
}

/* A picture as it begins, and one that is all zeros, change no color. */
TB_TEST(picture, a_picture_of_nothing_changes_nothing)
{
    const tb_picture pictures[] = {TB_PICTURE_INIT, {.bloom = 0.0f}};
    const tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;

    for (size_t index = 0; index < TB_TEST_COUNT_OF(pictures); index++)
    {
        const tb_picture_grade grade = tb_picture_grade_of(&pictures[index], &quality, 1080, 7);
        TB_TEST_EXPECT_UINT(grade.graded, ==, 0);
        TB_TEST_EXPECT_FLOAT(grade.vignette, ==, 0.0f);
        TB_TEST_EXPECT_FLOAT(grade.grain, ==, 0.0f);
        TB_TEST_EXPECT_FLOAT(grade.fringe, ==, 0.0f);
        TB_TEST_EXPECT_FLOAT(grade.contrast, ==, 1.0f);
        TB_TEST_EXPECT_FLOAT(grade.saturation, ==, 1.0f);
        TB_TEST_EXPECT_FLOAT_NEAR(grade.balance.x, 1.0f, 0.001f);
        TB_TEST_EXPECT_FLOAT_NEAR(grade.balance.y, 1.0f, 0.001f);
        TB_TEST_EXPECT_FLOAT_NEAR(grade.balance.z, 1.0f, 0.001f);
        TB_TEST_EXPECT_UINT(grade.frame, ==, 7);
    }
}

/* Warm has more red and less blue, cold the other way, and a tint moves green against
 * both; a gray stays as bright as it was at any of them. */
TB_TEST(picture, a_balance_keeps_a_gray_as_bright)
{
    const tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;

    for (int step = -4; step <= 4; step++)
    {
        const float way = (float)step / 4.0f;
        const tb_vec3 heat =
            tb_picture_grade_of(TB_TEMPORARY(tb_picture, .temperature = way), &quality, 1080, 0)
                .balance;
        const tb_vec3 tint =
            tb_picture_grade_of(TB_TEMPORARY(tb_picture, .tint = way), &quality, 1080, 0).balance;
        TB_TEST_CONTEXT("at %d quarters", step);
        TB_TEST_EXPECT_FLOAT_NEAR(luminance(heat), 1.0f, NEAR);
        TB_TEST_EXPECT_FLOAT_NEAR(luminance(tint), 1.0f, NEAR);
        TB_TEST_EXPECT(heat.x > 0.0f && heat.y > 0.0f && heat.z > 0.0f);
        TB_TEST_EXPECT(tint.x > 0.0f && tint.y > 0.0f && tint.z > 0.0f);
        if (step != 0)
        {
            TB_TEST_EXPECT((heat.x > heat.z) == (step > 0));
            TB_TEST_EXPECT((tint.x > tint.y) == (step > 0));
            TB_TEST_EXPECT((tint.z > tint.y) == (step > 0));
        }
    }
}

/* Each part of a grade alone is enough for the transform to grade. */
TB_TEST(picture, any_part_of_a_grade_is_graded)
{
    const tb_picture pictures[] = {{.temperature = 0.1f},    {.tint = -0.1f},
                                   {.contrast = 0.1f},       {.saturation = -1.0f},
                                   {.shadows = {.z = 0.1f}}, {.highlights = {.x = -0.1f}}};
    const tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;

    for (size_t index = 0; index < TB_TEST_COUNT_OF(pictures); index++)
    {
        TB_TEST_CONTEXT("picture %d", (int)index);
        TB_TEST_EXPECT_UINT(tb_picture_grade_of(&pictures[index], &quality, 1080, 0).graded, ==, 1);
    }
}

/* The player has the last word on grain and on fringes, and a grain is as large to the
 * eye at any height of a picture. */
TB_TEST(picture, the_quality_takes_from_grain_and_fringes)
{
    const tb_picture picture = TB_PICTURE_FILM_INIT;
    tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
    tb_picture_grade grade = {0};

    grade = tb_picture_grade_of(&picture, &quality, 2160, 0);
    TB_TEST_EXPECT_FLOAT(grade.grain, ==, picture.film_grain);
    TB_TEST_EXPECT_FLOAT(grade.fringe, ==, picture.chromatic_aberration);
    TB_TEST_EXPECT_UINT(grade.grain_side, ==, 2);
    quality.film_grain = 0.5f;
    quality.chromatic_aberration = false;
    grade = tb_picture_grade_of(&picture, &quality, 720, 0);
    TB_TEST_EXPECT_FLOAT(grade.grain, ==, picture.film_grain * 0.5f);
    TB_TEST_EXPECT_FLOAT(grade.fringe, ==, 0.0f);
    TB_TEST_EXPECT_UINT(grade.grain_side, ==, 1);
}

/* A mix is the one, the other, and in every member halfway between. */
TB_TEST(picture, a_mix_goes_from_one_to_the_other)
{
    const tb_picture from = {0};
    const tb_picture to = {.bloom = 0.2f,
                           .bloom_width = 0.4f,
                           .aperture = 30.0f,
                           .focus = 5.0f,
                           .shutter = 0.02f,
                           .temperature = 0.6f,
                           .tint = -0.2f,
                           .contrast = 0.8f,
                           .saturation = -1.0f,
                           .shadows = {0.1f, 0.2f, 0.3f},
                           .highlights = {-0.1f, -0.2f, -0.3f},
                           .vignette = 0.5f,
                           .film_grain = 0.7f,
                           .chromatic_aberration = 0.9f};
    const tb_picture half = tb_picture_mix(&from, &to, 0.5f);
    const tb_picture whole = tb_picture_mix(&from, &to, 1.0f);

    TB_TEST_EXPECT_FLOAT_NEAR(half.bloom, 0.1f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(half.bloom_width, 0.2f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(half.aperture, 15.0f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(half.focus, 2.5f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(half.shutter, 0.01f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(half.temperature, 0.3f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(half.tint, -0.1f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(half.contrast, 0.4f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(half.saturation, -0.5f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(half.shadows.z, 0.15f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(half.highlights.y, -0.1f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(half.vignette, 0.25f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(half.film_grain, 0.35f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(half.chromatic_aberration, 0.45f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(whole.chromatic_aberration, 0.9f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_picture_mix(&from, &to, 0.0f).bloom, 0.0f, NEAR);
}

/* What is infinitely far is spread by 5.4 pixels each way of 1080 lines by a lens open for
 * 20 mm and focused a meter away, where the view is as high as twice its distance; by twice
 * as many where the lens is as much wider, the view as much narrower, or the picture as much
 * finer; and by none where the lens is a point. */
TB_TEST(picture, a_lens_spreads_by_its_opening)
{
    TB_TEST_EXPECT_FLOAT_NEAR(tb_lens_spread(20.0f, 1.0f, 1080.0f), 5.4f, 0.001f);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_lens_spread(40.0f, 1.0f, 1080.0f), 10.8f, 0.001f);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_lens_spread(20.0f, 2.0f, 1080.0f), 10.8f, 0.001f);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_lens_spread(20.0f, 1.0f, 2160.0f), 10.8f, 0.001f);
    TB_TEST_EXPECT_FLOAT(tb_lens_spread(0.0f, 1.0f, 1080.0f), ==, 0.0f);
}

/* A shutter spans fewer frames the longer each takes, and no more of them than one frame's
 * motion can speak for; a frame of no time has no motion to spread. */
TB_TEST(picture, a_shutter_is_open_for_so_many_frames)
{
    TB_TEST_EXPECT_FLOAT_NEAR(tb_motion_blur_frames(1.0f / 60.0f, 1.0 / 60.0), 1.0f, NEAR);
    TB_TEST_EXPECT_FLOAT_NEAR(tb_motion_blur_frames(1.0f / 60.0f, 1.0 / 30.0), 0.5f, NEAR);
    TB_TEST_EXPECT_FLOAT(tb_motion_blur_frames(0.1f, 0.001), ==, 4.0f);
    TB_TEST_EXPECT_FLOAT(tb_motion_blur_frames(0.0f, 0.016), ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(tb_motion_blur_frames(0.1f, 0.0), ==, 0.0f);
}

/* A way is as long a part of the picture at any resolution, but for the smallest. */
TB_TEST(picture, a_tile_grows_with_the_picture)
{
    TB_TEST_EXPECT_UINT(tb_motion_blur_tile(2160), ==, 72);
    TB_TEST_EXPECT_UINT(tb_motion_blur_tile(1080), ==, 36);
    TB_TEST_EXPECT_UINT(tb_motion_blur_tile(100), ==, 8);
}
