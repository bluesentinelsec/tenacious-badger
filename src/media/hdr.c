/* Images of light: their memory, panoramas looked up by direction, the sun
 * taken out of one, and one made into a cube map's faces. */
#include "hdr_internal.h"

#include "badger/assert.h"
#include "badger/fatal.h"
#include "badger/memory.h"

#include <math.h>
#include <stdalign.h>
#include <string.h>

/* A half's largest finite number, and the float that rounds to a half of 1
 * above it. */
#define TB_HALF_LARGEST 0x7BFFu
#define TB_HALF_LARGEST_VALUE 65504.0f
/* The sun: how many times the picture's average its brightest pixel is, at
 * least; how far about that pixel its light is gathered; how far about that
 * the sky is taken from; and how many times that sky is left in its place. */
#define TB_HDR_SUN_LEAST 50.0f
#define TB_HDR_SUN_RADIUS 0.087f /* 5 degrees */
#define TB_HDR_SUN_RIM 0.14f     /* 8 degrees */
#define TB_HDR_SUN_LEFT 4.0f
/* The most samples a side taken for one texel of a cube. */
#define TB_HDR_MOST_SAMPLES 8u

tb_hdr *tb_hdr_try_create(uint32_t width, uint32_t height, const tb_allocator *allocator)
{
    const tb_allocator used = tb_allocator_resolve(allocator);
    tb_hdr *const image =
        (tb_hdr *)tb_allocator_try_calloc(&used, 1, sizeof(*image), alignof(tb_hdr));

    if (image == NULL)
    {
        return NULL;
    }
    image->allocator = used;
    image->width = width;
    image->height = height;
    if ((size_t)width <= SIZE_MAX / height / sizeof(*image->pixels))
    {
        image->pixels = (tb_vec3 *)tb_allocator_try_calloc(
            &image->allocator, (size_t)width * height, sizeof(*image->pixels), alignof(tb_vec3));
    }
    if (image->pixels == NULL)
    {
        tb_allocator_free(&used, image, sizeof(*image), alignof(tb_hdr));
        return NULL;
    }
    return image;
}

tb_hdr *tb_hdr_create(uint32_t width, uint32_t height, const tb_allocator *allocator)
{
    TB_ASSERT_MSG(width > 0 && height > 0 && width <= TB_BITMAP_MAX_DIMENSION &&
                      height <= TB_BITMAP_MAX_DIMENSION,
                  "an image of light has pixels");
    tb_hdr *const image = tb_hdr_try_create(width, height, allocator);
    if (image == NULL)
    {
        tb_fatal("no memory for an image of light of %u by %u", width, height);
    }
    return image;
}

void tb_hdr_destroy(tb_hdr *image)
{
    if (image == NULL)
    {
        return;
    }
    const tb_allocator allocator = image->allocator;
    tb_allocator_free(&allocator, image->pixels,
                      (size_t)image->width * image->height * sizeof(*image->pixels),
                      alignof(tb_vec3));
    tb_allocator_free(&allocator, image, sizeof(*image), alignof(tb_hdr));
}

void tb_hdr_size(const tb_hdr *image, uint32_t *width, uint32_t *height)
{
    TB_ASSERT(image != NULL && width != NULL && height != NULL);
    *width = image->width;
    *height = image->height;
}

tb_vec3 *tb_hdr_pixels(tb_hdr *image)
{
    TB_ASSERT(image != NULL);
    return image->pixels;
}

/* ---------------------------------------------------------------------------
 * Halves.
 * ------------------------------------------------------------------------- */

uint16_t tb_half_from_float(float value)
{
    uint32_t bits = 0;

    if (isnan(value))
    {
        return 0;
    }
    memcpy(&bits, &value, sizeof(bits));
    const uint16_t sign = (uint16_t)(bits >> 16 & 0x8000u);
    const float size = fabsf(value);
    if (size >= TB_HALF_LARGEST_VALUE)
    {
        return (uint16_t)(sign | TB_HALF_LARGEST);
    }
    if (size < 6.103515625e-05f)
    {
        /* Below the least normal half, 2^-14, halves count in steps of 2^-24. */
        return (uint16_t)(sign | (uint16_t)lrintf(size * 16777216.0f));
    }
    /* Move the exponent's bias from 127 to 15, and drop 13 bits, rounded to
     * the nearest, and of two as near to the even. */
    const uint32_t moved = (bits & 0x7FFFFFFFu) - ((127u - 15u) << 23);
    const uint32_t rounded = moved + 0x0FFFu + (moved >> 13 & 1u);
    return (uint16_t)(sign | (uint16_t)(rounded >> 13));
}

