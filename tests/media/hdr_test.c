/* Images of light: numbers in 16 bits, every encoding of a Radiance HDR file
 * and each way one is damaged, panoramas looked up by direction and made into
 * cube maps, and the sun taken out of a sky. */
#include "badger/hdr.h"

#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/str.h"
#include "badger/test.h"
#include "badger/vfs.h"
#include "test_allocator.h"

#include <math.h>
#include <string.h>

#define HEADER "#?RADIANCE\n# made by a test\nFORMAT=32-bit_rle_rgbe\n\n"
#define TEXT(text) (text), sizeof(text) - 1u

static tb_bitmap_result decode(const void *bytes, size_t length, tb_hdr **image,
                               tb_bitmap_error *error)
{
    return tb_hdr_decode(bytes, length, NULL, NULL, image, error);
}

static void expect_color(tb_vec3 actual, tb_vec3 expected, float tolerance)
{
    TB_TEST_EXPECT_FLOAT_NEAR(actual.x, expected.x, tolerance);
    TB_TEST_EXPECT_FLOAT_NEAR(actual.y, expected.y, tolerance);
    TB_TEST_EXPECT_FLOAT_NEAR(actual.z, expected.z, tolerance);
}

/* ---------------------------------------------------------------------------
 * Halves.
 * ------------------------------------------------------------------------- */

/* Every half that is a number is read exactly, so it is written back as it was. */
TB_TEST(half, every_number_is_read_and_written_back)
{
    uint32_t wrong = 0;

    for (uint32_t bits = 0; bits <= UINT16_MAX; bits++)
    {
        if ((bits & 0x7C00u) == 0x7C00u)
        {
            continue;
        }
        wrong += tb_half_from_float(tb_half_to_float((uint16_t)bits)) != bits ? 1u : 0u;
    }
    TB_TEST_EXPECT_UINT(wrong, ==, 0);
}

TB_TEST(half, numbers_are_rounded_and_held_to_the_largest)
{
    TB_TEST_EXPECT_HEX(tb_half_from_float(1.0f), ==, 0x3C00u);
    TB_TEST_EXPECT_HEX(tb_half_from_float(-2.0f), ==, 0xC000u);
    TB_TEST_EXPECT_FLOAT(tb_half_to_float(0x3555), ==, 0.333251953125f);
    /* Halfway between two halves goes to the even one, up and down. */
    TB_TEST_EXPECT_HEX(tb_half_from_float(1.0f + 1.0f / 2048.0f), ==, 0x3C00u);
    TB_TEST_EXPECT_HEX(tb_half_from_float(1.0f + 3.0f / 2048.0f), ==, 0x3C02u);
    TB_TEST_EXPECT_HEX(tb_half_from_float(1.0e6f), ==, 0x7BFFu);
    TB_TEST_EXPECT_HEX(tb_half_from_float(-INFINITY), ==, 0xFBFFu);
    TB_TEST_EXPECT_HEX(tb_half_from_float(NAN), ==, 0u);
    TB_TEST_EXPECT(isinf(tb_half_to_float(0x7C00)));
    TB_TEST_EXPECT(isnan(tb_half_to_float(0x7E00)));
}

/* ---------------------------------------------------------------------------
 * Files.
 * ------------------------------------------------------------------------- */

/* Three pixels as they are, and the last repeated by the older encoding: an
 * exponent of 129 makes 128 one, and each step doubles. */
TB_TEST(hdr_file, plain_pixels_and_repeats_are_read)
{
    static const char file[] = HEADER "-Y 1 +X 5\n"
                                      "\x80\x40\x20\x81"
                                      "\x80\x40\x20\x83"
                                      "\x80\x80\x80\x00"
                                      "\x01\x01\x01\x02";
    tb_hdr *image = NULL;
    tb_bitmap_error error = TB_ZERO;
    uint32_t width = 0;
    uint32_t height = 0;

    TB_TEST_REQUIRE_UINT(decode(TEXT(file), &image, &error), ==, TB_BITMAP_OK);
    TB_TEST_EXPECT_STRING(error.message, ==, "");
    tb_hdr_size(image, &width, &height);
    TB_TEST_EXPECT_UINT(width, ==, 5);
    TB_TEST_EXPECT_UINT(height, ==, 1);
    const tb_vec3 *const pixels = tb_hdr_pixels(image);
    expect_color(pixels[0], TB_LITERAL(tb_vec3){1.0f, 0.5f, 0.25f}, 0.0f);
    expect_color(pixels[1], TB_LITERAL(tb_vec3){4.0f, 2.0f, 1.0f}, 0.0f);
    for (size_t index = 2; index < 5; index++)
    {
        expect_color(pixels[index], TB_LITERAL(tb_vec3){0}, 0.0f);
    }
    tb_hdr_destroy(image);
}

