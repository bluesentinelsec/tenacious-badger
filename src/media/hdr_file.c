/* Radiance HDR files: a header of lines, a blank line, the size, and
 * scanlines of shared-exponent pixels (Ward, "Real Pixels", Graphics Gems II,
 * 1991), plain or run-length encoded in either of the format's two ways.
 * Every read is checked against the bytes there are: the file is untrusted. */
#include "hdr_internal.h"

#include "bitmap_internal.h"

#include "badger/assert.h"
#include "badger/decimal.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <math.h>
#include <string.h>

/* Widths a scanline of the newer encoding has. */
#define HDR_RUN_LEAST_WIDTH 8u
#define HDR_RUN_MOST_WIDTH 0x7FFFu
/* The newer encoding: a count over this is a run of the count less it. */
#define HDR_RUN 128u
/* What a stored exponent is over the exponent of a whole mantissa. */
#define HDR_EXPONENT_BIAS (128 + 8)
/* The most the older encoding's repeats are shifted by. */
#define HDR_MOST_SHIFT 24u

typedef struct hdr_reader
{
    const uint8_t *bytes;
    size_t length;
    size_t at;
    tb_bitmap_error *error;
} hdr_reader;

/* What the header says. */
typedef struct hdr_layout
{
    uint32_t width;
    uint32_t height;
    bool from_bottom;
    bool from_right;
    double exposure; /* What the pixels were multiplied by when written. */
} hdr_layout;

static tb_bitmap_result hdr_fail(const hdr_reader *reader, tb_bitmap_result result,
                                 const char *reason)
{
    return tb_bitmap_fail(reader->error, result, reader->at, reason);
}

/* A line of the header, without its end; false when the file ends first. */
static bool hdr_line(hdr_reader *reader, const char **line, size_t *length)
{
    const uint8_t *const start = reader->bytes + reader->at;
    const uint8_t *const end = (const uint8_t *)memchr(start, '\n', reader->length - reader->at);

    if (end == NULL)
    {
        return false;
    }
    *line = (const char *)start;
    *length = (size_t)(end - start);
    reader->at += *length + 1u;
    if (*length > 0 && start[*length - 1u] == '\r')
    {
        (*length)--;
    }
    return true;
}

/* Whether a line begins with some text, and what follows it. */
static bool hdr_begins(const char *line, size_t length, const char *with, const char **rest,
                       size_t *rest_length)
{
    const size_t with_length = tb_str_length(with);

    if (length < with_length || memcmp(line, with, with_length) != 0)
    {
        return false;
    }
    *rest = line + with_length;
    *rest_length = length - with_length;
    return true;
}

/* The header's lines, up to the blank one. */
static tb_bitmap_result hdr_read_header(hdr_reader *reader, hdr_layout *layout)
{
    const char *line = NULL;
    const char *rest = NULL;
    size_t length = 0;
    size_t rest_length = 0;

    layout->exposure = 1.0;
    for (;;)
    {
        const size_t began = reader->at;
        if (!hdr_line(reader, &line, &length))
        {
            return hdr_fail(reader, TB_BITMAP_MALFORMED, "the header ends early");
        }
        if (length == 0)
        {
            return TB_BITMAP_OK;
        }
        if (hdr_begins(line, length, "FORMAT=", &rest, &rest_length))
        {
            if (rest_length != 15u || memcmp(rest, "32-bit_rle_rgbe", 15) != 0)
            {
                reader->at = began;
                return hdr_fail(reader, TB_BITMAP_UNSUPPORTED,
                                "pixels that are not red, green and blue");
            }
        }
        if (hdr_begins(line, length, "EXPOSURE=", &rest, &rest_length))
        {
            double value = 0.0;
            while (rest_length > 0 && rest[0] == ' ')
            {
                rest++;
                rest_length--;
            }
            if (tb_decimal_parse(rest, rest_length, &value) != TB_DECIMAL_OK || !(value > 0.0) ||
                !isfinite(value))
            {
                reader->at = began;
                return hdr_fail(reader, TB_BITMAP_MALFORMED, "an exposure that is no number");
            }
            /* Each program that changed the exposure says so on a line. */
            layout->exposure *= value;
        }
    }
}

