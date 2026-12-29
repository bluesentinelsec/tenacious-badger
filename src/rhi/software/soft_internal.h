/* The software backend: a device that draws on the CPU, as its files share it.
 *
 * A list records commands, and a submission runs them in order on the thread that
 * makes it, which returns when they are done (soft_replay.c). The draws of a pass are
 * kept until it ends, and then drawn together in two steps, each on every core
 * (soft_draw.c, soft_raster.c):
 *
 * 1. The draws' primitives are parted into chunks. A chunk's vertices are shaded, its
 *    triangles clipped and set up, and each put in the bins of the tiles it may cover.
 * 2. The targets are parted into tiles. A tile's triangles are drawn in the order they
 *    were given, so that no two threads write one pixel and no pixel's order is lost. */
#ifndef TB_SOFT_INTERNAL_H
#define TB_SOFT_INTERNAL_H

#include "../rhi_backend.h"
#include "soft_shader.h"

#include "badger/array.h"
#include "badger/thread.h"

/* What the software backend's clock ticks at, a second: it counts nanoseconds. */
#define TB_SOFT_TICKS 1000000000u
/* Texels on a side of the largest texture. */
#define TB_SOFT_MAX_SIZE 8192u
/* Pixels on a side of a tile, and of the blocks a tile is searched by. */
#define TB_SOFT_TILE 32
#define TB_SOFT_BLOCK 8
/* The most quads shaded at once, and kept by a tile before they are: a few times
 * those it has. */
#define TB_SOFT_BATCH 64u
#define TB_SOFT_WAITING 1024u
/* The most components a vertex shader gives a pixel shader. */
#define TB_SOFT_VARYINGS 64u
/* The most parts a vertex shader takes. */
#define TB_SOFT_VERTEX_PARTS (TB_RHI_VERTEX_ATTRIBUTES + 2)
/* What stands for a lane of outputs that there is none of. */
#define TB_SOFT_NO_LANE UINT32_MAX

struct tb_jobs;

typedef struct soft_buffer
{
    uint8_t *bytes;
    uint64_t size;
    uint32_t index; /* in the heap, or TB_RHI_NO_INDEX */
} soft_buffer;

typedef struct soft_texture
{
    tb_rhi_texture_desc desc;
    tb_soft_texture view;
    tb_soft_level *levels;
    uint8_t *texels;
    uint32_t index; /* in the heap, or TB_RHI_NO_INDEX */
} soft_texture;

typedef struct soft_sampler
{
    tb_rhi_sampler_desc desc;
    uint32_t index;
} soft_sampler;

/* Where a part of what a vertex shader takes comes from. */
typedef enum soft_source
{
    SOFT_FROM_BUFFER,
    SOFT_FROM_VERTEX_ID,
    SOFT_FROM_INSTANCE_ID
} soft_source;

typedef struct soft_attribute
{
    soft_source source;
    uint32_t count; /* of components the shader takes */
    tb_rhi_format format;
    uint32_t buffer, offset, stride;
    bool per_instance;
} soft_attribute;

/* Where a component of what a pixel shader takes comes from. */
typedef enum soft_varying_kind
{
    SOFT_VARYING_NONE, /* the vertex shader gives none: zero */
    SOFT_VARYING_SMOOTH,
    SOFT_VARYING_FLAT,
    SOFT_VARYING_POSITION, /* `kept` is its component, 0 to 3 */
    SOFT_VARYING_FRONT
} soft_varying_kind;

typedef struct soft_varying
{
    soft_varying_kind kind;
    uint32_t kept; /* its place among what is kept of a vertex */
} soft_varying;

typedef struct soft_pipeline
{
    const tb_soft_shader *vertex;
    const tb_soft_shader *pixel; /* NULL for none */
    tb_rhi_graphics_pipeline_desc desc;
    soft_attribute attributes[TB_SOFT_VERTEX_PARTS];
    uint32_t attribute_count;
    uint32_t position;               /* the vertex shader's first lane of SV_Position */
    uint32_t kept[TB_SOFT_VARYINGS]; /* the vertex shader's lanes that are kept */
    uint32_t kept_count;
    soft_varying varyings[TB_SOFT_VARYINGS]; /* what the pixel shader takes, by lane */
    uint32_t varying_count;
    uint32_t colors[TB_RHI_COLOR_TARGETS];      /* a target's first lane, or none */
    uint32_t color_parts[TB_RHI_COLOR_TARGETS]; /* components given to it */
} soft_pipeline;

