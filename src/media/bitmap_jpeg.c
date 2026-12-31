/* JPEG files (ITU T.81): baseline, extended sequential and progressive, of 8
 * bits a sample and Huffman coded, gray or color, at any sampling.
 *
 * A file is segments, each a marker and its bytes, and scans of entropy-coded
 * blocks of 8 by 8. A sequential scan holds its components' blocks whole, so
 * each block becomes samples as it is read; a progressive file's scans each
 * add bits to blocks that are kept until the last. Every size, index and code
 * is checked against what there is: the file is untrusted. */
#include "bitmap_jpeg.h"

#include "badger/assert.h"
#include "badger/memory.h"

#include <string.h>

/* Markers. */
#define JPEG_SOF0 0xC0u /* Baseline. */
#define JPEG_SOF1 0xC1u /* Extended sequential. */
#define JPEG_SOF2 0xC2u /* Progressive. */
#define JPEG_DHT 0xC4u
#define JPEG_SOF15 0xCFu
#define JPEG_RST0 0xD0u
#define JPEG_RST7 0xD7u
#define JPEG_SOI 0xD8u
#define JPEG_EOI 0xD9u
#define JPEG_SOS 0xDAu
#define JPEG_DQT 0xDBu
#define JPEG_DRI 0xDDu
#define JPEG_APP0 0xE0u
#define JPEG_APP14 0xEEu

/* Adobe's segment: its name, versions and flags, then how color is stored. */
#define JPEG_ADOBE_BYTES 12u
#define JPEG_ADOBE_TRANSFORM_AT 11u
#define JPEG_ADOBE_RGB 0u

/* The most scans read. A picture has about ten; each costs a pass over every
 * block, which a small file could ask for again and again. */
#define JPEG_MOST_SCANS 512u

/* Where each coefficient of a block is, in the order files store them. */
static const uint8_t jpeg_zigzag[JPEG_BLOCK] = {
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
    41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
    30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

static uint32_t jpeg_u16(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] << 8 | bytes[1];
}

static tb_bitmap_result jpeg_malformed(const jpeg_decoder *decoder, size_t offset,
                                       const char *reason)
{
    return tb_bitmap_fail(decoder->error, TB_BITMAP_MALFORMED, offset, reason);
}

/* ---------------------------------------------------------------------------
 * Bits, and Huffman codes.
 * ------------------------------------------------------------------------- */

/* Have at least 25 bits, zeros once a marker or the file's end is reached:
 * what is taken of those is found by jpeg_bits_missing(). */
static void jpeg_fill(jpeg_decoder *decoder)
{
    jpeg_bits *const bits = &decoder->bits;

    while (bits->count <= 24u)
    {
        uint32_t byte = 0;
        const size_t at = decoder->at;
        if (at < decoder->length && decoder->bytes[at] != 0xFFu)
        {
            byte = decoder->bytes[at];
            decoder->at++;
        }
        else if (at + 1u < decoder->length && decoder->bytes[at + 1u] == 0)
        {
            byte = 0xFFu;
            decoder->at += 2u;
        }
        else
        {
            bits->padding += 8u;
        }
        bits->held |= byte << (24u - bits->count);
        bits->count += 8u;
    }
}

/* Whether more bits were taken than the scan has. */
static bool jpeg_bits_missing(const jpeg_decoder *decoder)
{
    return decoder->bits.count < decoder->bits.padding;
}

static void jpeg_skip(jpeg_bits *bits, uint32_t count)
{
    bits->held <<= count;
    bits->count -= count;
}

/* A number of `count` bits, 0 to 16. */
static uint32_t jpeg_take(jpeg_decoder *decoder, uint32_t count)
{
    if (count == 0)
    {
        return 0;
    }
    jpeg_fill(decoder);
    const uint32_t value = decoder->bits.held >> (32u - count);
    jpeg_skip(&decoder->bits, count);
    return value;
}

/* A number of `count` bits whose first bit is its sign: 1 for positive. */
static int32_t jpeg_take_signed(jpeg_decoder *decoder, uint32_t count)
{
    if (count == 0)
    {
        return 0;
    }
    const int32_t value = (int32_t)jpeg_take(decoder, count);
    const int32_t half = (int32_t)1 << (count - 1u);
    return value >= half ? value : value - 2 * half + 1;
}

