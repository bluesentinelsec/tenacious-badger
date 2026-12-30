/* Native WGL context. Staging uses a hidden drawable on the game's monitor.
 * A presentation child owns its pixel format independently of the DXGI swap
 * chain on the parent. Destroying the child hands the game window back. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "../opengl/gl_context.h"
#include "../opengl/gl_types.h"
#include "../rhi_backend.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/utf8.h"
#include "badger/window.h"

enum
{
    WGL_CONTEXT_MAJOR_VERSION_ARB = 0x2091,
    WGL_CONTEXT_MINOR_VERSION_ARB = 0x2092,
    WGL_CONTEXT_FLAGS_ARB = 0x2094,
    WGL_CONTEXT_DEBUG_BIT_ARB = 1,
    WGL_CONTEXT_PROFILE_MASK_ARB = 0x9126,
    WGL_CONTEXT_CORE_PROFILE_BIT_ARB = 1
};

typedef struct wgl_surface
{
    HWND window;
    HDC dc;
} wgl_surface;

struct tb_gl_context
{
    tb_library *gl, *gdi;
    HGLRC(WINAPI *create)(HDC);
    BOOL(WINAPI *destroy)(HGLRC);
    BOOL(WINAPI *make_current)(HDC, HGLRC);
    HGLRC(WINAPI *current)(void);
    HDC(WINAPI *current_dc)(void);
    PROC(WINAPI *proc)(LPCSTR);
    int(WINAPI *choose_format)(HDC, const PIXELFORMATDESCRIPTOR *);
    BOOL(WINAPI *set_format)(HDC, int, const PIXELFORMATDESCRIPTOR *);
    BOOL(WINAPI *swap)(HDC);
    BOOL(WINAPI *interval)(int);
    HINSTANCE instance;
    ATOM window_class;
    wgl_surface staging, drawable;
    int format;
    HGLRC core;
    bool software, debug;
};

/* A standalone WGL driver can be selected by absolute path for driver
 * diagnostics. The default system dispatcher uses GDI's pixel-format API. */
static bool load_driver(tb_gl_context *ctx, tb_library_error *why)
{
    const wchar_t variable[] = L"TB_OPENGL_DRIVER";
    const DWORD capacity = GetEnvironmentVariableW(variable, NULL, 0);
    tb_library_result loaded = TB_LIBRARY_OK;
    if (capacity)
    {
        wchar_t *const wide = (wchar_t *)tb_calloc(capacity, sizeof(*wide));
        const DWORD length = GetEnvironmentVariableW(variable, wide, capacity);
        size_t bytes = 0;
        char *path = NULL;
        if (length && length < capacity &&
            tb_utf8_from_utf16((const uint16_t *)wide, length, NULL, 0, &bytes))
        {
            path = (char *)tb_calloc(bytes + 1, 1);
            (void)tb_utf8_from_utf16((const uint16_t *)wide, length, path, bytes, &bytes);
        }
        loaded = tb_library_open(path ? path : "", TB_LIBRARY_SEARCH_PATH, &ctx->gl, why);
        tb_free(path);
        tb_free(wide);
    }
    else
    {
        loaded = tb_library_open("gdi32.dll", TB_LIBRARY_SEARCH_SYSTEM, &ctx->gdi, why);
        if (loaded == TB_LIBRARY_OK)
        {
            loaded = tb_library_open("opengl32.dll", TB_LIBRARY_SEARCH_SYSTEM, &ctx->gl, why);
        }
    }
    if (loaded != TB_LIBRARY_OK)
    {
        return false;
    }
    const tb_library_binding context[] = {
        {"wglCreateContext", (tb_library_function *)&ctx->create, true},
        {"wglDeleteContext", (tb_library_function *)&ctx->destroy, true},
        {"wglMakeCurrent", (tb_library_function *)&ctx->make_current, true},
        {"wglGetCurrentContext", (tb_library_function *)&ctx->current, true},
        {"wglGetCurrentDC", (tb_library_function *)&ctx->current_dc, true},
        {"wglGetProcAddress", (tb_library_function *)&ctx->proc, true}};
    const tb_library_binding presentation[] = {
        {ctx->gdi ? "ChoosePixelFormat" : "wglChoosePixelFormat",
         (tb_library_function *)&ctx->choose_format, true},
        {ctx->gdi ? "SetPixelFormat" : "wglSetPixelFormat", (tb_library_function *)&ctx->set_format,
         true},
        {ctx->gdi ? "SwapBuffers" : "wglSwapBuffers", (tb_library_function *)&ctx->swap, true}};
    return tb_library_bind(ctx->gl, context, sizeof(context) / sizeof(context[0]), why) ==
               TB_LIBRARY_OK &&
           tb_library_bind(ctx->gdi ? ctx->gdi : ctx->gl, presentation,
                           sizeof(presentation) / sizeof(presentation[0]), why) == TB_LIBRARY_OK;
}

