/* MetalFX's temporal scaler, Apple's, as an upscaler. The framework is part of
 * macOS: it is loaded when it is first asked about, and spoken to through the
 * Objective-C runtime, as the Metal backend speaks to Metal. */
#include "badger/upscaler.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/library.h"
#include "badger/memory.h"
#include "badger/rhi_native.h"

#include <math.h>
#include <string.h>

/* MTLPixelFormat values of what a tb_upscaler_frame holds. */
#define TB_METALFX_RGBA16_FLOAT 115ul
#define TB_METALFX_RG16_FLOAT 65ul
#define TB_METALFX_DEPTH32_FLOAT 252ul

/* The most a scaler enlarges each way on macOS 13, which cannot be asked. */
#define TB_METALFX_MAX_SCALE 2.0f

/* The Objective-C runtime and the framework. */
typedef struct tb_metalfx_library
{
    tb_library *objc;
    tb_library *framework;
    void *(*get_class)(const char *);
    void *(*selector)(const char *);
    tb_library_function send;
    void *(*pool_push)(void);
    void (*pool_pop)(void *);
    void *descriptor; /* the class MTLFXTemporalScalerDescriptor */
} tb_metalfx_library;

typedef struct tb_metalfx
{
    tb_metalfx_library library;
    tb_rhi_device *device;
    void *gpu;       /* the device's id<MTLDevice>, borrowed */
    float max_scale; /* the most it enlarges each way */
    void *scaler;    /* id<MTLFXTemporalScaler>, owned; NULL before the first frame */
    uint32_t render_width;
    uint32_t render_height;
    uint32_t output_width;
    uint32_t output_height;
} tb_metalfx;

/* objc_msgSend must be called as the method it reaches is declared. */
#define TB_METALFX_METHOD(library, result, ...)                                                    \
    ((result (*)(void *, void *, __VA_ARGS__))(library)->send)

static void *tb_metalfx_get(const tb_metalfx_library *library, void *object, const char *method)
{
    return ((void *(*)(void *, void *))library->send)(object, library->selector(method));
}

static unsigned long tb_metalfx_count(const tb_metalfx_library *library, void *object,
                                      const char *method)
{
    return ((unsigned long (*)(void *, void *))library->send)(object, library->selector(method));
}

static void tb_metalfx_set(const tb_metalfx_library *library, void *object, const char *method,
                           void *value)
{
    TB_METALFX_METHOD(library, void, void *)(object, library->selector(method), value);
}

static void tb_metalfx_set_count(const tb_metalfx_library *library, void *object,
                                 const char *method, unsigned long value)
{
    TB_METALFX_METHOD(library, void, unsigned long)(object, library->selector(method), value);
}

static void tb_metalfx_set_real(const tb_metalfx_library *library, void *object, const char *method,
                                float value)
{
    TB_METALFX_METHOD(library, void, float)(object, library->selector(method), value);
}

static void tb_metalfx_set_flag(const tb_metalfx_library *library, void *object, const char *method,
                                bool value)
{
    TB_METALFX_METHOD(library, void, bool)(object, library->selector(method), value);
}

/* ---------------------------------------------------------------------------
 * Starting and stopping.
 * ------------------------------------------------------------------------- */

static void tb_metalfx_unload(tb_metalfx_library *library)
{
    tb_library_close(library->framework);
    tb_library_close(library->objc);
    *library = (tb_metalfx_library){0};
}

