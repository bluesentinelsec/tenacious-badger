#ifndef TB_TEST_GL_H
#define TB_TEST_GL_H
#include "rhi/opengl/gl_context.h"
/* Draw a green triangle and verify foreground and background pixels. */
void tb_test_gl_triangle(tb_gl_context *context, bool offscreen);
#endif
