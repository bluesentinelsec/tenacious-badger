/* The Vulkan backend's device: the loader, an instance of Vulkan 1.3, the
 * physical device the options prefer among those with what the RHI needs,
 * one queue that graphics, compute and copies share, the one pipeline
 * layout every pipeline takes, and the bindless heap's descriptor set. */
#include "vk_platform.h"

#include "../../shader/shader_spirv.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/log.h"
#include "badger/memory.h"
#include "badger/str.h"

#include <string.h>

/* The interface the backend offers a driver it loads in the loader's place. */
#define TB_VK_ICD_INTERFACE 5u

/* The descriptor sets a list allocates constant buffers from, per pool. */
#define TB_VK_CONSTANT_SETS 256u

/* The validation layer, used where it is installed and validation is asked. */
static const char tb_vk_validation_layer[] = "VK_LAYER_KHRONOS_validation";

tb_rhi_result tb_vk_fail(tb_rhi_error *error, VkResult result, const char *what)
{
    /* coverage-off: a failed call is what drivers do only when lost or out of memory */
    if (result == VK_ERROR_DEVICE_LOST)
    {
        return tb_rhi_fail(error, TB_RHI_DEVICE_LOST, "vulkan: %s: the device was lost", what);
    }
    if (result == VK_ERROR_OUT_OF_DEVICE_MEMORY || result == VK_ERROR_OUT_OF_HOST_MEMORY)
    {
        return tb_rhi_fail(error, TB_RHI_OUT_OF_MEMORY, "vulkan: %s: out of memory (%d)", what,
                           (int)result);
    }
    return tb_rhi_fail(error, TB_RHI_SYSTEM_ERROR, "vulkan: %s failed (%d)", what, (int)result);
    /* coverage-on */
}

VkFormat tb_vk_format(tb_rhi_format format)
{
    static const VkFormat formats[TB_RHI_FORMAT_COUNT] = {
        TB_ENTRY(TB_RHI_FORMAT_UNKNOWN, VK_FORMAT_UNDEFINED),
        TB_ENTRY(TB_RHI_FORMAT_R8_UNORM, VK_FORMAT_R8_UNORM),
        TB_ENTRY(TB_RHI_FORMAT_R8G8_UNORM, VK_FORMAT_R8G8_UNORM),
        TB_ENTRY(TB_RHI_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM),
        TB_ENTRY(TB_RHI_FORMAT_R8G8B8A8_SRGB, VK_FORMAT_R8G8B8A8_SRGB),
        TB_ENTRY(TB_RHI_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_B8G8R8A8_UNORM),
        TB_ENTRY(TB_RHI_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_B8G8R8A8_SRGB),
        TB_ENTRY(TB_RHI_FORMAT_R10G10B10A2_UNORM, VK_FORMAT_A2B10G10R10_UNORM_PACK32),
        TB_ENTRY(TB_RHI_FORMAT_R11G11B10_FLOAT, VK_FORMAT_B10G11R11_UFLOAT_PACK32),
        TB_ENTRY(TB_RHI_FORMAT_R16_FLOAT, VK_FORMAT_R16_SFLOAT),
        TB_ENTRY(TB_RHI_FORMAT_R16G16_FLOAT, VK_FORMAT_R16G16_SFLOAT),
        TB_ENTRY(TB_RHI_FORMAT_R16G16B16A16_FLOAT, VK_FORMAT_R16G16B16A16_SFLOAT),
        TB_ENTRY(TB_RHI_FORMAT_R16_UINT, VK_FORMAT_R16_UINT),
        TB_ENTRY(TB_RHI_FORMAT_R32_UINT, VK_FORMAT_R32_UINT),
        TB_ENTRY(TB_RHI_FORMAT_R32_FLOAT, VK_FORMAT_R32_SFLOAT),
        TB_ENTRY(TB_RHI_FORMAT_R32G32_FLOAT, VK_FORMAT_R32G32_SFLOAT),
        TB_ENTRY(TB_RHI_FORMAT_R32G32B32_FLOAT, VK_FORMAT_R32G32B32_SFLOAT),
        TB_ENTRY(TB_RHI_FORMAT_R32G32B32A32_FLOAT, VK_FORMAT_R32G32B32A32_SFLOAT),
        TB_ENTRY(TB_RHI_FORMAT_D32_FLOAT, VK_FORMAT_D32_SFLOAT),
        TB_ENTRY(TB_RHI_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_D24_UNORM_S8_UINT),
        TB_ENTRY(TB_RHI_FORMAT_BC5_UNORM, VK_FORMAT_BC5_UNORM_BLOCK),
        TB_ENTRY(TB_RHI_FORMAT_BC7_UNORM, VK_FORMAT_BC7_UNORM_BLOCK),
        TB_ENTRY(TB_RHI_FORMAT_BC7_SRGB, VK_FORMAT_BC7_SRGB_BLOCK)};
    return (size_t)format < TB_RHI_FORMAT_COUNT ? formats[format] : VK_FORMAT_UNDEFINED;
}

/* ---------------------------------------------------------------------------
 * The loader and the instance.
 * ------------------------------------------------------------------------- */

typedef PFN_vkVoidFunction(TB_VK_CALL *tb_vk_icd_get)(VkInstance, const char *);
typedef VkResult(TB_VK_CALL *tb_vk_icd_negotiate)(uint32_t *);

/* Open the loader, or the driver TB_VULKAN_DRIVER names in its place. */
static tb_rhi_result tb_vk_open(vk_device *device, tb_rhi_error *error)
{
    char path[1024] = {0};
    tb_library_error why = TB_LIBRARY_ERROR_INIT;
    const bool driver = tb_vk_platform_driver(path, sizeof(path));
    const char *const name = driver ? path : tb_vk_platform_loader();
    /* coverage-off: every machine the tests run on has a Vulkan loader or driver */
    if (tb_library_open(name, driver ? TB_LIBRARY_SEARCH_PATH : TB_LIBRARY_SEARCH_SYSTEM,
                        &device->library, &why) != TB_LIBRARY_OK)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "Vulkan is not installed: %s", why.message);
    }
    /* coverage-on */
    tb_library_function get = NULL;
    tb_library_function negotiate = NULL;
    const tb_library_binding bindings[] = {
        {driver ? "vk_icdGetInstanceProcAddr" : "vkGetInstanceProcAddr", &get, true},
        {"vk_icdNegotiateLoaderICDInterfaceVersion", &negotiate, false}};
    /* coverage-off: only a damaged loader lacks vkGetInstanceProcAddr */
    if (tb_library_bind(device->library, bindings, driver ? 2u : 1u, &why) != TB_LIBRARY_OK)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "Vulkan's loader is incomplete: %s",
                           why.message);
    }
    /* coverage-on */
    if (driver && negotiate != NULL)
    {
        /* As the loader would: the driver makes its own surfaces from version 3. */
        uint32_t version = TB_VK_ICD_INTERFACE;
        (void)((tb_vk_icd_negotiate)negotiate)(&version);
    }
    device->get_instance_proc = (PFN_vkGetInstanceProcAddr)get;
    return TB_RHI_OK;
}

/* Find a level's entry points; false when a required one is missing, named
 * in `missing`. */
