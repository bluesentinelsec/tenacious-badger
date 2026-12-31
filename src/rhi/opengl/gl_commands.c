/* The OpenGL backend's command lists: commands recorded into memory on any
 * thread, which a submission replays (gl_replay.c). */
#include "badger/array.h"
#include "badger/assert.h"
#include "badger/memory.h"
#include "gl_internal.h"
#include <string.h>

void *tb_gl_list_begin(void *state)
{
    (void)state;
    gl_list *const l = TB_NEW(gl_list);
    l->commands = TB_ARRAY_CREATE(NULL, gl_command);
    l->pushes = TB_ARRAY_CREATE(NULL, gl_push);
    l->push_fresh = true;
    return l;
}
void tb_gl_list_discard(void *state, void *object)
{
    (void)state;
    gl_list *const l = (gl_list *)object;
    tb_array_destroy(l->commands);
    tb_array_destroy(l->pushes);
    tb_free(l);
}
static void record(gl_list *l, const gl_command *cmd)
{
    (void)tb_array_push(l->commands, cmd);
}
void tb_gl_cmd_begin_pass(void *l, const tb_rhi_pass_ref *pass)
{
    record((gl_list *)l,
           TB_TEMPORARY(gl_command, .operation = GL_BEGIN_PASS, .data = {.pass = *pass}));
}
void tb_gl_cmd_end_pass(void *l)
{
    record((gl_list *)l, TB_TEMPORARY(gl_command, .operation = GL_END_PASS));
}
void tb_gl_cmd_viewport(void *l, float x, float y, float width, float height, float near_depth,
                        float far_depth)
{
    record((gl_list *)l,
           TB_TEMPORARY(gl_command, .operation = GL_VIEWPORT_OP,
                        .data = {.viewport = {x, y, width, height, near_depth, far_depth}}));
}
void tb_gl_cmd_scissor(void *l, tb_rhi_rect rect)
{
    record((gl_list *)l,
           TB_TEMPORARY(gl_command, .operation = GL_SCISSOR_OP, .data = {.scissor = rect}));
}
void tb_gl_cmd_pipeline(void *l, void *p, bool compute)
{
    TB_ASSERT(!compute);
    ((gl_list *)l)->state.pipeline = (gl_pipeline *)p;
}
void tb_gl_cmd_push_constants(void *l, const void *data, size_t size)
{
    gl_list *const list = (gl_list *)l;
    if (memcmp(list->push.bytes, data, size) != 0)
    {
        memcpy(list->push.bytes, data, size);
        list->push_fresh = true;
    }
}
void tb_gl_cmd_constant_buffer(void *l, uint32_t slot, void *buffer, uint64_t offset)
{
    ((gl_list *)l)->state.constants[slot] = TB_LITERAL(gl_range){(gl_buffer *)buffer, offset};
}
void tb_gl_cmd_vertex_buffer(void *l, uint32_t slot, void *buffer, uint64_t offset, uint64_t size,
                             uint32_t stride)
{
    (void)size;
    (void)stride;
    ((gl_list *)l)->state.vertices[slot] = TB_LITERAL(gl_range){(gl_buffer *)buffer, offset};
}
void tb_gl_cmd_index_buffer(void *l, void *buffer, uint64_t offset, uint64_t size,
                            tb_rhi_format format)
{
    (void)size;
    ((gl_list *)l)->state.indices = TB_LITERAL(gl_range){(gl_buffer *)buffer, offset};
    ((gl_list *)l)->state.index_format = format;
}
/* The bindings of a draw recorded now. */
static gl_draw_state bindings(gl_list *l)
{
    if (l->push_fresh)
    {
        l->state.push = (uint32_t)tb_array_length(l->pushes);
        (void)tb_array_push(l->pushes, &l->push);
        l->push_fresh = false;
    }
    return l->state;
}
void tb_gl_cmd_draw(void *l, uint32_t count, uint32_t instances, uint32_t first,
                    uint32_t first_instance)
{
    record((gl_list *)l, TB_TEMPORARY(gl_command, .operation = GL_DRAW_OP,
                                      .data = {.draw = {.state = bindings((gl_list *)l),
                                                        .count = count,
                                                        .instances = instances,
                                                        .first = first,
                                                        .first_instance = first_instance}}));
}
void tb_gl_cmd_draw_indexed(void *l, uint32_t count, uint32_t instances, uint32_t first,
                            int32_t base, uint32_t first_instance)
{
    record((gl_list *)l, TB_TEMPORARY(gl_command, .operation = GL_DRAW_OP,
                                      .data = {.draw = {.state = bindings((gl_list *)l),
                                                        .count = count,
                                                        .instances = instances,
                                                        .first = first,
                                                        .first_instance = first_instance,
                                                        .base = base,
                                                        .indexed = true}}));
}
void tb_gl_cmd_copy_buffer(void *l, void *dest, uint64_t dest_offset, void *source,
                           uint64_t source_offset, uint64_t size)
{
    record((gl_list *)l, TB_TEMPORARY(gl_command, .operation = GL_COPY_BUFFER_OP,
                                      .data = {.copy = {{(gl_buffer *)dest, dest_offset},
                                                        {(gl_buffer *)source, source_offset},
                                                        size}}));
}
void tb_gl_cmd_copy_buffer_to_texture(void *l, const tb_rhi_texture_copy_ref *copy)
{
    record((gl_list *)l,
           TB_TEMPORARY(gl_command, .operation = GL_UPLOAD_OP, .data = {.image = *copy}));
}
void tb_gl_cmd_copy_texture_to_buffer(void *l, const tb_rhi_texture_copy_ref *copy)
{
    record((gl_list *)l,
           TB_TEMPORARY(gl_command, .operation = GL_READ_OP, .data = {.image = *copy}));
}
void tb_gl_cmd_barriers(void *l, const tb_rhi_barrier_ref *barriers, size_t count)
{
    /* Raster writes, blits and texture uploads are ordered on the one GL context. */
    (void)l;
    (void)barriers;
    (void)count;
}
void tb_gl_cmd_begin_marker(void *l, const char *name)
{
    (void)l;
    (void)name;
}
void tb_gl_cmd_end_marker(void *l)
{
    (void)l;
}
void tb_gl_cmd_dispatch(void *l, uint32_t x, uint32_t y, uint32_t z)
{
    (void)l;
    (void)x;
    (void)y;
    (void)z;
    TB_ASSERT_MSG(false, "a compute pipeline is unavailable on OpenGL 4.1");
}

void tb_gl_cmd_timestamp(void *l, void *dest, uint64_t dest_offset)
{
    record((gl_list *)l, TB_TEMPORARY(gl_command, .operation = GL_STAMP_OP,
                                      .data = {.stamp = {(gl_buffer *)dest, dest_offset}}));
}
