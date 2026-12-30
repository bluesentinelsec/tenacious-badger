#include "../../platform/linux/window_linux.h"
#include "../opengl/gl_types.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "gl_linux.h"
#include <stdlib.h>

bool tb_linux_gl_library(const char *name, tb_library **lib)
{
    return tb_library_open(name, TB_LIBRARY_SEARCH_SYSTEM, lib, NULL) == TB_LIBRARY_OK;
}

tb_library_function tb_linux_gl_symbol(tb_library *lib, const char *name)
{
    tb_library_function fn = NULL;
    if (lib != NULL)
    {
        (void)tb_library_bind(lib, TB_TEMPORARY(tb_library_binding, name, &fn, false), 1, NULL);
    }
    return fn;
}

unsigned long tb_linux_gl_visual(void *display, int *screen)
{
    tb_library *x11 = NULL;
    unsigned long id = 0;
    if (tb_linux_gl_library("libX11.so.6", &x11))
    {
        int (*const default_screen)(void *) =
            (int (*)(void *))tb_linux_gl_symbol(x11, "XDefaultScreen");
        void *(*const visual)(void *, int) =
            (void *(*)(void *, int))tb_linux_gl_symbol(x11, "XDefaultVisual");
        unsigned long (*const visual_id)(void *) =
            (unsigned long (*)(void *))tb_linux_gl_symbol(x11, "XVisualIDFromVisual");
        if (default_screen && visual && visual_id)
        {
            *screen = default_screen(display);
            id = visual_id(visual(display, *screen));
        }
        tb_library_close(x11);
    }
    return id;
}

tb_rhi_result tb_gl_context_open(tb_window *window, bool debug, tb_gl_context **out,
                                 tb_rhi_error *error)
{
    tb_gl_context *const ctx = TB_NEW(tb_gl_context);
    ctx->debug = debug;
    *out = NULL;
    if (window)
    {
        tb_window_native_of(window, &ctx->native);
    }
    const char *const transport = getenv("TB_OPENGL_X11");
    const bool x11 = ctx->native.backend == TB_WINDOW_BACKEND_X11;
    const bool glx = x11 && transport && tb_str_equal(transport, "glx");
    const bool egl = x11 && transport && tb_str_equal(transport, "egl");
    if (!tb_linux_gl_library("libOpenGL.so.0", &ctx->gl) &&
        !tb_linux_gl_library("libGL.so.1", &ctx->gl))
    {
        tb_gl_context_close(ctx);
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "OpenGL: the desktop GL library is missing");
    }
    if ((glx || !tb_linux_egl_open(ctx)) && (!x11 || egl || !tb_linux_glx_open(ctx, window)))
    {
        if (ctx->offered[0])
        {
            const tb_rhi_result result =
                tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                            "OpenGL: desktop GL 4.1 or later required (found %s)", ctx->offered);
            tb_gl_context_close(ctx);
            return result;
        }
        tb_gl_context_close(ctx);
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                           "OpenGL: no compatible %s context for this display",
                           glx           ? "GLX"
                           : x11 && !egl ? "EGL or GLX"
                                         : "EGL");
    }
    tb_gl_current saved = {0};
    const unsigned char *(*const string)(unsigned) =
        (const unsigned char *(*)(unsigned))tb_linux_gl_symbol(ctx->gl, "glGetString");
    void (*const integer)(unsigned, int *) =
        (void (*)(unsigned, int *))tb_linux_gl_symbol(ctx->gl, "glGetIntegerv");
    int major = 0, minor = 0;
    if (string && integer && ctx->ops->enter(ctx->driver, &saved))
    {
        const char *const name = (const char *)string(GL_RENDERER);
        const char *const software[] = {"llvmpipe", "softpipe", "Software Rasterizer", "swrast"};
        for (size_t i = 0; name && i < sizeof(software) / sizeof(software[0]); i++)
        {
            if (tb_str_find(name, 0, TB_STR_END, software[i]) != TB_STR_NOT_FOUND)
            {
                ctx->software = true;
                break;
            }
        }
        integer(GL_MAJOR_VERSION, &major);
        integer(GL_MINOR_VERSION, &minor);
        if (!ctx->ops->leave(ctx->driver, &saved))
        {
            major = 0;
        }
    }
    if (major < 4 || (major == 4 && minor < 1))
    {
        tb_gl_context_close(ctx);
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                           "OpenGL: desktop GL 4.1 or later required (found %d.%d)", major, minor);
    }
    *out = ctx;
    return TB_RHI_OK;
}

