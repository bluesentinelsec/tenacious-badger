/* NVIDIA Streamline, loaded while the program runs from `streamline` beside
 * its executable, and called from C (streamline_abi.h). */
#include "streamline_session.h"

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

#include "../../platform/win32/com.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <unknwn.h>

#define TB_STREAMLINE_VENDOR 0x10DEu
#define TB_STREAMLINE_DIRECTORY "streamline"
#define TB_STREAMLINE_LOADER "\\sl.interposer.dll"
#define TB_STREAMLINE_PUBLISHER L"NVIDIA Corporation"
#define TB_STREAMLINE_PATH_CAPACITY ((size_t)1024)
/* Names the engine to NVIDIA's libraries, which keep nothing by it. */
#define TB_STREAMLINE_PROJECT "3f2b7c1e-5a0d-4e86-9c4b-7d1a2e6f8b90"

/* sl.interposer.dll's functions, by the order they are bound in. */
typedef struct tb_streamline_found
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
    tb_library_function load;
    tb_library_function upgrade;
    tb_library_function native;
} tb_streamline_found;

struct tb_streamline
{
    tb_rhi_device *device;
    tb_rhi_native_device native;
    tb_library *library;
    tb_streamline_found found;
    tb_streamline_functions functions;
    size_t users;
    bool initialized; /* slInit() succeeded */
    bool hooked;      /* it stands in front of the swap chains */
    bool paced;       /* Reflex is on */
    bool generating;  /* swap chains are made by it, to show generated frames through */
};

/* Streamline is one for the process: so is the engine's use of it, and the
 * log its messages go to, which it gives no other way to know. */
static struct
{
    tb_mutex starting; /* guards the session and its users; held while one starts or stops */
    tb_streamline *session;
    tb_mutex lock; /* guards the log, which Streamline writes to as it starts */
    struct tb_log *log;
} tb_streamline_shared;

