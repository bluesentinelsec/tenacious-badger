/** @file camera2d.h
 * @brief A camera in 2D: which part of a world a rectangle of the canvas
 * shows, and the helpers a game moves one with: following a target,
 * staying inside a level, landing on whole pixels, and shaking.
 *
 * @code
 * tb_camera2d camera = {.zoom = 2.0f, .viewport = {0, 0, 320, 180}};
 * tb_camera2d_shake shake = {0};
 *
 * // each tick
 * tb_camera2d_follow(&camera, hero_center, &(tb_camera2d_follow_desc){
 *     .dead_zone = {48, 32}, .half_life = 0.12}, tick_seconds);
 * tb_camera2d_clamp(&camera, level);
 * tb_camera2d_shake_advance(&shake, tick_seconds);
 *
 * // each frame
 * tb_camera2d shown = camera;
 * shown.offset = tb_camera2d_shake_offset(&shake);
 * shown = tb_camera2d_snapped(&shown, design.scale);
 * const tb_canvas_view world = tb_camera2d_view(&shown, &design);
 * tb_canvas_set_view(renderer, &world);
 * // draw in the world's coordinates
 * @endcode
 *
 * **The two layers.** A #tb_camera2d is the primitive: a plain value, with
 * the functions that take a point to the screen and back, make the canvas
 * view that draws through it, and say what it shows. It decides nothing
 * about how it moves. The helpers over it are the productivity layer, each
 * a function a caller opts into by calling it and leaves out by not:
 * tb_camera2d_follow(), tb_camera2d_clamp(), tb_camera2d_snapped() and the
 * #tb_camera2d_shake. Each changes or reads only the camera's public
 * fields, as a caller's own helper would.
 *
 * **Coordinates.** The world's are the caller's, in any unit; y points
 * down, as on the canvas (badger/canvas.h). The screen's are the units of
 * the canvas view the camera is drawn over, its **base view**: the app's
 * design units (tb_canvas_view_viewport()), a game's own resolution
 * (tb_canvas_view_fit()), or pixels.
 *
 * **Time** is the caller's: the helpers that move take the seconds that
 * passed, and give the same result however those seconds are divided, so a
 * camera is the same at any frame rate and under a fixed tick. A shake is
 * a function of its seed and its time alone, so a replay shakes the same.
 *
 * @par Threading
 * Thread-safe: every function is pure, reading its arguments and writing
 * only the value it is given, which is its caller's.
 */
#ifndef TB_CAMERA2D_H
#define TB_CAMERA2D_H

#include "badger/api.h"
#include "badger/canvas.h"
#include "badger/math.h"

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief A 2D camera. A plain value: zero-initialize, then set what
 * differs; copy it, change its fields, keep several.
 */
typedef struct tb_camera2d
{
    /** The point of the world shown at the middle of the viewport, moved
     * by `offset`. */
    tb_vec2 position;
    float zoom; /**< Units of the screen a unit of the world is drawn; more than 0, and 0 is 1. */
    /** Radians the camera is turned, clockwise on the screen: the world is
     * seen turned the other way. */
    float rotation;
    /** The rectangle of the screen it shows the world in, in the base
     * view's units: the whole design for one camera, half of it each for
     * two players. One of no size puts `position` at its corner and clips
     * nothing. */
    tb_canvas_rect viewport;
    /** Where `position` is shown, from the viewport's middle, in the
     * screen's units: a shake's offset, or a look ahead. */
    tb_vec2 offset;
} tb_camera2d;

/* ---------------------------------------------------------------------------
 * The primitive layer.
 * ------------------------------------------------------------------------- */

/**
 * @brief Where a point of the world is on the screen.
 * @param camera Required.
 * @param world The point, in the world's units.
 * @return The point in the base view's units; outside the viewport when
 * the camera does not show it.
 */
TB_API tb_vec2 tb_camera2d_to_screen(const tb_camera2d *camera, tb_vec2 world);

/**
 * @brief The point of the world shown at a point of the screen: what the
 * mouse points at.
 * @param camera Required.
 * @param screen The point, in the base view's units
 * (tb_viewport_from_pixels() or tb_canvas_view_from_pixels() of the mouse).
 * @return The point in the world's units.
 */
TB_API tb_vec2 tb_camera2d_to_world(const tb_camera2d *camera, tb_vec2 screen);

/**
 * @brief The canvas view that draws the world through a camera: one unit
 * is one unit of the world, the camera's position is at the viewport's
 * middle, and what is drawn is clipped to the viewport.
 *
 * A canvas view scales and moves, and does not turn: the view is that of
 * the camera with its rotation left out. A camera that is turned draws its
 * sprites with tb_camera2d_sprite(), in the base view.
 * @param camera Required.
 * @param base Required: the view the camera's viewport is in the units of,
 * as tb_canvas_view_viewport() makes it.
 * @return The view, for tb_canvas_set_view().
 */
TB_API tb_canvas_view tb_camera2d_view(const tb_camera2d *camera, const tb_canvas_view *base);

/**
 * @brief A sprite of the world as a sprite of the screen: placed, scaled
 * and turned as the camera sees it, its rotation included. For a camera
 * that turns, whose sprites are drawn in the base view.
 * @param camera Required.
 * @param sprite Required: a sprite in the world's units. A size of zero is
 * its source's size in texels, or its image's, as the canvas has it.
 * @return The sprite in the base view's units, for tb_canvas_draw_sprite().
 */