/* ---------------------------------------------------------------------------
 * Lists.
 * ------------------------------------------------------------------------- */

typedef struct soft_range
{
    const soft_buffer *buffer;
    uint64_t offset;
} soft_range;

typedef struct soft_push
{
    uint8_t bytes[TB_RHI_PUSH_CONSTANT_BYTES];
} soft_push;

typedef struct soft_draw_state
{
    const soft_pipeline *pipeline;
    uint32_t push; /* the list's block of push constants, by its place */
    soft_range constants[TB_RHI_CONSTANT_BUFFER_SLOTS];
    soft_range vertices[TB_RHI_VERTEX_BUFFERS];
    soft_range indices;
    tb_rhi_format index_format;
} soft_draw_state;

typedef struct soft_draw_command
{
    soft_draw_state state;
    uint32_t count, instances, first, first_instance;
    int32_t base;
    bool indexed;
} soft_draw_command;

typedef struct soft_buffer_copy
{
    soft_buffer *dest;
    uint64_t dest_offset;
    soft_range source;
    uint64_t bytes;
} soft_buffer_copy;

typedef struct soft_stamp
{
    soft_buffer *buffer;
    uint64_t offset;
} soft_stamp;

typedef struct soft_viewport
{
    float x, y, width, height, near_depth, far_depth;
} soft_viewport;

typedef enum soft_operation
{
    SOFT_BEGIN_PASS,
    SOFT_END_PASS,
    SOFT_VIEWPORT,
    SOFT_SCISSOR,
    SOFT_DRAW,
    SOFT_COPY_BUFFER,
    SOFT_FILL_TEXTURE,
    SOFT_READ_TEXTURE,
    SOFT_STAMP
} soft_operation;

typedef struct soft_command
{
    soft_operation operation;
    union {
        tb_rhi_pass_ref pass;
        soft_viewport viewport;
        tb_rhi_rect scissor;
        soft_draw_command draw;
        soft_buffer_copy copy;
        tb_rhi_texture_copy_ref image;
        soft_stamp stamp;
    } data;
} soft_command;

typedef struct soft_list
{
    tb_array *commands; /* soft_command */
    tb_array *pushes;   /* soft_push, one for each run of draws that share it */
    soft_push push;     /* what the next draw has */
    bool push_fresh;    /* it differs from the last of `pushes` */
    soft_draw_state state;
} soft_list;

/* ---------------------------------------------------------------------------
 * A pass being drawn.
 * ------------------------------------------------------------------------- */

/* Pixels from the first to the last, both within. */
typedef struct soft_bounds
{
    int32_t left, top, right, bottom;
} soft_bounds;

/* Bytes of a buffer, from where a draw begins to read. */
typedef struct soft_bytes
{
    const uint8_t *bytes;
    uint64_t size;
} soft_bytes;

typedef struct soft_draw
{
    const soft_pipeline *pipeline;
    tb_soft_context vertex, pixel;
    soft_bytes vertices[TB_RHI_VERTEX_BUFFERS];
    soft_bytes indices;
    bool indexed, wide;
    uint32_t first, first_instance;
    int32_t base;
    uint32_t primitives; /* of one instance */
    uint64_t all;        /* of every instance */
    soft_viewport viewport;
    soft_bounds bounds; /* the scissor's, within the targets */
} soft_draw;

/* A triangle on the screen, its corners in the order that makes its area positive. */
typedef struct soft_triangle
{
    int32_t x[3], y[3];            /* in 1/256 of a pixel */
    float depth, depth_x, depth_y; /* at the first corner, and a pixel's step */
    /* A pixel's steps of the weights of the second and the third corner. */
    float second_x, second_y, third_x, third_y;
    float inverse_w[3];
    soft_bounds box;    /* the pixels that it may cover and the draw may write */
    uint32_t vertex[3]; /* the corners' places in the chunk's `kept` */
    uint32_t flat;      /* the vertex whose flat values it has */
    bool front;
} soft_triangle;

