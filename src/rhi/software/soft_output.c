/* What the software renderer draws, as its targets store it. */
#include "soft_internal.h"

/* The words of the widest texel. */
#define TEXEL_WORDS 4

static tb_lanes clamp01(tb_lanes a)
{
    return tb_lanes_min_f(tb_lanes_max_f(a, tb_lanes_bits(0u)), tb_lanes_number(1.0f));
}

/* A number from 0 to 1 as `bits` bits, from the bit `first`. */
static tb_lanes to_unorm(tb_lanes a, uint32_t first, uint32_t bits)
{
    const float most = (float)((1u << bits) - 1u);

    return tb_lanes_left_by(tb_lanes_nearest_i(tb_lanes_mul_f(clamp01(a), tb_lanes_number(most))),
                            first);
}

/* A number of at least 0 as a float of a five-bit exponent and `mantissa` bits. */
static tb_lanes to_small_float(tb_lanes a, uint32_t mantissa)
{
    const uint32_t dropped = 23u - mantissa;
    const tb_lanes most = tb_lanes_number(65536.0f);
    const tb_lanes kept = tb_lanes_min_f(tb_lanes_max_f(a, tb_lanes_bits(0u)), most);
    /* 2^112 times less has the small float's exponent, and its denormals too. */
    const tb_lanes less = tb_lanes_mul_f(kept, tb_lanes_bits(0x07800000u));
    const tb_lanes rounded = tb_lanes_add_i(less, tb_lanes_bits(1u << (dropped - 1u)));

    return tb_lanes_right_by(rounded, dropped);
}

static tb_lanes to_half(tb_lanes a)
{
    const tb_lanes sign = tb_lanes_and(a, tb_lanes_bits(0x80000000u));

    return tb_lanes_or(to_small_float(tb_lanes_abs_f(a), 10), tb_lanes_right_by(sign, 16));
}

/* Light as sRGB stores it, within a quarter of an 8-bit code. */
static tb_lanes to_srgb(tb_lanes light)
{
    const tb_lanes a = clamp01(light);
    const tb_lanes root = tb_lanes_sqrt_f(a);
    const tb_lanes fourth = tb_lanes_sqrt_f(root);
    const tb_lanes eighth = tb_lanes_sqrt_f(fourth);
    const tb_lanes most = tb_lanes_add_f(tb_lanes_mul_f(root, tb_lanes_number(0.662002687f)),
                                         tb_lanes_mul_f(fourth, tb_lanes_number(0.684122060f)));
    const tb_lanes rest = tb_lanes_add_f(tb_lanes_mul_f(eighth, tb_lanes_number(0.323583601f)),
                                         tb_lanes_mul_f(a, tb_lanes_number(0.0225411470f)));
    const tb_lanes dark = tb_lanes_le_f(a, tb_lanes_number(0.0031308f));

    return tb_lanes_select(dark, tb_lanes_mul_f(a, tb_lanes_number(12.92f)),
                           tb_lanes_sub_f(most, rest));
}

static bool is_srgb(tb_rhi_format format)
{
    return format == TB_RHI_FORMAT_R8G8B8A8_SRGB || format == TB_RHI_FORMAT_B8G8R8A8_SRGB;
}

/* Four parts of eight bits, the first lowest. */
static tb_lanes pack_bytes(tb_lanes a, tb_lanes b, tb_lanes c, tb_lanes d)
{
    return tb_lanes_or(tb_lanes_or(to_unorm(a, 0, 8), to_unorm(b, 8, 8)),
                       tb_lanes_or(to_unorm(c, 16, 8), to_unorm(d, 24, 8)));
}

static tb_lanes pack_halves(tb_lanes a, tb_lanes b)
{
    return tb_lanes_or(to_half(a), tb_lanes_left_by(to_half(b), 16));
}