TB_API tb_canvas_sprite tb_camera2d_sprite(const tb_camera2d *camera,
                                           const tb_canvas_sprite *sprite);

/**
 * @brief The rectangle of the world a camera shows: what to draw, and what
 * to leave out. For a camera that is turned, the rectangle aligned with
 * the axes that holds what it shows.
 * @param camera Required.
 * @return The rectangle, in the world's units; of no size for a viewport
 * of none.
 */
TB_API tb_canvas_rect tb_camera2d_bounds(const tb_camera2d *camera);

/* ---------------------------------------------------------------------------
 * The productivity layer: what a game does with a camera.
 * ------------------------------------------------------------------------- */

/** @brief How a camera follows a target. Zero-initialize for a camera that
 * is on its target at once. */
typedef struct tb_camera2d_follow_desc
{
    /** The size of a rectangle around the camera's position, in the
     * world's units, within which the target moves without the camera
     * moving: a character turns around without the screen lurching. Zero
     * for none. */
    tb_vec2 dead_zone;
    /** Seconds in which the camera closes half the distance to where it is
     * going: about a tenth of a second is smooth without lagging. 0 moves
     * it there at once. */
    double half_life;
} tb_camera2d_follow_desc;

/**
 * @brief Move a camera toward a target, as a platformer's or a top-down
 * game's camera follows its character. The camera goes to the nearest
 * place that has the target inside its dead zone, closing half the
 * distance every half life, so it moves the same over a second whatever
 * the frame rate.
 * @param camera Required; its position is changed.
 * @param target The point to follow, in the world's units.
 * @param desc How; NULL is a zeroed description.
 * @param seconds The time that passed; 0 or less moves nothing unless the
 * half life is 0.
 */
TB_API void tb_camera2d_follow(tb_camera2d *camera, tb_vec2 target,
                               const tb_camera2d_follow_desc *desc, double seconds);

/**
 * @brief Keep what a camera shows inside a level: its position is moved
 * the least that leaves no part of its viewport outside the bounds. Along
 * an axis where the level is smaller than what the camera shows, the level
 * is centered. The camera's offset and rotation are not counted: a shake
 * may show a sliver past the edge, as games let it.
 * @param camera Required; its position is changed.
 * @param bounds The level, in the world's units.
 */
TB_API void tb_camera2d_clamp(tb_camera2d *camera, tb_canvas_rect bounds);

/**
 * @brief A camera moved onto whole pixels, for pixel art: drawn through
 * it, a world whose sprites are on whole units has every texel on whole
 * pixels, and does not shimmer as the camera glides. Draw with the camera
 * returned and keep moving the one given, whose fractions a smooth follow
 * needs. Set the offset, a shake's say, before snapping: it is counted.
 * @param camera Required.
 * @param pixels_per_unit Pixels a unit of the base view is drawn
 * (#tb_canvas_view::scale); more than 0.
 * @return The camera with its position moved by less than a pixel, so
 * that the world's origin is drawn on a whole pixel of a base view whose
 * own origin is on one.
 */
TB_API tb_camera2d tb_camera2d_snapped(const tb_camera2d *camera, float pixels_per_unit);

/** @brief The times a second a shake changes direction when it says none. */
#define TB_CAMERA2D_SHAKE_FREQUENCY 30.0f

/**
 * @brief A screen shake: an offset that jitters and dies away. A plain
 * value; zero is no shake. Its offset is a function of its seed and of how
 * long it has run, so the same shake advanced by the same time is the same
 * offset, on any run and at any frame rate.
 */
typedef struct tb_camera2d_shake
{
    uint64_t seed;   /**< What its directions are drawn from. */
    float amplitude; /**< The farthest it moves, in the screen's units, as it starts. */
    float frequency; /**< Directions a second; 0 is #TB_CAMERA2D_SHAKE_FREQUENCY. */
    double seconds;  /**< How long it lasts; 0 is no shake. */
    double elapsed;  /**< How long it has run. */
} tb_camera2d_shake;

/**
 * @brief Begin a shake: an explosion, a landing, a hit.
 * @param shake Required; replaced.
 * @param seed What its directions are drawn from: the same seed shakes the
 * same way. A game that must replay takes it from its own seeded source
 * (badger/rng.h), never from a clock.
 * @param amplitude The farthest it moves as it starts, in the screen's
 * units; at least 0.
 * @param seconds How long it takes to die away; 0 or less is no shake.
 */
TB_API void tb_camera2d_shake_start(tb_camera2d_shake *shake, uint64_t seed, float amplitude,
                                    double seconds);

/** @brief Move a shake on. @param shake Required.
 * @param seconds The time that passed; 0 or less is none. */
TB_API void tb_camera2d_shake_advance(tb_camera2d_shake *shake, double seconds);

/**
 * @brief Where a shake puts the camera now: for #tb_camera2d::offset.
 * @param shake Required.
 * @return The offset, in the screen's units, no farther than the shake's
 * amplitude on each axis; zero once it has died away.
 */
TB_API tb_vec2 tb_camera2d_shake_offset(const tb_camera2d_shake *shake);

/** @brief Whether a shake is still moving the camera. @param shake Required.
 * @return false once it has run its time, and for a zeroed one. */
TB_API bool tb_camera2d_shake_active(const tb_camera2d_shake *shake);

#endif