/* The next symbol of a table; -1 for a code it does not have. */
static int jpeg_symbol(jpeg_decoder *decoder, const jpeg_table *table)
{
    jpeg_fill(decoder);
    const uint32_t held = decoder->bits.held;
    const uint32_t quick = table->quick[held >> (32u - JPEG_QUICK_BITS)];
    if (quick != 0)
    {
        jpeg_skip(&decoder->bits, quick >> 8);
        return (int)(quick & 0xFFu);
    }
    for (uint32_t length = JPEG_QUICK_BITS + 1u; length <= JPEG_LONGEST_CODE; length++)
    {
        const uint32_t code = held >> (32u - length);
        if (code >= table->first[length] && code - table->first[length] < table->count[length])
        {
            jpeg_skip(&decoder->bits, length);
            return table->symbols[table->offset[length] + (code - table->first[length])];
        }
    }
    return -1;
}

/* Work out a table's codes from how many there are of each length; false when
 * there are more than the lengths have room for. */
static bool jpeg_table_build(jpeg_table *table)
{
    uint32_t code = 0;
    uint32_t offset = 0;

    memset(table->quick, 0, sizeof(table->quick));
    for (uint32_t length = 1; length <= JPEG_LONGEST_CODE; length++)
    {
        code <<= 1;
        table->first[length] = code;
        table->offset[length] = offset;
        if (code + table->count[length] > (uint32_t)1 << length)
        {
            return false;
        }
        for (uint32_t index = 0; index < table->count[length] && length <= JPEG_QUICK_BITS; index++)
        {
            const uint32_t spare = JPEG_QUICK_BITS - length;
            const uint32_t from = (code + index) << spare;
            for (uint32_t fill = 0; fill < (uint32_t)1 << spare; fill++)
            {
                table->quick[from + fill] =
                    (uint16_t)(length << 8 | table->symbols[offset + index]);
            }
        }
        code += table->count[length];
        offset += table->count[length];
    }
    return true;
}

/* ---------------------------------------------------------------------------
 * Blocks.
 * ------------------------------------------------------------------------- */

static int16_t jpeg_clamp_coefficient(int32_t value)
{
    if (value > INT16_MAX)
    {
        return INT16_MAX;
    }
    return value < INT16_MIN ? INT16_MIN : (int16_t)value;
}

/* The next difference of a component's first coefficient, added. */
static bool jpeg_read_dc(jpeg_decoder *decoder, jpeg_component *component)
{
    const int size = jpeg_symbol(decoder, &decoder->tables[0][component->dc_table]);

    if (size < 0 || size > 11)
    {
        return false;
    }
    component->dc =
        jpeg_clamp_coefficient(component->dc + jpeg_take_signed(decoder, (uint32_t)size));
    return true;
}

/* A block whole, as a sequential scan holds it. */
static bool jpeg_read_block(jpeg_decoder *decoder, jpeg_component *component, int16_t *block)
{
    const jpeg_table *const table = &decoder->tables[1][component->ac_table];

    if (!jpeg_read_dc(decoder, component))
    {
        return false;
    }
    block[0] = (int16_t)component->dc;
    for (uint32_t index = 1; index < JPEG_BLOCK; index++)
    {
        const int symbol = jpeg_symbol(decoder, table);
        if (symbol < 0)
        {
            return false;
        }
        const uint32_t size = (uint32_t)symbol & 15u;
        const uint32_t zeros = (uint32_t)symbol >> 4;
        if (size == 0 && zeros != 15u)
        {
            break;
        }
        index += zeros;
        if (index >= JPEG_BLOCK)
        {
            return false;
        }
        block[jpeg_zigzag[index]] = (int16_t)jpeg_take_signed(decoder, size);
    }
    return true;
}

/* The first bits of a progressive block's first coefficient, or one more. */
static bool jpeg_read_dc_bits(jpeg_decoder *decoder, jpeg_component *component, int16_t *block)
{
    const jpeg_scan *const scan = &decoder->scan;

    if (scan->high != 0)
    {
        if (jpeg_take(decoder, 1) != 0)
        {
            block[0] = (int16_t)(block[0] | (int16_t)(1 << scan->low));
        }
        return true;
    }
    if (!jpeg_read_dc(decoder, component))
    {
        return false;
    }
    block[0] = jpeg_clamp_coefficient(component->dc * (1 << scan->low));
    return true;
}

/* Begin a run of blocks with nothing more in this scan, this block included:
 * its length is a bit and the `bits` that follow. */
static void jpeg_begin_run(jpeg_decoder *decoder, uint32_t bits)
{
    decoder->scan.blocks_done = ((uint32_t)1 << bits) + jpeg_take(decoder, bits);
}

