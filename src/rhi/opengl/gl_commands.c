#include "badger/array.h"
#include "badger/assert.h"
#include "badger/log.h"
#include "badger/memory.h"
#include "gl_internal.h"
#include <string.h>

/* A list retains draw bindings by value. Only submission touches the
 * context, so independent lists can be recorded on different threads. */
typedef struct gl_range
{
    gl_buffer *buffer;
    uint64_t offset;
} gl_range;
typedef struct gl_draw_state
{
    gl_pipeline *pipeline;
    unsigned char push[TB_RHI_PUSH_CONSTANT_BYTES];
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
        struct
        {
            gl_range dest, source;
            uint64_t bytes;
        } copy;
        tb_rhi_texture_copy_ref image;
        gl_range stamp;
    } data;
} gl_command;
typedef struct gl_list
{
    tb_array *commands;
    gl_draw_state state;
} gl_list;
void *tb_gl_list_begin(void *state)
{
    (void)state;
    gl_list *const l = TB_NEW(gl_list);
    l->commands = TB_ARRAY_CREATE(NULL, gl_command);
    return l;
}
void tb_gl_list_discard(void *state, void *object)
{
    (void)state;
    gl_list *const l = object;
    tb_array_destroy(l->commands);
    tb_free(l);
}
static void record(gl_list *l, const gl_command *cmd)
{
    (void)tb_array_push(l->commands, cmd);
}
void tb_gl_cmd_begin_pass(void *l, const tb_rhi_pass_ref *pass)
{
    record(l, &(gl_command){.operation = GL_BEGIN_PASS, .data.pass = *pass});
}
void tb_gl_cmd_end_pass(void *l)
{
    record(l, &(gl_command){.operation = GL_END_PASS});
}
void tb_gl_cmd_viewport(void *l, float x, float y, float width, float height, float near_depth,
                        float far_depth)
{
    record(l, &(gl_command){.operation = GL_VIEWPORT_OP,
                            .data.viewport = {x, y, width, height, near_depth, far_depth}});
}
void tb_gl_cmd_scissor(void *l, tb_rhi_rect rect)
{
    record(l, &(gl_command){.operation = GL_SCISSOR_OP, .data.scissor = rect});
}
void tb_gl_cmd_pipeline(void *l, void *p, bool compute)
{
    TB_ASSERT(!compute);
    ((gl_list *)l)->state.pipeline = p;
}
void tb_gl_cmd_push_constants(void *l, const void *data, size_t size)
{
    memcpy(((gl_list *)l)->state.push, data, size);
}
void tb_gl_cmd_constant_buffer(void *l, uint32_t slot, void *buffer, uint64_t offset)
{
    ((gl_list *)l)->state.constants[slot] = (gl_range){buffer, offset};
}
void tb_gl_cmd_vertex_buffer(void *l, uint32_t slot, void *buffer, uint64_t offset, uint64_t size,
                             uint32_t stride)
{
    (void)size;
    (void)stride;
    ((gl_list *)l)->state.vertices[slot] = (gl_range){buffer, offset};
}
void tb_gl_cmd_index_buffer(void *l, void *buffer, uint64_t offset, uint64_t size,
                            tb_rhi_format format)
{
    (void)size;
    ((gl_list *)l)->state.indices = (gl_range){buffer, offset};
    ((gl_list *)l)->state.index_format = format;
}
void tb_gl_cmd_draw(void *l, uint32_t count, uint32_t instances, uint32_t first,
                    uint32_t first_instance)
{
    record(l, &(gl_command){.operation = GL_DRAW_OP,
                            .data.draw = {.state = ((gl_list *)l)->state,
                                          .count = count,
                                          .instances = instances,
                                          .first = first,
                                          .first_instance = first_instance}});
}
void tb_gl_cmd_draw_indexed(void *l, uint32_t count, uint32_t instances, uint32_t first,
                            int32_t base, uint32_t first_instance)
{
    record(l, &(gl_command){.operation = GL_DRAW_OP,
                            .data.draw = {.state = ((gl_list *)l)->state,
                                          .count = count,
                                          .instances = instances,
                                          .first = first,
                                          .base = base,
                                          .first_instance = first_instance,
                                          .indexed = true}});
}
void tb_gl_cmd_copy_buffer(void *l, void *dest, uint64_t dest_offset, void *source,
                           uint64_t source_offset, uint64_t size)
{
    record(l, &(gl_command){.operation = GL_COPY_BUFFER_OP,
                            .data.copy = {{dest, dest_offset}, {source, source_offset}, size}});
}
void tb_gl_cmd_copy_buffer_to_texture(void *l, const tb_rhi_texture_copy_ref *copy)
{
    record(l, &(gl_command){.operation = GL_UPLOAD_OP, .data.image = *copy});
}
void tb_gl_cmd_copy_texture_to_buffer(void *l, const tb_rhi_texture_copy_ref *copy)
{
    record(l, &(gl_command){.operation = GL_READ_OP, .data.image = *copy});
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

static void begin_pass(gl_device *d, const tb_rhi_pass_ref *pass, GLuint *framebuffer)
{
    gl_api *const g = &d->api;
    g->GenFramebuffers(1, framebuffer);
    g->BindFramebuffer(GL_FRAMEBUFFER, *framebuffer);
    GLenum targets[TB_RHI_COLOR_TARGETS] = {0};
    for (uint32_t i = 0; i < pass->color_count; i++)
    {
        targets[i] = GL_COLOR_ATTACHMENT0 + i;
        tb_gl_attach_image(d, GL_FRAMEBUFFER, targets[i], pass->color_textures[i].object,
                           pass->colors[i].mip, pass->colors[i].layer);
        g->ColorMaski(i, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    }
    g->DrawBuffers((GLsizei)pass->color_count, targets);
    g->ReadBuffer(pass->color_count ? GL_COLOR_ATTACHMENT0 : GL_NONE);
    const gl_texture *const depth = pass->depth_texture.object;
    if (depth)
    {
        tb_gl_attach_image(d, GL_FRAMEBUFFER,
                           depth->desc.format == TB_RHI_FORMAT_D24_UNORM_S8_UINT
                               ? GL_DEPTH_STENCIL_ATTACHMENT
                               : GL_DEPTH_ATTACHMENT,
                           depth, 0, 0);
    }
    g->Viewport(0, 0, (GLsizei)pass->width, (GLsizei)pass->height);
    g->DepthRange(0, 1);
    g->Enable(GL_SCISSOR_TEST);
    g->Scissor(0, 0, (GLsizei)pass->width, (GLsizei)pass->height);
    for (uint32_t i = 0; i < pass->color_count; i++)
    {
        if (pass->colors[i].load == TB_RHI_LOAD_CLEAR)
        {
            g->ClearBufferfv(GL_COLOR, (GLint)i, pass->colors[i].clear);
        }
    }
    if (depth && pass->depth.load == TB_RHI_LOAD_CLEAR)
    {
        g->DepthMask(GL_TRUE);
        if (depth->desc.format == TB_RHI_FORMAT_D24_UNORM_S8_UINT)
        {
            g->ClearBufferfi(GL_DEPTH_STENCIL, 0, pass->depth.clear, pass->depth.stencil_clear);
        }
        else
        {
            g->ClearBufferfv(GL_DEPTH, 0, &pass->depth.clear);
        }
    }
}
static uint32_t draw_index(gl_device *d, const gl_draw_state *s, const gl_binding *binding)
{
    uint32_t index = TB_RHI_NO_INDEX;
    if (!binding->buffer)
    {
        if (binding->offset <= sizeof(s->push) - sizeof(index))
        {
            memcpy(&index, s->push + binding->offset, sizeof(index));
        }
    }
    else
    {
        const gl_range range = s->constants[binding->buffer - 1];
        if (range.buffer && range.offset <= range.buffer->size &&
            (uint64_t)binding->offset + sizeof(index) <= range.buffer->size - range.offset)
        {
            d->api.BindBuffer(GL_COPY_READ_BUFFER, range.buffer->name);
            d->api.GetBufferSubData(GL_COPY_READ_BUFFER, (GLintptr)(range.offset + binding->offset),
                                    sizeof(index), &index);
        }
    }
    return index;
}
static void resources(gl_device *d, const gl_draw_state *s)
{
    gl_api *const g = &d->api;
    g->BindBuffer(GL_UNIFORM_BUFFER, d->push);
    g->BufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(s->push), s->push);
    g->BindBufferBase(GL_UNIFORM_BUFFER, 0, d->push);
    for (unsigned i = 0; i < TB_RHI_CONSTANT_BUFFER_SLOTS; i++)
    {
        const gl_range r = s->constants[i];
        if (r.buffer)
        {
            g->BindBufferRange(GL_UNIFORM_BUFFER, i + 1, r.buffer->name, (GLintptr)r.offset,
                               (GLsizeiptr)(r.buffer->size - r.offset));
        }
    }
    for (unsigned k = 0; k < 2; k++)
    {
        const gl_stage *const stage = &s->pipeline->stages[k];
        GLuint sampler = 0;
        for (uint32_t j = 0; j < stage->count; j++)
        {
            if (stage->bindings[j].heap == 6)
            {
                const uint32_t index = draw_index(d, s, &stage->bindings[j]);
                sampler = index < d->sampler_count ? d->samplers[index] : 0;
            }
        }
        for (uint32_t j = 0; j < stage->count; j++)
        {
            const gl_binding *const b = &stage->bindings[j];
            if (b->unit < 0)
            {
                continue;
            }
            const uint32_t index = draw_index(d, s, b);
            const GLenum target = b->heap == 0   ? GL_TEXTURE_BUFFER
                                  : b->heap == 3 ? GL_TEXTURE_CUBE_MAP
                                                 : GL_TEXTURE_2D;
            const gl_view view = index < d->view_count ? d->views[index] : (gl_view){0};
            g->ActiveTexture(GL_TEXTURE0 + (GLenum)b->unit);
            g->BindTexture(target, view.target == target
                                       ? view.name
                                       : (target == GL_TEXTURE_CUBE_MAP ? d->empty_cube : 0));
            g->BindSampler((GLuint)b->unit, b->heap == 0 ? 0 : sampler);
        }
    }
}
static void pipeline_state(gl_device *d, const gl_draw *draw)
{
    gl_api *const g = &d->api;
    const gl_pipeline *const p = draw->state.pipeline;
    const tb_rhi_graphics_pipeline_desc *const desc = &p->desc;
    g->UseProgram(p->name);
    if (p->first_instance >= 0)
    {
        g->Uniform1ui(p->first_instance, draw->first_instance);
    }
    if (desc->depth_test)
    {
        g->Enable(GL_DEPTH_TEST);
    }
    else
    {
        g->Disable(GL_DEPTH_TEST);
    }
    g->DepthFunc(GL_NEVER + (GLenum)desc->depth_compare);
    g->DepthMask(desc->depth_write);
    if (desc->cull == TB_RHI_CULL_NONE)
    {
        g->Disable(GL_CULL_FACE);
    }
    else
    {
        g->Enable(GL_CULL_FACE);
        g->CullFace(desc->cull == TB_RHI_CULL_BACK ? GL_BACK : GL_FRONT);
    }
    g->FrontFace(desc->clockwise_front ? GL_CCW : GL_CW);
    g->PolygonMode(GL_FRONT_AND_BACK, desc->wireframe ? GL_LINE : GL_FILL);
    if (desc->depth_bias != 0.0f || desc->depth_bias_slope != 0.0f)
    {
        g->Enable(GL_POLYGON_OFFSET_FILL);
        g->PolygonOffset(desc->depth_bias_slope, desc->depth_bias);
    }
    else
    {
        g->Disable(GL_POLYGON_OFFSET_FILL);
    }
    static const GLenum ops[] = {GL_FUNC_ADD, GL_FUNC_SUBTRACT, GL_FUNC_REVERSE_SUBTRACT, GL_MIN,
                                 GL_MAX};
    static const GLenum factors[] = {GL_ZERO,      GL_ONE,
                                     GL_SRC_COLOR, GL_ONE_MINUS_SRC_COLOR,
                                     GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA,
                                     GL_DST_COLOR, GL_ONE_MINUS_DST_COLOR,
                                     GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA};
    for (uint32_t i = 0; i < desc->color_count; i++)
    {
        const tb_rhi_blend *const b = &desc->blend[i];
        if (b->enabled)
        {
            g->Enablei(GL_BLEND, i);
            g->BlendFuncSeparatei(i, factors[b->color_source], factors[b->color_dest],
                                  factors[b->alpha_source], factors[b->alpha_dest]);
            g->BlendEquationSeparatei(i, ops[b->color_op], ops[b->alpha_op]);
        }
        else
        {
            g->Disablei(GL_BLEND, i);
        }
        g->ColorMaski(i, !(b->write_mask_off & 1), !(b->write_mask_off & 2),
                      !(b->write_mask_off & 4), !(b->write_mask_off & 8));
    }
}
static void draw_geometry(gl_device *d, const gl_draw *draw)
{
    const gl_pipeline *const p = draw->state.pipeline;
    gl_api *const g = &d->api;
    pipeline_state(d, draw);
    resources(d, &draw->state);
    for (uint32_t i = 0; i < p->desc.attribute_count; i++)
    {
        if (p->locations[i] < 0)
        {
            continue;
        }
        const GLuint location = (GLuint)p->locations[i];
        const tb_rhi_vertex_attribute *const a = &p->attributes[i];
        const gl_range r = draw->state.vertices[a->buffer];
        const tb_rhi_vertex_buffer_layout layout = p->desc.buffers[a->buffer];
        const gl_format fmt = tb_gl_format(a->format);
        const uintptr_t offset =
            (uintptr_t)r.offset + a->offset +
            (layout.step == TB_RHI_STEP_INSTANCE ? (uintptr_t)draw->first_instance * layout.stride
                                                 : 0);
        g->BindBuffer(GL_ARRAY_BUFFER, r.buffer->name);
        g->EnableVertexAttribArray(location);
        if (fmt.channels == GL_RED_INTEGER)
        {
            g->VertexAttribIPointer(location, fmt.count, fmt.type, (GLsizei)layout.stride,
                                    (const void *)offset);
        }
        else
        {
            g->VertexAttribPointer(location, fmt.count, fmt.type, fmt.type == GL_UNSIGNED_BYTE,
                                   (GLsizei)layout.stride, (const void *)offset);
        }
        g->VertexAttribDivisor(location, layout.step == TB_RHI_STEP_INSTANCE ? 1u : 0u);
    }
    const GLenum modes[] = {GL_TRIANGLES, GL_TRIANGLE_STRIP, GL_LINES, GL_LINE_STRIP, GL_POINTS};
    const GLenum mode = modes[p->desc.topology];
    if (draw->indexed)
    {
        const bool wide = draw->state.index_format == TB_RHI_FORMAT_R32_UINT;
        g->BindBuffer(GL_ELEMENT_ARRAY_BUFFER, draw->state.indices.buffer->name);
        const uintptr_t offset =
            (uintptr_t)draw->state.indices.offset + (uintptr_t)draw->first * (wide ? 4u : 2u);
        g->DrawElementsInstancedBaseVertex(
            mode, (GLsizei)draw->count, wide ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT,
            (const void *)offset, (GLsizei)draw->instances, draw->base);
    }
    else
    {
        g->DrawArraysInstanced(mode, (GLint)draw->first, (GLsizei)draw->count,
                               (GLsizei)draw->instances);
    }
    for (uint32_t i = 0; i < p->desc.attribute_count; i++)
    {
        if (p->locations[i] >= 0)
        {
            g->DisableVertexAttribArray((GLuint)p->locations[i]);
        }
    }
}
/* Map once per transfer, including narrow glyph and mip rows. The RHI row
 * pitch may exceed the packed row; leave the padding of a readback alone. */
static bool transfer_rows(gl_device *d, const gl_buffer *buffer,
                          const tb_rhi_texture_copy_ref *copy, uint8_t *pixels, size_t row,
                          bool upload)
{
    gl_api *const gl = &d->api;
    const GLenum target = upload ? GL_COPY_READ_BUFFER : GL_COPY_WRITE_BUFFER;
    const uint32_t height = copy->region.height;
    const size_t span = (size_t)(height - 1) * copy->row_pitch + row;
    gl->BindBuffer(target, buffer->name);
    uint8_t *const mapped = gl->MapBufferRange(target, (GLintptr)copy->offset, (GLsizeiptr)span,
                                               upload ? GL_MAP_READ_BIT : GL_MAP_WRITE_BIT);
    if (!mapped)
    {
        return false;
    }
    for (uint32_t y = 0; y < height; y++)
    {
        uint8_t *const packed = pixels + y * row;
        uint8_t *const padded = mapped + (size_t)y * copy->row_pitch;
        if (upload)
        {
            memcpy(packed, padded, row);
        }
        else
        {
            memcpy(padded, packed, row);
        }
    }
    return gl->UnmapBuffer(target) != GL_FALSE;
}

static void copy_image(gl_device *d, const tb_rhi_texture_copy_ref *copy, bool upload)
{
    gl_api *const g = &d->api;
    const gl_texture *const t = copy->texture.object;
    const gl_buffer *const b = copy->buffer;
    const gl_format fmt = tb_gl_format(t->desc.format);
    const tb_rhi_rect r = copy->region;
    const size_t row = (size_t)r.width * tb_rhi_format_size(t->desc.format);
    /* Transfer tightly packed client rows. Apple's 4.1 driver can ignore
     * row length for pixel buffers when the region is smaller than its pitch. */
    uint8_t *const pixels = tb_calloc(r.height, row);
    if (upload)
    {
        if (!transfer_rows(d, b, copy, pixels, row, true))
        {
            d->lost = true;
            tb_free(pixels);
            return;
        }
        g->BindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        g->BindTexture(t->view.target, t->view.name);
        g->PixelStorei(GL_UNPACK_ALIGNMENT, 1);
        g->PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        if (t->view.target == GL_TEXTURE_2D_ARRAY)
        {
            g->TexSubImage3D(t->view.target, (GLint)copy->mip, r.x, r.y, (GLint)copy->layer,
                             (GLsizei)r.width, (GLsizei)r.height, 1, fmt.channels, fmt.type,
                             pixels);
        }
        else
        {
            g->TexSubImage2D(t->view.target == GL_TEXTURE_CUBE_MAP
                                 ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + copy->layer
                                 : GL_TEXTURE_2D,
                             (GLint)copy->mip, r.x, r.y, (GLsizei)r.width, (GLsizei)r.height,
                             fmt.channels, fmt.type, pixels);
        }
    }
    else
    {
        GLuint framebuffer = 0;
        g->GenFramebuffers(1, &framebuffer);
        g->BindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
        const bool depth = tb_rhi_format_is_depth(t->desc.format);
        const GLenum attachment = t->desc.format == TB_RHI_FORMAT_D24_UNORM_S8_UINT
                                      ? GL_DEPTH_STENCIL_ATTACHMENT
                                  : depth ? GL_DEPTH_ATTACHMENT
                                          : GL_COLOR_ATTACHMENT0;
        tb_gl_attach_image(d, GL_READ_FRAMEBUFFER, attachment, t, copy->mip, copy->layer);
        g->ReadBuffer(depth ? GL_NONE : GL_COLOR_ATTACHMENT0);
        g->BindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        g->PixelStorei(GL_PACK_ALIGNMENT, 1);
        g->PixelStorei(GL_PACK_ROW_LENGTH, 0);
        g->ReadPixels(r.x, r.y, (GLsizei)r.width, (GLsizei)r.height, fmt.channels, fmt.type,
                      pixels);
        g->DeleteFramebuffers(1, &framebuffer);
        if (!transfer_rows(d, b, copy, pixels, row, false))
        {
            d->lost = true;
        }
    }
    tb_free(pixels);
}
void tb_gl_cmd_timestamp(void *l, void *dest, uint64_t dest_offset)
{
    record(l, &(gl_command){.operation = GL_STAMP_OP, .data.stamp = {dest, dest_offset}});
}
static void execute(gl_device *d, const gl_command *cmd, GLuint *framebuffer, uint64_t submission)
{
    gl_api *const g = &d->api;
    switch (cmd->operation)
    {
    case GL_BEGIN_PASS:
        begin_pass(d, &cmd->data.pass, framebuffer);
        break;
    case GL_END_PASS:
        g->DeleteFramebuffers(1, framebuffer);
        *framebuffer = 0;
        break;
    case GL_VIEWPORT_OP: {
        const float *const v = cmd->data.viewport;
        g->Viewport((GLint)v[0], (GLint)v[1], (GLsizei)v[2], (GLsizei)v[3]);
        g->DepthRange((double)v[4], (double)v[5]);
        break;
    }
    case GL_SCISSOR_OP: {
        const tb_rhi_rect r = cmd->data.scissor;
        g->Scissor(r.x, r.y, (GLsizei)r.width, (GLsizei)r.height);
        break;
    }
    case GL_DRAW_OP:
        draw_geometry(d, &cmd->data.draw);
        break;
    case GL_COPY_BUFFER_OP:
        g->BindBuffer(GL_COPY_READ_BUFFER, cmd->data.copy.source.buffer->name);
        g->BindBuffer(GL_COPY_WRITE_BUFFER, cmd->data.copy.dest.buffer->name);
        /* The Apple Silicon driver reports glCopyBufferSubData as unsupported.
         * Copy in bounded chunks between the two GL buffers. */
        {
            uint8_t scratch[8192] = {0};
            for (uint64_t at = 0; at < cmd->data.copy.bytes;)
            {
                const uint64_t left = cmd->data.copy.bytes - at;
                const GLsizeiptr bytes =
                    (GLsizeiptr)(left < sizeof(scratch) ? left : sizeof(scratch));
                g->GetBufferSubData(GL_COPY_READ_BUFFER,
                                    (GLintptr)(cmd->data.copy.source.offset + at), bytes, scratch);
                g->BufferSubData(GL_COPY_WRITE_BUFFER, (GLintptr)(cmd->data.copy.dest.offset + at),
                                 bytes, scratch);
                at += (uint64_t)bytes;
            }
        }
        break;
    case GL_UPLOAD_OP:
    case GL_READ_OP:
        copy_image(d, &cmd->data.image, cmd->operation == GL_UPLOAD_OP);
        break;
    case GL_STAMP_OP:
        tb_gl_stamp(d, cmd->data.stamp.buffer, cmd->data.stamp.offset, submission);
        break;
    }
}
tb_rhi_result tb_gl_submit(void *state, void *const *lists, size_t count, uint64_t submission)
{
    gl_device *const d = state;
    tb_gl_enter(d);
    for (size_t i = 0; i < count; i++)
    {
        gl_list *const list = lists[i];
        GLuint framebuffer = 0;
        for (size_t j = 0; j < tb_array_length(list->commands); j++)
        {
            const gl_command *const cmd = TB_ARRAY_AT(list->commands, gl_command, j);
            execute(d, cmd, &framebuffer, submission);
            GLenum status = d->api.GetError();
            if (status != GL_NO_ERROR)
            {
                if (d->log)
                {
                    (void)tb_log_error(d->log, "OpenGL command %u returned 0x%x",
                                       (unsigned)cmd->operation, status);
                }
                d->lost = true;
            }
        }
        tb_gl_list_discard(d, list);
    }
    d->api.Finish();
    d->completed = submission;
    tb_condition_wake_all(&d->finished);
    const tb_rhi_result result = d->lost ? TB_RHI_DEVICE_LOST : TB_RHI_OK;
    tb_gl_leave(d);
    return result;
}
uint64_t tb_gl_completed(void *state)
{
    gl_device *const d = state;
    tb_mutex_lock(&d->lock);
    const uint64_t value = d->completed;
    tb_mutex_unlock(&d->lock);
    return value;
}
tb_rhi_result tb_gl_wait(void *state, uint64_t submission)
{
    gl_device *const d = state;
    tb_mutex_lock(&d->lock);
    while (d->completed < submission && !d->lost)
    {
        tb_condition_wait(&d->finished, &d->lock);
    }
    const tb_rhi_result result = d->lost ? TB_RHI_DEVICE_LOST : TB_RHI_OK;
    tb_mutex_unlock(&d->lock);
    return result;
}
