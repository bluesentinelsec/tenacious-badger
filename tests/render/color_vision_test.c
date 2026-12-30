/* The correction of colors for a player's vision (src/render/color_vision.c): what it
 * leaves alone, and that it parts what they could not tell apart. */
#include "badger/test.h"

#include "render/renderer_internal.h"

#include <math.h>

static const tb_color_vision corrected[] = {
    TB_COLOR_VISION_PROTANOPIA, TB_COLOR_VISION_DEUTERANOPIA, TB_COLOR_VISION_TRITANOPIA};

static float row_of(const tb_color_correction *correction, size_t row, const float color[3])
{
    const float *const by = correction->rows[row];

    return by[0] * color[0] + by[1] * color[1] + by[2] * color[2];
}

TB_TEST(color_vision, full_vision_and_no_strength_ask_for_nothing)
{
    tb_color_correction correction = TB_ZERO;

    tb_color_vision_correction(TB_COLOR_VISION_FULL, 1.0f, &correction);
    TB_TEST_EXPECT_FLOAT(correction.rows[0][3], ==, 0.0f);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(corrected); index++)
    {
        tb_color_vision_correction(corrected[index], 0.0f, &correction);
        TB_TEST_EXPECT_FLOAT(correction.rows[0][3], ==, 0.0f);
        for (size_t row = 0; row < 3; row++)
        {
            for (size_t column = 0; column < 3; column++)
            {
                TB_TEST_EXPECT_FLOAT(correction.rows[row][column], ==, row == column ? 1.0f : 0.0f);
            }
        }
    }
}

/* Text and all else in gray looks to a corrected player as its artist drew it. */
TB_TEST(color_vision, grays_stay_as_they_are)
{
    static const float gray[3] = {0.4f, 0.4f, 0.4f};
    tb_color_correction correction = TB_ZERO;

    for (size_t index = 0; index < TB_TEST_COUNT_OF(corrected); index++)
    {
        TB_TEST_CONTEXT("vision %d", (int)corrected[index]);
        tb_color_vision_correction(corrected[index], 1.0f, &correction);
        TB_TEST_EXPECT_FLOAT(correction.rows[0][3], ==, 1.0f);
        for (size_t row = 0; row < 3; row++)
        {
            TB_TEST_EXPECT_FLOAT_NEAR(row_of(&correction, row, gray), 0.4f, 1e-4f);
        }
    }
}

/* Who does not tell red from green sees blue: a red and a green as bright as each other to
 * them, with no blue in either, differ in blue once corrected, and more the stronger it is. */
TB_TEST(color_vision, red_and_green_come_to_differ_in_blue)
{
    static const float red[3] = {0.6f, 0.0f, 0.0f};
    static const float green[3] = {0.0f, 0.3f, 0.0f};
    tb_color_correction half = TB_ZERO;
    tb_color_correction whole = TB_ZERO;

    for (size_t index = 0; index < 2; index++)
    {
        TB_TEST_CONTEXT("vision %d", (int)corrected[index]);
        tb_color_vision_correction(corrected[index], 0.5f, &half);
        tb_color_vision_correction(corrected[index], 1.0f, &whole);
        const float some = row_of(&half, 2, red) - row_of(&half, 2, green);
        const float all = row_of(&whole, 2, red) - row_of(&whole, 2, green);
        TB_TEST_EXPECT(some > 0.15f);
        TB_TEST_EXPECT(all > some * 1.9f);
    }
}

/* Who does not see blue is given it in red, and blue itself is left. */
TB_TEST(color_vision, blue_comes_to_be_seen_in_red)
{
    static const float blue[3] = {0.0f, 0.0f, 0.5f};
    tb_color_correction correction = TB_ZERO;

    tb_color_vision_correction(TB_COLOR_VISION_TRITANOPIA, 1.0f, &correction);
    TB_TEST_EXPECT(row_of(&correction, 0, blue) > 0.2f);
    TB_TEST_EXPECT_FLOAT_NEAR(row_of(&correction, 2, blue), 0.5f, 1e-6f);
}
