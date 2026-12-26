/* DLSS Super Resolution and Ray Reconstruction on Direct3D 12, through NVIDIA Streamline, whose
 * libraries are loaded while the program runs from `streamline` beside its
 * executable, and called from C (streamline_abi.h). */
#include "badger/upscaler.h"

#include "streamline_abi.h"
#include "streamline_trust.h"

#include "badger/assert.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/library.h"
#include "badger/log.h"
#include "badger/memory.h"
#include "badger/rhi_native.h"
#include "badger/thread.h"
#include "badger/utf8.h"
#include "badger/version.h"

#include <math.h>

#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <unknwn.h>

#define TB_DLSS_VENDOR 0x10DEu
#define TB_DLSS_DIRECTORY "streamline"
#define TB_DLSS_LOADER "\\sl.interposer.dll"
#define TB_DLSS_PUBLISHER L"NVIDIA Corporation"
#define TB_DLSS_PATH_CAPACITY ((size_t)1024)
/* Names the engine to NVIDIA's libraries, which keep nothing by it. */
#define TB_DLSS_PROJECT "3f2b7c1e-5a0d-4e86-9c4b-7d1a2e6f8b90"
/* The most textures a frame is told of by. */
#define TB_DLSS_TAGS 8u
/* Meters to the end of a view that has none, which Streamline must be told. */
#define TB_DLSS_NO_END 1.0e8f

/* sl.interposer.dll's functions, by the order they are bound in. */
typedef struct tb_dlss_functions
{
    tb_library_function init;
    tb_library_function shutdown;
    tb_library_function supported;
    tb_library_function set_device;
    tb_library_function feature_function;
    tb_library_function frame;
    tb_library_function set_constants;
    tb_library_function set_tags;
    tb_library_function evaluate;
    tb_library_function free_resources;
    tb_library_function upgrade;
    tb_library_function native;
} tb_dlss_functions;

typedef struct tb_dlss
{
    tb_rhi_device *device;
    tb_library *library;
    tb_dlss_functions functions;
    tb_sl_dlss_optimal_function *optimal;
    tb_sl_dlss_options_function *set_options;
    tb_sl_viewport viewport;
    bool initialized; /* slInit() succeeded */
    bool hooked;      /* it stands in front of the swap chains */
    uint32_t frame;
    tb_sl_dlss_options options; /* as last given; a mode of 0 for none */
    /* Ray Reconstruction, which draws in DLSS's place where rays are noisy. */
    tb_sl_reconstruction_options_function *set_reconstruction; /* NULL where it cannot run */
    bool reconstructing;                                       /* the last frame */
    /* The size last asked for, and what DLSS answered. */
    tb_upscaler_mode asked_mode;
    uint32_t asked_width;
    uint32_t asked_height;
    uint32_t render_width; /* 0 for none */
    uint32_t render_height;
} tb_dlss;

/* Streamline is one for the process: so is the engine's use of it, and the
 * log its messages go to, which it gives no other way to know. */
static struct
{
    tb_mutex lock; /* guards the rest */
    bool used;
    struct tb_log *log;
} tb_dlss_shared;

/* Take the process's one use of Streamline; false when it is taken. */
static bool tb_dlss_take(struct tb_log *log)
{
    tb_mutex_lock(&tb_dlss_shared.lock);
    const bool taken = !tb_dlss_shared.used;
    if (taken)
    {
        tb_dlss_shared.used = true;
        tb_dlss_shared.log = log;
    }
    tb_mutex_unlock(&tb_dlss_shared.lock);
    return taken;
}

static void tb_dlss_give_back(void)
{
    tb_mutex_lock(&tb_dlss_shared.lock);
    tb_dlss_shared.used = false;
    tb_dlss_shared.log = NULL;
    tb_mutex_unlock(&tb_dlss_shared.lock);
}

