/* An image is decoded with no GPU device and no renderer: the bitmap
 * module is all this program names. The image is a BMP file of two pixels
 * by two, held in the program, and its four colors are read back. */
#include "badger/bitmap.h"
#include "badger/fmt.h"

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

/* A 24-bit BMP file of 2 by 2 pixels. Its rows are stored from the bottom
 * up, each pixel as blue, green, red, and each row padded to four bytes:
 * the picture is red and green above blue and white. */
static const uint8_t image_file[] = {
    /* The file: "BM", 70 bytes in all, its pixels from byte 54. */
    'B', 'M', 0x46, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x36, 0x00, 0x00, 0x00,
    /* The picture: a header of 40 bytes, 2 across, 2 down, one plane. */
    0x28, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x00,
    /* 24 bits a pixel, not compressed, 16 bytes of pixels. */
    0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00,
    /* 2835 pixels a meter each way, and no palette. */
    0x13, 0x0B, 0x00, 0x00, 0x13, 0x0B, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    /* The row below: blue, white. */
    0xFF, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x00,
    /* The row above: red, green. */
    0x00, 0x00, 0xFF, 0x00, 0xFF, 0x00, 0x00, 0x00};

/* A pixel the picture must have. */
typedef struct expected_pixel
{
    uint32_t x;
    uint32_t y;
    tb_bitmap_color color;
} expected_pixel;

static const expected_pixel expected_pixels[] = {
    {0, 0, {255, 0, 0, 255}},
    {1, 0, {0, 255, 0, 255}},
    {0, 1, {0, 0, 255, 255}},
    {1, 1, {255, 255, 255, 255}},
};

int main(void)
{
    tb_bitmap *bitmap = NULL;
    tb_bitmap_error error = {0};
    tb_bitmap_info info = {0};
    int status = EXIT_FAILURE;

    if (tb_bitmap_decode(image_file, sizeof(image_file),
                         &(tb_bitmap_decode_options){.name = "picture.bmp"}, NULL, &bitmap,
                         &error) != TB_BITMAP_OK)
    {
        (void)tb_fmt_print_error("isolation_image: %s\n", error.message);
        return EXIT_FAILURE;
    }
    tb_bitmap_info_of(bitmap, &info);
    if (info.width != 2 || info.height != 2)
    {
        (void)tb_fmt_print_error("isolation_image: decoded %u by %u, not 2 by 2\n",
                                 (unsigned)info.width, (unsigned)info.height);
        goto cleanup;
    }
    for (size_t index = 0; index < sizeof(expected_pixels) / sizeof(expected_pixels[0]); index++)
    {
        const expected_pixel *const expected = &expected_pixels[index];
        const tb_bitmap_color color = tb_bitmap_get_pixel(bitmap, expected->x, expected->y);

        if (color.r != expected->color.r || color.g != expected->color.g ||
            color.b != expected->color.b || color.a != expected->color.a)
        {
            (void)tb_fmt_print_error("isolation_image: the pixel at %u, %u is %u %u %u %u\n",
                                     (unsigned)expected->x, (unsigned)expected->y,
                                     (unsigned)color.r, (unsigned)color.g, (unsigned)color.b,
                                     (unsigned)color.a);
            goto cleanup;
        }
    }
    (void)tb_fmt_print("isolation_image: decoded %u by %u pixels\n", (unsigned)info.width,
                       (unsigned)info.height);
    status = EXIT_SUCCESS;

cleanup:
    tb_bitmap_destroy(bitmap);
    return status;
}
