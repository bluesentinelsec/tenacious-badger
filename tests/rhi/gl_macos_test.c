#include "badger/window.h"
#include "rhi/opengl/gl_context.h"
#include "tb_test.h"

#include <OpenGL/gl3.h>

static tb_library_function entry(tb_gl_context *context, const char *name)
{
    tb_library_function symbol = NULL;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    const tb_rhi_result result =
        tb_gl_context_bind(context, &(tb_library_binding){name, &symbol, true}, 1, &error);
    TB_TEST_CONTEXT("%s: %s", name, error.message);
    TB_TEST_REQUIRE_UINT(result, ==, TB_RHI_OK);
    return symbol;
}

/* Keep the driver signature next to each name. Only the system loader
 * references the framework; the test executable needs no GL import library. */
#define GL_PROC(ctx, name, returns, params)                                                        \
    returns(*const name) params = (returns(*) params)entry(ctx, "gl" #name)

static GLuint compile(tb_gl_context *context, GLenum stage, const char *source)
{
    GL_PROC(context, CreateShader, GLuint, (GLenum));
    GL_PROC(context, ShaderSource, void, (GLuint, GLsizei, const GLchar *const *, const GLint *));
    GL_PROC(context, CompileShader, void, (GLuint));
    GL_PROC(context, GetShaderiv, void, (GLuint, GLenum, GLint *));
    GL_PROC(context, GetShaderInfoLog, void, (GLuint, GLsizei, GLsizei *, GLchar *));
    const GLuint shader = CreateShader(stage);
    ShaderSource(shader, 1, &source, NULL);
    CompileShader(shader);
    GLint compiled = 0;
    GetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    char log[512] = {0};
    GetShaderInfoLog(shader, sizeof(log), NULL, log);
    TB_TEST_CONTEXT("GLSL compiler: %s", log);
    TB_TEST_REQUIRE_INT(compiled, ==, GL_TRUE);
    return shader;
}

static GLuint triangle_program(tb_gl_context *context)
{
    const char vertex[] = "#version 410 core\n"
                          "const vec2 points[3] = vec2[3](vec2(-1,-1),vec2(1,-1),vec2(-1,1));\n"
                          "void main(){gl_Position=vec4(points[gl_VertexID],0,1);}\n";
    const char pixel[] = "#version 410 core\nout vec4 color;\nvoid main(){color=vec4(0,1,0,1);}\n";
    GL_PROC(context, CreateProgram, GLuint, (void));
    GL_PROC(context, AttachShader, void, (GLuint, GLuint));
    GL_PROC(context, LinkProgram, void, (GLuint));
    GL_PROC(context, GetProgramiv, void, (GLuint, GLenum, GLint *));
    GL_PROC(context, GetProgramInfoLog, void, (GLuint, GLsizei, GLsizei *, GLchar *));
    const GLuint program = CreateProgram();
    AttachShader(program, compile(context, GL_VERTEX_SHADER, vertex));
    AttachShader(program, compile(context, GL_FRAGMENT_SHADER, pixel));
    LinkProgram(program);
    GLint linked = 0;
    GetProgramiv(program, GL_LINK_STATUS, &linked);
    char log[512] = {0};
    GetProgramInfoLog(program, sizeof(log), NULL, log);
    TB_TEST_CONTEXT("GLSL linker: %s", log);
    TB_TEST_REQUIRE_INT(linked, ==, GL_TRUE);
    return program;
}

static void draw_triangle(tb_gl_context *context, bool offscreen)
{
    GL_PROC(context, GenFramebuffers, void, (GLsizei, GLuint *));
    GL_PROC(context, BindFramebuffer, void, (GLenum, GLuint));
    GL_PROC(context, GenRenderbuffers, void, (GLsizei, GLuint *));
    GL_PROC(context, BindRenderbuffer, void, (GLenum, GLuint));
    GL_PROC(context, RenderbufferStorage, void, (GLenum, GLenum, GLsizei, GLsizei));
    GL_PROC(context, FramebufferRenderbuffer, void, (GLenum, GLenum, GLenum, GLuint));
    GL_PROC(context, CheckFramebufferStatus, GLenum, (GLenum));
    GL_PROC(context, GenVertexArrays, void, (GLsizei, GLuint *));
    GL_PROC(context, BindVertexArray, void, (GLuint));
    GL_PROC(context, UseProgram, void, (GLuint));
    GL_PROC(context, Viewport, void, (GLint, GLint, GLsizei, GLsizei));
    GL_PROC(context, ClearColor, void, (GLfloat, GLfloat, GLfloat, GLfloat));
    GL_PROC(context, Clear, void, (GLbitfield));
    GL_PROC(context, DrawArrays, void, (GLenum, GLint, GLsizei));
    GL_PROC(context, ReadPixels, void, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *));
    GL_PROC(context, GetError, GLenum, (void));
    GLuint framebuffer = 0, color = 0, array = 0;
    if (offscreen)
    {
        GenFramebuffers(1, &framebuffer);
        BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        GenRenderbuffers(1, &color);
        BindRenderbuffer(GL_RENDERBUFFER, color);
        RenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 8, 8);
        FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
        TB_TEST_REQUIRE_UINT(CheckFramebufferStatus(GL_FRAMEBUFFER), ==, GL_FRAMEBUFFER_COMPLETE);
    }
    GenVertexArrays(1, &array);
    BindVertexArray(array);
    UseProgram(triangle_program(context));
    Viewport(0, 0, 8, 8);
    ClearColor(0, 0, 0, 1);
    Clear(GL_COLOR_BUFFER_BIT);
    DrawArrays(GL_TRIANGLES, 0, 3);
    GLubyte pixels[8][8][4] = {0};
    ReadPixels(0, 0, 8, 8, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    TB_TEST_REQUIRE_UINT(GetError(), ==, GL_NO_ERROR);
    const GLubyte green[] = {0, 255, 0, 255}, black[] = {0, 0, 0, 255};
    TB_TEST_EXPECT_BYTES(pixels[1][1], green, sizeof(green));
    TB_TEST_EXPECT_BYTES(pixels[6][6], black, sizeof(black));
    /* Destroying this private context releases the program and its attachments. */
}