static void tb_dlss_hear(uint32_t kind, const char *message)
{
    size_t length = 0;

    tb_mutex_lock(&tb_dlss_shared.lock);
    struct tb_log *const log = tb_dlss_shared.log;
    tb_mutex_unlock(&tb_dlss_shared.lock);

    if (log == NULL || kind < TB_SL_LOG_WARNING)
    {
        return;
    }
    while (message[length] != '\0' && message[length] != '\n' && message[length] != '\r')
    {
        length++;
    }
    if (kind >= TB_SL_LOG_ERROR)
    {
        (void)tb_log_error(log, "streamline: %.*s", (int)length, message);
        return;
    }
    (void)tb_log_debug(log, "streamline: %.*s", (int)length, message);
}

/* What a result of Streamline's means to whoever would play with DLSS. */
static const char *tb_dlss_reason(int result)
{
    static const char *const reasons[] = {
        [1] = "a file of its could not be read",
        [2] = "the graphics driver is older than it needs",
        [3] = "Windows is older than it needs",
        [4] = "hardware-accelerated GPU scheduling is turned off in Windows",
        [6] = "no GPU here runs it",
        [7] = "this GPU does not run it",
        [8] = "its libraries are incomplete",
        [15] = "NVIDIA's runtime failed",
        [34] = "one of its libraries could not be loaded",
    };

    if (result > 0 && (size_t)result < sizeof(reasons) / sizeof(reasons[0]) &&
        reasons[result] != NULL)
    {
        return reasons[result];
    }
    return "Streamline refused";
}

static bool tb_dlss_fail(tb_upscaler_error *error, const char *what, int result)
{
    (void)tb_fmt_buffer(error->message, sizeof(error->message), "%s (%s: %d)",
                        tb_dlss_reason(result), what, result);
    return false;
}

/* `streamline` beside the executable: an absolute path, or false. */
static bool tb_dlss_directory(char *path, size_t capacity)
{
    size_t required = 0;

    if (tb_fs_get_location(TB_FS_EXECUTABLE, path, capacity, &required) != TB_FS_OK ||
        required + sizeof(TB_DLSS_DIRECTORY) > capacity)
    {
        return false;
    }
    /* `required` counts the terminator, and the directory may end in its
     * separator. */
    size_t length = required - 1u;
    while (length > 0 && (path[length - 1u] == '/' || path[length - 1u] == '\\'))
    {
        length--;
    }
    (void)tb_fmt_buffer(path + length, capacity - length, "\\%s", TB_DLSS_DIRECTORY);
    for (size_t index = 0; index < length; index++)
    {
        path[index] = path[index] == '/' ? '\\' : path[index];
    }
    return true;
}

/* The loader's path, and the directory it is in. */
static bool tb_dlss_paths(char directory[TB_DLSS_PATH_CAPACITY], char loader[TB_DLSS_PATH_CAPACITY])
{
    if (!tb_dlss_directory(directory, TB_DLSS_PATH_CAPACITY - sizeof(TB_DLSS_LOADER)))
    {
        return false;
    }
    (void)tb_fmt_buffer(loader, TB_DLSS_PATH_CAPACITY, "%s%s", directory, TB_DLSS_LOADER);
    return true;
}

static bool tb_dlss_widen(const char *path, wchar_t wide[TB_DLSS_PATH_CAPACITY])
{
    size_t length = 0;
    size_t written = 0;

    while (path[length] != '\0')
    {
        length++;
    }
    TB_STATIC_ASSERT(sizeof(wchar_t) == sizeof(uint16_t), "Windows' wide characters are UTF-16");
    if (!tb_utf8_to_utf16(path, length, (uint16_t *)wide, TB_DLSS_PATH_CAPACITY - 1u, &written))
    {
        return false;
    }
    wide[written] = L'\0';
    return true;
}

