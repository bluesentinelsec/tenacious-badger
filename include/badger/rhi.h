/** @file rhi.h
 * @brief The render hardware interface: one interface to every graphics API.
 *
 * The RHI is what the renderer draws through. It is shaped after the explicit
 * APIs (D3D12, Vulkan and Metal), as Unreal's RHI is: a device, resources,
 * pipelines, command lists that any thread records, and submissions the GPU
 * runs in order. Each backend implements it behind a function table, and the
 * renderer never names a graphics API.
 *
 * @code
 * tb_rhi_device *device = NULL;
 * tb_rhi_error error = TB_RHI_ERROR_INIT;
 * const tb_rhi_device_options options = {.backend = TB_RHI_BACKEND_D3D12};
 * if (tb_rhi_device_create(&options, &device, &error) != TB_RHI_OK)
 * {
 *     report(error.message);
 * }
 * tb_rhi_swap_chain *chain = NULL;
 * (void)tb_rhi_swap_chain_create(device, window, &(tb_rhi_swap_chain_desc){.vsync = true},
 *                                &chain, &error);
 *
 * tb_rhi_command_list *list = tb_rhi_command_list_begin(device);
 * const tb_rhi_texture target = tb_rhi_swap_chain_current(chain);
 * tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.texture = target,
 *                                            .before = TB_RHI_STATE_PRESENT,
 *                                            .after = TB_RHI_STATE_RENDER_TARGET});
 * tb_rhi_cmd_begin_pass(list, &(tb_rhi_pass){
 *     .color_count = 1,
 *     .colors = {{.texture = target, .load = TB_RHI_LOAD_CLEAR, .clear = {0, 0, 0, 1}}}});
 * ...
 * tb_rhi_cmd_end_pass(list);
 * tb_rhi_cmd_barrier(list, &(tb_rhi_barrier){.texture = target,
 *                                            .before = TB_RHI_STATE_RENDER_TARGET,
 *                                            .after = TB_RHI_STATE_PRESENT});
 * uint64_t submission = 0;
 * if (tb_rhi_submit(device, &list, 1, &submission) != TB_RHI_OK) { ... }
 * (void)tb_rhi_swap_chain_present(chain);
 * @endcode
 *
 * **Handles.** Buffers, textures, samplers, shaders and pipelines are named
 * by handles, not pointers. The RHI keeps a description of every object
 * apart from any backend, so a later change can rebuild them all on another
 * backend, and a game's handles stay valid across the switch. A handle whose
 * object is destroyed is stale, and using it is a contract violation caught
 * in every build. The zero handle names nothing.
 *
 * **Bindless resources.** Shaders reach resources through indices, as
 * Shader Model 6.6 does with `ResourceDescriptorHeap` and
 * `SamplerDescriptorHeap`. Every buffer, texture and sampler has an index for
 * each way a shader reads or writes it (tb_rhi_texture_index() and its
 * peers), given when it is created and kept until it is destroyed. A draw
 * gives its indices to its shaders in push constants (register `b0`, up to
 * #TB_RHI_PUSH_CONSTANT_BYTES), or in constant buffers bound at `b1` and `b2`.
 * There are no binding layouts to declare: every pipeline shares one.
 *
 * **Submissions.** tb_rhi_submit() hands recorded command lists to the GPU,
 * says whether the backend took them, and gives a number that grows with
 * every submission. tb_rhi_completed()
 * says how far the GPU has come, and tb_rhi_wait() waits for a number.
 *
 * **Lifetimes.** Destroying an object takes its handle away at once; the
 * backend's object goes when the GPU has finished every submission made up
 * to then. A caller destroys an object only once the command lists that use
 * it are submitted.
 *
 * **States.** A command list states each resource's change of state in a
 * barrier, before and after, as D3D12's and Vulkan's do; the render graph
 * works out which. A new resource starts in #TB_RHI_STATE_COMMON, and a swap
 * chain's image in #TB_RHI_STATE_PRESENT.
 *
 * **Missing features** are capabilities, never failures: tb_rhi_device_info()
 * says what a device has, and a caller falls back.
 *
 * @par Layer
 * Primitive: each call does what it says, and none decides when a frame begins, what is
 * drawn in it or which state a resource should be in. The productivity layer over it is in
 * two steps: the render graph (badger/render_graph.h) works out barriers and memory, and
 * the renderer (badger/renderer.h) draws a scene. A program may use this one alone, and
 * tb_renderer_device() gives the renderer's to one that mixes them.
 *
 * @par Threading
 * Thread-safe: every function but these may be called from any thread.
 * Each command list is externally synchronized: one thread records it at a
 * time, and many threads record different lists at once. A swap chain is
 * stage-owned by the thread that presents it, and tb_rhi_device_destroy() by
 * the thread that created the device, when no other thread uses it.
 */
#ifndef TB_RHI_H
#define TB_RHI_H

#include "badger/api.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct tb_log;
struct tb_window;

/** @brief A device: one GPU, through one backend. Created by
 * tb_rhi_device_create(); owned by the caller; destroyed by
 * tb_rhi_device_destroy(). */
typedef struct tb_rhi_device tb_rhi_device;

/** @brief A swap chain: the images a window shows. Created by
 * tb_rhi_swap_chain_create(); owned by the caller; destroyed by
 * tb_rhi_swap_chain_destroy() before its device and its window. */
typedef struct tb_rhi_swap_chain tb_rhi_swap_chain;

/** @brief A list of commands being recorded. Begun by
 * tb_rhi_command_list_begin(); owned by its device; given back by
 * tb_rhi_submit() or tb_rhi_command_list_discard(). */
typedef struct tb_rhi_command_list tb_rhi_command_list;

/** @brief A buffer. Zero names none. */
typedef struct tb_rhi_buffer
{
    uint32_t index;      /**< The slot of the object; private. */
    uint32_t generation; /**< Which object of the slot; private. Zero names none. */
} tb_rhi_buffer;

/** @brief A texture. Zero names none. */
typedef struct tb_rhi_texture
{
    uint32_t index;      /**< The slot of the object; private. */
    uint32_t generation; /**< Which object of the slot; private. Zero names none. */
} tb_rhi_texture;

/** @brief A sampler. Zero names none. */
typedef struct tb_rhi_sampler
{
    uint32_t index;      /**< The slot of the object; private. */
    uint32_t generation; /**< Which object of the slot; private. Zero names none. */
} tb_rhi_sampler;

/** @brief A shader: the bytes one backend runs for one entry point. Zero
 * names none. */
typedef struct tb_rhi_shader
{
    uint32_t index;      /**< The slot of the object; private. */
    uint32_t generation; /**< Which object of the slot; private. Zero names none. */
} tb_rhi_shader;

/** @brief A pipeline: shaders and the fixed state they run with. Zero names
 * none. */
typedef struct tb_rhi_pipeline
{
    uint32_t index;      /**< The slot of the object; private. */
    uint32_t generation; /**< Which object of the slot; private. Zero names none. */
} tb_rhi_pipeline;

/** @brief The graphics API a device draws through. The values are those of
 * the `graphics.renderer` setting's choices. */
typedef enum tb_rhi_backend
{
    TB_RHI_BACKEND_AUTOMATIC, /**< The platform's best that is available. */
    TB_RHI_BACKEND_D3D12,     /**< Direct3D 12, on Windows. */
    TB_RHI_BACKEND_D3D11,     /**< Direct3D 11, on Windows. */
    TB_RHI_BACKEND_VULKAN,    /**< Vulkan, on Windows and Linux. */
    TB_RHI_BACKEND_OPENGL,    /**< OpenGL, everywhere. */
    TB_RHI_BACKEND_METAL,     /**< Metal, on macOS. */
    TB_RHI_BACKEND_SOFTWARE,  /**< The engine's own, on the CPU. */
    /** Accepts every call and draws nothing, as Unreal's null RHI does: for
     * servers, tools, and tests of what sits above the RHI. */
    TB_RHI_BACKEND_NULL,
    TB_RHI_BACKEND_COUNT /**< How many backends there are. */
} tb_rhi_backend;

/** @brief What a call came to. */
typedef enum tb_rhi_result
{
    TB_RHI_OK,            /**< Done. */
    TB_RHI_UNAVAILABLE,   /**< The backend, its library, or a GPU it needs is not there. A
                             capability, not a fault; the message says why. */
    TB_RHI_OUT_OF_MEMORY, /**< The GPU's memory, or the system's, ran out. */
    TB_RHI_DEVICE_LOST,   /**< The device was removed or reset; make a new one. */
    TB_RHI_SYSTEM_ERROR   /**< The graphics API refused, the caller's input or the call; the
                             message says how. */
} tb_rhi_result;

/** @brief Bytes of an error's message, its NUL included. */
#define TB_RHI_MESSAGE_CAPACITY 256

/** @brief Why a call failed. */
typedef struct tb_rhi_error
{
    tb_rhi_result result; /**< As the function returned. */
    /** What went wrong, in UTF-8: "d3d12.dll: no device supports feature level 12_0". */
    char message[TB_RHI_MESSAGE_CAPACITY];
} tb_rhi_error;

/** @brief An error before a call. */
#define TB_RHI_ERROR_INIT {TB_RHI_OK, {0}}

