#include "../opengl/gl_context.h"
#include "../rhi_backend.h"

#include "badger/assert.h"
#include "badger/memory.h"
#include "badger/window.h"

#include <OpenGL/CGLRenderers.h>
#include <OpenGL/CGLTypes.h>
#include <string.h>

struct tb_gl_context
{
    tb_library *framework;
    CGLContextObj native;
    tb_library *objc;
    tb_library_function send;
    void *(*selector)(const char *);
    void *(*pool_push)(void);
    void (*pool_pop)(void *);
    void *wrapper;
    void *view;
    bool previous_resolution;
    CGLError (*parameter)(CGLContextObj, CGLContextParameter, int *);
    CGLError (*set_parameter)(CGLContextObj, CGLContextParameter, const int *);
    CGLError (*flush)(CGLContextObj);
    CGLContextObj (*current)(void);
    CGLError (*activate)(CGLContextObj);
    void (*release)(CGLContextObj);
};

tb_rhi_result tb_gl_context_bind(tb_gl_context *context, const tb_library_binding *bindings,
                                 size_t count, tb_rhi_error *error)
{
    tb_library_error why = TB_LIBRARY_ERROR_INIT;
    if (tb_library_bind(context->framework, bindings, count, &why) != TB_LIBRARY_OK)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "OpenGL: %s", why.message);
    }
    return TB_RHI_OK;
}

/* CGL offers no debug context: Apple's OpenGL 4.1 has no GL_KHR_debug. */
tb_rhi_result tb_gl_context_open(struct tb_window *window, bool debug, tb_gl_context **context,
                                 tb_rhi_error *error)
{
    CGLError (*choose)(const CGLPixelFormatAttribute *, CGLPixelFormatObj *, int *) = NULL;
    void (*release_format)(CGLPixelFormatObj) = NULL;
    CGLError (*create)(CGLPixelFormatObj, CGLContextObj, CGLContextObj *) = NULL;
    CGLError status = kCGLNoError;
    CGLPixelFormatObj format = NULL;
    int matches = 0;
    (void)window;
    (void)debug;
    TB_ASSERT(context != NULL);
    *context = NULL;
    tb_gl_context *const made = TB_NEW(tb_gl_context);
    tb_library_error why = TB_LIBRARY_ERROR_INIT;
    tb_rhi_result result = TB_RHI_OK;
    tb_library_function symbols[9] = {0};
    const tb_library_binding bindings[] = {
        {"CGLChoosePixelFormat", &symbols[0], true}, {"CGLReleasePixelFormat", &symbols[1], true},
        {"CGLCreateContext", &symbols[2], true},     {"CGLReleaseContext", &symbols[3], true},
        {"CGLGetCurrentContext", &symbols[4], true}, {"CGLSetCurrentContext", &symbols[5], true},
        {"CGLGetParameter", &symbols[6], true},      {"CGLFlushDrawable", &symbols[7], true},
        {"CGLSetParameter", &symbols[8], true}};
    const CGLPixelFormatAttribute attributes[] = {
        kCGLPFAOpenGLProfile,        (CGLPixelFormatAttribute)kCGLOGLPVersion_GL4_Core,
        kCGLPFADoubleBuffer,         kCGLPFAColorSize,
        (CGLPixelFormatAttribute)24, kCGLPFAAlphaSize,
        (CGLPixelFormatAttribute)8,  (CGLPixelFormatAttribute)0};
    if (tb_library_open("OpenGL.framework/OpenGL", TB_LIBRARY_SEARCH_SYSTEM, &made->framework,
                        &why) != TB_LIBRARY_OK)
    {
        result = tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "OpenGL: %s", why.message);
        goto failed;
    }

    result = tb_gl_context_bind(made, bindings, sizeof(bindings) / sizeof(bindings[0]), error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    memcpy(&choose, &symbols[0], sizeof(choose));
    memcpy(&release_format, &symbols[1], sizeof(release_format));
    memcpy(&create, &symbols[2], sizeof(create));
    memcpy(&made->release, &symbols[3], sizeof(made->release));
    memcpy(&made->current, &symbols[4], sizeof(made->current));
    memcpy(&made->activate, &symbols[5], sizeof(made->activate));

    memcpy(&made->parameter, &symbols[6], sizeof(made->parameter));
    memcpy(&made->set_parameter, &symbols[8], sizeof(made->set_parameter));
    memcpy(&made->flush, &symbols[7], sizeof(made->flush));

    status = choose(attributes, &format, &matches);
    if (status == kCGLNoError && format != NULL && matches > 0)
    {
        status = create(format, NULL, &made->native);
    }
    if (format != NULL)
    {
        release_format(format);
    }
    if (status != kCGLNoError || made->native == NULL)
    {
        result = tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                             "OpenGL: no macOS 4.1 core context (CGL %d)", (int)status);
        goto failed;
    }
    *context = made;
    return TB_RHI_OK;
