/* The OpenGL backend's timestamps. OpenGL writes the GPU's clock, in
 * nanoseconds, to a query, which is moved to the buffer it was asked for when
 * the CPU reads that. */
#include "badger/memory.h"
#include "gl_internal.h"

uint64_t tb_gl_clock(gl_device *d)
{
    GLint bits = 0;
    d->api.GetQueryiv(GL_TIMESTAMP, GL_QUERY_COUNTER_BITS, &bits);
    return bits > 0 ? TB_GL_TICKS : 0u;
}

void tb_gl_stamp(gl_device *d, gl_buffer *buffer, uint64_t offset, uint64_t submission)
{
    gl_stamp stamp = {.buffer = buffer, .offset = offset, .submission = submission};
    if (d->idle_query_count > 0)
    {
        d->idle_query_count--;
        stamp.query = d->idle_queries[d->idle_query_count];
    }
    else
    {
        d->api.GenQueries(1, &stamp.query);
    }
    d->api.QueryCounter(stamp.query, GL_TIMESTAMP);
    if (d->stamp_count == d->stamp_capacity)
    {
        d->stamp_capacity = d->stamp_capacity == 0 ? 64 : d->stamp_capacity * 2;
        d->stamps = (gl_stamp *)tb_realloc_array(d->stamps, d->stamp_capacity, sizeof(*d->stamps));
    }
    d->stamps[d->stamp_count] = stamp;
    d->stamp_count++;
}

void tb_gl_resolve_stamps(gl_device *d, const gl_buffer *buffer, bool read)
{
    size_t kept = 0;
    for (size_t i = 0; i < d->stamp_count; i++)
    {
        const gl_stamp stamp = d->stamps[i];
        if (stamp.buffer != buffer || (read && stamp.submission > d->completed))
        {
            d->stamps[kept] = stamp;
            kept++;
            continue;
        }
        if (read)
        {
            GLuint64 ticks = 0;
            d->api.GetQueryObjectui64v(stamp.query, GL_QUERY_RESULT, &ticks);
            d->api.BindBuffer(GL_COPY_WRITE_BUFFER, buffer->name);
            d->api.BufferSubData(GL_COPY_WRITE_BUFFER, (GLintptr)stamp.offset, sizeof(ticks),
                                 &ticks);
        }
        if (d->idle_query_count == d->idle_query_capacity)
        {
            d->idle_query_capacity = d->idle_query_capacity == 0 ? 64 : d->idle_query_capacity * 2;
            d->idle_queries = (GLuint *)tb_realloc_array(d->idle_queries, d->idle_query_capacity,
                                                         sizeof(*d->idle_queries));
        }
        d->idle_queries[d->idle_query_count] = stamp.query;
        d->idle_query_count++;
    }
    d->stamp_count = kept;
}

void tb_gl_release_stamps(gl_device *d)
{
    /* The queries go with the context. */
    tb_free(d->stamps);
    tb_free(d->idle_queries);
}
