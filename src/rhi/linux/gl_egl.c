/* EGL 1.5 entry points. An EGLDisplay belongs to a native display connection,
 * so staging a second device must keep the first device's display alive. */
#include "../opengl/gl_types.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/thread.h"
#include "gl_linux.h"

enum
{
    EGL_NONE = 0x3038,
    EGL_SURFACE_TYPE = 0x3033,
    EGL_WINDOW_BIT = 4,
    EGL_PBUFFER_BIT = 1,
    EGL_RENDERABLE_TYPE = 0x3040,
    EGL_OPENGL_BIT = 8,
    EGL_OPENGL_API = 0x30a2,
    EGL_NATIVE_VISUAL_ID = 0x302e,
    EGL_RED_SIZE = 0x3024,
    EGL_GREEN_SIZE = 0x3023,
    EGL_BLUE_SIZE = 0x3022,
    EGL_CONTEXT_MAJOR_VERSION = 0x3098,
    EGL_CONTEXT_MINOR_VERSION = 0x30fb,
    EGL_CONTEXT_OPENGL_PROFILE_MASK = 0x30fd,
    EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT = 1,
    EGL_CONTEXT_OPENGL_DEBUG = 0x31b0,
    EGL_DRAW = 0x3059,
    EGL_READ = 0x305a,
    EGL_PLATFORM_WAYLAND = 0x31d8,
    EGL_PLATFORM_X11 = 0x31d5,
    EGL_PLATFORM_SURFACELESS_MESA = 0x31dd
};
#define EGL_ENTRIES(X)                                                                             \
    X(void *, GetPlatformDisplay, (unsigned, void *, const intptr_t *))                            \
    X(unsigned, Initialize, (void *, int *, int *))                                                \
    X(unsigned, Terminate, (void *))                                                               \
    X(unsigned, ChooseConfig, (void *, const int *, void **, int, int *))                          \
    X(unsigned, GetConfigAttrib, (void *, void *, int, int *))                                     \
    X(unsigned, BindAPI, (unsigned))                                                               \
    X(unsigned, QueryAPI, (void))                                                                  \
    X(void *, CreateContext, (void *, void *, void *, const int *))                                \
    X(unsigned, DestroyContext, (void *, void *))                                                  \
    X(void *, CreatePlatformWindowSurface, (void *, void *, void *, const intptr_t *))             \
    X(unsigned, DestroySurface, (void *, void *))                                                  \
    X(void *, GetCurrentContext, (void))                                                           \
    X(void *, GetCurrentDisplay, (void))                                                           \
    X(void *, GetCurrentSurface, (int))                                                            \
    X(unsigned, MakeCurrent, (void *, void *, void *, void *))                                     \
    X(unsigned, SwapInterval, (void *, int))                                                       \
    X(unsigned, SwapBuffers, (void *, void *))

typedef struct shared_display
{
    struct shared_display *next;
    void *display;
    size_t users;
} shared_display;
static shared_display *displays;
static tb_mutex display_lock;
typedef struct egl_driver
{
#define FIELD(result, name, args) result(*name) args;
    EGL_ENTRIES(FIELD)
#undef FIELD
    tb_library *lib, *wayland;
    void *display, *config, *context, *surface, *wl_window;
    void *(*wl_create)(void *, int, int);
    void (*wl_resize)(void *, int, int, int, int);
    void (*wl_destroy)(void *);
} egl_driver;

static bool open_display(egl_driver *e, void *display)
{
    if (!display)
    {
        return false;
    }
    tb_mutex_lock(&display_lock);
    shared_display *entry = displays;
    while (entry && entry->display != display)
    {
        entry = entry->next;
    }
    if (!entry && e->Initialize(display, NULL, NULL))
    {
        entry = TB_NEW(shared_display);
        entry->display = display;
        entry->next = displays;
        displays = entry;
    }
    if (entry)
    {
        entry->users++;
        e->display = display;
    }
    tb_mutex_unlock(&display_lock);
    return e->display != NULL;
}
static void close_display(egl_driver *e)
{
    tb_mutex_lock(&display_lock);
    shared_display **slot = &displays;
    while ((*slot)->display != e->display)
    {
        slot = &(*slot)->next;
    }
    shared_display *const entry = *slot;
    if (--entry->users == 0)
    {
        (void)e->Terminate(e->display);
        *slot = entry->next;
        tb_free(entry);
    }
    tb_mutex_unlock(&display_lock);
}
static void egl_close(void *state)
{
    egl_driver *const e = (egl_driver *)state;
    if (e->context)
    {
        (void)e->DestroyContext(e->display, e->context);
    }
    if (e->display)
    {
        close_display(e);
    }
    tb_library_close(e->wayland);
    tb_library_close(e->lib);
    tb_free(e);
}