tb_lanes4 tb_soft_encode(tb_rhi_format format, const tb_lanes4 *color)
{
    const tb_lanes *const part = color->part;
    const tb_lanes zero = tb_lanes_bits(0u);
    tb_lanes4 made = {{part[0], zero, zero, zero}};

    switch (format)
    {
    case TB_RHI_FORMAT_R8_UNORM:
        made.part[0] = to_unorm(part[0], 0, 8);
        break;
    case TB_RHI_FORMAT_R8G8_UNORM:
        made.part[0] = tb_lanes_or(to_unorm(part[0], 0, 8), to_unorm(part[1], 8, 8));
        break;
    case TB_RHI_FORMAT_R8G8B8A8_UNORM:
        made.part[0] = pack_bytes(part[0], part[1], part[2], part[3]);
        break;
    case TB_RHI_FORMAT_R8G8B8A8_SRGB:
        made.part[0] = pack_bytes(to_srgb(part[0]), to_srgb(part[1]), to_srgb(part[2]), part[3]);
        break;
    case TB_RHI_FORMAT_B8G8R8A8_UNORM:
        made.part[0] = pack_bytes(part[2], part[1], part[0], part[3]);
        break;
    case TB_RHI_FORMAT_B8G8R8A8_SRGB:
        made.part[0] = pack_bytes(to_srgb(part[2]), to_srgb(part[1]), to_srgb(part[0]), part[3]);
        break;
    case TB_RHI_FORMAT_R10G10B10A2_UNORM:
        made.part[0] =
            tb_lanes_or(tb_lanes_or(to_unorm(part[0], 0, 10), to_unorm(part[1], 10, 10)),
                        tb_lanes_or(to_unorm(part[2], 20, 10), to_unorm(part[3], 30, 2)));
        break;
    case TB_RHI_FORMAT_R11G11B10_FLOAT:
        made.part[0] = tb_lanes_or(to_small_float(part[0], 6),
                                   tb_lanes_or(tb_lanes_left_by(to_small_float(part[1], 6), 11),
                                               tb_lanes_left_by(to_small_float(part[2], 5), 22)));
        break;
    case TB_RHI_FORMAT_R16_FLOAT:
        made.part[0] = to_half(part[0]);
        break;
    case TB_RHI_FORMAT_R16G16_FLOAT:
        made.part[0] = pack_halves(part[0], part[1]);
        break;
    case TB_RHI_FORMAT_R16G16B16A16_FLOAT:
        made.part[0] = pack_halves(part[0], part[1]);
        made.part[1] = pack_halves(part[2], part[3]);
        break;
    case TB_RHI_FORMAT_R32G32_FLOAT:
        made.part[1] = part[1];
        break;
    case TB_RHI_FORMAT_R32G32B32_FLOAT:
        made.part[1] = part[1];
        made.part[2] = part[2];
        break;
    case TB_RHI_FORMAT_R32G32B32A32_FLOAT:
        made = *color;
        break;
    case TB_RHI_FORMAT_D24_UNORM_S8_UINT:
        made.part[0] = to_unorm(part[0], 0, 24);
        break;
    case TB_RHI_FORMAT_R32_FLOAT:
    case TB_RHI_FORMAT_D32_FLOAT:
    case TB_RHI_FORMAT_R16_UINT:
    case TB_RHI_FORMAT_R32_UINT:
    case TB_RHI_FORMAT_UNKNOWN:
    case TB_RHI_FORMAT_BC5_UNORM:
    case TB_RHI_FORMAT_BC7_UNORM:
    case TB_RHI_FORMAT_BC7_SRGB:
    case TB_RHI_FORMAT_COUNT:
    default:
        break;
    }
    return made;
}

/* ---------------------------------------------------------------------------
 * Quads of texels.
 * ------------------------------------------------------------------------- */

static uint8_t *texel_at(const soft_target *target, int32_t x, int32_t y)
{
    return target->texels + (size_t)y * target->pitch + (size_t)x * target->bytes;
}

/* Write the words of a quad's texels, a word of each lane. */
static void write_words(const soft_target *target, int32_t x, int32_t y, uint32_t mask,
                        const tb_lanes4 *texels)
{
    uint8_t *const first = texel_at(target, x, y);
    uint8_t *const rows[2] = {first, first + target->pitch};
    const uint32_t count = target->bytes <= 4 ? 1u : target->bytes / 4u;
    uint32_t words[TEXEL_WORDS][4] = {{0}};

    tb_lanes_store(words[0], texels->part[0]);
    if (mask == 0xfu && target->bytes == 4)
    {
        memcpy(rows[0], words[0], 8);
        memcpy(rows[1], words[0] + 2, 8);
        return;
    }
    for (uint32_t word = 1; word < count; word++)
    {
        tb_lanes_store(words[word], texels->part[word]);
    }
    for (uint32_t lane = 0; lane < 4; lane++)
    {
        uint8_t *const to = rows[lane >> 1] + (size_t)(lane & 1u) * target->bytes;
        const uint32_t texel[TEXEL_WORDS] = {words[0][lane], words[1][lane], words[2][lane],
                                             words[3][lane]};
        if (((mask >> lane) & 1u) != 0)
        {
            memcpy(to, texel, target->bytes);
        }
    }
}

