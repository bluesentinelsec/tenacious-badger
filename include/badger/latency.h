/** @file latency.h
 * @brief Low latency: how soon a frame shows the input it was made from.
 *
 * A frame that begins too early waits for the GPU with its input already
 * read, and shows it late. A renderer asked for low latency begins each frame
 * when the GPU is about to be free instead (tb_renderer_wait_for_input()). It
 * does that by itself on any GPU. A vendor's library (NVIDIA Reflex, AMD
 * Anti-Lag 2), which knows more of its driver, is a tb_latency_reducer: a
 * table of functions a renderer is given and runs in place of its own.
 *
 * @code{.c}
 * tb_renderer_set_latency(renderer, TB_LATENCY_ON);
 * while (running)
 * {
 *     tb_renderer_wait_for_input(renderer);  // Then read events: they are fresh.
 *     read_events();
 *     draw(renderer);
 * }
 * tb_renderer_latency_status status = {0};
 * tb_renderer_latency_status_of(renderer, &status);  // How long input takes.
 * @endcode
 *
 * @par Layer
 * A reducer is a primitive: a program without the engine's renderer calls its
 * functions itself, around its own frames. The renderer's functions
 * (badger/renderer.h) are the productivity layer over it.
 *
 * @par Writing one
 * Fill in a tb_latency_reducer with static storage duration and give it to
 * tb_renderer_add_latency_reducer(). Its functions reach the graphics API's
 * own objects through badger/rhi_native.h.
 *
 * @par Threading
 * A reducer's functions are called from one thread at a time: the one that
 * draws.
 */
#ifndef TB_LATENCY_H
#define TB_LATENCY_H

#include "badger/api.h"
#include "badger/rhi.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct tb_log;

/** @brief How hard to work for a short wait from input to its frame, in the
 * order of the setting `graphics.low_latency`. */
typedef enum tb_latency_mode
{
    TB_LATENCY_OFF, /**< Frames begin as soon as they can: the most frames a second. */
    TB_LATENCY_ON,  /**< A frame begins when the GPU is about to be free for it. */
    /** The shortest wait, whatever power it takes: a vendor's may keep the
     * GPU's clocks high. The engine's own does what it does for
     * #TB_LATENCY_ON, which leaves nothing in a queue. */
    TB_LATENCY_BOOST
} tb_latency_mode;

/** @brief The places in a frame a reducer is told of, in the order they
 * come. */
typedef enum tb_latency_marker
{
    TB_LATENCY_SIMULATION_START, /**< The frame begins: its input is about to be read. */
    TB_LATENCY_SIMULATION_END,   /**< What the frame shows is decided. */
    TB_LATENCY_SUBMIT_START,     /**< The first of the GPU's work is about to be recorded. */
    TB_LATENCY_SUBMIT_END,       /**< The last of it was submitted. */
    TB_LATENCY_PRESENT_START,    /**< The swap chain is about to be asked to show it. */
    TB_LATENCY_PRESENT_END,      /**< It was asked. */
    TB_LATENCY_MARKER_COUNT      /**< The number of markers. */
} tb_latency_marker;

/** @brief Bytes of a tb_latency_error's message, its NUL included. */
#define TB_LATENCY_ERROR_CAPACITY 256u

/** @brief Why a reducer cannot run. */
typedef struct tb_latency_error
{
    char message[TB_LATENCY_ERROR_CAPACITY]; /**< In UTF-8, for a player to read; empty for none. */
} tb_latency_error;

/** @brief How long a recent frame took, from its input on. The time a display
 * takes to show it comes on top, and is not known here. */
typedef struct tb_latency_report
{
    uint64_t frame;          /**< The frame's number; 0 for none yet, and the rest is 0. */
    double submit_seconds;   /**< From reading its input to handing its work to the GPU. */
    double gpu_seconds;      /**< The GPU's work on it; 0 where the device has no timestamps. */
    double complete_seconds; /**< From reading its input to the GPU finishing it. */
} tb_latency_report;

/** @brief What shortens the wait from input to its frame. Every field is
 * required. */
typedef struct tb_latency_reducer
{
    const char *name;  /**< What names it: `reflex`; ASCII, without spaces. */
    const char *title; /**< What a player reads: `NVIDIA Reflex`; UTF-8. */
    uint32_t version;  /**< Of this implementation, from 1. */
    /** Whether it could run on a device, found without starting it.
     * @param device Required.
     * @param[out] error Required: receives why not, when it could not.
     * @return Whether it could. */
    bool (*available)(tb_rhi_device *device, tb_latency_error *error);
    /** Start it on a device, in #TB_LATENCY_OFF, with the GPU idle.
     * @param device Required; outlives the state.
     * @param log Where it writes; may be NULL; borrowed until `destroy`.
     * @param[out] state Required: receives what the other functions are given.
     * @param[out] error Required: receives why it did not start.
     * @return Whether it started; where it did not, there is nothing to destroy. */
    bool (*create)(tb_rhi_device *device, struct tb_log *log, void **state,
                   tb_latency_error *error);
    /** Stop it, with the GPU idle and before its device goes.
     * @param state What `create` made. */
    void (*destroy)(void *state);
    /** Take a mode, from the next frame on; called when it changes.
     * @param state What `create` made.
     * @param mode The mode. */
    void (*set_mode)(void *state, tb_latency_mode mode);
    /** Wait until a frame should begin, once for every frame, whatever the
     * mode, before #TB_LATENCY_SIMULATION_START.
     * @param state What `create` made.
     * @param frame The frame's number, more than any before. */
    void (*sleep)(void *state, uint64_t frame);
    /** Hear that a frame came to a place.
     * @param state What `create` made.
     * @param frame The frame's number, as `sleep` was given it.
     * @param marker Which place. A frame that is not drawn after all stops
     * short of the rest. */
    void (*mark)(void *state, uint64_t frame, tb_latency_marker marker);
    /** The last frame it has measured whole.
     * @param state What `create` made.
     * @param[out] report Required: receives it.
     * @return Whether there is one. */
    bool (*report)(void *state, tb_latency_report *report);
} tb_latency_reducer;

/**
 * @brief NVIDIA Reflex: the GPU's driver decides when a frame begins, on a
 * GeForce through Direct3D 12 on Windows. Its libraries are not part of the
 * engine: they are loaded from the directory `streamline` beside the program
 * (tools/fetch_streamline.py), and where they are missing, as on every other
 * platform, it is unavailable and says so.
 * @return The reducer, for tb_renderer_add_latency_reducer(); never NULL, and valid for as long
 * as the program runs.
 * @par Threading Thread-safe.
 */
TB_API const tb_latency_reducer *tb_latency_reflex(void);

#endif
