/** @file hdr.h
 * @brief Images of light: pixels of linear red, green and blue with no upper
 * limit, read from Radiance HDR files, and made into what lights a scene.
 *
 * A photograph of a whole sky, a panorama, holds how bright each way of it is:
 * a white cloud at 2, a blue sky at a half, the sun at tens of thousands. A
 * bitmap (badger/bitmap.h) stops at 1, so light has a type of its own.
 *
 * @code
 * tb_hdr *sky = NULL;
 * tb_bitmap_error error = {0};
 * if (tb_hdr_load(NULL, "skies/noon.hdr", NULL, NULL, &sky, &error) != TB_BITMAP_OK)
 * {
 *     tb_log_error(log, "%s", error.message); // skies/noon.hdr: byte 81: a scanline ends early
 * }
 * tb_hdr_sun sun = {0};
 * const bool sunny = tb_hdr_take_sun(sky, &sun);  // the sun as a light, out of the picture
 * tb_hdr_to_cube(sky, side, texels, count);       // the rest as a cube map's texels
 * tb_hdr_destroy(sky);
 * @endcode
 *
 * **The two layers.** This is the primitive layer: it knows nothing of the
 * GPU. The productivity layer is tb_sky_load() (badger/sky.h), which takes a
 * file to a sky and its sun in one call.
 *
 * **Panoramas** are equirectangular: across is the compass, all the way round,
 * and down is from straight up to straight down. The middle of the image is
 * the way a camera looks before it is turned, toward -Z, and to the right of
 * it is +X.
 *
 * **Files are untrusted**, and are read as badger/bitmap.h reads them, with
 * its options, limits, results and errors.
 *
 * @par Threading
 * An image is externally synchronized. Functions that make one are
 * thread-safe, as the allocator given is; tb_half_from_float() and
 * tb_half_to_float() are thread-safe.
 */
#ifndef TB_HDR_H
#define TB_HDR_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/bitmap.h"
#include "badger/math.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct tb_vfs;

/** @brief An image of light. Made by tb_hdr_create(), tb_hdr_decode() or
 * tb_hdr_load(); owned by the caller; destroyed by tb_hdr_destroy(). */
typedef struct tb_hdr tb_hdr;

/**
 * @brief Make an image of no light.
 * @param width Pixels across, from 1 to #TB_BITMAP_MAX_DIMENSION.
 * @param height Pixels down; likewise.
 * @param allocator Where it lives, or NULL for the heap.
 * @return The image, the caller's to destroy with tb_hdr_destroy(); never NULL.
 */
TB_API tb_hdr *tb_hdr_create(uint32_t width, uint32_t height, const tb_allocator *allocator);

/** @brief Destroy an image. @param image An image, or NULL to do nothing. */
TB_API void tb_hdr_destroy(tb_hdr *image);

/** @brief An image's size.
 * @param image Required.
 * @param[out] width Required; receives the pixels across.
 * @param[out] height Required; receives the pixels down. */
TB_API void tb_hdr_size(const tb_hdr *image, uint32_t *width, uint32_t *height);

/** @brief An image's pixels, to read or to change: `width * height` of linear
 * red, green and blue, rows from the top with nothing between them.
 * @param image Required.
 * @return The pixels, the image's: valid until it is destroyed; never NULL. */
TB_API tb_vec3 *tb_hdr_pixels(tb_hdr *image);

/**
 * @brief Decode a Radiance HDR file (`.hdr`, `.pic`) held in memory.
 * @param bytes The file; NULL only at length 0. Not kept.
 * @param length Bytes of the file.
 * @param options As tb_bitmap_decode(); a pixel is 12 bytes here.
 * @param allocator Where the image lives, or NULL for the heap.
 * @param[out] image Required; the image on OK, the caller's to destroy with
 * tb_hdr_destroy(); NULL on failure.
 * @param[out] error Why it failed; NULL when nobody asks.
 * @return OK, UNKNOWN_FORMAT, UNSUPPORTED for a file in XYZ or stored by
 * columns, MALFORMED, TOO_LARGE, NO_MEMORY, or INVALID for bad options.
 */
