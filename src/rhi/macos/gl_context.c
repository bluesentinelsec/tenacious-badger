#include "../opengl/gl_context.h"
#include "../rhi_backend.h"

#include "badger/assert.h"
#include "badger/memory.h"

#include <OpenGL/CGLTypes.h>
#include <string.h>

struct tb_gl_context
{
    tb_library *framework;
    CGLContextObj native;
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

tb_rhi_result tb_gl_context_open(tb_gl_context **context, tb_rhi_error *error)
{
    TB_ASSERT(context != NULL);
    *context = NULL;
    tb_gl_context *const made = TB_NEW(tb_gl_context);
    tb_library_error why = TB_LIBRARY_ERROR_INIT;
    tb_rhi_result result = TB_RHI_OK;
    if (tb_library_open("OpenGL.framework/OpenGL", TB_LIBRARY_SEARCH_SYSTEM, &made->framework,
                        &why) != TB_LIBRARY_OK)
    {
        result = tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "OpenGL: %s", why.message);
        goto failed;
    }

    tb_library_function symbols[6] = {0};
    const tb_library_binding bindings[] = {
        {"CGLChoosePixelFormat", &symbols[0], true}, {"CGLReleasePixelFormat", &symbols[1], true},
        {"CGLCreateContext", &symbols[2], true},     {"CGLReleaseContext", &symbols[3], true},
        {"CGLGetCurrentContext", &symbols[4], true}, {"CGLSetCurrentContext", &symbols[5], true}};
    result = tb_gl_context_bind(made, bindings, sizeof(bindings) / sizeof(bindings[0]), error);
    if (result != TB_RHI_OK)
    {
        goto failed;
    }
    CGLError (*choose)(const CGLPixelFormatAttribute *, CGLPixelFormatObj *, int *) = NULL;
    void (*release_format)(CGLPixelFormatObj) = NULL;
    CGLError (*create)(CGLPixelFormatObj, CGLContextObj, CGLContextObj *) = NULL;
    memcpy(&choose, &symbols[0], sizeof(choose));
    memcpy(&release_format, &symbols[1], sizeof(release_format));
    memcpy(&create, &symbols[2], sizeof(create));
    memcpy(&made->release, &symbols[3], sizeof(made->release));
    memcpy(&made->current, &symbols[4], sizeof(made->current));
    memcpy(&made->activate, &symbols[5], sizeof(made->activate));

    const CGLPixelFormatAttribute attributes[] = {
        kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute)kCGLOGLPVersion_GL4_Core, 0};
    CGLPixelFormatObj format = NULL;
    int matches = 0;
    CGLError status = choose(attributes, &format, &matches);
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
    if (context->native != NULL)
    {
        context->release(context->native);
    }
    tb_library_close(context->framework);
    tb_free(context);
}

tb_rhi_result tb_gl_context_enter(tb_gl_context *context, void **previous, tb_rhi_error *error)
{
    TB_ASSERT(context != NULL && previous != NULL);
    *previous = context->current();
    const CGLError status = context->activate(context->native);
    return status == kCGLNoError ? TB_RHI_OK
                                 : tb_rhi_fail(error, TB_RHI_SYSTEM_ERROR,
                                               "OpenGL: entering context (CGL %d)", (int)status);
}

tb_rhi_result tb_gl_context_leave(tb_gl_context *context, void *previous, tb_rhi_error *error)
{
    TB_ASSERT(context != NULL);
    const CGLError status = context->activate(previous);
    return status == kCGLNoError ? TB_RHI_OK
                                 : tb_rhi_fail(error, TB_RHI_SYSTEM_ERROR,
                                               "OpenGL: restoring context (CGL %d)", (int)status);
}
