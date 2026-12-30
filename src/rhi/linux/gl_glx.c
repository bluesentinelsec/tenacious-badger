/* GLX 1.3 fallback for X servers which cannot provide desktop EGL.
 * Keep an offscreen pbuffer for staging before the game window is attached.
 * Prefer a 4.6 core context and run the shared raster path down to 4.1. */
#include "../../platform/linux/window_linux.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "gl_linux.h"
enum
{
    GLX_DOUBLEBUFFER = 5,
    GLX_RED_SIZE = 8,
    GLX_GREEN_SIZE = 9,
    GLX_BLUE_SIZE = 10,
    GLX_VISUAL_ID = 0x800b,
    GLX_DRAWABLE_TYPE = 0x8010,
    GLX_RENDER_TYPE = 0x8011,
    GLX_RGBA_TYPE = 0x8014,
    GLX_RGBA_BIT = 1,
    GLX_WINDOW_BIT = 1,
    GLX_PBUFFER_BIT = 4,
    GLX_PBUFFER_WIDTH = 0x8041,
    GLX_CONTEXT_MAJOR_VERSION_ARB = 0x2091,
    GLX_CONTEXT_MINOR_VERSION_ARB = 0x2092,
    GLX_CONTEXT_PROFILE_MASK_ARB = 0x9126,
    GLX_CONTEXT_CORE_PROFILE_BIT_ARB = 1,
    GLX_CONTEXT_FLAGS_ARB = 0x2094,
    GLX_CONTEXT_DEBUG_BIT_ARB = 1,
    GLX_PBUFFER_HEIGHT = 0x8040
};
#define GLX_ENTRIES(X)                                                                             \
    X(int, QueryVersion, (void *, int *, int *))                                                   \
    X(void **, ChooseFBConfig, (void *, int, const int *, int *))                                  \
    X(int, GetFBConfigAttrib, (void *, void *, int, int *))                                        \
    X(void *, CreateNewContext, (void *, void *, int, void *, int))                                \
    X(void, DestroyContext, (void *, void *))                                                      \
    X(unsigned long, CreateWindow, (void *, void *, unsigned long, const int *))                   \
    X(void, DestroyWindow, (void *, unsigned long))                                                \
    X(unsigned long, CreatePbuffer, (void *, void *, const int *))                                 \
    X(void, DestroyPbuffer, (void *, unsigned long))                                               \
    X(void *, GetCurrentContext, (void))                                                           \
    X(void *, GetCurrentDisplay, (void))                                                           \
    X(unsigned long, GetCurrentDrawable, (void))                                                   \
    X(unsigned long, GetCurrentReadDrawable, (void))                                               \
    X(int, MakeContextCurrent, (void *, unsigned long, unsigned long, void *))                     \
    X(void, SwapBuffers, (void *, unsigned long))                                                  \
    X(const char *, QueryExtensionsString, (void *, int))                                          \
    X(tb_library_function, GetProcAddressARB, (const unsigned char *))

typedef struct glx_driver
{
#define FIELD(result, name, args) result(*name) args;
    GLX_ENTRIES(FIELD)
#undef FIELD
    tb_library *lib, *x11;
    void *display, *context, *config;
    unsigned long pbuffer, window;
    void (*swap_ext)(void *, unsigned long, int);
    int (*swap_mesa)(unsigned);
} glx_driver;

static void glx_close(void *state)
{
    glx_driver *const x = (glx_driver *)state;
    if (x->context)
    {
        x->DestroyContext(x->display, x->context);
    }
    if (x->pbuffer)
    {
        x->DestroyPbuffer(x->display, x->pbuffer);
    }
    tb_library_close(x->x11);
    /* The display owns the GLX library until XCloseDisplay returns. */
    tb_free(x);
}
static bool glx_enter(void *state, tb_gl_current *saved)
{
    glx_driver *const x = (glx_driver *)state;
    saved->context = x->GetCurrentContext();
    saved->display = x->GetCurrentDisplay();
    saved->draw = x->GetCurrentDrawable();
    saved->read = x->GetCurrentReadDrawable();
    const unsigned long drawable = x->window ? x->window : x->pbuffer;
    return x->MakeContextCurrent(x->display, drawable, drawable, x->context) != 0;
}
static bool glx_leave(void *state, const tb_gl_current *saved)
{
    glx_driver *const x = (glx_driver *)state;
    return x->MakeContextCurrent(saved->display ? saved->display : x->display, saved->draw,
                                 saved->read, saved->context) != 0;
}
static bool glx_attach(void *state, const tb_window_native *window, const tb_window_state *size)
{
    (void)size;
    glx_driver *const x = (glx_driver *)state;
    x->window = x->CreateWindow(x->display, x->config, (unsigned long)window->x11_window, NULL);
    return x->window != 0;
}
static void glx_detach(void *state)
{
    glx_driver *const x = (glx_driver *)state;
    x->DestroyWindow(x->display, x->window);
    x->window = 0;
}
static void glx_resize(void *state, const tb_window_state *size)
{
    (void)state;
    (void)size;
}
static bool glx_interval(void *state, bool enabled)
{
    glx_driver *const x = (glx_driver *)state;
    if (x->swap_ext)
    {
        x->swap_ext(x->display, x->window, enabled ? 1 : 0);
    }
    else if (x->swap_mesa)
    {
        return x->swap_mesa(enabled ? 1u : 0u) == 0;
    }
    /* Without a swap-control extension the server owns presentation pacing. */
    return true;
}
static bool glx_swap(void *state)
{
    glx_driver *const x = (glx_driver *)state;
    x->SwapBuffers(x->display, x->window);
    return true;
}
static const linux_gl_ops glx_ops = {glx_close,  glx_enter,  glx_leave,    glx_attach,
                                     glx_detach, glx_resize, glx_interval, glx_swap};

