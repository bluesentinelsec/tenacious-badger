/* The correction of colors for a player who sees two kinds of color where others see
 * three (tb_renderer_quality::color_vision): what they cannot tell apart is moved into
 * what they can. */
#include "renderer_internal.h"

#include "badger/table.h"

/* What red, green and blue, in linear light, look like to each, a row for each of what is
 * seen (Machado, Oliveira and Fernandes, "A Physiologically-based Model for Simulation of
 * Color Vision Deficiency", 2009, at the full severity). Each row's sum is 1: grays are
 * seen as they are. */
static const float tb_color_vision_seen[TB_COLOR_VISION_COUNT][3][3] = {
    TB_ENTRY(TB_COLOR_VISION_FULL, {{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}}),
    TB_ENTRY(TB_COLOR_VISION_PROTANOPIA, {{0.152286f, 1.052583f, -0.204868f},
                                          {0.114503f, 0.786281f, 0.099216f},
                                          {-0.003882f, -0.048116f, 1.051998f}}),
    TB_ENTRY(TB_COLOR_VISION_DEUTERANOPIA, {{0.367322f, 0.860646f, -0.227968f},
                                            {0.280085f, 0.672501f, 0.047413f},
                                            {-0.011820f, 0.042940f, 0.968881f}}),
    TB_ENTRY(TB_COLOR_VISION_TRITANOPIA, {{1.255528f, -0.076749f, -0.178779f},
                                          {-0.078411f, 0.930809f, 0.147602f},
                                          {0.004733f, 0.691367f, 0.303900f}})};

/* Where what is not seen goes, a row for each of red, green and blue. Who does not tell
 * red from green sees blue and brightness, so red's part goes to green and blue; who does
 * not see blue is given it in red and green (Fidaner, Lin and Ozguven, "Analysis of Color
 * Blindness", 2005). */
static const float tb_color_vision_moved[TB_COLOR_VISION_COUNT][3][3] = {
    TB_ENTRY(TB_COLOR_VISION_FULL, {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}}),
    TB_ENTRY(TB_COLOR_VISION_PROTANOPIA,
             {{0.0f, 0.0f, 0.0f}, {0.7f, 1.0f, 0.0f}, {0.7f, 0.0f, 1.0f}}),
    TB_ENTRY(TB_COLOR_VISION_DEUTERANOPIA,
             {{0.0f, 0.0f, 0.0f}, {0.7f, 1.0f, 0.0f}, {0.7f, 0.0f, 1.0f}}),
    TB_ENTRY(TB_COLOR_VISION_TRITANOPIA,
             {{1.0f, 0.0f, 0.7f}, {0.0f, 1.0f, 0.7f}, {0.0f, 0.0f, 0.0f}})};

bool tb_renderer_corrects_colors(const tb_renderer *renderer)
{
    return renderer->quality.color_vision != TB_COLOR_VISION_FULL &&
           renderer->quality.color_vision_strength > 0.0f;
}

void tb_color_vision_correction(tb_color_vision vision, float strength,
                                tb_color_correction *correction)
{
    *correction = TB_LITERAL(tb_color_correction) TB_ZERO;
    for (size_t row = 0; row < 3; row++)
    {
        for (size_t column = 0; column < 3; column++)
        {
            float moved = 0.0f;
            for (size_t lost = 0; lost < 3; lost++)
            {
                const float whole = lost == column ? 1.0f : 0.0f;
                moved += tb_color_vision_moved[vision][row][lost] *
                         (whole - tb_color_vision_seen[vision][lost][column]);
            }
            correction->rows[row][column] = (row == column ? 1.0f : 0.0f) + strength * moved;
        }
    }
    correction->rows[0][3] = vision != TB_COLOR_VISION_FULL && strength > 0.0f ? 1.0f : 0.0f;
}