/* The first bits of a progressive block's band of coefficients. */
static bool jpeg_read_band(jpeg_decoder *decoder, const jpeg_component *component, int16_t *block)
{
    jpeg_scan *const scan = &decoder->scan;
    const jpeg_table *const table = &decoder->tables[1][component->ac_table];

    if (scan->blocks_done > 0)
    {
        scan->blocks_done--;
        return true;
    }
    for (uint32_t index = scan->from; index <= scan->to; index++)
    {
        const int symbol = jpeg_symbol(decoder, table);
        if (symbol < 0)
        {
            return false;
        }
        const uint32_t size = (uint32_t)symbol & 15u;
        const uint32_t zeros = (uint32_t)symbol >> 4;
        if (size == 0 && zeros != 15u)
        {
            jpeg_begin_run(decoder, zeros);
            scan->blocks_done--;
            break;
        }
        index += zeros;
        if (index > scan->to)
        {
            return false;
        }
        block[jpeg_zigzag[index]] =
            jpeg_clamp_coefficient(jpeg_take_signed(decoder, size) * (1 << scan->low));
    }
    return true;
}

/* One more bit of a coefficient that has some: away from zero. */
static void jpeg_refine(jpeg_decoder *decoder, int16_t *coefficient)
{
    const int32_t bit = (int32_t)1 << decoder->scan.low;

    if (jpeg_take(decoder, 1) != 0)
    {
        *coefficient = jpeg_clamp_coefficient(*coefficient + (*coefficient > 0 ? bit : -bit));
    }
}

/* Refine the coefficients that are not zero from `index` on, and pass over
 * `zeros` that are; where the next zero after those is, or one past the band. */
static uint32_t jpeg_refine_past(jpeg_decoder *decoder, int16_t *block, uint32_t index,
                                 uint32_t zeros)
{
    for (; index <= decoder->scan.to; index++)
    {
        int16_t *const coefficient = &block[jpeg_zigzag[index]];
        if (*coefficient != 0)
        {
            jpeg_refine(decoder, coefficient);
            continue;
        }
        if (zeros == 0)
        {
            break;
        }
        zeros--;
    }
    return index;
}

/* One more bit of a progressive block's band of coefficients. */
static bool jpeg_refine_band(jpeg_decoder *decoder, const jpeg_component *component, int16_t *block)
{
    jpeg_scan *const scan = &decoder->scan;
    const jpeg_table *const table = &decoder->tables[1][component->ac_table];
    uint32_t index = scan->from;

    while (index <= scan->to && scan->blocks_done == 0)
    {
        const int symbol = jpeg_symbol(decoder, table);
        if (symbol < 0 || ((uint32_t)symbol & 15u) > 1u)
        {
            return false;
        }
        const uint32_t zeros = (uint32_t)symbol >> 4;
        const bool appears = ((uint32_t)symbol & 15u) != 0;
        if (!appears && zeros != 15u)
        {
            jpeg_begin_run(decoder, zeros);
            break;
        }
        int32_t value = 0;
        if (appears)
        {
            const int32_t bit = (int32_t)1 << scan->low;
            value = jpeg_take(decoder, 1) != 0 ? bit : -bit;
        }
        index = jpeg_refine_past(decoder, block, index, zeros);
        if (index > scan->to)
        {
            return !appears;
        }
        block[jpeg_zigzag[index]] = (int16_t)value;
        index++;
    }
    if (scan->blocks_done > 0)
    {
        (void)jpeg_refine_past(decoder, block, index, JPEG_BLOCK);
        scan->blocks_done--;
    }
    return true;
}

static bool jpeg_read_progressive(jpeg_decoder *decoder, jpeg_component *component, int16_t *block)
{
    if (decoder->scan.from == 0)
    {
        return jpeg_read_dc_bits(decoder, component, block);
    }
    if (decoder->scan.high == 0)
    {
        return jpeg_read_band(decoder, component, block);
    }
    return jpeg_refine_band(decoder, component, block);
}

/* ---------------------------------------------------------------------------
 * Scans.
 * ------------------------------------------------------------------------- */

/* Read a block of a component: into its samples, or into the coefficients a
 * progressive file keeps. */