failed:
    tb_gl_context_close(made);
    return result;
}

void tb_gl_context_close(tb_gl_context *context)
{
    if (context == NULL)
    {
        return;
    }
    tb_gl_context_detach(context);
    if (context->native != NULL)
    {
        context->release(context->native);
    }
    tb_library_close(context->framework);
    tb_free(context);
}

bool tb_gl_context_is_software(tb_gl_context *context)
{
    int renderer = 0;
    return context->parameter(context->native, kCGLCPCurrentRendererID, &renderer) == kCGLNoError &&
           (renderer & kCGLRendererIDMatchingMask) == kCGLRendererGenericFloatID;
}

tb_rhi_result tb_gl_context_enter(tb_gl_context *context, tb_gl_current *previous,
                                  tb_rhi_error *error)
{
    TB_ASSERT(context != NULL && previous != NULL);
    previous->context = context->current();
    const CGLError status = context->activate(context->native);
    return status == kCGLNoError ? TB_RHI_OK
                                 : tb_rhi_fail(error, TB_RHI_SYSTEM_ERROR,
                                               "OpenGL: entering context (CGL %d)", (int)status);
}

tb_rhi_result tb_gl_context_leave(tb_gl_context *context, const tb_gl_current *previous,
                                  tb_rhi_error *error)
{
    TB_ASSERT(context != NULL);
    const CGLError status = context->activate((CGLContextObj)previous->context);
    return status == kCGLNoError ? TB_RHI_OK
                                 : tb_rhi_fail(error, TB_RHI_SYSTEM_ERROR,
                                               "OpenGL: restoring context (CGL %d)", (int)status);
}

/* AppKit wraps the existing CGL context and lends it the window's content
 * view. The window and its input handling stay owned by the platform layer. */
#define GL_MESSAGE(c, result, ...) ((result (*)(void *, void *, __VA_ARGS__))(c)->send)
#define GL_CALL(c, object, method)                                                                 \
    ((void (*)(void *, void *))(c)->send)(object, (c)->selector(method))

static tb_rhi_result cocoa_wrapper(tb_gl_context *context, tb_rhi_error *error)
{
    tb_library_error why = TB_LIBRARY_ERROR_INIT;
    tb_library_function functions[5] = {0};
    const tb_library_binding bindings[] = {{"objc_getClass", &functions[0], true},
                                           {"sel_registerName", &functions[1], true},
                                           {"objc_msgSend", &functions[2], true},
                                           {"objc_autoreleasePoolPush", &functions[3], true},
                                           {"objc_autoreleasePoolPop", &functions[4], true}};
    if (tb_library_open("libobjc.A.dylib", TB_LIBRARY_SEARCH_SYSTEM, &context->objc, &why) !=
            TB_LIBRARY_OK ||
        tb_library_bind(context->objc, bindings, 5, &why) != TB_LIBRARY_OK)
    {
        tb_library_close(context->objc);
        context->objc = NULL;
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "OpenGL presentation: %s", why.message);
    }
    void *(*const get_class)(const char *) = (void *(*)(const char *))functions[0];
    context->selector = (void *(*)(const char *))functions[1];
    context->send = functions[2];
    context->pool_push = (void *(*)(void))functions[3];
    context->pool_pop = (void (*)(void *))functions[4];
    void *const pool = context->pool_push();
    void *const allocated = ((void *(*)(void *, void *))context->send)(get_class("NSOpenGLContext"),
                                                                       context->selector("alloc"));
    context->wrapper = GL_MESSAGE(context, void *, CGLContextObj)(
        allocated, context->selector("initWithCGLContextObj:"), context->native);
    context->pool_pop(pool);
    if (context->wrapper == NULL)
    {
        tb_library_close(context->objc);
        context->objc = NULL;
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                           "OpenGL presentation requires NSOpenGLContext");
    }
    return TB_RHI_OK;
}

