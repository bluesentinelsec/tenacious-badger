/** @file frame_generator.h
 * @brief Frame generation: frames shown between the rendered ones, made on the
 * GPU from what the renderer knows of both.
 *
 * It makes motion smoother, and not the game more responsive: a generated
 * frame holds no new input, and showing it holds the rendered one back. So a
 * renderer that generates frames runs with low latency (badger/latency.h).
 *
 * A vendor's (DLSS Frame Generation, FSR Frame Generation) is a
 * tb_frame_generator: a table of functions a renderer is given and calls. The
 * engine has none of its own.
 *
 * @code{.c}
 * tb_renderer_set_frame_generation(renderer, TB_FRAME_GENERATION_2X);
 * // Each frame:
 * if (menu_is_open)
 * {
 *     tb_renderer_hold_frame_generation(renderer);  // This frame alone is shown.
 * }
 *
 * tb_renderer_generation_status status = {0};
 * tb_renderer_generation_status_of(renderer, &status);  // What runs, or why not.
 * @endcode
 *
 * A generator that cannot run is an unavailable capability, never an error:
 * the rendered frames are shown, and the status says why.
 *
 * @par Layer
 * A generator is a primitive: a program without the engine's renderer calls
 * its functions itself. The renderer's functions (badger/renderer.h) are the
 * productivity layer over it.
 *
 * @par Writing one
 * Fill in a tb_frame_generator with static storage duration and give it to
 * tb_renderer_add_frame_generator(). It reaches the graphics API's own
 * objects, and the swap chain, through badger/rhi_native.h.
 *
 * @par Threading
 * A generator's functions are called from one thread at a time: the one that
 * draws and presents.
 */
#ifndef TB_FRAME_GENERATOR_H
#define TB_FRAME_GENERATOR_H

#include "badger/api.h"
#include "badger/math.h"
#include "badger/rhi.h"

#include <stdbool.h>
#include <stdint.h>

struct tb_log;

/** @brief How many frames are shown for each one rendered, in the order of the
 * setting `graphics.frame_generation`. */
typedef enum tb_frame_generation
{
    TB_FRAME_GENERATION_OFF, /**< One: the rendered. */
    TB_FRAME_GENERATION_2X,  /**< Two. */
    TB_FRAME_GENERATION_3X,  /**< Three. */
    TB_FRAME_GENERATION_4X,  /**< Four. */
    TB_FRAME_GENERATION_5X,  /**< Five. */
    TB_FRAME_GENERATION_6X,  /**< Six. */
    /** As many as the display can show, from none to the generator's most;
     * where it cannot tell, its most. */
    TB_FRAME_GENERATION_AUTO,
    TB_FRAME_GENERATION_COUNT /**< The number of modes. */
} tb_frame_generation;

/** @brief Bytes of a tb_frame_generator_error's message, its NUL included. */
#define TB_FRAME_GENERATOR_ERROR_CAPACITY 256u

/** @brief Why a generator cannot run. */
typedef struct tb_frame_generator_error
{
    char message[TB_FRAME_GENERATOR_ERROR_CAPACITY]; /**< UTF-8, for a player; empty for none. */
} tb_frame_generator_error;

/** @brief A rendered frame, for the frames before it to be made from. The
 * textures are borrowed until the frame has been presented, and are in
 * #TB_RHI_STATE_SHADER_READ. */
typedef struct tb_frame_generator_frame
{
    /** To record into, outside a pass; the last work of the frame. */
    tb_rhi_command_list *list;
    /** The frame's number, more than any before: the one a latency reducer and
     * an upscaler on the same device are told of the frame by. */
    uint64_t frame;
    /** Its depth, reversed: 1 near and 0 far; of the size drawn at. */
    tb_rhi_texture depth;
    /** Of every pixel, where what it shows was in the last frame, less where
     * it is, in texture coordinates, without the jitter; of the size drawn
     * at. */
    tb_rhi_texture motion;
    /** What is shown, without the interface over it: of the swap chain's size
     * and format. */
    tb_rhi_texture scene;
    /** How far the interface covers each pixel, from 0 to 1, in one channel:
     * of the swap chain's size. */
    tb_rhi_texture interface_opacity;
    uint32_t render_width;    /**< Pixels drawn, across. */
    uint32_t render_height;   /**< Pixels drawn, down. */
    uint32_t output_width;    /**< The swap chain's, across. */
    uint32_t output_height;   /**< The swap chain's, down. */
    tb_rhi_rect rect;         /**< Where in the output the depth and the motion are of. */
    tb_vec2 jitter;           /**< As a tb_upscaler_frame's. */
    tb_mat4 view;             /**< The world to the camera. */
    tb_mat4 projection;       /**< The camera to clip space, without the jitter. */
    tb_mat4 clip_to_previous; /**< This frame's clip space to the last's, without jitter. */
    float near_plane;         /**< Meters to the nearest drawn. */
    float far_plane;          /**< Meters to the farthest drawn; 0 for no end. */
    bool orthographic;        /**< The camera has no perspective. */
    bool reset;               /**< Nothing before follows into this frame: nothing is made. */
} tb_frame_generator_frame;