static bool jpeg_scan_block(jpeg_decoder *decoder, jpeg_component *component, uint32_t column,
                            uint32_t row)
{
    const size_t index = (size_t)row * component->blocks_across + column;
    int16_t block[JPEG_BLOCK] = {0};

    if (decoder->progressive)
    {
        return jpeg_read_progressive(decoder, component,
                                     &component->coefficients[index * JPEG_BLOCK]);
    }
    if (!jpeg_read_block(decoder, component, block))
    {
        return false;
    }
    jpeg_block_samples(block, decoder->quantizers[component->quantizer],
                       jpeg_block_place(component, column, row), component->stride);
    return true;
}

/* Read a unit of a scan: a block of its one component, or as many blocks of
 * each as they are sampled. */
static bool jpeg_scan_unit(jpeg_decoder *decoder, uint32_t column, uint32_t row)
{
    const jpeg_scan *const scan = &decoder->scan;

    if (scan->component_count == 1)
    {
        return jpeg_scan_block(decoder, &decoder->components[scan->components[0]], column, row);
    }
    for (uint32_t part = 0; part < scan->component_count; part++)
    {
        jpeg_component *const component = &decoder->components[scan->components[part]];
        const uint32_t blocks = component->across * component->down;
        for (uint32_t block = 0; block < blocks; block++)
        {
            if (!jpeg_scan_block(decoder, component,
                                 column * component->across + block % component->across,
                                 row * component->down + block / component->across))
            {
                return false;
            }
        }
    }
    return true;
}

/* Begin the scan's codes anew, at its start and after each restart marker. */
static void jpeg_restart(jpeg_decoder *decoder)
{
    decoder->bits = TB_LITERAL(jpeg_bits){0};
    decoder->scan.blocks_done = 0;
    for (uint32_t index = 0; index < decoder->component_count; index++)
    {
        decoder->components[index].dc = 0;
    }
}

/* Pass the restart marker that is due. */
static bool jpeg_pass_restart(jpeg_decoder *decoder)
{
    jpeg_restart(decoder);
    if (decoder->length - decoder->at < 2u || decoder->bytes[decoder->at] != 0xFFu ||
        decoder->bytes[decoder->at + 1u] < JPEG_RST0 ||
        decoder->bytes[decoder->at + 1u] > JPEG_RST7)
    {
        return false;
    }
    decoder->at += 2u;
    return true;
}

static tb_bitmap_result jpeg_read_scan(jpeg_decoder *decoder)
{
    const jpeg_component *const first = &decoder->components[decoder->scan.components[0]];
    const bool alone = decoder->scan.component_count == 1;
    const uint32_t across = alone ? (first->width + 7u) / JPEG_SIDE : decoder->units_across;
    const uint32_t down = alone ? (first->height + 7u) / JPEG_SIDE : decoder->units_down;
    const uint32_t units = across * down;

    jpeg_restart(decoder);
    for (uint32_t unit = 0; unit < units; unit++)
    {
        if (decoder->restart_interval != 0 && unit > 0 && unit % decoder->restart_interval == 0 &&
            !jpeg_pass_restart(decoder))
        {
            return jpeg_malformed(decoder, decoder->at, "a restart is missing");
        }
        const bool read = jpeg_scan_unit(decoder, unit % across, unit / across);
        if (jpeg_bits_missing(decoder))
        {
            return jpeg_malformed(decoder, decoder->at, "the pixels end early");
        }
        if (!read)
        {
            return jpeg_malformed(decoder, decoder->at, "a code that is none");
        }
    }
    return TB_BITMAP_OK;
}

/* ---------------------------------------------------------------------------
 * Segments. Each is given its bytes, after its length.
 * ------------------------------------------------------------------------- */

static tb_bitmap_result jpeg_read_quantizers(jpeg_decoder *decoder, const uint8_t *bytes,
                                             size_t length)
{
    const size_t base = (size_t)(bytes - decoder->bytes);
    size_t at = 0;

    while (at < length)
    {
        const uint32_t which = bytes[at] & 15u;
        const uint32_t wide = (uint32_t)bytes[at] >> 4;
        const size_t needed = (size_t)JPEG_BLOCK * (wide + 1u);
        if (which >= JPEG_TABLES || wide > 1u || length - at - 1u < needed)
        {
            return jpeg_malformed(decoder, base + at, "a table of steps that is damaged");
        }
        at++;
        for (uint32_t index = 0; index < JPEG_BLOCK; index++)
        {
            decoder->quantizers[which][jpeg_zigzag[index]] =
                (uint16_t)(wide != 0 ? jpeg_u16(&bytes[at + (size_t)index * 2u])
                                     : bytes[at + index]);
        }
        decoder->has_quantizer[which] = true;
        at += needed;
    }
    return TB_BITMAP_OK;
}

