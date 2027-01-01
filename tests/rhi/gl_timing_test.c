/* The OpenGL backend's timestamps on an OpenGL made up here, whose clock ticks once a
 * query: which query's time reaches which buffer, when, and what is used again. Nothing
 * is drawn, so it runs where the driver has no clock, as macOS's has not. */
#include "rhi/opengl/gl_internal.h"

#include "badger/test.h"

enum
{
    MOST_QUERIES = 128,
    BUFFER_TIMES = 80
};

typedef struct made_up_gl
{
    GLint clock_bits;
    GLuint made;                  /* queries */
    GLuint64 ticks[MOST_QUERIES]; /* by query */
    GLuint64 now;
    GLuint bound;
    GLuint written_to;
    GLuint64 written[BUFFER_TIMES];
    size_t writes;
} made_up_gl;

static made_up_gl made_up;

static void TB_GL_CALL get_query(GLenum target, GLenum name, GLint *value)
{
    TB_TEST_EXPECT_UINT(target, ==, GL_TIMESTAMP);
    TB_TEST_EXPECT_UINT(name, ==, GL_QUERY_COUNTER_BITS);
    *value = made_up.clock_bits;
}

static void TB_GL_CALL gen_queries(GLsizei count, GLuint *queries)
{
    TB_TEST_REQUIRE_INT(count, ==, 1);
    made_up.made++;
    TB_TEST_REQUIRE_UINT(made_up.made, <, MOST_QUERIES);
    queries[0] = made_up.made;
}

static void TB_GL_CALL query_counter(GLuint query, GLenum target)
{
    TB_TEST_EXPECT_UINT(target, ==, GL_TIMESTAMP);
    made_up.now++;
    made_up.ticks[query] = made_up.now;
}

static void TB_GL_CALL get_ticks(GLuint query, GLenum name, GLuint64 *ticks)
{
    TB_TEST_EXPECT_UINT(name, ==, GL_QUERY_RESULT);
    *ticks = made_up.ticks[query];
}

static void TB_GL_CALL bind_buffer(GLenum target, GLuint buffer)
{
    TB_TEST_EXPECT_UINT(target, ==, GL_COPY_WRITE_BUFFER);
    made_up.bound = buffer;
}

static void TB_GL_CALL write_buffer(GLenum target, GLintptr offset, GLsizeiptr size,
                                    const void *data)
{
    const size_t index = (size_t)offset / sizeof(GLuint64);
    TB_TEST_EXPECT_UINT(target, ==, GL_COPY_WRITE_BUFFER);
    TB_TEST_REQUIRE_UINT((size_t)size, ==, sizeof(GLuint64));
    TB_TEST_REQUIRE_UINT(index, <, BUFFER_TIMES);
    made_up.written[index] = *(const GLuint64 *)data;
    made_up.written_to = made_up.bound;
    made_up.writes++;
}

static gl_device open_made_up(void)
{
    gl_device device = TB_ZERO;
    made_up = TB_LITERAL(made_up_gl){.clock_bits = 64};
    device.api.GetQueryiv = get_query;
    device.api.GenQueries = gen_queries;
    device.api.QueryCounter = query_counter;
    device.api.GetQueryObjectui64v = get_ticks;
    device.api.BindBuffer = bind_buffer;
    device.api.BufferSubData = write_buffer;
    return device;
}

TB_TEST(rhi_opengl_timing, a_driver_whose_clock_has_no_bits_has_no_clock)
{
    gl_device device = open_made_up();

    TB_TEST_EXPECT_UINT(tb_gl_clock(&device), ==, TB_GL_TICKS);
    made_up.clock_bits = 0;
    TB_TEST_EXPECT_UINT(tb_gl_clock(&device), ==, 0);
}

/* A buffer is given the times of what the GPU has finished, each where it was asked for;
 * another buffer's, and those of work still running, wait. */
TB_TEST(rhi_opengl_timing, a_buffer_is_given_its_own_times_once_they_are_known)
{
    gl_device device = open_made_up();
    gl_buffer first = {.name = 7};
    gl_buffer second = {.name = 8};

    tb_gl_stamp(&device, &first, 0, 1);
    tb_gl_stamp(&device, &second, 0, 1);
    tb_gl_stamp(&device, &first, sizeof(GLuint64), 2);
    device.completed = 1;

    tb_gl_resolve_stamps(&device, &first, true);
    TB_TEST_EXPECT_UINT(made_up.writes, ==, 1);
    TB_TEST_EXPECT_UINT(made_up.written_to, ==, 7);
    TB_TEST_EXPECT_UINT(made_up.written[0], ==, 1);
    TB_TEST_EXPECT_UINT(device.stamp_count, ==, 2);

    device.completed = 2;
    tb_gl_resolve_stamps(&device, &first, true);
    TB_TEST_EXPECT_UINT(made_up.writes, ==, 2);
    TB_TEST_EXPECT_UINT(made_up.written[1], ==, 3);

    /* A buffer that goes takes its times with it, unread. */
    tb_gl_resolve_stamps(&device, &second, false);
    TB_TEST_EXPECT_UINT(made_up.writes, ==, 2);
    TB_TEST_EXPECT_UINT(device.stamp_count, ==, 0);
    tb_gl_release_stamps(&device);
}

/* More times than the first room made for them, and then as many again without a new
 * query. */
TB_TEST(rhi_opengl_timing, queries_are_used_again)
{
    gl_device device = open_made_up();
    gl_buffer buffer = {.name = 7};

    for (uint64_t frame = 1; frame <= 2; frame++)
    {
        for (uint64_t i = 0; i < BUFFER_TIMES; i++)
        {
            tb_gl_stamp(&device, &buffer, i * sizeof(GLuint64), frame);
        }
        device.completed = frame;
        tb_gl_resolve_stamps(&device, &buffer, true);
        TB_TEST_EXPECT_UINT(made_up.writes, ==, frame * BUFFER_TIMES);
        TB_TEST_EXPECT_UINT(made_up.written[BUFFER_TIMES - 1], ==, frame * BUFFER_TIMES);
    }
    TB_TEST_EXPECT_UINT(made_up.made, ==, BUFFER_TIMES);
    tb_gl_release_stamps(&device);
}
