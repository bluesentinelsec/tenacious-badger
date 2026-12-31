/* badger build's Windows icon (src/builder/build_icon.c): a project's PNG
 * made into an .ico of the sizes Windows shows, each a PNG of its own,
 * which the build compiles into the program on Windows. It is checked on
 * every platform, since the code is the same everywhere. */
#include "badger/test.h"

#include "builder/build_internal.h"

#include "badger/bitmap.h"
#include "badger/file.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/str.h"
#include "badger/stream.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static uint32_t icon_read16(const uint8_t *at)
{
    return (uint32_t)at[0] | ((uint32_t)at[1] << 8);
}

static uint32_t icon_read32(const uint8_t *at)
{
    return icon_read16(at) | (icon_read16(at + 2) << 16);
}

/* An icon of five sizes, each entry a PNG of its size at its offset. */
TB_TEST(build_icon, a_png_becomes_an_icon_of_every_size)
{
    char directory[4096] = {0};
    TB_TEST_REQUIRE_UINT(
        tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, directory, sizeof(directory)), ==,
        TB_FS_OK);
    char *png_path = tb_build_join(directory, "icon.png");
    char *ico_path = tb_build_join(directory, "icon.ico");
    tb_bitmap *square = tb_bitmap_create(512, 512, TB_BITMAP_RGBA8, NULL);
    tb_bitmap_fill(square, TB_LITERAL(tb_bitmap_color){200, 80, 20, 255});
    tb_stream sink = {0};
    tb_stream_open_buffer(NULL, &sink);
    TB_TEST_REQUIRE_UINT(tb_bitmap_write_png(square, NULL, &sink, NULL), ==, TB_BITMAP_OK);
    size_t size = 0;
    const unsigned char *png = tb_stream_buffer_bytes(&sink, &size);
    TB_TEST_REQUIRE(tb_build_write_file(png_path, png, size));
    (void)tb_stream_close(&sink);
    tb_bitmap_destroy(square);

    TB_TEST_REQUIRE(tb_build_write_icon(png_path, ico_path));
    size_t icon_size = 0;
    uint8_t *icon = tb_build_read_file(ico_path, &icon_size);
    TB_TEST_REQUIRE_POINTER(icon, !=, NULL);
    TB_TEST_EXPECT_UINT(icon_read16(icon + 2), ==, 1);
    TB_TEST_EXPECT_UINT(icon_read16(icon + 4), ==, 5);
    static const uint32_t sizes[] = {256, 64, 48, 32, 16};
    for (size_t index = 0; index < 5; index++)
    {
        const uint8_t *entry = icon + 6 + 16 * index;
        TB_TEST_EXPECT_UINT(entry[0], ==, sizes[index] & 0xff);
        const uint32_t length = icon_read32(entry + 8);
        const uint32_t offset = icon_read32(entry + 12);
        TB_TEST_REQUIRE_UINT((size_t)offset + length, <=, icon_size);
        tb_bitmap *image = NULL;
        TB_TEST_REQUIRE_UINT(tb_bitmap_decode(icon + offset, length, NULL, NULL, &image, NULL), ==,
                             TB_BITMAP_OK);
        tb_bitmap_info info = {0};
        tb_bitmap_info_of(image, &info);
        TB_TEST_EXPECT_UINT(info.width, ==, sizes[index]);
        tb_bitmap_destroy(image);
    }
    tb_free(icon);

    /* What is not a PNG makes no icon. */
    static const char text[] = "not an image";
    TB_TEST_REQUIRE(tb_build_write_file(png_path, text, sizeof(text) - 1));
    TB_TEST_EXPECT(!tb_build_write_icon(png_path, ico_path));
    char *missing = tb_build_join(directory, "missing.png");
    TB_TEST_EXPECT(!tb_build_write_icon(missing, ico_path));
    tb_str_free(NULL, missing);

    TB_TEST_EXPECT(tb_build_remove_tree(directory));
    tb_str_free(NULL, ico_path);
    tb_str_free(NULL, png_path);
}