/** @brief Bytes of push constants a draw or dispatch gives its shaders. */
#define TB_RHI_PUSH_CONSTANT_BYTES 128u
/** @brief Constant buffers a command list binds, at `b1` and up. */
#define TB_RHI_CONSTANT_BUFFER_SLOTS 2u
/** @brief Color targets of a pass or a pipeline. */
#define TB_RHI_COLOR_TARGETS 8u
/** @brief Vertex buffers a pipeline reads. */
#define TB_RHI_VERTEX_BUFFERS 8u
/** @brief Vertex attributes a pipeline reads. */
#define TB_RHI_VERTEX_ATTRIBUTES 16u
/** @brief Bytes of a debug name, its NUL included. */
#define TB_RHI_NAME_CAPACITY 64u
/** @brief A bindless index that names nothing: what a resource that cannot
 * be read or written that way gives. */
#define TB_RHI_NO_INDEX 0xFFFFFFFFu
/** @brief Levels a texture may have: enough for 32768 texels a side. */
#define TB_RHI_MAX_MIPS 16u

/** @brief Which GPU a device prefers. */
typedef enum tb_rhi_adapter_preference
{
    TB_RHI_ADAPTER_HIGH_PERFORMANCE, /**< The fastest GPU, a discrete one where there is. */
    TB_RHI_ADAPTER_LOW_POWER,        /**< The GPU that saves power, an integrated one. */
    TB_RHI_ADAPTER_SOFTWARE          /**< The system's GPU on the CPU, such as WARP. */
} tb_rhi_adapter_preference;

/** @brief How to make a device. Zero-initialize, then set what differs. */
typedef struct tb_rhi_device_options
{
    tb_rhi_backend backend;            /**< Which; #TB_RHI_BACKEND_AUTOMATIC by default. */
    tb_rhi_adapter_preference adapter; /**< Which GPU. */
    /** Turn on the graphics API's validation, such as the D3D12 debug layer,
     * and route its messages to the log. */
    bool validation;
    /** Resources that shaders reach by index at once; 0 is 65536. */
    uint32_t bindless_resources;
    /** Samplers that shaders reach by index at once; 0 is 2048. */
    uint32_t bindless_samplers;
    /** Where the device says which backend it chose and why it passed over
     * others, and where the graphics API's validation messages go, all in
     * category "rhi"; NULL drops them. Borrowed until the device is
     * destroyed. */
    struct tb_log *log;
} tb_rhi_device_options;

/** @brief Features a device may have, as bits of tb_rhi_device_info::features. */
typedef enum tb_rhi_feature
{
    /** Shaders index every resource at once, by indices they may compute
     * or read from anywhere: Shader Model 6.6's descriptor heaps. */
    TB_RHI_FEATURE_BINDLESS = 1u << 0,
    TB_RHI_FEATURE_RAY_QUERY = 1u << 1,         /**< Inline ray tracing (DXR 1.1). */
    TB_RHI_FEATURE_RAY_PIPELINE = 1u << 2,      /**< Ray-tracing pipelines. */
    TB_RHI_FEATURE_MESH_SHADER = 1u << 3,       /**< Mesh and amplification shaders. */
    TB_RHI_FEATURE_ENHANCED_BARRIERS = 1u << 4, /**< D3D12's enhanced barriers. */
    TB_RHI_FEATURE_TEARING = 1u << 5,           /**< Presenting without vsync may tear. */
    TB_RHI_FEATURE_TIMESTAMPS = 1u << 6,        /**< GPU timestamps. */
    /** Shaders take resources and samplers from the descriptor heaps by
     * indices the same for a whole draw or dispatch, read from the push
     * constants or a constant buffer in upload memory: every device with
     * #TB_RHI_FEATURE_BINDLESS, and D3D11, which binds what they name
     * before each draw. What the engine's shaders need. */
    TB_RHI_FEATURE_HEAP_INDICES = 1u << 7,
    TB_RHI_FEATURE_DEVICE_RECREATE = 1u << 8, /**< Recreate a healthy device on the same adapter. */
    TB_RHI_FEATURE_DEVICE_RECOVERY = 1u
                                     << 9, /**< Restore objects after loss on the same adapter. */
    TB_RHI_FEATURE_RASTER_ONLY =
        1u << 10, /**< Raster stages only. Use CPU skinning and mip generation. */
    /** Textures of the formats of blocks, #TB_RHI_FORMAT_BC5_UNORM to #TB_RHI_FORMAT_BC7_SRGB:
     * every desktop GPU of the last ten years, but not every driver of OpenGL's. */
    TB_RHI_FEATURE_BLOCK_COMPRESSION = 1u << 11
} tb_rhi_feature;

/** @brief Bytes of an adapter's name, its NUL included. */
#define TB_RHI_ADAPTER_NAME_CAPACITY 128u

/** @brief What a device is and has. */
typedef struct tb_rhi_device_info
{
    tb_rhi_backend backend;                     /**< Never automatic. */
    char adapter[TB_RHI_ADAPTER_NAME_CAPACITY]; /**< "NVIDIA GeForce RTX 4090", in UTF-8. */
    uint32_t vendor;                            /**< The PCI vendor: 0x10DE NVIDIA, 0x1002
                                                   AMD, 0x8086 Intel; 0 if unknown. */
    bool software;                              /**< The GPU runs on the CPU. */
    /** The GPU shares the processor's chip and its memory, as a handheld's and many
     * laptops' do: slower than one of its own, as a rule. False on Metal and OpenGL,
     * which do not say, or whose answer says nothing of its speed. */
    bool integrated;
    /** The GPU traces rays with the shaders it draws with, having no hardware for them: as
     * an Apple GPU does before the M3's. What it traces is right, and slow. False where
     * there are no ray queries, and on D3D12 and Vulkan, which do not say. */
    bool rays_in_shaders;
    uint64_t video_memory;        /**< Bytes of the GPU's own memory. */
    uint32_t features;            /**< Bits of #tb_rhi_feature. */
    uint32_t shader_model;        /**< The highest, as 66 for 6.6; 0 if none. */
    uint32_t max_texture_size;    /**< Texels on a side of a 2D texture. */
    uint32_t bindless_resources;  /**< As made; see the options. */
    uint32_t bindless_samplers;   /**< As made; see the options. */
    uint64_t timestamp_frequency; /**< Ticks a second of timestamps. */
} tb_rhi_device_info;

/** @brief The layout of a texture's or a vertex's elements. */
typedef enum tb_rhi_format
{
    TB_RHI_FORMAT_UNKNOWN,            /**< None. */
    TB_RHI_FORMAT_R8_UNORM,           /**< One 8-bit channel. */
    TB_RHI_FORMAT_R8G8_UNORM,         /**< Two 8-bit channels. */
    TB_RHI_FORMAT_R8G8B8A8_UNORM,     /**< Four 8-bit channels. */
    TB_RHI_FORMAT_R8G8B8A8_SRGB,      /**< Four 8-bit channels, color in sRGB. */
    TB_RHI_FORMAT_B8G8R8A8_UNORM,     /**< Four 8-bit channels, blue first: swap chains. */
    TB_RHI_FORMAT_B8G8R8A8_SRGB,      /**< As above, color in sRGB. */
    TB_RHI_FORMAT_R10G10B10A2_UNORM,  /**< 10-bit color and 2-bit alpha: HDR swap chains. */
    TB_RHI_FORMAT_R11G11B10_FLOAT,    /**< Packed floating-point color. */
    TB_RHI_FORMAT_R16_FLOAT,          /**< One half. */
    TB_RHI_FORMAT_R16G16_FLOAT,       /**< Two halves. */
    TB_RHI_FORMAT_R16G16B16A16_FLOAT, /**< Four halves. */
    TB_RHI_FORMAT_R16_UINT,           /**< One 16-bit unsigned integer: indices. */
    TB_RHI_FORMAT_R32_UINT,           /**< One 32-bit unsigned integer: indices. */
    TB_RHI_FORMAT_R32_FLOAT,          /**< One float. */
    TB_RHI_FORMAT_R32G32_FLOAT,       /**< Two floats. */
    TB_RHI_FORMAT_R32G32B32_FLOAT,    /**< Three floats: vertex positions. */
    TB_RHI_FORMAT_R32G32B32A32_FLOAT, /**< Four floats. */
    TB_RHI_FORMAT_D32_FLOAT,          /**< Depth, as a float. */
    TB_RHI_FORMAT_D24_UNORM_S8_UINT,  /**< Depth and stencil. */
    /** Blocks of 4 by 4 texels in 16 bytes (badger/block_compression.h), of a device with
     * #TB_RHI_FEATURE_BLOCK_COMPRESSION: two channels. */
    TB_RHI_FORMAT_BC5_UNORM,
    TB_RHI_FORMAT_BC7_UNORM, /**< As above, four channels. */
    TB_RHI_FORMAT_BC7_SRGB,  /**< As above, color in sRGB. */
    TB_RHI_FORMAT_COUNT      /**< How many formats there are. */
} tb_rhi_format;

/** @brief Bytes of one element of a format: of a texel, or of a block of them.
 * @param format Any value.
 * @return 0 for #TB_RHI_FORMAT_UNKNOWN or a value out of range.
 * @par Threading Thread-safe. */
TB_API uint32_t tb_rhi_format_size(tb_rhi_format format);

/** @brief Texels a side of a format's element: 4 for one of blocks, and 1 for any other.
 *
 * A texture of blocks is only sampled. Its sides are multiples of 4, it is filled by
 * tb_rhi_cmd_copy_buffer_to_texture() with rows of blocks in place of rows of texels, and it
 * is not copied from.
 * @param format Any value.
 * @return 1 or 4.
 * @par Threading Thread-safe. */
