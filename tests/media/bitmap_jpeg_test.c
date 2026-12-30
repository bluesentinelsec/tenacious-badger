/* JPEG files that libjpeg wrote (tools/make_jpeg_test_data.py), of one
 * picture whose every pixel is known, in each form the reader reads; the
 * forms it does not; and files cut and damaged in every way. */
#include "badger/bitmap.h"
#include "badger/checksum.h"
#include "badger/memory.h"
#include "badger/rng.h"
#include "badger/str.h"
#include "badger/test.h"
#include "test_allocator.h"
#include "test_data.h"

#include <stdlib.h>
#include <string.h>

extern const tb_test_file tb_jpeg_files[];
extern const size_t tb_jpeg_files_count;

/* The picture the script draws. */
#define PICTURE_WIDTH 37u
#define PICTURE_HEIGHT 29u

static const tb_test_file *file_named(const char *name)
{
    size_t index = 0;

    while (index < tb_jpeg_files_count && !tb_str_equal(tb_jpeg_files[index].name, name))
    {
        index++;
    }
    TB_TEST_REQUIRE_UINT(index, <, tb_jpeg_files_count);
    return &tb_jpeg_files[index];
}

static bool in_square(uint32_t x, uint32_t y)
{
    return x >= 12u && x < 24u && y >= 8u && y < 20u;
}

/* Whether a pixel is within a few pixels of the square's edge, where the
 * colors a file samples coarsely run into one another. */
static bool near_edge(uint32_t x, uint32_t y)
{
    const bool around = x + 3u >= 12u && x < 27u && y + 3u >= 8u && y < 23u;
    const bool within = x >= 15u && x < 21u && y >= 11u && y < 17u;

    return around && !within;
}

static uint32_t most_wrong(const tb_bitmap *bitmap, bool gray)
{
    int most = 0;

    for (uint32_t index = 0; index < PICTURE_WIDTH * PICTURE_HEIGHT; index++)
    {
        const uint32_t x = index % PICTURE_WIDTH;
        const uint32_t y = index / PICTURE_WIDTH;
        const int red = (int)x * 6;
        const int green = (int)y * 8;
        const int blue = in_square(x, y) ? 200 : 60;
        const int light = (red * 299 + green * 587 + blue * 114) / 1000;
        const tb_bitmap_color pixel = tb_bitmap_get_pixel(bitmap, x, y);
        if (near_edge(x, y))
        {
            continue;
        }
        const int off[3] = {abs(pixel.r - (gray ? light : red)),
                            abs(pixel.g - (gray ? light : green)),
                            abs(pixel.b - (gray ? light : blue))};
        for (size_t channel = 0; channel < 3; channel++)
        {
            most = off[channel] > most ? off[channel] : most;
        }
        TB_TEST_EXPECT_UINT(pixel.a, ==, 255);
    }
    return (uint32_t)most;
}

TB_TEST(jpeg, every_form_decodes_to_the_picture)
{
    static const struct
    {
        const char *name;
        bool gray;
    } forms[] = {{"baseline-444.jpg", false},
                 {"baseline-422.jpg", false},
                 {"baseline-420.jpg", false},
                 {"baseline-restarts.jpg", false},
                 {"progressive-444.jpg", false},
                 {"progressive-420.jpg", false},
                 {"progressive-restarts.jpg", false},
                 {"rgb.jpg", false},
                 {"gray.jpg", true},
                 {"gray-progressive.jpg", true}};

    for (size_t form = 0; form < TB_TEST_COUNT_OF(forms); form++)
    {
        const tb_test_file *const file = file_named(forms[form].name);
        tb_bitmap *bitmap = NULL;
        tb_bitmap_error error = TB_ZERO;
        tb_bitmap_info info = {0};
        TB_TEST_CONTEXT("%s", file->name);
        TB_TEST_REQUIRE_UINT(
            tb_bitmap_decode(file->bytes, file->length, NULL, NULL, &bitmap, &error), ==,
            TB_BITMAP_OK);
        TB_TEST_EXPECT_STRING(error.message, ==, "");
        tb_bitmap_info_of(bitmap, &info);
        TB_TEST_REQUIRE_UINT(info.width, ==, PICTURE_WIDTH);
        TB_TEST_REQUIRE_UINT(info.height, ==, PICTURE_HEIGHT);
        TB_TEST_EXPECT_UINT(info.format, ==, TB_BITMAP_RGBA8);
        TB_TEST_EXPECT_UINT(most_wrong(bitmap, forms[form].gray), <=, 8);
        tb_bitmap_destroy(bitmap);
    }
}