static bool egl_enter(void *state, tb_gl_current *saved)
{
    egl_driver *const e = (egl_driver *)state;
    saved->api = e->QueryAPI();
    if (!e->BindAPI(EGL_OPENGL_API))
    {
        return false;
    }
    saved->context = e->GetCurrentContext();
    saved->display = e->GetCurrentDisplay();
    saved->draw = (uintptr_t)e->GetCurrentSurface(EGL_DRAW);
    saved->read = (uintptr_t)e->GetCurrentSurface(EGL_READ);
    if (e->MakeCurrent(e->display, e->surface, e->surface, e->context))
    {
        return true;
    }
    (void)e->BindAPI(saved->api);
    return false;
}
static bool egl_leave(void *state, const tb_gl_current *saved)
{
    egl_driver *const e = (egl_driver *)state;
    const unsigned restored =
        e->MakeCurrent(saved->display ? saved->display : e->display, (void *)saved->draw,
                       (void *)saved->read, saved->context);
    return e->BindAPI(saved->api) && restored;
}
static void egl_detach(void *state)
{
    egl_driver *const e = (egl_driver *)state;
    if (e->surface)
    {
        (void)e->DestroySurface(e->display, e->surface);
    }
    if (e->wl_window)
    {
        e->wl_destroy(e->wl_window);
    }
    e->surface = NULL;
    e->wl_window = NULL;
}
static bool egl_attach(void *state, const tb_window_native *window, const tb_window_state *size)
{
    egl_driver *const e = (egl_driver *)state;
    unsigned long xid = (unsigned long)window->x11_window;
    void *native = &xid;
    if (window->backend == TB_WINDOW_BACKEND_WAYLAND)
    {
        e->wl_window =
            e->wl_create(window->window, (int)size->pixel_width, (int)size->pixel_height);
        native = e->wl_window;
    }
    if (native)
    {
        e->surface = e->CreatePlatformWindowSurface(e->display, e->config, native, NULL);
    }
    if (!e->surface)
    {
        egl_detach(e);
        return false;
    }
    return true;
}
static void egl_resize(void *state, const tb_window_state *size)
{
    egl_driver *const e = (egl_driver *)state;
    if (e->wl_window)
    {
        e->wl_resize(e->wl_window, (int)size->pixel_width, (int)size->pixel_height, 0, 0);
    }
}
static bool egl_interval(void *state, bool enabled)
{
    egl_driver *const e = (egl_driver *)state;
    return e->SwapInterval(e->display, enabled ? 1 : 0) != 0;
}
static bool egl_swap(void *state)
{
    egl_driver *const e = (egl_driver *)state;
    return e->SwapBuffers(e->display, e->surface) != 0;
}
static const linux_gl_ops egl_ops = {egl_close,  egl_enter,  egl_leave,    egl_attach,
                                     egl_detach, egl_resize, egl_interval, egl_swap};

static void *choose_config(egl_driver *e, const tb_window_native *native)
{
    const int attributes[] = {EGL_RENDERABLE_TYPE,
                              EGL_OPENGL_BIT,
                              EGL_SURFACE_TYPE,
                              native->system ? EGL_WINDOW_BIT : EGL_PBUFFER_BIT,
                              EGL_RED_SIZE,
                              8,
                              EGL_GREEN_SIZE,
                              8,
                              EGL_BLUE_SIZE,
                              8,
                              EGL_NONE};
    int count = 0;
    if (!e->ChooseConfig(e->display, attributes, NULL, 0, &count) || count <= 0)
    {
        return NULL;
    }
    void **const configs = (void **)tb_calloc((size_t)count, sizeof(*configs));
    void *chosen = NULL;
    if (e->ChooseConfig(e->display, attributes, configs, count, &count) && count > 0)
    {
        if (native->backend != TB_WINDOW_BACKEND_X11)
        {
            chosen = configs[0];
        }
        else
        {
            int screen = 0;
            const unsigned long visual = tb_linux_gl_visual(native->system, &screen);
            for (int i = 0; i < count; i++)
            {
                int id = 0;
                if (e->GetConfigAttrib(e->display, configs[i], EGL_NATIVE_VISUAL_ID, &id) &&
                    visual == (unsigned long)id && id)
                {
                    chosen = configs[i];
                    break;
                }
            }
        }
    }
    tb_free(configs);
    return chosen;
}
/* coverage-off: CI's llvmpipe makes a 4.1 core context; checked on the Pi */
/* Without a 4.1 core context, make the driver's default context for a
 * moment, current without a surface, to say which version it offers: the
 * Raspberry Pi's V3D, for one, stops at 3.1. */