TB_API uint32_t tb_rhi_format_block_side(tb_rhi_format format);

/** @brief Whether a format holds depth.
 * @param format Any value.
 * @return true for #TB_RHI_FORMAT_D32_FLOAT and #TB_RHI_FORMAT_D24_UNORM_S8_UINT; false for every
 * other value.
 * @par Threading Thread-safe. */
TB_API bool tb_rhi_format_is_depth(tb_rhi_format format);

/** @brief Levels of a full mip chain for a size: one for each halving of
 * the larger side down to 1, the first included. 1024 by 512 has 11.
 * @param width Texels; more than 0.
 * @param height Texels; more than 0.
 * @return How many levels; at least 1.
 * @par Threading Thread-safe. */
TB_API uint32_t tb_rhi_mip_count(uint32_t width, uint32_t height);

/** @brief Texels of a side at a level: the first level's halved `mip`
 * times, rounded down, and never less than 1.
 * @param size Texels of the first level's side.
 * @param mip The level; 0 is the first. Any value: 32 and more give 1.
 * @return Texels; at least 1.
 * @par Threading Thread-safe. */
TB_API uint32_t tb_rhi_mip_size(uint32_t size, uint32_t mip);

/** @brief Where a buffer's memory is. */
typedef enum tb_rhi_memory
{
    TB_RHI_MEMORY_GPU,     /**< The GPU's own: fast to it; filled by copies. */
    TB_RHI_MEMORY_UPLOAD,  /**< Written by the CPU, read by the GPU: staging and data that
                              changes every frame. */
    TB_RHI_MEMORY_READBACK /**< Written by the GPU, read by the CPU. */
} tb_rhi_memory;

/** @brief What a buffer is used for, as bits. */
typedef enum tb_rhi_buffer_usage
{
    TB_RHI_BUFFER_VERTEX = 1u << 0,      /**< Vertex buffer. */
    TB_RHI_BUFFER_INDEX = 1u << 1,       /**< Index buffer. */
    TB_RHI_BUFFER_CONSTANT = 1u << 2,    /**< Constant buffer, bound at `b1` and up. */
    TB_RHI_BUFFER_SHADER_READ = 1u << 3, /**< Read by index, as a ByteAddressBuffer. */
    TB_RHI_BUFFER_STORAGE = 1u << 4,     /**< Written by index, as a RWByteAddressBuffer. */
    TB_RHI_BUFFER_INDIRECT = 1u << 5     /**< Arguments of indirect draws. */
} tb_rhi_buffer_usage;

/** @brief A buffer to make. */
typedef struct tb_rhi_buffer_desc
{
    uint64_t size;        /**< Bytes; more than 0. */
    uint32_t usage;       /**< Bits of #tb_rhi_buffer_usage. Copies need no bit. */
    tb_rhi_memory memory; /**< Where. */
    const char *name;     /**< For debuggers; may be NULL; copied. */
} tb_rhi_buffer_desc;

/** @brief The shape of a texture. */
typedef enum tb_rhi_texture_kind
{
    TB_RHI_TEXTURE_2D,  /**< A 2D image, or an array of them. */
    TB_RHI_TEXTURE_CUBE /**< Six square images; `layers` is a multiple of 6. */
} tb_rhi_texture_kind;

/** @brief What a texture is used for, as bits. */
typedef enum tb_rhi_texture_usage
{
    TB_RHI_TEXTURE_SAMPLED = 1u << 0, /**< Read by shaders. */
    /** Written by shaders, each level through an index of its own
     * (tb_rhi_texture_storage_mip_index()), as `RWTexture2D` or, with more
     * than one layer, `RWTexture2DArray`. A texture in sRGB is written as
     * the same channels in linear: shaders encode what they write. */
    TB_RHI_TEXTURE_STORAGE = 1u << 1,
    TB_RHI_TEXTURE_RENDER_TARGET = 1u << 2, /**< A pass's color target. */
    TB_RHI_TEXTURE_DEPTH = 1u << 3          /**< A pass's depth target. */
} tb_rhi_texture_usage;

/** @brief A texture to make. */
typedef struct tb_rhi_texture_desc
{
    tb_rhi_texture_kind kind; /**< Shape. */
    tb_rhi_format format;     /**< Layout of a texel. */
    uint32_t width;           /**< Texels; more than 0. */
    uint32_t height;          /**< Texels; more than 0. */
    uint32_t layers;          /**< Images; 0 is 1 (6 for a cube). */
    uint32_t mips;            /**< Levels; 0 is 1; up to #TB_RHI_MAX_MIPS, and
                                 tb_rhi_mip_count() of the size. */
    uint32_t samples;         /**< Per texel; 0 is 1. */
    uint32_t usage;           /**< Bits of #tb_rhi_texture_usage. */
    float clear[4];           /**< The clear most used, which some GPUs make faster. */
    const char *name;         /**< For debuggers; may be NULL; copied. */
} tb_rhi_texture_desc;

/** @brief How a sampler filters. */
typedef enum tb_rhi_filter
{
    TB_RHI_FILTER_LINEAR, /**< Blend nearby texels. */
    TB_RHI_FILTER_NEAREST /**< Take the nearest: pixel art. */
} tb_rhi_filter;

/** @brief What a sampler reads outside a texture. */
typedef enum tb_rhi_address
{
    TB_RHI_ADDRESS_REPEAT, /**< Tile. */
    TB_RHI_ADDRESS_MIRROR, /**< Tile, mirrored. */
    TB_RHI_ADDRESS_CLAMP,  /**< The edge. */
    TB_RHI_ADDRESS_BORDER  /**< Transparent black. */
} tb_rhi_address;

/** @brief A comparison of depth or of a sampled value. */
typedef enum tb_rhi_compare
{
    TB_RHI_COMPARE_NEVER,         /**< Never passes. */
    TB_RHI_COMPARE_LESS,          /**< New < old. */
    TB_RHI_COMPARE_EQUAL,         /**< New == old. */
    TB_RHI_COMPARE_LESS_EQUAL,    /**< New <= old. */
    TB_RHI_COMPARE_GREATER,       /**< New > old: reversed depth. */
    TB_RHI_COMPARE_NOT_EQUAL,     /**< New != old. */
    TB_RHI_COMPARE_GREATER_EQUAL, /**< New >= old. */
    TB_RHI_COMPARE_ALWAYS         /**< Always passes. */
} tb_rhi_compare;

/** @brief A sampler to make. Zero is trilinear, repeating, without
 * comparison. */
typedef struct tb_rhi_sampler_desc
{
    tb_rhi_filter min_filter;  /**< Minification. */
    tb_rhi_filter mag_filter;  /**< Magnification. */
    tb_rhi_filter mip_filter;  /**< Between levels. */
    tb_rhi_address address_u;  /**< Across. */
    tb_rhi_address address_v;  /**< Down. */
    tb_rhi_address address_w;  /**< Deep, or across a cube's faces. */
    uint32_t anisotropy;       /**< 0 or 1 is none; up to 16. */
    bool compare;              /**< A comparison sampler, for shadows. */
    tb_rhi_compare compare_op; /**< With `compare`. */
    float mip_bias;            /**< Added to the level. */
    const char *name;          /**< For debuggers; may be NULL; copied. */
} tb_rhi_sampler_desc;

/** @brief The stage a shader runs at. */
typedef enum tb_rhi_stage
{
    TB_RHI_STAGE_VERTEX, /**< Vertices. */
    TB_RHI_STAGE_PIXEL,  /**< Pixels. */
    TB_RHI_STAGE_COMPUTE /**< Compute. */
} tb_rhi_stage;

/** @brief A shader to make, from what the shader compiler made for this
 * device's backend: DXIL for D3D12. */
typedef struct tb_rhi_shader_desc
{
    tb_rhi_stage stage; /**< Its stage. */
    const void *code;   /**< The backend's bytes; copied. */
    size_t size;        /**< Bytes of `code`; more than 0. */
    const char *entry;  /**< The entry point's name; NULL is "main"; copied. */
    const char *name;   /**< For debuggers; may be NULL; copied. */
} tb_rhi_shader_desc;

/** @brief Which way a vertex attribute advances. */
typedef enum tb_rhi_step
{
    TB_RHI_STEP_VERTEX,  /**< Each vertex. */
    TB_RHI_STEP_INSTANCE /**< Each instance. */
} tb_rhi_step;

/** @brief One attribute of a vertex. */
typedef struct tb_rhi_vertex_attribute
{
    const char *semantic;    /**< The shader's semantic: "POSITION"; borrowed for the call. */
    uint32_t semantic_index; /**< As in "TEXCOORD1". */
    tb_rhi_format format;    /**< Its layout. */
    uint32_t buffer;         /**< Which vertex buffer. */
    uint32_t offset;         /**< Bytes into a vertex. */
} tb_rhi_vertex_attribute;

/** @brief One vertex buffer of a pipeline. */
typedef struct tb_rhi_vertex_buffer_layout
{
    uint32_t stride;  /**< Bytes from a vertex to the next. */
    tb_rhi_step step; /**< Per vertex or per instance. */
} tb_rhi_vertex_buffer_layout;

/** @brief What a pipeline draws. */
typedef enum tb_rhi_topology
{
    TB_RHI_TOPOLOGY_TRIANGLES,      /**< Each three vertices. */
    TB_RHI_TOPOLOGY_TRIANGLE_STRIP, /**< Each vertex with the two before. */
    TB_RHI_TOPOLOGY_LINES,          /**< Each two vertices. */
    TB_RHI_TOPOLOGY_LINE_STRIP,     /**< Each vertex with the one before. */
    TB_RHI_TOPOLOGY_POINTS          /**< Each vertex. */
} tb_rhi_topology;