static bool register_class(tb_gl_context *ctx)
{
    char label[64] = {0};
    wchar_t name[64] = {0};
    size_t units = 0;
    const size_t length = tb_fmt_buffer(label, sizeof(label), "TenaciousBadgerWGL%p", (void *)ctx);
    (void)tb_utf8_to_utf16(label, length, (uint16_t *)name, 63, &units);
    ctx->instance = GetModuleHandleW(NULL);
    const WNDCLASSW cls = {.style = CS_OWNDC,
                           .lpfnWndProc = DefWindowProcW,
                           .hInstance = ctx->instance,
                           .lpszClassName = name};
    ctx->window_class = RegisterClassW(&cls);
    return ctx->window_class != 0;
}

static void close_surface(wgl_surface *surface)
{
    if (surface->dc)
    {
        (void)ReleaseDC(surface->window, surface->dc);
    }
    if (surface->window)
    {
        (void)DestroyWindow(surface->window);
    }
    *surface = TB_LITERAL(wgl_surface){0};
}

static bool open_surface(tb_gl_context *ctx, HWND parent, POINT origin, wgl_surface *surface)
{
    const PIXELFORMATDESCRIPTOR desc = {.nSize = sizeof(desc),
                                        .nVersion = 1,
                                        .dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL |
                                                   PFD_DOUBLEBUFFER,
                                        .iPixelType = PFD_TYPE_RGBA,
                                        .cColorBits = 32,
                                        .cAlphaBits = 8};
    const DWORD style = (parent ? WS_CHILD : WS_POPUP) | WS_DISABLED | WS_CLIPSIBLINGS;
    surface->window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_NOPARENTNOTIFY,
                                      (LPCWSTR)(ULONG_PTR)ctx->window_class, L"", style, origin.x,
                                      origin.y, 8, 8, parent, NULL, ctx->instance, NULL);
    if (surface->window)
    {
        surface->dc = GetDC(surface->window);
    }
    if (surface->dc && !ctx->format)
    {
        ctx->format = ctx->choose_format(surface->dc, &desc);
    }
    if (surface->dc && ctx->format && ctx->set_format(surface->dc, ctx->format, &desc))
    {
        return true;
    }
    close_surface(surface);
    return false;
}

static tb_library_function extension(tb_gl_context *ctx, const char *name)
{
    const PROC proc = ctx->proc(name);
    /* Some ICDs return these sentinel values for unsupported entry points. */
    const uintptr_t value = (uintptr_t)proc;
    return value > 3 && value != UINTPTR_MAX ? (tb_library_function)proc : NULL;
}

static tb_gl_current current(tb_gl_context *ctx)
{
    return TB_LITERAL(tb_gl_current){.context = ctx->current(), .display = ctx->current_dc()};
}

tb_rhi_result tb_gl_context_leave(tb_gl_context *ctx, const tb_gl_current *saved,
                                  tb_rhi_error *error)
{
    return ctx->make_current((HDC)saved->display, (HGLRC)saved->context)
               ? TB_RHI_OK
               : tb_rhi_fail(error, TB_RHI_SYSTEM_ERROR, "WGL: restoring current context (%lu)",
                             GetLastError());
}

