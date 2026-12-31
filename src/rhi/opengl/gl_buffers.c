/* The OpenGL backend's buffers. Upload memory, and a constant buffer, whose
 * bytes name what a draw binds, have a copy in the CPU's memory: a write goes
 * there, without a context, and a submission brings the GPU's up to date
 * before it runs. */
#include "badger/memory.h"
#include "gl_internal.h"
#include <string.h>

/* Keep, or stop keeping, an upload buffer the GPU reads among those a
 * submission brings up to date. */
static void track(gl_device *d, gl_buffer *b, bool kept)
{
    if (kept)
    {
        if (d->upload_count == d->upload_capacity)
        {
            d->upload_capacity = d->upload_capacity == 0 ? 64 : d->upload_capacity * 2;
            d->uploads =
                (gl_buffer **)tb_realloc_array(d->uploads, d->upload_capacity, sizeof(*d->uploads));
        }
        d->uploads[d->upload_count] = b;
        d->upload_count++;
        return;
    }
    for (size_t i = 0; i < d->upload_count; i++)
    {
        if (d->uploads[i] == b)
        {
            d->upload_count--;
            d->uploads[i] = d->uploads[d->upload_count];
            return;
        }
    }
}

tb_rhi_result tb_gl_buffer_create(void *state, const tb_rhi_buffer_desc *desc,
                                  tb_rhi_indices indices, void **object, tb_rhi_error *error)
{
    gl_device *const d = (gl_device *)state;
    if (desc->size > PTRDIFF_MAX)
    {
        return tb_rhi_fail(error, TB_RHI_OUT_OF_MEMORY,
                           "OpenGL buffer exceeds the host address range");
    }
    gl_buffer *const b = TB_NEW(gl_buffer);
    b->size = desc->size;
    b->memory = desc->memory;
    b->index = indices.read;
    tb_gl_enter(d);
    gl_api *const g = &d->api;
    g->GenBuffers(1, &b->name);
    g->BindBuffer(GL_COPY_WRITE_BUFFER, b->name);
    g->BufferData(GL_COPY_WRITE_BUFFER, (GLsizeiptr)desc->size, NULL,
                  desc->memory == TB_RHI_MEMORY_READBACK ? GL_STREAM_READ : GL_DYNAMIC_DRAW);
    if (indices.read != TB_RHI_NO_INDEX)
    {
        g->GenTextures(1, &b->texture);
        g->BindTexture(GL_TEXTURE_BUFFER, b->texture);
        g->TexBuffer(GL_TEXTURE_BUFFER, GL_R32UI, b->name);
    }
    const GLenum status = g->GetError();
    if (status != GL_NO_ERROR)
    {
        g->DeleteTextures(1, &b->texture);
        g->DeleteBuffers(1, &b->name);
        tb_gl_leave(d);
        tb_free(b);
        return tb_rhi_fail(error, TB_RHI_OUT_OF_MEMORY, "OpenGL buffer allocation failed (0x%x)",
                           status);
    }
    if (b->index != TB_RHI_NO_INDEX)
    {
        d->views[b->index] = TB_LITERAL(gl_view){b->texture, GL_TEXTURE_BUFFER};
    }
    if (desc->memory == TB_RHI_MEMORY_UPLOAD || (desc->usage & TB_RHI_BUFFER_CONSTANT) != 0)
    {
        b->cpu = (uint8_t *)tb_calloc((size_t)desc->size, 1);
    }
    /* What is only copied from is copied from the CPU's memory. */
    if (desc->memory == TB_RHI_MEMORY_UPLOAD && desc->usage != 0)
    {
        track(d, b, true);
    }
    tb_gl_leave(d);
    *object = b;
    return TB_RHI_OK;
}

void tb_gl_buffer_destroy(void *state, void *object)
{
    gl_device *const d = (gl_device *)state;
    gl_buffer *const b = (gl_buffer *)object;
    tb_gl_enter(d);
    if (b->index != TB_RHI_NO_INDEX)
    {
        d->views[b->index] = TB_LITERAL(gl_view){0};
    }
    track(d, b, false);
    tb_gl_resolve_stamps(d, b, false);
    d->api.DeleteTextures(1, &b->texture);
    d->api.DeleteBuffers(1, &b->name);
    tb_gl_leave(d);
    tb_free(b->cpu);
    tb_free(b);
}