/** @brief What generates frames. Every field is required. */
typedef struct tb_frame_generator
{
    const char *name;  /**< What names it: `dlss`; ASCII, without spaces. */
    const char *title; /**< What a player reads: `NVIDIA DLSS Frame Generation`; UTF-8. */
    uint32_t version;  /**< Of this implementation, from 1. */
    /** Whether it could run on a device, found without starting it.
     * @param device Required.
     * @param[out] error Required: receives why not, when it could not.
     * @return Whether it could. */
    bool (*available)(tb_rhi_device *device, tb_frame_generator_error *error);
    /** Start it on a device, generating nothing yet, with the GPU idle and no
     * swap chain, so that the next one made is one it can show frames
     * through.
     * @param device Required; outlives the state.
     * @param log Where it writes; may be NULL; borrowed until `destroy`.
     * @param[out] state Required: receives what the other functions are given.
     * @param[out] error Required: receives why it did not start.
     * @return Whether it started; where it did not, there is nothing to destroy. */
    bool (*create)(tb_rhi_device *device, struct tb_log *log, void **state,
                   tb_frame_generator_error *error);
    /** Stop it, with the GPU idle, the swap chain it showed through gone, and
     * before its device goes.
     * @param state What `create` made. */
    void (*destroy)(void *state);
    /** The most frames it can put between two rendered ones, once a swap chain
     * was made.
     * @param state What `create` made.
     * @param width Of the swap chain.
     * @param height Of the swap chain.
     * @return How many; 0 where none can be made at such a size. */
    uint32_t (*most)(void *state, uint32_t width, uint32_t height);
    /** Generate so many from the next present on; called when that changes.
     * @param state What `create` made.
     * @param generated Between two rendered frames, at most `most`; 0 to rest,
     * keeping what it would need to go on at once.
     * @param automatic `generated` is the most, and fewer where they would
     * not be seen. */
    void (*generate)(void *state, uint32_t generated, bool automatic);
    /** Take a rendered frame, in each frame that is to generate. Leaves every
     * texture in the state it came in.
     * @param state What `create` made.
     * @param frame Required, for the call.
     * @param[out] error Required: receives why it could not.
     * @return Whether it could; one that could not is stopped. */
    bool (*record)(void *state, const tb_frame_generator_frame *frame,
                   tb_frame_generator_error *error);
    /** Hear that a frame was presented, at once after it was.
     * @param state What `create` made.
     * @param[out] error Required: receives what went wrong, if anything did.
     * @return How many frames were shown since the last call, the rendered one
     * among them; 0 for a fault, and the generator is stopped. */
    uint32_t (*presented)(void *state, tb_frame_generator_error *error);
} tb_frame_generator;

/**
 * @brief NVIDIA DLSS Frame Generation, for a renderer or a caller's own use.
 *
 * It runs on a GeForce RTX 40 or newer, through D3D12 on Windows, with
 * NVIDIA's libraries in `streamline` beside the program, which
 * `tools/fetch_streamline.py` fetches, and with NVIDIA Reflex
 * (tb_latency_reflex()) running on the same device. The most frames it makes
 * depend on the GPU: one between two on a GeForce RTX 40.
 *
 * @return The generator, always there and never NULL: elsewhere `available`
 * says why it is not. Static; never freed.
 * @par Layer
 * Primitive. The application runner and the studio's host give it to their
 * renderers; a caller gives it with tb_renderer_add_frame_generator().
 * @par Threading Thread-safe.
 */
TB_API const tb_frame_generator *tb_frame_generator_dlss(void);

#endif