tb_rhi_result tb_gl_context_enter(tb_gl_context *ctx, tb_gl_current *saved, tb_rhi_error *error)
{
    *saved = current(ctx);
    if (!ctx->make_current(ctx->drawable.dc ? ctx->drawable.dc : ctx->staging.dc, ctx->core))
    {
        const DWORD code = GetLastError();
        /* A failed wglMakeCurrent can unbind the calling thread. */
        if (tb_gl_context_leave(ctx, saved, error) != TB_RHI_OK)
        {
            return TB_RHI_SYSTEM_ERROR;
        }
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "WGL: binding drawable (%lu)", code);
    }
    return TB_RHI_OK;
}

static HGLRC create_core(tb_gl_context *ctx)
{
    typedef HGLRC(WINAPI * create_attribs)(HDC, HGLRC, const int *);
    const create_attribs create = (create_attribs)extension(ctx, "wglCreateContextAttribsARB");
    const int minor_versions[] = {6, 1};
    for (size_t i = 0; create && i < sizeof(minor_versions) / sizeof(minor_versions[0]); ++i)
    {
        const int attributes[] = {WGL_CONTEXT_MAJOR_VERSION_ARB,
                                  4,
                                  WGL_CONTEXT_MINOR_VERSION_ARB,
                                  minor_versions[i],
                                  WGL_CONTEXT_PROFILE_MASK_ARB,
                                  WGL_CONTEXT_CORE_PROFILE_BIT_ARB,
                                  WGL_CONTEXT_FLAGS_ARB,
                                  ctx->debug ? WGL_CONTEXT_DEBUG_BIT_ARB : 0,
                                  0};
        HGLRC const core = create(ctx->staging.dc, NULL, attributes);
        if (core)
        {
            return core;
        }
    }
    return NULL;
}

static tb_rhi_result bootstrap(tb_gl_context *ctx, tb_rhi_error *error)
{
    const tb_gl_current saved = current(ctx);
    HGLRC const legacy = ctx->create(ctx->staging.dc);
    if (!legacy)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "WGL: creating bootstrap context (%lu)",
                           GetLastError());
    }
    tb_rhi_result result = TB_RHI_UNAVAILABLE;
    if (ctx->make_current(ctx->staging.dc, legacy))
    {
        ctx->core = create_core(ctx);
    }
    if (ctx->core && ctx->make_current(ctx->staging.dc, ctx->core))
    {
        tb_library_function symbol = NULL;
        if (tb_library_find_function(ctx->gl, "glGetString", &symbol, NULL) == TB_LIBRARY_OK)
        {
            const char *(WINAPI * get_string)(unsigned) = (const char *(WINAPI *)(unsigned))symbol;
            const char *const renderer = get_string(GL_RENDERER);
            ctx->software =
                renderer && (tb_str_find(renderer, 0, TB_STR_END, "llvmpipe") != TB_STR_NOT_FOUND ||
                             tb_str_find(renderer, 0, TB_STR_END, "softpipe") != TB_STR_NOT_FOUND ||
                             tb_str_find(renderer, 0, TB_STR_END,
                                         "Microsoft Basic Render Driver") != TB_STR_NOT_FOUND);
            ctx->interval = (BOOL(WINAPI *)(int))extension(ctx, "wglSwapIntervalEXT");
            result = TB_RHI_OK;
        }
    }
    if (result != TB_RHI_OK)
    {
        (void)tb_rhi_fail(error, result,
                          "WGL: a desktop OpenGL 4.1 core driver is required; use --renderer=auto");
    }
    if (tb_gl_context_leave(ctx, &saved, error) != TB_RHI_OK)
    {
        result = TB_RHI_SYSTEM_ERROR;
    }
    (void)ctx->destroy(legacy);
    return result;
}

