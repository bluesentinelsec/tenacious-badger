/* The picture a renderer is asked for, and what of it the output transform does by a
 * color at a time: its grading, as numbers that are found once a frame. */
#include "renderer_internal.h"

#include "badger/assert.h"

#include <math.h>

/* The chromaticity of the white that a display shows, D65's. */
#define TB_WHITE_X 0.3127f
#define TB_WHITE_Y 0.3290f
/* How far a temperature of 1, and of -1, moves the white it is balanced for, and a tint
 * of 1 across that. */
#define TB_WARM_STEP 0.05f
#define TB_COOL_STEP 0.10f
#define TB_TINT_STEP 0.05f
/* Lines of the picture that a grain of film is as tall as one of. */
#define TB_GRAIN_LINES 1080u

void tb_renderer_set_frame_seconds(tb_renderer *renderer, float seconds)
{
    TB_ASSERT(renderer != NULL);
    TB_ASSERT_MSG(seconds >= 0.0f, "the seconds of a frame, or 0 to measure them");
    renderer->frame_seconds = seconds;
}

double tb_renderer_frame_seconds(const tb_renderer *renderer, uint64_t before, uint64_t now)
{
    return renderer->frame_seconds > 0.0f ? (double)renderer->frame_seconds
                                          : (double)(now - before) * 1e-9;
}

static bool tb_picture_within(float value, float least, float most)
{
    return value >= least && value <= most;
}

static bool tb_picture_tints(tb_vec3 tint)
{
    return tb_picture_within(tint.x, -1.0f, 1.0f) && tb_picture_within(tint.y, -1.0f, 1.0f) &&
           tb_picture_within(tint.z, -1.0f, 1.0f);
}

void tb_renderer_set_picture(tb_renderer *renderer, const tb_picture *picture)
{
    const tb_picture asked = picture != NULL ? *picture : (tb_picture)TB_PICTURE_INIT;

    TB_ASSERT(renderer != NULL);
    TB_ASSERT_MSG(tb_picture_within(asked.bloom, 0.0f, 1.0f) &&
                      tb_picture_within(asked.bloom_width, 0.0f, 1.0f),
                  "a bloom's share of the light and its width, each from 0 to 1");
    TB_ASSERT_MSG(tb_picture_within(asked.aperture, 0.0f, TB_PICTURE_MAX_APERTURE),
                  "an aperture from 0 to TB_PICTURE_MAX_APERTURE millimeters");
    TB_ASSERT_MSG(asked.aperture <= 0.0f || asked.focus > 0.0f,
                  "a focus of some meters, for a lens with an aperture");
    TB_ASSERT_MSG(tb_picture_within(asked.shutter, 0.0f, TB_PICTURE_MAX_SHUTTER),
                  "a shutter open from 0 to TB_PICTURE_MAX_SHUTTER seconds");
    TB_ASSERT_MSG(tb_picture_within(asked.temperature, -1.0f, 1.0f) &&
                      tb_picture_within(asked.tint, -1.0f, 1.0f) &&
                      tb_picture_within(asked.contrast, -1.0f, 1.0f) &&
                      tb_picture_within(asked.saturation, -1.0f, 1.0f),
                  "a temperature, a tint, a contrast and a saturation, each from -1 to 1");
    TB_ASSERT_MSG(tb_picture_tints(asked.shadows) && tb_picture_tints(asked.highlights),
                  "tints of the shadows and the highlights from -1 to 1");
    TB_ASSERT_MSG(tb_picture_within(asked.vignette, 0.0f, 1.0f) &&
                      tb_picture_within(asked.film_grain, 0.0f, 1.0f) &&
                      tb_picture_within(asked.chromatic_aberration, 0.0f, 1.0f),
                  "a vignette, a grain and an aberration, each from 0 to 1");
    renderer->picture = asked;
}

void tb_renderer_picture_of(const tb_renderer *renderer, tb_picture *picture)
{
    TB_ASSERT(renderer != NULL && picture != NULL);
    *picture = renderer->picture;
}

tb_picture tb_picture_mix(const tb_picture *from, const tb_picture *to, float share)
{
    TB_ASSERT(from != NULL && to != NULL);
    return (tb_picture){.bloom = tb_lerp(from->bloom, to->bloom, share),
                        .bloom_width = tb_lerp(from->bloom_width, to->bloom_width, share),
                        .aperture = tb_lerp(from->aperture, to->aperture, share),
                        .focus = tb_lerp(from->focus, to->focus, share),
                        .shutter = tb_lerp(from->shutter, to->shutter, share),
                        .temperature = tb_lerp(from->temperature, to->temperature, share),
                        .tint = tb_lerp(from->tint, to->tint, share),
                        .contrast = tb_lerp(from->contrast, to->contrast, share),
                        .saturation = tb_lerp(from->saturation, to->saturation, share),
                        .shadows = tb_vec3_lerp(from->shadows, to->shadows, share),
                        .highlights = tb_vec3_lerp(from->highlights, to->highlights, share),
                        .vignette = tb_lerp(from->vignette, to->vignette, share),
                        .film_grain = tb_lerp(from->film_grain, to->film_grain, share),
                        .chromatic_aberration =
                            tb_lerp(from->chromatic_aberration, to->chromatic_aberration, share)};
}

/* What each of red, green and blue is multiplied by for a temperature and a tint: the
 * light of the display's white over that of another white, along the colors of daylight
 * for the temperature (CIE 015) and across them for the tint. It leaves a gray as bright
 * as it was. */
static tb_vec3 tb_picture_balance(float temperature, float tint)
{
    const float x = TB_WHITE_X - temperature * (temperature > 0.0f ? TB_WARM_STEP : TB_COOL_STEP);
    const float y = TB_WHITE_Y + 2.87f * (x - TB_WHITE_X) -
                    3.0f * (x * x - TB_WHITE_X * TB_WHITE_X) + tint * TB_TINT_STEP;
    const float wide = x / y;
    const float deep = (1.0f - x - y) / y;
    const tb_vec3 white = {3.2404542f * wide - 1.5371385f - 0.4985314f * deep,
                           -0.9692660f * wide + 1.8760108f + 0.0415560f * deep,
                           0.0556434f * wide - 0.2040259f + 1.0572252f * deep};
    const tb_vec3 gain = {1.0f / white.x, 1.0f / white.y, 1.0f / white.z};
    const float bright = 0.2126f * gain.x + 0.7152f * gain.y + 0.0722f * gain.z;

    return tb_vec3_scale(gain, 1.0f / bright);
}

tb_picture_grade tb_picture_grade_of(const tb_picture *picture, const tb_renderer_quality *quality,
                                     uint32_t height, uint32_t frame)
{
    const bool graded = picture->temperature != 0.0f || picture->tint != 0.0f ||
                        picture->contrast != 0.0f || picture->saturation != 0.0f ||
                        tb_vec3_length(picture->shadows) > 0.0f ||
                        tb_vec3_length(picture->highlights) > 0.0f;

    return (tb_picture_grade){
        .vignette = picture->vignette,
        .grain = picture->film_grain * quality->film_grain,
        .fringe = quality->chromatic_aberration ? picture->chromatic_aberration : 0.0f,
        .balance = tb_picture_balance(picture->temperature, picture->tint),
        .contrast = exp2f(picture->contrast),
        .shadows = picture->shadows,
        .saturation = 1.0f + picture->saturation,
        .highlights = picture->highlights,
        .frame = frame,
        .grain_side =
            height > TB_GRAIN_LINES ? (height + TB_GRAIN_LINES / 2u) / TB_GRAIN_LINES : 1u,
        .graded = graded ? 1u : 0u};
}
