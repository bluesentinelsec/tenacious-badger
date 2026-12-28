#ifndef TB_GL_INTERNAL_H
#define TB_GL_INTERNAL_H
#include "../rhi_backend.h"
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
    GLuint no_pixels; /* the fragment shader of a pipeline that has none */
    uint64_t completed;
    tb_condition finished;
    struct tb_log *log;
    bool lost;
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
};
typedef struct gl_texture
{
    gl_view view;
    uint32_t index;
    tb_rhi_texture_desc desc;
} gl_texture;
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
    tb_rhi_graphics_pipeline_desc desc;
    tb_rhi_vertex_attribute attributes[TB_RHI_VERTEX_ATTRIBUTES];
    GLint locations[TB_RHI_VERTEX_ATTRIBUTES];
    gl_stage stages[2];
} gl_pipeline;

void tb_gl_enter(gl_device *d);
void tb_gl_leave(gl_device *d);
gl_format tb_gl_format(tb_rhi_format format);
void tb_gl_attach_image(gl_device *d, GLenum target, GLenum attachment, const gl_texture *texture,
                        uint32_t mip, uint32_t layer);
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