static bool tb_vk_bind_global(vk_device *device, const char **missing)
{
    vk_api *const api = &device->api;
#define TB_VK_PROC(returns, name, arguments)                                                       \
    api->name = (returns(TB_VK_CALL *) arguments)device->get_instance_proc(NULL, #name);           \
    if (api->name == NULL)                                                                         \
    {                                                                                              \
        *missing = #name;                                                                          \
        return false;                                                                              \
    }
#define TB_VK_OPTIONAL(returns, name, arguments)                                                   \
    api->name = (returns(TB_VK_CALL *) arguments)device->get_instance_proc(NULL, #name);
#define TB_VK_GLOBAL_FUNCTIONS
#include "vk_functions.inc"
#undef TB_VK_GLOBAL_FUNCTIONS
#undef TB_VK_PROC
    return true;
}

static bool tb_vk_bind_instance(vk_device *device, const char **missing)
{
    vk_api *const api = &device->api;
#define TB_VK_PROC(returns, name, arguments)                                                       \
    api->name =                                                                                    \
        (returns(TB_VK_CALL *) arguments)device->get_instance_proc(device->instance, #name);       \
    if (api->name == NULL)                                                                         \
    {                                                                                              \
        *missing = #name;                                                                          \
        return false;                                                                              \
    }
#define TB_VK_OPTIONAL(returns, name, arguments)                                                   \
    api->name = (returns(TB_VK_CALL *) arguments)device->get_instance_proc(device->instance, #name);
#define TB_VK_INSTANCE_FUNCTIONS
#include "vk_functions.inc"
#undef TB_VK_INSTANCE_FUNCTIONS
#undef TB_VK_PROC
    return true;
}

static bool tb_vk_bind_device(vk_device *device, const char **missing)
{
    vk_api *const api = &device->api;
#define TB_VK_PROC(returns, name, arguments)                                                       \
    api->name = (returns(TB_VK_CALL *) arguments)api->vkGetDeviceProcAddr(device->device, #name);  \
    if (api->name == NULL)                                                                         \
    {                                                                                              \
        *missing = #name;                                                                          \
        return false;                                                                              \
    }
#define TB_VK_OPTIONAL(returns, name, arguments)                                                   \
    api->name = (returns(TB_VK_CALL *) arguments)api->vkGetDeviceProcAddr(device->device, #name);
#define TB_VK_DEVICE_FUNCTIONS
#include "vk_functions.inc"
#undef TB_VK_DEVICE_FUNCTIONS
#undef TB_VK_PROC
    return true;
}

static bool tb_vk_has_extension(const VkExtensionProperties *extensions, uint32_t count,
                                const char *name)
{
    for (uint32_t i = 0; i < count; i++)
    {
        if (tb_str_equal(extensions[i].extensionName, name))
        {
            return true;
        }
    }
    return false;
}

static bool tb_vk_has_layer(vk_device *device, const char *name)
{
    uint32_t count = 0;
    if (device->api.vkEnumerateInstanceLayerProperties(&count, NULL) != VK_SUCCESS || count == 0)
    {
        return false;
    }
    VkLayerProperties *const layers = (VkLayerProperties *)tb_calloc(count, sizeof(*layers));
    bool found = false;
    if (device->api.vkEnumerateInstanceLayerProperties(&count, layers) == VK_SUCCESS)
    {
        for (uint32_t i = 0; i < count && !found; i++)
        {
            found = tb_str_equal(layers[i].layerName, name);
        }
    }
    tb_free(layers);
    return found;
}

/* coverage-off: only the validation layer, which no test machine installs, sends messages */
static tb_log_level tb_vk_level(VkFlags severity)
{
    if ((severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) != 0)
    {
        return TB_LOG_ERROR;
    }
    if ((severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) != 0)
    {
        return TB_LOG_WARNING;
    }
    return TB_LOG_INFO;
}

/* Validation's messages, written to the device's log. What the loader and the drivers say
 * of themselves is not of what the engine did: each driver installed for a GPU that is not
 * here says that it cannot open. A failure that matters is a call's own result. */
static VkBool32 TB_VK_CALL tb_vk_message(VkFlags severity, VkFlags types,
                                         const VkDebugUtilsMessengerCallbackDataEXT *data,
                                         void *user)
{
    const VkFlags of_use = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                           VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    const tb_log_level level = (types & of_use) != 0 ? tb_vk_level(severity) : TB_LOG_DEBUG;
    struct tb_log *const log = (tb_log *)user;
    if (log != NULL && data != NULL && data->pMessage != NULL)
    {
        (void)tb_log_log(log, level, "vulkan: %s", data->pMessage);
    }
    return VK_FALSE;
}
/* coverage-on */

static tb_rhi_result tb_vk_create_instance(vk_device *device, bool validation, tb_rhi_error *error)
{
    const char *missing = NULL;
    /* coverage-off: only a loader older than Vulkan 1.1 lacks a global entry point */
    if (!tb_vk_bind_global(device, &missing))
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "Vulkan's loader lacks %s", missing);
    }
    /* coverage-on */
    uint32_t version = 0;
    /* coverage-off: every test machine has a Vulkan 1.3 loader */
    if (device->api.vkEnumerateInstanceVersion == NULL ||
        device->api.vkEnumerateInstanceVersion(&version) != VK_SUCCESS ||
        version < VK_API_VERSION_1_3)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                           "Vulkan %u.%u is installed; the Vulkan backend needs 1.3",
                           VK_API_VERSION_MAJOR(version), VK_API_VERSION_MINOR(version));
    }
    /* coverage-on */
    uint32_t available = 0;
    (void)device->api.vkEnumerateInstanceExtensionProperties(NULL, &available, NULL);
    VkExtensionProperties *const extensions =
        (VkExtensionProperties *)tb_calloc(available == 0 ? 1u : available, sizeof(*extensions));
    (void)device->api.vkEnumerateInstanceExtensionProperties(NULL, &available, extensions);
    const char *surface[4] = {0};
    const size_t surface_count = tb_vk_platform_surface_extensions(surface, 4);
    const char *enabled[8] = {0};
    uint32_t enabled_count = 0;
    device->surfaces = surface_count > 0 && tb_vk_has_extension(extensions, available, surface[0]);
    for (size_t i = 0; i < surface_count && device->surfaces; i++)
    {
        if (tb_vk_has_extension(extensions, available, surface[i]))
        {
            enabled[enabled_count++] = surface[i];
        }
    }
    /* Without it a surface offers sRGB alone. */
    if (device->surfaces &&
        tb_vk_has_extension(extensions, available, "VK_EXT_swapchain_colorspace"))
    {
        enabled[enabled_count++] = "VK_EXT_swapchain_colorspace";
    }
    const bool layer = validation && tb_vk_has_layer(device, tb_vk_validation_layer);
    device->debug_utils =
        validation && tb_vk_has_extension(extensions, available, "VK_EXT_debug_utils");
    if (device->debug_utils)
    {
        enabled[enabled_count++] = "VK_EXT_debug_utils";
    }
    tb_free(extensions);
    if (validation && !layer && device->log != NULL)
    {
        (void)tb_log_info(device->log, "vulkan: validation was asked for, but %s is not installed",
                          tb_vk_validation_layer);
    }
    const char *const layers[] = {tb_vk_validation_layer};
    VkApplicationInfo application = {0};
    application.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    application.pApplicationName = "Tenacious Badger";
    application.pEngineName = "badger";
    application.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo info = {0};
    info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    info.pApplicationInfo = &application;
    info.enabledLayerCount = layer ? 1u : 0u;
    info.ppEnabledLayerNames = layers;
    info.enabledExtensionCount = enabled_count;
    info.ppEnabledExtensionNames = enabled;
    const VkResult result = device->api.vkCreateInstance(&info, NULL, &device->instance);
    /* coverage-off: only a driver that refuses a call it takes on every device tested reaches this
     */
    if (result != VK_SUCCESS)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "Vulkan made no instance (%d)", (int)result);
    }
    if (!tb_vk_bind_instance(device, &missing))
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "Vulkan's instance lacks %s", missing);
    }
    /* coverage-on */
    /* coverage-off: only where VK_EXT_debug_utils is installed, with validation */
    if (device->debug_utils && device->api.vkCreateDebugUtilsMessengerEXT != NULL)
    {
        VkDebugUtilsMessengerCreateInfoEXT messenger = {0};
        messenger.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
        messenger.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                                    VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        messenger.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                                VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                                VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        messenger.pfnUserCallback = tb_vk_message;
        messenger.pUserData = device->log;
        (void)device->api.vkCreateDebugUtilsMessengerEXT(device->instance, &messenger, NULL,
                                                         &device->messenger);
    }
    /* coverage-on */
    return TB_RHI_OK;
}