static bool tb_metalfx_load(tb_metalfx_library *library, tb_upscaler_error *error)
{
    tb_library_function functions[5] = {0};
    const tb_library_binding runtime[] = {{"objc_getClass", &functions[0], true},
                                          {"sel_registerName", &functions[1], true},
                                          {"objc_msgSend", &functions[2], true},
                                          {"objc_autoreleasePoolPush", &functions[3], true},
                                          {"objc_autoreleasePoolPop", &functions[4], true}};
    tb_library_error load = TB_LIBRARY_ERROR_INIT;

    *library = (tb_metalfx_library){0};
    if (tb_library_open("libobjc.A.dylib", TB_LIBRARY_SEARCH_SYSTEM, &library->objc, &load) !=
            TB_LIBRARY_OK ||
        tb_library_bind(library->objc, runtime, sizeof(runtime) / sizeof(runtime[0]), &load) !=
            TB_LIBRARY_OK ||
        tb_library_open("MetalFX.framework/MetalFX", TB_LIBRARY_SEARCH_SYSTEM, &library->framework,
                        &load) != TB_LIBRARY_OK)
    {
        /* coverage-off: every macOS the engine runs on has them */
        (void)tb_fmt_buffer(error->message, sizeof(error->message),
                            "MetalFX is part of macOS 13 and later: %s", load.message);
        tb_metalfx_unload(library);
        return false;
        /* coverage-on */
    }
    memcpy(&library->get_class, &functions[0], sizeof(library->get_class));
    memcpy(&library->selector, &functions[1], sizeof(library->selector));
    library->send = functions[2];
    memcpy(&library->pool_push, &functions[3], sizeof(library->pool_push));
    memcpy(&library->pool_pop, &functions[4], sizeof(library->pool_pop));
    library->descriptor = library->get_class("MTLFXTemporalScalerDescriptor");
    return true;
}

/* Load the framework and find whether it runs on a device; false, with
 * nothing loaded, where it does not. */
static bool tb_metalfx_open(tb_rhi_device *device, tb_metalfx_library *library, void **gpu,
                            tb_upscaler_error *error)
{
    tb_rhi_device_info info = TB_ZERO;
    tb_rhi_native_device native = {0};

    *library = (tb_metalfx_library){0};
    tb_rhi_device_info_of(device, &info);
    if (info.backend != TB_RHI_BACKEND_METAL || !tb_rhi_native_device_of(device, &native))
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message),
                            "Apple MetalFX runs on macOS, through Metal");
        return false;
    }
    if (!tb_metalfx_load(library, error))
    {
        return false;
    }
    if (library->descriptor == NULL ||
        !TB_METALFX_METHOD(library, bool, void *)(
            library->descriptor, library->selector("supportsDevice:"), native.device))
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message),
                            "Apple MetalFX's temporal scaler does not run on %s", info.adapter);
        tb_metalfx_unload(library);
        return false;
    }
    *gpu = native.device;
    return true;
}

static bool tb_metalfx_available(tb_rhi_device *device, tb_upscaler_error *error)
{
    tb_metalfx_library library = {0};
    void *gpu = NULL;

    if (!tb_metalfx_open(device, &library, &gpu, error))
    {
        return false;
    }
    tb_metalfx_unload(&library);
    return true;
}

/* The most a scaler enlarges each way on a GPU. */
static float tb_metalfx_max_scale(const tb_metalfx_library *library, void *gpu)
{
    void *const ask = library->selector("supportedInputContentMaxScaleForDevice:");

    if (!TB_METALFX_METHOD(library, bool, void *)(library->descriptor,
                                                  library->selector("respondsToSelector:"), ask))
    {
        return TB_METALFX_MAX_SCALE; /* coverage-off: macOS 13 alone */ /* coverage-on */
    }
    return TB_METALFX_METHOD(library, float, void *)(library->descriptor, ask, gpu);
}

static void tb_metalfx_release_scaler(tb_metalfx *metalfx)
{
    if (metalfx->scaler != NULL)
    {
        /* What the GPU still runs keeps what it needs of it. */
        (void)tb_metalfx_get(&metalfx->library, metalfx->scaler, "release");
        metalfx->scaler = NULL;
    }
}

static void tb_metalfx_destroy(void *state)
{
    tb_metalfx *const metalfx = (tb_metalfx *)state;
    void *const pool = metalfx->library.pool_push();

    tb_metalfx_release_scaler(metalfx);
    metalfx->library.pool_pop(pool);
    tb_metalfx_unload(&metalfx->library);
    tb_free(metalfx);
}

