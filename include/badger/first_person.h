/** @file first_person.h
 * @brief A first-person controller: a camera that flies (noclip), steered
 * by the mouse and by what a tick's actions ask of it, as Unreal's
 * spectator pawn is.
 *
 * @code
 * tb_first_person player = tb_first_person_spawn((tb_vec3){0, 1.7f, 4}, 0.0f);
 *
 * // each window event, before the game's own handling
 * tb_first_person_mouse request = TB_FIRST_PERSON_MOUSE_KEEP;
 * const tb_first_person_look_options look = tb_first_person_look_from_settings(engine);
 * if (tb_first_person_event(&player, event, &look, &request)) { ... }
 *
 * // each fixed tick: the intent from the tick's actions, then the move
 * player.intent.move = ...;
 * tb_first_person_tick(&player, time->tick_seconds);
 *
 * // each frame
 * camera.position = tb_first_person_eye(&player, time->alpha);
 * camera.orientation = tb_first_person_orientation(player.yaw, player.pitch);
 * @endcode
 *
 * The view turns as the mouse moves, at once, so that looking never waits
 * for a tick; the controller moves, and a stick turns the view, at the game
 * loop's fixed ticks, as each tick's intent asks, and each frame draws from
 * between the last two, as the loop's `alpha` says. Everything here is
 * arithmetic on the controller's state and the window's events: the game
 * applies what it asks of the window, such as capturing the mouse
 * (tb_window_set_relative_mouse()).
 *
 * Conventions are the engine's: right-handed, Y up, looking down -Z when the
 * yaw and pitch are 0. A positive yaw turns left; a positive pitch looks up.
 *
 * @par Threading
 * Externally synchronized: the controller is plain data, and the game calls
 * everything for one controller on one thread at a time, the one that runs
 * its loop.
 */
#ifndef TB_FIRST_PERSON_H
#define TB_FIRST_PERSON_H

#include "badger/api.h"
#include "badger/engine_settings.h"
#include "badger/math.h"
#include "badger/window.h"

#include <stdbool.h>

/** @brief The most the view looks up or down: 89 degrees, short of
 * straight up, where the yaw would lose its meaning. */
#define TB_FIRST_PERSON_MOST_PITCH 1.5533430f

/** @brief Meters a second the controller flies. */
#define TB_FIRST_PERSON_FLY_SPEED 6.0f

/** @brief How much faster it flies with sprint held. */
#define TB_FIRST_PERSON_SPRINT_FACTOR 2.5f

/** @brief Radians the view turns for a unit of the mouse's motion at a
 * sensitivity of 1. */
#define TB_FIRST_PERSON_LOOK_RADIANS 0.0022f

/** @brief Radians a second the view turns with a stick pushed all the way,
 * at a sensitivity of 1: a half turn in a second. */
#define TB_FIRST_PERSON_STICK_RADIANS_PER_SECOND 3.1415927f

/** @brief What a tick's actions ask of the controller. */
typedef struct tb_first_person_intent
{
    tb_vec2 move;  /**< Right and forward, each from -1 to 1. */
    float rise;    /**< Up 1, down -1, or 0. */
    bool sprint;   /**< Fly faster. */
    tb_vec2 look;  /**< A stick's turn: right and up, from -1 to 1, after its settings. */
    bool interact; /**< Interact was pressed. */
    bool pause;    /**< Pause was pressed. */
} tb_first_person_intent;

/** @brief What the controller asks of the mouse, which the game asks of the
 * window. */
typedef enum tb_first_person_mouse
{
    TB_FIRST_PERSON_MOUSE_KEEP,    /**< Leave it as it is. */
    TB_FIRST_PERSON_MOUSE_CAPTURE, /**< Hide it and hold it, for looking: a click. */
    TB_FIRST_PERSON_MOUSE_RELEASE  /**< Give it back: Escape. */
} tb_first_person_mouse;

/** @brief How the mouse turns the view, from the `controls.mouse` settings. */
typedef struct tb_first_person_look_options
{
    float sensitivity; /**< 1 turns #TB_FIRST_PERSON_LOOK_RADIANS a unit. */
    bool invert_y;     /**< Moving the mouse forward looks down. */
} tb_first_person_look_options;

/** @brief A first-person controller. Start from tb_first_person_spawn(). */
typedef struct tb_first_person
{
    tb_vec3 position;              /**< The eye, after the last tick. */
    tb_vec3 previous_position;     /**< The eye before the last tick. */
    float yaw;                     /**< Radians about +Y, from -pi to pi. */
    float pitch;                   /**< Radians, within #TB_FIRST_PERSON_MOST_PITCH of level. */
    tb_first_person_intent intent; /**< What the next tick does: the last tick's actions. */
    bool captured;                 /**< The mouse is captured, and turns the view. */
} tb_first_person;

/**
 * @brief The mouse's look as the player set it: `controls.mouse.sensitivity`
 * and `controls.mouse.invert_y`, read at each call, so that a change applies
 * at the next event.
 * @param engine Required: the engine's settings.
 * @return The options, by value: the sensitivity, and whether the mouse's Y is inverted.
 */
TB_API tb_first_person_look_options
tb_first_person_look_from_settings(const tb_engine_settings *engine);