float tb_half_to_float(uint16_t half)
{
    const uint32_t size = half & 0x7FFFu;
    uint32_t bits = size << 13;
    float value = 0.0f;

    if (size < 0x0400u)
    {
        value = (float)size / 16777216.0f;
        memcpy(&bits, &value, sizeof(bits));
    }
    else
    {
        /* The bias of the exponent from 15 to 127; infinity and what is no
         * number have the largest exponent of both. */
        bits += size < 0x7C00u ? (127u - 15u) << 23 : (255u - 31u) << 23;
    }
    bits |= (uint32_t)(half & 0x8000u) << 16;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

/* ---------------------------------------------------------------------------
 * Panoramas.
 * ------------------------------------------------------------------------- */

tb_vec3 tb_hdr_direction(float u, float v)
{
    const float around = (u - 0.5f) * 2.0f * TB_PI;
    const float down = v * TB_PI;
    const float level = sinf(down);

    return TB_LITERAL(tb_vec3){sinf(around) * level, cosf(down), -cosf(around) * level};
}

tb_vec3 tb_hdr_sample(const tb_hdr *image, tb_vec3 direction)
{
    TB_ASSERT(image != NULL);
    const float up = fmaxf(-1.0f, fminf(1.0f, direction.y));
    const float u = atan2f(direction.x, -direction.z) / (2.0f * TB_PI) + 0.5f;
    const float v = acosf(up) / TB_PI;
    const float x = u * (float)image->width - 0.5f;
    const float y =
        fmaxf(0.0f, fminf((float)(image->height - 1u), v * (float)image->height - 0.5f));
    const float left = floorf(x);
    const float top = floorf(y);
    const float across = x - left;
    const float below = y - top;
    /* The compass goes round: the first column follows the last. */
    const uint32_t column = (uint32_t)((int64_t)left + image->width) % image->width;
    const uint32_t next = (column + 1u) % image->width;
    const uint32_t row = (uint32_t)top;
    const uint32_t under = row + 1u < image->height ? row + 1u : row;
    const tb_vec3 *const high = &image->pixels[(size_t)row * image->width];
    const tb_vec3 *const low = &image->pixels[(size_t)under * image->width];

    return tb_vec3_lerp(tb_vec3_lerp(high[column], high[next], across),
                        tb_vec3_lerp(low[column], low[next], across), below);
}

/* ---------------------------------------------------------------------------
 * The sun.
 * ------------------------------------------------------------------------- */

static float tb_hdr_luminance(tb_vec3 color)
{
    return 0.2126f * color.x + 0.7152f * color.y + 0.0722f * color.z;
}

/* The share of the sphere, in steradians, of a pixel of a row. */
static float tb_hdr_solid_angle(const tb_hdr *image, uint32_t row)
{
    const float step = TB_PI / (float)image->height;
    const float top = cosf(step * (float)row);
    const float bottom = cosf(step * (float)(row + 1u));

    return (top - bottom) * 2.0f * TB_PI / (float)image->width;
}

static tb_vec3 tb_hdr_pixel_direction(const tb_hdr *image, uint32_t column, uint32_t row)
{
    return tb_hdr_direction(((float)column + 0.5f) / (float)image->width,
                            ((float)row + 0.5f) / (float)image->height);
}

/* Find the brightest pixel's direction; whether it stands far out of the
 * picture's average. */
static bool tb_hdr_find_sun(const tb_hdr *image, tb_vec3 *direction)
{
    double total = 0.0;
    float brightest = 0.0f;
    uint32_t at[2] = {0};

    for (uint32_t row = 0; row < image->height; row++)
    {
        const float share = tb_hdr_solid_angle(image, row);
        for (uint32_t column = 0; column < image->width; column++)
        {
            const float light =
                tb_hdr_luminance(image->pixels[(size_t)row * image->width + column]);
            total += (double)(fminf(light, TB_HALF_LARGEST_VALUE) * share);
            if (light > brightest)
            {
                brightest = light;
                at[0] = column;
                at[1] = row;
            }
        }
    }
    *direction = tb_hdr_pixel_direction(image, at[0], at[1]);
    return (double)brightest > (double)TB_HDR_SUN_LEAST * total / (4.0 * (double)TB_PI);
}

/* The rows some of which is within an angle of a direction: from the first to
 * one past the last. */
static void tb_hdr_rows_near(const tb_hdr *image, tb_vec3 toward, float angle, uint32_t rows[2])
{
    const float down = acosf(fmaxf(-1.0f, fminf(1.0f, toward.y)));
    const float each = (float)image->height / TB_PI;
    const float last = ceilf((down + angle) * each);

    rows[0] = (uint32_t)fmaxf(0.0f, floorf((down - angle) * each));
    rows[1] = last < (float)image->height ? (uint32_t)last : image->height;
}

/* How bright the sky is in a ring about the sun. */
static float tb_hdr_rim(const tb_hdr *image, tb_vec3 toward)
{
    const float inner = cosf(TB_HDR_SUN_RADIUS);
    const float outer = cosf(TB_HDR_SUN_RIM);
    double total = 0.0;
    double weight = 0.0;
    uint32_t rows[2] = {0};

    tb_hdr_rows_near(image, toward, TB_HDR_SUN_RIM, rows);
    for (uint32_t row = rows[0]; row < rows[1]; row++)
    {
        const float share = tb_hdr_solid_angle(image, row);
        for (uint32_t column = 0; column < image->width; column++)
        {
            const float near = tb_vec3_dot(tb_hdr_pixel_direction(image, column, row), toward);
            if (near > inner || near < outer)
            {
                continue;
            }
            total += (double)(tb_hdr_luminance(image->pixels[(size_t)row * image->width + column]) *
                              share);
            weight += (double)share;
        }
    }
    return weight > 0.0 ? (float)(total / weight) : 0.0f;
}

bool tb_hdr_take_sun(tb_hdr *image, tb_hdr_sun *sun)
{
    tb_vec3 toward = {0};
    tb_vec3 gathered = {0};

    TB_ASSERT(image != NULL && sun != NULL);
    *sun = TB_LITERAL(tb_hdr_sun) TB_ZERO;
    if (!tb_hdr_find_sun(image, &toward))
    {
        return false;
    }
    const float left = TB_HDR_SUN_LEFT * tb_hdr_rim(image, toward);
    const float inner = cosf(TB_HDR_SUN_RADIUS);
    uint32_t rows[2] = {0};
    tb_hdr_rows_near(image, toward, TB_HDR_SUN_RADIUS, rows);
    for (uint32_t row = rows[0]; row < rows[1]; row++)
    {
        const float share = tb_hdr_solid_angle(image, row);
        for (uint32_t column = 0; column < image->width; column++)
        {
            tb_vec3 *const pixel = &image->pixels[(size_t)row * image->width + column];
            const tb_vec3 direction = tb_hdr_pixel_direction(image, column, row);
            const float light = tb_hdr_luminance(*pixel);
            if (light <= left || tb_vec3_dot(direction, toward) < inner)
            {
                continue;
            }
            const tb_vec3 kept = tb_vec3_scale(*pixel, left / light);
            const tb_vec3 taken = tb_vec3_scale(tb_vec3_sub(*pixel, kept), share);
            sun->irradiance = tb_vec3_add(sun->irradiance, taken);
            gathered = tb_vec3_add(gathered, tb_vec3_scale(direction, tb_hdr_luminance(taken)));
            *pixel = kept;
        }
    }
    sun->direction = tb_vec3_normalize(gathered);
    return true;
}

/* ---------------------------------------------------------------------------
 * Cube maps.
 * ------------------------------------------------------------------------- */

/* The way a place on a face is, each from -1 to 1, right and down, as
 * tb_texture_create_cube() lays its faces out. */
static tb_vec3 tb_hdr_face_direction(uint32_t face, float u, float v)
{
    const tb_vec3 ways[6] = {{1, -v, -u}, {-1, -v, u}, {u, 1, v},
                             {u, -1, -v}, {u, -v, 1},  {-u, -v, -1}};

    return tb_vec3_normalize(ways[face]);
}

void tb_hdr_to_cube(const tb_hdr *image, uint32_t side, uint16_t *texels, size_t count)
{
    TB_ASSERT(image != NULL && texels != NULL && side > 0);
    TB_ASSERT_MSG(count / 24u / side >= side, "room for six faces of four halves a texel");
    (void)count;
    /* As many samples a texel as it covers pixels, so that small lights are
     * not missed. */
    const uint32_t covered = (image->width / 4u + side - 1u) / side;
    const uint32_t wanted = covered > 1u ? covered : 1u;
    const uint32_t samples = wanted < TB_HDR_MOST_SAMPLES ? wanted : TB_HDR_MOST_SAMPLES;
    const float step = 2.0f / (float)side / (float)samples;
    const float weight = 1.0f / (float)(samples * samples);

    for (uint32_t face = 0; face < 6u; face++)
    {
        for (uint32_t texel = 0; texel < side * side; texel++)
        {
            tb_vec3 light = {0};
            for (uint32_t sample = 0; sample < samples * samples; sample++)
            {
                const uint32_t x = texel % side * samples + sample % samples;
                const uint32_t y = texel / side * samples + sample / samples;
                const tb_vec3 direction = tb_hdr_face_direction(
                    face, ((float)x + 0.5f) * step - 1.0f, ((float)y + 0.5f) * step - 1.0f);
                light = tb_vec3_add(light, tb_hdr_sample(image, direction));
            }
            uint16_t *const written = &texels[((size_t)face * side * side + texel) * 4u];
            written[0] = tb_half_from_float(light.x * weight);
            written[1] = tb_half_from_float(light.y * weight);
            written[2] = tb_half_from_float(light.z * weight);
            written[3] = tb_half_from_float(1.0f);
        }
    }
}