static bool tb_metalfx_create(tb_rhi_device *device, struct tb_log *log, void **state,
                              tb_upscaler_error *error)
{
    tb_metalfx_library library = {0};
    void *gpu = NULL;

    (void)log;
    *state = NULL;
    if (!tb_metalfx_open(device, &library, &gpu, error))
    {
        return false;
    }
    tb_metalfx *const metalfx = (tb_metalfx *)tb_calloc(1, sizeof(*metalfx));
    metalfx->library = library;
    metalfx->device = device;
    metalfx->gpu = gpu;
    metalfx->max_scale = tb_metalfx_max_scale(&library, gpu);
    *state = metalfx;
    return true;
}

/* ---------------------------------------------------------------------------
 * A frame.
 * ------------------------------------------------------------------------- */

static bool tb_metalfx_render_size(void *state, tb_upscaler_mode mode, uint32_t output_width,
                                   uint32_t output_height, uint32_t *width, uint32_t *height)
{
    static const float scales[TB_UPSCALER_MODE_COUNT] = {[TB_UPSCALER_MODE_NATIVE] = 1.0f,
                                                         [TB_UPSCALER_MODE_QUALITY] = 1.5f,
                                                         [TB_UPSCALER_MODE_BALANCED] = 1.7f,
                                                         [TB_UPSCALER_MODE_PERFORMANCE] = 2.0f,
                                                         [TB_UPSCALER_MODE_ULTRA_PERFORMANCE] =
                                                             3.0f};
    const tb_metalfx *const metalfx = (const tb_metalfx *)state;

    TB_ASSERT((size_t)mode < TB_UPSCALER_MODE_COUNT);
    const float scale = scales[mode] < metalfx->max_scale ? scales[mode] : metalfx->max_scale;
    /* Rounded up, so that no side is enlarged by more than the scaler can. */
    *width = (uint32_t)ceilf((float)output_width / scale);
    *height = (uint32_t)ceilf((float)output_height / scale);
    return *width != 0 && *height != 0;
}

/* Make the scaler of a frame's sizes, if the one there is is of others. */
static bool tb_metalfx_fit(tb_metalfx *metalfx, const tb_upscaler_frame *frame,
                           tb_upscaler_error *error)
{
    const tb_metalfx_library *const library = &metalfx->library;

    if (metalfx->scaler != NULL && metalfx->render_width == frame->render_width &&
        metalfx->render_height == frame->render_height &&
        metalfx->output_width == frame->output_width &&
        metalfx->output_height == frame->output_height)
    {
        return true;
    }
    tb_metalfx_release_scaler(metalfx);
    void *const desc = tb_metalfx_get(library, library->descriptor, "new");
    tb_metalfx_set_count(library, desc, "setColorTextureFormat:", TB_METALFX_RGBA16_FLOAT);
    tb_metalfx_set_count(library, desc, "setDepthTextureFormat:", TB_METALFX_DEPTH32_FLOAT);
    tb_metalfx_set_count(library, desc, "setMotionTextureFormat:", TB_METALFX_RG16_FLOAT);
    tb_metalfx_set_count(library, desc, "setOutputTextureFormat:", TB_METALFX_RGBA16_FLOAT);
    tb_metalfx_set_count(library, desc, "setInputWidth:", frame->render_width);
    tb_metalfx_set_count(library, desc, "setInputHeight:", frame->render_height);
    tb_metalfx_set_count(library, desc, "setOutputWidth:", frame->output_width);
    tb_metalfx_set_count(library, desc, "setOutputHeight:", frame->output_height);
    /* The scene's light has no upper limit, and nothing here measures its
     * exposure: MetalFX does. */
    tb_metalfx_set_flag(library, desc, "setAutoExposureEnabled:", true);
    metalfx->scaler = TB_METALFX_METHOD(library, void *, void *)(
        desc, library->selector("newTemporalScalerWithDevice:"), metalfx->gpu);
    (void)tb_metalfx_get(library, desc, "release");
    if (metalfx->scaler == NULL)
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message),
                            "Apple MetalFX made no scaler from %u by %u to %u by %u",
                            frame->render_width, frame->render_height, frame->output_width,
                            frame->output_height);
        return false;
    }
    metalfx->render_width = frame->render_width;
    metalfx->render_height = frame->render_height;
    metalfx->output_width = frame->output_width;
    metalfx->output_height = frame->output_height;
    tb_metalfx_set_flag(library, metalfx->scaler, "setDepthReversed:", true);
    /* Motion is in shares of the picture, and MetalFX's in pixels drawn. */
    tb_metalfx_set_real(library, metalfx->scaler,
                        "setMotionVectorScaleX:", (float)frame->render_width);
    tb_metalfx_set_real(library, metalfx->scaler,
                        "setMotionVectorScaleY:", (float)frame->render_height);
    return true;
}