static void tb_streamline_hear(uint32_t kind, const char *message)
{
    size_t length = 0;

    tb_mutex_lock(&tb_streamline_shared.lock);
    struct tb_log *const log = tb_streamline_shared.log;
    tb_mutex_unlock(&tb_streamline_shared.lock);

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

/* What a result of Streamline's means to whoever would play with a feature of its. */
static const char *tb_streamline_reason(int result)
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

bool tb_streamline_fail(char *why, size_t capacity, const char *what, int result)
{
    (void)tb_fmt_buffer(why, capacity, "%s (%s: %d)", tb_streamline_reason(result), what, result);
    return false;
}

/* `streamline` beside the executable: an absolute path, or false. */
static bool tb_streamline_directory(char *path, size_t capacity)
{
    size_t required = 0;

    if (tb_fs_get_location(TB_FS_EXECUTABLE, path, capacity, &required) != TB_FS_OK ||
        required + sizeof(TB_STREAMLINE_DIRECTORY) > capacity)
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
    (void)tb_fmt_buffer(path + length, capacity - length, "\\%s", TB_STREAMLINE_DIRECTORY);
    for (size_t index = 0; index < length; index++)
    {
        path[index] = path[index] == '/' ? '\\' : path[index];
    }
    return true;
}

/* The loader's path, and the directory it is in. */
static bool tb_streamline_paths(char directory[TB_STREAMLINE_PATH_CAPACITY],
                                char loader[TB_STREAMLINE_PATH_CAPACITY])
{
    if (!tb_streamline_directory(directory,
                                 TB_STREAMLINE_PATH_CAPACITY - sizeof(TB_STREAMLINE_LOADER)))
    {
        return false;
    }
    (void)tb_fmt_buffer(loader, TB_STREAMLINE_PATH_CAPACITY, "%s%s", directory,
                        TB_STREAMLINE_LOADER);
    return true;
}

static bool tb_streamline_widen(const char *path, wchar_t wide[TB_STREAMLINE_PATH_CAPACITY])
{
    size_t length = 0;
    size_t written = 0;

    while (path[length] != '\0')
    {
        length++;
    }
    TB_STATIC_ASSERT(sizeof(wchar_t) == sizeof(uint16_t), "Windows' wide characters are UTF-16");
    if (!tb_utf8_to_utf16(path, length, (uint16_t *)wide, TB_STREAMLINE_PATH_CAPACITY - 1u,
                          &written))
    {
        return false;
    }
    wide[written] = L'\0';
    return true;
}

bool tb_streamline_available(tb_rhi_device *device, char *why, size_t capacity)
{
    char directory[TB_STREAMLINE_PATH_CAPACITY] = {0};
    char loader[TB_STREAMLINE_PATH_CAPACITY] = {0};
    tb_rhi_device_info info = TB_ZERO;
    tb_fs_info file = TB_ZERO;

    tb_rhi_device_info_of(device, &info);
    if (info.backend != TB_RHI_BACKEND_D3D12)
    {
        (void)tb_fmt_buffer(why, capacity, "it runs through Direct3D 12, and the renderer is %s",
                            tb_rhi_backend_name(info.backend));
        return false;
    }
    if (info.vendor != TB_STREAMLINE_VENDOR)
    {
        (void)tb_fmt_buffer(why, capacity, "it needs an NVIDIA GeForce RTX, and the GPU is %s",
                            info.adapter);
        return false;
    }
    if (!tb_streamline_paths(directory, loader) ||
        tb_fs_query(tb_path_from_string(loader), &file) != TB_FS_OK)
    {
        (void)tb_fmt_buffer(why, capacity,
                            "NVIDIA's libraries are not in the directory streamline beside the "
                            "program; tools/fetch_streamline.py fetches them");
        return false;
    }
    return true;
}

/* ---------------------------------------------------------------------------
 * In front of the swap chains, where Streamline counts the frames.
 * ------------------------------------------------------------------------- */

/* Whether an object is Streamline's stand-in for another. */
static bool tb_streamline_stands_in(const tb_streamline *session, void *object)
{
    void *native = NULL;

    if (((tb_sl_native_function *)session->found.native)(object, &native) != TB_SL_OK ||
        native == NULL)
    {
        return false;
    }
    (void)IUnknown_Release((IUnknown *)native);
    return native != object;
}

/* Streamline's stand-in takes a reference of its own to what it stands in
 * front of: the one held passes to the stand-in's. */
static void tb_streamline_put_in_front(const tb_streamline *session, void **object)
{
    void *proxy = *object;

    if (((tb_sl_upgrade_function *)session->found.upgrade)(&proxy) != TB_SL_OK || proxy == NULL ||
        proxy == *object)
    {
        return;
    }
    (void)IUnknown_Release((IUnknown *)*object);
    *object = proxy;
}

/* Generated frames are shown through a swap chain Streamline makes, which it
 * does when it stands in for what makes them. */
static void tb_streamline_make(void *user, void **factory)
{
    const tb_streamline *const session = (const tb_streamline *)user;

    if (session->generating)
    {
        tb_streamline_put_in_front(session, factory);
    }
}

static void tb_streamline_attach(void *user, void **swap_chain)
{
    const tb_streamline *const session = (const tb_streamline *)user;

    if (!tb_streamline_stands_in(session, *swap_chain))
    {
        tb_streamline_put_in_front(session, swap_chain);
    }
}

static void tb_streamline_detach(void *user, void **swap_chain)
{
    const tb_streamline *const session = (const tb_streamline *)user;
    void *native = NULL;

    if (((tb_sl_native_function *)session->found.native)(*swap_chain, &native) != TB_SL_OK ||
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

static bool tb_streamline_load(tb_streamline *session, char *why, size_t capacity,
                               wchar_t directory[TB_STREAMLINE_PATH_CAPACITY])
{
    char narrow_directory[TB_STREAMLINE_PATH_CAPACITY] = {0};
    char loader[TB_STREAMLINE_PATH_CAPACITY] = {0};
    wchar_t wide_loader[TB_STREAMLINE_PATH_CAPACITY] = {0};
    tb_library_error refused = TB_LIBRARY_ERROR_INIT;
    tb_streamline_found *const found = &session->found;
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
                                           {"slSetFeatureLoaded", &found->load, true},
                                           {"slUpgradeInterface", &found->upgrade, true},
                                           {"slGetNativeInterface", &found->native, true}};

    if (!tb_streamline_paths(narrow_directory, loader) ||
        !tb_streamline_widen(narrow_directory, directory) ||
        !tb_streamline_widen(loader, wide_loader))
    {
        (void)tb_fmt_buffer(why, capacity, "the program's directory has a name too long");
        return false;
    }
    /* Streamline checks what it loads. What loads Streamline checks it. */
    if (!tb_streamline_signed_by(wide_loader, TB_STREAMLINE_PUBLISHER))
    {
        (void)tb_fmt_buffer(why, capacity, "%s is not signed by NVIDIA, and was not loaded",
                            loader);
        return false;
    }
    if (tb_library_open(loader, TB_LIBRARY_SEARCH_PATH, &session->library, &refused) !=
            TB_LIBRARY_OK ||
        tb_library_bind(session->library, bindings, sizeof(bindings) / sizeof(bindings[0]),
                        &refused) != TB_LIBRARY_OK)
    {
        (void)tb_fmt_buffer(why, capacity, "%s", refused.message);
        return false;
    }
    return true;
}

/* Start Streamline on the device, with what the engine uses of it. A plugin
 * that is not there is a feature the device does not run. */
static bool tb_streamline_start(tb_streamline *session, const wchar_t *directory, char *why,
                                size_t capacity)
{
    const uint32_t features[] = {TB_SL_FEATURE_DLSS, TB_SL_FEATURE_RAY_RECONSTRUCTION,
                                 TB_SL_FEATURE_REFLEX, TB_SL_FEATURE_PCL,
                                 TB_SL_FEATURE_FRAME_GENERATION};
    const wchar_t *paths[] = {directory};
    const tb_sl_preferences preferences = {.base = TB_SL_PREFERENCES_BASE,
                                           .log_level = 1,
                                           .plugin_paths = paths,
                                           .plugin_path_count = 1,
                                           .log = tb_streamline_hear,
                                           .flags = TB_SL_PREFERENCE_NO_STATE_TRACKING |
                                                    TB_SL_PREFERENCE_MANUAL_HOOKING |
                                                    TB_SL_PREFERENCE_TAG_BY_FRAME,
                                           .features = features,
                                           .feature_count = sizeof(features) / sizeof(features[0]),
                                           .engine_version = TB_VERSION_STRING,
                                           .project = TB_STREAMLINE_PROJECT,
                                           .api = TB_SL_API_D3D12};
    int result = ((tb_sl_init_function *)session->found.init)(&preferences, TB_SL_SDK_VERSION);

    if (result != TB_SL_OK)
    {
        return tb_streamline_fail(why, capacity, "slInit", result);
    }
    session->initialized = true;
    result = ((tb_sl_set_device_function *)session->found.set_device)(session->native.device);
    if (result != TB_SL_OK)
    {
        return tb_streamline_fail(why, capacity, "slSetD3DDevice", result);
    }
    /* It starts loaded; where it is missing there is nothing to unload. */
    (void)tb_streamline_load_generation(session, false);
    session->functions = (tb_streamline_functions){
        .set_constants = (tb_sl_set_constants_function *)session->found.set_constants,
        .set_tags = (tb_sl_set_tags_function *)session->found.set_tags,
        .evaluate = (tb_sl_evaluate_function *)session->found.evaluate,
        .free_resources = (tb_sl_free_function *)session->found.free_resources};
    return true;
}

static void tb_streamline_stop(tb_streamline *session)
{
    if (session->hooked)
    {
        (void)tb_rhi_device_hook_swap_chains(session->device, NULL);
    }
    if (session->initialized)
    {
        (void)((tb_sl_shutdown_function *)session->found.shutdown)();
    }
    tb_library_close(session->library);
    tb_free(session);
}

static tb_streamline *tb_streamline_open(tb_rhi_device *device, char *why, size_t capacity)
{
    wchar_t directory[TB_STREAMLINE_PATH_CAPACITY] = {0};
    tb_streamline *const session = (tb_streamline *)tb_calloc(1, sizeof(*session));

    session->device = device;
    if (!tb_rhi_native_device_of(device, &session->native) ||
        !tb_streamline_load(session, why, capacity, directory) ||
        !tb_streamline_start(session, directory, why, capacity))
    {
        tb_streamline_stop(session);
        return NULL;
    }
    session->hooked = tb_rhi_device_hook_swap_chains(
        device, TB_TEMPORARY(tb_rhi_swap_chain_hook, .make = tb_streamline_make,
                             .attach = tb_streamline_attach, .detach = tb_streamline_detach,
                             .user = session));
    return session;
}

static void tb_streamline_set_log(struct tb_log *log)
{
    tb_mutex_lock(&tb_streamline_shared.lock);
    tb_streamline_shared.log = log;
    tb_mutex_unlock(&tb_streamline_shared.lock);
}

tb_streamline *tb_streamline_acquire(tb_rhi_device *device, struct tb_log *log, char *why,
                                     size_t capacity)
{
    tb_streamline *session = NULL;

    if (!tb_streamline_available(device, why, capacity))
    {
        return NULL;
    }
    tb_mutex_lock(&tb_streamline_shared.starting);
    session = tb_streamline_shared.session;
    if (session == NULL)
    {
        tb_streamline_set_log(log);
        session = tb_streamline_open(device, why, capacity);
        tb_streamline_shared.session = session;
    }
    else if (session->device != device)
    {
        (void)tb_fmt_buffer(why, capacity,
                            "another renderer of the program uses it, and it serves one");
        session = NULL;
    }
    if (session != NULL)
    {
        session->users++;
    }
    else if (tb_streamline_shared.session == NULL)
    {
        tb_streamline_set_log(NULL);
    }
    tb_mutex_unlock(&tb_streamline_shared.starting);
    return session;
}

void tb_streamline_release(tb_streamline *session)
{
    if (session == NULL)
    {
        return;
    }
    tb_mutex_lock(&tb_streamline_shared.starting);
    session->users--;
    if (session->users == 0)
    {
        tb_streamline_shared.session = NULL;
        tb_streamline_stop(session);
        tb_streamline_set_log(NULL);
    }
    tb_mutex_unlock(&tb_streamline_shared.starting);
}

/* ---------------------------------------------------------------------------
 * What a feature asks of it.
 * ------------------------------------------------------------------------- */

const tb_streamline_functions *tb_streamline_functions_of(const tb_streamline *session)
{
    return &session->functions;
}

int tb_streamline_supports(tb_streamline *session, uint32_t feature)
{
    const tb_sl_adapter adapter = {.base = TB_SL_ADAPTER_BASE,
                                   .luid = session->native.adapter,
                                   .luid_size = sizeof(session->native.adapter)};

    return ((tb_sl_supported_function *)session->found.supported)(feature, &adapter);
}

int tb_streamline_find(tb_streamline *session, uint32_t feature, const char *name, void **function)
{
    return ((tb_sl_feature_function *)session->found.feature_function)(feature, name, function);
}

int tb_streamline_load_generation(tb_streamline *session, bool loaded)
{
    const int result =
        ((tb_sl_load_function *)session->found.load)(TB_SL_FEATURE_FRAME_GENERATION, loaded);

    session->generating = loaded && result == TB_SL_OK;
    return result;
}

void tb_streamline_set_paced(tb_streamline *session, bool paced)
{
    session->paced = paced;
}

bool tb_streamline_paced(const tb_streamline *session)
{
    return session->paced;
}

int tb_streamline_token(tb_streamline *session, uint64_t frame, void **token)
{
    const uint32_t index = (uint32_t)frame;

    return ((tb_sl_frame_function *)session->found.frame)(token, &index);
}