/* ---------------------------------------------------------------------------
 * The physical device.
 * ------------------------------------------------------------------------- */

/* What a physical device has of what the backend asks. */
typedef struct tb_vk_candidate
{
    VkPhysicalDevice physical;
    VkPhysicalDeviceProperties properties;
    VkPhysicalDeviceDescriptorIndexingProperties indexing;
    VkPhysicalDeviceFeatures2 features;
    VkPhysicalDeviceVulkan11Features features11;
    VkPhysicalDeviceVulkan12Features features12;
    VkPhysicalDeviceVulkan13Features features13;
    uint32_t family;
    bool timestamps; /* That family's queues write the GPU's clock. */
    bool swapchain;
    bool rays; /* Acceleration structures and ray queries, as the backend uses them. */
    uint32_t most_accelerations; /* In a set updated after it is bound. */
    bool presents;               /* To the window the device is made for, or there is none. */
} tb_vk_candidate;

/* The lanes of a software driver's vectors for which it traces rays. Mesa's crashes as it
 * builds a structure where it has four, as on a processor of ARM's, and aborts where it has
 * sixteen. */
#define TB_VK_SOFTWARE_RAY_LANES 8u

/* Whether a device traces rays from any shader, through structures the bindless heap
 * holds, built with scratch as the RHI aligns it. */
static void tb_vk_query_rays(vk_device *device, const VkExtensionProperties *extensions,
                             uint32_t count, tb_vk_candidate *candidate)
{
    if (candidate->properties.apiVersion < VK_API_VERSION_1_3 ||
        !candidate->features12.bufferDeviceAddress ||
        !tb_vk_has_extension(extensions, count, "VK_KHR_acceleration_structure") ||
        !tb_vk_has_extension(extensions, count, "VK_KHR_deferred_host_operations") ||
        !tb_vk_has_extension(extensions, count, "VK_KHR_ray_query"))
    {
        return;
    }
    VkPhysicalDeviceRayQueryFeaturesKHR queries = {0};
    queries.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR;
    VkPhysicalDeviceAccelerationStructureFeaturesKHR structures = {0};
    structures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR;
    structures.pNext = &queries;
    VkPhysicalDeviceFeatures2 features = {0};
    features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    features.pNext = &structures;
    device->api.vkGetPhysicalDeviceFeatures2(candidate->physical, &features);
    VkPhysicalDeviceAccelerationStructurePropertiesKHR limits = {0};
    limits.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR;
    VkPhysicalDeviceSubgroupProperties lanes = {0};
    lanes.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES;
    limits.pNext = &lanes;
    VkPhysicalDeviceProperties2 properties = {0};
    properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    properties.pNext = &limits;
    device->api.vkGetPhysicalDeviceProperties2(candidate->physical, &properties);
    const uint32_t in_stage = limits.maxPerStageDescriptorUpdateAfterBindAccelerationStructures;
    const uint32_t in_set = limits.maxDescriptorSetUpdateAfterBindAccelerationStructures;
    candidate->most_accelerations = in_stage < in_set ? in_stage : in_set;
    const bool dependable = candidate->properties.deviceType != VK_PHYSICAL_DEVICE_TYPE_CPU ||
                            lanes.subgroupSize == TB_VK_SOFTWARE_RAY_LANES;
    candidate->rays =
        dependable && queries.rayQuery && structures.accelerationStructure &&
        structures.descriptorBindingAccelerationStructureUpdateAfterBind &&
        limits.minAccelerationStructureScratchOffsetAlignment <= TB_RHI_RAY_SCRATCH_ALIGNMENT;
}

static void tb_vk_query(vk_device *device, VkPhysicalDevice physical, VkSurfaceKHR surface,
                        tb_vk_candidate *candidate)
{
    *candidate = TB_LITERAL(tb_vk_candidate){0};
    candidate->physical = physical;
    candidate->indexing.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_PROPERTIES;
    VkPhysicalDeviceProperties2 properties = {0};
    properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    properties.pNext = &candidate->indexing;
    device->api.vkGetPhysicalDeviceProperties2(physical, &properties);
    candidate->properties = properties.properties;
    candidate->features13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    candidate->features12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    candidate->features12.pNext = &candidate->features13;
    candidate->features11.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
    candidate->features11.pNext = &candidate->features12;
    candidate->features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    candidate->features.pNext = &candidate->features11;
    if (candidate->properties.apiVersion >= VK_API_VERSION_1_3)
    {
        device->api.vkGetPhysicalDeviceFeatures2(physical, &candidate->features);
    }
    uint32_t count = 0;
    device->api.vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, NULL);
    VkQueueFamilyProperties *const families =
        (VkQueueFamilyProperties *)tb_calloc(count == 0 ? 1u : count, sizeof(*families));
    device->api.vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, families);
    candidate->family = VK_QUEUE_FAMILY_IGNORED;
    const VkFlags wanted = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
    for (uint32_t i = 0; i < count && candidate->family == VK_QUEUE_FAMILY_IGNORED; i++)
    {
        if ((families[i].queueFlags & wanted) == wanted && families[i].queueCount > 0)
        {
            candidate->family = i;
            candidate->timestamps = families[i].timestampValidBits > 0 &&
                                    candidate->properties.limits.timestampPeriod > 0.0f;
        }
    }
    tb_free(families);
    uint32_t available = 0;
    (void)device->api.vkEnumerateDeviceExtensionProperties(physical, NULL, &available, NULL);
    VkExtensionProperties *const extensions =
        (VkExtensionProperties *)tb_calloc(available == 0 ? 1u : available, sizeof(*extensions));
    (void)device->api.vkEnumerateDeviceExtensionProperties(physical, NULL, &available, extensions);
    candidate->swapchain = tb_vk_has_extension(extensions, available, "VK_KHR_swapchain");
    tb_vk_query_rays(device, extensions, available, candidate);
    tb_free(extensions);
    VkBool32 presents = VK_FALSE;
    candidate->presents = surface == VK_NULL_HANDLE ||
                          (candidate->swapchain && candidate->family != VK_QUEUE_FAMILY_IGNORED &&
                           device->api.vkGetPhysicalDeviceSurfaceSupportKHR(
                               physical, candidate->family, surface, &presents) == VK_SUCCESS &&
                           presents);
}

/* What a device lacks of what the backend needs; NULL when it lacks nothing. */
static const char *tb_vk_lacks(const tb_vk_candidate *candidate)
{
    const VkPhysicalDeviceVulkan12Features *const v12 = &candidate->features12;
    const VkPhysicalDeviceVulkan13Features *const v13 = &candidate->features13;
    /* coverage-off: every device CI and the tests run on has Vulkan 1.3 */
    if (candidate->properties.apiVersion < VK_API_VERSION_1_3)
    {
        return "Vulkan 1.3";
    }
    /* coverage-on */
    /* coverage-off: Vulkan 1.3 requires these of every device */
    if (candidate->family == VK_QUEUE_FAMILY_IGNORED)
    {
        return "a queue of graphics and compute";
    }
    if (!v13->dynamicRendering || !v13->synchronization2 || !v12->timelineSemaphore)
    {
        return "dynamic rendering, synchronization2 and timeline semaphores";
    }
    /* coverage-on */
    if (!v12->runtimeDescriptorArray || !v12->descriptorBindingPartiallyBound ||
        !v12->descriptorBindingSampledImageUpdateAfterBind ||
        !v12->descriptorBindingStorageImageUpdateAfterBind ||
        !v12->descriptorBindingStorageBufferUpdateAfterBind ||
        !v12->descriptorBindingUpdateUnusedWhilePending)
    /* coverage-off: only devices without descriptor indexing, as the Pi 5 has, lack these, and CI
     * has none */
    {
        return "descriptor indexing (runtime arrays updated after binding) for bindless heaps";
    }
    if (!candidate->features11.shaderDrawParameters ||
        !candidate->features.features.shaderSampledImageArrayDynamicIndexing ||
        !candidate->features.features.shaderStorageBufferArrayDynamicIndexing ||
        !candidate->features.features.shaderStorageImageArrayDynamicIndexing)
    {
        return "dynamic indexing of descriptor arrays and draw parameters";
    }
    if (!candidate->presents)
    {
        return "presentation to the window";
    }
    if (candidate->properties.limits.maxPushConstantsSize < TB_RHI_PUSH_CONSTANT_BYTES ||
        candidate->properties.limits.maxBoundDescriptorSets < 2)
    {
        return "128 bytes of push constants and two descriptor sets";
    }
    /* coverage-on */
    return NULL;
}

