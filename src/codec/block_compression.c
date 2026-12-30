/* BC5 and BC7, as Direct3D 11's functional specification lays them out.
 *
 * A block of BC7's mode 6 is a line between two colors in the four channels together, with 16
 * places on it. The line is the one along which the block's texels vary most (their first
 * principal component); its ends are then moved to where, with each texel's place kept, the
 * squares of what is lost are least. */
#include "badger/block_compression.h"

#include "badger/assert.h"

#include <math.h>
#include <string.h>

#define TEXELS 16u
#define CHANNELS 4u
/* How often the direction of most change is made better, and the ends of the line. */
#define AXIS_STEPS 4u
#define END_STEPS 2u

typedef struct tb_block
{
    uint8_t texels[TEXELS][CHANNELS];
} tb_block;

/* A line as it is written: its ends in 7 bits a channel and one shared below them, and each
 * texel's place on it. */
typedef struct tb_line
{
    uint8_t ends[2][CHANNELS]; /* all 8 bits of them */
    uint8_t places[TEXELS];
    uint32_t lost; /* the sum of the squares of what each channel is off by */
} tb_line;

/* Of 64: how much of the second end is in each place. */
static const uint8_t WEIGHTS[TEXELS] = {0,  4,  9,  13, 17, 21, 26, 30,
                                        34, 38, 43, 47, 51, 55, 60, 64};

/* ---------------------------------------------------------------------------
 * Bits, the lowest first.
 * ------------------------------------------------------------------------- */

typedef struct tb_bits
{
    uint64_t words[2];
    uint32_t count;
} tb_bits;

/* `value` has no bits past `count`, which is less than 32. */
static void tb_bits_put(tb_bits *bits, uint32_t value, uint32_t count)
{
    const uint32_t word = bits->count >> 6u;
    const uint32_t shift = bits->count & 63u;

    bits->words[word] |= (uint64_t)value << shift;
    if (shift + count > 64u)
    {
        bits->words[word + 1u] |= (uint64_t)value >> (64u - shift);
    }
    bits->count += count;
}

static void tb_bits_store(const tb_bits *bits, uint8_t *bytes, uint32_t size)
{
    for (uint32_t index = 0; index < size; index++)
    {
        bytes[index] = (uint8_t)(bits->words[index >> 3u] >> ((index & 7u) * 8u));
    }
}

static uint32_t tb_bits_take(const uint8_t *bytes, uint32_t *at, uint32_t count)
{
    uint32_t value = 0;

    for (uint32_t bit = 0; bit < count; bit++)
    {
        const uint32_t byte = bytes[*at >> 3u];
        value |= ((byte >> (*at & 7u)) & 1u) << bit;
        (*at)++;
    }
    return value;
}

/* A value kept from 0 to a most. */
static float tb_kept(float value, float most)
{
    const float positive = value > 0.0f ? value : 0.0f;
    return positive < most ? positive : most;
}

/* ---------------------------------------------------------------------------
 * BC7, mode 6.
 * ------------------------------------------------------------------------- */

static uint8_t tb_line_color(uint32_t first, uint32_t second, uint32_t place)
{
    const uint32_t weight = WEIGHTS[place];
    return (uint8_t)((first * (64u - weight) + second * weight + 32u) >> 6u);
}

/* The nearest color with 7 bits a channel and a lowest bit that all four share. */
static void tb_line_round(const float wanted[CHANNELS], bool opaque, uint8_t rounded[CHANNELS])
{
    float least = INFINITY;

    /* What is opaque stays so: 255 has its lowest bit set. */
    for (uint32_t low = opaque ? 1u : 0u; low < 2u; low++)
    {
        uint8_t tried[CHANNELS] = {0};
        float off = 0.0f;
        for (uint32_t channel = 0; channel < CHANNELS; channel++)
        {
            const float high = tb_kept((wanted[channel] - (float)low) * 0.5f + 0.5f, 127.0f);
            tried[channel] = (uint8_t)((uint32_t)high * 2u + low);
            off += ((float)tried[channel] - wanted[channel]) *
                   ((float)tried[channel] - wanted[channel]);
        }
        if (off < least)
        {
            least = off;
            memcpy(rounded, tried, sizeof(tried));
        }
    }
}

