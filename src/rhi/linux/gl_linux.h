/* Native desktop OpenGL transports. The display is borrowed from the window
 * system. A context can stage resources before attaching its first window. */
#ifndef TB_GL_LINUX_H
#define TB_GL_LINUX_H
#include "../opengl/gl_context.h"
#include "../rhi_backend.h"
#include "badger/window.h"

typedef struct linux_gl_ops
{
    void (*destroy)(void *);
    bool (*enter)(void *, tb_gl_current *);
    bool (*leave)(void *, const tb_gl_current *);
    bool (*attach)(void *, const tb_window_native *, const tb_window_state *);
    void (*detach)(void *);
    void (*resize)(void *, const tb_window_state *);
    bool (*interval)(void *, bool);
    bool (*swap)(void *);
} linux_gl_ops;

struct tb_gl_context
{
    const linux_gl_ops *ops;
    void *driver;
    tb_library *gl;
    tb_window_native native;
    tb_window *attached;
    bool software;
    bool debug; /* ask the transport for a debug context */
    /* The version and renderer of a driver that made no 4.1 core context,
     * for the message; empty where none was found. */
    char offered[128];
};

bool tb_linux_egl_open(tb_gl_context *ctx);
bool tb_linux_glx_open(tb_gl_context *ctx, tb_window *window);
bool tb_linux_gl_library(const char *name, tb_library **lib);
tb_library_function tb_linux_gl_symbol(tb_library *lib, const char *name);
/* The Linux window adapter creates X windows with their screen's default visual. */
unsigned long tb_linux_gl_visual(void *display, int *screen);
#endif