static tb_bitmap_result jpeg_read_tables(jpeg_decoder *decoder, const uint8_t *bytes, size_t length)
{
    const size_t base = (size_t)(bytes - decoder->bytes);
    size_t at = 0;

    while (at < length)
    {
        const size_t start = at;
        const uint32_t which = bytes[at] & 15u;
        const uint32_t kind = (uint32_t)bytes[at] >> 4;
        uint32_t symbols = 0;
        if (which >= JPEG_TABLES || kind > 1u || length - at < 1u + JPEG_LONGEST_CODE)
        {
            return jpeg_malformed(decoder, base + at, "a table of codes that is damaged");
        }
        jpeg_table *const table = &decoder->tables[kind][which];
        for (uint32_t code = 1; code <= JPEG_LONGEST_CODE; code++)
        {
            table->count[code] = bytes[at + code];
            symbols += table->count[code];
        }
        at += 1u + JPEG_LONGEST_CODE;
        table->given = false;
        if (symbols <= sizeof(table->symbols) && length - at >= symbols)
        {
            memcpy(table->symbols, &bytes[at], symbols);
            at += symbols;
            table->given = jpeg_table_build(table);
        }
        if (!table->given)
        {
            return jpeg_malformed(decoder, base + start, "a table of codes that is damaged");
        }
    }
    return TB_BITMAP_OK;
}

/* A component's line of the frame's header. */
static tb_bitmap_result jpeg_read_component(jpeg_decoder *decoder, const uint8_t *bytes,
                                            uint32_t index)
{
    jpeg_component *const component = &decoder->components[index];

    component->id = bytes[0];
    component->across = (uint32_t)bytes[1] >> 4;
    component->down = bytes[1] & 15u;
    component->quantizer = bytes[2];
    if (component->across == 0 || component->across > 4u || component->down == 0 ||
        component->down > 4u || component->quantizer >= JPEG_TABLES)
    {
        return jpeg_malformed(decoder, (size_t)(bytes - decoder->bytes),
                              "a component that is damaged");
    }
    for (uint32_t before = 0; before < index; before++)
    {
        if (decoder->components[before].id == component->id)
        {
            return jpeg_malformed(decoder, (size_t)(bytes - decoder->bytes),
                                  "a component given twice");
        }
    }
    if (component->across > decoder->most_across)
    {
        decoder->most_across = component->across;
    }
    if (component->down > decoder->most_down)
    {
        decoder->most_down = component->down;
    }
    return TB_BITMAP_OK;
}

/* Work out a component's size and take memory for its samples. */
static bool jpeg_lay_out(const jpeg_decoder *decoder, jpeg_component *component)
{
    component->width =
        (decoder->width * component->across + decoder->most_across - 1u) / decoder->most_across;
    component->height =
        (decoder->height * component->down + decoder->most_down - 1u) / decoder->most_down;
    component->blocks_across = decoder->units_across * component->across;
    component->blocks_down = decoder->units_down * component->down;
    component->stride = (size_t)component->blocks_across * JPEG_SIDE;
    const size_t blocks = (size_t)component->blocks_across * component->blocks_down;
    component->samples = (uint8_t *)tb_try_calloc(blocks, JPEG_BLOCK);
    if (decoder->progressive)
    {
        component->coefficients = (int16_t *)tb_try_calloc(blocks, JPEG_BLOCK * sizeof(int16_t));
    }
    return component->samples != NULL && (!decoder->progressive || component->coefficients != NULL);
}

/* What the frame's header says before its components: the picture's size, and
 * whether it is one this reads. */
static tb_bitmap_result jpeg_read_size(jpeg_decoder *decoder, const uint8_t *bytes)
{
    const size_t base = (size_t)(bytes - decoder->bytes);

    decoder->height = jpeg_u16(&bytes[1]);
    decoder->width = jpeg_u16(&bytes[3]);
    if (bytes[0] != 8u)
    {
        return tb_bitmap_fail(decoder->error, TB_BITMAP_UNSUPPORTED, base,
                              "samples that are not of 8 bits");
    }
    if (decoder->height == 0)
    {
        return tb_bitmap_fail(decoder->error, TB_BITMAP_UNSUPPORTED, base + 1u,
                              "a height given after the pixels");
    }
    if (bytes[5] == 4u)
    {
        return tb_bitmap_fail(decoder->error, TB_BITMAP_UNSUPPORTED, base + 5u, "colors in CMYK");
    }
    if (decoder->width == 0 || (bytes[5] != 1u && bytes[5] != 3u))
    {
        return jpeg_malformed(decoder, base, "a picture of no pixels or of no colors");
    }
    if (decoder->width > decoder->max_side || decoder->height > decoder->max_side ||
        (uint64_t)decoder->width * decoder->height > decoder->max_pixels)
    {
        return tb_bitmap_fail(decoder->error, TB_BITMAP_TOO_LARGE, base + 1u,
                              "an image over the limit");
    }
    return TB_BITMAP_OK;
}