/* Whole numbers decode a file, so its pixels are the same on every machine:
 * these are what the reader gave when it was compared with libjpeg, from
 * whose own pixels none was more than 3 of 255 away. */
TB_TEST(jpeg, a_file_gives_the_same_pixels_everywhere)
{
    static const struct
    {
        const char *name;
        uint32_t crc;
    } known[] = {{"noise-baseline.jpg", 0xD1D549E4u}, {"noise-progressive.jpg", 0x875F3299u}};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(known); index++)
    {
        const tb_test_file *const file = file_named(known[index].name);
        tb_bitmap *bitmap = NULL;
        tb_bitmap_info info = {0};
        TB_TEST_CONTEXT("%s", file->name);
        TB_TEST_REQUIRE_UINT(tb_bitmap_decode(file->bytes, file->length, NULL, NULL, &bitmap, NULL),
                             ==, TB_BITMAP_OK);
        tb_bitmap_info_of(bitmap, &info);
        TB_TEST_EXPECT_HEX(tb_crc32(tb_bitmap_const_pixels(bitmap), info.size), ==,
                           known[index].crc);
        tb_bitmap_destroy(bitmap);
    }
}

/* Decode a block of the heap of exactly the file's length, so that a
 * sanitizer sees a read past it. */
static tb_bitmap_result decode_exactly(const uint8_t *bytes, size_t length, tb_bitmap_error *error)
{
    uint8_t *const copy = (uint8_t *)tb_malloc(length > 0 ? length : 1u);
    tb_bitmap *bitmap = NULL;

    memcpy(copy, bytes, length);
    const tb_bitmap_result result = tb_bitmap_decode(copy, length, NULL, NULL, &bitmap, error);
    TB_TEST_EXPECT((bitmap != NULL) == (result == TB_BITMAP_OK));
    tb_bitmap_destroy(bitmap);
    tb_free(copy);
    return result;
}

TB_TEST(jpeg, a_file_cut_anywhere_is_refused)
{
    static const char *const names[] = {"baseline-restarts.jpg", "progressive-420.jpg"};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(names); index++)
    {
        const tb_test_file *const file = file_named(names[index]);
        for (size_t length = 0; length < file->length; length++)
        {
            TB_TEST_CONTEXT("%s cut at %zu", file->name, length);
            TB_TEST_EXPECT_UINT(decode_exactly(file->bytes, length, NULL), !=, TB_BITMAP_OK);
        }
    }
}

/* Any byte may be wrong: the file decodes to something or is refused, and
 * nothing outside it is read or written, which the sanitizers watch. */
TB_TEST(jpeg, damage_anywhere_is_survived)
{
    tb_rng rng = {0};
    uint32_t decoded = 0;
    uint32_t refused = 0;

    tb_rng_seed(&rng, 7);
    for (size_t index = 0; index < tb_jpeg_files_count; index++)
    {
        const tb_test_file *const file = &tb_jpeg_files[index];
        uint8_t *const damaged = (uint8_t *)tb_malloc(file->length);
        for (size_t round = 0; round < 300; round++)
        {
            memcpy(damaged, file->bytes, file->length);
            for (size_t wound = 0; wound < 1u + round % 3u; wound++)
            {
                damaged[2u + (size_t)tb_rng_below(&rng, file->length - 2u)] =
                    (uint8_t)tb_rng_below(&rng, 256);
            }
            TB_TEST_CONTEXT("%s, round %zu", file->name, round);
            const bool survived = decode_exactly(damaged, file->length, NULL) == TB_BITMAP_OK;
            decoded += survived ? 1u : 0u;
            refused += survived ? 0u : 1u;
        }
        tb_free(damaged);
    }
    TB_TEST_EXPECT_UINT(decoded, >, 0);
    TB_TEST_EXPECT_UINT(refused, >, 0);
}

/* ---------------------------------------------------------------------------
 * Refusals, by one change to a sound file.
 * ------------------------------------------------------------------------- */

