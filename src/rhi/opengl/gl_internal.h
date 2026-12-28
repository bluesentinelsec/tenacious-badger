#ifndef TB_GL_INTERNAL_H
#define TB_GL_INTERNAL_H
#include "../rhi_backend.h"
#include "badger/array.h"
#include "badger/thread.h"
#include "gl_context.h"
#include "gl_types.h"

typedef struct gl_api
{
#define TB_GL_PROC(result, name, args) result(TB_GL_CALL *name) args;
#include "gl_functions.inc"
#undef TB_GL_PROC
} gl_api;

typedef struct gl_buffer gl_buffer;

/* What OpenGL's clock ticks at, a second: it counts nanoseconds. */
#define TB_GL_TICKS 1000000000u

/* A timestamp, in a query, for the buffer it was asked for. */
typedef struct gl_stamp
{
    GLuint query;
    gl_buffer *buffer;
    uint64_t offset;
    uint64_t submission;
} gl_stamp;

/* A submission, and what the GPU says of its end. */
typedef struct gl_pending
{
    GLsync fence;
    uint64_t submission;
} gl_pending;

typedef struct gl_texture gl_texture;

/* What a pass draws to. */
typedef struct gl_target_key
{
    const gl_texture *textures[TB_RHI_COLOR_TARGETS + 1]; /* the last is the depth */
    uint32_t mips[TB_RHI_COLOR_TARGETS];
    uint32_t layers[TB_RHI_COLOR_TARGETS];
} gl_target_key;

typedef struct gl_target
{
    gl_target_key key;
    GLuint framebuffer;
} gl_target;

typedef struct gl_view
{
    GLuint name;
    GLenum target;
} gl_view;
typedef struct gl_device
{
    tb_gl_context *context;
    gl_api api;
    tb_mutex lock;
    tb_gl_current previous;
    GLuint vao, push, empty_cube;
    uint32_t push_stride; /* bytes from one draw's push constants to the next's */
    uint8_t *pushes;      /* a submission's, as the buffer takes them */
    size_t push_capacity;
    uint32_t enabled; /* vertex attributes left on, a bit each */
    GLuint no_pixels; /* the fragment shader of a pipeline that has none */
    uint64_t completed;
    gl_pending *pending; /* submissions the GPU has not been seen to finish */
    size_t pending_count, pending_capacity;
    gl_buffer **uploads; /* upload memory the GPU reads */
    size_t upload_count, upload_capacity;
    gl_target *targets; /* framebuffers, kept while their textures live */
    size_t target_count, target_capacity;
    struct tb_log *log;
    bool lost;
    bool validation; /* ask for an error after each command */
    bool copies;     /* the driver copies between buffers; Apple's refuses */
    gl_view *views;
    GLuint *samplers;
    uint32_t view_count, sampler_count;
    float max_anisotropy;
    gl_stamp *stamps;
    size_t stamp_count, stamp_capacity;
    GLuint *idle_queries; /* of timestamps, to use again */
    size_t idle_query_count, idle_query_capacity;
} gl_device;
struct gl_buffer
{
    GLuint name, texture;
    uint32_t index;
    uint64_t size;
    tb_rhi_memory memory;
    uint8_t *cpu; /* its bytes, of upload memory and a constant buffer; else NULL */
    uint64_t dirty_begin, dirty_end; /* written since the last submission */
};
struct gl_texture
{
    gl_view view;
    uint32_t index;
    tb_rhi_texture_desc desc;
};
typedef struct gl_format
{
    GLint internal;
    GLenum channels, type;
    GLint count;
} gl_format;
typedef struct gl_sampler
{
    GLuint name;
    uint32_t index;
} gl_sampler;
typedef struct gl_shader
{
    GLuint name;
} gl_shader;
typedef struct gl_binding
{
    uint32_t heap, buffer, offset;
    GLint unit;
} gl_binding;
typedef struct gl_stage
{
    gl_binding bindings[32];
    uint32_t count;
} gl_stage;
typedef struct gl_pipeline
{
    GLuint name;
    GLint first_instance;
    uint32_t first_instance_set; /* what the program holds there */
    tb_rhi_graphics_pipeline_desc desc;
    tb_rhi_vertex_attribute attributes[TB_RHI_VERTEX_ATTRIBUTES];
    GLint locations[TB_RHI_VERTEX_ATTRIBUTES];
    gl_stage stages[2];
} gl_pipeline;

/* A list keeps each draw's bindings by value. Only a submission touches the
 * context, so that lists are recorded on any threads at once. */
typedef struct gl_range
{
    gl_buffer *buffer;
    uint64_t offset;
} gl_range;
typedef struct gl_push
{
    uint8_t bytes[TB_RHI_PUSH_CONSTANT_BYTES];
} gl_push;
typedef struct gl_draw_state
{
    gl_pipeline *pipeline;
    uint32_t push; /* the list's block of push constants, by its place */
    gl_range constants[TB_RHI_CONSTANT_BUFFER_SLOTS], vertices[TB_RHI_VERTEX_BUFFERS], indices;
    tb_rhi_format index_format;
} gl_draw_state;
typedef struct gl_draw
{
    gl_draw_state state;
    uint32_t count, instances, first, first_instance;
    int32_t base;
    bool indexed;
} gl_draw;
typedef struct gl_buffer_copy
{
    gl_range dest, source;
    uint64_t bytes;
} gl_buffer_copy;
typedef enum gl_operation
{
    GL_BEGIN_PASS,
    GL_END_PASS,
    GL_VIEWPORT_OP,
    GL_SCISSOR_OP,
    GL_DRAW_OP,
    GL_COPY_BUFFER_OP,
    GL_UPLOAD_OP,
    GL_READ_OP,
    GL_STAMP_OP
} gl_operation;
typedef struct gl_command
{
    gl_operation operation;
    union {
        tb_rhi_pass_ref pass;
        float viewport[6];
        tb_rhi_rect scissor;
        gl_draw draw;
        gl_buffer_copy copy;
        tb_rhi_texture_copy_ref image;
        gl_range stamp;
    } data;
} gl_command;
typedef struct gl_list
{
    tb_array *commands;
    tb_array *pushes; /* gl_push, one for each run of draws that share it */
    gl_push push;     /* what the next draw has */
    bool push_fresh;  /* it differs from the last of `pushes` */
    gl_draw_state state;
} gl_list;

