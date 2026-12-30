/* Blocks of BC5 and BC7: blocks of random bits read as Pillow, an independent
 * implementation, reads them; what is written read back near what it was, exactly where a
 * block can be; and images of every shape, whole or a part at a time. */
#include "badger/block_compression.h"

#include "badger/test.h"

#include <stdlib.h>
#include <string.h>

typedef struct vector
{
    tb_block_format format;
    uint8_t block[TB_BLOCK_BYTES];
    uint8_t texels[64];
} vector;

/* The second has its lesser end first, which gives it 0 and 255 besides. */
static const vector vectors[] = {
    {TB_BLOCK_BC5,
     {0xb4, 0x38, 0xe6, 0x52, 0xe4, 0x4d, 0xa7, 0xf2, 0x37, 0x0d, 0x9e, 0x26, 0x0e, 0x27, 0x13,
      0x65},
     {0x5b, 0x19, 0x00, 0xff, 0x7e, 0x2b, 0x00, 0xff, 0x90, 0x31, 0x00, 0xff, 0x38,
      0x2b, 0x00, 0xff, 0x6d, 0x31, 0x00, 0xff, 0xb4, 0x25, 0x00, 0xff, 0x38, 0x2b,
      0x00, 0xff, 0x49, 0x37, 0x00, 0xff, 0x6d, 0x13, 0x00, 0xff, 0x38, 0x25, 0x00,
      0xff, 0x6d, 0x25, 0x00, 0xff, 0x90, 0x0d, 0x00, 0xff, 0xa2, 0x0d, 0x00, 0xff,
      0x6d, 0x31, 0x00, 0xff, 0x7e, 0x0d, 0x00, 0xff, 0x49, 0x2b, 0x00, 0xff}},
    {TB_BLOCK_BC5,
     {0x50, 0xa4, 0xa3, 0xa6, 0xd0, 0x7f, 0x5c, 0x0c, 0x33, 0x2f, 0x8b, 0x12, 0x24, 0x08, 0x3f,
      0xd2},
     {0x71, 0x31, 0x00, 0xff, 0x82, 0x2f, 0x00, 0xff, 0x60, 0x32, 0x00, 0xff, 0x71,
      0x2f, 0x00, 0xff, 0x60, 0x2f, 0x00, 0xff, 0xa4, 0x33, 0x00, 0xff, 0x82, 0x2f,
      0x00, 0xff, 0x00, 0x2f, 0x00, 0xff, 0xff, 0x33, 0x00, 0xff, 0xff, 0x2f, 0x00,
      0xff, 0xa4, 0x31, 0x00, 0xff, 0x00, 0x2f, 0x00, 0xff, 0x93, 0x31, 0x00, 0xff,
      0x50, 0x31, 0x00, 0xff, 0x71, 0x31, 0x00, 0xff, 0x50, 0x30, 0x00, 0xff}},
    {TB_BLOCK_BC7,
     {0x40, 0x90, 0x2f, 0x89, 0x11, 0xe8, 0x18, 0x18, 0xf8, 0xc9, 0x9d, 0x5d, 0x5d, 0x98, 0x31,
      0x95},
     {0x50, 0x78, 0x22, 0x1e, 0x7c, 0x30, 0x74, 0x30, 0x64, 0x58, 0x47, 0x26, 0x70,
      0x44, 0x5d, 0x2b, 0x74, 0x3e, 0x64, 0x2d, 0x64, 0x58, 0x47, 0x26, 0x74, 0x3e,
      0x64, 0x2d, 0x54, 0x72, 0x29, 0x20, 0x74, 0x3e, 0x64, 0x2d, 0x54, 0x72, 0x29,
      0x20, 0x60, 0x5e, 0x40, 0x25, 0x64, 0x58, 0x47, 0x26, 0x44, 0x8c, 0x0b, 0x1a,
      0x4c, 0x7e, 0x1b, 0x1d, 0x54, 0x72, 0x29, 0x20, 0x64, 0x58, 0x47, 0x26}},
    {TB_BLOCK_BC7,
     {0x40, 0x04, 0xd9, 0x0e, 0x94, 0x5d, 0xe2, 0xe8, 0xf5, 0x4e, 0xe7, 0x81, 0xcc, 0x75, 0xf6,
      0x36},
     {0x2b, 0xde, 0x5d, 0xe0, 0xc9, 0x81, 0x2f, 0xd1, 0xbe, 0x88, 0x32, 0xd2, 0x42,
      0xd0, 0x57, 0xde, 0x67, 0xba, 0x4c, 0xdb, 0xbe, 0x88, 0x32, 0xd2, 0x1d, 0xe6,
      0x62, 0xe2, 0x73, 0xb4, 0x48, 0xd9, 0xa4, 0x97, 0x3a, 0xd5, 0xa4, 0x97, 0x3a,
      0xd5, 0x4d, 0xca, 0x53, 0xdd, 0x67, 0xba, 0x4c, 0xdb, 0x5c, 0xc1, 0x4f, 0xdc,
      0xc9, 0x81, 0x2f, 0xd1, 0x5c, 0xc1, 0x4f, 0xdc, 0x36, 0xd7, 0x5a, 0xdf}},
    {TB_BLOCK_BC7,
     {0xc0, 0x50, 0x99, 0x09, 0x5a, 0xa3, 0x00, 0x16, 0x5a, 0x67, 0x03, 0x6f, 0x9b, 0x54, 0x0d,
      0x6b},
     {0x6f, 0x7b, 0xaa, 0x0e, 0x6f, 0x7b, 0xaa, 0x0e, 0x82, 0x6f, 0x97, 0x15, 0x79,
      0x74, 0xa0, 0x12, 0x5e, 0x86, 0xbb, 0x09, 0x42, 0x98, 0xd6, 0x00, 0xca, 0x40,
      0x50, 0x2c, 0x79, 0x74, 0xa0, 0x12, 0xa6, 0x57, 0x74, 0x20, 0x93, 0x64, 0x86,
      0x1a, 0x66, 0x81, 0xb2, 0x0c, 0x6f, 0x7b, 0xaa, 0x0e, 0xb7, 0x4c, 0x63, 0x26,
      0x42, 0x98, 0xd6, 0x00, 0xa6, 0x57, 0x74, 0x20, 0x79, 0x74, 0xa0, 0x12}}};