/* A whole number of the size's line, and the space before it. */
static bool hdr_number(const char **text, size_t *length, uint32_t *number)
{
    uint32_t value = 0;
    size_t digits = 0;

    if (*length == 0 || **text != ' ')
    {
        return false;
    }
    (*text)++;
    (*length)--;
    while (*length > 0 && **text >= '0' && **text <= '9')
    {
        if (value > (UINT32_MAX - 9u) / 10u)
        {
            return false;
        }
        value = value * 10u + (uint32_t)(**text - '0');
        (*text)++;
        (*length)--;
        digits++;
    }
    *number = value;
    return digits > 0;
}

/* The size's line: "-Y height +X width", or either axis the other way. */
static tb_bitmap_result hdr_read_size(hdr_reader *reader, hdr_layout *layout)
{
    const char *line = NULL;
    size_t length = 0;
    const size_t began = reader->at;

    if (!hdr_line(reader, &line, &length))
    {
        return hdr_fail(reader, TB_BITMAP_MALFORMED, "the size is missing");
    }
    const size_t after = reader->at;
    reader->at = began;
    if (length > 2 && (line[0] == '-' || line[0] == '+') && line[1] == 'X')
    {
        return hdr_fail(reader, TB_BITMAP_UNSUPPORTED, "pixels stored by columns");
    }
    if (length < 2 || (line[0] != '-' && line[0] != '+') || line[1] != 'Y')
    {
        return hdr_fail(reader, TB_BITMAP_MALFORMED, "a size that is none");
    }
    layout->from_bottom = line[0] == '+';
    line += 2;
    length -= 2u;
    if (!hdr_number(&line, &length, &layout->height) || length < 3u || line[0] != ' ' ||
        (line[1] != '-' && line[1] != '+') || line[2] != 'X')
    {
        return hdr_fail(reader, TB_BITMAP_MALFORMED, "a size that is none");
    }
    layout->from_right = line[1] == '-';
    line += 3;
    length -= 3u;
    if (!hdr_number(&line, &length, &layout->width) || length != 0 || layout->width == 0 ||
        layout->height == 0)
    {
        return hdr_fail(reader, TB_BITMAP_MALFORMED, "a size that is none");
    }
    reader->at = after;
    return TB_BITMAP_OK;
}

/* A scanline of the newer encoding: each of the four components in turn, in
 * runs and in literal bytes. */
static tb_bitmap_result hdr_read_runs(hdr_reader *reader, uint32_t width, uint8_t *scanline)
{
    for (uint32_t component = 0; component < 4u; component++)
    {
        uint32_t filled = 0;
        while (filled < width)
        {
            if (reader->length - reader->at < 2u)
            {
                return hdr_fail(reader, TB_BITMAP_MALFORMED, "a scanline ends early");
            }
            const uint32_t code = reader->bytes[reader->at];
            const bool run = code > HDR_RUN;
            const uint32_t count = run ? code - HDR_RUN : code;
            if (count == 0 || count > width - filled)
            {
                return hdr_fail(reader, TB_BITMAP_MALFORMED, "a run past its scanline");
            }
            reader->at++;
            if (!run && reader->length - reader->at < count)
            {
                return hdr_fail(reader, TB_BITMAP_MALFORMED, "a scanline ends early");
            }
            for (uint32_t index = 0; index < count; index++)
            {
                scanline[(size_t)(filled + index) * 4u + component] =
                    reader->bytes[reader->at + (run ? 0u : index)];
            }
            reader->at += run ? 1u : count;
            filled += count;
        }
    }
    return TB_BITMAP_OK;
}

/* A scanline of pixels as they are, where one of 1, 1, 1 repeats the pixel
 * before it, and one after another count in larger places. */
