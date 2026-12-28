/** @file rhi_native.h
 * @brief The graphics API's own objects behind the RHI's handles, for code
 * that calls the API itself: a vendor's library, or a feature the RHI does
 * not have.
 *
 * This is the RHI's escape hatch. A caller drops to the API for one thing
 * and keeps the RHI for the rest:
 *
 * @code{.c}
 * tb_rhi_native_device native = {0};
 * if (tb_rhi_native_device_of(device, &native))
 * {
 *     // Between passes: the RHI's barriers have put the texture in the state.
 *     ID3D12GraphicsCommandList *commands = tb_rhi_cmd_begin_native(list);
 *     vendor_evaluate(commands, tb_rhi_native_texture(device, texture),
 *                     tb_rhi_native_state(device, TB_RHI_STATE_SHADER_READ));
 *     tb_rhi_cmd_end_native(list);
 * }
 * @endcode
 *
 * A backend may give no objects. Every function says so by its result,
 * and none fails for it: a caller without them does without the feature.
 *
 * No header of the graphics API is included: the objects are given as
 * `void *`, and a caller that uses them includes the API's own headers.
 *
 * @par Layer
 * Primitives. Nothing in the engine is built over them but the upscalers
 * (badger/upscaler.h).
 *
 * @par Threading
 * As the RHI's: the device's functions are thread-safe unless they say
 * otherwise, and a command list belongs to the thread that records it.
 */
#ifndef TB_RHI_NATIVE_H
#define TB_RHI_NATIVE_H

#include "badger/api.h"
#include "badger/rhi.h"

#include <stdbool.h>
#include <stdint.h>

/** @brief Bytes that name an adapter to the system: a Windows LUID. */
#define TB_RHI_NATIVE_ADAPTER_BYTES 8u

/** @brief A device's own objects, borrowed from it: valid until it is
 * destroyed, recreated or recovered. */
typedef struct tb_rhi_native_device
{
    void *device; /**< D3D12: an `ID3D12Device *`. Metal: an `id<MTLDevice>`. */
    void *queue;  /**< D3D12: its `ID3D12CommandQueue *`. Metal: its `id<MTLCommandQueue>`. */
    uint8_t adapter[TB_RHI_NATIVE_ADAPTER_BYTES]; /**< D3D12: the adapter's LUID. */
} tb_rhi_native_device;

/**
 * @brief What a vendor's library puts in front of a device's swap chains.
 *
 * Such a library may have to see each present, and does it by standing in
 * for the swap chain. Each function is given where the RHI keeps the chain,
 * a D3D12 `IDXGISwapChain3 *`, and may put another in its place, with the
 * reference the RHI held passing to what it puts there.
 */
typedef struct tb_rhi_swap_chain_hook
{
    /** Given what each chain is about to be made by, a D3D12
     * `IDXGIFactory6 *`, for that chain alone, and may put another in its
     * place as with a chain; NULL for no wish to. */
    void (*make)(void *user, void **factory);
    /** Given each chain, those that live when the hook is set and those made
     * after. Required. */
    void (*attach)(void *user, void **swap_chain);
    /** Undoes `attach`, for each chain before it is released, and for all
     * when the hook is taken away. Required. */
    void (*detach)(void *user, void **swap_chain);
    void *user; /**< Given to each; outlives the hook. */
} tb_rhi_swap_chain_hook;

/**
 * @brief A device's own objects.
 * @param device Required non-null.
 * @param[out] native Required non-null; zeroed on false.
 * @return Whether the backend gives them.
 * @par Threading Thread-safe.
 */
TB_API bool tb_rhi_native_device_of(tb_rhi_device *device, tb_rhi_native_device *native);

/**
 * @brief The object behind a texture.
 * @param device Required non-null.
 * @param texture A live texture of the device.
 * @return D3D12: an `ID3D12Resource *`; Metal: an `id<MTLTexture>`. The
 * texture's, valid until it is destroyed. NULL where the backend gives none.
 * @par Threading Thread-safe.
 */
TB_API void *tb_rhi_native_texture(tb_rhi_device *device, tb_rhi_texture texture);

/**
 * @brief What the graphics API calls a state of the RHI.
 * @param device Required non-null.
 * @param state Any state.
 * @return D3D12: bits of `D3D12_RESOURCE_STATES`. 0 on Metal, which has no
 * states, and where the backend gives no objects.
 * @par Threading Thread-safe.
 */
TB_API uint32_t tb_rhi_native_state(tb_rhi_device *device, tb_rhi_state state);

/**
 * @brief Begin recording a list's commands through the graphics API.
 *
 * The caller leaves every resource in the state it found it in.
 * @param list Required non-null; outside a pass.
 * @return D3D12: an `ID3D12GraphicsCommandList *`; Metal: an
 * `id<MTLCommandBuffer>` with no encoder open, to be left so. Borrowed until
 * tb_rhi_cmd_end_native(). NULL where the backend gives none, and then
 * tb_rhi_cmd_end_native() is not called.
 * @par Threading Externally synchronized with the list.
 */
TB_API void *tb_rhi_cmd_begin_native(tb_rhi_command_list *list);

/**
 * @brief Go back to recording through the RHI, which puts back what its
 * commands rely on. The pipeline, the constants and the vertex buffers are
 * to be set again, as after tb_rhi_command_list_begin().
 * @param list Required non-null, after tb_rhi_cmd_begin_native().
 * @par Threading Externally synchronized with the list.
 */
TB_API void tb_rhi_cmd_end_native(tb_rhi_command_list *list);

/**
 * @brief Put a vendor's library in front of a device's swap chains, or take
 * it away.
 * @param device Required non-null, with no frame being presented.
 * @param hook Copied; or NULL to detach the one there is. A device has one
 * at a time: setting a second is a contract violation.
 * @return Whether the backend can; where it cannot, nothing is attached.
 * @par Threading Externally synchronized with the device's swap chains.
 */
TB_API bool tb_rhi_device_hook_swap_chains(tb_rhi_device *device,
                                           const tb_rhi_swap_chain_hook *hook);

#endif