/* BC5's values between its ends are thirds of sevenths, which readers round their own way. */
TB_TEST(codec_blocks, agree_with_an_independent_reader)
{
    for (size_t index = 0; index < TB_TEST_COUNT_OF(vectors); index++)
    {
        const vector *const row = &vectors[index];
        const int rounding = row->format == TB_BLOCK_BC5 ? 1 : 0;
        uint8_t texels[64] = {0};
        TB_TEST_REQUIRE(
            tb_block_decompress(row->format, row->block, TB_BLOCK_BYTES, 4, 4, texels, 16));
        for (size_t byte = 0; byte < sizeof(texels); byte++)
        {
            TB_TEST_CONTEXT("block %d, byte %d", (int)index, (int)byte);
            TB_TEST_EXPECT_INT(abs((int)texels[byte] - (int)row->texels[byte]), <=, rounding);
        }
    }
}

/* The most a channel is off by after an image is compressed and read back. */
static int most_lost(tb_block_format format, const uint8_t *pixels, uint32_t width, uint32_t height)
{
    static uint8_t blocks[4096];
    static uint8_t back[64 * 64 * 4];
    const size_t size = tb_block_compressed_size(width, height);
    const size_t pitch = (size_t)width * 4u;
    const size_t read = format == TB_BLOCK_BC5 ? 2u : 4u;
    int most = 0;

    TB_TEST_REQUIRE(size <= sizeof(blocks) && pitch * height <= sizeof(back));
    tb_block_compress(format, pixels, width, height, pitch, blocks, size);
    TB_TEST_REQUIRE(tb_block_decompress(format, blocks, size, width, height, back, pitch));
    for (size_t byte = 0; byte < pitch * height; byte++)
    {
        const int off = abs((int)back[byte] - (int)pixels[byte]);
        most = byte % 4u < read && off > most ? off : most;
    }
    return most;
}

static void fill(uint8_t *pixels, uint32_t width, uint32_t height, const int32_t from[4],
                 const int32_t across[4], const int32_t down[4])
{
    for (uint32_t index = 0; index < width * height * 4u; index++)
    {
        const int32_t x = (int32_t)(index / 4u % width);
        const int32_t y = (int32_t)(index / 4u / width);
        const uint32_t channel = index % 4u;
        pixels[index] = (uint8_t)(from[channel] + across[channel] * x + down[channel] * y);
    }
}