bool tb_gl_context_is_software(tb_gl_context *ctx)
{
    return ctx->software;
}

void tb_gl_context_close(tb_gl_context *ctx)
{
    if (!ctx)
    {
        return;
    }
    tb_gl_context_detach(ctx);
    if (ctx->ops)
    {
        ctx->ops->destroy(ctx->driver);
    }
    tb_library_close(ctx->gl);
    tb_free(ctx);
}

tb_rhi_result tb_gl_context_bind(tb_gl_context *ctx, const tb_library_binding *bindings,
                                 size_t count, tb_rhi_error *error)
{
    tb_library_error why = TB_LIBRARY_ERROR_INIT;
    return tb_library_bind(ctx->gl, bindings, count, &why) == TB_LIBRARY_OK
               ? TB_RHI_OK
               : tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "OpenGL: %s", why.message);
}
tb_rhi_result tb_gl_context_enter(tb_gl_context *ctx, tb_gl_current *saved, tb_rhi_error *error)
{
    return ctx->ops->enter(ctx->driver, saved)
               ? TB_RHI_OK
               : tb_rhi_fail(error, TB_RHI_SYSTEM_ERROR, "OpenGL: could not make context current");
}
tb_rhi_result tb_gl_context_leave(tb_gl_context *ctx, const tb_gl_current *saved,
                                  tb_rhi_error *error)
{
    return ctx->ops->leave(ctx->driver, saved)
               ? TB_RHI_OK
               : tb_rhi_fail(error, TB_RHI_SYSTEM_ERROR,
                             "OpenGL: could not restore current context");
}
tb_rhi_result tb_gl_context_attach(tb_gl_context *ctx, tb_window *window, tb_rhi_error *error)
{
    tb_window_native native = TB_ZERO;
    tb_window_state size = TB_ZERO;
    tb_window_native_of(window, &native);
    tb_window_state_of(window, &size);
    if (ctx->attached || !native.system || ctx->native.system != native.system ||
        ctx->native.backend != native.backend || !ctx->ops->attach(ctx->driver, &native, &size))
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                           "OpenGL: window needs a free context created on its native display");
    }
    ctx->attached = window;
    if (native.backend == TB_WINDOW_BACKEND_WAYLAND)
    {
        tb_wl_rendering(window, true);
    }
    return TB_RHI_OK;
}
void tb_gl_context_detach(tb_gl_context *ctx)
{
    if (ctx->attached)
    {
        ctx->ops->detach(ctx->driver);
        if (ctx->native.backend == TB_WINDOW_BACKEND_WAYLAND)
        {
            tb_wl_rendering(ctx->attached, false);
        }
        ctx->attached = NULL;
    }
}
tb_rhi_result tb_gl_context_update(tb_gl_context *ctx, tb_rhi_error *error)
{
    if (!ctx->attached)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "OpenGL: no attached window");
    }
    tb_window_state size = TB_ZERO;
    tb_window_state_of(ctx->attached, &size);
    ctx->ops->resize(ctx->driver, &size);
    return TB_RHI_OK;
}
tb_rhi_result tb_gl_context_vsync(tb_gl_context *ctx, bool enabled, tb_rhi_error *error)
{
    tb_gl_current saved = {0};
    if (!ctx->ops->enter(ctx->driver, &saved))
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "OpenGL: could not bind the drawable");
    }
    const bool changed = ctx->ops->interval(ctx->driver, enabled);
    const bool restored = ctx->ops->leave(ctx->driver, &saved);
    return changed && restored
               ? TB_RHI_OK
               : tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "OpenGL: could not set the swap interval");
}
tb_rhi_result tb_gl_context_present(tb_gl_context *ctx, tb_rhi_error *error)
{
    return ctx->attached && ctx->ops->swap(ctx->driver)
               ? TB_RHI_OK
               : tb_rhi_fail(error, TB_RHI_SYSTEM_ERROR, "OpenGL: swap failed");
}