/** @brief Which faces a pipeline leaves out. */
typedef enum tb_rhi_cull
{
    TB_RHI_CULL_NONE, /**< None. */
    TB_RHI_CULL_BACK, /**< Faces away. */
    TB_RHI_CULL_FRONT /**< Faces toward. */
} tb_rhi_cull;

/** @brief A factor of blending. */
typedef enum tb_rhi_blend_factor
{
    TB_RHI_BLEND_ZERO,                   /**< 0. */
    TB_RHI_BLEND_ONE,                    /**< 1. */
    TB_RHI_BLEND_SOURCE_COLOR,           /**< The new color. */
    TB_RHI_BLEND_ONE_MINUS_SOURCE_COLOR, /**< 1 - the new color. */
    TB_RHI_BLEND_SOURCE_ALPHA,           /**< The new alpha. */
    TB_RHI_BLEND_ONE_MINUS_SOURCE_ALPHA, /**< 1 - the new alpha. */
    TB_RHI_BLEND_DEST_COLOR,             /**< The old color. */
    TB_RHI_BLEND_ONE_MINUS_DEST_COLOR,   /**< 1 - the old color. */
    TB_RHI_BLEND_DEST_ALPHA,             /**< The old alpha. */
    TB_RHI_BLEND_ONE_MINUS_DEST_ALPHA    /**< 1 - the old alpha. */
} tb_rhi_blend_factor;

/** @brief How blending combines. */
typedef enum tb_rhi_blend_op
{
    TB_RHI_BLEND_ADD,              /**< Source + dest. */
    TB_RHI_BLEND_SUBTRACT,         /**< Source - dest. */
    TB_RHI_BLEND_REVERSE_SUBTRACT, /**< Dest - source. */
    TB_RHI_BLEND_MIN,              /**< The smaller. */
    TB_RHI_BLEND_MAX               /**< The larger. */
} tb_rhi_blend_op;

/** @brief Blending of one color target. Zero writes without blending. */
typedef struct tb_rhi_blend
{
    bool enabled;                     /**< Blend at all. */
    tb_rhi_blend_factor color_source; /**< Factor of the new color. */
    tb_rhi_blend_factor color_dest;   /**< Factor of the old color. */
    tb_rhi_blend_op color_op;         /**< How they combine. */
    tb_rhi_blend_factor alpha_source; /**< Factor of the new alpha. */
    tb_rhi_blend_factor alpha_dest;   /**< Factor of the old alpha. */
    tb_rhi_blend_op alpha_op;         /**< How they combine. */
    /** Channels left unwritten, as bits: 1 red, 2 green, 4 blue, 8 alpha.
     * Zero writes all, so that a zeroed blend writes. */
    uint32_t write_mask_off;
} tb_rhi_blend;

/** @brief A graphics pipeline to make. */
typedef struct tb_rhi_graphics_pipeline_desc
{
    tb_rhi_shader vertex;                      /**< Required. */
    tb_rhi_shader pixel;                       /**< May be none, for depth alone. */
    const tb_rhi_vertex_attribute *attributes; /**< Borrowed for the call. */
    uint32_t attribute_count; /**< Up to #TB_RHI_VERTEX_ATTRIBUTES; 0 pulls vertices by index. */
    tb_rhi_vertex_buffer_layout buffers[TB_RHI_VERTEX_BUFFERS]; /**< The vertex buffers. */
    uint32_t buffer_count;                                      /**< How many of `buffers`. */
    tb_rhi_topology topology;                                   /**< What it draws. */
    tb_rhi_cull cull;                                           /**< Which faces it leaves out. */
    bool clockwise_front;         /**< Faces wound clockwise face toward; else counter-clockwise. */
    bool wireframe;               /**< Draw edges alone. */
    float depth_bias;             /**< Constant bias of depth, for shadows. */
    float depth_bias_slope;       /**< Bias by slope. */
    bool depth_test;              /**< Test depth. */
    bool depth_write;             /**< Write depth. */
    tb_rhi_compare depth_compare; /**< How depth is tested. */
    tb_rhi_blend blend[TB_RHI_COLOR_TARGETS];   /**< Per color target. */
    tb_rhi_format colors[TB_RHI_COLOR_TARGETS]; /**< The targets' formats. */
    uint32_t color_count;                       /**< How many of `colors`. */
    tb_rhi_format depth; /**< The depth target's format, or unknown for none. */
    uint32_t samples;    /**< Per pixel; 0 is 1. */
    const char *name;    /**< For debuggers; may be NULL; copied. */
} tb_rhi_graphics_pipeline_desc;

/** @brief A compute pipeline to make. */
typedef struct tb_rhi_compute_pipeline_desc
{
    tb_rhi_shader compute; /**< Required. */
    const char *name;      /**< For debuggers; may be NULL; copied. */
} tb_rhi_compute_pipeline_desc;

/** @brief What the numbers in a swap chain's images mean. */
typedef enum tb_rhi_color_space
{
    TB_RHI_COLOR_SPACE_SRGB, /**< sRGB: standard dynamic range. */
    /** HDR10: BT.2020 primaries, each channel encoded by SMPTE ST 2084 (PQ),
     * whose 1 is 10,000 nits. */
    TB_RHI_COLOR_SPACE_HDR10
} tb_rhi_color_space;

/** @brief What the display a window is on can show: see tb_rhi_display_of(). */
typedef struct tb_rhi_display
{
    bool hdr;   /**< It shows high dynamic range now: where a system has a mode for it, it is on. */
    float peak; /**< The brightest it says a small part of it can be, in nits; 0 for unknown. */
    float sdr_white; /**< The nits the system shows sRGB's white at beside HDR; 0 for unknown. */
} tb_rhi_display;

/** @brief A swap chain to make. */
typedef struct tb_rhi_swap_chain_desc
{
    /** Unknown is #TB_RHI_FORMAT_B8G8R8A8_UNORM, or #TB_RHI_FORMAT_R10G10B10A2_UNORM for
     * #TB_RHI_COLOR_SPACE_HDR10, the only one it takes. */
    tb_rhi_format format;
    tb_rhi_color_space color_space; /**< How the images are read. */
    uint32_t images;                /**< Images to cycle; 0 is 3, at least 2. */
    bool vsync;                     /**< Wait for the display's refresh. */
} tb_rhi_swap_chain_desc;

/** @brief The state of a resource, which barriers change. */
typedef enum tb_rhi_state
{
    TB_RHI_STATE_COMMON,        /**< Where a resource starts, and copies across queues. */
    TB_RHI_STATE_VERTEX_INDEX,  /**< Read as vertices or indices. */
    TB_RHI_STATE_CONSTANT,      /**< Read as constants. */
    TB_RHI_STATE_SHADER_READ,   /**< Read by shaders by index. */
    TB_RHI_STATE_STORAGE,       /**< Written by shaders. */
    TB_RHI_STATE_RENDER_TARGET, /**< A color target. */
    TB_RHI_STATE_DEPTH_WRITE,   /**< A depth target, written. */
    TB_RHI_STATE_DEPTH_READ,    /**< A depth target, tested only, or read. */
    TB_RHI_STATE_COPY_SOURCE,   /**< Copied from. */
    TB_RHI_STATE_COPY_DEST,     /**< Copied to. */
    TB_RHI_STATE_INDIRECT,      /**< Arguments of indirect draws. */
    TB_RHI_STATE_PRESENT,       /**< Shown by a swap chain. */
    TB_RHI_STATE_GEOMETRY       /**< Read as vertices or indices, by shaders by index, and by
                                     builds of acceleration structures, with no barrier
                                     between them. */
} tb_rhi_state;

/** @brief A change of one resource's state. Name a buffer or a texture. */
typedef struct tb_rhi_barrier
{
    tb_rhi_buffer buffer;   /**< The buffer, or none. */
    tb_rhi_texture texture; /**< The texture, or none. */
    tb_rhi_state before;    /**< Its state until now. */
    tb_rhi_state after;     /**< Its state from now. */
} tb_rhi_barrier;

/** @brief What a pass does with a target's contents first. */
typedef enum tb_rhi_load
{
    TB_RHI_LOAD_KEEP,  /**< Keep them. */
    TB_RHI_LOAD_CLEAR, /**< Clear them. */
    TB_RHI_LOAD_ANY    /**< Whatever is cheapest: every pixel is drawn. */
} tb_rhi_load;

/** @brief One color target of a pass. */
typedef struct tb_rhi_color_target
{
    tb_rhi_texture texture; /**< In #TB_RHI_STATE_RENDER_TARGET. */
    uint32_t mip;           /**< Its level. */
    uint32_t layer;         /**< Its image. */
    tb_rhi_load load;       /**< What first. */
    float clear[4];         /**< With #TB_RHI_LOAD_CLEAR. */
} tb_rhi_color_target;

/** @brief The depth target of a pass. */
typedef struct tb_rhi_depth_target
{
    tb_rhi_texture texture; /**< In a depth state, or none. */
    tb_rhi_load load;       /**< What first. */
    float clear;            /**< With #TB_RHI_LOAD_CLEAR. */
    uint8_t stencil_clear;  /**< With #TB_RHI_LOAD_CLEAR. */
    bool read_only;         /**< Test without writing. */
} tb_rhi_depth_target;

