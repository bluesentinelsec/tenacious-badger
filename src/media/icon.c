/* Icons (badger/icon.h): a picture at each size a format holds, each a PNG, alone or
 * in the format's container. Windows has read PNGs in an .ico since Vista, and
 * macOS in an .icns since 10.7. */
#include "badger/icon.h"

#include "badger/assert.h"
#include "badger/bitmap.h"
#include "badger/stream.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TB_ICON_MOST_SIZES 6
/* Bytes of an .ico's header, and of each entry of its directory. */
#define TB_ICON_ICO_HEADER 6
#define TB_ICON_ICO_ENTRY 16
#define TB_ICON_ICO_BITS 32
/* Bytes before an .icns's images, and before each: a type and a length. */
#define TB_ICON_ICNS_HEADER 8

/* A size of a format, and what an .icns calls it. */
typedef struct tb_icon_size
{
    uint32_t pixels;
    char type[5];
    bool optional; /* Left out for a smaller picture. */
} tb_icon_size;

static const tb_icon_size tb_icon_ico_sizes[] = {
    {256, "", false}, {64, "", false}, {48, "", false}, {32, "", false}, {16, "", false}};
/* The first two are 16 and 32 points of a display with two pixels a point. */
static const tb_icon_size tb_icon_icns_sizes[] = {{32, "ic11", false},  {64, "ic12", false},
                                                  {128, "ic07", false}, {256, "ic08", false},
                                                  {512, "ic09", true},  {1024, "ic10", true}};
static const tb_icon_size tb_icon_png_sizes[] = {{256, "", false}};

/* Each format's sizes, by its number. */
static const struct
{
    const tb_icon_size *sizes;
    size_t count;
} tb_icon_formats[] = {
    {tb_icon_ico_sizes, sizeof(tb_icon_ico_sizes) / sizeof(tb_icon_ico_sizes[0])},
    {tb_icon_icns_sizes, sizeof(tb_icon_icns_sizes) / sizeof(tb_icon_icns_sizes[0])},
    {tb_icon_png_sizes, sizeof(tb_icon_png_sizes) / sizeof(tb_icon_png_sizes[0])}};

/* The images of an icon being written, each a PNG in memory. */
typedef struct tb_icon_images
{
    const tb_icon_size *sizes[TB_ICON_MOST_SIZES];
    tb_stream png[TB_ICON_MOST_SIZES];
    size_t count;
} tb_icon_images;

static bool tb_icon_put(tb_stream *sink, const void *bytes, size_t size)
{
    return tb_stream_write_all(sink, bytes, size) == TB_STREAM_OK;
}

/* A number of `size` bytes, the smallest first or the largest. */
static bool tb_icon_put_number(tb_stream *sink, uint32_t value, size_t size, bool largest_first)
{
    uint8_t bytes[4] = {0};

    for (size_t index = 0; index < size; index++)
    {
        const size_t place = largest_first ? size - 1 - index : index;
        bytes[place] = (uint8_t)((value >> (8 * index)) & 0xffu);
    }
    return tb_icon_put(sink, bytes, size);
}

/* The picture at a size. Halved for as long as it can be, since a filter of four
 * pixels would skip most of a picture many times larger. The caller destroys. */
static tb_bitmap *tb_icon_scale(const tb_bitmap *picture, uint32_t from, uint32_t to)
{
    tb_bitmap *scaled = tb_bitmap_duplicate(picture, NULL);
    uint32_t across = from;

    while (across != to)
    {
        const uint32_t next = across / 2 >= to ? across / 2 : to;
        tb_bitmap *const smaller = tb_bitmap_scale(
            scaled, next, next, next > across ? TB_BITMAP_NEAREST : TB_BITMAP_BILINEAR, NULL);
        tb_bitmap_destroy(scaled);
        scaled = smaller;
        across = next;
    }
    return scaled;
}

static const unsigned char *tb_icon_png(const tb_icon_images *images, size_t index, uint32_t *size)
{
    size_t length = 0;
    const unsigned char *const bytes = tb_stream_buffer_bytes(&images->png[index], &length);
    *size = (uint32_t)length;
    return bytes;
}

static bool tb_icon_write_images(tb_stream *sink, const tb_icon_images *images, size_t index)
{
    uint32_t size = 0;
    const unsigned char *const png = tb_icon_png(images, index, &size);
    return tb_icon_put(sink, png, size);
}

