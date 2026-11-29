/* Native context used for OpenGL backend bring-up. A context belongs to one
 * thread at a time. Leave it before destroying it. */
#ifndef TB_GL_CONTEXT_H
#define TB_GL_CONTEXT_H

#include "badger/library.h"
#include "badger/rhi.h"

typedef struct tb_gl_context tb_gl_context;
typedef struct tb_gl_current
{
    void *context, *display;
    uintptr_t draw, read;
    unsigned api;
} tb_gl_current;

/* Open an offscreen core context without changing the thread's current
 * context. `debug` asks for a debug context, whose driver reports misuse
 * through GL_KHR_debug, where the platform offers one. */
tb_rhi_result tb_gl_context_open(struct tb_window *window, bool debug, tb_gl_context **context,
                                 tb_rhi_error *error);
/* Whether the current native renderer rasterizes on the CPU. */
bool tb_gl_context_is_software(tb_gl_context *context);
void tb_gl_context_close(tb_gl_context *context);

/* Save and restore the caller's current context. Scopes must be nested on the
 * same thread. The caller owns the saved native context for the scope. */
tb_rhi_result tb_gl_context_enter(tb_gl_context *context, tb_gl_current *previous,
                                  tb_rhi_error *error);
tb_rhi_result tb_gl_context_leave(tb_gl_context *context, const tb_gl_current *previous,
                                  tb_rhi_error *error);

/* Presentation-thread operations. The caller keeps the window alive until
 * detach or close, and calls update after the backing size changes. */
tb_rhi_result tb_gl_context_attach(tb_gl_context *context, struct tb_window *window,
                                   tb_rhi_error *error);
tb_rhi_result tb_gl_context_update(tb_gl_context *context, tb_rhi_error *error);
tb_rhi_result tb_gl_context_present(tb_gl_context *context, tb_rhi_error *error);
tb_rhi_result tb_gl_context_vsync(tb_gl_context *context, bool enabled, tb_rhi_error *error);
void tb_gl_context_detach(tb_gl_context *context);

/* Resolve entry points for this context. Addresses live until it is closed. */
tb_rhi_result tb_gl_context_bind(tb_gl_context *context, const tb_library_binding *bindings,
                                 size_t count, tb_rhi_error *error);

#endif