static void describe_offered(egl_driver *e, tb_gl_context *ctx)
{
    void *context = NULL;
    void *display = NULL;
    void *draw = NULL;
    void *read = NULL;
    const int attributes[] = {EGL_NONE};
    void *const probe = e->CreateContext(e->display, e->config, NULL, attributes);
    const unsigned char *(*const string)(unsigned) =
        (const unsigned char *(*)(unsigned))tb_linux_gl_symbol(ctx->gl, "glGetString");
    if (!probe || !string)
    {
        goto done;
    }
    context = e->GetCurrentContext();
    display = e->GetCurrentDisplay();
    draw = e->GetCurrentSurface(EGL_DRAW);
    read = e->GetCurrentSurface(EGL_READ);
    if (e->MakeCurrent(e->display, NULL, NULL, probe))
    {
        const unsigned char *const version = string(GL_VERSION);
        const unsigned char *const renderer = string(GL_RENDERER);
        if (version && renderer)
        {
            (void)tb_fmt_buffer(ctx->offered, sizeof(ctx->offered), "%s on %s",
                                (const char *)version, (const char *)renderer);
        }
        (void)e->MakeCurrent(display ? display : e->display, draw, read, context);
    }
done:
    if (probe)
    {
        (void)e->DestroyContext(e->display, probe);
    }
}
/* coverage-on */

bool tb_linux_egl_open(tb_gl_context *ctx)
{
    const int minor_versions[] = {6, 1};
    unsigned platform = 0;
    unsigned previous = 0;
    egl_driver *const e = TB_NEW(egl_driver);
    if (!tb_linux_gl_library("libEGL.so.1", &e->lib))
    {
        goto failed;
    }
#define LOAD(result, name, args)                                                                   \
    e->name = (result(*) args)tb_linux_gl_symbol(e->lib, "egl" #name);                             \
    if (!e->name)                                                                                  \
        goto failed;
    EGL_ENTRIES(LOAD)
#undef LOAD
    platform = EGL_PLATFORM_SURFACELESS_MESA;
    if (ctx->native.backend == TB_WINDOW_BACKEND_WAYLAND)
    {
        platform = EGL_PLATFORM_WAYLAND;
        if (!tb_linux_gl_library("libwayland-egl.so.1", &e->wayland))
        {
            goto failed;
        }
        e->wl_create =
            (void *(*)(void *, int, int))tb_linux_gl_symbol(e->wayland, "wl_egl_window_create");
        e->wl_resize = (void (*)(void *, int, int, int, int))tb_linux_gl_symbol(
            e->wayland, "wl_egl_window_resize");
        e->wl_destroy = (void (*)(void *))tb_linux_gl_symbol(e->wayland, "wl_egl_window_destroy");
        if (!e->wl_create || !e->wl_resize || !e->wl_destroy)
        {
            goto failed;
        }
    }
    else if (ctx->native.backend == TB_WINDOW_BACKEND_X11)
    {
        platform = EGL_PLATFORM_X11;
    }
    if (!open_display(e, e->GetPlatformDisplay(platform, ctx->native.system, NULL)))
    {
        goto failed;
    }
    e->config = choose_config(e, &ctx->native);
    if (!e->config)
    {
        goto failed;
    }
    previous = e->QueryAPI();
    if (!e->BindAPI(EGL_OPENGL_API))
    {
        goto failed;
    }
    for (size_t i = 0; i < sizeof(minor_versions) / sizeof(minor_versions[0]) && !e->context; i++)
    {
        const int attributes[] = {EGL_CONTEXT_MAJOR_VERSION,
                                  4,
                                  EGL_CONTEXT_MINOR_VERSION,
                                  minor_versions[i],
                                  EGL_CONTEXT_OPENGL_PROFILE_MASK,
                                  EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
                                  EGL_CONTEXT_OPENGL_DEBUG,
                                  ctx->debug ? 1 : 0,
                                  EGL_NONE};
        e->context = e->CreateContext(e->display, e->config, NULL, attributes);
    }
    if (!e->context)
    {
        describe_offered(e, ctx);
    }
    if (!e->BindAPI(previous) || !e->context)
    {
        goto failed;
    }
    ctx->driver = e;
    ctx->ops = &egl_ops;
    return true;
failed:
    egl_close(e);
    return false;
}