static tb_bitmap_result jpeg_read_frame(jpeg_decoder *decoder, uint32_t marker,
                                        const uint8_t *bytes, size_t length)
{
    const size_t base = (size_t)(bytes - decoder->bytes);

    if (decoder->component_count != 0)
    {
        return jpeg_malformed(decoder, base, "a second picture");
    }
    if (length < 6u || length < 6u + (size_t)bytes[5] * 3u)
    {
        return jpeg_malformed(decoder, base, "the picture's header ends early");
    }
    decoder->progressive = marker == JPEG_SOF2;
    decoder->most_across = 1;
    decoder->most_down = 1;
    tb_bitmap_result result = jpeg_read_size(decoder, bytes);
    for (uint32_t index = 0; result == TB_BITMAP_OK && index < bytes[5]; index++)
    {
        result = jpeg_read_component(decoder, &bytes[6u + index * 3u], index);
    }
    if (result != TB_BITMAP_OK)
    {
        return result;
    }
    decoder->component_count = bytes[5];
    const uint32_t unit_width = decoder->most_across * JPEG_SIDE;
    const uint32_t unit_height = decoder->most_down * JPEG_SIDE;
    decoder->units_across = (decoder->width + unit_width - 1u) / unit_width;
    decoder->units_down = (decoder->height + unit_height - 1u) / unit_height;
    /* Each unit takes a bit at least: a file of fewer holds no such picture,
     * and nothing is allocated for what it claims. */
    if ((uint64_t)decoder->units_across * decoder->units_down >
        (uint64_t)(decoder->length - decoder->at) * 8u)
    {
        return jpeg_malformed(decoder, base, "the pixels end early");
    }
    for (uint32_t index = 0; index < decoder->component_count; index++)
    {
        /* coverage-off: the heap refuses blocks of the limits only when it is exhausted */
        if (!jpeg_lay_out(decoder, &decoder->components[index]))
        {
            return tb_bitmap_fail(decoder->error, TB_BITMAP_NO_MEMORY, TB_BITMAP_NO_OFFSET,
                                  "no memory for the pixels");
        }
        /* coverage-on */
    }
    return TB_BITMAP_OK;
}

/* Which component a scan's line names; the count of them for none. */
static uint32_t jpeg_component_of(const jpeg_decoder *decoder, uint32_t id)
{
    uint32_t index = 0;

    while (index < decoder->component_count && decoder->components[index].id != id)
    {
        index++;
    }
    return index;
}

/* Whether the coefficients and bits a scan says it holds are ones its kind of
 * file has. */
static bool jpeg_scan_sound(const jpeg_decoder *decoder)
{
    const jpeg_scan *const scan = &decoder->scan;

    if (!decoder->progressive)
    {
        return scan->from == 0 && scan->to == JPEG_BLOCK - 1u && scan->high == 0 && scan->low == 0;
    }
    if (scan->to >= JPEG_BLOCK || scan->from > scan->to || scan->low > 13u ||
        (scan->high != 0 && scan->high != scan->low + 1u))
    {
        return false;
    }
    /* The first coefficients come alone, and a band is of one component. */
    return scan->from == 0 ? scan->to == 0 : scan->component_count == 1;
}

/* Whether a scan's components have the tables they name. */
static bool jpeg_scan_ready(jpeg_decoder *decoder)
{
    const jpeg_scan *const scan = &decoder->scan;
    const bool first = scan->from == 0 && scan->high == 0;
    const bool rest = scan->to > 0;

    for (uint32_t part = 0; part < scan->component_count; part++)
    {
        jpeg_component *const component = &decoder->components[scan->components[part]];
        if ((first && !decoder->tables[0][component->dc_table].given) ||
            (rest && !decoder->tables[1][component->ac_table].given) ||
            !decoder->has_quantizer[component->quantizer] || (!first && !component->begun))
        {
            return false;
        }
        component->begun = true;
    }
    return true;
}