static bool tb_dlss_available(tb_rhi_device *device, tb_upscaler_error *error)
{
    char directory[TB_DLSS_PATH_CAPACITY] = {0};
    char loader[TB_DLSS_PATH_CAPACITY] = {0};
    tb_rhi_device_info info = {0};
    tb_fs_info file = {0};

    tb_rhi_device_info_of(device, &info);
    if (info.backend != TB_RHI_BACKEND_D3D12)
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message),
                            "it runs through Direct3D 12, and the renderer is %s",
                            tb_rhi_backend_name(info.backend));
        return false;
    }
    if (info.vendor != TB_DLSS_VENDOR)
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message),
                            "it needs an NVIDIA GeForce RTX, and the GPU is %s", info.adapter);
        return false;
    }
    if (!tb_dlss_paths(directory, loader) ||
        tb_fs_query(tb_path_from_string(loader), &file) != TB_FS_OK)
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message),
                            "NVIDIA's libraries are not in the directory streamline beside the "
                            "program; tools/fetch_streamline.py fetches them");
        return false;
    }
    return true;
}

/* ---------------------------------------------------------------------------
 * In front of the swap chains, where Streamline counts the frames.
 * ------------------------------------------------------------------------- */

/* Streamline's stand-in takes a reference of its own to what it stands in
 * front of: the one held passes to the stand-in's. */
static void tb_dlss_attach(void *user, void **swap_chain)
{
    const tb_dlss *const dlss = user;
    void *proxy = *swap_chain;

    if (((tb_sl_upgrade_function *)dlss->functions.upgrade)(&proxy) != TB_SL_OK || proxy == NULL ||
        proxy == *swap_chain)
    {
        return;
    }
    (void)IUnknown_Release((IUnknown *)*swap_chain);
    *swap_chain = proxy;
}

static void tb_dlss_detach(void *user, void **swap_chain)
{
    const tb_dlss *const dlss = user;
    void *native = NULL;

    if (((tb_sl_native_function *)dlss->functions.native)(*swap_chain, &native) != TB_SL_OK ||
        native == NULL)
    {
        return;
    }
    if (native == *swap_chain)
    {
        /* Nothing stood in front of it: only the reference asked for goes. */
        (void)IUnknown_Release((IUnknown *)native);
        return;
    }
    (void)IUnknown_Release((IUnknown *)*swap_chain);
    *swap_chain = native;
}

/* ---------------------------------------------------------------------------
 * Starting and stopping.
 * ------------------------------------------------------------------------- */

static bool tb_dlss_load(tb_dlss *dlss, tb_upscaler_error *error,
                         wchar_t directory[TB_DLSS_PATH_CAPACITY])
{
    char narrow_directory[TB_DLSS_PATH_CAPACITY] = {0};
    char loader[TB_DLSS_PATH_CAPACITY] = {0};
    wchar_t wide_loader[TB_DLSS_PATH_CAPACITY] = {0};
    tb_library_error why = TB_LIBRARY_ERROR_INIT;
    tb_dlss_functions *const found = &dlss->functions;
    const tb_library_binding bindings[] = {{"slInit", &found->init, true},
                                           {"slShutdown", &found->shutdown, true},
                                           {"slIsFeatureSupported", &found->supported, true},
                                           {"slSetD3DDevice", &found->set_device, true},
                                           {"slGetFeatureFunction", &found->feature_function, true},
                                           {"slGetNewFrameToken", &found->frame, true},
                                           {"slSetConstants", &found->set_constants, true},
                                           {"slSetTagForFrame", &found->set_tags, true},
                                           {"slEvaluateFeature", &found->evaluate, true},
                                           {"slFreeResources", &found->free_resources, true},
                                           {"slUpgradeInterface", &found->upgrade, true},
                                           {"slGetNativeInterface", &found->native, true}};

    if (!tb_dlss_paths(narrow_directory, loader) || !tb_dlss_widen(narrow_directory, directory) ||
        !tb_dlss_widen(loader, wide_loader))
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message),
                            "the program's directory has a name too long");
        return false;
    }
    /* Streamline checks what it loads. What loads Streamline checks it. */
    if (!tb_streamline_signed_by(wide_loader, TB_DLSS_PUBLISHER))
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message),
                            "%s is not signed by NVIDIA, and was not loaded", loader);
        return false;
    }
    if (tb_library_open(loader, TB_LIBRARY_SEARCH_PATH, &dlss->library, &why) != TB_LIBRARY_OK ||
        tb_library_bind(dlss->library, bindings, sizeof(bindings) / sizeof(bindings[0]), &why) !=
            TB_LIBRARY_OK)
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message), "%s", why.message);
        return false;
    }
    return true;
}