/* The line between two colors as it is written, with every texel at its nearest place. */
static tb_line tb_line_between(const tb_block *block, bool opaque, const float first[CHANNELS],
                               const float second[CHANNELS])
{
    tb_line line = TB_ZERO;
    int32_t along[CHANNELS] = {0};
    int32_t length = 0;

    tb_line_round(first, opaque, line.ends[0]);
    tb_line_round(second, opaque, line.ends[1]);
    for (uint32_t channel = 0; channel < CHANNELS; channel++)
    {
        along[channel] = (int32_t)line.ends[1][channel] - (int32_t)line.ends[0][channel];
        length += along[channel] * along[channel];
    }
    const float scale = length > 0 ? 15.0f / (float)length : 0.0f;
    for (uint32_t texel = 0; texel < TEXELS; texel++)
    {
        const uint8_t *const color = block->texels[texel];
        int32_t reached = 0;
        for (uint32_t channel = 0; channel < CHANNELS; channel++)
        {
            reached += ((int32_t)color[channel] - (int32_t)line.ends[0][channel]) * along[channel];
        }
        const float place = tb_kept((float)reached * scale, 15.0f);
        line.places[texel] = (uint8_t)(place + 0.5f);
        for (uint32_t channel = 0; channel < CHANNELS; channel++)
        {
            const int32_t off = (int32_t)color[channel] -
                                (int32_t)tb_line_color(line.ends[0][channel], line.ends[1][channel],
                                                       line.places[texel]);
            line.lost += (uint32_t)(off * off);
        }
    }
    return line;
}

/* The ends that lose the least with each texel's place as it is; false where the texels are
 * all at one place, so that many ends do as well. */
static bool tb_line_refit(const tb_block *block, const tb_line *line, float ends[2][CHANNELS])
{
    float aa = 0.0f;
    float ab = 0.0f;
    float bb = 0.0f;
    float first[CHANNELS] = {0};
    float second[CHANNELS] = {0};

    for (uint32_t texel = 0; texel < TEXELS; texel++)
    {
        const float b = (float)WEIGHTS[line->places[texel]] / 64.0f;
        const float a = 1.0f - b;
        aa += a * a;
        ab += a * b;
        bb += b * b;
        for (uint32_t channel = 0; channel < CHANNELS; channel++)
        {
            first[channel] += a * (float)block->texels[texel][channel];
            second[channel] += b * (float)block->texels[texel][channel];
        }
    }
    const float determinant = aa * bb - ab * ab;
    if (determinant < 1e-3f)
    {
        return false;
    }
    for (uint32_t channel = 0; channel < CHANNELS; channel++)
    {
        const float from = (first[channel] * bb - second[channel] * ab) / determinant;
        const float to = (second[channel] * aa - first[channel] * ab) / determinant;
        ends[0][channel] = tb_kept(from, 255.0f);
        ends[1][channel] = tb_kept(to, 255.0f);
    }
    return true;
}