static tb_bitmap_result hdr_read_pixels(hdr_reader *reader, uint32_t width, uint8_t *scanline)
{
    uint32_t filled = 0;
    uint32_t shift = 0;

    while (filled < width)
    {
        if (reader->length - reader->at < 4u)
        {
            return hdr_fail(reader, TB_BITMAP_MALFORMED, "a scanline ends early");
        }
        const uint8_t *const pixel = reader->bytes + reader->at;
        if (pixel[0] != 1u || pixel[1] != 1u || pixel[2] != 1u)
        {
            memcpy(&scanline[(size_t)filled * 4u], pixel, 4);
            filled++;
            shift = 0;
            reader->at += 4u;
            continue;
        }
        const uint64_t count = shift <= HDR_MOST_SHIFT ? (uint64_t)pixel[3] << shift : UINT64_MAX;
        if (filled == 0 || count > width - filled)
        {
            return hdr_fail(reader, TB_BITMAP_MALFORMED, "a run past its scanline");
        }
        for (uint32_t index = 0; index < (uint32_t)count; index++)
        {
            memcpy(&scanline[(size_t)filled * 4u], &scanline[((size_t)filled - 1u) * 4u], 4);
            filled++;
        }
        shift += 8u;
        reader->at += 4u;
    }
    return TB_BITMAP_OK;
}

static tb_bitmap_result hdr_read_scanline(hdr_reader *reader, uint32_t width, uint8_t *scanline)
{
    const uint8_t *const start = reader->bytes + reader->at;

    if (width >= HDR_RUN_LEAST_WIDTH && width <= HDR_RUN_MOST_WIDTH &&
        reader->length - reader->at >= 4u && start[0] == 2u && start[1] == 2u && start[2] < 128u)
    {
        if (((uint32_t)start[2] << 8 | start[3]) != width)
        {
            return hdr_fail(reader, TB_BITMAP_MALFORMED, "a scanline of another width");
        }
        reader->at += 4u;
        return hdr_read_runs(reader, width, scanline);
    }
    return hdr_read_pixels(reader, width, scanline);
}

/* The light of a stored pixel: three mantissas that share an exponent. */
static tb_vec3 hdr_light(const uint8_t pixel[4], double exposure)
{
    if (pixel[3] == 0)
    {
        return TB_LITERAL(tb_vec3){0};
    }
    const double scale = ldexp(1.0, (int)pixel[3] - HDR_EXPONENT_BIAS) / exposure;

    return TB_LITERAL(tb_vec3){(float)(pixel[0] * scale), (float)(pixel[1] * scale),
                               (float)(pixel[2] * scale)};
}

static tb_bitmap_result hdr_read_image(hdr_reader *reader, const hdr_layout *layout,
                                       const tb_allocator *allocator, tb_hdr **image)
{
    tb_hdr *made = NULL;
    uint8_t *scanline = NULL;
    tb_bitmap_result result = TB_BITMAP_OK;

    /* The shortest scanline is four bytes: a file of fewer holds no such
     * image, and nothing is allocated for what it claims. */
    if ((reader->length - reader->at) / 4u < layout->height)
    {
        return hdr_fail(reader, TB_BITMAP_MALFORMED, "the pixels end early");
    }
    made = tb_hdr_try_create(layout->width, layout->height, allocator);
    if (made == NULL)
    {
        return tb_bitmap_fail(reader->error, TB_BITMAP_NO_MEMORY, TB_BITMAP_NO_OFFSET,
                              "no memory for the pixels");
    }
    scanline = (uint8_t *)tb_calloc(layout->width, 4);
    for (uint32_t index = 0; index < layout->height; index++)
    {
        result = hdr_read_scanline(reader, layout->width, scanline);
        if (result != TB_BITMAP_OK)
        {
            goto failed;
        }
        const uint32_t row = layout->from_bottom ? layout->height - 1u - index : index;
        tb_vec3 *const pixels = &made->pixels[(size_t)row * layout->width];
        for (uint32_t column = 0; column < layout->width; column++)
        {
            const uint32_t to = layout->from_right ? layout->width - 1u - column : column;
            pixels[to] = hdr_light(&scanline[(size_t)column * 4u], layout->exposure);
        }
    }
    tb_free(scanline);
    *image = made;
    return TB_BITMAP_OK;

failed:
    tb_free(scanline);
    tb_hdr_destroy(made);
    return result;
}