/* Find Ray Reconstruction, which a program may ship without. */
static void tb_dlss_find_reconstruction(tb_dlss *dlss, const tb_sl_adapter *adapter)
{
    tb_sl_feature_function *const find = (tb_sl_feature_function *)dlss->functions.feature_function;
    void *set_options = NULL;

    if (((tb_sl_supported_function *)dlss->functions.supported)(TB_SL_FEATURE_RAY_RECONSTRUCTION,
                                                                adapter) == TB_SL_OK &&
        find(TB_SL_FEATURE_RAY_RECONSTRUCTION, "slDLSSDSetOptions", &set_options) == TB_SL_OK)
    {
        dlss->set_reconstruction = (tb_sl_reconstruction_options_function *)(uintptr_t)set_options;
    }
}

/* Start Streamline with DLSS and Ray Reconstruction alone, on the device's
 * adapter. */
static bool tb_dlss_start(tb_dlss *dlss, const wchar_t *directory, tb_rhi_native_device *native,
                          tb_upscaler_error *error)
{
    const uint32_t features[] = {TB_SL_FEATURE_DLSS, TB_SL_FEATURE_RAY_RECONSTRUCTION};
    const wchar_t *paths[] = {directory};
    const tb_sl_preferences preferences = {.base = TB_SL_PREFERENCES_BASE,
                                           .log_level = 1,
                                           .plugin_paths = paths,
                                           .plugin_path_count = 1,
                                           .log = tb_dlss_hear,
                                           .flags = TB_SL_PREFERENCE_NO_STATE_TRACKING |
                                                    TB_SL_PREFERENCE_MANUAL_HOOKING |
                                                    TB_SL_PREFERENCE_TAG_BY_FRAME,
                                           .features = features,
                                           .feature_count = 2,
                                           .engine_version = TB_VERSION_STRING,
                                           .project = TB_DLSS_PROJECT,
                                           .api = TB_SL_API_D3D12};
    const tb_sl_adapter adapter = {
        .base = TB_SL_ADAPTER_BASE, .luid = native->adapter, .luid_size = sizeof(native->adapter)};
    void *optimal = NULL;
    void *set_options = NULL;
    int result = ((tb_sl_init_function *)dlss->functions.init)(&preferences, TB_SL_SDK_VERSION);

    if (result != TB_SL_OK)
    {
        return tb_dlss_fail(error, "slInit", result);
    }
    dlss->initialized = true;
    result = ((tb_sl_supported_function *)dlss->functions.supported)(TB_SL_FEATURE_DLSS, &adapter);
    if (result != TB_SL_OK)
    {
        return tb_dlss_fail(error, "slIsFeatureSupported", result);
    }
    result = ((tb_sl_set_device_function *)dlss->functions.set_device)(native->device);
    if (result != TB_SL_OK)
    {
        return tb_dlss_fail(error, "slSetD3DDevice", result);
    }
    tb_sl_feature_function *const find = (tb_sl_feature_function *)dlss->functions.feature_function;
    result = find(TB_SL_FEATURE_DLSS, "slDLSSGetOptimalSettings", &optimal);
    if (result != TB_SL_OK)
    {
        return tb_dlss_fail(error, "slDLSSGetOptimalSettings", result);
    }
    result = find(TB_SL_FEATURE_DLSS, "slDLSSSetOptions", &set_options);
    if (result != TB_SL_OK)
    {
        return tb_dlss_fail(error, "slDLSSSetOptions", result);
    }
    dlss->optimal = (tb_sl_dlss_optimal_function *)(uintptr_t)optimal;
    dlss->set_options = (tb_sl_dlss_options_function *)(uintptr_t)set_options;
    tb_dlss_find_reconstruction(dlss, &adapter);
    return true;
}

