/* Icons (badger/icon.h): read back by the rules of the two formats, since what
 * reads them is Explorer and the Finder. */
#include "badger/icon.h"
#include "badger/test.h"

#include "badger/bitmap.h"
#include "badger/stream.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static uint32_t number_at(const unsigned char *at, size_t size, bool largest_first)
{
    uint32_t value = 0;
    for (size_t index = 0; index < size; index++)
    {
        value = value << 8 | at[largest_first ? index : size - 1 - index];
    }
    return value;
}

/* A picture red on the left and blue on the right. */
static tb_bitmap *two_halves(uint32_t across, uint32_t down)
{
    tb_bitmap *const picture = tb_bitmap_create(across, down, TB_BITMAP_RGBA8, NULL);
    tb_bitmap_fill(picture, (tb_bitmap_color){255, 0, 0, 255});
    tb_bitmap_fill_rect(picture,
                        (tb_bitmap_rect){(int32_t)(across / 2), 0, across - across / 2, down},
                        (tb_bitmap_color){0, 0, 255, 255});
    return picture;
}

/* The PNG in an icon is of its size, and is the picture. */
static void expect_image(const unsigned char *png, size_t length, uint32_t across)
{
    tb_bitmap *image = NULL;
    tb_bitmap_info info = {0};

    TB_TEST_REQUIRE_UINT(tb_bitmap_decode(png, length, NULL, NULL, &image, NULL), ==, TB_BITMAP_OK);
    tb_bitmap_info_of(image, &info);
    TB_TEST_EXPECT_UINT(info.width, ==, across);
    TB_TEST_EXPECT_UINT(info.height, ==, across);
    TB_TEST_EXPECT_UINT(tb_bitmap_get_pixel(image, 0, across / 2).r, ==, 255);
    TB_TEST_EXPECT_UINT(tb_bitmap_get_pixel(image, 0, across / 2).b, ==, 0);
    TB_TEST_EXPECT_UINT(tb_bitmap_get_pixel(image, across - 1, across / 2).b, ==, 255);
    tb_bitmap_destroy(image);
}

/* Windows finds each size in the directory, by its place and its length. */
TB_TEST(icon, windows_has_the_picture_at_five_sizes)
{
    static const uint32_t sizes[] = {256, 64, 48, 32, 16};
    tb_bitmap *const picture = two_halves(512, 512);
    tb_stream sink = {0};
    size_t length = 0;

    tb_stream_open_buffer(NULL, &sink);
    TB_TEST_REQUIRE_UINT(tb_icon_write(picture, TB_ICON_ICO, &sink), ==, TB_BITMAP_OK);
    const unsigned char *const icon = tb_stream_buffer_bytes(&sink, &length);
    TB_TEST_REQUIRE_UINT(length, >, 6 + 16 * TB_TEST_COUNT_OF(sizes));
    TB_TEST_EXPECT_UINT(number_at(icon, 2, false), ==, 0);
    TB_TEST_EXPECT_UINT(number_at(icon + 2, 2, false), ==, 1);
    TB_TEST_REQUIRE_UINT(number_at(icon + 4, 2, false), ==, TB_TEST_COUNT_OF(sizes));
    for (size_t index = 0; index < TB_TEST_COUNT_OF(sizes); index++)
    {
        const unsigned char *const entry = icon + 6 + 16 * index;
        const uint32_t size = number_at(entry + 8, 4, false);
        const uint32_t offset = number_at(entry + 12, 4, false);
        TB_TEST_EXPECT_UINT(entry[0], ==, sizes[index] & 0xffu);
        TB_TEST_EXPECT_UINT(entry[1], ==, sizes[index] & 0xffu);
        TB_TEST_EXPECT_UINT(number_at(entry + 6, 2, false), ==, 32);
        TB_TEST_REQUIRE_UINT((size_t)offset + size, <=, length);
        expect_image(icon + offset, size, sizes[index]);
    }
    (void)tb_stream_close(&sink);
    tb_bitmap_destroy(picture);
}

/* The Finder goes from one image to the next by their lengths, to the file's end.
 * What is larger than the picture is left out, but for the sizes it always has. */