void tb_gl_enter(gl_device *d);
void tb_gl_leave(gl_device *d);
gl_format tb_gl_format(tb_rhi_format format);
void tb_gl_attach_image(gl_device *d, GLenum target, GLenum attachment, const gl_texture *texture,
                        uint32_t mip, uint32_t layer);
tb_rhi_result tb_gl_buffer_create(void *state, const tb_rhi_buffer_desc *desc,
                                  tb_rhi_indices indices, void **object, tb_rhi_error *error);
void tb_gl_buffer_destroy(void *state, void *object);
void tb_gl_buffer_write(void *state, void *object, uint64_t offset, const void *data, size_t size);
void tb_gl_buffer_read(void *state, void *object, uint64_t offset, void *data, size_t size);
/* What follows, to the lists, is called inside the context.
 * Bring the GPU's copy of each upload buffer up to date with the CPU's. */
void tb_gl_flush_uploads(gl_device *d);
/* Whether the driver copies between buffers. */
bool tb_gl_can_copy(gl_device *d);
void tb_gl_copy_buffer(gl_device *d, const gl_buffer_copy *copy);
/* Delete the framebuffers a texture is part of: it is going. */
void tb_gl_forget_target(gl_device *d, const gl_texture *texture);
/* The bytes between push constants, of a driver's alignment of a range. */
uint32_t tb_gl_push_stride(uint32_t alignment);
/* Free what replaying keeps; its objects go with the context. */
void tb_gl_release_replay(gl_device *d);
void *tb_gl_list_begin(void *state);
void tb_gl_list_discard(void *state, void *object);
void tb_gl_cmd_begin_pass(void *l, const tb_rhi_pass_ref *pass);
void tb_gl_cmd_end_pass(void *l);
void tb_gl_cmd_viewport(void *l, float x, float y, float width, float height, float near_depth,
                        float far_depth);
void tb_gl_cmd_scissor(void *l, tb_rhi_rect rect);
void tb_gl_cmd_pipeline(void *l, void *p, bool compute);
void tb_gl_cmd_push_constants(void *l, const void *data, size_t size);
void tb_gl_cmd_constant_buffer(void *l, uint32_t slot, void *buffer, uint64_t offset);
void tb_gl_cmd_vertex_buffer(void *l, uint32_t slot, void *buffer, uint64_t offset, uint64_t size,
                             uint32_t stride);
void tb_gl_cmd_index_buffer(void *l, void *buffer, uint64_t offset, uint64_t size,
                            tb_rhi_format format);
void tb_gl_cmd_draw(void *l, uint32_t count, uint32_t instances, uint32_t first,
                    uint32_t first_instance);
void tb_gl_cmd_draw_indexed(void *l, uint32_t count, uint32_t instances, uint32_t first,
                            int32_t base, uint32_t first_instance);
void tb_gl_cmd_copy_buffer(void *l, void *dest, uint64_t dest_offset, void *source,
                           uint64_t source_offset, uint64_t size);
void tb_gl_cmd_copy_buffer_to_texture(void *l, const tb_rhi_texture_copy_ref *copy);
void tb_gl_cmd_copy_texture_to_buffer(void *l, const tb_rhi_texture_copy_ref *copy);
void tb_gl_cmd_barriers(void *l, const tb_rhi_barrier_ref *barriers, size_t count);
void tb_gl_cmd_timestamp(void *l, void *dest, uint64_t dest_offset);
/* The ticks a second of the GPU's clock; 0 where it cannot be read. This, and
 * what follows, are called inside the context. */
uint64_t tb_gl_clock(gl_device *d);
/* Have the GPU read its clock, for bytes of a buffer. */
void tb_gl_stamp(gl_device *d, gl_buffer *buffer, uint64_t offset, uint64_t submission);
/* Move a buffer's timestamps that are finished into it; or, when it is not to
 * be read, forget them all, finished or not. */
void tb_gl_resolve_stamps(gl_device *d, const gl_buffer *buffer, bool read);
void tb_gl_release_stamps(gl_device *d);
void tb_gl_cmd_begin_marker(void *l, const char *name);
void tb_gl_cmd_end_marker(void *l);
void tb_gl_cmd_dispatch(void *l, uint32_t x, uint32_t y, uint32_t z);
tb_rhi_result tb_gl_submit(void *state, void *const *lists, size_t count, uint64_t submission);
uint64_t tb_gl_completed(void *state);
tb_rhi_result tb_gl_wait(void *state, uint64_t submission);
extern const tb_rhi_backend_table tb_rhi_gl_backend;
#endif
