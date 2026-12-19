/** @file fade.h
 * @brief A frame's fade: a color over a frame or a viewport that comes and
 * goes over a time, and the transition made of two of them, out and in,
 * with the scene swapped between while nothing is seen.
 *
 * @code
 * static tb_fade_transition transition = TB_FADE_TRANSITION_INIT;
 *
 * // when the player chooses another level
 * tb_fade_transition_start(&transition, &(tb_fade_transition_desc){
 *     .out_seconds = TB_FADE_DEFAULT_SECONDS,
 *     .in_seconds = TB_FADE_DEFAULT_SECONDS,
 *     .swap = load_next_level,
 *     .user = game});
 *
 * // each frame
 * tb_fade_transition_advance(&transition, frame_seconds);
 * draw_the_level(game);
 * tb_canvas_set_layer(renderer, 1000);
 * tb_fade_draw(&transition.fade, renderer, NULL);
 * @endcode
 *
 * **The two layers.** A #tb_fade is the primitive: a plain value that is
 * told where to go and over how long, is moved on by the seconds its caller
 * gives, and says how far it covers; it decides nothing, and
 * tb_fade_draw() is one way to draw it. A #tb_fade_transition is the
 * productivity layer, built only from a fade: it fades out, calls back to
 * swap what is shown once the frame is covered, and fades in, as a change
 * of scene is expected to.
 *
 * A fade's time is the caller's: real seconds for a transition that plays
 * while a game is paused, or a fixed tick's for one that a replay must
 * repeat. Nothing here reads a clock, and nothing allocates.
 *
 * @par Threading
 * Externally synchronized: a fade and a transition are values of their
 * caller's. tb_fade_ease_at() and tb_fade_ease_name() are thread-safe.
 * tb_fade_draw() is stage-owned: called on the thread that renders, inside
 * a frame, as the canvas's functions are.
 */
#ifndef TB_FADE_H
#define TB_FADE_H

#include "badger/api.h"
#include "badger/canvas.h"
#include "badger/math.h"
#include "badger/renderer.h"
#include "badger/viewport.h"

#include <stdbool.h>

/** @brief How a fade's time becomes how far it covers. */
typedef enum tb_fade_ease
{
    TB_FADE_EASE_SMOOTH, /**< Slow at both ends: smoothstep. Zero. */
    TB_FADE_EASE_LINEAR, /**< Evenly. */
    TB_FADE_EASE_CUBIC,  /**< Slower at both ends: ease in and out, cubic. */
    TB_FADE_EASE_COUNT   /**< The number of eases; not an ease. */
} tb_fade_ease;

/**
 * @brief A curve of a caller's own, in place of a #tb_fade_ease.
 * @param user As the fade has it.
 * @param share The share of the fade's time that has passed, from 0 to 1.
 * @return The share of the way it has gone; 0 at 0 and 1 at 1, for a fade
 * that starts and ends where it was told.
 */
typedef double tb_fade_curve(void *user, double share);

/**
 * @brief A fade: how far a color covers what is under it, on its way from
 * one cover to another. A plain value: copy it, keep it in a structure,
 * make as many as there are things to fade. Start from #TB_FADE_CLEAR or
 * #TB_FADE_COVERED, then set what differs.
 */
typedef struct tb_fade
{
    tb_vec4 color;        /**< The color at full cover; its alpha is the most it covers. */
    double from;          /**< Cover at its start, 0 for none to 1 for all. */
    double to;            /**< Cover at its end. */
    double seconds;       /**< How long it takes; 0 is at once. */
    double elapsed;       /**< How far it is, in seconds. */
    tb_fade_ease ease;    /**< How its time becomes its cover. */
    tb_fade_curve *curve; /**< Asked in place of `ease` when it is not NULL. */
    void *curve_user;     /**< Given to `curve`. */
} tb_fade;

/** @brief A black fade that covers nothing, and stays so. */
#define TB_FADE_CLEAR {.color = {0.0f, 0.0f, 0.0f, 1.0f}}
/** @brief A black fade that covers everything, and stays so. */
#define TB_FADE_COVERED {.color = {0.0f, 0.0f, 0.0f, 1.0f}, .from = 1.0, .to = 1.0}

/**
 * @brief Fade from how far it covers now to another cover, over a time: a
 * fade begun while another is under way starts where that one is, and
 * never jumps.
 * @param fade Required.
 * @param to The cover to reach, from 0 to 1.
 * @param seconds How long it takes; 0 or less is at once.
 * @param ease How its time becomes its cover; `fade->curve`, when set, is
 * asked in its place.
 */
TB_API void tb_fade_start(tb_fade *fade, double to, double seconds, tb_fade_ease ease);

/**
 * @brief Move a fade on.
 * @param fade Required.
 * @param seconds The time that passed: a frame's or a tick's; 0 or less is
 * none.
 */
TB_API void tb_fade_advance(tb_fade *fade, double seconds);

/** @brief How far a fade covers now. @param fade Required.
 * @return From 0, nothing, to 1, everything. */
TB_API double tb_fade_cover(const tb_fade *fade);

/** @brief Whether a fade has reached where it goes. @param fade Required.
 * @return true once its time has passed, and for one of no length. */
TB_API bool tb_fade_done(const tb_fade *fade);

/**
 * @brief Whether a fade has covered everything: the moment to swap what is
 * under it, which nobody sees.
 * @param fade Required.
 * @return true when it is done and covers all.
 */
