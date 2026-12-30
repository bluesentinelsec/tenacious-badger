/* Skies from panoramas: the sky's productivity layer, written with the public
 * functions of images of light, textures and lights. */
#include "badger/sky.h"

#include "badger/assert.h"
#include "badger/hdr.h"
#include "badger/memory.h"

#include <math.h>
#include <string.h>

/* The largest cube map made unless a caller asks for another. */
#define TB_SKY_MOST_SIDE 1024u

static void tb_sky_brighten(tb_hdr *panorama, float brightness)
{
    tb_vec3 *const pixels = tb_hdr_pixels(panorama);
    uint32_t width = 0;
    uint32_t height = 0;

    tb_hdr_size(panorama, &width, &height);
    for (size_t index = 0; index < (size_t)width * height; index++)
    {
        pixels[index] = tb_vec3_scale(pixels[index], brightness);
    }
}

/* Turn a panorama about up: its rows go round by whole pixels. */
static void tb_sky_turn(tb_hdr *panorama, float turn)
{
    tb_vec3 *const pixels = tb_hdr_pixels(panorama);
    const float rounds = turn / (2.0f * TB_PI);
    uint32_t width = 0;
    uint32_t height = 0;

    tb_hdr_size(panorama, &width, &height);
    const uint32_t shift = (uint32_t)lroundf((rounds - floorf(rounds)) * (float)width) % width;
    tb_vec3 *const row = (tb_vec3 *)tb_calloc(width, sizeof(*row));
    for (uint32_t y = 0; y < height; y++)
    {
        tb_vec3 *const line = &pixels[(size_t)y * width];
        /* A turn to the left moves what is seen to the left. */
        memcpy(row, &line[shift], (size_t)(width - shift) * sizeof(*row));
        memcpy(&row[width - shift], line, (size_t)shift * sizeof(*row));
        memcpy(line, row, (size_t)width * sizeof(*row));
    }
    tb_free(row);
}

/* A directional light that lights as the sun does. */
static tb_light tb_sky_sun_light(const tb_hdr_sun *sun)
{
    const tb_vec3 color = tb_vec3_scale(sun->irradiance, 1.0f / TB_PI);
    const float most = fmaxf(color.x, fmaxf(color.y, color.z));
    tb_light light = TB_LIGHT_INIT;

    light.kind = TB_LIGHT_DIRECTIONAL;
    light.color = tb_vec3_scale(color, 1.0f / most);
    light.intensity = most;
    light.direction = tb_vec3_scale(sun->direction, -1.0f);
    return light;
}

static uint32_t tb_sky_side(const tb_hdr *panorama, uint32_t asked)
{
    uint32_t width = 0;
    uint32_t height = 0;

    if (asked != 0)
    {
        return asked;
    }
    tb_hdr_size(panorama, &width, &height);
    const uint32_t quarter = width / 4u;
    if (quarter == 0)
    {
        return 1;
    }
    return quarter < TB_SKY_MOST_SIDE ? quarter : TB_SKY_MOST_SIDE;
}

tb_bitmap_result tb_sky_load(tb_renderer *renderer, struct tb_vfs *vfs, const char *path,
                             const tb_sky_load_options *options, tb_sky_image *image,
                             tb_bitmap_error *error)
{
    const tb_sky_load_options none = TB_ZERO;
    const tb_sky_load_options *const given = options != NULL ? options : &none;
    tb_hdr *panorama = NULL;
    tb_hdr_sun sun = TB_ZERO;

    TB_ASSERT(renderer != NULL && path != NULL && image != NULL);
    *image = TB_LITERAL(tb_sky_image) TB_ZERO;
    const tb_bitmap_result result = tb_hdr_load(vfs, path, &given->decode, NULL, &panorama, error);
    if (result != TB_BITMAP_OK)
    {
        return result;
    }
    if (given->brightness > 0.0f)
    {
        tb_sky_brighten(panorama, given->brightness);
    }
    if (given->turn != 0.0f)
    {
        tb_sky_turn(panorama, given->turn);
    }
    if (!given->keep_sun && tb_hdr_take_sun(panorama, &sun))
    {
        image->has_sun = true;
        image->sun = tb_sky_sun_light(&sun);
    }
    const uint32_t side = tb_sky_side(panorama, given->side);
    const size_t count = (size_t)side * side * 24u;
    uint16_t *const texels = (uint16_t *)tb_calloc(count, sizeof(*texels));
    tb_hdr_to_cube(panorama, side, texels, count);
    tb_hdr_destroy(panorama);
    image->cube =
        tb_texture_create_cube(renderer,
                               TB_TEMPORARY(tb_texture_desc, .width = side, .height = side,
                                            .content = TB_TEXTURE_LIGHT, .name = path),
                               (const uint8_t *)texels, count * sizeof(*texels));
    tb_free(texels);
    image->sky = TB_LITERAL(tb_sky){.kind = TB_SKY_CUBE, .cube = image->cube};
    return TB_BITMAP_OK;
}

void tb_sky_unload(tb_renderer *renderer, tb_sky_image *image)
{
    TB_ASSERT(renderer != NULL && image != NULL);
    tb_texture_destroy(renderer, image->cube);
    *image = TB_LITERAL(tb_sky_image) TB_ZERO;
}