/**
 * @brief A controller at `position`, looking level at `yaw`, asking nothing,
 * the mouse not yet captured.
 * @param position Where the eye starts; any point.
 * @param yaw Radians; any value, kept within a turn.
 * @return The controller, by value: its previous position is `position` too, so that a frame
 * before the first tick draws it there.
 */
TB_API tb_first_person tb_first_person_spawn(tb_vec3 position, float yaw);

/** @brief `pitch` held within #TB_FIRST_PERSON_MOST_PITCH of level.
 * @param pitch Radians; any value.
 * @return The pitch, in radians, no less than -#TB_FIRST_PERSON_MOST_PITCH and no more than
 * #TB_FIRST_PERSON_MOST_PITCH. */
TB_API float tb_first_person_clamp_pitch(float pitch);

/** @brief The view's rotation from looking down -Z: the yaw about +Y, then
 * the pitch about the turned +X; a camera's orientation (badger/renderer.h).
 * @param yaw Radians about +Y; positive turns left. Any value.
 * @param pitch Radians; positive looks up. Any value: it is not held within
 * #TB_FIRST_PERSON_MOST_PITCH here.
 * @return The rotation, a unit quaternion, by value. */
TB_API tb_quat tb_first_person_orientation(float yaw, float pitch);

/**
 * @brief The view's axes for a yaw and a pitch, each of unit length: where
 * it looks, its right, and its up. Right stays level whatever the pitch.
 * @param yaw Radians about +Y; positive turns left. Any value.
 * @param pitch Radians; positive looks up. Any value: it is not held within
 * #TB_FIRST_PERSON_MOST_PITCH here.
 * @param forward Required; receives where it looks.
 * @param right Required; receives its right.
 * @param up Required; receives its up.
 */
TB_API void tb_first_person_basis(float yaw, float pitch, tb_vec3 *forward, tb_vec3 *right,
                                  tb_vec3 *up);

/**
 * @brief The vertical field of view, in radians, of `graphics.field_of_view`,
 * which is horizontal degrees on a 16:9 display, the design's aspect. The
 * camera's axis constraint holds at least that view: a wider display sees
 * more at the sides, and a narrower one more above and below.
 * @param horizontal_degrees More than 0 and less than 180.
 * @return The vertical field of view, in radians: more than 0 and less than pi for degrees in
 * range.
 */
TB_API float tb_first_person_vertical_fov(float horizontal_degrees);

/**
 * @brief The way an intent moves the controller, at most of unit length: of
 * unit length for keys, shorter for a stick pushed part of the way, zero
 * when nothing is asked. Forward, back, left and right are level, relative
 * to the yaw alone, so that looking down does not fly into the floor; up
 * and down are along +Y.
 * @param yaw Radians about +Y; positive turns left. Any value.
 * @param intent Required.
 * @return The direction, by value: of length 1 at most, and zero when the intent asks nothing.
 */
TB_API tb_vec3 tb_first_person_move_direction(float yaw, const tb_first_person_intent *intent);

/**
 * @brief Turn the view by the mouse's motion, in the window's relative
 * units: a positive `delta_x` is to the right, a positive `delta_y` toward
 * the player.
 * @param player Required.
 * @param delta_x The mouse's motion to the right, in the window's relative units; any value.
 * Negative is to the left.
 * @param delta_y The mouse's motion toward the player, in the same units; any value. It looks
 * down, or up where the options invert it.
 * @param options Required.
 */
TB_API void tb_first_person_look(tb_first_person *player, double delta_x, double delta_y,
                                 const tb_first_person_look_options *options);

/** @brief Ask nothing more of the controller, as when a menu opens or the
 * window loses the focus. @param player Required. */
TB_API void tb_first_person_let_go(tb_first_person *player);

/**
 * @brief A window event, for the controller: the mouse's motion while it is
 * captured, a click to capture it, and Escape to release it. The keys reach
 * the controller as actions, in its intent.
 * @param player Required.
 * @param event Required.
 * @param options Required: how the mouse turns the view.
 * @param request Required; receives what the game should ask of the mouse.
 * @return True when the controller took the event, so that the game loop
 * does not see it: Escape that releases the mouse does not also quit.
 */
TB_API bool tb_first_person_event(tb_first_person *player, const tb_window_event *event,
                                  const tb_first_person_look_options *options,
                                  tb_first_person_mouse *request);

/**
 * @brief One fixed tick of `seconds`: the controller turns and moves as its
 * intent asks, at #TB_FIRST_PERSON_FLY_SPEED, times
 * #TB_FIRST_PERSON_SPRINT_FACTOR with sprint held.
 * @param player Required.
 * @param seconds The tick's length, in seconds, as the game loop's `tick_seconds` gives it. It is
 * not checked.
 */
TB_API void tb_first_person_tick(tb_first_person *player, double seconds);

/**
 * @brief Where the eye is drawn, `alpha` of the way from the tick before the
 * last to the last, as the game loop gives it.
 * @param player Required.
 * @param alpha From 0 to 1; held within them.
 * @return The eye's position, by value.
 */
TB_API tb_vec3 tb_first_person_eye(const tb_first_person *player, double alpha);

#endif
