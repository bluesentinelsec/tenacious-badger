/* The JPEG reader's second half: blocks of coefficients to samples, samples
 * of every component to the picture's size, and their colors to red, green
 * and blue. Whole numbers throughout, so that a file gives the same pixels
 * on every machine. */
#include "bitmap_jpeg.h"

#include "badger/memory.h"

/* The square root of 2 times the cosine of k sixteenths of a half turn, in
 * 1/4096ths. */
#define JPEG_COS1 5681
#define JPEG_COS2 5352
#define JPEG_COS3 4816
#define JPEG_COS5 3218
#define JPEG_COS6 2217
#define JPEG_COS7 1130
#define JPEG_COS_BITS 12

/* Both passes' fractions, and the eighth the two leave to divide by. */
#define JPEG_IDCT_SHIFT (2 * JPEG_COS_BITS + 3)

/* What a sample of the middle brightness is. */
#define JPEG_MIDDLE 128

/* Weights between samples, and color's multipliers, are in fractions of these
 * many bits. */
#define JPEG_WEIGHT_BITS 8u
#define JPEG_WEIGHT_ONE (1u << JPEG_WEIGHT_BITS)
#define JPEG_COLOR_BITS 16
#define JPEG_COLOR_HALF (1 << (JPEG_COLOR_BITS - 1))

static uint8_t jpeg_byte(int64_t value)
{
    if (value < 0)
    {
        return 0;
    }
    return value > UINT8_MAX ? UINT8_MAX : (uint8_t)value;
}

/* The inverse transform of eight numbers `step` apart, in place, larger by the
 * square root of 8 and by 4096. */
static void jpeg_idct(int64_t *at, size_t step)
{
    const int64_t a = (at[0] + at[4u * step]) * (1 << JPEG_COS_BITS);
    const int64_t b = (at[0] - at[4u * step]) * (1 << JPEG_COS_BITS);
    const int64_t c = at[2u * step] * JPEG_COS2 + at[6u * step] * JPEG_COS6;
    const int64_t d = at[2u * step] * JPEG_COS6 - at[6u * step] * JPEG_COS2;
    const int64_t c1 = at[step];
    const int64_t c3 = at[3u * step];
    const int64_t c5 = at[5u * step];
    const int64_t c7 = at[7u * step];
    const int64_t even[4] = {a + c, b + d, b - d, a - c};
    const int64_t odd[4] = {c1 * JPEG_COS1 + c3 * JPEG_COS3 + c5 * JPEG_COS5 + c7 * JPEG_COS7,
                            c1 * JPEG_COS3 - c3 * JPEG_COS7 - c5 * JPEG_COS1 - c7 * JPEG_COS5,
                            c1 * JPEG_COS5 - c3 * JPEG_COS1 + c5 * JPEG_COS7 + c7 * JPEG_COS3,
                            c1 * JPEG_COS7 - c3 * JPEG_COS5 + c5 * JPEG_COS3 - c7 * JPEG_COS1};

    for (size_t index = 0; index < 4; index++)
    {
        at[index * step] = even[index] + odd[index];
        at[(7u - index) * step] = even[index] - odd[index];
    }
}

/* A block of one brightness: an eighth of its first coefficient. */
static void jpeg_flat_block(int64_t first, uint8_t *samples, size_t stride)
{
    const uint8_t flat = jpeg_byte(((first + 4) >> 3) + JPEG_MIDDLE);

    for (uint32_t index = 0; index < JPEG_BLOCK; index++)
    {
        samples[index / JPEG_SIDE * stride + index % JPEG_SIDE] = flat;
    }
}

void jpeg_block_samples(const int16_t *block, const uint16_t *quantizer, uint8_t *samples,
                        size_t stride)
{
    int64_t values[JPEG_BLOCK] = {0};
    bool is_flat = true;

    for (uint32_t index = 0; index < JPEG_BLOCK; index++)
    {
        values[index] = (int64_t)block[index] * quantizer[index];
        is_flat = is_flat && (index == 0 || block[index] == 0);
    }
    if (is_flat)
    {
        jpeg_flat_block(values[0], samples, stride);
        return;
    }
    for (uint32_t column = 0; column < JPEG_SIDE; column++)
    {
        jpeg_idct(&values[column], JPEG_SIDE);
    }
    for (uint32_t row = 0; row < JPEG_SIDE; row++)
    {
        jpeg_idct(&values[(size_t)row * JPEG_SIDE], 1);
    }
    const int64_t half = (int64_t)1 << (JPEG_IDCT_SHIFT - 1);
    for (uint32_t index = 0; index < JPEG_BLOCK; index++)
    {
        samples[index / JPEG_SIDE * stride + index % JPEG_SIDE] =
            jpeg_byte(((values[index] + half) >> JPEG_IDCT_SHIFT) + JPEG_MIDDLE);
    }
}

void jpeg_finish_samples(jpeg_decoder *decoder)
{
    if (!decoder->progressive)
    {
        return;
    }
    for (uint32_t index = 0; index < decoder->component_count; index++)
    {
        const jpeg_component *const component = &decoder->components[index];
        const size_t blocks = (size_t)component->blocks_across * component->blocks_down;
        for (size_t block = 0; block < blocks; block++)
        {
            jpeg_block_samples(&component->coefficients[block * JPEG_BLOCK],
                               decoder->quantizers[component->quantizer],
                               jpeg_block_place(component,
                                                (uint32_t)(block % component->blocks_across),
                                                (uint32_t)(block / component->blocks_across)),
                               component->stride);
        }
    }
}

