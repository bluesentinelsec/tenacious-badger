#include "soft_shader.h"

/* The words a texel of the widest format has. */
#define TEXEL_WORDS 4

/* What four lanes read: the level each is at, and its size as lanes. */
typedef struct levels
{
    const tb_soft_level *of[4];
    tb_lanes width, height;  /* floats */
    tb_lanes last_x, last_y; /* integers: the last column and row */
} levels;

/* Texels as stored, a word of each lane. */
typedef struct raw_texels
{
    tb_lanes word[TEXEL_WORDS];
} raw_texels;

static bool is_srgb(tb_rhi_format format)
{
    return format == TB_RHI_FORMAT_R8G8B8A8_SRGB || format == TB_RHI_FORMAT_B8G8R8A8_SRGB;
}

/* ---------------------------------------------------------------------------
 * Texels.
 * ------------------------------------------------------------------------- */

/* The texel of each lane of `inside`, at a column and a row of its own level. */
static raw_texels gather(const levels *from, uint32_t bytes, tb_lanes x, tb_lanes y,
                         uint32_t inside)
{
    uint32_t columns[4] = {0};
    uint32_t rows[4] = {0};
    uint32_t words[TEXEL_WORDS][4] = {{0}};
    raw_texels texels = {0};

    tb_lanes_store(columns, x);
    tb_lanes_store(rows, y);
    for (uint32_t lane = 0; lane < 4; lane++)
    {
        uint32_t texel[TEXEL_WORDS] = {0};
        if (((inside >> lane) & 1u) == 0)
        {
            continue;
        }
        const tb_soft_level *const level = from->of[lane];
        const uint8_t *const at =
            level->texels + (size_t)rows[lane] * level->pitch + (size_t)columns[lane] * bytes;
        /* Each size by itself, so that a compiler makes a copy a load. */
        switch (bytes)
        {
        case 1:
            texel[0] = *at;
            break;
        case 2:
            memcpy(texel, at, 2);
            break;
        case 4:
            memcpy(texel, at, 4);
            break;
        case 8:
            memcpy(texel, at, 8);
            break;
        default:
            memcpy(texel, at, bytes);
            break;
        }
        for (int word = 0; word < TEXEL_WORDS; word++)
        {
            words[word][lane] = texel[word];
        }
    }
    texels.word[0] = tb_lanes_load(words[0]);
    texels.word[1] = tb_lanes_load(words[1]);
    texels.word[2] = tb_lanes_load(words[2]);
    texels.word[3] = tb_lanes_load(words[3]);
    return texels;
}

/* `bits` bits of a word from `first`, as a number from 0 to 1. */
static tb_lanes unorm(tb_lanes word, uint32_t first, uint32_t bits)
{
    const uint32_t most = (1u << bits) - 1u;
    const tb_lanes part = tb_lanes_and(tb_lanes_right_by(word, first), tb_lanes_bits(most));

    return tb_lanes_mul_f(tb_lanes_i_to_f(part), tb_lanes_number(1.0f / (float)most));
}

/* The low bits of each lane, `mantissa` of them a mantissa below five of an
 * exponent, as a float. */
static tb_lanes small_float(tb_lanes bits, uint32_t mantissa)
{
    const tb_lanes kept = tb_lanes_and(bits, tb_lanes_bits((1u << (mantissa + 5u)) - 1u));

    /* Read with the exponent of a float, it is 2^112 times too small, and one with
     * the least exponent is right too. */
    return tb_lanes_mul_f(tb_lanes_left_by(kept, 23u - mantissa), tb_lanes_bits(0x77800000u));
}

static tb_lanes half_float(tb_lanes bits)
{
    const tb_lanes sign = tb_lanes_and(tb_lanes_left_by(bits, 16), tb_lanes_bits(0x80000000u));

    return tb_lanes_or(small_float(bits, 10), sign);
}