/* A scanline of the newer encoding: runs and literal bytes of each component. */
#define RUNS                                                                                       \
    "\x02\x02\x00\x08"                                                                             \
    "\x88\x80"                                                                                     \
    "\x04\x40\x40\x40\x40\x84\x20"                                                                 \
    "\x88\x00"                                                                                     \
    "\x88\x81"

TB_TEST(hdr_file, runs_are_read_and_the_exposure_is_taken_out)
{
    static const char file[] = "#?RGBE\r\nEXPOSURE= 2\r\nEXPOSURE=2.0\r\n\r\n-Y 1 +X 8\r\n" RUNS;
    tb_hdr *image = NULL;

    TB_TEST_REQUIRE_UINT(decode(TEXT(file), &image, NULL), ==, TB_BITMAP_OK);
    expect_color(tb_hdr_pixels(image)[0], TB_LITERAL(tb_vec3){0.25f, 0.125f, 0.0f}, 0.0f);
    expect_color(tb_hdr_pixels(image)[7], TB_LITERAL(tb_vec3){0.25f, 0.0625f, 0.0f}, 0.0f);
    tb_hdr_destroy(image);
}

/* The size's line says which corner the first pixel is of. */
TB_TEST(hdr_file, either_axis_may_run_the_other_way)
{
    static const char file[] = HEADER "+Y 2 -X 2\n"
                                      "\x80\x00\x00\x81"
                                      "\x80\x00\x00\x82"
                                      "\x80\x00\x00\x83"
                                      "\x80\x00\x00\x84";
    tb_hdr *image = NULL;

    TB_TEST_REQUIRE_UINT(decode(TEXT(file), &image, NULL), ==, TB_BITMAP_OK);
    const tb_vec3 *const pixels = tb_hdr_pixels(image);
    TB_TEST_EXPECT_FLOAT(pixels[3].x, ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(pixels[2].x, ==, 2.0f);
    TB_TEST_EXPECT_FLOAT(pixels[1].x, ==, 4.0f);
    TB_TEST_EXPECT_FLOAT(pixels[0].x, ==, 8.0f);
    tb_hdr_destroy(image);
}

typedef struct damage
{
    const char *bytes;
    size_t length;
    tb_bitmap_result result;
    const char *reason;
} damage;

TB_TEST(hdr_file, a_damaged_file_says_what_is_wrong)
{
    static const damage damages[] = {
        {TEXT("BM"), TB_BITMAP_UNKNOWN_FORMAT, "bytes that are not of a Radiance HDR file"},
        {TEXT(""), TB_BITMAP_UNKNOWN_FORMAT, "bytes that are not of a Radiance HDR file"},
        {TEXT("#?RADIANCE\n"), TB_BITMAP_MALFORMED, "the header ends early"},
        {TEXT("#?RADIANCE\nFORMAT=32-bit_rle_xyze\n\n"), TB_BITMAP_UNSUPPORTED,
         "pixels that are not red, green and blue"},
        {TEXT("#?RADIANCE\nEXPOSURE=bright\n\n"), TB_BITMAP_MALFORMED,
         "an exposure that is no number"},
        {TEXT("#?RADIANCE\nEXPOSURE=0\n\n"), TB_BITMAP_MALFORMED, "an exposure that is no number"},
        {TEXT(HEADER), TB_BITMAP_MALFORMED, "the size is missing"},
        {TEXT(HEADER "+X 1 -Y 1\n"), TB_BITMAP_UNSUPPORTED, "pixels stored by columns"},
        {TEXT(HEADER "1 1\n"), TB_BITMAP_MALFORMED, "a size that is none"},
        {TEXT(HEADER "-Y1 +X 1\n"), TB_BITMAP_MALFORMED, "a size that is none"},
        {TEXT(HEADER "-Y 1 1\n"), TB_BITMAP_MALFORMED, "a size that is none"},
        {TEXT(HEADER "-Y 1 +X 0\n"), TB_BITMAP_MALFORMED, "a size that is none"},
        {TEXT(HEADER "-Y 1 +X 99999999999\n"), TB_BITMAP_MALFORMED, "a size that is none"},
        {TEXT(HEADER "-Y 1 +X 1 \n"), TB_BITMAP_MALFORMED, "a size that is none"},
        {TEXT(HEADER "-Y 1 +X 70000\n"), TB_BITMAP_TOO_LARGE, "an image over the limit"},
        {TEXT(HEADER "-Y 2 +X 1\nabcd"), TB_BITMAP_MALFORMED, "the pixels end early"},
        {TEXT(HEADER "-Y 1 +X 2\nabcd"), TB_BITMAP_MALFORMED, "a scanline ends early"},
        {TEXT(HEADER "-Y 1 +X 2\n\x01\x01\x01\x01"), TB_BITMAP_MALFORMED,
         "a run past its scanline"},
        {TEXT(HEADER "-Y 1 +X 2\nabcd\x01\x01\x01\x02"), TB_BITMAP_MALFORMED,
         "a run past its scanline"},
        {TEXT(HEADER "-Y 1 +X 8\n\x02\x02\x00\x09"), TB_BITMAP_MALFORMED,
         "a scanline of another width"},
        {TEXT(HEADER "-Y 1 +X 8\n\x02\x02\x00\x08\x89\x01"), TB_BITMAP_MALFORMED,
         "a run past its scanline"},
        {TEXT(HEADER "-Y 1 +X 8\n\x02\x02\x00\x08\x00\x01"), TB_BITMAP_MALFORMED,
         "a run past its scanline"},
        {TEXT(HEADER "-Y 1 +X 8\n\x02\x02\x00\x08\x08\x01"), TB_BITMAP_MALFORMED,
         "a scanline ends early"},
    };

    for (size_t index = 0; index < TB_TEST_COUNT_OF(damages); index++)
    {
        tb_hdr *image = NULL;
        tb_bitmap_error error = TB_ZERO;
        TB_TEST_CONTEXT("damage %zu", index);
        TB_TEST_EXPECT_UINT(decode(damages[index].bytes, damages[index].length, &image, &error), ==,
                            damages[index].result);
        TB_TEST_EXPECT_STRING(error.reason, ==, damages[index].reason);
        TB_TEST_EXPECT(image == NULL);
    }
}

/* No length of a file that is cut short is read past its end. */
TB_TEST(hdr_file, a_file_cut_anywhere_is_refused)
{
    static const char file[] = HEADER "-Y 1 +X 8\n" RUNS;

    for (size_t length = 0; length < sizeof(file) - 1u; length++)
    {
        tb_hdr *image = NULL;
        /* A block of its own, so that a sanitizer sees a read past it. */
        uint8_t *const cut = (uint8_t *)tb_malloc(length + 1u);
        memcpy(cut, file, length);
        uint8_t *const exact = (uint8_t *)tb_realloc(cut, length > 0 ? length : 1u);
        TB_TEST_CONTEXT("%zu bytes", length);
        TB_TEST_EXPECT_UINT(decode(exact, length, &image, NULL), !=, TB_BITMAP_OK);
        tb_free(exact);
    }
}

TB_TEST(hdr_file, limits_and_memory_are_refused_not_fatal)
{
    static const char file[] = HEADER "-Y 1 +X 8\n" RUNS;
    tb_test_allocator tracker = TB_ZERO;
    const tb_allocator allocator = tb_test_allocator_start(&tracker);
    const tb_bitmap_decode_options small = {.max_side = 4};
    const tb_bitmap_decode_options wrong = {.max_side = UINT32_MAX};
    tb_hdr *image = NULL;

    TB_TEST_EXPECT_UINT(tb_hdr_decode(TEXT(file), &small, &allocator, &image, NULL), ==,
                        TB_BITMAP_TOO_LARGE);
    TB_TEST_EXPECT_UINT(tb_hdr_decode(TEXT(file), &wrong, &allocator, &image, NULL), ==,
                        TB_BITMAP_INVALID);
    TB_TEST_EXPECT_UINT(tb_hdr_load(NULL, "any.hdr", &wrong, &allocator, &image, NULL), ==,
                        TB_BITMAP_INVALID);
    for (size_t successes = 0; successes < 2; successes++)
    {
        tb_test_allocator_fail_after(&tracker, successes);
        TB_TEST_EXPECT_UINT(tb_hdr_decode(TEXT(file), NULL, &allocator, &image, NULL), ==,
                            TB_BITMAP_NO_MEMORY);
    }
    tb_test_allocator_fail_after(&tracker, 2);
    TB_TEST_REQUIRE_UINT(tb_hdr_decode(TEXT(file), NULL, &allocator, &image, NULL), ==,
                         TB_BITMAP_OK);
    tb_hdr_destroy(image);
    TB_TEST_EXPECT_STRING(tracker.first_violation, ==, "none");
    TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
}

/* From the disk and through a VFS that mounts it; a missing file is named. */
TB_TEST(hdr_file, files_are_loaded_from_the_disk_and_a_vfs)
{
    static const char file[] = HEADER "-Y 1 +X 8\n" RUNS;
    static char root[32768];
    static char path[33000];
    tb_hdr *image = NULL;
    tb_bitmap_error error = TB_ZERO;

    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, root, sizeof(root)), ==,
                         TB_FS_OK);
    (void)tb_fmt_buffer(path, sizeof(path), "%s/sky.hdr", root);
    TB_TEST_REQUIRE_UINT(
        tb_fs_write_file(TB_LITERAL(tb_path_view){path, tb_str_length(path)}, TEXT(file)), ==,
        TB_FS_OK);
    TB_TEST_EXPECT_UINT(tb_hdr_load(NULL, path, NULL, NULL, &image, &error), ==, TB_BITMAP_OK);
    tb_hdr_destroy(image);

    tb_vfs *const vfs = tb_vfs_create(NULL);
    TB_TEST_REQUIRE_UINT(tb_vfs_mount_directory(vfs, "", 0, root, 0), ==, TB_VFS_OK);
    TB_TEST_EXPECT_UINT(tb_hdr_load(vfs, "sky.hdr", NULL, NULL, &image, &error), ==, TB_BITMAP_OK);
    tb_hdr_destroy(image);
    TB_TEST_EXPECT_UINT(tb_hdr_load(vfs, "no.hdr", NULL, NULL, &image, &error), ==,
                        TB_BITMAP_NOT_FOUND);
    TB_TEST_EXPECT_STRING(error.message, ==, "no.hdr: no such file");
    const tb_bitmap_decode_options short_files = {.max_bytes = 8};
    TB_TEST_EXPECT_UINT(tb_hdr_load(vfs, "sky.hdr", &short_files, NULL, &image, &error), ==,
                        TB_BITMAP_TOO_LARGE);
    tb_vfs_destroy(vfs);
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){path, tb_str_length(path)});
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){root, tb_str_length(root)});
    TB_TEST_EXPECT_UINT(tb_hdr_load(NULL, path, NULL, NULL, &image, &error), ==,
                        TB_BITMAP_NOT_FOUND);
}