void tb_gl_buffer_write(void *state, void *object, uint64_t offset, const void *data, size_t size)
{
    gl_device *const d = (gl_device *)state;
    gl_buffer *const b = (gl_buffer *)object;
    if (size == 0)
    {
        return;
    }
    tb_mutex_lock(&d->lock);
    memcpy(b->cpu + offset, data, size);
    if (b->dirty_end == b->dirty_begin)
    {
        b->dirty_begin = offset;
        b->dirty_end = offset + size;
    }
    b->dirty_begin = offset < b->dirty_begin ? offset : b->dirty_begin;
    b->dirty_end = offset + size > b->dirty_end ? offset + size : b->dirty_end;
    tb_mutex_unlock(&d->lock);
}

void tb_gl_buffer_read(void *state, void *object, uint64_t offset, void *data, size_t size)
{
    gl_device *const d = (gl_device *)state;
    const gl_buffer *const b = (const gl_buffer *)object;
    tb_gl_enter(d);
    tb_gl_resolve_stamps(d, b, true);
    d->api.BindBuffer(GL_COPY_READ_BUFFER, b->name);
    d->api.GetBufferSubData(GL_COPY_READ_BUFFER, (GLintptr)offset, (GLsizeiptr)size, data);
    tb_gl_leave(d);
}

void tb_gl_flush_uploads(gl_device *d)
{
    gl_api *const g = &d->api;
    for (size_t i = 0; i < d->upload_count; i++)
    {
        gl_buffer *const b = d->uploads[i];
        if (b->dirty_end > b->dirty_begin)
        {
            g->BindBuffer(GL_COPY_WRITE_BUFFER, b->name);
            g->BufferSubData(GL_COPY_WRITE_BUFFER, (GLintptr)b->dirty_begin,
                             (GLsizeiptr)(b->dirty_end - b->dirty_begin), b->cpu + b->dirty_begin);
        }
        b->dirty_begin = 0;
        b->dirty_end = 0;
    }
}

bool tb_gl_can_copy(gl_device *d)
{
    gl_api *const g = &d->api;
    GLuint names[2] = {0};
    g->GenBuffers(2, names);
    g->BindBuffer(GL_COPY_READ_BUFFER, names[0]);
    g->BufferData(GL_COPY_READ_BUFFER, 4, NULL, GL_STREAM_DRAW);
    g->BindBuffer(GL_COPY_WRITE_BUFFER, names[1]);
    g->BufferData(GL_COPY_WRITE_BUFFER, 4, NULL, GL_STREAM_DRAW);
    g->CopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, 4);
    const bool copied = g->GetError() == GL_NO_ERROR;
    g->DeleteBuffers(2, names);
    return copied;
}

/* Copy between the GPU's buffers through the CPU, which waits for it. */
static void copy_through_cpu(gl_api *g, uint64_t dest, uint64_t source, uint64_t bytes)
{
    uint8_t scratch[8192] = {0};
    for (uint64_t at = 0; at < bytes;)
    {
        const uint64_t left = bytes - at;
        const GLsizeiptr part = (GLsizeiptr)(left < sizeof(scratch) ? left : sizeof(scratch));
        g->GetBufferSubData(GL_COPY_READ_BUFFER, (GLintptr)(source + at), part, scratch);
        g->BufferSubData(GL_COPY_WRITE_BUFFER, (GLintptr)(dest + at), part, scratch);
        at += (uint64_t)part;
    }
}

void tb_gl_copy_buffer(gl_device *d, const gl_buffer_copy *copy)
{
    gl_api *const g = &d->api;
    const gl_buffer *const from = copy->source.buffer;
    gl_buffer *const to = copy->dest.buffer;
    const uint64_t source = copy->source.offset;
    const uint64_t dest = copy->dest.offset;
    g->BindBuffer(GL_COPY_WRITE_BUFFER, to->name);
    if (from->cpu != NULL && from->memory == TB_RHI_MEMORY_UPLOAD)
    {
        g->BufferSubData(GL_COPY_WRITE_BUFFER, (GLintptr)dest, (GLsizeiptr)copy->bytes,
                         from->cpu + source);
        if (to->cpu != NULL)
        {
            memcpy(to->cpu + dest, from->cpu + source, (size_t)copy->bytes);
        }
        return;
    }
    g->BindBuffer(GL_COPY_READ_BUFFER, from->name);
    if (d->copies)
    {
        g->CopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, (GLintptr)source,
                             (GLintptr)dest, (GLsizeiptr)copy->bytes);
    }
    else
    {
        copy_through_cpu(g, dest, source, copy->bytes);
    }
    if (to->cpu != NULL)
    {
        /* Constants the GPU wrote name what the next draw binds. */
        g->GetBufferSubData(GL_COPY_WRITE_BUFFER, (GLintptr)dest, (GLsizeiptr)copy->bytes,
                            to->cpu + dest);
    }
}