static tb_lanes4 read_words(const soft_target *target, int32_t x, int32_t y)
{
    const uint8_t *const first = texel_at(target, x, y);
    uint32_t words[TEXEL_WORDS][4] = {{0}};
    tb_lanes4 made = {{tb_lanes_bits(0u), tb_lanes_bits(0u), tb_lanes_bits(0u), tb_lanes_bits(0u)}};

    for (uint32_t lane = 0; lane < 4; lane++)
    {
        uint32_t texel[TEXEL_WORDS] = {0};
        memcpy(texel,
               first + (size_t)(lane >> 1) * target->pitch + (size_t)(lane & 1u) * target->bytes,
               target->bytes);
        for (uint32_t word = 0; word < TEXEL_WORDS; word++)
        {
            words[word][lane] = texel[word];
        }
    }
    for (uint32_t word = 0; word < TEXEL_WORDS; word++)
    {
        made.part[word] = tb_lanes_load(words[word]);
    }
    return made;
}

void tb_soft_write_color(const soft_target *target, int32_t x, int32_t y, uint32_t mask,
                         const tb_lanes4 *color)
{
    const tb_lanes4 texels = tb_soft_encode(target->format, color);

    write_words(target, x, y, mask, &texels);
}

/* ---------------------------------------------------------------------------
 * Blending.
 * ------------------------------------------------------------------------- */

/* The light of codes of sRGB, which are numbers from 0 to 1: exactly, so that what is
 * written back unchanged is what was there. */
static tb_lanes light_of(const float *light, tb_lanes stored)
{
    uint32_t codes[4] = {0};

    tb_lanes_store(codes, tb_lanes_nearest_i(tb_lanes_mul_f(stored, tb_lanes_number(255.0f))));
    for (int lane = 0; lane < 4; lane++)
    {
        memcpy(&codes[lane], &light[codes[lane] & 0xffu], sizeof(codes[lane]));
    }
    return tb_lanes_load(codes);
}

static tb_lanes factor(tb_rhi_blend_factor which, const tb_lanes4 *from, const tb_lanes4 *there,
                       int part)
{
    const tb_lanes one = tb_lanes_number(1.0f);

    switch (which)
    {
    case TB_RHI_BLEND_ONE:
        return one;
    case TB_RHI_BLEND_SOURCE_COLOR:
        return from->part[part];
    case TB_RHI_BLEND_ONE_MINUS_SOURCE_COLOR:
        return tb_lanes_sub_f(one, from->part[part]);
    case TB_RHI_BLEND_SOURCE_ALPHA:
        return from->part[3];
    case TB_RHI_BLEND_ONE_MINUS_SOURCE_ALPHA:
        return tb_lanes_sub_f(one, from->part[3]);
    case TB_RHI_BLEND_DEST_COLOR:
        return there->part[part];
    case TB_RHI_BLEND_ONE_MINUS_DEST_COLOR:
        return tb_lanes_sub_f(one, there->part[part]);
    case TB_RHI_BLEND_DEST_ALPHA:
        return there->part[3];
    case TB_RHI_BLEND_ONE_MINUS_DEST_ALPHA:
        return tb_lanes_sub_f(one, there->part[3]);
    case TB_RHI_BLEND_ZERO:
    default:
        return tb_lanes_bits(0u);
    }
}

static tb_lanes blend_part(tb_rhi_blend_op op, tb_rhi_blend_factor source, tb_rhi_blend_factor dest,
                           const tb_lanes4 *from, const tb_lanes4 *there, int part)
{
    if (op == TB_RHI_BLEND_MIN)
    {
        return tb_lanes_min_f(from->part[part], there->part[part]);
    }
    if (op == TB_RHI_BLEND_MAX)
    {
        return tb_lanes_max_f(from->part[part], there->part[part]);
    }
    const tb_lanes fresh = tb_lanes_mul_f(from->part[part], factor(source, from, there, part));
    const tb_lanes old = tb_lanes_mul_f(there->part[part], factor(dest, from, there, part));
    if (op == TB_RHI_BLEND_SUBTRACT)
    {
        return tb_lanes_sub_f(fresh, old);
    }
    if (op == TB_RHI_BLEND_REVERSE_SUBTRACT)
    {
        return tb_lanes_sub_f(old, fresh);
    }
    return tb_lanes_add_f(fresh, old);
}