TB_API tb_bitmap_result tb_hdr_decode(const void *bytes, size_t length,
                                      const tb_bitmap_decode_options *options,
                                      const tb_allocator *allocator, tb_hdr **image,
                                      tb_bitmap_error *error);

/**
 * @brief Load a Radiance HDR file, as tb_hdr_decode() decodes it.
 * @param vfs The VFS `path` names a file of; NULL for the file system.
 * @param path Required; UTF-8. Messages name it, not the options' name.
 * @param options As tb_hdr_decode(). @param allocator As tb_hdr_decode().
 * @param[out] image As tb_hdr_decode(). @param[out] error As tb_hdr_decode().
 * @return As tb_hdr_decode(), or NOT_FOUND, or INPUT_FAILED.
 */
TB_API tb_bitmap_result tb_hdr_load(struct tb_vfs *vfs, const char *path,
                                    const tb_bitmap_decode_options *options,
                                    const tb_allocator *allocator, tb_hdr **image,
                                    tb_bitmap_error *error);

/** @brief The way in the world a place in a panorama is.
 * @param u Across, from 0 at the left edge to 1 at the right.
 * @param v Down, from 0 straight up to 1 straight down.
 * @return Of unit length.
 * @par Threading Thread-safe. */
TB_API tb_vec3 tb_hdr_direction(float u, float v);

/** @brief The light of a panorama from one way, filtered between its pixels.
 * @param image Required; a panorama.
 * @param direction Of unit length.
 * @return Linear red, green and blue. */
TB_API tb_vec3 tb_hdr_sample(const tb_hdr *image, tb_vec3 direction);

/** @brief The sun of a panorama, as a light. */
typedef struct tb_hdr_sun
{
    tb_vec3 direction; /**< Toward the sun, of unit length. */
    /** What it lays on a surface that faces it: linear red, green and blue. A
     * white surface so lit is this over pi, so a directional #tb_light of
     * color times intensity equal to this over pi lights as it does. */
    tb_vec3 irradiance;
} tb_hdr_sun;

/**
 * @brief Take the sun out of a panorama: its light is given back as a
 * directional light's, which casts sharp shadows, and its place in the
 * picture is dimmed to a few times the sky about it, so that nothing is lit
 * by it twice.
 * @param image Required; a panorama; changed only when it has a sun.
 * @param[out] sun Required; the sun; zero when there is none.
 * @return Whether there was a sun: something far brighter than the rest. An
 * overcast sky has none; at night it is the moon, or a lamp.
 */
TB_API bool tb_hdr_take_sun(tb_hdr *image, tb_hdr_sun *sun);

/**
 * @brief Write a panorama as the six faces of a cube map, as
 * tb_texture_create_cube() takes them for #TB_TEXTURE_LIGHT.
 * @param image Required; a panorama.
 * @param side Texels a side of a face; at least 1. A quarter of the image's
 * width keeps its detail.
 * @param[out] texels Required; receives `side * side * 6` texels of four
 * halves: red, green, blue, and 1.
 * @param count The halves `texels` holds: at least `side * side * 24`.
 */
TB_API void tb_hdr_to_cube(const tb_hdr *image, uint32_t side, uint16_t *texels, size_t count);

/** @brief A number as 16 bits of floating point, rounded to the nearest; one
 * past the largest a half holds, 65504, is that.
 * @param value Any number; a NaN gives 0.
 * @return The half's bits. */
TB_API uint16_t tb_half_from_float(float value);

/** @brief The number 16 bits of floating point hold.
 * @param half The half's bits.
 * @return The number, exactly. */
TB_API float tb_half_to_float(uint16_t half);

#endif