static uint32_t tb_dlss_running(const tb_dlss *dlss)
{
    return dlss->reconstructing ? TB_SL_FEATURE_RAY_RECONSTRUCTION : TB_SL_FEATURE_DLSS;
}

static void tb_dlss_destroy(void *state)
{
    tb_dlss *const dlss = state;

    if (dlss->hooked)
    {
        (void)tb_rhi_device_hook_swap_chains(dlss->device, NULL);
    }
    if (dlss->initialized)
    {
        (void)((tb_sl_free_function *)dlss->functions.free_resources)(tb_dlss_running(dlss),
                                                                      &dlss->viewport);
        (void)((tb_sl_shutdown_function *)dlss->functions.shutdown)();
    }
    tb_library_close(dlss->library);
    tb_free(dlss);
    tb_dlss_give_back();
}

static bool tb_dlss_create(tb_rhi_device *device, struct tb_log *log, void **state,
                           tb_upscaler_error *error)
{
    wchar_t directory[TB_DLSS_PATH_CAPACITY] = {0};
    tb_rhi_native_device native = {0};

    *state = NULL;
    if (!tb_dlss_available(device, error))
    {
        return false;
    }
    if (!tb_dlss_take(log))
    {
        (void)tb_fmt_buffer(error->message, sizeof(error->message),
                            "another renderer of the program uses it, and it serves one");
        return false;
    }
    tb_dlss *const dlss = tb_calloc(1, sizeof(*dlss));
    dlss->device = device;
    dlss->viewport = (tb_sl_viewport){.base = TB_SL_VIEWPORT_BASE};
    if (!tb_rhi_native_device_of(device, &native) || !tb_dlss_load(dlss, error, directory) ||
        !tb_dlss_start(dlss, directory, &native, error))
    {
        tb_dlss_destroy(dlss);
        return false;
    }
    dlss->hooked = tb_rhi_device_hook_swap_chains(
        device, &(tb_rhi_swap_chain_hook){
                    .attach = tb_dlss_attach, .detach = tb_dlss_detach, .user = dlss});
    *state = dlss;
    return true;
}

/* ---------------------------------------------------------------------------
 * A frame.
 * ------------------------------------------------------------------------- */

static tb_sl_dlss_options tb_dlss_options_of(tb_upscaler_mode mode, uint32_t width, uint32_t height)
{
    static const uint32_t modes[TB_UPSCALER_MODE_COUNT] = {
        [TB_UPSCALER_MODE_NATIVE] = TB_SL_DLSS_MODE_DLAA,
        [TB_UPSCALER_MODE_QUALITY] = TB_SL_DLSS_MODE_QUALITY,
        [TB_UPSCALER_MODE_BALANCED] = TB_SL_DLSS_MODE_BALANCED,
        [TB_UPSCALER_MODE_PERFORMANCE] = TB_SL_DLSS_MODE_PERFORMANCE,
        [TB_UPSCALER_MODE_ULTRA_PERFORMANCE] = TB_SL_DLSS_MODE_ULTRA_PERFORMANCE};

    /* The scene's light is linear and without an upper limit, and nothing
     * here measures its exposure: DLSS does. */
    return (tb_sl_dlss_options){.base = TB_SL_DLSS_OPTIONS_BASE,
                                .mode = modes[mode],
                                .output_width = width,
                                .output_height = height,
                                .pre_exposure = 1.0f,
                                .exposure_scale = 1.0f,
                                .hdr = TB_SL_TRUE,
                                .automatic_exposure = TB_SL_TRUE};
}