/* Where a marker's segment is, from its 0xFF; the first of them. */
static size_t segment_at(const tb_test_file *file, uint8_t marker)
{
    size_t at = 2;

    while (at + 4u < file->length && file->bytes[at] == 0xFFu && file->bytes[at + 1u] != marker)
    {
        at += 2u + ((size_t)file->bytes[at + 2u] << 8 | file->bytes[at + 3u]);
    }
    TB_TEST_REQUIRE_UINT(file->bytes[at + 1u], ==, marker);
    return at;
}

typedef struct change
{
    const char *file;
    uint8_t marker; /* The segment changed, and the byte of it from its marker. */
    uint8_t at;
    uint8_t to;
    tb_bitmap_result result;
    const char *reason;
} change;

#define SOF0 0xC0u
#define SOF2 0xC2u
#define DHT 0xC4u
#define DQT 0xDBu
#define DRI 0xDDu
#define SOS 0xDAu

TB_TEST(jpeg, each_thing_wrong_is_named)
{
    static const char baseline[] = "baseline-420.jpg";
    static const char progressive[] = "progressive-420.jpg";
    static const change changes[] = {
        {"cmyk.jpg", SOF0, 0, 0xFF, TB_BITMAP_UNSUPPORTED, "colors in CMYK"},
        {baseline, SOF0, 1, 0xC3, TB_BITMAP_UNSUPPORTED,
         "a lossless, hierarchical or arithmetic-coded picture"},
        {baseline, SOF0, 1, 0xC9, TB_BITMAP_UNSUPPORTED,
         "a lossless, hierarchical or arithmetic-coded picture"},
        {baseline, SOF0, 4, 12, TB_BITMAP_UNSUPPORTED, "samples that are not of 8 bits"},
        {baseline, SOF0, 6, 0, TB_BITMAP_UNSUPPORTED, "a height given after the pixels"},
        {baseline, SOF0, 8, 0, TB_BITMAP_MALFORMED, "a picture of no pixels or of no colors"},
        {baseline, SOF0, 9, 2, TB_BITMAP_MALFORMED, "a picture of no pixels or of no colors"},
        {baseline, SOF0, 9, 9, TB_BITMAP_MALFORMED, "the picture's header ends early"},
        {baseline, SOF0, 5, 0x7F, TB_BITMAP_TOO_LARGE, "an image over the limit"},
        {baseline, SOF0, 5, 0x3F, TB_BITMAP_MALFORMED, "the pixels end early"},
        {baseline, SOF0, 11, 0x20, TB_BITMAP_MALFORMED, "a component that is damaged"},
        {baseline, SOF0, 12, 4, TB_BITMAP_MALFORMED, "a component that is damaged"},
        {baseline, SOF0, 12, 3, TB_BITMAP_MALFORMED, "a scan before its tables"},
        {baseline, SOF0, 13, 1, TB_BITMAP_MALFORMED, "a component given twice"},
        {baseline, SOF0, 1, 0xEE, TB_BITMAP_MALFORMED, "a scan's header that is damaged"},
        {baseline, DQT, 4, 9, TB_BITMAP_MALFORMED, "a table of steps that is damaged"},
        {baseline, DQT, 4, 0x20, TB_BITMAP_MALFORMED, "a table of steps that is damaged"},
        {baseline, DHT, 4, 0x24, TB_BITMAP_MALFORMED, "a table of codes that is damaged"},
        {baseline, DHT, 5, 3, TB_BITMAP_MALFORMED, "a table of codes that is damaged"},
        {baseline, DHT, 20, 255, TB_BITMAP_MALFORMED, "a table of codes that is damaged"},
        {baseline, DHT, 1, 0xEE, TB_BITMAP_MALFORMED, "a scan before its tables"},
        {baseline, DHT, 2, 0xFF, TB_BITMAP_MALFORMED, "a segment past the end of the file"},
        {baseline, SOS, 4, 0, TB_BITMAP_MALFORMED, "a scan's header that is damaged"},
        {baseline, SOS, 5, 77, TB_BITMAP_MALFORMED, "a scan's header that is damaged"},
        {baseline, SOS, 6, 0x40, TB_BITMAP_MALFORMED, "a scan's header that is damaged"},
        {baseline, SOS, 7, 1, TB_BITMAP_MALFORMED, "a scan's header that is damaged"},
        {baseline, SOS, 12, 62, TB_BITMAP_MALFORMED, "a scan's header that is damaged"},
        {progressive, SOS, 12, 64, TB_BITMAP_MALFORMED, "a scan's header that is damaged"},
        {progressive, SOS, 12, 5, TB_BITMAP_MALFORMED, "a scan's header that is damaged"},
        {progressive, SOS, 13, 0x51, TB_BITMAP_MALFORMED, "a scan's header that is damaged"},
        {progressive, SOS, 13, 0x21, TB_BITMAP_MALFORMED, "a scan before its tables"},
        {"baseline-restarts.jpg", DRI, 5, 1, TB_BITMAP_MALFORMED, "a restart is missing"},
        {"baseline-restarts.jpg", DRI, 3, 3, TB_BITMAP_MALFORMED,
         "a restart interval that is damaged"},
    };

    for (size_t index = 0; index < TB_TEST_COUNT_OF(changes); index++)
    {
        const change *const made = &changes[index];
        const tb_test_file *const file = file_named(made->file);
        uint8_t *const bytes = (uint8_t *)tb_malloc(file->length);
        tb_bitmap_error error = TB_ZERO;
        memcpy(bytes, file->bytes, file->length);
        bytes[segment_at(file, made->marker) + made->at] = made->to;
        TB_TEST_CONTEXT("change %zu", index);
        TB_TEST_EXPECT_UINT(decode_exactly(bytes, file->length, &error), ==, made->result);
        TB_TEST_EXPECT_STRING(error.reason, ==, made->reason);
        tb_free(bytes);
    }
}