/* How much a device suits an adapter preference: higher is better. */
static int tb_vk_rank(const tb_vk_candidate *candidate, tb_rhi_adapter_preference preference)
{
    static const int high[] = {TB_ENTRY(VK_PHYSICAL_DEVICE_TYPE_OTHER, 1),
                               TB_ENTRY(VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU, 3),
                               TB_ENTRY(VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU, 4),
                               TB_ENTRY(VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU, 2),
                               TB_ENTRY(VK_PHYSICAL_DEVICE_TYPE_CPU, 0)};
    static const int low[] = {TB_ENTRY(VK_PHYSICAL_DEVICE_TYPE_OTHER, 1),
                              TB_ENTRY(VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU, 4),
                              TB_ENTRY(VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU, 3),
                              TB_ENTRY(VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU, 2),
                              TB_ENTRY(VK_PHYSICAL_DEVICE_TYPE_CPU, 0)};
    const uint32_t type = candidate->properties.deviceType;
    if (type > VK_PHYSICAL_DEVICE_TYPE_CPU)
    {
        return 0;
    }
    if (preference == TB_RHI_ADAPTER_SOFTWARE)
    {
        return type == VK_PHYSICAL_DEVICE_TYPE_CPU ? 1 : -1;
    }
    return preference == TB_RHI_ADAPTER_LOW_POWER ? low[type] : high[type];
}

static tb_rhi_result tb_vk_choose(vk_device *device, tb_rhi_adapter_preference preference,
                                  VkSurfaceKHR surface, tb_vk_candidate *chosen,
                                  tb_rhi_error *error)
{
    uint32_t count = 0;
    VkResult result = device->api.vkEnumeratePhysicalDevices(device->instance, &count, NULL);
    /* coverage-off: every test machine has a Vulkan device */
    if (result != VK_SUCCESS || count == 0)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "Vulkan found no GPU");
    }
    /* coverage-on */
    VkPhysicalDevice *const physical = (VkPhysicalDevice *)tb_calloc(count, sizeof(*physical));
    result = device->api.vkEnumeratePhysicalDevices(device->instance, &count, physical);
    tb_vk_candidate *const candidate = (tb_vk_candidate *)tb_calloc(1, sizeof(*candidate));
    int best = -1;
    char lacking[TB_RHI_MESSAGE_CAPACITY] = {0};
    for (uint32_t i = 0; i < count && (result == VK_SUCCESS || result == VK_INCOMPLETE); i++)
    {
        tb_vk_query(device, physical[i], surface, candidate);
        const char *const lacks = tb_vk_lacks(candidate);
        const int rank = tb_vk_rank(candidate, preference);
        /* coverage-off: CI has no device that lacks what the backend needs */
        if (lacks != NULL)
        {
            (void)tb_fmt_buffer(lacking, sizeof(lacking), "%s lacks %s",
                                candidate->properties.deviceName, lacks);
            if (device->log != NULL)
            {
                (void)tb_log_info(device->log, "vulkan: passed over %s", lacking);
            }
            continue;
        }
        /* coverage-on */
        if (rank > best)
        {
            best = rank;
            *chosen = *candidate;
        }
    }
    tb_free(candidate);
    tb_free(physical);
    if (best < 0)
    {
        if (preference == TB_RHI_ADAPTER_SOFTWARE && lacking[0] == '\0')
        {
            return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "Vulkan has no software adapter");
        }
        /* coverage-off: CI has a device that suits each preference */
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "no Vulkan device can run the RHI: %s",
                           lacking[0] != '\0' ? lacking : "none suits the adapter asked for");
        /* coverage-on */
    }
    return TB_RHI_OK;
}

/* ---------------------------------------------------------------------------
 * The logical device.
 * ------------------------------------------------------------------------- */

static tb_rhi_result tb_vk_create_logical(vk_device *device, tb_vk_candidate *chosen,
                                          tb_rhi_error *error)
{
    const float priority = 1.0f;
    VkDeviceQueueCreateInfo queue = {0};
    queue.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queue.queueFamilyIndex = chosen->family;
    queue.queueCount = 1;
    queue.pQueuePriorities = &priority;
    /* Enable what the backend uses of what the device has. */
    const VkPhysicalDeviceFeatures *const has = &chosen->features.features;
    VkPhysicalDeviceVulkan13Features v13 = {0};
    v13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    v13.dynamicRendering = VK_TRUE;
    v13.synchronization2 = VK_TRUE;
    v13.shaderDemoteToHelperInvocation = chosen->features13.shaderDemoteToHelperInvocation;
    VkPhysicalDeviceVulkan12Features v12 = {0};
    v12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    v12.pNext = &v13;
    v12.timelineSemaphore = VK_TRUE;
    v12.descriptorIndexing = chosen->features12.descriptorIndexing;
    v12.runtimeDescriptorArray = VK_TRUE;
    v12.descriptorBindingPartiallyBound = VK_TRUE;
    v12.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
    v12.descriptorBindingStorageImageUpdateAfterBind = VK_TRUE;
    v12.descriptorBindingStorageBufferUpdateAfterBind = VK_TRUE;
    v12.descriptorBindingUpdateUnusedWhilePending = VK_TRUE;
    v12.shaderSampledImageArrayNonUniformIndexing =
        chosen->features12.shaderSampledImageArrayNonUniformIndexing;
    v12.shaderStorageBufferArrayNonUniformIndexing =
        chosen->features12.shaderStorageBufferArrayNonUniformIndexing;
    v12.shaderStorageImageArrayNonUniformIndexing =
        chosen->features12.shaderStorageImageArrayNonUniformIndexing;
    v12.uniformBufferStandardLayout = chosen->features12.uniformBufferStandardLayout;
    v12.bufferDeviceAddress = chosen->rays ? VK_TRUE : VK_FALSE;
    VkPhysicalDeviceRayQueryFeaturesKHR queries = {0};
    queries.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR;
    queries.rayQuery = VK_TRUE;
    VkPhysicalDeviceAccelerationStructureFeaturesKHR structures = {0};
    structures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR;
    structures.pNext = &queries;
    structures.accelerationStructure = VK_TRUE;
    structures.descriptorBindingAccelerationStructureUpdateAfterBind = VK_TRUE;
    if (chosen->rays)
    {
        v13.pNext = &structures;
    }
    VkPhysicalDeviceVulkan11Features v11 = {0};
    v11.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
    v11.pNext = &v12;
    v11.shaderDrawParameters = VK_TRUE;
    VkPhysicalDeviceFeatures2 features = {0};
    features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    features.pNext = &v11;
    features.features.samplerAnisotropy = has->samplerAnisotropy;
    features.features.textureCompressionBC = has->textureCompressionBC;
    features.features.fillModeNonSolid = has->fillModeNonSolid;
    features.features.independentBlend = has->independentBlend;
    features.features.shaderSampledImageArrayDynamicIndexing = VK_TRUE;
    features.features.shaderStorageBufferArrayDynamicIndexing = VK_TRUE;
    features.features.shaderStorageImageArrayDynamicIndexing = VK_TRUE;
    features.features.shaderStorageImageReadWithoutFormat =
        has->shaderStorageImageReadWithoutFormat;
    features.features.shaderStorageImageWriteWithoutFormat =
        has->shaderStorageImageWriteWithoutFormat;
    features.features.depthBiasClamp = has->depthBiasClamp;
    const char *extensions[4] = {0};
    uint32_t extension_count = 0;
    if (chosen->swapchain && device->surfaces)
    {
        extensions[extension_count++] = "VK_KHR_swapchain";
    }
    if (chosen->rays)
    {
        extensions[extension_count++] = "VK_KHR_deferred_host_operations";
        extensions[extension_count++] = "VK_KHR_acceleration_structure";
        extensions[extension_count++] = "VK_KHR_ray_query";
    }
    VkDeviceCreateInfo info = {0};
    info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    info.pNext = &features;
    info.queueCreateInfoCount = 1;
    info.pQueueCreateInfos = &queue;
    info.enabledExtensionCount = extension_count;
    info.ppEnabledExtensionNames = extensions;
    VkResult result = device->api.vkCreateDevice(chosen->physical, &info, NULL, &device->device);
    /* coverage-off: only a driver that refuses a call it takes on every device tested reaches this
     */
    if (result != VK_SUCCESS)
    {
        return tb_vk_fail(error, result, "vkCreateDevice");
    }
    const char *missing = NULL;
    if (!tb_vk_bind_device(device, &missing))
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "the Vulkan device lacks %s", missing);
    }
    /* coverage-on */
    device->physical = chosen->physical;
    device->properties = chosen->properties;
    device->family = chosen->family;
    device->timestamps = chosen->timestamps;
    device->swapchains = chosen->swapchain && device->surfaces;
    device->rays = chosen->rays;
    device->anisotropy = has->samplerAnisotropy != 0;
    device->blocks = has->textureCompressionBC != 0;
    device->wireframe = has->fillModeNonSolid != 0;
    device->independent_blend = has->independentBlend != 0;
    device->api.vkGetPhysicalDeviceMemoryProperties(device->physical, &device->memory_properties);
    device->api.vkGetDeviceQueue(device->device, device->family, 0, &device->queue);
    VkSemaphoreTypeCreateInfo timeline = {0};
    timeline.sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
    timeline.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
    timeline.initialValue = device->first_value;
    VkSemaphoreCreateInfo semaphore = {0};
    semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    semaphore.pNext = &timeline;
    result = device->api.vkCreateSemaphore(device->device, &semaphore, NULL, &device->timeline);
    /* coverage-off: only a driver that refuses a call it takes on every device tested reaches this
     */
    if (result != VK_SUCCESS)
    {
        return tb_vk_fail(error, result, "the timeline semaphore");
    }
    /* coverage-on */
    return TB_RHI_OK;
}