/* The scan's header: its components with their tables, and what of their
 * coefficients it holds; false when it is damaged. */
static bool jpeg_read_scan_header(jpeg_decoder *decoder, const uint8_t *bytes, size_t length)
{
    jpeg_scan *const scan = &decoder->scan;

    if (decoder->component_count == 0 || length < 1u || bytes[0] == 0 ||
        bytes[0] > decoder->component_count || length < 4u + (size_t)bytes[0] * 2u)
    {
        return false;
    }
    *scan = TB_LITERAL(jpeg_scan){.component_count = bytes[0]};
    for (uint32_t part = 0; part < scan->component_count; part++)
    {
        const uint8_t *const line = &bytes[1u + part * 2u];
        const uint32_t index = jpeg_component_of(decoder, line[0]);
        const uint32_t dc_table = (uint32_t)line[1] >> 4;
        const uint32_t ac_table = line[1] & 15u;
        const bool in_order = part == 0 || index > scan->components[part - 1u];
        if (index == decoder->component_count || !in_order || dc_table >= JPEG_TABLES ||
            ac_table >= JPEG_TABLES)
        {
            return false;
        }
        decoder->components[index].dc_table = dc_table;
        decoder->components[index].ac_table = ac_table;
        scan->components[part] = index;
    }
    const uint8_t *const rest = &bytes[1u + scan->component_count * 2u];
    scan->from = rest[0];
    scan->to = rest[1];
    scan->high = (uint32_t)rest[2] >> 4;
    scan->low = rest[2] & 15u;
    return jpeg_scan_sound(decoder);
}

static tb_bitmap_result jpeg_begin_scan(jpeg_decoder *decoder, const uint8_t *bytes, size_t length)
{
    const size_t base = (size_t)(bytes - decoder->bytes);

    if (!jpeg_read_scan_header(decoder, bytes, length))
    {
        return jpeg_malformed(decoder, base, "a scan's header that is damaged");
    }
    if (!jpeg_scan_ready(decoder))
    {
        return jpeg_malformed(decoder, base, "a scan before its tables");
    }
    decoder->scan_count++;
    if (decoder->scan_count > JPEG_MOST_SCANS)
    {
        return tb_bitmap_fail(decoder->error, TB_BITMAP_TOO_LARGE, base, "too many scans");
    }
    return jpeg_read_scan(decoder);
}

static void jpeg_read_application(jpeg_decoder *decoder, uint32_t marker, const uint8_t *bytes,
                                  size_t length)
{
    if (marker == JPEG_APP0 && length >= 5u && memcmp(bytes, "JFIF", 5) == 0)
    {
        decoder->jfif = true;
    }
    if (marker == JPEG_APP14 && length >= JPEG_ADOBE_BYTES && memcmp(bytes, "Adobe", 5) == 0)
    {
        decoder->adobe = true;
        decoder->adobe_transform = bytes[JPEG_ADOBE_TRANSFORM_AT];
    }
}

/* ---------------------------------------------------------------------------
 * The file.
 * ------------------------------------------------------------------------- */

/* The next marker, past the bytes before it; 0 when the file ends first. */
static uint32_t jpeg_next_marker(jpeg_decoder *decoder)
{
    while (decoder->at + 1u < decoder->length)
    {
        const uint32_t byte = decoder->bytes[decoder->at];
        const uint32_t next = decoder->bytes[decoder->at + 1u];
        decoder->at++;
        if (byte == 0xFFu && next != 0 && next != 0xFFu)
        {
            decoder->at++;
            return next;
        }
    }
    return 0;
}

static bool jpeg_stands_alone(uint32_t marker)
{
    return (marker >= JPEG_RST0 && marker <= JPEG_SOI) || marker == 1u;
}

static bool jpeg_is_other_frame(uint32_t marker)
{
    return marker > JPEG_SOF2 && marker <= JPEG_SOF15 && marker != JPEG_DHT;
}