/* Repeat a file's bytes from one place to another `count` times. */
static size_t repeat(const tb_test_file *file, size_t from, size_t to, size_t count,
                     uint8_t **repeated)
{
    const size_t part = to - from;
    const size_t length = file->length + part * count;
    uint8_t *const bytes = (uint8_t *)tb_malloc(length);

    memcpy(bytes, file->bytes, to);
    for (size_t index = 0; index < count; index++)
    {
        memcpy(&bytes[to + part * index], &file->bytes[from], part);
    }
    memcpy(&bytes[to + part * count], &file->bytes[to], file->length - to);
    *repeated = bytes;
    return length;
}

/* A second frame, a scan again and again, and a file of tables alone. */
TB_TEST(jpeg, parts_repeated_or_missing_are_refused)
{
    const tb_test_file *const file = file_named("gray.jpg");
    const size_t frame = segment_at(file, SOF0);
    const size_t scan = segment_at(file, SOS);
    uint8_t *bytes = NULL;
    tb_bitmap_error error = TB_ZERO;

    size_t length = repeat(file, frame, frame + 13u, 1, &bytes);
    TB_TEST_EXPECT_UINT(decode_exactly(bytes, length, &error), ==, TB_BITMAP_MALFORMED);
    TB_TEST_EXPECT_STRING(error.reason, ==, "a second picture");
    tb_free(bytes);

    length = repeat(file, scan, file->length - 2u, 600, &bytes);
    TB_TEST_EXPECT_UINT(decode_exactly(bytes, length, &error), ==, TB_BITMAP_TOO_LARGE);
    TB_TEST_EXPECT_STRING(error.reason, ==, "too many scans");
    tb_free(bytes);

    bytes = (uint8_t *)tb_malloc(scan + 2u);
    memcpy(bytes, file->bytes, scan);
    bytes[scan] = 0xFFu;
    bytes[scan + 1u] = 0xD9u;
    TB_TEST_EXPECT_UINT(decode_exactly(bytes, scan + 2u, &error), ==, TB_BITMAP_MALFORMED);
    TB_TEST_EXPECT_STRING(error.reason, ==, "a picture without its pixels");
    tb_free(bytes);
}

TB_TEST(jpeg, memory_refused_is_no_memory)
{
    const tb_test_file *const file = file_named("gray.jpg");
    tb_test_allocator tracker = TB_ZERO;
    const tb_allocator allocator = tb_test_allocator_start(&tracker);
    tb_bitmap *bitmap = NULL;

    tb_test_allocator_fail_after(&tracker, 0);
    TB_TEST_EXPECT_UINT(
        tb_bitmap_decode(file->bytes, file->length, NULL, &allocator, &bitmap, NULL), ==,
        TB_BITMAP_NO_MEMORY);
    TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
}