/** @brief A pass: the targets that draws between tb_rhi_cmd_begin_pass() and
 * tb_rhi_cmd_end_pass() write. The viewport and scissor start as the first
 * target's size. */
typedef struct tb_rhi_pass
{
    tb_rhi_color_target colors[TB_RHI_COLOR_TARGETS]; /**< The color targets. */
    uint32_t color_count;                             /**< How many of `colors`. */
    tb_rhi_depth_target depth;                        /**< The depth target. */
} tb_rhi_pass;

/** @brief A region of a target, in pixels from its top left. */
typedef struct tb_rhi_rect
{
    int32_t x;       /**< Left. */
    int32_t y;       /**< Top. */
    uint32_t width;  /**< Across. */
    uint32_t height; /**< Down. */
} tb_rhi_rect;

/** @brief A copy between a buffer and a texture's image. */
typedef struct tb_rhi_texture_copy
{
    tb_rhi_buffer buffer;   /**< The buffer. */
    uint64_t offset;        /**< Bytes into it; a multiple of 512. */
    uint32_t row_pitch;     /**< Bytes from a row, or a row of blocks, to the next; a
                                 multiple of 256. */
    tb_rhi_texture texture; /**< The texture. */
    uint32_t mip;           /**< Its level. */
    uint32_t layer;         /**< Its image. */
    tb_rhi_rect region;     /**< Its texels; zero size is the whole level. Of a format of
                                 blocks, whole ones, but at the level's edge. */
} tb_rhi_texture_copy;

/** @brief Alignment of a texture copy's offset into a buffer. */
#define TB_RHI_TEXTURE_COPY_OFFSET_ALIGNMENT 512u
/** @brief Alignment of a texture copy's row pitch. */
#define TB_RHI_TEXTURE_COPY_PITCH_ALIGNMENT 256u
/** @brief Alignment of a constant buffer's offset. */
#define TB_RHI_CONSTANT_ALIGNMENT 256u

/**
 * @brief Make a device on the backend the options name, as the
 * `graphics.renderer` setting chooses it.
 *
 * #TB_RHI_BACKEND_AUTOMATIC tries the platform's backends in its order of
 * preference (Windows: D3D12, D3D11, Vulkan, OpenGL, software; Linux: Vulkan,
 * OpenGL, software; macOS: Metal, OpenGL, software), passes over any that is
 * unavailable, and takes the first that makes a device.
 * It never takes the null backend. A backend named outright is the only one
 * tried. Either way, the options' log says which backend was used, and why
 * each other was passed over.
 *
 * @param options Required non-null.
 * @param device Required non-null; set to the device, the caller's to destroy with
 * tb_rhi_device_destroy(), or to NULL on failure.
 * @param error May be NULL; on failure, says why.
 * @return #TB_RHI_OK, or why there is no device: #TB_RHI_UNAVAILABLE where
 * the backend named, or every backend `auto` tried, is unavailable on this
 * machine. A backend this platform does not build, or that is not written
 * yet, named outright, is not a failure: it ends the process through
 * tb_fatal(), saying "not implemented", the platform, and the next step:
 * set `graphics.renderer` to `auto`, or run with `--renderer=auto`.
 * @par Threading Thread-safe.
 */
TB_API tb_rhi_result tb_rhi_device_create(const tb_rhi_device_options *options,
                                          tb_rhi_device **device, tb_rhi_error *error);

/**
 * @brief Create a device on the native display of a presentation window.
 * @param window Window identifying the display. Its window system must outlive
 * the device. NULL selects an offscreen device as in tb_rhi_device_create().
 * @param options Device options, as for tb_rhi_device_create().
 * @param device Required non-null; receives the device, the caller's to destroy with
 * tb_rhi_device_destroy(), or NULL on failure.
 * @param error Optional diagnostic.
 * @return As tb_rhi_device_create().
 * @par Threading Stage-owned: the window's thread when a window is supplied.
 */
TB_API tb_rhi_result tb_rhi_device_create_for_window(struct tb_window *window,
                                                     const tb_rhi_device_options *options,
                                                     tb_rhi_device **device, tb_rhi_error *error);

/** @brief Live resources to allocate on another device under the same handles and heap indices.
 * Arrays are borrowed for the call. Each may be NULL at count zero. */
typedef struct tb_rhi_resource_set
{
    const tb_rhi_buffer *buffers; /**< Buffers to allocate. */
    size_t buffer_count;          /**< Entries in buffers. */
    const tb_rhi_texture
        *textures;        /**< Textures to allocate. Swap-chain images belong to their window. */
    size_t texture_count; /**< Entries in textures. */
    const tb_rhi_sampler *samplers; /**< Sampler states to reproduce. */
    size_t sampler_count;           /**< Entries in samplers. */
} tb_rhi_resource_set;

/**
 * @brief Allocate selected live resources on a fresh device, preserving their handle generations
 * and all shader-visible indices, including storage indices for individual mip levels.
 * @param source Device owning the handles in resources. Its GPU contents are never read.
 * @param options Destination backend, adapter and heap sizes, as for tb_rhi_device_create().
 * @param resources Required selection. Repeated handles select one resource.
 * @param staged Receives an independent device, or NULL on any failure. Destroy it with
 * tb_rhi_device_destroy(). Its buffers and textures need their contents uploaded before use.
 * A texture of blocks has a format of plain texels, four channels of 8 bits, where the
 * destination lacks #TB_RHI_FEATURE_BLOCK_COMPRESSION, and its blocks again on the next device
 * that has it: tb_rhi_texture_desc_of() says which.
 * @param error Optional diagnostic, including when the destination cannot represent the layout.
 * @return #TB_RHI_OK or a destination allocation or capability error. The source stays usable.
 * @par Threading Externally synchronized. Call between frames with exclusive access to the source.
 */
TB_API tb_rhi_result tb_rhi_device_stage_resources(tb_rhi_device *source,
                                                   const tb_rhi_device_options *options,
                                                   const tb_rhi_resource_set *resources,
                                                   tb_rhi_device **staged, tb_rhi_error *error);

/**
 * @brief Stage resources on the native display of a future presentation window.
 * @param window Window identifying the destination display, as for
 * tb_rhi_device_create_for_window().
 * @param source Source device, externally synchronized between frames; required.
 * @param options Destination device options; required.
 * @param resources Live handles to reproduce, as for tb_rhi_device_stage_resources(); required.
 * @param staged Required non-null; receives the independent destination, the caller's to destroy
 * with tb_rhi_device_destroy(), or NULL on failure.
 * @param error Optional diagnostic.
 * @return #TB_RHI_OK; what tb_rhi_device_create_for_window() returns when the destination device
 * cannot be made; #TB_RHI_UNAVAILABLE when the destination cannot hold a resource selected: a
 * swap-chain image, a texture larger than its limit, or a descriptor index past its heaps;
 * otherwise what the destination's backend returns for a resource it cannot allocate. The source
 * stays usable.
 * @par Threading Stage-owned: the window's thread with exclusive access to the source.
 */
TB_API tb_rhi_result tb_rhi_device_stage_resources_for_window(
    struct tb_window *window, tb_rhi_device *source, const tb_rhi_device_options *options,
    const tb_rhi_resource_set *resources, tb_rhi_device **staged, tb_rhi_error *error);

/**
 * @brief Destroy a device: wait for the GPU, then release everything.
 * @param device May be NULL. Its swap chains must be destroyed already, and
 * no command list may be recording. Objects still alive are released with it.
 * @par Threading Stage-owned: the thread that made it, when no other uses it.
 */
TB_API void tb_rhi_device_destroy(tb_rhi_device *device);

/**
 * @brief Recreate the device on its current backend and physical adapter.
 * @param device A healthy device with no open command lists.
 * @param error Optional reason for failure.
 * @return #TB_RHI_OK after replacing its queue and resources, #TB_RHI_UNAVAILABLE
 * if the backend or a live resource cannot be recreated, or an error.
 * The original objects remain usable if rebuilding fails and the old device stays healthy.
 * Resource handles, indices, contents, swap chains and submission numbers survive.
 * The old GPU must be available to copy its contents.
 * @par Threading
 * Externally synchronized. Call between frames on the presentation thread with
 * exclusive access to the device, its resources and all its swap chains.
 */
TB_API tb_rhi_result tb_rhi_device_recreate(tb_rhi_device *device, tb_rhi_error *error);

/**
 * @brief Report a device loss detected externally, or inject one between frames for testing.
 * @param device Required. A subsequent wait or present reports #TB_RHI_DEVICE_LOST.
 * For an injected loss, finish outstanding submissions first. Discard any open lists.
 * Stop using GPU resources until recovery or destruction.
 * @par Threading Externally synchronized with all device use.
 */
TB_API void tb_rhi_device_report_loss(tb_rhi_device *device);

/**
 * @brief Rebuild a lost device's objects without waiting for or reading its old GPU resources.
 * @param device A lost device with all command lists closed and all swap chains destroyed.
 * @param error Optional reason for failure.
 * @return #TB_RHI_OK on success, #TB_RHI_UNAVAILABLE on an unsupported backend or adapter,
 * or another error. A failed recovery can be retried.
 * Handles and indices survive. All buffers and textures start with undefined contents.
 * Their owners must restore persistent data before drawing. Old submissions are retired.
 * @par Threading Externally synchronized. Call with exclusive access between frames.
 */
TB_API tb_rhi_result tb_rhi_device_recover(tb_rhi_device *device, tb_rhi_error *error);

/**
 * @brief What a device is and has.
 * @param device Required non-null.
 * @param info Required non-null; filled.
 */