void tb_gl_context_detach(tb_gl_context *context)
{
    if (context->wrapper == NULL)
    {
        return;
    }
    void *const pool = context->pool_push();
    GL_CALL(context, context->wrapper, "clearDrawable");
    GL_MESSAGE(context, void, bool)(context->view,
                                    context->selector("setWantsBestResolutionOpenGLSurface:"),
                                    context->previous_resolution);
    GL_CALL(context, context->wrapper, "release");
    context->wrapper = NULL;
    context->view = NULL;
    context->pool_pop(pool);
    tb_library_close(context->objc);
    context->objc = NULL;
}

tb_rhi_result tb_gl_context_update(tb_gl_context *context, tb_rhi_error *error)
{
    if (context->wrapper == NULL)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "OpenGL context has no window");
    }
    void *const pool = context->pool_push();
    GL_CALL(context, context->wrapper, "update");
    context->pool_pop(pool);
    int attached = 0;
    if (context->parameter(context->native, kCGLCPHasDrawable, &attached) != kCGLNoError ||
        !attached)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                           "OpenGL could not acquire the window drawable");
    }
    return TB_RHI_OK;
}

tb_rhi_result tb_gl_context_attach(tb_gl_context *context, tb_window *window, tb_rhi_error *error)
{
    TB_ASSERT(context != NULL && window != NULL);
    tb_window_native native = TB_ZERO;
    tb_window_native_of(window, &native);
    if (context->wrapper != NULL || native.backend != TB_WINDOW_BACKEND_COCOA)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                           "OpenGL attachment requires a free context and a Cocoa view");
    }
    tb_rhi_result result = cocoa_wrapper(context, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    void *const pool = context->pool_push();
    context->view = native.system;
    context->previous_resolution = ((bool (*)(void *, void *))context->send)(
        native.system, context->selector("wantsBestResolutionOpenGLSurface"));
    GL_MESSAGE(context, void, bool)(
        native.system, context->selector("setWantsBestResolutionOpenGLSurface:"), true);
    GL_MESSAGE(context, void, void *)(context->wrapper, context->selector("setView:"),
                                      native.system);
    context->pool_pop(pool);
    result = tb_gl_context_update(context, error);
    if (result != TB_RHI_OK)
    {
        tb_gl_context_detach(context);
    }
    return result;
}

tb_rhi_result tb_gl_context_present(tb_gl_context *context, tb_rhi_error *error)
{
    if (context->wrapper == NULL)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "OpenGL context has no window");
    }
    const CGLError status = context->flush(context->native);
    return status == kCGLNoError ? TB_RHI_OK
                                 : tb_rhi_fail(error, TB_RHI_SYSTEM_ERROR,
                                               "OpenGL swap failed (CGL %d)", (int)status);
}

tb_rhi_result tb_gl_context_vsync(tb_gl_context *context, bool enabled, tb_rhi_error *error)
{
    const int interval = enabled ? 1 : 0;
    const CGLError status = context->set_parameter(context->native, kCGLCPSwapInterval, &interval);
    return status == kCGLNoError ? TB_RHI_OK
                                 : tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                                               "OpenGL swap interval (CGL %d)", (int)status);
}