TB_TEST(rhi_opengl, macos_core_context_draws_and_restores_the_previous_context)
{
    tb_gl_context *outer = NULL, *inner = NULL;
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    const tb_rhi_result opened = tb_gl_context_open(&outer, &error);
    if (opened == TB_RHI_UNAVAILABLE)
    {
        TB_TEST_SKIP("%s", error.message);
    }
    TB_TEST_REQUIRE_UINT(opened, ==, TB_RHI_OK);
    void *original = NULL, *saved = NULL;
    TB_TEST_REQUIRE_UINT(tb_gl_context_enter(outer, &original, &error), ==, TB_RHI_OK);
    GL_PROC(outer, GetIntegerv, void, (GLenum, GLint *));
    GL_PROC(outer, Viewport, void, (GLint, GLint, GLsizei, GLsizei));
    GLint major = 0, minor = 0, profile = 0;
    GetIntegerv(GL_MAJOR_VERSION, &major);
    GetIntegerv(GL_MINOR_VERSION, &minor);
    GetIntegerv(GL_CONTEXT_PROFILE_MASK, &profile);
    TB_TEST_REQUIRE(major > 4 || (major == 4 && minor >= 1));
    TB_TEST_REQUIRE((profile & GL_CONTEXT_CORE_PROFILE_BIT) != 0);
    Viewport(1, 2, 17, 19);
    TB_TEST_REQUIRE_UINT(tb_gl_context_open(&inner, &error), ==, TB_RHI_OK);
    TB_TEST_REQUIRE_UINT(tb_gl_context_enter(inner, &saved, &error), ==, TB_RHI_OK);
    draw_triangle(inner, true);
    TB_TEST_REQUIRE_UINT(tb_gl_context_leave(inner, saved, &error), ==, TB_RHI_OK);
    tb_gl_context_close(inner);
    GLint viewport[4] = {0};
    GetIntegerv(GL_VIEWPORT, viewport);
    const GLint expected[] = {1, 2, 17, 19};
    TB_TEST_EXPECT_BYTES(viewport, expected, sizeof(expected));
    tb_library_function missing = NULL;
    TB_TEST_EXPECT_UINT(
        tb_gl_context_bind(outer, &(tb_library_binding){"tb_no_such_GL_entry", &missing, true}, 1,
                           &error),
        ==, TB_RHI_UNAVAILABLE);
    TB_TEST_REQUIRE_UINT(tb_gl_context_leave(outer, original, &error), ==, TB_RHI_OK);
    tb_gl_context_close(outer);
}