TB_API void tb_rhi_device_info_of(const tb_rhi_device *device, tb_rhi_device_info *info);

/**
 * @brief The name of a backend, as `graphics.renderer` spells it: "d3d12".
 * @param backend Any value.
 * @return A static string; "unknown" for a value out of range. Never NULL.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_rhi_backend_name(tb_rhi_backend backend);

/** @brief Whether this build contains the named backend. Automatic selection is not a backend.
 * @param backend Any value.
 * @return true for the null backend, and for a backend this platform builds that is written; false
 * for #TB_RHI_BACKEND_AUTOMATIC and for a value out of range.
 * @par Threading Thread-safe. Runtime device capabilities are queried upon creation. */
TB_API bool tb_rhi_backend_implemented(tb_rhi_backend backend);

/**
 * @brief The name of a result: "TB_RHI_OK".
 * @param result Any value.
 * @return A static string; "unknown" for a value out of range. Never NULL.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_rhi_result_name(tb_rhi_result result);

/**
 * @brief Make a buffer.
 * @param device Required non-null.
 * @param desc Required non-null; `size` more than 0.
 * @param buffer Required non-null; set to the buffer, or to none on failure.
 * @param error May be NULL; on failure, says why.
 * @return #TB_RHI_OK, or why there is no buffer: #TB_RHI_OUT_OF_MEMORY where memory ran out, or
 * where every bindless index is in use and shaders are to reach the buffer by one;
 * #TB_RHI_UNAVAILABLE where the backend makes no such buffer; #TB_RHI_DEVICE_LOST; or
 * #TB_RHI_SYSTEM_ERROR where the graphics API refused.
 */
TB_API tb_rhi_result tb_rhi_buffer_create(tb_rhi_device *device, const tb_rhi_buffer_desc *desc,
                                          tb_rhi_buffer *buffer, tb_rhi_error *error);

/** @brief Destroy a buffer; see Lifetimes. A none buffer is ignored.
 * @param device Required non-null.
 * @param buffer A live buffer of the device, or none. */
TB_API void tb_rhi_buffer_destroy(tb_rhi_device *device, tb_rhi_buffer buffer);

/**
 * @brief Write to a buffer of #TB_RHI_MEMORY_UPLOAD.
 * @param device Required non-null.
 * @param buffer A live buffer of the device; not none.
 * @param offset Plus `size`, within the buffer.
 * @param data Required non-null; `size` bytes, copied.
 * @param size How many bytes to write.
 * @par Threading Thread-safe; the GPU must not be reading those bytes.
 */
TB_API void tb_rhi_buffer_write(tb_rhi_device *device, tb_rhi_buffer buffer, uint64_t offset,
                                const void *data, size_t size);

/**
 * @brief Read from a buffer of #TB_RHI_MEMORY_READBACK, once the GPU has
 * finished writing it.
 * @param device Required non-null.
 * @param buffer A live buffer of the device; not none.
 * @param offset Plus `size`, within the buffer.
 * @param data Required non-null; receives `size` bytes.
 * @param size How many bytes to read.
 */
TB_API void tb_rhi_buffer_read(tb_rhi_device *device, tb_rhi_buffer buffer, uint64_t offset,
                               void *data, size_t size);

/** @brief What a buffer was made with; its name is NULL.
 * @param device Required non-null.
 * @param buffer A live buffer of the device; not none.
 * @param desc Required non-null; filled. */
TB_API void tb_rhi_buffer_desc_of(tb_rhi_device *device, tb_rhi_buffer buffer,
                                  tb_rhi_buffer_desc *desc);

/** @brief The index by which shaders read a buffer of
 * #TB_RHI_BUFFER_SHADER_READ, or #TB_RHI_NO_INDEX.
 * @param device Required non-null.
 * @param buffer A live buffer of the device; not none.
 * @return The index, or #TB_RHI_NO_INDEX for a buffer made without #TB_RHI_BUFFER_SHADER_READ. */
TB_API uint32_t tb_rhi_buffer_index(tb_rhi_device *device, tb_rhi_buffer buffer);

/** @brief The index by which shaders write a buffer of #TB_RHI_BUFFER_STORAGE,
 * or #TB_RHI_NO_INDEX.
 * @param device Required non-null.
 * @param buffer A live buffer of the device; not none.
 * @return The index, or #TB_RHI_NO_INDEX for a buffer made without #TB_RHI_BUFFER_STORAGE. */
TB_API uint32_t tb_rhi_buffer_storage_index(tb_rhi_device *device, tb_rhi_buffer buffer);

/**
 * @brief Make a texture.
 * @param device Required non-null.
 * @param desc Required non-null.
 * @param texture Required non-null; set to the texture, or to none on failure.
 * @param error May be NULL; on failure, says why.
 * @return #TB_RHI_OK, or why there is no texture: #TB_RHI_UNAVAILABLE where a side is more than
 * the device's tb_rhi_device_info::max_texture_size, or the backend makes no such texture;
 * #TB_RHI_OUT_OF_MEMORY where memory ran out, or where every bindless index is in use and shaders
 * are to reach the texture by one; #TB_RHI_DEVICE_LOST; or #TB_RHI_SYSTEM_ERROR where the graphics
 * API refused.
 */
TB_API tb_rhi_result tb_rhi_texture_create(tb_rhi_device *device, const tb_rhi_texture_desc *desc,
                                           tb_rhi_texture *texture, tb_rhi_error *error);

/** @brief Destroy a texture; see Lifetimes. A none texture is ignored; a swap
 * chain's images are not the caller's to destroy.
 * @param device Required non-null.
 * @param texture A live texture of the device that the caller made, or none. */
TB_API void tb_rhi_texture_destroy(tb_rhi_device *device, tb_rhi_texture texture);

/** @brief What a texture was made with, its defaults filled in; its name is
 * NULL.
 * @param device Required non-null.
 * @param texture A live texture of the device; not none.
 * @param desc Required non-null; filled. */
TB_API void tb_rhi_texture_desc_of(tb_rhi_device *device, tb_rhi_texture texture,
                                   tb_rhi_texture_desc *desc);

/** @brief The index by which shaders sample a texture of
 * #TB_RHI_TEXTURE_SAMPLED, or #TB_RHI_NO_INDEX.
 * @param device Required non-null.
 * @param texture A live texture of the device; not none.
 * @return The index, or #TB_RHI_NO_INDEX for a texture made without #TB_RHI_TEXTURE_SAMPLED. */
TB_API uint32_t tb_rhi_texture_index(tb_rhi_device *device, tb_rhi_texture texture);

/** @brief The index by which shaders write a texture of
 * #TB_RHI_TEXTURE_STORAGE, its first level, or #TB_RHI_NO_INDEX.
 * @param device Required non-null.
 * @param texture A live texture of the device; not none.
 * @return The index, or #TB_RHI_NO_INDEX for a texture made without #TB_RHI_TEXTURE_STORAGE. */
TB_API uint32_t tb_rhi_texture_storage_index(tb_rhi_device *device, tb_rhi_texture texture);

/** @brief The index by which shaders write one level of a texture of
 * #TB_RHI_TEXTURE_STORAGE, or #TB_RHI_NO_INDEX for any other texture. Level
 * 0 is tb_rhi_texture_storage_index()'s. A compute shader that makes a
 * level from the one before reads one index and writes the next.
 * @param device Required non-null.
 * @param texture A live texture of the device; not none.
 * @param mip Below the texture's levels.
 * @return The index, or #TB_RHI_NO_INDEX for a texture made without #TB_RHI_TEXTURE_STORAGE. */
TB_API uint32_t tb_rhi_texture_storage_mip_index(tb_rhi_device *device, tb_rhi_texture texture,
                                                 uint32_t mip);

/**
 * @brief Make a sampler.
 * @param device Required non-null.
 * @param desc Required non-null.
 * @param sampler Required non-null; set to the sampler, or to none on failure.
 * @param error May be NULL; on failure, says why.
 * @return #TB_RHI_OK, or why there is no sampler: #TB_RHI_OUT_OF_MEMORY where every bindless
 * sampler index is in use, or memory ran out; #TB_RHI_UNAVAILABLE where the backend makes no such
 * sampler; #TB_RHI_DEVICE_LOST; or #TB_RHI_SYSTEM_ERROR where the graphics API refused.
 */
TB_API tb_rhi_result tb_rhi_sampler_create(tb_rhi_device *device, const tb_rhi_sampler_desc *desc,
                                           tb_rhi_sampler *sampler, tb_rhi_error *error);

/** @brief Destroy a sampler; see Lifetimes. A none sampler is ignored.
 * @param device Required non-null.
 * @param sampler A live sampler of the device, or none. */
TB_API void tb_rhi_sampler_destroy(tb_rhi_device *device, tb_rhi_sampler sampler);

/** @brief The index by which shaders reach a sampler.
 * @param device Required non-null.
 * @param sampler A live sampler of the device; not none.
 * @return The index; never #TB_RHI_NO_INDEX. */
TB_API uint32_t tb_rhi_sampler_index(tb_rhi_device *device, tb_rhi_sampler sampler);