/* The bindless heap: one descriptor set of the arrays shader_spirv.h
 * names, written as resources are made, and the constant buffers' layout. */
static tb_rhi_result tb_vk_create_layouts(vk_device *device, const tb_vk_candidate *chosen,
                                          uint32_t resources, uint32_t samplers,
                                          tb_rhi_error *error)
{
    const VkPhysicalDeviceDescriptorIndexingProperties *const limits = &chosen->indexing;
    if (resources > limits->maxDescriptorSetUpdateAfterBindSampledImages ||
        resources > limits->maxDescriptorSetUpdateAfterBindStorageImages ||
        resources > limits->maxDescriptorSetUpdateAfterBindStorageBuffers ||
        resources > limits->maxPerStageDescriptorUpdateAfterBindSampledImages ||
        resources > limits->maxPerStageDescriptorUpdateAfterBindStorageBuffers ||
        samplers > limits->maxDescriptorSetUpdateAfterBindSamplers ||
        samplers > limits->maxPerStageDescriptorUpdateAfterBindSamplers ||
        (uint64_t)resources * (chosen->rays ? 4u : 3u) + samplers >
            limits->maxUpdateAfterBindDescriptorsInAllPools)
    /* coverage-off: every device tested holds the heaps the RHI asks for */
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                           "%s holds at most %u bindless images and %u samplers; the device "
                           "asked for %u and %u",
                           chosen->properties.deviceName,
                           limits->maxPerStageDescriptorUpdateAfterBindSampledImages,
                           limits->maxPerStageDescriptorUpdateAfterBindSamplers, resources,
                           samplers);
    }
    /* coverage-on */
    const VkFlags stages = VK_SHADER_STAGE_ALL;
    const VkDescriptorSetLayoutBinding bindings[TB_SPIRV_HEAP_BINDINGS] = {
        {TB_SPIRV_SAMPLED_IMAGE_BINDING, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, resources, stages, NULL},
        {TB_SPIRV_STORAGE_IMAGE_BINDING, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, resources, stages, NULL},
        {TB_SPIRV_BUFFER_BINDING, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, resources, stages, NULL},
        {TB_SPIRV_SAMPLER_BINDING, VK_DESCRIPTOR_TYPE_SAMPLER, samplers, stages, NULL},
        {TB_SPIRV_ACCELERATION_BINDING, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, resources,
         stages, NULL}};
    /* The last is a device's that traces rays alone. */
    const uint32_t binding_count =
        chosen->rays ? TB_SPIRV_HEAP_BINDINGS : TB_SPIRV_HEAP_BINDINGS - 1u;
    const VkFlags flag = VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT |
                         VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT |
                         VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT;
    const VkFlags flags[TB_SPIRV_HEAP_BINDINGS] = {flag, flag, flag, flag, flag};
    VkDescriptorSetLayoutBindingFlagsCreateInfo binding_flags = {0};
    binding_flags.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO;
    binding_flags.bindingCount = binding_count;
    binding_flags.pBindingFlags = flags;
    VkDescriptorSetLayoutCreateInfo heap = {0};
    heap.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    heap.pNext = &binding_flags;
    heap.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
    heap.bindingCount = binding_count;
    heap.pBindings = bindings;
    VkResult result =
        device->api.vkCreateDescriptorSetLayout(device->device, &heap, NULL, &device->heap_layout);
    const VkDescriptorSetLayoutBinding constants[TB_RHI_CONSTANT_BUFFER_SLOTS] = {
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, stages, NULL},
        {1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, stages, NULL}};
    VkDescriptorSetLayoutCreateInfo constant = {0};
    constant.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    constant.bindingCount = TB_RHI_CONSTANT_BUFFER_SLOTS;
    constant.pBindings = constants;
    if (result == VK_SUCCESS)
    {
        result = device->api.vkCreateDescriptorSetLayout(device->device, &constant, NULL,
                                                         &device->constant_layout);
    }
    const VkDescriptorSetLayout sets[2] = {device->heap_layout, device->constant_layout};
    const VkPushConstantRange push = {stages, 0, TB_RHI_PUSH_CONSTANT_BYTES};
    VkPipelineLayoutCreateInfo layout = {0};
    layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout.setLayoutCount = 2;
    layout.pSetLayouts = sets;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &push;
    if (result == VK_SUCCESS)
    {
        result = device->api.vkCreatePipelineLayout(device->device, &layout, NULL, &device->layout);
    }
    const VkDescriptorPoolSize sizes[] = {
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, resources},
        {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, resources},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, resources},
        {VK_DESCRIPTOR_TYPE_SAMPLER, samplers},
        {VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, resources}};
    VkDescriptorPoolCreateInfo pool = {0};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
    pool.maxSets = 1;
    pool.poolSizeCount = binding_count;
    pool.pPoolSizes = sizes;
    if (result == VK_SUCCESS)
    {
        result =
            device->api.vkCreateDescriptorPool(device->device, &pool, NULL, &device->heap_pool);
    }
    VkDescriptorSetAllocateInfo allocate = {0};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = device->heap_pool;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &device->heap_layout;
    if (result == VK_SUCCESS)
    {
        result = device->api.vkAllocateDescriptorSets(device->device, &allocate, &device->heap);
    }
    /* coverage-off: only a driver that refuses a call it takes on every device tested reaches this
     */
    if (result != VK_SUCCESS)
    {
        return tb_vk_fail(error, result, "the bindless heap");
    }
    /* coverage-on */
    device->heap_resources = resources;
    device->heap_samplers = samplers;
    return TB_RHI_OK;
}