static tb_bitmap_result jpeg_read_segment(jpeg_decoder *decoder, uint32_t marker)
{
    const size_t start = decoder->at;

    if (decoder->length - start < 2u)
    {
        return jpeg_malformed(decoder, start, "the file ends early");
    }
    const size_t stated = jpeg_u16(&decoder->bytes[start]);
    if (stated < 2u || decoder->length - start < stated)
    {
        return jpeg_malformed(decoder, start, "a segment past the end of the file");
    }
    const uint8_t *const bytes = &decoder->bytes[start + 2u];
    const size_t length = stated - 2u;
    decoder->at = start + stated;
    if (jpeg_is_other_frame(marker))
    {
        return tb_bitmap_fail(decoder->error, TB_BITMAP_UNSUPPORTED, start,
                              "a lossless, hierarchical or arithmetic-coded picture");
    }
    switch (marker)
    {
    case JPEG_SOF0:
    case JPEG_SOF1:
    case JPEG_SOF2:
        return jpeg_read_frame(decoder, marker, bytes, length);
    case JPEG_DHT:
        return jpeg_read_tables(decoder, bytes, length);
    case JPEG_DQT:
        return jpeg_read_quantizers(decoder, bytes, length);
    case JPEG_SOS:
        return jpeg_begin_scan(decoder, bytes, length);
    case JPEG_DRI:
        if (length < 2u)
        {
            return jpeg_malformed(decoder, start, "a restart interval that is damaged");
        }
        decoder->restart_interval = jpeg_u16(bytes);
        return TB_BITMAP_OK;
    default:
        jpeg_read_application(decoder, marker, bytes, length);
        return TB_BITMAP_OK;
    }
}

/* Whether every component came in some scan. */
static bool jpeg_is_whole(const jpeg_decoder *decoder)
{
    for (uint32_t index = 0; index < decoder->component_count; index++)
    {
        if (!decoder->components[index].begun)
        {
            return false;
        }
    }
    return decoder->component_count > 0;
}

static tb_bitmap_result jpeg_read_file(jpeg_decoder *decoder)
{
    for (;;)
    {
        const uint32_t marker = jpeg_next_marker(decoder);
        if (marker == 0)
        {
            return jpeg_malformed(decoder, decoder->length, "the file ends early");
        }
        if (marker == JPEG_EOI)
        {
            break;
        }
        if (jpeg_stands_alone(marker))
        {
            continue;
        }
        const tb_bitmap_result result = jpeg_read_segment(decoder, marker);
        if (result != TB_BITMAP_OK)
        {
            return result;
        }
    }
    if (!jpeg_is_whole(decoder))
    {
        return jpeg_malformed(decoder, decoder->at, "a picture without its pixels");
    }
    return TB_BITMAP_OK;
}

/* Whether three components are red, green and blue rather than brightness and
 * two differences of color: Adobe's segment says so, or their names do. */
static bool jpeg_is_rgb(const jpeg_decoder *decoder)
{
    if (decoder->adobe)
    {
        return decoder->adobe_transform == JPEG_ADOBE_RGB;
    }
    return !decoder->jfif && decoder->components[0].id == 'R' && decoder->components[1].id == 'G' &&
           decoder->components[2].id == 'B';
}

bool tb_bitmap_is_jpeg(const uint8_t *bytes, size_t length)
{
    return length >= 3u && bytes[0] == 0xFFu && bytes[1] == JPEG_SOI && bytes[2] == 0xFFu;
}

tb_bitmap_result tb_bitmap_decode_jpeg(const uint8_t *bytes, size_t length, uint32_t max_side,
                                       uint64_t max_pixels, const tb_allocator *allocator,
                                       tb_bitmap **bitmap, tb_bitmap_error *error)
{
    /* On the heap: it is about 13 KiB, most of it tables of codes. */
    jpeg_decoder *const decoder = (jpeg_decoder *)tb_calloc(1, sizeof(*decoder));

    TB_ASSERT(tb_bitmap_is_jpeg(bytes, length));
    decoder->bytes = bytes;
    decoder->length = length;
    decoder->at = 2u;
    decoder->max_side = max_side;
    decoder->max_pixels = max_pixels;
    decoder->error = error;
    tb_bitmap_result result = jpeg_read_file(decoder);
    if (result != TB_BITMAP_OK)
    {
        goto done;
    }
    *bitmap = tb_bitmap_try_create(decoder->width, decoder->height, TB_BITMAP_RGBA8, allocator);
    if (*bitmap == NULL)
    {
        result = tb_bitmap_fail(error, TB_BITMAP_NO_MEMORY, TB_BITMAP_NO_OFFSET,
                                "no memory for the pixels");
        goto done;
    }
    jpeg_finish_samples(decoder);
    jpeg_write_pixels(decoder, jpeg_is_rgb(decoder), *bitmap);
done:
    for (uint32_t index = 0; index < JPEG_COMPONENTS; index++)
    {
        tb_free(decoder->components[index].samples);
        tb_free(decoder->components[index].coefficients);
    }
    tb_free(decoder);
    return result;
}
