/** @file spatial_audio.h
 * @brief What distance, direction and movement make of a sound: how loud each side hears it, and
 * how its pitch shifts.
 *
 * This is the primitive layer of sound in a place. It is arithmetic alone: it plays nothing, and
 * what it gives is a #tb_mixer_place for any voice of any mixer. Its productivity layer is
 * tb_audio_play_at() of badger/audio.h, which keeps the sounds of a facade where their sources
 * are.
 *
 * @code
 * tb_spatial_source source = TB_SPATIAL_SOURCE_INIT;
 * source.position = torch;
 * const tb_mixer_place place = tb_spatial_place(&listener, &source, format.channels);
 * tb_mixer_set_place(mixer, voice, &place);
 * @endcode
 *
 * Coordinates are the engine's: right-handed, in meters. A 2D game has its listener look down -Z
 * at its world, as #TB_SPATIAL_LISTENER_INIT does.
 *
 * @par Threading Thread-safe: everything here is a value.
 */
#ifndef TB_SPATIAL_AUDIO_H
#define TB_SPATIAL_AUDIO_H

#include "badger/api.h"
#include "badger/math.h"
#include "badger/mixer.h"

#include <stdbool.h>
#include <stdint.h>

/** @brief Meters a second that sound goes at, in air. */
#define TB_SPATIAL_SPEED_OF_SOUND 343.0f

/** @brief Who hears: a camera, or a player's head. */
typedef struct tb_spatial_listener
{
    tb_vec3 position; /**< Where. */
    tb_vec3 forward;  /**< Which way it looks; any length but 0. */
    tb_vec3 up;       /**< Which way is up, not along `forward`; any length but 0. */
    tb_vec3 velocity; /**< Meters a second, which bends pitches; 0 for none. */
} tb_spatial_listener;

/** @brief At the origin, looking down -Z with Y up, at rest. */
#define TB_SPATIAL_LISTENER_INIT                                                                   \
    {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f}}

/** @brief How a sound fades between its near and its far distance. */
typedef enum tb_spatial_curve
{
    /** As in the open: half as loud at twice the distance, brought to silence at the far one. */
    TB_SPATIAL_INVERSE,
    TB_SPATIAL_LINEAR, /**< By as much for every meter. */
    TB_SPATIAL_SQUARE, /**< Linear, squared: fast at first and then slowly. */
    TB_SPATIAL_NONE    /**< Not at all, and silent past the far distance. */
} tb_spatial_curve;

/** @brief A curve of a program's own. @param context As the source has it.
 * @param distance Meters, 0 or more. @return How loud, which is brought to 0 to 1. */
typedef float tb_spatial_attenuation_function(void *context, float distance);

/** @brief What makes a sound, and how it carries. Initialize with #TB_SPATIAL_SOURCE_INIT. */
typedef struct tb_spatial_source
{
    tb_vec3 position;       /**< Where. */
    tb_vec3 velocity;       /**< Meters a second; 0 for none. */
    float near_distance;    /**< Meters within which it is as loud as it gets, above 0. */
    float far_distance;     /**< Meters from which it is not heard, above `near_distance`. */
    tb_spatial_curve curve; /**< What lies between. */
    /** In place of `curve` and both distances, but that `near_distance` still says from where on a
     * sound has a side; NULL for none. */
    tb_spatial_attenuation_function *attenuation;
    void *context;   /**< Given to it. */
    float doppler;   /**< How much movement bends the pitch: 1 as in air, 0 not at all. */
    float sidedness; /**< How far to a side it is heard: 1 in full, 0 in the middle always. */
} tb_spatial_source;

/** @brief At the origin and at rest: full within a meter, gone at fifty, as in the open. */
#define TB_SPATIAL_SOURCE_INIT                                                                     \
    {{0.0f, 0.0f, 0.0f},                                                                           \
     {0.0f, 0.0f, 0.0f},                                                                           \
     1.0f,                                                                                         \
     50.0f,                                                                                        \
     TB_SPATIAL_INVERSE,                                                                           \
     NULL,                                                                                         \
     NULL,                                                                                         \
     1.0f,                                                                                         \
     1.0f}

/** @brief Whether a source is one that can be placed: its numbers finite and in their ranges.
 * @param source Required. @return Whether it is. */
TB_API bool tb_spatial_source_valid(const tb_spatial_source *source);

/** @brief Whether a listener is one that can hear. @param listener Required.
 * @return Whether its numbers are finite, and its `forward` and `up` two directions. */
TB_API bool tb_spatial_listener_valid(const tb_spatial_listener *listener);

/** @brief How loud a source is at a distance. @param source Required, and valid.
 * @param distance Meters, 0 or more. @return 0 to 1. */
TB_API float tb_spatial_attenuation(const tb_spatial_source *source, float distance);

/** @brief Where a source is heard. The power of the two sides together is the same in every
 * direction, so that a sound that goes round is as loud all the way: 0.707 on each side for one in
 * front. Within `near_distance` it comes to the middle, and does not jump as it is passed.
 * @param listener Required, and valid. @param source Required, and valid.
 * @param channels The mixer's: with 1 there are no sides.
 * @return The place, for tb_mixer_set_place() or tb_mixer_play_desc::place. */
TB_API tb_mixer_place tb_spatial_place(const tb_spatial_listener *listener,
                                       const tb_spatial_source *source, uint32_t channels);

#endif