static bool tb_dlss_render_size(void *state, tb_upscaler_mode mode, uint32_t output_width,
                                uint32_t output_height, uint32_t *width, uint32_t *height)
{
    tb_dlss *const dlss = state;

    TB_ASSERT((size_t)mode < TB_UPSCALER_MODE_COUNT);
    if (mode != dlss->asked_mode || output_width != dlss->asked_width ||
        output_height != dlss->asked_height)
    {
        const tb_sl_dlss_options options = tb_dlss_options_of(mode, output_width, output_height);
        tb_sl_dlss_optimal optimal = {.base = TB_SL_DLSS_OPTIMAL_BASE};
        const bool answered = dlss->optimal(&options, &optimal) == TB_SL_OK;

        dlss->asked_mode = mode;
        dlss->asked_width = output_width;
        dlss->asked_height = output_height;
        dlss->render_width = answered ? optimal.width : 0u;
        dlss->render_height = answered ? optimal.height : 0u;
    }
    *width = dlss->render_width;
    *height = dlss->render_height;
    return dlss->render_width != 0 && dlss->render_height != 0;
}

/* A camera's matrices have inverses; one that has none is left out. */
static tb_mat4 tb_dlss_inverse(tb_mat4 matrix)
{
    tb_mat4 inverse = tb_mat4_identity();

    if (!tb_mat4_inverse(matrix, &inverse))
    {
        return tb_mat4_identity();
    }
    return inverse;
}

static tb_sl_constants tb_dlss_constants_of(const tb_upscaler_frame *frame)
{
    const tb_mat4 camera = tb_dlss_inverse(frame->view);
    /* A projection's second diagonal is the cotangent of half its angle. */
    const float cotangent = frame->projection.columns[1].y;
    const char reset = frame->reset ? TB_SL_TRUE : TB_SL_FALSE;
    const char orthographic = frame->orthographic ? TB_SL_TRUE : TB_SL_FALSE;

    return (tb_sl_constants){
        .base = TB_SL_CONSTANTS_BASE,
        .view_to_clip = frame->projection,
        .clip_to_view = tb_dlss_inverse(frame->projection),
        .clip_to_lens = tb_mat4_identity(),
        .clip_to_previous = frame->clip_to_previous,
        .previous_to_clip = tb_dlss_inverse(frame->clip_to_previous),
        /* As the engine's: how far the picture was moved, y down. A wrong
         * sign is a softer picture and no error: tests/render/dlss_d3d12_test.c
         * measures it. */
        .jitter = frame->jitter,
        .motion_scale = {1.0f, 1.0f},
        .camera_position = {camera.columns[3].x, camera.columns[3].y, camera.columns[3].z},
        .camera_up = {camera.columns[1].x, camera.columns[1].y, camera.columns[1].z},
        .camera_right = {camera.columns[0].x, camera.columns[0].y, camera.columns[0].z},
        .camera_forward = {-camera.columns[2].x, -camera.columns[2].y, -camera.columns[2].z},
        .near_plane = frame->near_plane,
        .far_plane = frame->far_plane > 0.0f ? frame->far_plane : TB_DLSS_NO_END,
        .field_of_view = frame->orthographic ? 0.0f : 2.0f * atanf(1.0f / cotangent),
        .aspect_ratio = (float)frame->output_width / (float)frame->output_height,
        .motion_invalid = TB_SL_INVALID_FLOAT,
        .depth_inverted = TB_SL_TRUE,
        .camera_motion_included = TB_SL_TRUE,
        .motion_3d = TB_SL_FALSE,
        .reset = reset,
        .orthographic = orthographic,
        .motion_dilated = TB_SL_FALSE,
        .motion_jittered = TB_SL_FALSE,
        .minimum_relative_depth = 40.0f};
}