/**
 * @brief Make a shader from bytes made for this device's backend.
 * @param device Required non-null.
 * @param desc Required non-null.
 * @param shader Required non-null; set to the shader, or to none on failure.
 * @param error May be NULL; on failure, says why.
 * @return #TB_RHI_OK, or why there is no shader. Bytes the backend does not take (not its
 * format, or code its compiler refuses) are #TB_RHI_SYSTEM_ERROR on every backend, the message
 * saying why: the caller's input was refused, not a capability missing. The null backend takes
 * any. #TB_RHI_UNAVAILABLE is a shader this device cannot run, such as a stage the backend lacks;
 * #TB_RHI_OUT_OF_MEMORY and #TB_RHI_DEVICE_LOST are as the graphics API reports.
 */
TB_API tb_rhi_result tb_rhi_shader_create(tb_rhi_device *device, const tb_rhi_shader_desc *desc,
                                          tb_rhi_shader *shader, tb_rhi_error *error);

/** @brief Destroy a shader. Pipelines made from it keep working. A none
 * shader is ignored.
 * @param device Required non-null.
 * @param shader A live shader of the device, or none. */
TB_API void tb_rhi_shader_destroy(tb_rhi_device *device, tb_rhi_shader shader);

/**
 * @brief Make a graphics pipeline.
 * @param device Required non-null.
 * @param desc Required non-null; its shaders alive, a vertex and, if any, a
 * pixel shader.
 * @param pipeline Required non-null; set to the pipeline, or to none on failure.
 * @param error May be NULL; on failure, says why.
 * @return #TB_RHI_OK, or why there is no pipeline: #TB_RHI_UNAVAILABLE where the backend cannot
 * make one of these shaders and this state; #TB_RHI_OUT_OF_MEMORY; #TB_RHI_DEVICE_LOST; or
 * #TB_RHI_SYSTEM_ERROR where the graphics API refused.
 */
TB_API tb_rhi_result tb_rhi_graphics_pipeline_create(tb_rhi_device *device,
                                                     const tb_rhi_graphics_pipeline_desc *desc,
                                                     tb_rhi_pipeline *pipeline,
                                                     tb_rhi_error *error);

/**
 * @brief Make a compute pipeline.
 * @param device Required non-null.
 * @param desc Required non-null; its shader alive, a compute shader.
 * @param pipeline Required non-null; set to the pipeline, or to none on failure.
 * @param error May be NULL; on failure, says why.
 * @return #TB_RHI_OK, or why there is no pipeline: #TB_RHI_UNAVAILABLE where the backend has no
 * compute stage or cannot run the shader; #TB_RHI_OUT_OF_MEMORY; #TB_RHI_DEVICE_LOST; or
 * #TB_RHI_SYSTEM_ERROR where the graphics API refused.
 */
TB_API tb_rhi_result tb_rhi_compute_pipeline_create(tb_rhi_device *device,
                                                    const tb_rhi_compute_pipeline_desc *desc,
                                                    tb_rhi_pipeline *pipeline, tb_rhi_error *error);

/** @brief Destroy a pipeline; see Lifetimes. A none pipeline is ignored.
 * @param device Required non-null.
 * @param pipeline A live pipeline of the device, or none. */
TB_API void tb_rhi_pipeline_destroy(tb_rhi_device *device, tb_rhi_pipeline pipeline);

/**
 * @brief What the display that shows most of a window can show: whether to make
 * its swap chain in #TB_RHI_COLOR_SPACE_HDR10, and how bright. Cheap enough to
 * ask each frame: the system is asked again only once the window moved to
 * another display or a display changed, or, on Vulkan, once a second.
 * @param device Required non-null.
 * @param window Required non-null.
 * @param[out] display Required non-null; receives it, all zero where the backend cannot tell.
 * @return Whether the backend can show high dynamic range at all.
 * @par Threading Stage-owned: the thread that owns the window's swap chain.
 */
TB_API bool tb_rhi_display_of(tb_rhi_device *device, struct tb_window *window,
                              tb_rhi_display *display);

/**
 * @brief Make a swap chain for a window, sized to its pixels.
 * @param device Required non-null; outlives the swap chain.
 * @param window Required non-null; outlives the swap chain.
 * @param desc Required non-null.
 * @param chain Required non-null; set to the swap chain, the caller's to destroy with
 * tb_rhi_swap_chain_destroy(), or to NULL on failure.
 * @param error May be NULL; on failure, says why.
 * @return #TB_RHI_OK, or why there is no swap chain: #TB_RHI_UNAVAILABLE where the backend cannot
 * present to this window, or not in this color space; #TB_RHI_OUT_OF_MEMORY; #TB_RHI_DEVICE_LOST;
 * or #TB_RHI_SYSTEM_ERROR where the graphics API refused.
 * @par Threading Stage-owned: the swap chain belongs to the calling thread.
 */
TB_API tb_rhi_result tb_rhi_swap_chain_create(tb_rhi_device *device, struct tb_window *window,
                                              const tb_rhi_swap_chain_desc *desc,
                                              tb_rhi_swap_chain **chain, tb_rhi_error *error);

/** @brief Destroy a swap chain, waiting for the GPU to finish with it. NULL
 * is ignored.
 * @param chain The swap chain, or NULL to do nothing.
 * @par Threading Stage-owned. */
TB_API void tb_rhi_swap_chain_destroy(tb_rhi_swap_chain *chain);

/** @brief The image to draw this frame, in #TB_RHI_STATE_PRESENT until a
 * barrier says otherwise.
 * @param chain Required non-null.
 * @return The image's handle, the swap chain's: stale once the swap chain is resized or destroyed.
 * @par Threading Stage-owned. */
TB_API tb_rhi_texture tb_rhi_swap_chain_current(tb_rhi_swap_chain *chain);

/**
 * @brief Show the current image, and move to the next.
 * @param chain Required non-null.
 * @return #TB_RHI_OK; #TB_RHI_DEVICE_LOST where the device is lost, in this call or before it;
 * otherwise why the backend could not show the image: #TB_RHI_UNAVAILABLE, #TB_RHI_OUT_OF_MEMORY
 * or #TB_RHI_SYSTEM_ERROR.
 * @par Threading Stage-owned.
 */
TB_API tb_rhi_result tb_rhi_swap_chain_present(tb_rhi_swap_chain *chain);

/**
 * @brief Size the images to a window's new size in pixels, or change vsync.
 * Waits for the GPU; the images change, and their handles with them.
 * @param chain Required non-null.
 * @param width Pixels; 0 keeps the window's.
 * @param height Pixels; 0 keeps the window's.
 * @param vsync true to wait for the display's refresh.
 * @param error May be NULL; on failure, says why.
 * @return #TB_RHI_OK, or why the images were not made: #TB_RHI_DEVICE_LOST where the device is
 * lost; #TB_RHI_UNAVAILABLE where the backend has no images for the window, as some have none for
 * a window of no pixels; #TB_RHI_OUT_OF_MEMORY; or #TB_RHI_SYSTEM_ERROR where the graphics API
 * refused. On failure the chain keeps the images it had, their handles and their size, so that
 * tb_rhi_swap_chain_current() still gives one.
 * @par Threading Stage-owned.
 */
TB_API tb_rhi_result tb_rhi_swap_chain_resize(tb_rhi_swap_chain *chain, uint32_t width,
                                              uint32_t height, bool vsync, tb_rhi_error *error);

/** @brief Begin a command list. It records until submitted or discarded.
 * @param device Required non-null; outlives the list.
 * @return The list, its device's, valid until the caller gives it back with tb_rhi_submit() or
 * tb_rhi_command_list_discard(), as it must before the device is destroyed. Never NULL. */
TB_API tb_rhi_command_list *tb_rhi_command_list_begin(tb_rhi_device *device);

/** @brief Give back a command list without running it.
 * @param list Required non-null; given back: it may not be used again.
 * @par Threading Externally synchronized with the list's recording. */
TB_API void tb_rhi_command_list_discard(tb_rhi_command_list *list);

/**
 * @brief Run command lists on the GPU, in order, after every submission
 * before.
 * @param device Required non-null.
 * @param lists Required non-null unless `count` is 0; `count` lists of this device, each out of
 * any pass. Each is given back, whatever the result: none may be used again.
 * @param count How many lists, 0 or more: every backend takes as many as it is given; 0 makes a
 * submission of no work, a point to wait for.
 * @param[out] submission Required: receives the submission's number, more than any before, on
 * success and on failure alike. It completes even when the lists ran nothing, so that
 * tb_rhi_wait() on it never waits for work that will not come.
 * @return #TB_RHI_OK; #TB_RHI_DEVICE_LOST where the device is lost, and none of the lists' work
 * ran; #TB_RHI_OUT_OF_MEMORY where the backend could not finish recording a list (Vulkan), and
 * none of the lists' work ran.
 * @par Threading Thread-safe, as one submission at a time.
 */
TB_API tb_rhi_result tb_rhi_submit(tb_rhi_device *device, tb_rhi_command_list *const *lists,
                                   size_t count, uint64_t *submission);

/** @brief The number of the last submission the GPU has finished.
 * @param device Required non-null.
 * @return That number, to compare with those tb_rhi_submit() returned. */
TB_API uint64_t tb_rhi_completed(tb_rhi_device *device);

/** @brief Wait until the GPU has finished a submission.
 * @param device Required non-null.
 * @param submission At most the last number tb_rhi_submit() returned.
 * @return #TB_RHI_OK, or #TB_RHI_DEVICE_LOST. */
TB_API tb_rhi_result tb_rhi_wait(tb_rhi_device *device, uint64_t submission);

/** @brief Wait until the GPU has finished everything submitted.
 * @param device Required non-null.
 * @return #TB_RHI_OK, or #TB_RHI_DEVICE_LOST. */
TB_API tb_rhi_result tb_rhi_wait_idle(tb_rhi_device *device);