/* Give the scaler a texture, if it was made for what the scaler does with it. */
static bool tb_metalfx_give(const tb_metalfx *metalfx, const char *set, const char *needs,
                            tb_rhi_texture texture)
{
    const tb_metalfx_library *const library = &metalfx->library;
    void *const native = tb_rhi_native_texture(metalfx->device, texture);
    const unsigned long needed = tb_metalfx_count(library, metalfx->scaler, needs);

    if ((tb_metalfx_count(library, native, "usage") & needed) != needed)
    {
        return false;
    }
    tb_metalfx_set(library, metalfx->scaler, set, native);
    return true;
}

static bool tb_metalfx_record(void *state, const tb_upscaler_frame *frame, tb_upscaler_error *error)
{
    void *commands = NULL;
    tb_metalfx *const metalfx = (tb_metalfx *)state;
    const tb_metalfx_library *const library = &metalfx->library;
    void *const pool = library->pool_push();
    bool recorded = false;

    if (!tb_metalfx_fit(metalfx, frame, error))
    {
        goto done;
    }
    if (!tb_metalfx_give(metalfx, "setColorTexture:", "colorTextureUsage", frame->color) ||
        !tb_metalfx_give(metalfx, "setDepthTexture:", "depthTextureUsage", frame->depth) ||
        !tb_metalfx_give(metalfx, "setMotionTexture:", "motionTextureUsage", frame->motion) ||
        !tb_metalfx_give(metalfx, "setOutputTexture:", "outputTextureUsage", frame->output))
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message),
                            "Apple MetalFX cannot use the frame's textures as they were made");
        goto done;
    }
    tb_metalfx_set_count(library, metalfx->scaler, "setInputContentWidth:", frame->render_width);
    tb_metalfx_set_count(library, metalfx->scaler, "setInputContentHeight:", frame->render_height);
    tb_metalfx_set_real(library, metalfx->scaler, "setJitterOffsetX:", frame->jitter.x);
    tb_metalfx_set_real(library, metalfx->scaler, "setJitterOffsetY:", frame->jitter.y);
    tb_metalfx_set_flag(library, metalfx->scaler, "setReset:", frame->reset);
    commands = tb_rhi_cmd_begin_native(frame->list);
    tb_metalfx_set(library, metalfx->scaler, "encodeToCommandBuffer:", commands);
    tb_rhi_cmd_end_native(frame->list);
    recorded = true;
done:
    library->pool_pop(pool);
    return recorded;
}

const tb_upscaler *tb_upscaler_metalfx(void)
{
    static const tb_upscaler metalfx = {.name = "metalfx",
                                        .title = "Apple MetalFX",
                                        .version = 1,
                                        .by_name_only = true,
                                        .available = tb_metalfx_available,
                                        .create = tb_metalfx_create,
                                        .destroy = tb_metalfx_destroy,
                                        .render_size = tb_metalfx_render_size,
                                        .record = tb_metalfx_record};
    return &metalfx;
}