/* Some primitives of a draw, and what became of them. */
typedef struct soft_chunk
{
    const soft_draw *draw;
    uint64_t first;
    uint32_t count;
    uint32_t *kept; /* what is kept of each vertex, `stride` words */
    uint32_t stride;
    uint32_t vertex_count, vertex_capacity; /* capacity in words */
    soft_triangle *triangles;
    uint32_t triangle_count, triangle_capacity;
    uint32_t *starts; /* a tile's first triangle in `binned`, and the end of the last */
    uint32_t start_capacity;
    uint32_t *binned;
    uint32_t binned_capacity;
} soft_chunk;

/* A level of a texture as a pass writes it. */
typedef struct soft_target
{
    uint8_t *texels; /* NULL for none */
    uint32_t pitch;
    tb_rhi_format format;
    uint32_t bytes; /* of a texel */
} soft_target;

typedef struct soft_pass
{
    tb_rhi_pass_ref ref;
    soft_target colors[TB_RHI_COLOR_TARGETS];
    soft_target depth;
    int32_t width, height;
    uint32_t tiles_across, tiles_down;
    soft_viewport viewport;
    soft_bounds scissor;
    size_t most_in, most_out; /* lanes a pixel shader of its draws takes and gives */
    bool cleared;             /* its targets' first contents are in place */
} soft_pass;

/* Two by two pixels that a triangle covers some of, waiting to be shaded. */
typedef struct soft_quad
{
    const soft_chunk *chunk;
    const soft_triangle *triangle;
    int32_t x, y;
    uint32_t mask;
    uint32_t order; /* the triangle's, among the tile's */
} soft_quad;

/* What a tile is drawn with. */
typedef struct soft_tile_memory
{
    tb_lanes depths[TB_SOFT_WAITING]; /* of each quad */
    soft_quad quads[TB_SOFT_WAITING];
    /* The order of the last opaque triangle to cover each pixel. */
    uint32_t owners[TB_SOFT_TILE * TB_SOFT_TILE];
} soft_tile_memory;

/* What one thread works in, lent for a piece of work. */
typedef struct soft_scratch soft_scratch;
struct soft_scratch
{
    soft_scratch *next;
    tb_lanes *in, *out; /* a shader's */
    size_t in_capacity, out_capacity;
    uint32_t *words;
    size_t word_capacity;
    soft_tile_memory *tile; /* one, or room for none yet */
    size_t tile_capacity;
};

typedef struct soft_device
{
    struct tb_jobs *jobs;
    /* The heaps. An object's place is written as it is made and as it goes, which the
     * device in rhi.c keeps apart from any submission that reads it. */
    tb_soft_resource *resources;
    tb_soft_resource *samplers;
    uint32_t resource_count, sampler_count;
    const tb_soft_shader *const *shaders; /* found beside the engine's own */
    size_t shader_count;
    float light[256]; /* the light each code of sRGB is */
    tb_mutex lock;    /* guards what follows */
    uint64_t completed;
    soft_scratch *idle;
    /* What a submission draws with, kept for the next; one runs at a time. */
    tb_array *draws; /* soft_draw */
    soft_chunk *chunks;
    size_t chunk_count, chunk_capacity;
    soft_pass pass;
} soft_device;

/* Shaders of a program's own, for a device to find by their hash: borrowed. */
void tb_soft_add_shaders(soft_device *device, const tb_soft_shader *const *shaders, size_t count);

/* ---------------------------------------------------------------------------
 * Pipelines (soft_pipeline.c).
 * ------------------------------------------------------------------------- */

tb_rhi_result tb_soft_shader_create(void *state, const tb_rhi_shader_desc *desc, void **object,
                                    tb_rhi_error *error);
void tb_soft_shader_destroy(void *state, void *object);
tb_rhi_result tb_soft_pipeline_create(void *state, const tb_rhi_graphics_pipeline_ref *ref,
                                      void **object, tb_rhi_error *error);
void tb_soft_pipeline_destroy(void *state, void *object);

/* ---------------------------------------------------------------------------
 * Commands (soft_commands.c), and a submission of them (soft_replay.c).
 * ------------------------------------------------------------------------- */

void *tb_soft_list_begin(void *state);
void tb_soft_list_discard(void *state, void *object);
void tb_soft_cmd_barriers(void *list, const tb_rhi_barrier_ref *barriers, size_t count);
void tb_soft_cmd_begin_pass(void *list, const tb_rhi_pass_ref *pass);
void tb_soft_cmd_end_pass(void *list);
void tb_soft_cmd_viewport(void *list, float x, float y, float width, float height, float near_depth,
                          float far_depth);