/* One color all over is kept to a level, whichever it is, and is kept opaque. */
TB_TEST(codec_blocks, a_plain_color_is_kept)
{
    uint8_t pixels[64] = {0};
    const int32_t none[4] = {0};

    for (int32_t level = 0; level < 256; level += 5)
    {
        const int32_t color[4] = {level, 255 - level, level / 2, 255};
        uint8_t block[TB_BLOCK_BYTES] = {0};
        fill(pixels, 4, 4, color, none, none);
        TB_TEST_CONTEXT("level %d", (int)level);
        TB_TEST_EXPECT_INT(most_lost(TB_BLOCK_BC7, pixels, 4, 4), <=, 1);
        TB_TEST_EXPECT_INT(most_lost(TB_BLOCK_BC5, pixels, 4, 4), ==, 0);
        tb_block_compress(TB_BLOCK_BC7, pixels, 4, 4, 16, block, sizeof(block));
        TB_TEST_REQUIRE(tb_block_decompress(TB_BLOCK_BC7, block, sizeof(block), 4, 4, pixels, 16));
        TB_TEST_EXPECT_INT(pixels[3], ==, 255);
    }
}

/* Two colors, however far apart, are the two ends of a line; so are the ends of alpha. */
TB_TEST(codec_blocks, two_colors_are_kept)
{
    uint8_t pixels[64] = {0};

    for (size_t index = 0; index < 16; index++)
    {
        static const uint8_t colors[2][4] = {{250, 10, 40, 255}, {20, 200, 90, 0}};
        memcpy(&pixels[index * 4u], colors[(index * 7u + index / 5u) % 2u], 4);
    }
    TB_TEST_EXPECT_INT(most_lost(TB_BLOCK_BC7, pixels, 4, 4), <=, 1);
    TB_TEST_EXPECT_INT(most_lost(TB_BLOCK_BC5, pixels, 4, 4), ==, 0);
}

/* Images whose sides are of no whole blocks, down to one texel, as the last levels are. */
TB_TEST(codec_blocks, a_gradient_of_any_shape_is_near_what_it_was)
{
    static uint8_t pixels[64 * 64 * 4];
    static const uint32_t sizes[][2] = {{1, 1}, {2, 1}, {3, 7}, {5, 4}, {16, 16}, {33, 18}};
    const int32_t from[4] = {30, 200, 90, 250};
    const int32_t across[4] = {5, -4, 2, -3};
    const int32_t down[4] = {3, -2, 1, -2};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(sizes); index++)
    {
        const uint32_t width = sizes[index][0];
        const uint32_t height = sizes[index][1];
        fill(pixels, width, height, from, across, down);
        TB_TEST_CONTEXT("%d by %d", (int)width, (int)height);
        TB_TEST_EXPECT_INT(most_lost(TB_BLOCK_BC7, pixels, width, height), <=, 4);
        TB_TEST_EXPECT_INT(most_lost(TB_BLOCK_BC5, pixels, width, height), <=, 3);
    }
}

/* A part at a time makes the blocks that the whole does, as several threads rely on. */
TB_TEST(codec_blocks, rows_do_not_depend_on_each_other)
{
    static uint8_t pixels[16 * 16 * 4];
    uint8_t whole[16 * TB_BLOCK_BYTES] = {0};
    uint8_t parts[16 * TB_BLOCK_BYTES] = {0};

    for (size_t byte = 0; byte < sizeof(pixels); byte++)
    {
        pixels[byte] = (uint8_t)(byte * byte % 251u);
    }
    tb_block_compress(TB_BLOCK_BC7, pixels, 16, 16, 64, whole, sizeof(whole));
    tb_block_compress(TB_BLOCK_BC7, pixels, 16, 4, 64, parts, 64);
    tb_block_compress(TB_BLOCK_BC7, pixels + 4u * 64u, 16, 12, 64, parts + 64, 192);
    TB_TEST_EXPECT_BYTES(parts, whole, sizeof(whole));
}

TB_TEST(codec_blocks, sizes_are_of_whole_blocks_and_do_not_overflow)
{
    TB_TEST_EXPECT_UINT(tb_block_compressed_size(0, 5), ==, 0u);
    TB_TEST_EXPECT_UINT(tb_block_compressed_size(1, 1), ==, 16u);
    TB_TEST_EXPECT_UINT(tb_block_compressed_size(5, 8), ==, 64u);
    if (SIZE_MAX > UINT32_MAX)
    {
        TB_TEST_EXPECT_UINT(tb_block_compressed_size(UINT32_MAX, UINT32_MAX), ==, SIZE_MAX);
    }
}

/* Too few bytes, and a mode of BC7 that is not written here, are refused. */
TB_TEST(codec_blocks, what_cannot_be_read_is_refused)
{
    const uint8_t other_mode[TB_BLOCK_BYTES] = {0x02};
    uint8_t texels[64] = {0};

    TB_TEST_EXPECT(!tb_block_decompress(TB_BLOCK_BC5, vectors[0].block, 15, 4, 4, texels, 16));
    TB_TEST_EXPECT(!tb_block_decompress(TB_BLOCK_BC7, other_mode, 16, 4, 4, texels, 16));
}