/**
 * @brief Change resources' states.
 * @param list Required non-null; out of any pass.
 * @param barriers Required non-null; `count` of them, each naming one buffer
 * or one texture of the device.
 * @param count How many barriers; 0 records nothing.
 * @par Threading Externally synchronized, as every tb_rhi_cmd_ function is.
 */
TB_API void tb_rhi_cmd_barriers(tb_rhi_command_list *list, const tb_rhi_barrier *barriers,
                                size_t count);

/** @brief Change one resource's state.
 * @param list Required non-null; out of any pass.
 * @param barrier Required non-null; names one buffer or one texture of the device.
 * @par Threading Externally synchronized. */
TB_API void tb_rhi_cmd_barrier(tb_rhi_command_list *list, const tb_rhi_barrier *barrier);

/**
 * @brief Begin a pass: draws write its targets until tb_rhi_cmd_end_pass().
 * @param list Required non-null; out of any pass.
 * @param pass Required non-null; at least one target, all the same size.
 * @par Threading Externally synchronized.
 */
TB_API void tb_rhi_cmd_begin_pass(tb_rhi_command_list *list, const tb_rhi_pass *pass);

/** @brief End the pass.
 * @param list Required non-null; in a pass.
 * @par Threading Externally synchronized. */
TB_API void tb_rhi_cmd_end_pass(tb_rhi_command_list *list);

/** @brief Draw into a region of the targets, with depth from `near` to `far`.
 * @param list Required non-null; in a pass.
 * @param x The region's left edge, in pixels, as tb_rhi_rect::x.
 * @param y Its top edge, as tb_rhi_rect::y.
 * @param width Pixels across.
 * @param height Pixels down.
 * @param near_depth The depth the near plane is given.
 * @param far_depth The depth the far plane is given.
 * @par Threading Externally synchronized. */
TB_API void tb_rhi_cmd_viewport(tb_rhi_command_list *list, float x, float y, float width,
                                float height, float near_depth, float far_depth);

/** @brief Draw only inside a region of the targets.
 * @param list Required non-null; in a pass.
 * @param rect The region, in pixels from the targets' top left.
 * @par Threading Externally synchronized. */
TB_API void tb_rhi_cmd_scissor(tb_rhi_command_list *list, tb_rhi_rect rect);

/** @brief Use a pipeline for the draws or dispatches after.
 * @param list Required non-null.
 * @param pipeline A live pipeline of the list's device; not none.
 * @par Threading Externally synchronized. */
TB_API void tb_rhi_cmd_pipeline(tb_rhi_command_list *list, tb_rhi_pipeline pipeline);

/**
 * @brief Give the shaders of the draws or dispatches after a block of
 * constants, at register `b0`.
 * @param list Required non-null.
 * @param data Required non-null; `size` bytes, copied; a multiple of 4, at
 * most #TB_RHI_PUSH_CONSTANT_BYTES.
 * @param size How many bytes of `data`.
 * @par Threading Externally synchronized.
 */
TB_API void tb_rhi_cmd_push_constants(tb_rhi_command_list *list, const void *data, size_t size);

/**
 * @brief Bind a range of a constant buffer at register `b1` plus `slot`.
 * @param list Required non-null.
 * @param slot Below #TB_RHI_CONSTANT_BUFFER_SLOTS.
 * @param buffer A live buffer of the list's device, made with #TB_RHI_BUFFER_CONSTANT.
 * @param offset A multiple of #TB_RHI_CONSTANT_ALIGNMENT.
 * @par Threading Externally synchronized.
 */
TB_API void tb_rhi_cmd_constant_buffer(tb_rhi_command_list *list, uint32_t slot,
                                       tb_rhi_buffer buffer, uint64_t offset);

/** @brief Bind a vertex buffer of the pipeline from an offset.
 * @param list Required non-null.
 * @param slot Below #TB_RHI_VERTEX_BUFFERS.
 * @param buffer A live buffer of the list's device, made with #TB_RHI_BUFFER_VERTEX.
 * @param offset Bytes into the buffer where the vertices begin; at most its size.
 * @par Threading Externally synchronized. */
TB_API void tb_rhi_cmd_vertex_buffer(tb_rhi_command_list *list, uint32_t slot, tb_rhi_buffer buffer,
                                     uint64_t offset);

/** @brief Bind an index buffer of 16- or 32-bit indices.
 * @param list Required non-null.
 * @param buffer A live buffer of the list's device, made with #TB_RHI_BUFFER_INDEX.
 * @param offset Bytes into the buffer where the indices begin; at most its size.
 * @param format #TB_RHI_FORMAT_R16_UINT or #TB_RHI_FORMAT_R32_UINT.
 * @par Threading Externally synchronized. */
TB_API void tb_rhi_cmd_index_buffer(tb_rhi_command_list *list, tb_rhi_buffer buffer,
                                    uint64_t offset, tb_rhi_format format);

/** @brief Draw vertices, in a pass.
 * @param list Required non-null; in a pass, with a graphics pipeline set.
 * @param vertices How many vertices to draw.
 * @param instances How many instances to draw; 1 for a draw without instancing.
 * @param first_vertex The first vertex to draw.
 * @param first_instance The first instance to draw.
 * @par Threading Externally synchronized. */
TB_API void tb_rhi_cmd_draw(tb_rhi_command_list *list, uint32_t vertices, uint32_t instances,
                            uint32_t first_vertex, uint32_t first_instance);

/** @brief Draw indexed vertices, in a pass.
 * @param list Required non-null; in a pass, with a graphics pipeline set.
 * @param indices How many indices to draw.
 * @param instances How many instances to draw; 1 for a draw without instancing.
 * @param first_index The first index to read.
 * @param vertex_offset Added to each index to name its vertex.
 * @param first_instance The first instance to draw.
 * @par Threading Externally synchronized. */
TB_API void tb_rhi_cmd_draw_indexed(tb_rhi_command_list *list, uint32_t indices, uint32_t instances,
                                    uint32_t first_index, int32_t vertex_offset,
                                    uint32_t first_instance);

/** @brief Run a compute pipeline's groups, out of any pass.
 * @param list Required non-null; out of any pass, with a compute pipeline set.
 * @param x Groups along x.
 * @param y Groups along y.
 * @param z Groups along z.
 * @par Threading Externally synchronized. */
TB_API void tb_rhi_cmd_dispatch(tb_rhi_command_list *list, uint32_t x, uint32_t y, uint32_t z);

/** @brief The most timestamps one command list writes. */
#define TB_RHI_LIST_TIMESTAMPS 256u

/** @brief Write the GPU's clock to a buffer once the GPU has finished what
 * the list holds so far. The difference of two, over the device's
 * tb_rhi_device_info::timestamp_frequency, is the seconds between them. The
 * render graph's tb_render_graph_timings() does this for every pass. A GPU that
 * reads its clock only between passes, as Apple's do, gives the end of the pass
 * for one asked for in it.
 * @param list Required non-null; in a pass or out of any. It takes at most
 * #TB_RHI_LIST_TIMESTAMPS.
 * @param dest A live buffer of the list's device, of
 * #TB_RHI_MEMORY_READBACK, written by the time the submission is complete.
 * @param dest_offset Bytes into `dest`, a multiple of 8; 8 bytes, a
 * uint64_t, are written there.
 * @pre The device has #TB_RHI_FEATURE_TIMESTAMPS; asserted.
 * @par Threading Externally synchronized. */
TB_API void tb_rhi_cmd_timestamp(tb_rhi_command_list *list, tb_rhi_buffer dest,
                                 uint64_t dest_offset);

/** @brief Copy bytes between buffers, out of any pass.
 * @param list Required non-null; out of any pass.
 * @param dest A live buffer of the list's device, written.
 * @param dest_offset Bytes into `dest`; plus `size`, within it.
 * @param source A live buffer of the list's device, read.
 * @param source_offset Bytes into `source`; plus `size`, within it.
 * @param size Bytes to copy.
 * @par Threading Externally synchronized. */
TB_API void tb_rhi_cmd_copy_buffer(tb_rhi_command_list *list, tb_rhi_buffer dest,
                                   uint64_t dest_offset, tb_rhi_buffer source,
                                   uint64_t source_offset, uint64_t size);

/** @brief Copy from a buffer to a texture's image, out of any pass.
 * @param list Required non-null; out of any pass.
 * @param copy Required non-null.
 * @par Threading Externally synchronized. */
TB_API void tb_rhi_cmd_copy_buffer_to_texture(tb_rhi_command_list *list,
                                              const tb_rhi_texture_copy *copy);

/** @brief Copy from a texture's image to a buffer, out of any pass.
 * @param list Required non-null; out of any pass.
 * @param copy Required non-null.
 * @par Threading Externally synchronized. */
TB_API void tb_rhi_cmd_copy_texture_to_buffer(tb_rhi_command_list *list,
                                              const tb_rhi_texture_copy *copy);

/** @brief Name the commands after, until tb_rhi_cmd_end_marker(), for
 * debuggers such as PIX and RenderDoc.
 * @param list Required non-null.
 * @param name Required non-null; copied.
 * @par Threading Externally synchronized. */
TB_API void tb_rhi_cmd_begin_marker(tb_rhi_command_list *list, const char *name);

/** @brief End the innermost marker.
 * @param list Required non-null; inside a marker.
 * @par Threading Externally synchronized. */
TB_API void tb_rhi_cmd_end_marker(tb_rhi_command_list *list);

#endif