/* ---------------------------------------------------------------------------
 * Panoramas.
 * ------------------------------------------------------------------------- */

/* The middle looks to -Z, with +X to its right, up at the top; and a pixel
 * looked up by its own direction is itself, across the seam too. */
TB_TEST(panorama, places_and_directions_agree)
{
    tb_hdr *const image = tb_hdr_create(16, 8, NULL);
    tb_vec3 *const pixels = tb_hdr_pixels(image);

    expect_color(tb_hdr_direction(0.5f, 0.5f), TB_LITERAL(tb_vec3){0, 0, -1}, 1e-6f);
    expect_color(tb_hdr_direction(0.75f, 0.5f), TB_LITERAL(tb_vec3){1, 0, 0}, 1e-6f);
    expect_color(tb_hdr_direction(0.0f, 0.5f), TB_LITERAL(tb_vec3){0, 0, 1}, 1e-6f);
    expect_color(tb_hdr_direction(0.3f, 0.0f), TB_LITERAL(tb_vec3){0, 1, 0}, 1e-6f);
    for (uint32_t index = 0; index < 128; index++)
    {
        pixels[index] = TB_LITERAL(tb_vec3){(float)(index % 16u), (float)(index / 16u), 1.0f};
    }
    for (uint32_t index = 0; index < 128; index++)
    {
        const tb_vec3 toward = tb_hdr_direction(((float)(index % 16u) + 0.5f) / 16.0f,
                                                ((float)(index / 16u) + 0.5f) / 8.0f);
        TB_TEST_CONTEXT("pixel %u", (unsigned)index);
        expect_color(tb_hdr_sample(image, toward), pixels[index], 1e-3f);
    }
    /* Behind, on the seam: between the last column and the first. */
    expect_color(tb_hdr_sample(image, tb_hdr_direction(1.0f, 0.5625f)),
                 TB_LITERAL(tb_vec3){7.5f, 4, 1}, 1e-3f);
    tb_hdr_destroy(image);
}