/* Texels as numbers; a color of an sRGB format as it is stored. */
static tb_lanes4 decode(tb_rhi_format format, const raw_texels *raw)
{
    const tb_lanes zero = tb_lanes_bits(0u);
    const tb_lanes one = tb_lanes_number(1.0f);
    const tb_lanes word = raw->word[0];
    tb_lanes4 made = {{word, zero, zero, one}};

    switch (format)
    {
    case TB_RHI_FORMAT_R8_UNORM:
        made.part[0] = unorm(word, 0, 8);
        break;
    case TB_RHI_FORMAT_R8G8_UNORM:
        made.part[0] = unorm(word, 0, 8);
        made.part[1] = unorm(word, 8, 8);
        break;
    case TB_RHI_FORMAT_R8G8B8A8_UNORM:
    case TB_RHI_FORMAT_R8G8B8A8_SRGB:
        made.part[0] = unorm(word, 0, 8);
        made.part[1] = unorm(word, 8, 8);
        made.part[2] = unorm(word, 16, 8);
        made.part[3] = unorm(word, 24, 8);
        break;
    case TB_RHI_FORMAT_B8G8R8A8_UNORM:
    case TB_RHI_FORMAT_B8G8R8A8_SRGB:
        made.part[0] = unorm(word, 16, 8);
        made.part[1] = unorm(word, 8, 8);
        made.part[2] = unorm(word, 0, 8);
        made.part[3] = unorm(word, 24, 8);
        break;
    case TB_RHI_FORMAT_R10G10B10A2_UNORM:
        made.part[0] = unorm(word, 0, 10);
        made.part[1] = unorm(word, 10, 10);
        made.part[2] = unorm(word, 20, 10);
        made.part[3] = unorm(word, 30, 2);
        break;
    case TB_RHI_FORMAT_R11G11B10_FLOAT:
        made.part[0] = small_float(word, 6);
        made.part[1] = small_float(tb_lanes_right_by(word, 11), 6);
        made.part[2] = small_float(tb_lanes_right_by(word, 22), 5);
        break;
    case TB_RHI_FORMAT_R16_FLOAT:
        made.part[0] = half_float(word);
        break;
    case TB_RHI_FORMAT_R16G16_FLOAT:
        made.part[0] = half_float(word);
        made.part[1] = half_float(tb_lanes_right_by(word, 16));
        break;
    case TB_RHI_FORMAT_R16G16B16A16_FLOAT:
        made.part[0] = half_float(word);
        made.part[1] = half_float(tb_lanes_right_by(word, 16));
        made.part[2] = half_float(raw->word[1]);
        made.part[3] = half_float(tb_lanes_right_by(raw->word[1], 16));
        break;
    case TB_RHI_FORMAT_R32G32_FLOAT:
        made.part[1] = raw->word[1];
        break;
    case TB_RHI_FORMAT_R32G32B32_FLOAT:
        made.part[1] = raw->word[1];
        made.part[2] = raw->word[2];
        break;
    case TB_RHI_FORMAT_R32G32B32A32_FLOAT:
        made.part[1] = raw->word[1];
        made.part[2] = raw->word[2];
        made.part[3] = raw->word[3];
        break;
    case TB_RHI_FORMAT_D24_UNORM_S8_UINT:
        made.part[0] = unorm(word, 0, 24);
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

tb_lanes4 tb_soft_decode(tb_rhi_format format, const tb_lanes words[4])
{
    const raw_texels raw = {{words[0], words[1], words[2], words[3]}};

    return decode(format, &raw);
}

/* sRGB's color as light, by a cubic within half a hundredth of its curve. */
static void to_light(tb_lanes4 *color)
{
    for (int part = 0; part < 3; part++)
    {
        const tb_lanes a = color->part[part];
        tb_lanes sum = tb_lanes_number(0.305306011f);
        sum = tb_lanes_step(sum, a, 0.682171111f);
        sum = tb_lanes_step(sum, a, 0.012522878f);
        color->part[part] = tb_lanes_mul_f(sum, a);
    }
}

/* ---------------------------------------------------------------------------
 * Levels.
 * ------------------------------------------------------------------------- */

/* The level nearest to each lane's number, of its layer. */
static levels choose_levels(const tb_soft_texture *texture, const uint32_t layers[4],
                            tb_lanes level)
{
    const tb_lanes last = tb_lanes_number((float)(texture->level_count - 1u));
    const tb_lanes kept = tb_lanes_min_f(tb_lanes_max_f(level, tb_lanes_bits(0u)), last);
    uint32_t numbers[4] = {0};
    uint32_t widths[4] = {0};
    uint32_t heights[4] = {0};
    levels chosen = {
        {0}, tb_lanes_bits(0u), tb_lanes_bits(0u), tb_lanes_bits(0u), tb_lanes_bits(0u)};

    tb_lanes_store(numbers, tb_lanes_nearest_i(kept));
    for (int lane = 0; lane < 4; lane++)
    {
        chosen.of[lane] = &texture->levels[layers[lane] * texture->level_count + numbers[lane]];
        widths[lane] = chosen.of[lane]->width;
        heights[lane] = chosen.of[lane]->height;
    }
    chosen.width = tb_lanes_i_to_f(tb_lanes_load(widths));
    chosen.height = tb_lanes_i_to_f(tb_lanes_load(heights));
    chosen.last_x = tb_lanes_sub_i(tb_lanes_load(widths), tb_lanes_bits(1u));
    chosen.last_y = tb_lanes_sub_i(tb_lanes_load(heights), tb_lanes_bits(1u));
    return chosen;
}

static tb_lanes sum_of_squares(tb_lanes a, tb_lanes b)
{
    return tb_lanes_add_f(tb_lanes_mul_f(a, a), tb_lanes_mul_f(b, b));
}

/* The level at which a step from pixel to pixel is a texel, for the squares of the steps
 * across and down in texels of the first level. */
static tb_lanes level_of_squares(const tb_rhi_sampler_desc *sampler, tb_lanes across, tb_lanes down)
{
    const tb_lanes half = tb_lanes_number(0.5f);

    if (sampler->anisotropy > 1)
    {
        /* Where a surface leans away, half way between what is sharp along it
         * and what is smooth across it, for no more texels read. */
        const tb_lanes product = tb_lanes_mul_f(across, down);
        return tb_lanes_mul_f(tb_lanes_log2_f(product), tb_lanes_number(0.25f));
    }
    return tb_lanes_mul_f(tb_lanes_log2_f(tb_lanes_max_f(across, down)), half);
}

/* That of a quad, by where its pixels are in texels of the first level. */
static tb_lanes level_of_steps(const tb_rhi_sampler_desc *sampler, tb_lanes u, tb_lanes v)
{
    return level_of_squares(sampler, sum_of_squares(tb_lanes_ddx_f(u), tb_lanes_ddx_f(v)),
                            sum_of_squares(tb_lanes_ddy_f(u), tb_lanes_ddy_f(v)));
}

/* ---------------------------------------------------------------------------
 * Sampling.
 * ------------------------------------------------------------------------- */

/* A coordinate brought where an address mode puts it: from 0 to 1. */
static tb_lanes wrap(tb_rhi_address address, tb_lanes at)
{
    if (address == TB_RHI_ADDRESS_REPEAT)
    {
        return tb_lanes_frac_f(at);
    }
    if (address == TB_RHI_ADDRESS_MIRROR)
    {
        const tb_lanes half = tb_lanes_mul_f(at, tb_lanes_number(0.5f));
        const tb_lanes twice = tb_lanes_mul_f(tb_lanes_frac_f(half), tb_lanes_number(2.0f));
        const tb_lanes one = tb_lanes_number(1.0f);
        return tb_lanes_sub_f(one, tb_lanes_abs_f(tb_lanes_sub_f(twice, one)));
    }
    return at;
}

/* A column or a row beside one that `wrap` gave, within the texture. */
static tb_lanes within(tb_rhi_address address, tb_lanes at, tb_lanes last)
{
    const tb_lanes zero = tb_lanes_bits(0u);
    const tb_lanes below = tb_lanes_lt_i(at, zero);
    const tb_lanes above = tb_lanes_lt_i(last, at);

    if (address == TB_RHI_ADDRESS_REPEAT)
    {
        return tb_lanes_select(below, last, tb_lanes_select(above, zero, at));
    }
    return tb_lanes_select(below, zero, tb_lanes_select(above, last, at));
}

static tb_lanes blend(tb_lanes a, tb_lanes b, tb_lanes share)
{
    return tb_lanes_add_f(a, tb_lanes_mul_f(share, tb_lanes_sub_f(b, a)));
}

/* The lanes whose texel is read: all, or with a border those within the texture. */
static uint32_t read_lanes(const tb_rhi_sampler_desc *sampler, const levels *from, tb_lanes x,
                           tb_lanes y)
{
    tb_lanes outside = tb_lanes_bits(0u);

    if (sampler->address_u == TB_RHI_ADDRESS_BORDER)
    {
        outside = tb_lanes_lt_u(from->last_x, x);
    }
    if (sampler->address_v == TB_RHI_ADDRESS_BORDER)
    {
        outside = tb_lanes_or(outside, tb_lanes_lt_u(from->last_y, y));
    }
    return tb_lanes_set(tb_lanes_not(outside));
}

/* The texel at a column and a row that may be just outside. */
static tb_lanes4 read_beside(tb_rhi_format format, const tb_rhi_sampler_desc *sampler,
                             const levels *from, tb_lanes x, tb_lanes y)
{
    const uint32_t inside = read_lanes(sampler, from, x, y);
    const raw_texels raw =
        gather(from, tb_rhi_format_size(format), within(sampler->address_u, x, from->last_x),
               within(sampler->address_v, y, from->last_y), inside);
    tb_lanes4 texel = decode(format, &raw);

    if (inside != 0xfu)
    {
        /* A border is transparent, and what was not read has no alpha of its own. */
        const uint32_t read[4] = {0u - (inside & 1u), 0u - ((inside >> 1) & 1u),
                                  0u - ((inside >> 2) & 1u), 0u - (inside >> 3)};
        texel.part[3] = tb_lanes_and(texel.part[3], tb_lanes_load(read));
    }
    return texel;
}

/* The four texels around a place in each lane, for a format of one word or two: first the
 * upper left, the upper right, and the two below. False, and nothing read, where one of
 * them is outside its level, and so is the address mode's to say. */
static bool gather_within(const levels *from, uint32_t bytes, tb_lanes left, tb_lanes top,
                          raw_texels texels[4])
{
    const tb_lanes outside = tb_lanes_or(tb_lanes_not(tb_lanes_lt_u(left, from->last_x)),
                                         tb_lanes_not(tb_lanes_lt_u(top, from->last_y)));
    uint32_t columns[4] = {0};
    uint32_t rows[4] = {0};
    tb_lanes above[4] = {left, left, left, left};
    tb_lanes below[4] = {left, left, left, left};

    if (tb_lanes_any(outside))
    {
        return false;
    }
    tb_lanes_store(columns, left);
    tb_lanes_store(rows, top);
    for (uint32_t lane = 0; lane < 4; lane++)
    {
        const tb_soft_level *const level = from->of[lane];
        const uint8_t *const at =
            level->texels + (size_t)rows[lane] * level->pitch + (size_t)columns[lane] * bytes;
        uint32_t words[8] = {0};
        if (bytes == 4)
        {
            memcpy(words, at, 8);
            memcpy(words + 2, at + level->pitch, 8);
        }
        else
        {
            memcpy(words, at, 16);
            memcpy(words + 4, at + level->pitch, 16);
        }
        above[lane] = tb_lanes_load(words);
        below[lane] = tb_lanes_load(words + 4);
    }
    tb_lanes_transpose(above);
    if (bytes == 4)
    {
        for (int texel = 0; texel < 4; texel++)
        {
            texels[texel].word[0] = above[texel];
        }
        return true;
    }
    tb_lanes_transpose(below);
    for (int word = 0; word < 2; word++)
    {
        texels[0].word[word] = above[word];
        texels[1].word[word] = above[word + 2];
        texels[2].word[word] = below[word];
        texels[3].word[word] = below[word + 2];
    }
    return true;
}

static tb_lanes4 sample_levels(const tb_soft_texture *texture, const tb_rhi_sampler_desc *sampler,
                               const levels *from, tb_lanes u, tb_lanes v)
{
    const tb_lanes one = tb_lanes_bits(1u);
    tb_lanes x = tb_lanes_mul_f(wrap(sampler->address_u, u), from->width);
    tb_lanes y = tb_lanes_mul_f(wrap(sampler->address_v, v), from->height);
    tb_lanes4 color = {{x, x, x, x}};

    if (sampler->min_filter == TB_RHI_FILTER_NEAREST &&
        sampler->mag_filter == TB_RHI_FILTER_NEAREST)
    {
        color = read_beside(texture->format, sampler, from, tb_lanes_f_to_i(tb_lanes_floor_f(x)),
                            tb_lanes_f_to_i(tb_lanes_floor_f(y)));
    }
    else
    {
        x = tb_lanes_sub_f(x, tb_lanes_number(0.5f));
        y = tb_lanes_sub_f(y, tb_lanes_number(0.5f));
        const tb_lanes left = tb_lanes_floor_f(x);
        const tb_lanes top = tb_lanes_floor_f(y);
        const tb_lanes right_share = tb_lanes_sub_f(x, left);
        const tb_lanes bottom_share = tb_lanes_sub_f(y, top);
        const tb_lanes x0 = tb_lanes_f_to_i(left);
        const tb_lanes y0 = tb_lanes_f_to_i(top);
        raw_texels raw[4] = {{{x0, x0, x0, x0}}};
        tb_lanes4 texels[4] = {{{x0, x0, x0, x0}}};
        const uint32_t bytes = tb_rhi_format_size(texture->format);
        if ((bytes == 4 || bytes == 8) && gather_within(from, bytes, x0, y0, raw))
        {
            for (int texel = 0; texel < 4; texel++)
            {
                texels[texel] = decode(texture->format, &raw[texel]);
            }
        }
        else
        {
            const tb_lanes x1 = tb_lanes_add_i(x0, one);
            const tb_lanes y1 = tb_lanes_add_i(y0, one);
            texels[0] = read_beside(texture->format, sampler, from, x0, y0);
            texels[1] = read_beside(texture->format, sampler, from, x1, y0);
            texels[2] = read_beside(texture->format, sampler, from, x0, y1);
            texels[3] = read_beside(texture->format, sampler, from, x1, y1);
        }
        for (int part = 0; part < 4; part++)
        {
            const tb_lanes above = blend(texels[0].part[part], texels[1].part[part], right_share);
            const tb_lanes below = blend(texels[2].part[part], texels[3].part[part], right_share);
            color.part[part] = blend(above, below, bottom_share);
        }
    }
    if (is_srgb(texture->format))
    {
        /* After the blend, which costs a quarter of doing it before. */
        to_light(&color);
    }
    return color;
}

static tb_lanes4 nothing(void)
{
    const tb_lanes zero = tb_lanes_bits(0u);
    const tb_lanes4 none = {{zero, zero, zero, zero}};

    return none;
}

static bool can_sample(const tb_soft_resource *texture, const tb_soft_resource *sampler,
                       uint32_t layers)
{
    return texture->texture != NULL && sampler->sampler != NULL &&
           texture->texture->level_count > 0 && texture->texture->layer_count >= layers;
}

tb_lanes4 tb_soft_sample_level(const tb_soft_resource *texture, const tb_soft_resource *sampler,
                               tb_lanes u, tb_lanes v, tb_lanes level)
{
    static const uint32_t first[4] = {0};

    if (!can_sample(texture, sampler, 1))
    {
        return nothing();
    }
    const levels chosen = choose_levels(texture->texture, first, level);
    return sample_levels(texture->texture, sampler->sampler, &chosen, u, v);
}

tb_lanes4 tb_soft_sample(const tb_soft_resource *texture, const tb_soft_resource *sampler,
                         tb_lanes u, tb_lanes v, tb_lanes bias)
{
    if (!can_sample(texture, sampler, 1))
    {
        return nothing();
    }
    if (texture->texture->level_count == 1)
    {
        return tb_soft_sample_level(texture, sampler, u, v, tb_lanes_bits(0u));
    }
    const tb_soft_level *const whole = &texture->texture->levels[0];
    const tb_lanes level =
        level_of_steps(sampler->sampler, tb_lanes_mul_f(u, tb_lanes_number((float)whole->width)),
                       tb_lanes_mul_f(v, tb_lanes_number((float)whole->height)));
    const tb_lanes added = tb_lanes_add_f(bias, tb_lanes_number(sampler->sampler->mip_bias));
    return tb_soft_sample_level(texture, sampler, u, v, tb_lanes_add_f(level, added));
}

tb_lanes4 tb_soft_sample_grad(const tb_soft_resource *texture, const tb_soft_resource *sampler,
                              tb_lanes u, tb_lanes v, tb_lanes across_u, tb_lanes across_v,
                              tb_lanes down_u, tb_lanes down_v)
{
    if (!can_sample(texture, sampler, 1))
    {
        return nothing();
    }
    const tb_lanes width = tb_lanes_number((float)texture->texture->levels[0].width);
    const tb_lanes height = tb_lanes_number((float)texture->texture->levels[0].height);
    const tb_lanes across =
        sum_of_squares(tb_lanes_mul_f(across_u, width), tb_lanes_mul_f(across_v, height));
    const tb_lanes down =
        sum_of_squares(tb_lanes_mul_f(down_u, width), tb_lanes_mul_f(down_v, height));
    const tb_lanes level = level_of_squares(sampler->sampler, across, down);
    return tb_soft_sample_level(texture, sampler, u, v,
                                tb_lanes_add_f(level, tb_lanes_number(sampler->sampler->mip_bias)));
}

/* ---------------------------------------------------------------------------
 * Cubes.
 * ------------------------------------------------------------------------- */

/* Where directions meet the faces of a cube. */
typedef struct cube_place
{
    uint32_t faces[4];
    tb_lanes u, v; /* from 0 to 1 over the face */
} cube_place;

static cube_place meet_cube(tb_lanes x, tb_lanes y, tb_lanes z)
{
    const tb_lanes zero = tb_lanes_bits(0u);
    const tb_lanes half = tb_lanes_number(0.5f);
    const tb_lanes far_x = tb_lanes_abs_f(x);
    const tb_lanes far_y = tb_lanes_abs_f(y);
    const tb_lanes far_z = tb_lanes_abs_f(z);
    const tb_lanes on_z = tb_lanes_and(tb_lanes_le_f(far_x, far_z), tb_lanes_le_f(far_y, far_z));
    const tb_lanes on_y = tb_lanes_and(tb_lanes_not(on_z), tb_lanes_le_f(far_x, far_y));
    const tb_lanes most = tb_lanes_select(on_z, far_z, tb_lanes_select(on_y, far_y, far_x));
    const tb_lanes along = tb_lanes_select(on_z, z, tb_lanes_select(on_y, y, x));
    const tb_lanes back = tb_lanes_lt_f(along, zero);
    const tb_lanes turned = tb_lanes_and(along, tb_lanes_bits(0x80000000u));
    /* Across, +X is -z, -X is z, +Z is x and -Z is -x, and Y's two are x. Down, X's
     * and Z's four are -y, +Y is z and -Y is -z. */
    const tb_lanes across =
        tb_lanes_select(on_y, x, tb_lanes_xor(turned, tb_lanes_select(on_z, x, tb_lanes_neg_f(z))));
    const tb_lanes down = tb_lanes_select(on_y, tb_lanes_xor(turned, z), tb_lanes_neg_f(y));
    const tb_lanes scale = tb_lanes_div_f(half, most);
    const tb_lanes axis =
        tb_lanes_select(on_z, tb_lanes_bits(4u), tb_lanes_and(on_y, tb_lanes_bits(2u)));
    cube_place met = {{0},
                      tb_lanes_add_f(tb_lanes_mul_f(across, scale), half),
                      tb_lanes_add_f(tb_lanes_mul_f(down, scale), half)};

    tb_lanes_store(met.faces, tb_lanes_add_i(axis, tb_lanes_and(back, tb_lanes_bits(1u))));
    return met;
}

tb_lanes4 tb_soft_sample_cube_level(const tb_soft_resource *texture,
                                    const tb_soft_resource *sampler, tb_lanes x, tb_lanes y,
                                    tb_lanes z, tb_lanes level)
{
    if (!can_sample(texture, sampler, TB_SOFT_FACES))
    {
        return nothing();
    }
    /* A face ends at its edges, whatever the sampler says of coordinates. */
    tb_rhi_sampler_desc clamped = *sampler->sampler;
    clamped.address_u = TB_RHI_ADDRESS_CLAMP;
    clamped.address_v = TB_RHI_ADDRESS_CLAMP;
    const cube_place met = meet_cube(x, y, z);
    const levels chosen = choose_levels(texture->texture, met.faces, level);
    return sample_levels(texture->texture, &clamped, &chosen, met.u, met.v);
}

tb_lanes4 tb_soft_sample_cube(const tb_soft_resource *texture, const tb_soft_resource *sampler,
                              tb_lanes x, tb_lanes y, tb_lanes z, tb_lanes bias)
{
    if (!can_sample(texture, sampler, TB_SOFT_FACES))
    {
        return nothing();
    }
    /* How far apart the quad's directions are where they meet the cube, which does
     * not ask that they meet one face. */
    const tb_lanes most =
        tb_lanes_max_f(tb_lanes_max_f(tb_lanes_abs_f(x), tb_lanes_abs_f(y)), tb_lanes_abs_f(z));
    const tb_lanes texels = tb_lanes_number(0.5f * (float)texture->texture->levels[0].width);
    const tb_lanes scale = tb_lanes_div_f(texels, most);
    const tb_lanes on_x = tb_lanes_mul_f(x, scale);
    const tb_lanes on_y = tb_lanes_mul_f(y, scale);
    const tb_lanes on_z = tb_lanes_mul_f(z, scale);
    const tb_lanes step_x = tb_lanes_ddx_f(on_z);
    const tb_lanes step_y = tb_lanes_ddy_f(on_z);
    const tb_lanes across = tb_lanes_add_f(
        sum_of_squares(tb_lanes_ddx_f(on_x), tb_lanes_ddx_f(on_y)), tb_lanes_mul_f(step_x, step_x));
    const tb_lanes down = tb_lanes_add_f(sum_of_squares(tb_lanes_ddy_f(on_x), tb_lanes_ddy_f(on_y)),
                                         tb_lanes_mul_f(step_y, step_y));
    const tb_lanes level =
        tb_lanes_mul_f(tb_lanes_log2_f(tb_lanes_max_f(across, down)), tb_lanes_number(0.5f));
    const tb_lanes added = tb_lanes_add_f(bias, tb_lanes_number(sampler->sampler->mip_bias));
    return tb_soft_sample_cube_level(texture, sampler, x, y, z, tb_lanes_add_f(level, added));
}

/* ---------------------------------------------------------------------------
 * Loads.
 * ------------------------------------------------------------------------- */

tb_lanes4 tb_soft_texel(const tb_soft_resource *texture, tb_lanes x, tb_lanes y, tb_lanes level)
{
    static const uint32_t first[4] = {0};

    if (texture->texture == NULL || texture->texture->level_count == 0)
    {
        return nothing();
    }
    const tb_soft_texture *const of = texture->texture;
    const levels chosen = choose_levels(of, first, tb_lanes_i_to_f(level));
    const tb_lanes there = tb_lanes_lt_u(level, tb_lanes_bits(of->level_count));
    const tb_lanes outside =
        tb_lanes_or(tb_lanes_lt_u(chosen.last_x, x), tb_lanes_lt_u(chosen.last_y, y));
    const tb_lanes inside = tb_lanes_and(there, tb_lanes_not(outside));
    const raw_texels raw =
        gather(&chosen, tb_rhi_format_size(of->format), x, y, tb_lanes_set(inside));
    tb_lanes4 texel = decode(of->format, &raw);

    if (is_srgb(of->format))
    {
        to_light(&texel);
    }
    texel.part[3] = tb_lanes_and(texel.part[3], inside);
    return texel;
}

tb_lanes4 tb_soft_load(const tb_soft_resource *buffer, tb_lanes at)
{
    uint32_t offsets[4] = {0};
    tb_lanes4 loaded = {{at, at, at, at}};

    tb_lanes_store(offsets, at);
    for (int lane = 0; lane < 4; lane++)
    {
        uint32_t words[4] = {0};
        /* A load is of whole words, as a GPU's is. */
        const uint32_t from = offsets[lane] & ~3u;
        const uint32_t rest = from < buffer->size ? buffer->size - from : 0u;
        if (rest >= sizeof(words))
        {
            memcpy(words, buffer->bytes + from, sizeof(words));
        }
        else if (rest > 0)
        {
            memcpy(words, buffer->bytes + from, rest);
        }
        loaded.part[lane] = tb_lanes_load(words);
    }
    tb_lanes_transpose(loaded.part);
    return loaded;
}
