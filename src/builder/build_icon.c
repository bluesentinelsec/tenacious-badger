/* A Windows icon from a project's PNG (build_internal.h): the image scaled
 * to each size Windows shows a program at, each stored as a PNG inside one
 * .ico file, as Windows has read them since Vista. */
#include "build_internal.h"

#include "badger/bitmap.h"
#include "badger/memory.h"
#include "badger/stream.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The sizes of an icon, largest first. */
static const uint32_t tb_build_icon_sizes[] = {256, 64, 48, 32, 16};

#define TB_BUILD_ICON_COUNT (sizeof(tb_build_icon_sizes) / sizeof(tb_build_icon_sizes[0]))
/* Bytes of the icon's header, and of each entry of its directory. */
#define TB_BUILD_ICON_HEADER 6
#define TB_BUILD_ICON_ENTRY 16

static void tb_build_put16(uint8_t *at, uint32_t value)
{
    at[0] = (uint8_t)(value & 0xff);
    at[1] = (uint8_t)((value >> 8) & 0xff);
}

static void tb_build_put32(uint8_t *at, uint32_t value)
{
    tb_build_put16(at, value & 0xffff);
    tb_build_put16(at + 2, value >> 16);
}

/* One size of the image, as a PNG in a buffer stream; false when it fails. */
static bool tb_build_icon_image(const tb_bitmap *source, uint32_t size, tb_stream *png)
{
    tb_bitmap *scaled = tb_bitmap_scale(source, size, size, TB_BITMAP_BILINEAR, NULL);
    if (scaled == NULL)
    {
        return false;
    }
    tb_stream_open_buffer(NULL, png);
    bool written = tb_bitmap_write_png(scaled, NULL, png, NULL) == TB_BITMAP_OK;
    tb_bitmap_destroy(scaled);
    return written;
}

bool tb_build_write_icon(const char *png_path, const char *ico_path)
{
    size_t size = 0;
    uint8_t *bytes = tb_build_read_file(png_path, &size);
    if (bytes == NULL)
    {
        return false;
    }
    tb_bitmap *source = NULL;
    bool good = tb_bitmap_decode(bytes, size, NULL, NULL, &source, NULL) == TB_BITMAP_OK;
    tb_free(bytes);
    tb_stream images[TB_BUILD_ICON_COUNT] = {0};
    size_t made = 0;
    for (; good && made < TB_BUILD_ICON_COUNT; made++)
    {
        good = tb_build_icon_image(source, tb_build_icon_sizes[made], &images[made]);
    }
    tb_bitmap_destroy(source);
    if (good)
    {
        size_t total = TB_BUILD_ICON_HEADER + TB_BUILD_ICON_ENTRY * TB_BUILD_ICON_COUNT;
        for (size_t index = 0; index < TB_BUILD_ICON_COUNT; index++)
        {
            size_t length = 0;
            (void)tb_stream_buffer_bytes(&images[index], &length);
            total += length;
        }
        uint8_t *icon = tb_calloc(total, 1);
        tb_build_put16(icon + 2, 1);
        tb_build_put16(icon + 4, (uint32_t)TB_BUILD_ICON_COUNT);
        size_t offset = TB_BUILD_ICON_HEADER + TB_BUILD_ICON_ENTRY * TB_BUILD_ICON_COUNT;
        for (size_t index = 0; index < TB_BUILD_ICON_COUNT; index++)
        {
            size_t length = 0;
            const unsigned char *png = tb_stream_buffer_bytes(&images[index], &length);
            uint8_t *entry = icon + TB_BUILD_ICON_HEADER + TB_BUILD_ICON_ENTRY * index;
            /* A width and height of 256 are written as 0. */
            entry[0] = (uint8_t)(tb_build_icon_sizes[index] & 0xff);
            entry[1] = (uint8_t)(tb_build_icon_sizes[index] & 0xff);
            tb_build_put16(entry + 4, 1);
            tb_build_put16(entry + 6, 32);
            tb_build_put32(entry + 8, (uint32_t)length);
            tb_build_put32(entry + 12, (uint32_t)offset);
            for (size_t at = 0; at < length; at++)
            {
                icon[offset + at] = png[at];
            }
            offset += length;
        }
        good = tb_build_write_file(ico_path, icon, total);
        tb_free(icon);
    }
    for (size_t index = 0; index < made; index++)
    {
        (void)tb_stream_close(&images[index]);
    }
    return good;
}
