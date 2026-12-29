/** @file block_compression.h
 * @brief Block compression of images: the formats that graphics hardware samples as they are,
 * at a byte a texel, a quarter of what plain RGBA takes.
 *
 * An image is cut into blocks of 4 by 4 texels, each 16 bytes whatever is in it, so that a GPU
 * reads any texel without the ones before it. What is lost is detail within a block, which is
 * seldom seen in a texture on a surface.
 *
 * This is the primitive layer, which knows nothing of a GPU: pixels in, blocks out. A texture
 * of the renderer's is compressed for its caller by tb_texture_desc::compressed
 * (badger/material.h).
 * @code
 * const size_t size = tb_block_compressed_size(width, height);
 * uint8_t *const blocks = tb_malloc(size);
 * tb_block_compress(TB_BLOCK_BC7, pixels, width, height, (size_t)width * 4u, blocks, size);
 * @endcode
 *
 * Rows of blocks do not depend on each other. To compress an image on several threads, give
 * each thread a part of it whose height is a multiple of 4.
 *
 * @par Threading
 * Thread-safe: the functions keep no state between calls.
 */
#ifndef TB_BLOCK_COMPRESSION_H
#define TB_BLOCK_COMPRESSION_H

#include "badger/api.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Texels a side of a block. */
#define TB_BLOCK_SIDE 4u
/** @brief Bytes of a block, in every format here. */
#define TB_BLOCK_BYTES 16u

/** @brief How blocks hold their texels. */
typedef enum tb_block_format
{
    /** Red and green alone, each as a line of eight values: directions, of which the third
     * part follows from the two. Read back with 0 in blue and 255 in alpha. */
    TB_BLOCK_BC5,
    /** Red, green, blue and alpha: colors, and values in several channels. */
    TB_BLOCK_BC7
} tb_block_format;

/**
 * @brief Bytes an image takes compressed. A side that is no multiple of 4 is rounded up to one.
 * @param width Texels; any value.
 * @param height Texels; any value.
 * @return Bytes; 0 for no texels, and SIZE_MAX for more bytes than a size holds.
 */
TB_API size_t tb_block_compressed_size(uint32_t width, uint32_t height);

/**
 * @brief Compress an image. A block that goes past its right or bottom edge repeats the edge's
 * texels. A block of BC7 is written in its mode 6, one line of 16 colors through all four
 * channels.
 * @param format The blocks to write.
 * @param pixels Required; RGBA, 8 bits a channel, rows from the top; borrowed for the call.
 * BC5 reads red and green.
 * @param width Texels; more than 0.
 * @param height Texels; more than 0.
 * @param row_pitch Bytes from a row to the next; at least `width * 4`.
 * @param blocks Required; receives the blocks, rows of them from the top, with nothing between.
 * @param size Bytes of `blocks`; at least tb_block_compressed_size().
 */
TB_API void tb_block_compress(tb_block_format format, const uint8_t *pixels, uint32_t width,
                              uint32_t height, size_t row_pitch, uint8_t *blocks, size_t size);

/**
 * @brief Read an image back from its blocks, as a GPU would sample it: to look at what
 * compressing lost, and where nothing samples blocks.
 * @param format The blocks' format.
 * @param blocks Required; as tb_block_compress() writes them; borrowed for the call.
 * @param size Bytes of `blocks`.
 * @param width Texels of the image; more than 0.
 * @param height Texels of the image; more than 0.
 * @param pixels Required; receives RGBA, 8 bits a channel, rows from the top. Untouched where
 * it returns false for too few bytes; else undefined where it returns false.
 * @param row_pitch Bytes from a row of `pixels` to the next; at least `width * 4`.
 * @return Whether it was read: false where `size` is less than the image's, or a block of BC7
 * is of a mode other than 6, which other encoders write.
 */
TB_API bool tb_block_decompress(tb_block_format format, const uint8_t *blocks, size_t size,
                                uint32_t width, uint32_t height, uint8_t *pixels, size_t row_pitch);

#endif
