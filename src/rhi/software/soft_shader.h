/* What a shader written as C (src/shader/shader_c.c) is to the software renderer:
 * a function that runs it for quads or groups of four vertices, what it takes and
 * gives, and how it reads constants, textures and buffers. */
#ifndef TB_SOFT_SHADER_H
#define TB_SOFT_SHADER_H

#include "soft_lanes.h"

#include "badger/rhi.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* The registers a draw's constants are at: b0, its push constants, and b1 and b2. */
#define TB_SOFT_CONSTANT_BUFFERS 3
/* The most resources and samplers one shader takes from the heaps. */
#define TB_SOFT_SLOTS 32
/* The faces of a cube, in the order +X, -X, +Y, -Y, +Z, -Z. */
#define TB_SOFT_FACES 6u

/* One level of one layer of a texture. */
typedef struct tb_soft_level
{
    const uint8_t *texels;
    uint32_t width, height;
    uint32_t pitch; /* bytes from one row to the next */
} tb_soft_level;

/* A view of a texture: its layers' levels, a layer's together. */
typedef struct tb_soft_texture
{
    tb_rhi_format format;
    uint32_t level_count;
    uint32_t layer_count;
    const tb_soft_level *levels;
} tb_soft_texture;

/* What a heap index named as a draw began: a texture, a buffer's bytes, or a
 * sampler. All zeros is none, which reads as zeros. */
typedef struct tb_soft_resource
{
    const tb_soft_texture *texture;
    const tb_rhi_sampler_desc *sampler;
    const uint8_t *bytes;
    uint32_t size;
} tb_soft_resource;

typedef struct tb_soft_context
{
    const uint8_t *constants[TB_SOFT_CONSTANT_BUFFERS];
    uint32_t constant_sizes[TB_SOFT_CONSTANT_BUFFERS];
    tb_soft_resource slots[TB_SOFT_SLOTS];
} tb_soft_context;

/* A value that a stage takes or gives, of one to four lanes of components. */
typedef struct tb_soft_part
{
    const char *semantic;
    uint32_t count;
    bool flat; /* the same over a triangle: its first vertex's */
} tb_soft_part;

/* Where the index of a heap that a slot is filled from is: a draw's constants. */
typedef struct tb_soft_slot
{
    bool sampler;
    uint32_t buffer;
    uint32_t offset;
} tb_soft_slot;

/* Run a shader `count` times, for four lanes each. Each run takes the shader's
 * inputs, `input_count` in a row, and gives its outputs; one that discards gives
 * the lanes it discarded after those. */
typedef void (*tb_soft_run_function)(const tb_soft_context *context, size_t count,
                                     const tb_lanes *in, tb_lanes *out);

typedef struct tb_soft_shader
{
    uint64_t hash; /* of its C, by which a compiled shader is found */
    tb_soft_run_function run;
    const tb_soft_part *inputs;
    size_t input_part_count;
    const tb_soft_part *outputs;
    size_t output_part_count;
    const tb_soft_slot *slots;
    size_t slot_count;
    uint32_t input_count;
    uint32_t output_count;
    bool pixel;
    bool discards;
} tb_soft_shader;

/* Texels of a format as numbers, from the words each lane's texel has; a color of an sRGB
 * format as it is stored (soft_texture.c). */
tb_lanes4 tb_soft_decode(tb_rhi_format format, const tb_lanes words[4]);

/* The word at a byte of a constant buffer; 0 past its end. */
static inline uint32_t tb_soft_word(const tb_soft_context *context, uint32_t buffer, uint32_t at)
{
    uint32_t word = 0;

    if (at <= context->constant_sizes[buffer] &&
        context->constant_sizes[buffer] - at >= sizeof(word))
    {
        memcpy(&word, context->constants[buffer] + at, sizeof(word));
    }
    return word;
}

static inline tb_lanes tb_soft_constant(const tb_soft_context *context, uint32_t buffer,
                                        uint32_t at)
{
    return tb_lanes_bits(tb_soft_word(context, buffer, at));
}

/* The word each lane's own number of bytes past `at`. */
static inline tb_lanes tb_soft_constant_at(const tb_soft_context *context, uint32_t buffer,
                                           uint32_t at, tb_lanes moved)
{
    uint32_t words[4] = {0};

    tb_lanes_store(words, moved);
    for (int lane = 0; lane < 4; lane++)
    {
        words[lane] = tb_soft_word(context, buffer, at + words[lane]);
    }
    return tb_lanes_load(words);
}

/* Four words of a buffer from each lane's byte offset; zeros past its end. */
tb_lanes4 tb_soft_load(const tb_soft_resource *buffer, tb_lanes at);

/* The texel at a column, a row and a level; zeros outside the texture. */
tb_lanes4 tb_soft_texel(const tb_soft_resource *texture, tb_lanes x, tb_lanes y, tb_lanes level);

/* A texture sampled, at the level the quad's own derivatives give and `bias`, or at
 * the one named. The nearest level is read, never two blended. */
tb_lanes4 tb_soft_sample(const tb_soft_resource *texture, const tb_soft_resource *sampler,
                         tb_lanes u, tb_lanes v, tb_lanes bias);
tb_lanes4 tb_soft_sample_level(const tb_soft_resource *texture, const tb_soft_resource *sampler,
                               tb_lanes u, tb_lanes v, tb_lanes level);
/* At the level that steps of the coordinates from pixel to pixel give: across, then down. */
tb_lanes4 tb_soft_sample_grad(const tb_soft_resource *texture, const tb_soft_resource *sampler,
                              tb_lanes u, tb_lanes v, tb_lanes across_u, tb_lanes across_v,
                              tb_lanes down_u, tb_lanes down_v);
/* As those, of a cube, by a direction of any length. */
tb_lanes4 tb_soft_sample_cube(const tb_soft_resource *texture, const tb_soft_resource *sampler,
                              tb_lanes x, tb_lanes y, tb_lanes z, tb_lanes bias);
tb_lanes4 tb_soft_sample_cube_level(const tb_soft_resource *texture,
                                    const tb_soft_resource *sampler, tb_lanes x, tb_lanes y,
                                    tb_lanes z, tb_lanes level);

#endif