/* Whether a format's numbers are from 0 to 1, as what is blended with them is then. */
static bool is_unorm(tb_rhi_format format)
{
    return (format >= TB_RHI_FORMAT_R8_UNORM && format <= TB_RHI_FORMAT_R10G10B10A2_UNORM);
}

void tb_soft_blend_color(const soft_target *target, const tb_rhi_blend *blend, const float *light,
                         int32_t x, int32_t y, uint32_t mask, const tb_lanes4 *color)
{
    const tb_lanes4 words = read_words(target, x, y);
    tb_lanes4 there = tb_soft_decode(target->format, words.part);
    tb_lanes4 from = *color;
    tb_lanes4 made = *color;

    for (int part = 0; part < 4; part++)
    {
        if (part < 3 && is_srgb(target->format))
        {
            there.part[part] = light_of(light, there.part[part]);
        }
        if (is_unorm(target->format))
        {
            from.part[part] = clamp01(from.part[part]);
        }
    }
    for (int part = 0; part < 4; part++)
    {
        if (((blend->write_mask_off >> part) & 1u) != 0)
        {
            made.part[part] = there.part[part];
        }
        else if (blend->enabled)
        {
            made.part[part] = part < 3 ? blend_part(blend->color_op, blend->color_source,
                                                    blend->color_dest, &from, &there, part)
                                       : blend_part(blend->alpha_op, blend->alpha_source,
                                                    blend->alpha_dest, &from, &there, part);
        }
    }
    tb_soft_write_color(target, x, y, mask, &made);
}

/* ---------------------------------------------------------------------------
 * Depth.
 * ------------------------------------------------------------------------- */

tb_lanes tb_soft_read_depth(const soft_target *target, int32_t x, int32_t y)
{
    const uint8_t *const first = texel_at(target, x, y);
    uint32_t words[4] = {0};

    memcpy(words, first, 8);
    memcpy(words + 2, first + target->pitch, 8);
    if (target->format == TB_RHI_FORMAT_D32_FLOAT)
    {
        return tb_lanes_load(words);
    }
    const tb_lanes zero = tb_lanes_bits(0u);
    const tb_lanes texels[4] = {tb_lanes_load(words), zero, zero, zero};
    const tb_lanes4 numbers = tb_soft_decode(target->format, texels);
    return numbers.part[0];
}

void tb_soft_write_depth(const soft_target *target, int32_t x, int32_t y, uint32_t mask,
                         tb_lanes depth)
{
    const tb_lanes zero = tb_lanes_bits(0u);
    const tb_lanes4 numbers = {{depth, zero, zero, zero}};

    if (target->format == TB_RHI_FORMAT_D32_FLOAT)
    {
        /* It is stored as it is. */
        write_words(target, x, y, mask, &numbers);
        return;
    }
    tb_soft_write_color(target, x, y, mask, &numbers);
}

void tb_soft_fill(const soft_target *target, soft_bounds bounds, const float color[4])
{
    const tb_lanes4 numbers = {{tb_lanes_number(color[0]), tb_lanes_number(color[1]),
                                tb_lanes_number(color[2]), tb_lanes_number(color[3])}};
    const tb_lanes4 encoded = tb_soft_encode(target->format, &numbers);
    uint32_t texel[TEXEL_WORDS] = {0};
    const size_t row_bytes = (size_t)(bounds.right - bounds.left + 1) * target->bytes;

    for (int word = 0; word < TEXEL_WORDS; word++)
    {
        uint32_t lanes[4] = {0};
        tb_lanes_store(lanes, encoded.part[word]);
        texel[word] = lanes[0];
    }
    uint8_t *const first = texel_at(target, bounds.left, bounds.top);
    for (size_t at = 0; at < row_bytes; at += target->bytes)
    {
        memcpy(first + at, texel, target->bytes);
    }
    for (int32_t y = bounds.top + 1; y <= bounds.bottom; y++)
    {
        memcpy(texel_at(target, bounds.left, y), first, row_bytes);
    }
}
