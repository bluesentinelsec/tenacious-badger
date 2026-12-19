/** @file host_kit.h
 * @brief The host's kit for developer scenes: what the engine's developer
 * demos draw with, and the adapter that makes each a scene of the host
 * (badger/host.h).
 *
 * A kit scene is a create, a draw and a destroy over a tb_host_kit of the
 * renderer, its device, the fonts of the catalog's roles, a shader compiler
 * for the backend, the scene's files and a fly camera. The kit runs the fly
 * camera (the right mouse button held, the mouse to look, W A S D to move,
 * Q and E down and up, Shift faster, the wheel the speed), the inspector
 * over every kit scene (F1 or the backquote: every engine setting, and the
 * frame's statistics), and the frame time in the corner; while the host
 * captures a card, it draws neither. See docs/demo.md.
 *
 * A kit scene's sources define it, and a host scene that names it, which
 * the host runs with the kit:
 *
 * @code
 * static const tb_host_kit_scene grid_kit = {
 *     .create = grid_create, .draw = grid_draw, .destroy = grid_destroy,
 *     .clear = {0.1f, 0.1f, 0.12f, 1.0f}};
 *
 * const tb_host_scene grid_scene = {.kit = &grid_kit};
 * @endcode
 *
 * @par Threading
 * Stage-owned, as every host scene is: the host calls every function on the
 * thread that runs the game loop, which renders.
 */
#ifndef TB_HOST_KIT_H
#define TB_HOST_KIT_H

#include "badger/api.h"
#include "badger/engine_settings.h"
#include "badger/font.h"
#include "badger/font_catalog.h"
#include "badger/host.h"
#include "badger/renderer.h"
#include "badger/rhi.h"
#include "badger/vfs.h"
#include "badger/window.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct tb_d3dcompiler;
struct tb_dxc;

/** @brief Bytes of the reason the kit has no shader compiler. */
#define TB_HOST_KIT_REASON_CAPACITY 512

/** @brief The fonts every kit scene may draw text in: the engine catalog's
 * roles, each at its own size (tb_host_kit::specs). A font this build of the
 * engine does not carry is NULL, and what would be drawn in it is not. */
typedef enum tb_host_kit_font
{
    TB_HOST_KIT_FONT_UI,        /**< The UI role. */
    TB_HOST_KIT_FONT_BODY,      /**< The body role: paragraphs. */
    TB_HOST_KIT_FONT_HEADING,   /**< The heading role. */
    TB_HOST_KIT_FONT_MONOSPACE, /**< The monospace role. */
    TB_HOST_KIT_FONT_PIXEL,     /**< The pixel role, drawn at whole multiples of pixel_size. */
    TB_HOST_KIT_FONT_COUNT      /**< The number of fonts. */
} tb_host_kit_font;

/** @brief What every kit scene draws with. The kit's; valid from the
 * scene's create to its destroy. A scene reads it, and may move the camera. */
typedef struct tb_host_kit
{
    tb_host_context *context;           /**< The scene's context. */
    tb_renderer *renderer;              /**< The host's renderer. */
    tb_rhi_device *device;              /**< The renderer's, again after the renderer moves. */
    tb_rhi_device_info info;            /**< The device's backend and adapter. */
    struct tb_dxc *dxc;                 /**< For D3D12; NULL for other backends, or none. */
    struct tb_d3dcompiler *d3dcompiler; /**< For D3D11; NULL for other backends, or none. */
    /** Why the backend has no shader compiler, when it needs one and has
     * none; empty otherwise. Scenes that compile their own shaders say it. */
    char no_compiler[TB_HOST_KIT_REASON_CAPACITY];
    tb_window *window;                          /**< The host's window; NULL where it has none. */
    tb_vfs *files;                              /**< The scene's files (tb_host_context_files()). */
    tb_camera camera;                           /**< The fly camera, which 3D scenes draw from. */
    tb_font_catalog *catalog;                   /**< Holds the fonts' bytes. */
    tb_font *fonts[TB_HOST_KIT_FONT_COUNT];     /**< Each role's font, or NULL. */
    tb_font_spec specs[TB_HOST_KIT_FONT_COUNT]; /**< Each font's role, and its size. */
    float pixel_size; /**< The pixel font's design size, in pixels to the em. */
    float ui_scale;   /**< The interface's zoom over the display's scale: 1 is 100%. */
    const tb_engine_settings *engine; /**< The engine's settings, which scenes may bind. */
    bool cpu_skinning;                /**< Skinned meshes forced onto the CPU. */
} tb_host_kit;

/** @brief A frame of a kit scene. */
typedef struct tb_host_kit_frame
{
    /** The scene's simulated time since it entered, between its last two
     * ticks; still while it is paused. */
    double seconds;
    double delta_seconds; /**< Real time since the last frame. */
} tb_host_kit_frame;