TB_TEST(rhi_opengl, metal_and_opengl_present_in_the_same_cocoa_window)
{
    tb_window_system *system = NULL;
    if (tb_window_system_open(NULL, &system, NULL) != TB_WINDOW_OK)
    {
        TB_TEST_SKIP("no window system");
    }
    tb_window *window = NULL;
    TB_TEST_REQUIRE_UINT(
        tb_window_create(system, &(tb_window_options){.width = 80, .height = 60}, &window, NULL),
        ==, TB_WINDOW_OK);
    tb_rhi_error error = TB_RHI_ERROR_INIT;
    tb_gl_context *gl = NULL;
    tb_rhi_device *metal = NULL;
    tb_rhi_result opened = tb_gl_context_open(&gl, &error);
    if (opened == TB_RHI_OK)
    {
        opened = tb_rhi_device_create(&(tb_rhi_device_options){.backend = TB_RHI_BACKEND_METAL},
                                      &metal, &error);
    }
    if (opened == TB_RHI_UNAVAILABLE)
    {
        tb_gl_context_close(gl);
        tb_window_destroy(window);
        tb_window_system_close(system);
        TB_TEST_SKIP("%s", error.message);
    }
    TB_TEST_REQUIRE_UINT(opened, ==, TB_RHI_OK);
    for (unsigned frame = 0; frame < 3; frame++)
    {
        if (frame == 1)
        {
            TB_TEST_EXPECT_UINT(tb_gl_context_present(gl, &error), ==, TB_RHI_UNAVAILABLE);
            tb_rhi_result attached = tb_gl_context_attach(gl, window, &error);
            TB_TEST_CONTEXT("%s", error.message);
            TB_TEST_REQUIRE_UINT(attached, ==, TB_RHI_OK);
            TB_TEST_EXPECT_UINT(tb_gl_context_attach(gl, window, &error), ==, TB_RHI_UNAVAILABLE);
            void *previous = NULL;
            TB_TEST_REQUIRE_UINT(tb_gl_context_enter(gl, &previous, &error), ==, TB_RHI_OK);
            draw_triangle(gl, false);
            TB_TEST_REQUIRE_UINT(tb_gl_context_present(gl, &error), ==, TB_RHI_OK);
            TB_TEST_REQUIRE_UINT(tb_gl_context_leave(gl, previous, &error), ==, TB_RHI_OK);
            tb_gl_context_detach(gl);
            TB_TEST_EXPECT_UINT(tb_gl_context_update(gl, &error), ==, TB_RHI_UNAVAILABLE);
            continue;
        }
        tb_rhi_swap_chain *chain = NULL;
        TB_TEST_REQUIRE_UINT(tb_rhi_swap_chain_create(metal, window,
                                                      &(tb_rhi_swap_chain_desc){.images = 2},
                                                      &chain, &error),
                             ==, TB_RHI_OK);
        const tb_rhi_texture target = tb_rhi_swap_chain_current(chain);
        tb_rhi_command_list *const list = tb_rhi_command_list_begin(metal);
        tb_rhi_cmd_begin_pass(list, &(tb_rhi_pass){.color_count = 1,
                                                   .colors = {{.texture = target,
                                                               .load = TB_RHI_LOAD_CLEAR,
                                                               .clear = {0, 0, 1, 1}}}});
        tb_rhi_cmd_end_pass(list);
        TB_TEST_REQUIRE_UINT(tb_rhi_wait(metal, tb_rhi_submit(metal, &list, 1)), ==, TB_RHI_OK);
        TB_TEST_REQUIRE_UINT(tb_rhi_swap_chain_present(chain), ==, TB_RHI_OK);
        tb_rhi_swap_chain_destroy(chain);
    }
    tb_gl_context_close(gl);
    tb_rhi_device_destroy(metal);
    tb_window_destroy(window);
    tb_window_system_close(system);
}
