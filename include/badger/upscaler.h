/** @file upscaler.h
 * @brief Upscalers: what makes a frame of the output's resolution from one
 * drawn smaller, and the frames before it.
 *
 * The renderer has one of its own, its temporal anti-aliasing, which always
 * runs. A vendor's (DLSS, FSR, XeSS, MetalFX) is a tb_upscaler: a table of
 * functions a renderer is given and calls by name.
 *
 * @code{.c}
 * tb_renderer_add_upscaler(renderer, tb_upscaler_dlss());
 *
 * tb_renderer_quality quality = TB_RENDERER_QUALITY_INIT;
 * quality.upscaler = "dlss";
 * quality.upscaler_mode = TB_UPSCALER_MODE_QUALITY;
 * tb_renderer_set_quality(renderer, &quality);
 *
 * tb_renderer_upscaler_status status = {0};
 * tb_renderer_upscaler_status_of(renderer, &status);  // What runs, or why not.
 * @endcode
 *
 * An upscaler that cannot run is an unavailable capability, never an error:
 * the renderer draws with its own, and says why.
 *
 * @par Layer
 * An upscaler is a primitive: a program without the engine's renderer calls
 * its functions itself, with textures and a command list of its device. The
 * renderer's functions (badger/renderer.h) are the productivity layer over
 * it.
 *
 * @par Writing one
 * Fill in a tb_upscaler with static storage duration and give it to
 * tb_renderer_add_upscaler(). The functions reach the graphics API's own
 * objects through badger/rhi_native.h.
 *
 * @par Threading
 * An upscaler's functions are called from one thread at a time: the one
 * that draws.
 */
#ifndef TB_UPSCALER_H
#define TB_UPSCALER_H

#include "badger/api.h"
#include "badger/math.h"
#include "badger/rhi.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct tb_log;

/** @brief How far an upscaler upscales, in the order of the setting
 * `graphics.upscaler_mode`. */
typedef enum tb_upscaler_mode
{
    TB_UPSCALER_MODE_NATIVE,            /**< Not at all: it smooths edges (DLAA). */
    TB_UPSCALER_MODE_QUALITY,           /**< From about two thirds each way. */
    TB_UPSCALER_MODE_BALANCED,          /**< From about 0.58. */
    TB_UPSCALER_MODE_PERFORMANCE,       /**< From a half. */
    TB_UPSCALER_MODE_ULTRA_PERFORMANCE, /**< From a third. */
    TB_UPSCALER_MODE_COUNT              /**< How many there are. */
} tb_upscaler_mode;

/** @brief Bytes of a tb_upscaler_error's message, its NUL included. */
#define TB_UPSCALER_MESSAGE_CAPACITY 256u

/** @brief Why an upscaler cannot run, for an options menu and the log. */
typedef struct tb_upscaler_error
{
    char message[TB_UPSCALER_MESSAGE_CAPACITY]; /**< UTF-8, NUL-terminated; empty for none. */
} tb_upscaler_error;

/** @brief A frame for an upscaler to upscale: textures of the size drawn at,
 * and what was seen through which camera. All are borrowed for the call. */
typedef struct tb_upscaler_frame
{
    /** To record into, outside a pass. */
    tb_rhi_command_list *list;
    /** The frame's number, more than any before: the one a latency reducer on
     * the same device is told of the frame by (badger/latency.h). */
    uint64_t frame;
    /** The scene's linear light, jittered, before tone mapping; in
     * #TB_RHI_STATE_SHADER_READ. */
    tb_rhi_texture color;
    /** Its depth, reversed: 1 near and 0 far; in #TB_RHI_STATE_SHADER_READ. */
    tb_rhi_texture depth;
    /** Of every pixel, where what it shows was in the last frame, less where
     * it is, in texture coordinates, without the jitter; in
     * #TB_RHI_STATE_SHADER_READ. */
    tb_rhi_texture motion;
    /** What it writes: `output_width` by `output_height`, in
     * #TB_RHI_STATE_STORAGE. Made to be a render target too. */
    tb_rhi_texture output;
    tb_upscaler_mode mode;  /**< As the render size was asked for. */
    uint32_t render_width;  /**< Pixels drawn, across. */
    uint32_t render_height; /**< Pixels drawn, down. */
    uint32_t output_width;  /**< Pixels to make, across. */
    uint32_t output_height; /**< Pixels to make, down. */
    /** How far the scene was moved within its pixels: from -0.5 to 0.5 of
     * one drawn, x right and y down. */
    tb_vec2 jitter;
    tb_mat4 view;             /**< The world to the camera. */
    tb_mat4 projection;       /**< The camera to clip space, without the jitter. */
    tb_mat4 clip_to_previous; /**< This frame's clip space to the last's, without jitter. */
    /** The color is of rays traced this frame, a few a pixel, and nothing has
     * denoised it: the upscaler does, by the four textures that follow, which
     * are of the size drawn at and in #TB_RHI_STATE_SHADER_READ. Only given
     * to one whose `denoises` said it does; else they are no textures. */
    bool noisy;
    /** How much light of every way about it each pixel's surface sends on;
     * 1 for the sky and for what is its color alone. */
    tb_rhi_texture diffuse_albedo;
    /** How much of what it reflects each sends on, seen from the camera. */
    tb_rhi_texture specular_albedo;
    /** Each one's normal in the world, and its roughness in alpha. */
    tb_rhi_texture normal_roughness;
    /** Meters from each to what it reflects; no texture where reflections
     * are not traced. */
    tb_rhi_texture specular_distance;
    float near_plane;  /**< Meters to the nearest drawn. */
    float far_plane;   /**< Meters to the farthest drawn; 0 for no end. */
    bool orthographic; /**< The camera has no perspective. */
    /** Nothing before follows into this frame: the camera was cut, or the
     * size changed. */
    bool reset;
} tb_upscaler_frame;