TB_API bool tb_fade_covered(const tb_fade *fade);

/**
 * @brief The color a fade is drawn with now: its color, with an alpha of
 * its cover's share. For a caller that draws the fade itself, with
 * anything.
 * @param fade Required.
 * @return The color, with straight alpha; an alpha of 0 when it covers
 * nothing.
 */
TB_API tb_vec4 tb_fade_color(const tb_fade *fade);

/**
 * @brief Draw a fade through the canvas: a rectangle of its color over the
 * whole frame, bars included, or over a viewport. A fade that covers
 * nothing draws nothing.
 *
 * It draws on the canvas's current layer, so set a layer above what it
 * fades first, and it leaves the canvas's view its own: the frame's pixels,
 * or the viewport's units. Set the view again before drawing anything
 * else.
 * @param fade Required.
 * @param renderer Required; inside a frame.
 * @param viewport The viewport to cover (tb_renderer_viewport()), or NULL
 * for the whole frame.
 * @par Threading Stage-owned: on the thread that renders.
 */
TB_API void tb_fade_draw(const tb_fade *fade, tb_renderer *renderer, const tb_viewport *viewport);

/**
 * @brief An ease applied to a share of time.
 * @param ease The ease; a value that is none is linear.
 * @param share The share of the time that has passed; clamped to 0 and 1.
 * @return The share of the way gone, from 0 to 1.
 * @par Threading Thread-safe.
 */
TB_API double tb_fade_ease_at(tb_fade_ease ease, double share);

/** @brief An ease's name, as a setting writes it: "smooth", "linear",
 * "cubic". @param ease Any.
 * @return Static; "" for a value that is none. Never NULL.
 * @par Threading Thread-safe. */
TB_API const char *tb_fade_ease_name(tb_fade_ease ease);

/* ---------------------------------------------------------------------------
 * A transition: the productivity layer.
 * ------------------------------------------------------------------------- */

/** @brief The seconds a transition's fade takes each way, when a game has
 * no opinion: a quarter of a second, long enough to be seen and short
 * enough not to be waited for. */
#define TB_FADE_DEFAULT_SECONDS 0.25

/** @brief Called once by a transition while the frame is covered: swap the
 * scene, load the level, move the camera. @param user As the transition
 * was given. */
typedef void tb_fade_swap(void *user);

/** @brief Where a transition is. */
typedef enum tb_fade_transition_phase
{
    TB_FADE_TRANSITION_IDLE, /**< Not under way: nothing is covered. Zero. */
    TB_FADE_TRANSITION_OUT,  /**< Fading out, toward the swap. */
    TB_FADE_TRANSITION_IN    /**< Swapped, and fading in. */
} tb_fade_transition_phase;

/** @brief A transition to start. Zero-initialize, then set what differs. */
typedef struct tb_fade_transition_desc
{
    /** Seconds to fade out; 0 covers at once. #TB_FADE_DEFAULT_SECONDS is
     * a good length. */
    double out_seconds;
    double in_seconds; /**< Seconds to fade in; 0 uncovers at once. */
    tb_fade_ease ease; /**< How each fade moves; zero is smooth. */
    /** The color it fades to; one with no alpha, as zero is, is black. */
    tb_vec4 color;
    tb_fade_swap *swap; /**< Called once, when the frame is covered; NULL for none. */
    void *user;         /**< Given to `swap`. */
} tb_fade_transition_desc;

/**
 * @brief A transition: a fade out, a swap, and a fade in. A plain value
 * that holds its fade, which its caller draws (tb_fade_draw() of `fade`).
 * Start from #TB_FADE_TRANSITION_INIT.
 */
typedef struct tb_fade_transition
{
    tb_fade fade;                   /**< What to draw. */
    tb_fade_transition_phase phase; /**< Where it is. */
    double in_seconds;              /**< Seconds its fade in takes. */
    tb_fade_swap *swap;             /**< Called when covered. */
    void *user;                     /**< Given to `swap`. */
    /** The swap was just made: the time it took is not the fade's. */
    bool swapped;
} tb_fade_transition;

/** @brief A transition that is not under way. */
#define TB_FADE_TRANSITION_INIT {.fade = TB_FADE_CLEAR}

/**
 * @brief Begin a transition: fade out from how far the frame is covered
 * now. One begun while another is under way takes its place, and the swap
 * of the one it replaces is not called if it had not been.
 * @param transition Required.
 * @param desc Required.
 */
TB_API void tb_fade_transition_start(tb_fade_transition *transition,
                                     const tb_fade_transition_desc *desc);

/**
 * @brief Move a transition on: fade out, then call the swap once, on the
 * call that finds the frame covered, then fade in.
 *
 * The frame drawn after the swap is still covered whole, so what was
 * swapped in is first seen through the fade in. The seconds given to the
 * call after the swap are not counted: a swap that loads a level makes one
 * long frame, and it must not eat the fade in.
 * @param transition Required.
 * @param seconds The time that passed; 0 or less is none.
 * @return Whether it is still under way: false once it has faded in, and
 * for one that was never started.
 */
TB_API bool tb_fade_transition_advance(tb_fade_transition *transition, double seconds);

/** @brief Whether a transition is under way. @param transition Required.
 * @return true from its start until it has faded in. */
TB_API bool tb_fade_transition_active(const tb_fade_transition *transition);

#endif