static void expect_icns(uint32_t across, const char *types)
{
    tb_bitmap *const picture = two_halves(across, across);
    tb_stream sink = {0};
    size_t length = 0;
    size_t at = 8;

    tb_stream_open_buffer(NULL, &sink);
    TB_TEST_REQUIRE_UINT(tb_icon_write(picture, TB_ICON_ICNS, &sink), ==, TB_BITMAP_OK);
    const unsigned char *const icon = tb_stream_buffer_bytes(&sink, &length);
    TB_TEST_REQUIRE_UINT(length, >, 8);
    TB_TEST_EXPECT_INT(memcmp(icon, "icns", 4), ==, 0);
    TB_TEST_EXPECT_UINT(number_at(icon + 4, 4, true), ==, length);
    for (uint32_t size = 32; *types != '\0'; types += 4, size *= 2)
    {
        TB_TEST_REQUIRE_UINT(at + 8, <, length);
        const uint32_t whole = number_at(icon + at + 4, 4, true);
        TB_TEST_EXPECT_INT(memcmp(icon + at, types, 4), ==, 0);
        TB_TEST_REQUIRE_UINT(at + whole, <=, length);
        expect_image(icon + at + 8, whole - 8, size);
        at += whole;
    }
    TB_TEST_EXPECT_UINT(at, ==, length);
    (void)tb_stream_close(&sink);
    tb_bitmap_destroy(picture);
}

TB_TEST(icon, macos_has_the_picture_at_every_size_up_to_its_own)
{
    expect_icns(1024, "ic11ic12ic07ic08ic09ic10");
    expect_icns(512, "ic11ic12ic07ic08ic09");
    expect_icns(48, "ic11ic12ic07ic08");
}

/* Linux has a directory for each size, so that the file is that size and no other. */
TB_TEST(icon, linux_has_one_png_of_its_directorys_size)
{
    tb_bitmap *const picture = two_halves(48, 48);
    tb_stream sink = {0};
    size_t length = 0;

    tb_stream_open_buffer(NULL, &sink);
    TB_TEST_REQUIRE_UINT(tb_icon_write(picture, TB_ICON_PNG, &sink), ==, TB_BITMAP_OK);
    const unsigned char *const icon = tb_stream_buffer_bytes(&sink, &length);
    expect_image(icon, length, 256);
    (void)tb_stream_close(&sink);
    tb_bitmap_destroy(picture);
}

/* Pixel art drawn larger has no color between its own. */
TB_TEST(icon, a_small_picture_stays_sharp)
{
    tb_bitmap *const picture = two_halves(16, 16);
    tb_bitmap *image = NULL;
    tb_stream sink = {0};
    size_t length = 0;

    tb_stream_open_buffer(NULL, &sink);
    TB_TEST_REQUIRE_UINT(tb_icon_write(picture, TB_ICON_ICO, &sink), ==, TB_BITMAP_OK);
    const unsigned char *const icon = tb_stream_buffer_bytes(&sink, &length);
    TB_TEST_REQUIRE_UINT(tb_bitmap_decode(icon + number_at(icon + 18, 4, false),
                                          number_at(icon + 14, 4, false), NULL, NULL, &image, NULL),
                         ==, TB_BITMAP_OK);
    TB_TEST_EXPECT_UINT(tb_bitmap_get_pixel(image, 127, 0).r, ==, 255);
    TB_TEST_EXPECT_UINT(tb_bitmap_get_pixel(image, 127, 0).b, ==, 0);
    TB_TEST_EXPECT_UINT(tb_bitmap_get_pixel(image, 128, 0).r, ==, 0);
    tb_bitmap_destroy(image);
    (void)tb_stream_close(&sink);
    tb_bitmap_destroy(picture);
}

/* A picture that is not square is refused before anything is written, and a stream
 * that takes nothing is reported. */
TB_TEST(icon, what_makes_no_icon_is_said)
{
    static const unsigned char nothing[1] = {0};
    tb_bitmap *const wide = two_halves(64, 32);
    tb_bitmap *const square = two_halves(64, 64);
    tb_stream sink = {0};
    size_t length = 0;

    tb_stream_open_buffer(NULL, &sink);
    TB_TEST_EXPECT_UINT(tb_icon_write(wide, TB_ICON_ICO, &sink), ==, TB_BITMAP_INVALID);
    (void)tb_stream_buffer_bytes(&sink, &length);
    TB_TEST_EXPECT_UINT(length, ==, 0);
    (void)tb_stream_close(&sink);
    for (int format = TB_ICON_ICO; format <= TB_ICON_ICNS; format++)
    {
        tb_stream_open_memory(nothing, sizeof(nothing), NULL, &sink);
        TB_TEST_EXPECT_UINT(tb_icon_write(square, (tb_icon_format)format, &sink), ==,
                            TB_BITMAP_OUTPUT_FAILED);
        (void)tb_stream_close(&sink);
    }
    tb_bitmap_destroy(square);
    tb_bitmap_destroy(wide);
}