/** @brief The name that asks for whichever upscaler runs: the first a renderer
 * was given that can, and the engine's own where none does. No upscaler has it
 * for its own. */
#define TB_UPSCALER_AUTOMATIC "auto"

/** @brief An upscaler, as its functions. */
typedef struct tb_upscaler
{
    const char *name;  /**< What `graphics.upscaler` calls it: "dlss". Required. */
    const char *title; /**< What a player reads: "NVIDIA DLSS". Required. */
    uint32_t version;  /**< Its own, from 1. */
    /** #TB_UPSCALER_AUTOMATIC passes it by: it runs only where it is asked for
     * by its name, since the engine's own is the better choice. */
    bool by_name_only;
    /** Whether it could run on a device, found without starting it, so that
     * an options menu may ask: the adapter is one it knows and its libraries
     * are there. On false, `error` says what is missing. Required. */
    bool (*available)(tb_rhi_device *device, tb_upscaler_error *error);
    /** Start it on a device, whose GPU is idle. On false, `error` says why
     * and nothing is left to destroy. `log` may be NULL, and outlives it.
     * Required. */
    bool (*create)(tb_rhi_device *device, struct tb_log *log, void **state,
                   tb_upscaler_error *error);
    /** Stop it, with the GPU idle and its device alive. Required. */
    void (*destroy)(void *state);
    /** The size to draw at for an output's; false where the mode or the size
     * is one it cannot do. Required. */
    bool (*render_size)(void *state, tb_upscaler_mode mode, uint32_t output_width,
                        uint32_t output_height, uint32_t *width, uint32_t *height);
    /** Record the upscale of a frame; false, with `error`, when it could
     * not, and the output then holds nothing. Leaves every texture in the
     * state it came in. Required. */
    bool (*record)(void *state, const tb_upscaler_frame *frame, tb_upscaler_error *error);
    /** Whether it denoises what rays traced, as one started: asked each frame
     * in which rays are, before it is drawn. Then the engine's denoiser is
     * left out, and the frame is `noisy`. NULL for one that never does. */
    bool (*denoises)(void *state);
} tb_upscaler;

/**
 * @brief NVIDIA DLSS Super Resolution, as an upscaler: "dlss"; and, where
 * rays are traced, Ray Reconstruction, which denoises them too.
 *
 * It runs on Windows, through Direct3D 12, on a GeForce RTX, with NVIDIA's
 * libraries in the directory `streamline` beside the program, which are
 * loaded when it starts and never linked. Anywhere else it is unavailable,
 * and says why. It serves one renderer of a program at a time.
 *
 * The application runner and the host give it to the renderers they make. A
 * program with a renderer of its own calls tb_renderer_add_upscaler().
 * @return The upscaler, of static storage duration; never NULL.
 * @par Threading Thread-safe; the upscaler's functions are as #tb_upscaler says.
 */
TB_API const tb_upscaler *tb_upscaler_dlss(void);

/**
 * @brief Apple MetalFX's temporal scaler, as an upscaler: "metalfx".
 *
 * It runs on macOS 13 and later, through Metal, on a GPU that Apple's
 * framework supports. The framework is part of macOS and is loaded when it is
 * first asked about. Anywhere else it is unavailable, and says why.
 *
 * It runs only where it is asked for by name: #TB_UPSCALER_AUTOMATIC leaves a
 * Mac to the engine's own upscaler.
 *
 * The application runner and the host give it to the renderers they make. A
 * program with a renderer of its own calls tb_renderer_add_upscaler().
 * @return The upscaler, of static storage duration; never NULL.
 * @par Threading Thread-safe; the upscaler's functions are as #tb_upscaler says.
 */
TB_API const tb_upscaler *tb_upscaler_metalfx(void);

#endif