/* A texture as Streamline is told of it. */
static tb_sl_resource tb_dlss_resource(const tb_dlss *dlss, tb_rhi_texture texture,
                                       tb_rhi_state state, uint32_t width, uint32_t height)
{
    return (tb_sl_resource){.base = TB_SL_RESOURCE_BASE,
                            .native = tb_rhi_native_texture(dlss->device, texture),
                            .state = tb_rhi_native_state(dlss->device, state),
                            .width = width,
                            .height = height};
}

/* Give the frame's constants and textures: what a result says went wrong. */
static int tb_dlss_describe(const tb_dlss *dlss, const tb_upscaler_frame *frame, const void *token,
                            void *commands, const char **what)
{
    const uint32_t width = frame->render_width;
    const uint32_t height = frame->render_height;
    const tb_sl_constants constants = tb_dlss_constants_of(frame);
    tb_sl_resource color =
        tb_dlss_resource(dlss, frame->color, TB_RHI_STATE_SHADER_READ, width, height);
    tb_sl_resource depth =
        tb_dlss_resource(dlss, frame->depth, TB_RHI_STATE_SHADER_READ, width, height);
    tb_sl_resource motion =
        tb_dlss_resource(dlss, frame->motion, TB_RHI_STATE_SHADER_READ, width, height);
    tb_sl_resource output = tb_dlss_resource(dlss, frame->output, TB_RHI_STATE_STORAGE,
                                             frame->output_width, frame->output_height);
    tb_sl_resource guides[4] = {{.base = TB_SL_RESOURCE_BASE}};
    tb_sl_tag tags[TB_DLSS_TAGS] = {
        {.resource = &color, .buffer = TB_SL_BUFFER_INPUT_COLOR},
        {.resource = &depth, .buffer = TB_SL_BUFFER_DEPTH},
        {.resource = &motion, .buffer = TB_SL_BUFFER_MOTION},
        {.resource = &output, .buffer = TB_SL_BUFFER_OUTPUT_COLOR},
        {.resource = &guides[0], .buffer = TB_SL_BUFFER_ALBEDO},
        {.resource = &guides[1], .buffer = TB_SL_BUFFER_SPECULAR_ALBEDO},
        {.resource = &guides[2], .buffer = TB_SL_BUFFER_NORMAL_ROUGHNESS},
        {.resource = &guides[3], .buffer = TB_SL_BUFFER_SPECULAR_DISTANCE}};
    uint32_t count = 4;

    if (frame->noisy)
    {
        const tb_rhi_texture textures[4] = {frame->diffuse_albedo, frame->specular_albedo,
                                            frame->normal_roughness, frame->specular_distance};
        const uint32_t given = frame->specular_distance.generation != 0 ? 4u : 3u;
        for (uint32_t guide = 0; guide < given; guide++)
        {
            guides[guide] =
                tb_dlss_resource(dlss, textures[guide], TB_RHI_STATE_SHADER_READ, width, height);
        }
        count += given;
    }
    for (uint32_t index = 0; index < count; index++)
    {
        tags[index].base = (tb_sl_base)TB_SL_TAG_BASE;
        tags[index].lifecycle = TB_SL_UNTIL_EVALUATED;
        tags[index].width = tags[index].resource->width;
        tags[index].height = tags[index].resource->height;
    }
    *what = "slSetConstants";
    const int result = ((tb_sl_set_constants_function *)dlss->functions.set_constants)(
        &constants, token, &dlss->viewport);
    if (result != TB_SL_OK)
    {
        return result;
    }
    *what = "slSetTagForFrame";
    return ((tb_sl_set_tags_function *)dlss->functions.set_tags)(token, &dlss->viewport, tags,
                                                                 count, commands);
}

/* Free what DLSS made for a size, once the GPU has done with it. DLSS would
 * replace it by itself, and destroy it frames later; Streamline 2.14.16 faults
 * when it is shut down in between. */