void tb_soft_cmd_scissor(void *list, tb_rhi_rect rect);
void tb_soft_cmd_pipeline(void *list, void *pipeline, bool compute);
void tb_soft_cmd_push_constants(void *list, const void *data, size_t size);
void tb_soft_cmd_constant_buffer(void *list, uint32_t slot, void *buffer, uint64_t offset);
void tb_soft_cmd_vertex_buffer(void *list, uint32_t slot, void *buffer, uint64_t offset,
                               uint64_t size, uint32_t stride);
void tb_soft_cmd_index_buffer(void *list, void *buffer, uint64_t offset, uint64_t size,
                              tb_rhi_format format);
void tb_soft_cmd_draw(void *list, uint32_t vertices, uint32_t instances, uint32_t first_vertex,
                      uint32_t first_instance);
void tb_soft_cmd_draw_indexed(void *list, uint32_t indices, uint32_t instances,
                              uint32_t first_index, int32_t vertex_offset, uint32_t first_instance);
void tb_soft_cmd_dispatch(void *list, uint32_t x, uint32_t y, uint32_t z);
void tb_soft_cmd_copy_buffer(void *list, void *dest, uint64_t dest_offset, void *source,
                             uint64_t source_offset, uint64_t size);
void tb_soft_cmd_copy_buffer_to_texture(void *list, const tb_rhi_texture_copy_ref *copy);
void tb_soft_cmd_copy_texture_to_buffer(void *list, const tb_rhi_texture_copy_ref *copy);
void tb_soft_cmd_timestamp(void *list, void *dest, uint64_t dest_offset);
void tb_soft_cmd_begin_marker(void *list, const char *name);
void tb_soft_cmd_end_marker(void *list);

tb_rhi_result tb_soft_submit(void *state, void *const *lists, size_t count, uint64_t submission);
uint64_t tb_soft_completed(void *state);
tb_rhi_result tb_soft_wait(void *state, uint64_t submission);

/* A level of a layer of a texture, to write. */
soft_target tb_soft_target_of(const soft_texture *texture, uint32_t mip, uint32_t layer);

/* ---------------------------------------------------------------------------
 * Drawing.
 * ------------------------------------------------------------------------- */

/* Draw what the pass has kept, and empty it; clear its targets if none was before. */
void tb_soft_flush_pass(soft_device *device);
/* Shade, set up and bin a chunk's primitives (soft_draw.c). */
void tb_soft_run_chunk(soft_device *device, soft_chunk *chunk);
/* Draw what the chunks have in one tile (soft_raster.c). */
void tb_soft_run_tile(soft_device *device, uint32_t tile);
void tb_soft_release_chunks(soft_device *device);

/* A thread's scratch, with room for so many lanes in, lanes out and words. */
soft_scratch *tb_soft_borrow(soft_device *device, size_t in, size_t out, size_t words);
/* As that, and with what a tile is drawn with. */
soft_scratch *tb_soft_borrow_for_tile(soft_device *device, size_t in, size_t out);
void tb_soft_return(soft_device *device, soft_scratch *scratch);

/* ---------------------------------------------------------------------------
 * Texels written (soft_output.c).
 * ------------------------------------------------------------------------- */

/* A color as a format stores it, in the first words of each lane. */
tb_lanes4 tb_soft_encode(tb_rhi_format format, const tb_lanes4 *color);
/* Write a quad of colors at an even column and row, for the lanes of `mask`. */
void tb_soft_write_color(const soft_target *target, int32_t x, int32_t y, uint32_t mask,
                         const tb_lanes4 *color);
/* As that, blended with what is there, or for some channels alone. `light` is the
 * device's. */
void tb_soft_blend_color(const soft_target *target, const tb_rhi_blend *blend, const float *light,
                         int32_t x, int32_t y, uint32_t mask, const tb_lanes4 *color);
/* A quad's depths, and depths written over them for the lanes of a mask. */
tb_lanes tb_soft_read_depth(const soft_target *target, int32_t x, int32_t y);
void tb_soft_write_depth(const soft_target *target, int32_t x, int32_t y, uint32_t mask,
                         tb_lanes depth);
/* Fill a rectangle of a target with a color, or a depth. */
void tb_soft_fill(const soft_target *target, soft_bounds bounds, const float color[4]);

#endif