static tb_bitmap_result hdr_decode_limited(const uint8_t *bytes, size_t length,
                                           const tb_bitmap_limits *limits,
                                           const tb_allocator *allocator, tb_hdr **image,
                                           tb_bitmap_error *error)
{
    hdr_reader reader = {.bytes = bytes, .length = length, .error = error};
    hdr_layout layout = {0};

    if (length < 2u || bytes[0] != '#' || bytes[1] != '?')
    {
        return tb_bitmap_fail(error, TB_BITMAP_UNKNOWN_FORMAT, TB_BITMAP_NO_OFFSET,
                              "bytes that are not of a Radiance HDR file");
    }
    tb_bitmap_result result = hdr_read_header(&reader, &layout);
    if (result == TB_BITMAP_OK)
    {
        result = hdr_read_size(&reader, &layout);
    }
    if (result != TB_BITMAP_OK)
    {
        return result;
    }
    if (layout.width > limits->max_side || layout.height > limits->max_side ||
        (uint64_t)layout.width * layout.height > limits->max_pixels)
    {
        return hdr_fail(&reader, TB_BITMAP_TOO_LARGE, "an image over the limit");
    }
    return hdr_read_image(&reader, &layout, allocator, image);
}

tb_bitmap_result tb_hdr_decode(const void *bytes, size_t length,
                               const tb_bitmap_decode_options *options,
                               const tb_allocator *allocator, tb_hdr **image,
                               tb_bitmap_error *error)
{
    tb_bitmap_error found = {.offset = TB_BITMAP_NO_OFFSET, .reason = ""};
    tb_bitmap_limits limits = {0};
    tb_bitmap_result result = TB_BITMAP_OK;

    TB_ASSERT((bytes != NULL || length == 0) && image != NULL);
    *image = NULL;
    if (!tb_bitmap_limits_of(options, &limits))
    {
        result = tb_bitmap_fail(&found, TB_BITMAP_INVALID, TB_BITMAP_NO_OFFSET,
                                "limits over what an image can have");
    }
    else
    {
        result =
            hdr_decode_limited((const uint8_t *)bytes, length, &limits, allocator, image, &found);
    }
    tb_bitmap_describe(&found, limits.name);
    if (error != NULL)
    {
        *error = found;
    }
    return result;
}

tb_bitmap_result tb_hdr_load(struct tb_vfs *vfs, const char *path,
                             const tb_bitmap_decode_options *options, const tb_allocator *allocator,
                             tb_hdr **image, tb_bitmap_error *error)
{
    tb_bitmap_error found = {.offset = TB_BITMAP_NO_OFFSET, .reason = ""};
    tb_bitmap_limits limits = {0};
    tb_stream stream = {0};
    uint8_t *bytes = NULL;
    size_t length = 0;
    tb_bitmap_result result = TB_BITMAP_OK;

    TB_ASSERT(path != NULL && image != NULL);
    *image = NULL;
    if (!tb_bitmap_limits_of(options, &limits))
    {
        result = tb_bitmap_fail(&found, TB_BITMAP_INVALID, TB_BITMAP_NO_OFFSET,
                                "limits over what an image can have");
        goto done;
    }
    result = tb_bitmap_open(vfs, path, &stream, &found);
    if (result != TB_BITMAP_OK)
    {
        goto done;
    }
    result = tb_bitmap_read_all(&stream, limits.max_bytes, &bytes, &length, &found);
    (void)tb_stream_close(&stream);
    if (result == TB_BITMAP_OK)
    {
        result = hdr_decode_limited(bytes, length, &limits, allocator, image, &found);
        tb_free(bytes);
    }
done:
    tb_bitmap_describe(&found, path);
    if (error != NULL)
    {
        *error = found;
    }
    return result;
}