/* A panorama colored by its directions makes faces colored by theirs. */
TB_TEST(panorama, a_cube_has_the_light_of_each_way)
{
    enum
    {
        SIDE = 5
    };
    static const tb_vec3 middles[6] = {{1, 0, 0},  {-1, 0, 0}, {0, 1, 0},
                                       {0, -1, 0}, {0, 0, 1},  {0, 0, -1}};
    static uint16_t texels[SIDE * SIDE * 24];
    tb_hdr *const image = tb_hdr_create(128, 64, NULL);
    tb_vec3 *const pixels = tb_hdr_pixels(image);

    for (uint32_t index = 0; index < 128u * 64u; index++)
    {
        const tb_vec3 way = tb_hdr_direction(((float)(index % 128u) + 0.5f) / 128.0f,
                                             ((float)(index / 128u) + 0.5f) / 64.0f);
        pixels[index] = tb_vec3_add(way, TB_LITERAL(tb_vec3){2, 2, 2});
    }
    tb_hdr_to_cube(image, SIDE, texels, TB_TEST_COUNT_OF(texels));
    for (size_t face = 0; face < 6; face++)
    {
        const uint16_t *const middle = &texels[(face * SIDE * SIDE + SIDE * SIDE / 2) * 4u];
        TB_TEST_CONTEXT("face %zu", face);
        expect_color(TB_LITERAL(tb_vec3){tb_half_to_float(middle[0]) - 2.0f,
                                         tb_half_to_float(middle[1]) - 2.0f,
                                         tb_half_to_float(middle[2]) - 2.0f},
                     middles[face], 0.03f);
        TB_TEST_EXPECT_HEX(middle[3], ==, 0x3C00u);
    }
    /* +X's top left texel is up and toward +Z. */
    TB_TEST_EXPECT_FLOAT(tb_half_to_float(texels[1]), >, 2.3f);
    TB_TEST_EXPECT_FLOAT(tb_half_to_float(texels[2]), >, 2.3f);
    tb_hdr_destroy(image);
}