static void tb_dlss_free_feature(tb_dlss *dlss)
{
    if (dlss->options.mode == 0)
    {
        return;
    }
    (void)tb_rhi_wait_idle(dlss->device);
    (void)((tb_sl_free_function *)dlss->functions.free_resources)(tb_dlss_running(dlss),
                                                                  &dlss->viewport);
}

static bool tb_dlss_denoises(void *state)
{
    const tb_dlss *const dlss = state;

    return dlss->set_reconstruction != NULL;
}

/* Ray Reconstruction's options, which hold the camera, and so are given each
 * frame. */
static int tb_dlss_give_camera(const tb_dlss *dlss, const tb_upscaler_frame *frame)
{
    const tb_sl_dlss_options *const like = &dlss->options;
    const tb_sl_reconstruction_options options = {.base = TB_SL_RECONSTRUCTION_OPTIONS_BASE,
                                                  .mode = like->mode,
                                                  .output_width = like->output_width,
                                                  .output_height = like->output_height,
                                                  .pre_exposure = like->pre_exposure,
                                                  .exposure_scale = like->exposure_scale,
                                                  .hdr = like->hdr,
                                                  .normal_roughness_mode = TB_SL_ROUGHNESS_PACKED,
                                                  .world_to_camera = frame->view,
                                                  .camera_to_world = tb_dlss_inverse(frame->view)};

    return dlss->set_reconstruction(&dlss->viewport, &options);
}

static bool tb_dlss_record(void *state, const tb_upscaler_frame *frame, tb_upscaler_error *error)
{
    tb_dlss *const dlss = state;
    const tb_sl_dlss_options options =
        tb_dlss_options_of(frame->mode, frame->output_width, frame->output_height);
    const tb_sl_base *const inputs[] = {&dlss->viewport.base};
    void *token = NULL;
    const char *what = "slDLSSSetOptions";
    int result = TB_SL_OK;

    if (options.mode != dlss->options.mode || options.output_width != dlss->options.output_width ||
        options.output_height != dlss->options.output_height ||
        frame->noisy != dlss->reconstructing)
    {
        tb_dlss_free_feature(dlss);
        dlss->reconstructing = frame->noisy;
        result = dlss->set_options(&dlss->viewport, &options);
        if (result != TB_SL_OK)
        {
            return tb_dlss_fail(error, what, result);
        }
        dlss->options = options;
    }
    if (dlss->reconstructing)
    {
        result = tb_dlss_give_camera(dlss, frame);
        if (result != TB_SL_OK)
        {
            return tb_dlss_fail(error, "slDLSSDSetOptions", result);
        }
    }
    dlss->frame++;
    result = ((tb_sl_frame_function *)dlss->functions.frame)(&token, &dlss->frame);
    if (result != TB_SL_OK)
    {
        return tb_dlss_fail(error, "slGetNewFrameToken", result);
    }
    void *const commands = tb_rhi_cmd_begin_native(frame->list);
    result = tb_dlss_describe(dlss, frame, token, commands, &what);
    if (result == TB_SL_OK)
    {
        what = "slEvaluateFeature";
        result = ((tb_sl_evaluate_function *)dlss->functions.evaluate)(
            tb_dlss_running(dlss), token, (const tb_sl_base **)(uintptr_t)inputs, 1, commands);
    }
    tb_rhi_cmd_end_native(frame->list);
    /* Out of video memory is a warning: it ran, slowly. */
    return result == TB_SL_OK || result == TB_SL_WARN_OUT_OF_VIDEO_MEMORY ||
           tb_dlss_fail(error, what, result);
}

const tb_upscaler *tb_upscaler_dlss(void)
{
    static const tb_upscaler dlss = {.name = "dlss",
                                     .title = "NVIDIA DLSS",
                                     .version = 1,
                                     .available = tb_dlss_available,
                                     .create = tb_dlss_create,
                                     .destroy = tb_dlss_destroy,
                                     .render_size = tb_dlss_render_size,
                                     .record = tb_dlss_record,
                                     .denoises = tb_dlss_denoises};
    return &dlss;
}