/* The ends of the block's texels along the way they vary most. */
static void tb_line_fit(const tb_block *block, float ends[2][CHANNELS])
{
    int32_t sum[CHANNELS] = {0};
    int32_t products[CHANNELS][CHANNELS] = {{0}};
    float mean[CHANNELS] = {0};
    float vary[CHANNELS][CHANNELS] = {{0}};
    float way[CHANNELS] = {0};
    float least = INFINITY;
    float most = -INFINITY;
    uint32_t widest = 0;

    for (uint32_t texel = 0; texel < TEXELS; texel++)
    {
        const uint8_t *const color = block->texels[texel];
        for (uint32_t row = 0; row < CHANNELS; row++)
        {
            sum[row] += color[row];
            for (uint32_t column = row; column < CHANNELS; column++)
            {
                products[row][column] += (int32_t)color[row] * (int32_t)color[column];
            }
        }
    }
    for (uint32_t row = 0; row < CHANNELS; row++)
    {
        mean[row] = (float)sum[row] / (float)TEXELS;
        for (uint32_t column = row; column < CHANNELS; column++)
        {
            /* Exact until here: 16 products of 8 bits by 8, by 16. */
            const int32_t together =
                products[row][column] * (int32_t)TEXELS - sum[row] * sum[column];
            vary[row][column] = (float)together;
            vary[column][row] = (float)together;
        }
    }
    /* Beginning with the row of the channel that varies most, which is never across the way
     * looked for; each step then turns it nearer. */
    for (uint32_t channel = 1; channel < CHANNELS; channel++)
    {
        widest = vary[channel][channel] > vary[widest][widest] ? channel : widest;
    }
    memcpy(way, vary[widest], sizeof(way));
    for (uint32_t step = 0; step <= AXIS_STEPS; step++)
    {
        float turned[CHANNELS] = {0};
        float length = 0.0f;
        for (uint32_t row = 0; row < CHANNELS; row++)
        {
            for (uint32_t column = 0; column < CHANNELS; column++)
            {
                turned[row] += vary[row][column] * way[column];
            }
            length += turned[row] * turned[row];
        }
        length = length > 0.0f ? 1.0f / sqrtf(length) : 0.0f;
        for (uint32_t channel = 0; channel < CHANNELS; channel++)
        {
            way[channel] = turned[channel] * length;
        }
    }
    for (uint32_t texel = 0; texel < TEXELS; texel++)
    {
        float reached = 0.0f;
        for (uint32_t channel = 0; channel < CHANNELS; channel++)
        {
            reached += ((float)block->texels[texel][channel] - mean[channel]) * way[channel];
        }
        least = reached < least ? reached : least;
        most = reached > most ? reached : most;
    }
    for (uint32_t channel = 0; channel < CHANNELS; channel++)
    {
        ends[0][channel] = tb_kept(mean[channel] + way[channel] * least, 255.0f);
        ends[1][channel] = tb_kept(mean[channel] + way[channel] * most, 255.0f);
    }
}

static void tb_line_write(const tb_line *line, uint8_t bytes[TB_BLOCK_BYTES])
{
    /* The first texel's place is written without its highest bit, so it is in the line's
     * first half: else the line is turned round. */
    const bool turned = line->places[0] >= 8u;
    tb_bits bits = TB_ZERO;

    tb_bits_put(&bits, 1u << 6u, 7);
    for (uint32_t channel = 0; channel < CHANNELS; channel++)
    {
        tb_bits_put(&bits, line->ends[turned ? 1 : 0][channel] >> 1u, 7);
        tb_bits_put(&bits, line->ends[turned ? 0 : 1][channel] >> 1u, 7);
    }
    tb_bits_put(&bits, line->ends[turned ? 1 : 0][0] & 1u, 1);
    tb_bits_put(&bits, line->ends[turned ? 0 : 1][0] & 1u, 1);
    for (uint32_t texel = 0; texel < TEXELS; texel++)
    {
        const uint32_t place = line->places[texel];
        tb_bits_put(&bits, turned ? 15u - place : place, texel == 0 ? 3 : 4);
    }
    tb_bits_store(&bits, bytes, TB_BLOCK_BYTES);
}