void tb_vk_heap_write(vk_device *device, uint32_t binding, uint32_t index,
                      const VkDescriptorImageInfo *image, const VkDescriptorBufferInfo *buffer)
{
    static const uint32_t types[TB_SPIRV_ACCELERATION_BINDING] = {
        VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
        VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_DESCRIPTOR_TYPE_SAMPLER};
    TB_ASSERT(binding < TB_SPIRV_ACCELERATION_BINDING);
    VkWriteDescriptorSet write = {0};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = device->heap;
    write.dstBinding = binding;
    write.dstArrayElement = index;
    write.descriptorCount = 1;
    write.descriptorType = types[binding];
    write.pImageInfo = image;
    write.pBufferInfo = buffer;
    tb_mutex_lock(&device->heap_lock);
    device->api.vkUpdateDescriptorSets(device->device, 1, &write, 0, NULL);
    tb_mutex_unlock(&device->heap_lock);
}

void tb_vk_heap_write_acceleration(vk_device *device, uint32_t index,
                                   const VkWriteDescriptorSetAccelerationStructureKHR *structure)
{
    VkWriteDescriptorSet write = {0};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.pNext = structure;
    write.dstSet = device->heap;
    write.dstBinding = TB_SPIRV_ACCELERATION_BINDING;
    write.dstArrayElement = index;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
    tb_mutex_lock(&device->heap_lock);
    device->api.vkUpdateDescriptorSets(device->device, 1, &write, 0, NULL);
    tb_mutex_unlock(&device->heap_lock);
}

/* The uniform buffer a constant-buffer slot reads before one is bound. */
static tb_rhi_result tb_vk_create_empty(vk_device *device, tb_rhi_error *error)
{
    VkBufferCreateInfo info = {0};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = TB_RHI_CONSTANT_ALIGNMENT;
    info.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
    VkResult result =
        device->api.vkCreateBuffer(device->device, &info, NULL, &device->empty_buffer);
    /* coverage-off: only a driver that refuses a call it takes on every device tested reaches this
     */
    if (result != VK_SUCCESS)
    {
        return tb_vk_fail(error, result, "the empty constant buffer");
    }
    /* coverage-on */
    VkMemoryRequirements requirements = {0};
    device->api.vkGetBufferMemoryRequirements(device->device, device->empty_buffer, &requirements);
    const tb_rhi_result made = tb_vk_memory_allocate(device, &requirements, TB_RHI_MEMORY_UPLOAD,
                                                     true, &device->empty_memory, error);
    /* coverage-off: only a driver that refuses a call it takes on every device tested reaches this
     */
    if (made != TB_RHI_OK)
    {
        return made;
    }
    memset(device->empty_memory.mapped, 0, TB_RHI_CONSTANT_ALIGNMENT);
    /* coverage-on */
    result =
        device->api.vkBindBufferMemory(device->device, device->empty_buffer,
                                       device->empty_memory.memory, device->empty_memory.offset);
    return result == VK_SUCCESS ? TB_RHI_OK : tb_vk_fail(error, result, "vkBindBufferMemory");
}

static void tb_vk_describe(const vk_device *device, tb_rhi_device_info *info)
{
    const VkPhysicalDeviceProperties *const properties = &device->properties;
    (void)tb_fmt_buffer(info->adapter, sizeof(info->adapter), "%s", properties->deviceName);
    info->vendor = properties->vendorID;
    info->software = properties->deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU;
    info->integrated = properties->deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
    info->video_memory = 0;
    for (uint32_t i = 0; i < device->memory_properties.memoryHeapCount; i++)
    {
        const VkMemoryHeap *const heap = &device->memory_properties.memoryHeaps[i];
        if ((heap->flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0 && !info->software)
        {
            info->video_memory += heap->size;
        }
    }
    info->features = TB_RHI_FEATURE_BINDLESS | TB_RHI_FEATURE_HEAP_INDICES |
                     TB_RHI_FEATURE_DEVICE_RECOVERY | TB_RHI_FEATURE_DEVICE_RECREATE;
    info->features |= device->blocks ? TB_RHI_FEATURE_BLOCK_COMPRESSION : 0u;
    if (device->rays)
    {
        info->features |= TB_RHI_FEATURE_RAY_QUERY;
    }
    /* The shader model whose descriptor heaps the bindless arrays stand for. */
    info->shader_model = 66;
    info->max_texture_size = properties->limits.maxImageDimension2D;
    if (device->timestamps)
    {
        info->features |= TB_RHI_FEATURE_TIMESTAMPS;
        info->timestamp_frequency =
            (uint64_t)(1000000000.0 / (double)properties->limits.timestampPeriod);
    }
}

static void tb_vk_device_destroy(void *state)
{
    vk_device *const device = (vk_device *)state;
    tb_vk_platform_forget_display(device);
    if (device->device != NULL)
    {
        (void)device->api.vkDeviceWaitIdle(device->device);
        tb_vk_release_lists(device);
        if (device->setup_pool != VK_NULL_HANDLE)
        {
            device->api.vkDestroyCommandPool(device->device, device->setup_pool, NULL);
        }
        if (device->empty_buffer != VK_NULL_HANDLE)
        {
            device->api.vkDestroyBuffer(device->device, device->empty_buffer, NULL);
        }
        tb_vk_memory_free(device, &device->empty_memory);
        if (device->heap_pool != VK_NULL_HANDLE)
        {
            device->api.vkDestroyDescriptorPool(device->device, device->heap_pool, NULL);
        }
        if (device->layout != VK_NULL_HANDLE)
        {
            device->api.vkDestroyPipelineLayout(device->device, device->layout, NULL);
        }
        if (device->constant_layout != VK_NULL_HANDLE)
        {
            device->api.vkDestroyDescriptorSetLayout(device->device, device->constant_layout, NULL);
        }
        if (device->heap_layout != VK_NULL_HANDLE)
        {
            device->api.vkDestroyDescriptorSetLayout(device->device, device->heap_layout, NULL);
        }
        if (device->timeline != VK_NULL_HANDLE)
        {
            device->api.vkDestroySemaphore(device->device, device->timeline, NULL);
        }
        tb_vk_memory_release(device);
        device->api.vkDestroyDevice(device->device, NULL);
    }
    if (device->instance_users != NULL && *device->instance_users > 1)
    {
        /* Another device, made again after loss, goes on with the instance. */
        (*device->instance_users)--;
        tb_free(device->setup);
        tb_free(device->setup_aspects);
        tb_free(device);
        return;
    }
    tb_free(device->instance_users);
    if (device->messenger != VK_NULL_HANDLE && device->api.vkDestroyDebugUtilsMessengerEXT != NULL)
    {
        device->api.vkDestroyDebugUtilsMessengerEXT(device->instance, device->messenger, NULL);
    }
    if (device->instance != NULL)
    {
        device->api.vkDestroyInstance(device->instance, NULL);
    }
    tb_library_close(device->library);
    tb_free(device->setup);
    tb_free(device->setup_aspects);
    tb_free(device);
}

/* Presentation: swap chains of the platform's surfaces. */

static tb_rhi_result tb_vk_finish(vk_device *device, tb_vk_candidate *chosen,
                                  const tb_rhi_device_info *info, tb_rhi_error *error);

static tb_rhi_result tb_vk_device_create(struct tb_window *window,
                                         const tb_rhi_device_options *options, void **state,
                                         tb_rhi_device_info *info, tb_rhi_error *error)
{
    vk_device *const device = (vk_device *)tb_calloc(1, sizeof(*device));
    tb_vk_candidate *const chosen = (tb_vk_candidate *)tb_calloc(1, sizeof(*chosen));
    device->log = options->log;
    tb_rhi_result made = tb_vk_open(device, error);
    if (made == TB_RHI_OK)
    {
        made = tb_vk_create_instance(device, options->validation, error);
    }
    device->instance_users = (uint32_t *)tb_calloc(1, sizeof(*device->instance_users));
    *device->instance_users = 1;
    /* A surface of the window, to ask which queues present to it. */
    VkSurfaceKHR probe = VK_NULL_HANDLE;
    if (made == TB_RHI_OK && window != NULL)
    {
        made = device->surfaces ? tb_vk_platform_surface(device, window, &probe, error)
                                : tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                                              "the Vulkan loader makes no surfaces of windows");
    }
    if (made == TB_RHI_OK)
    {
        made = tb_vk_choose(device, options->adapter, probe, chosen, error);
    }
    if (probe != VK_NULL_HANDLE)
    {
        device->api.vkDestroySurfaceKHR(device->instance, probe, NULL);
    }
    if (made == TB_RHI_OK)
    {
        made = tb_vk_finish(device, chosen, info, error);
    }
    tb_free(chosen);
    /* coverage-off: the machines the tests run on make a device */
    if (made != TB_RHI_OK)
    {
        tb_vk_device_destroy(device);
        return made;
    }
    /* coverage-on */
    tb_vk_describe(device, info);
    *state = device;
    return TB_RHI_OK;
}