static bool glx_extension(const char *extensions, const char *name)
{
    if (!extensions)
    {
        return false;
    }
    const size_t length = tb_str_length(name);
    size_t at = 0;
    while ((at = tb_str_find(extensions, at, TB_STR_END, name)) != TB_STR_NOT_FOUND)
    {
        if ((!at || extensions[at - 1] == ' ') &&
            (extensions[at + length] == ' ' || !extensions[at + length]))
        {
            return true;
        }
        at += length;
    }
    return false;
}

static void *glx_context(glx_driver *x, const char *extensions, bool debug)
{
    if (glx_extension(extensions, "GLX_ARB_create_context_profile"))
    {
        typedef void *(*create_context)(void *, void *, void *, int, const int *);
        const create_context create = (create_context)x->GetProcAddressARB(
            (const unsigned char *)"glXCreateContextAttribsARB");
        const int minor_versions[] = {6, 1};
        for (size_t i = 0; create && i < sizeof(minor_versions) / sizeof(minor_versions[0]); i++)
        {
            const int attributes[] = {GLX_CONTEXT_MAJOR_VERSION_ARB,
                                      4,
                                      GLX_CONTEXT_MINOR_VERSION_ARB,
                                      minor_versions[i],
                                      GLX_CONTEXT_PROFILE_MASK_ARB,
                                      GLX_CONTEXT_CORE_PROFILE_BIT_ARB,
                                      GLX_CONTEXT_FLAGS_ARB,
                                      debug ? GLX_CONTEXT_DEBUG_BIT_ARB : 0,
                                      0};
            void *const context = create(x->display, x->config, NULL, 1, attributes);
            if (context)
            {
                return context;
            }
        }
    }
    /* An older GLX transport can still expose modern desktop GL. The device
     * verifies the actual version before loading the shared raster backend. */
    return x->CreateNewContext(x->display, x->config, GLX_RGBA_TYPE, NULL, 1);
}

bool tb_linux_glx_open(tb_gl_context *ctx, tb_window *window)
{
    const int attributes[] = {GLX_DRAWABLE_TYPE,
                              GLX_WINDOW_BIT | GLX_PBUFFER_BIT,
                              GLX_RENDER_TYPE,
                              GLX_RGBA_BIT,
                              GLX_DOUBLEBUFFER,
                              1,
                              GLX_RED_SIZE,
                              8,
                              GLX_GREEN_SIZE,
                              8,
                              GLX_BLUE_SIZE,
                              8,
                              0};
    int (*xfree)(void *) = NULL;
    void **configs = NULL;
    const char *ext = NULL;
    unsigned long visual = 0;
    int major = 0;
    int minor = 0;
    int screen = 0;
    int count = 0;
    glx_driver *const x = TB_NEW(glx_driver);
    x->display = ctx->native.system;
    x->lib = tb_x11_glx_library(window);
    if (!x->lib || !tb_linux_gl_library("libX11.so.6", &x->x11))
    {
        goto failed;
    }
#define LOAD(result, name, args)                                                                   \
    x->name = (result(*) args)tb_linux_gl_symbol(x->lib, "glX" #name);                             \
    if (!x->name)                                                                                  \
        goto failed;
    GLX_ENTRIES(LOAD)
#undef LOAD
    xfree = (int (*)(void *))tb_linux_gl_symbol(x->x11, "XFree");
    visual = tb_linux_gl_visual(x->display, &screen);
    if (!xfree || !visual || !x->QueryVersion(x->display, &major, &minor) || major < 1 ||
        (major == 1 && minor < 3))
    {
        goto failed;
    }
    ext = x->QueryExtensionsString(x->display, screen);
    configs = x->ChooseFBConfig(x->display, screen, attributes, &count);
    if (!configs)
    {
        goto failed;
    }
    for (int i = 0; i < count; i++)
    {
        int id = 0;
        if (x->GetFBConfigAttrib(x->display, configs[i], GLX_VISUAL_ID, &id) == 0 &&
            visual == (unsigned long)id)
        {
            x->config = configs[i];
            x->context = glx_context(x, ext, ctx->debug);
            const int offscreen[] = {GLX_PBUFFER_WIDTH, 1, GLX_PBUFFER_HEIGHT, 1, 0};
            if (x->context)
            {
                x->pbuffer = x->CreatePbuffer(x->display, configs[i], offscreen);
            }
            break;
        }
    }
    (void)xfree(configs);
    if (!x->context || !x->pbuffer)
    {
        goto failed;
    }
    if (glx_extension(ext, "GLX_EXT_swap_control"))
    {
        x->swap_ext = (void (*)(void *, unsigned long, int))x->GetProcAddressARB(
            (const unsigned char *)"glXSwapIntervalEXT");
    }
    if (glx_extension(ext, "GLX_MESA_swap_control"))
    {
        x->swap_mesa =
            (int (*)(unsigned))x->GetProcAddressARB((const unsigned char *)"glXSwapIntervalMESA");
    }
    ctx->driver = x;
    ctx->ops = &glx_ops;
    return true;
failed:
    glx_close(x);
    return false;
}