static void tb_bc7_write(const tb_block *block, uint8_t bytes[TB_BLOCK_BYTES])
{
    float ends[2][CHANNELS] = {{0}};
    bool opaque = true;

    for (uint32_t texel = 0; texel < TEXELS; texel++)
    {
        opaque = opaque && block->texels[texel][3] == 255u;
    }
    tb_line_fit(block, ends);
    tb_line best = tb_line_between(block, opaque, ends[0], ends[1]);
    for (uint32_t step = 0; step < END_STEPS && best.lost > 0; step++)
    {
        if (!tb_line_refit(block, &best, ends))
        {
            break;
        }
        const tb_line better = tb_line_between(block, opaque, ends[0], ends[1]);
        if (better.lost >= best.lost)
        {
            break;
        }
        best = better;
    }
    tb_line_write(&best, bytes);
}

static bool tb_bc7_read(const uint8_t bytes[TB_BLOCK_BYTES], tb_block *block)
{
    uint32_t ends[2][CHANNELS] = {{0}};
    uint32_t at = 0;

    if (tb_bits_take(bytes, &at, 7) != 1u << 6u)
    {
        return false;
    }
    for (uint32_t channel = 0; channel < CHANNELS; channel++)
    {
        ends[0][channel] = tb_bits_take(bytes, &at, 7) << 1u;
        ends[1][channel] = tb_bits_take(bytes, &at, 7) << 1u;
    }
    for (uint32_t end = 0; end < 2u; end++)
    {
        const uint32_t low = tb_bits_take(bytes, &at, 1);
        for (uint32_t channel = 0; channel < CHANNELS; channel++)
        {
            ends[end][channel] |= low;
        }
    }
    for (uint32_t texel = 0; texel < TEXELS; texel++)
    {
        const uint32_t place = tb_bits_take(bytes, &at, texel == 0 ? 3 : 4);
        for (uint32_t channel = 0; channel < CHANNELS; channel++)
        {
            block->texels[texel][channel] =
                tb_line_color(ends[0][channel], ends[1][channel], place);
        }
    }
    return true;
}

/* ---------------------------------------------------------------------------
 * BC5: two channels, 8 bytes each.
 * ------------------------------------------------------------------------- */

/* Two values, the greater first, which says that there are six between them; then 3 bits a
 * texel: 0 for the first, 1 for the second, and 2 to 7 from the first toward the second. */
static void tb_channel_write(const tb_block *block, uint32_t channel, uint8_t bytes[8])
{
    uint32_t least = 255;
    uint32_t most = 0;
    tb_bits bits = TB_ZERO;

    for (uint32_t texel = 0; texel < TEXELS; texel++)
    {
        const uint32_t value = block->texels[texel][channel];
        least = value < least ? value : least;
        most = value > most ? value : most;
    }
    tb_bits_put(&bits, most, 8);
    tb_bits_put(&bits, least, 8);
    /* Where all are the same, each is the first. */
    for (uint32_t texel = 0; texel < TEXELS && most != least; texel++)
    {
        const uint32_t down = most - block->texels[texel][channel];
        const uint32_t step = (down * 14u + (most - least)) / ((most - least) * 2u);
        tb_bits_put(&bits, step == 0 ? 0u : step == 7u ? 1u : step + 1u, 3);
    }
    tb_bits_store(&bits, bytes, 8);
}

static void tb_channel_read(const uint8_t bytes[8], uint32_t channel, tb_block *block)
{
    const uint32_t first = bytes[0];
    const uint32_t second = bytes[1];
    uint32_t values[8] = {first, second};
    uint32_t at = 16;

    for (uint32_t step = 1; step < 7u; step++)
    {
        if (first > second)
        {
            values[step + 1u] = (first * (7u - step) + second * step + 3u) / 7u;
        }
        else if (step < 5u)
        {
            values[step + 1u] = (first * (5u - step) + second * step + 2u) / 5u;
        }
        else
        {
            values[step + 1u] = step == 5u ? 0u : 255u;
        }
    }
    for (uint32_t texel = 0; texel < TEXELS; texel++)
    {
        block->texels[texel][channel] = (uint8_t)values[tb_bits_take(bytes, &at, 3)];
    }
}

