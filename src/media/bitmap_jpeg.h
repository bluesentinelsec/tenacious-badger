/* What the JPEG reader's two halves share: reading a file into blocks of
 * coefficients (bitmap_jpeg.c), and blocks into pixels (bitmap_jpeg_pixels.c). */
#ifndef TB_BITMAP_JPEG_H
#define TB_BITMAP_JPEG_H

#include "bitmap_internal.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Samples a side of a block, and in all. */
#define JPEG_SIDE 8u
#define JPEG_BLOCK 64u
/* The most components read, and the most tables of each kind a file has. */
#define JPEG_COMPONENTS 3u
#define JPEG_TABLES 4u
/* Bits of a Huffman code, at most, and of one found without a search. */
#define JPEG_LONGEST_CODE 16u
#define JPEG_QUICK_BITS 9u

typedef struct jpeg_table
{
    /* A code's length and symbol by the next bits, or 0 for a longer one. */
    uint16_t quick[1u << JPEG_QUICK_BITS];
    uint32_t count[JPEG_LONGEST_CODE + 1u];  /* Codes of each length. */
    uint32_t first[JPEG_LONGEST_CODE + 1u];  /* The first code of each. */
    uint32_t offset[JPEG_LONGEST_CODE + 1u]; /* Where its symbol is. */
    uint8_t symbols[256];
    bool given;
} jpeg_table;

typedef struct jpeg_component
{
    uint32_t id;
    uint32_t across; /* Blocks of it in a unit, by its sampling. */
    uint32_t down;
    uint32_t quantizer;
    uint32_t dc_table; /* Of the scan being read. */
    uint32_t ac_table;
    int32_t dc;     /* The last block's first coefficient. */
    uint32_t width; /* Samples of the picture in it. */
    uint32_t height;
    uint32_t blocks_across; /* Blocks held, whole units of them. */
    uint32_t blocks_down;
    size_t stride;         /* Of its samples. */
    uint8_t *samples;      /* Of the heap. */
    int16_t *coefficients; /* Of the heap, for a progressive file. */
    bool begun;            /* A scan held it. */
} jpeg_component;

/* The scan being read. */
typedef struct jpeg_scan
{
    uint32_t component_count;
    uint32_t components[JPEG_COMPONENTS]; /* By index. */
    uint32_t from;                        /* Of the coefficients it holds, in file order. */
    uint32_t to;
    uint32_t high; /* The bit after the ones it adds; 0 for a first scan. */
    uint32_t low;
    uint32_t blocks_done; /* How many blocks from here hold nothing more. */
} jpeg_scan;

typedef struct jpeg_bits
{
    uint32_t held;    /* The next bits, from the top. */
    uint32_t count;   /* How many. */
    uint32_t padding; /* How many of them are not the file's. */
} jpeg_bits;

typedef struct jpeg_decoder
{
    const uint8_t *bytes;
    size_t length;
    size_t at;
    uint32_t max_side;
    uint64_t max_pixels;
    tb_bitmap_error *error;
    uint32_t width;
    uint32_t height;
    bool progressive;
    uint32_t component_count;
    jpeg_component components[JPEG_COMPONENTS];
    uint32_t most_across; /* The densest component's sampling. */
    uint32_t most_down;
    uint32_t units_across; /* Units of blocks in the picture. */
    uint32_t units_down;
    uint32_t restart_interval; /* Units between restart markers; 0 for none. */
    uint32_t scan_count;
    jpeg_scan scan;
    jpeg_bits bits;
    uint16_t quantizers[JPEG_TABLES][JPEG_BLOCK]; /* In rows, not in file order. */
    bool has_quantizer[JPEG_TABLES];
    jpeg_table tables[2][JPEG_TABLES]; /* Of first coefficients, and of the rest. */
    bool jfif;
    bool adobe;
    uint32_t adobe_transform;
} jpeg_decoder;

/* Where the samples of a component's block begin. */
static inline uint8_t *jpeg_block_place(const jpeg_component *component, uint32_t column,
                                        uint32_t row)
{
    return &component
                ->samples[(size_t)row * JPEG_SIDE * component->stride + (size_t)column * JPEG_SIDE];
}

/* A block's samples: its coefficients, in rows, times their steps, by the
 * inverse cosine transform. */
void jpeg_block_samples(const int16_t *block, const uint16_t *quantizer, uint8_t *samples,
                        size_t stride);

/* The samples of the coefficients a progressive file kept. */
void jpeg_finish_samples(jpeg_decoder *decoder);

/* The picture's pixels from its components' samples. */
void jpeg_write_pixels(const jpeg_decoder *decoder, bool rgb, tb_bitmap *bitmap);

#endif