/* A device made again on the same adapter, sharing its
 * loader and instance, its timeline going on from the submission that was
 * last; its objects are made again by the RHI. */
static tb_rhi_result tb_vk_device_replacement(void *old, const tb_rhi_device_info *info,
                                              uint64_t submission, void **replacement,
                                              tb_rhi_error *error)
{
    const vk_device *const previous = (const vk_device *)old;
    vk_device *const device = (vk_device *)tb_calloc(1, sizeof(*device));
    tb_vk_candidate *const chosen = (tb_vk_candidate *)tb_calloc(1, sizeof(*chosen));
    device->log = previous->log;
    device->library = previous->library;
    device->get_instance_proc = previous->get_instance_proc;
    device->api = previous->api;
    device->instance = previous->instance;
    device->instance_users = previous->instance_users;
    (*device->instance_users)++;
    device->messenger = previous->messenger;
    device->debug_utils = previous->debug_utils;
    device->surfaces = previous->surfaces;
    device->first_value = submission;
    tb_vk_query(device, previous->physical, VK_NULL_HANDLE, chosen);
    chosen->family = previous->family;
    tb_rhi_device_info described = *info;
    const tb_rhi_result made = tb_vk_finish(device, chosen, &described, error);
    tb_free(chosen);
    /* coverage-off: only a device whose adapter refuses a second device fails here */
    if (made != TB_RHI_OK)
    {
        tb_vk_device_destroy(device);
        return made;
    }
    /* coverage-on */
    *replacement = device;
    return TB_RHI_OK;
}

/* What a device has once its adapter is chosen: the logical device and its
 * queue, the one pipeline layout and the bindless heap, the constant
 * buffer that slots read before one is bound, and the commands that set up
 * new images. */
static tb_rhi_result tb_vk_finish(vk_device *device, tb_vk_candidate *chosen,
                                  const tb_rhi_device_info *info, tb_rhi_error *error)
{
    /* A heap larger than the device has of structures goes without rays. */
    chosen->rays = chosen->rays && info->bindless_resources <= chosen->most_accelerations;
    tb_rhi_result made = tb_vk_create_logical(device, chosen, error);
    if (made == TB_RHI_OK)
    {
        device->memory.granularity = device->properties.limits.bufferImageGranularity;
        made = tb_vk_create_layouts(device, chosen, info->bindless_resources,
                                    info->bindless_samplers, error);
    }
    if (made == TB_RHI_OK)
    {
        made = tb_vk_create_empty(device, error);
    }
    if (made == TB_RHI_OK)
    {
        VkCommandPoolCreateInfo pool = {0};
        pool.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pool.queueFamilyIndex = device->family;
        VkResult result =
            device->api.vkCreateCommandPool(device->device, &pool, NULL, &device->setup_pool);
        VkCommandBufferAllocateInfo buffers = {0};
        buffers.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        buffers.commandPool = device->setup_pool;
        buffers.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        buffers.commandBufferCount =
            sizeof(device->setup_buffers) / sizeof(device->setup_buffers[0]);
        if (result == VK_SUCCESS)
        {
            result = device->api.vkAllocateCommandBuffers(device->device, &buffers,
                                                          device->setup_buffers);
        }
        made = result == VK_SUCCESS ? TB_RHI_OK : tb_vk_fail(error, result, "the setup commands");
    }
    return made;
}

/* ---------------------------------------------------------------------------
 * Submissions.
 * ------------------------------------------------------------------------- */

void tb_vk_setup_image(vk_device *device, VkImage image, VkFlags aspect)
{
    tb_mutex_lock(&device->lists_lock);
    if (device->setup_count == device->setup_capacity)
    {
        device->setup_capacity = device->setup_capacity == 0 ? 16u : device->setup_capacity * 2u;
        device->setup =
            (VkImage *)tb_realloc_array(device->setup, device->setup_capacity, sizeof(VkImage));
        device->setup_aspects = (VkFlags *)tb_realloc_array(
            device->setup_aspects, device->setup_capacity, sizeof(VkFlags));
    }
    device->setup[device->setup_count] = image;
    device->setup_aspects[device->setup_count] = aspect;
    device->setup_count++;
    tb_mutex_unlock(&device->lists_lock);
}

void tb_vk_forget_image(vk_device *device, VkImage image)
{
    tb_mutex_lock(&device->lists_lock);
    for (size_t i = 0; i < device->setup_count; i++)
    {
        if (device->setup[i] == image)
        {
            device->setup[i] = device->setup[device->setup_count - 1];
            device->setup_aspects[i] = device->setup_aspects[device->setup_count - 1];
            device->setup_count--;
            break;
        }
    }
    tb_mutex_unlock(&device->lists_lock);
}

/* Record the images made since the last submission into the general layout,
 * in a command buffer the GPU is done with; VK_NULL_HANDLE for none. The
 * queue's lock is held. */
static VkCommandBuffer tb_vk_record_setup(vk_device *device, uint64_t submission)
{
    tb_mutex_lock(&device->lists_lock);
    const size_t count = device->setup_count;
    if (count == 0)
    {
        tb_mutex_unlock(&device->lists_lock);
        return NULL;
    }
    const size_t slots = sizeof(device->setup_buffers) / sizeof(device->setup_buffers[0]);
    uint64_t completed = 0;
    (void)device->api.vkGetSemaphoreCounterValue(device->device, device->timeline, &completed);
    size_t slot = slots;
    for (size_t i = 0; i < slots && slot == slots; i++)
    {
        if (device->setup_submissions[i] <= completed)
        {
            slot = i;
        }
    }
    /* coverage-off: only four submissions of new images still running at once wait here */
    if (slot == slots)
    {
        /* Each is still running: wait for the oldest. */
        slot = 0;
        for (size_t i = 1; i < slots; i++)
        {
            slot = device->setup_submissions[i] < device->setup_submissions[slot] ? i : slot;
        }
        VkSemaphoreWaitInfo wait = {0};
        wait.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
        wait.semaphoreCount = 1;
        wait.pSemaphores = &device->timeline;
        wait.pValues = &device->setup_submissions[slot];
        (void)device->api.vkWaitSemaphores(device->device, &wait, UINT64_MAX);
    }
    /* coverage-on */
    const VkCommandBuffer buffer = device->setup_buffers[slot];
    device->setup_submissions[slot] = submission;
    VkCommandBufferBeginInfo begin = {0};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    (void)device->api.vkBeginCommandBuffer(buffer, &begin);
    enum
    {
        BATCH = 64
    };
    VkImageMemoryBarrier2 barriers[BATCH] = TB_ZERO;
    for (size_t at = 0; at < count; at += BATCH)
    {
        const size_t batch = count - at < BATCH ? count - at : BATCH;
        for (size_t i = 0; i < batch; i++)
        {
            VkImageMemoryBarrier2 *const barrier = &barriers[i];
            *barrier = TB_LITERAL(VkImageMemoryBarrier2){0};
            barrier->sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
            barrier->dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            barrier->dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
            barrier->oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            barrier->newLayout = VK_IMAGE_LAYOUT_GENERAL;
            barrier->srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier->dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier->image = device->setup[at + i];
            barrier->subresourceRange.aspectMask = device->setup_aspects[at + i];
            barrier->subresourceRange.levelCount = VK_REMAINING_MIP_LEVELS;
            barrier->subresourceRange.layerCount = VK_REMAINING_ARRAY_LAYERS;
        }
        VkDependencyInfo dependency = {0};
        dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        dependency.imageMemoryBarrierCount = (uint32_t)batch;
        dependency.pImageMemoryBarriers = barriers;
        device->api.vkCmdPipelineBarrier2(buffer, &dependency);
    }
    device->setup_count = 0;
    tb_mutex_unlock(&device->lists_lock);
    (void)device->api.vkEndCommandBuffer(buffer);
    return buffer;
}