/* ---------------------------------------------------------------------------
 * Images.
 * ------------------------------------------------------------------------- */

static uint32_t tb_blocks_over(uint32_t texels)
{
    return texels / TB_BLOCK_SIDE + (texels % TB_BLOCK_SIDE != 0 ? 1u : 0u);
}

size_t tb_block_compressed_size(uint32_t width, uint32_t height)
{
    const size_t across = tb_blocks_over(width);
    const size_t down = tb_blocks_over(height);

    if (across != 0 && down > SIZE_MAX / TB_BLOCK_BYTES / across)
    {
        return SIZE_MAX;
    }
    return across * down * TB_BLOCK_BYTES;
}

void tb_block_compress(tb_block_format format, const uint8_t *pixels, uint32_t width,
                       uint32_t height, size_t row_pitch, uint8_t *blocks, size_t size)
{
    TB_ASSERT(pixels != NULL && blocks != NULL && width > 0 && height > 0);
    TB_ASSERT_MSG(row_pitch / CHANNELS >= width, "a row pitch shorter than a row");
    TB_ASSERT_MSG(size >= tb_block_compressed_size(width, height), "room for every block");
    (void)size;
    for (uint32_t top = 0; top < height; top += TB_BLOCK_SIDE)
    {
        for (uint32_t left = 0; left < width; left += TB_BLOCK_SIDE)
        {
            tb_block block = TB_ZERO;
            for (uint32_t texel = 0; texel < TEXELS; texel++)
            {
                const uint32_t right = width - left - 1u;
                const uint32_t below = height - top - 1u;
                const uint32_t x = texel % TB_BLOCK_SIDE;
                const uint32_t y = texel / TB_BLOCK_SIDE;
                memcpy(block.texels[texel],
                       pixels + (size_t)(top + (y < below ? y : below)) * row_pitch +
                           (size_t)(left + (x < right ? x : right)) * CHANNELS,
                       CHANNELS);
            }
            if (format == TB_BLOCK_BC7)
            {
                tb_bc7_write(&block, blocks);
            }
            else
            {
                tb_channel_write(&block, 0, blocks);
                tb_channel_write(&block, 1, blocks + 8);
            }
            blocks += TB_BLOCK_BYTES;
        }
    }
}

bool tb_block_decompress(tb_block_format format, const uint8_t *blocks, size_t size, uint32_t width,
                         uint32_t height, uint8_t *pixels, size_t row_pitch)
{
    TB_ASSERT(pixels != NULL && blocks != NULL && width > 0 && height > 0);
    TB_ASSERT_MSG(row_pitch / CHANNELS >= width, "a row pitch shorter than a row");
    if (size < tb_block_compressed_size(width, height))
    {
        return false;
    }
    for (uint32_t top = 0; top < height; top += TB_BLOCK_SIDE)
    {
        for (uint32_t left = 0; left < width; left += TB_BLOCK_SIDE)
        {
            tb_block block = TB_ZERO;
            if (format == TB_BLOCK_BC5)
            {
                for (uint32_t texel = 0; texel < TEXELS; texel++)
                {
                    block.texels[texel][3] = 255;
                }
                tb_channel_read(blocks, 0, &block);
                tb_channel_read(blocks + 8, 1, &block);
            }
            else if (!tb_bc7_read(blocks, &block))
            {
                return false;
            }
            for (uint32_t texel = 0; texel < TEXELS; texel++)
            {
                const uint32_t x = left + texel % TB_BLOCK_SIDE;
                const uint32_t y = top + texel / TB_BLOCK_SIDE;
                if (x < width && y < height)
                {
                    memcpy(pixels + (size_t)y * row_pitch + (size_t)x * CHANNELS,
                           block.texels[texel], CHANNELS);
                }
            }
            blocks += TB_BLOCK_BYTES;
        }
    }
    return true;
}