/* Where between a component's samples a pixel's middle is: the sample before
 * it, the one after, and how far toward that. */
typedef struct jpeg_place
{
    uint32_t before;
    uint32_t after;
    uint32_t weight;
} jpeg_place;

static jpeg_place jpeg_place_of(uint32_t pixel, uint32_t sampled, uint32_t most, uint32_t count)
{
    /* In parts of a sample, `twice` of them: the middle of the pixel, less
     * half a sample. */
    const uint32_t twice = 2u * most;
    const uint32_t middle = (2u * pixel + 1u) * sampled;
    const uint32_t from = middle > most ? middle - most : 0;
    const uint32_t before = from / twice < count ? from / twice : count - 1u;

    return TB_LITERAL(jpeg_place){.before = before,
                                  .after = before + 1u < count ? before + 1u : before,
                                  .weight = from % twice * JPEG_WEIGHT_ONE / twice};
}

/* A row of a component at the picture's width. */
static void jpeg_stretch_row(const jpeg_decoder *decoder, const jpeg_component *component,
                             const jpeg_place *columns, uint32_t y, uint8_t *row)
{
    const jpeg_place down =
        jpeg_place_of(y, component->down, decoder->most_down, component->height);
    const uint8_t *const above = &component->samples[down.before * component->stride];
    const uint8_t *const below = &component->samples[down.after * component->stride];
    const uint32_t half = (uint32_t)1 << (2u * JPEG_WEIGHT_BITS - 1u);

    for (uint32_t x = 0; x < decoder->width; x++)
    {
        const jpeg_place *const place = &columns[x];
        const uint32_t keep = JPEG_WEIGHT_ONE - place->weight;
        const uint32_t high = above[place->before] * keep + above[place->after] * place->weight;
        const uint32_t low = below[place->before] * keep + below[place->after] * place->weight;
        row[x] = (uint8_t)((high * (JPEG_WEIGHT_ONE - down.weight) + low * down.weight + half) >>
                           (2u * JPEG_WEIGHT_BITS));
    }
}

/* Brightness and two differences of color to red, green and blue, as JFIF
 * defines them (ITU-R BT.601, of the full range). */
static void jpeg_write_color(int32_t y, int32_t blue, int32_t red, uint8_t *pixel)
{
    const int64_t light = (int64_t)y * (1 << JPEG_COLOR_BITS) + JPEG_COLOR_HALF;
    const int64_t cb = blue - JPEG_MIDDLE;
    const int64_t cr = red - JPEG_MIDDLE;

    pixel[0] = jpeg_byte((light + cr * 91881) >> JPEG_COLOR_BITS);
    pixel[1] = jpeg_byte((light - cb * 22554 - cr * 46802) >> JPEG_COLOR_BITS);
    pixel[2] = jpeg_byte((light + cb * 116130) >> JPEG_COLOR_BITS);
}

/* A row's samples of one component: its own, or stretched into `row`. */
static const uint8_t *jpeg_row(const jpeg_decoder *decoder, uint32_t index,
                               const jpeg_place *columns, uint32_t y, uint8_t *row)
{
    const jpeg_component *const component = &decoder->components[index];

    if (columns == NULL)
    {
        return &component->samples[y * component->stride];
    }
    jpeg_stretch_row(decoder, component, columns, y, row);
    return row;
}

void jpeg_write_pixels(const jpeg_decoder *decoder, bool rgb, tb_bitmap *bitmap)
{
    const bool gray = decoder->component_count == 1;
    jpeg_place *columns[JPEG_COMPONENTS] = {0};
    uint8_t *rows[JPEG_COMPONENTS] = {0};

    for (uint32_t index = 0; index < decoder->component_count; index++)
    {
        const jpeg_component *const component = &decoder->components[index];
        if (component->across == decoder->most_across && component->down == decoder->most_down)
        {
            continue;
        }
        columns[index] = (jpeg_place *)tb_calloc(decoder->width, sizeof(*columns[index]));
        rows[index] = (uint8_t *)tb_calloc(decoder->width, 1);
        for (uint32_t x = 0; x < decoder->width; x++)
        {
            columns[index][x] =
                jpeg_place_of(x, component->across, decoder->most_across, component->width);
        }
    }
    for (uint32_t y = 0; y < decoder->height; y++)
    {
        uint8_t *const pixels = tb_bitmap_row(bitmap, y);
        const uint8_t *const first = jpeg_row(decoder, 0, columns[0], y, rows[0]);
        const uint8_t *const second = gray ? first : jpeg_row(decoder, 1, columns[1], y, rows[1]);
        const uint8_t *const third = gray ? first : jpeg_row(decoder, 2, columns[2], y, rows[2]);
        for (uint32_t x = 0; x < decoder->width; x++)
        {
            uint8_t *const pixel = &pixels[(size_t)x * 4u];
            pixel[3] = UINT8_MAX;
            if (gray || rgb)
            {
                pixel[0] = first[x];
                pixel[1] = second[x];
                pixel[2] = third[x];
                continue;
            }
            jpeg_write_color(first[x], second[x], third[x], pixel);
        }
    }
    for (uint32_t index = 0; index < JPEG_COMPONENTS; index++)
    {
        tb_free(columns[index]);
        tb_free(rows[index]);
    }
}