static bool tb_icon_write_ico(tb_stream *sink, const tb_icon_images *images)
{
    uint32_t offset = TB_ICON_ICO_HEADER + TB_ICON_ICO_ENTRY * (uint32_t)images->count;
    /* Reserved, the type of an icon, and how many images there are. */
    bool good = tb_icon_put_number(sink, 0, 2, false) && tb_icon_put_number(sink, 1, 2, false) &&
                tb_icon_put_number(sink, (uint32_t)images->count, 2, false);

    for (size_t index = 0; good && index < images->count; index++)
    {
        /* 256 is written as 0. */
        const uint32_t across = images->sizes[index]->pixels & 0xffu;
        uint32_t size = 0;
        (void)tb_icon_png(images, index, &size);
        /* Width, height, no palette, reserved, one plane, bits, bytes, place. */
        good = tb_icon_put_number(sink, across, 1, false) &&
               tb_icon_put_number(sink, across, 1, false) &&
               tb_icon_put_number(sink, 0, 2, false) && tb_icon_put_number(sink, 1, 2, false) &&
               tb_icon_put_number(sink, TB_ICON_ICO_BITS, 2, false) &&
               tb_icon_put_number(sink, size, 4, false) &&
               tb_icon_put_number(sink, offset, 4, false);
        offset += size;
    }
    for (size_t index = 0; good && index < images->count; index++)
    {
        good = tb_icon_write_images(sink, images, index);
    }
    return good;
}

static bool tb_icon_write_icns(tb_stream *sink, const tb_icon_images *images)
{
    uint32_t total = TB_ICON_ICNS_HEADER;

    for (size_t index = 0; index < images->count; index++)
    {
        uint32_t size = 0;
        (void)tb_icon_png(images, index, &size);
        total += TB_ICON_ICNS_HEADER + size;
    }
    bool good = tb_icon_put(sink, "icns", 4) && tb_icon_put_number(sink, total, 4, true);
    for (size_t index = 0; good && index < images->count; index++)
    {
        uint32_t size = 0;
        (void)tb_icon_png(images, index, &size);
        good = tb_icon_put(sink, images->sizes[index]->type, 4) &&
               tb_icon_put_number(sink, TB_ICON_ICNS_HEADER + size, 4, true) &&
               tb_icon_write_images(sink, images, index);
    }
    return good;
}

static bool tb_icon_write_format(tb_stream *sink, const tb_icon_images *images,
                                 tb_icon_format format)
{
    switch (format)
    {
    case TB_ICON_ICO:
        return tb_icon_write_ico(sink, images);
    case TB_ICON_ICNS:
        return tb_icon_write_icns(sink, images);
    case TB_ICON_PNG:
    default:
        return tb_icon_write_images(sink, images, 0);
    }
}

tb_bitmap_result tb_icon_write(const tb_bitmap *picture, tb_icon_format format, tb_stream *sink)
{
    TB_ASSERT((size_t)format < sizeof(tb_icon_formats) / sizeof(tb_icon_formats[0]));
    const tb_icon_size *const sizes = tb_icon_formats[format].sizes;
    const size_t count = tb_icon_formats[format].count;
    tb_icon_images images = TB_ZERO;
    tb_bitmap_info info = {0};
    tb_bitmap_result result = TB_BITMAP_OK;

    TB_ASSERT(picture != NULL && sink != NULL);
    tb_bitmap_info_of(picture, &info);
    if (info.width == 0 || info.width != info.height)
    {
        return TB_BITMAP_INVALID;
    }
    for (size_t index = 0; result == TB_BITMAP_OK && index < count; index++)
    {
        if (sizes[index].optional && sizes[index].pixels > info.width)
        {
            continue;
        }
        tb_bitmap *const scaled = tb_icon_scale(picture, info.width, sizes[index].pixels);
        images.sizes[images.count] = &sizes[index];
        tb_stream_open_buffer(NULL, &images.png[images.count]);
        result = tb_bitmap_write_png(scaled, NULL, &images.png[images.count], NULL);
        images.count += 1;
        tb_bitmap_destroy(scaled);
    }
    if (result == TB_BITMAP_OK)
    {
        result =
            tb_icon_write_format(sink, &images, format) ? TB_BITMAP_OK : TB_BITMAP_OUTPUT_FAILED;
    }
    for (size_t index = 0; index < images.count; index++)
    {
        (void)tb_stream_close(&images.png[index]);
    }
    return result;
}
