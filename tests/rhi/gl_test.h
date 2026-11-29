#ifndef TB_TEST_GL_H
#define TB_TEST_GL_H
#include "rhi/opengl/gl_context.h"
/* Draw a green triangle and verify foreground and background pixels. */
void tb_test_gl_triangle(tb_gl_context *context, bool offscreen);
/* Open an offscreen context, asking for a debug context or not, and expect
 * GL_CONTEXT_FLAGS to say so; skip without a driver. */
void tb_test_gl_debug_context(bool debug);
#endif