tb_rhi_result tb_gl_context_open(tb_window *window, bool debug, tb_gl_context **out,
                                 tb_rhi_error *error)
{
    *out = NULL;
    POINT origin = {0};
    if (window)
    {
        tb_window_native native = TB_ZERO;
        tb_window_native_of(window, &native);
        if (native.backend != TB_WINDOW_BACKEND_WIN32 || !native.window ||
            !ClientToScreen((HWND)native.window, &origin))
        {
            return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "WGL: no Win32 display for this window");
        }
    }
    tb_gl_context *const ctx = TB_NEW(tb_gl_context);
    ctx->debug = debug;
    tb_library_error why = TB_LIBRARY_ERROR_INIT;
    tb_rhi_result result = TB_RHI_OK;
    if (!load_driver(ctx, &why))
    {
        result = tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "WGL: %s", why.message);
    }
    else if (!register_class(ctx) || !open_surface(ctx, NULL, origin, &ctx->staging))
    {
        result = tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "WGL: creating staging drawable (%lu)",
                             GetLastError());
    }
    else
    {
        result = bootstrap(ctx, error);
    }
    if (result != TB_RHI_OK)
    {
        tb_gl_context_close(ctx);
        return result;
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
    if (ctx)
    {
        if (ctx->core)
        {
            (void)ctx->destroy(ctx->core);
        }
        tb_gl_context_detach(ctx);
        close_surface(&ctx->staging);
        if (ctx->window_class)
        {
            (void)UnregisterClassW((LPCWSTR)(ULONG_PTR)ctx->window_class, ctx->instance);
        }
        tb_library_close(ctx->gl);
        tb_library_close(ctx->gdi);
        tb_free(ctx);
    }
}

tb_rhi_result tb_gl_context_bind(tb_gl_context *ctx, const tb_library_binding *bindings,
                                 size_t count, tb_rhi_error *error)
{
    tb_gl_current saved = {0};
    tb_rhi_result result = tb_gl_context_enter(ctx, &saved, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    for (size_t i = 0; i < count; i++)
    {
        const tb_library_binding *const slot = &bindings[i];
        if (tb_library_find_function(ctx->gl, slot->name, slot->function, NULL) != TB_LIBRARY_OK)
        {
            *slot->function = extension(ctx, slot->name);
        }
        if (!*slot->function && slot->required)
        {
            result = tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "WGL: missing %s", slot->name);
        }
    }
    return tb_gl_context_leave(ctx, &saved, error) == TB_RHI_OK ? result : TB_RHI_SYSTEM_ERROR;
}

tb_rhi_result tb_gl_context_attach(tb_gl_context *ctx, tb_window *window, tb_rhi_error *error)
{
    tb_window_native native = TB_ZERO;
    tb_window_native_of(window, &native);
    if (ctx->drawable.window || native.backend != TB_WINDOW_BACKEND_WIN32 || !native.window ||
        !open_surface(ctx, (HWND)native.window, TB_LITERAL(POINT){0}, &ctx->drawable))
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "WGL: cannot attach this game window");
    }
    tb_gl_current saved = {0};
    tb_rhi_result result = tb_gl_context_enter(ctx, &saved, error);
    if (result == TB_RHI_OK)
    {
        result = tb_gl_context_leave(ctx, &saved, error);
    }
    if (result == TB_RHI_OK)
    {
        result = tb_gl_context_update(ctx, error);
    }
    if (result != TB_RHI_OK)
    {
        tb_gl_context_detach(ctx);
    }
    return result;
}

tb_rhi_result tb_gl_context_update(tb_gl_context *ctx, tb_rhi_error *error)
{
    RECT client = {0};
    if (!ctx->drawable.window || !GetClientRect(GetParent(ctx->drawable.window), &client) ||
        !SetWindowPos(ctx->drawable.window, HWND_TOP, 0, 0, client.right, client.bottom,
                      SWP_NOACTIVATE | SWP_SHOWWINDOW))
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "WGL: no drawable to resize");
    }
    return TB_RHI_OK;
}

void tb_gl_context_detach(tb_gl_context *ctx)
{
    close_surface(&ctx->drawable);
}

tb_rhi_result tb_gl_context_vsync(tb_gl_context *ctx, bool enabled, tb_rhi_error *error)
{
    tb_gl_current saved = {0};
    tb_rhi_result result = tb_gl_context_enter(ctx, &saved, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    if (ctx->interval && !ctx->interval(enabled ? 1 : 0))
    {
        result = tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "WGL: could not set the swap interval");
    }
    return tb_gl_context_leave(ctx, &saved, error) == TB_RHI_OK ? result : TB_RHI_SYSTEM_ERROR;
}

tb_rhi_result tb_gl_context_present(tb_gl_context *ctx, tb_rhi_error *error)
{
    return ctx->drawable.dc && ctx->swap(ctx->drawable.dc)
               ? TB_RHI_OK
               : tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "WGL: could not swap the window buffers");
}