/* The sun's light is what its pixels held: its direction is theirs, and what
 * is left in the picture is a few times the sky about it. */
TB_TEST(panorama, the_sun_is_taken_out_as_a_light)
{
    tb_hdr *const image = tb_hdr_create(360, 180, NULL);
    tb_vec3 *const pixels = tb_hdr_pixels(image);
    tb_hdr_sun sun = TB_ZERO;

    for (uint32_t index = 0; index < 360u * 180u; index++)
    {
        pixels[index] = TB_LITERAL(tb_vec3){0.5f, 0.5f, 0.5f};
    }
    TB_TEST_EXPECT(!tb_hdr_take_sun(image, &sun));
    TB_TEST_EXPECT_FLOAT(sun.irradiance.x, ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(pixels[0].x, ==, 0.5f);

    /* One pixel of a degree, 45 degrees up, to the right. */
    pixels[45u * 360u + 270u] = TB_LITERAL(tb_vec3){10000.0f, 8000.0f, 5000.0f};
    TB_TEST_REQUIRE(tb_hdr_take_sun(image, &sun));
    expect_color(sun.direction, tb_hdr_direction(270.5f / 360.0f, 45.5f / 180.0f), 1e-4f);
    const float share = 0.01745329f * 0.01745329f * sinf(tb_radians(45.5f));
    TB_TEST_EXPECT_FLOAT_NEAR(sun.irradiance.x, 10000.0f * share, 0.01f);
    TB_TEST_EXPECT_FLOAT_NEAR(sun.irradiance.y / sun.irradiance.x, 0.8f, 1e-3f);
    const tb_vec3 left = pixels[45u * 360u + 270u];
    TB_TEST_EXPECT_FLOAT_NEAR(0.2126f * left.x + 0.7152f * left.y + 0.0722f * left.z, 2.0f, 0.01f);
    TB_TEST_EXPECT_FLOAT(pixels[45u * 360u + 271u].x, ==, 0.5f);
    TB_TEST_EXPECT(!tb_hdr_take_sun(image, &sun));
    tb_hdr_destroy(image);
}