/** @brief A kit scene: made when its host scene begins, drawn each frame
 * between the renderer's begin and end, released when it ends. `state` is
 * the scene's. A host scene names it in its `kit`. */
typedef struct tb_host_kit_scene
{
    /** Required: make the state; false when it cannot be, and destroy is
     * then called on what was made. */
    bool (*create)(tb_host_kit *kit, void **state);
    /** Required: draw, between the renderer's begin and end. */
    void (*draw)(tb_host_kit *kit, void *state, const tb_host_kit_frame *frame);
    /** Required: release the state, which may be half made. */
    void (*destroy)(tb_host_kit *kit, void *state);
    /** Optional: each window event, before the inspector and the fly
     * camera; true takes it. */
    bool (*event)(tb_host_kit *kit, void *state, const tb_window_event *event);
    /** Optional, for a scene that owns raw RHI objects: release its memory
     * alone, when the device that held its objects is gone, as when the
     * renderer moved to another backend; the kit then makes the scene again.
     * NULL for a scene that draws through the renderer alone, whose handles
     * outlive a move. */
    void (*forget)(void *state);
    tb_vec4 clear; /**< The color behind everything. */
    /** A tool's: no design size, whatever the settings say, so that its
     * units are logical pixels over the whole window. */
    bool whole_window;
    /** The scene takes F1 to F12 before the inspector, which the backquote
     * then shows and hides alone. */
    bool function_keys;
    /** The scene moves the camera itself, by setting tb_host_kit::camera:
     * the kit's fly camera is off, and takes no events. */
    bool own_camera;
    /** The scene covers the window with an interface of its own, as a tool
     * does: the kit draws no frame time over it. */
    bool no_status;
} tb_host_kit_scene;

/** @brief The number of meshes of tb_host_kit_shapes: every shape the
 * renderer generates, in the order of tb_mesh_shape. */
#define TB_HOST_KIT_SHAPE_COUNT 7

/** @brief The shapes, which several scenes draw under what they show:
 * every shape the renderer generates, turning in a row, and a floor. */
typedef struct tb_host_kit_shapes
{
    tb_mesh *meshes[TB_HOST_KIT_SHAPE_COUNT]; /**< In the order of tb_mesh_shape. */
    tb_mesh *floor;                           /**< Under them. */
} tb_host_kit_shapes;

/** @brief A kit scene's create for the shapes. @param kit Required.
 * @param[out] state Required: receives a tb_host_kit_shapes, the caller's to release with
 * tb_host_kit_shapes_destroy().
 * @return True. */
TB_API bool tb_host_kit_shapes_create(tb_host_kit *kit, void **state);

/** @brief A kit scene's draw for the shapes, lit, at the frame's time.
 * @param kit Required. @param state The shapes. @param frame Required. */
TB_API void tb_host_kit_shapes_draw(tb_host_kit *kit, void *state, const tb_host_kit_frame *frame);

/** @brief A kit scene's destroy for the shapes. @param kit Required.
 * @param state The shapes; NULL is ignored. */
TB_API void tb_host_kit_shapes_destroy(tb_host_kit *kit, void *state);

/**
 * @brief Make a shader for the device's backend from HLSL in memory:
 * compiled to DXIL through DXC for D3D12, to DXBC through D3DCompiler for
 * D3D11, and by the engine's compiler for the rest; the text itself for the
 * null backend, which accepts anything.
 * @param kit Required. @param path The source's name, for messages.
 * @param source Required: the HLSL. @param entry Required: the entry point.
 * @param stage The stage. @param shader Required: receives the shader.
 * @return False when it cannot be made: without a compiler, or for an error
 * in the source, each written to standard error.
 */
TB_API bool tb_host_kit_shader(tb_host_kit *kit, const char *path, const char *source,
                               const char *entry, tb_rhi_stage stage, tb_rhi_shader *shader);

/** @brief A graphics pipeline's description that draws in the renderer's
 * scene pass: its target formats, and reversed depth tested and written.
 * @param kit Required. @return The description, without shaders. */
TB_API tb_rhi_graphics_pipeline_desc tb_host_kit_pipeline_desc(const tb_host_kit *kit);

/**
 * @brief A pipeline from one source's MainVS and MainPS, the shaders
 * released.
 * @param kit Required. @param path The source's name, for messages.
 * @param source Required: the HLSL. @param desc Required: the description,
 * whose shaders this fills. @param pipeline Required: receives it.
 * @return False when it cannot be made, with why written to standard error.
 */
TB_API bool tb_host_kit_pipeline(tb_host_kit *kit, const char *path, const char *source,
                                 tb_rhi_graphics_pipeline_desc *desc, tb_rhi_pipeline *pipeline);

#endif