/* The last list of a submission ends with what makes its writes visible to
 * the host, which reads readback memory once the submission is done. */
static void tb_vk_end_for_host(vk_device *device, VkCommandBuffer buffer)
{
    VkMemoryBarrier2 barrier = {0};
    barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
    VkDependencyInfo dependency = {0};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &barrier;
    device->api.vkCmdPipelineBarrier2(buffer, &dependency);
}

tb_rhi_result tb_vk_submit(void *state, void *const *lists, size_t count, uint64_t submission)
{
    enum
    {
        BATCH = 64
    };
    vk_device *const device = (vk_device *)state;
    /* The setup list and the caller's: on the stack for a usual count, on
     * the heap for more, so that a submission holds any count of lists. */
    VkCommandBufferSubmitInfo batch[BATCH + 1] = TB_ZERO;
    VkCommandBufferSubmitInfo *buffers = batch;
    bool failed = false;
    TB_ASSERT_MSG(count < UINT32_MAX, "more lists than one submission holds");
    if (count > BATCH)
    {
        buffers = (VkCommandBufferSubmitInfo *)tb_calloc(count + 1, sizeof(*buffers));
    }
    tb_mutex_lock(&device->queue_lock);
    uint32_t at = 0;
    const VkCommandBuffer setup = tb_vk_record_setup(device, submission);
    if (setup != NULL)
    {
        buffers[at].sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
        buffers[at].commandBuffer = setup;
        at++;
    }
    for (size_t i = 0; i < count; i++)
    {
        vk_list *const list = (vk_list *)lists[i];
        tb_vk_resolve_timestamps(list);
        if (i + 1 == count)
        {
            tb_vk_end_for_host(device, list->buffer);
        }
        failed =
            failed || list->failed || device->api.vkEndCommandBuffer(list->buffer) != VK_SUCCESS;
        buffers[at].sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
        buffers[at].commandBuffer = list->buffer;
        at++;
    }
    VkSemaphoreSubmitInfo signal = {0};
    signal.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    signal.semaphore = device->timeline;
    signal.value = submission;
    signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    VkSubmitInfo2 info = {0};
    info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
    info.commandBufferInfoCount = failed ? (setup != NULL ? 1u : 0u) : at;
    info.pCommandBufferInfos = buffers;
    info.signalSemaphoreInfoCount = 1;
    info.pSignalSemaphoreInfos = &signal;
    const VkResult result = device->api.vkQueueSubmit2(device->queue, 1, &info, VK_NULL_HANDLE);
    tb_mutex_unlock(&device->queue_lock);
    if (buffers != batch)
    {
        tb_free(buffers);
    }
    for (size_t i = 0; i < count; i++)
    {
        vk_list *const list = (vk_list *)lists[i];
        list->submission = submission;
        tb_vk_list_discard(device, list);
    }
    /* coverage-off: only a lost device fails a submission */
    if (result == VK_ERROR_DEVICE_LOST)
    {
        device->lost = true;
    }
    if (result != VK_SUCCESS || device->lost)
    {
        return TB_RHI_DEVICE_LOST;
    }
    /* coverage-on */
    return failed ? TB_RHI_OUT_OF_MEMORY : TB_RHI_OK;
}

uint64_t tb_vk_completed(void *state)
{
    vk_device *const device = (vk_device *)state;
    uint64_t value = 0;
    if (device->api.vkGetSemaphoreCounterValue(device->device, device->timeline, &value) ==
        VK_ERROR_DEVICE_LOST)
    {
        device->lost = true;
    }
    return value;
}

tb_rhi_result tb_vk_wait(void *state, uint64_t submission)
{
    vk_device *const device = (vk_device *)state;
    VkSemaphoreWaitInfo wait = {0};
    wait.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
    wait.semaphoreCount = 1;
    wait.pSemaphores = &device->timeline;
    wait.pValues = &submission;
    const VkResult result = device->api.vkWaitSemaphores(device->device, &wait, UINT64_MAX);
    if (result == VK_ERROR_DEVICE_LOST)
    {
        device->lost = true;
    }
    return result == VK_SUCCESS && !device->lost ? TB_RHI_OK : TB_RHI_DEVICE_LOST;
}

const tb_rhi_backend_table tb_rhi_vulkan_backend = {
    .backend = TB_RHI_BACKEND_VULKAN,
    .device_create = tb_vk_device_create,
    .device_destroy = tb_vk_device_destroy,
    .device_replacement = tb_vk_device_replacement,
    .device_copy = tb_vk_device_copy,
    .buffer_create = tb_vk_buffer_create,
    .buffer_destroy = tb_vk_buffer_destroy,
    .buffer_write = tb_vk_buffer_write,
    .buffer_read = tb_vk_buffer_read,
    .texture_create = tb_vk_texture_create,
    .texture_destroy = tb_vk_texture_destroy,
    .sampler_create = tb_vk_sampler_create,
    .sampler_destroy = tb_vk_sampler_destroy,
    .shader_create = tb_vk_shader_create,
    .shader_destroy = tb_vk_shader_destroy,
    .graphics_pipeline_create = tb_vk_graphics_pipeline_create,
    .compute_pipeline_create = tb_vk_compute_pipeline_create,
    .pipeline_destroy = tb_vk_pipeline_destroy,
    .display_of = tb_vk_display_of,
    .swap_chain_create = tb_vk_swap_chain_create,
    .swap_chain_destroy = tb_vk_swap_chain_destroy,
    .swap_chain_current = tb_vk_swap_chain_current,
    .swap_chain_present = tb_vk_swap_chain_present,
    .swap_chain_resize = tb_vk_swap_chain_resize,
    .list_begin = tb_vk_list_begin,
    .list_discard = tb_vk_list_discard,
    .submit = tb_vk_submit,
    .completed = tb_vk_completed,
    .wait = tb_vk_wait,
    .cmd_barriers = tb_vk_cmd_barriers,
    .cmd_begin_pass = tb_vk_cmd_begin_pass,
    .cmd_end_pass = tb_vk_cmd_end_pass,
    .cmd_viewport = tb_vk_cmd_viewport,
    .cmd_scissor = tb_vk_cmd_scissor,
    .cmd_pipeline = tb_vk_cmd_pipeline,
    .cmd_push_constants = tb_vk_cmd_push_constants,
    .cmd_constant_buffer = tb_vk_cmd_constant_buffer,
    .cmd_vertex_buffer = tb_vk_cmd_vertex_buffer,
    .cmd_index_buffer = tb_vk_cmd_index_buffer,
    .cmd_draw = tb_vk_cmd_draw,
    .cmd_draw_indexed = tb_vk_cmd_draw_indexed,
    .cmd_dispatch = tb_vk_cmd_dispatch,
    .cmd_copy_buffer = tb_vk_cmd_copy_buffer,
    .cmd_copy_buffer_to_texture = tb_vk_cmd_copy_buffer_to_texture,
    .cmd_copy_texture_to_buffer = tb_vk_cmd_copy_texture_to_buffer,
    .cmd_timestamp = tb_vk_cmd_timestamp,
    .cmd_begin_marker = tb_vk_cmd_begin_marker,
    .cmd_end_marker = tb_vk_cmd_end_marker,
    .rays = &tb_vk_rays,
};
