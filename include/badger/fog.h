/** @file fog.h
 * @brief The fog of a renderer's scene: mist, dust or smoke that thickens with distance
 * and thins with height, lit by the scene's lights, whose beams show in it.
 *
 * @code
 * tb_fog fog = TB_FOG_INIT;
 * fog.density = 0.02f; // a wall 50 meters away keeps a third of its light
 * fog.falloff = 0.2f;  // and it lies on the ground
 * tb_renderer_set_fog(renderer, &fog); // from the next frame on, until set again
 * @endcode
 *
 * **What it does.** It takes light from what is behind it, the farther the more, and sends
 * light of its own way toward the camera: the sky's, the sun's and every lamp's.
 *
 * **Shafts of light.** Where tb_renderer_quality::fog_slices asks for them, the view is
 * cut into cells, and each is lit by the lights whose shadows do not reach it: sun falls
 * in beams through a window, and a lamp has a cone under it. Lights that cast no shadow
 * (tb_light::casts_shadow) shine through walls in fog as they do on surfaces. Without the
 * slices the fog is as thick, and lit evenly by the sky and the sun.
 *
 * **Indoors** the sky's light does not reach, and nothing tells the fog so: set
 * tb_fog::sky_light to 0, or low, and give it a tb_fog::glow of its own if it is to be
 * seen where no lamp is.
 *
 * It lies before solid surfaces, the sky, custom draws, and what is seen through; the
 * canvas and the debug lines are drawn over it. Of no effect on a device without bindless
 * resources.
 *
 * @par Layer
 * The primitive layer: there is none until it is set. #TB_FOG_MIST_INIT is a fog ready to
 * use.
 *
 * @par Threading
 * Stage-owned: called on the thread that renders, as the renderer's functions are.
 */
#ifndef TB_FOG_H
#define TB_FOG_H

#include "badger/api.h"
#include "badger/renderer.h"

/** @brief The fog of a scene. Start from #TB_FOG_INIT. */
typedef struct tb_fog
{
    /** How thick it is at `height`: light is less by a factor of e each 1 / `density`
     * meters. 0, for none, or more. */
    float density;
    /** The height, in meters up the world's Y, at which it is `density` thick. */
    float height;
    /** How fast it thins above `height`, and thickens below: by a factor of e each
     * 1 / `falloff` meters. 0, for the same at every height, or more. */
    float falloff;
    /** Meters from the camera at which it begins. 0 or more. */
    float start;
    /** Of the light that falls on it, how much of each color it sends on: white for mist,
     * brown for dust. From 0 to 1. */
    tb_vec3 color;
    /** Light of its own, whatever falls on it. */
    tb_vec3 glow;
    /** How much of the sky's light reaches it, from 0, indoors, to 1. */
    float sky_light;
    /** Which way it sends light on: from -0.9, back where it came from, over 0, every way
     * alike, to 0.9, onward, so that it is bright about a light that is looked at. */
    float forward;
    /** How much of it is before the sky, from 0, which leaves the sky clear, to 1. */
    float over_sky;
    /** Meters from the camera to which beams and lamps show in it; the sun lights evenly
     * what is beyond. More than 0. The shorter, the finer the beams. */
    float reach;
} tb_fog;

/** @brief No fog; and, with a `density`, an even white one under the open sky. */
#define TB_FOG_INIT                                                                                \
    {.density = 0.0f,                                                                              \
     .color = {1.0f, 1.0f, 1.0f},                                                                  \
     .sky_light = 1.0f,                                                                            \
     .forward = 0.4f,                                                                              \
     .over_sky = 1.0f,                                                                             \
     .reach = 60.0f}

/** @brief A mist that lies on the ground of an open scene: what a game with no wishes of
 * its own may take as it is. */
#define TB_FOG_MIST_INIT                                                                           \
    {.density = 0.02f,                                                                             \
     .falloff = 0.15f,                                                                             \
     .color = {0.95f, 0.97f, 1.0f},                                                                \
     .sky_light = 1.0f,                                                                            \
     .forward = 0.6f,                                                                              \
     .over_sky = 0.7f,                                                                             \
     .reach = 40.0f}

/**
 * @brief Set the scene's fog, from the next frame until it is set again.
 * @param renderer Required.
 * @param fog Copied; NULL for #TB_FOG_INIT, which is none.
 * @par Threading Stage-owned. Call on the presentation thread.
 */
TB_API void tb_renderer_set_fog(tb_renderer *renderer, const tb_fog *fog);

/**
 * @brief The fog as it was set.
 * @param renderer Required.
 * @param fog Required; receives it.
 * @par Threading Stage-owned. Call on the presentation thread.
 */
TB_API void tb_renderer_fog_of(const tb_renderer *renderer, tb_fog *fog);

/**
 * @brief A fog between two, each of its members in a line from one's to the other's: for
 * weather that comes, or a door that opens on a cellar.
 * @param from Required.
 * @param to Required.
 * @param share How far to go, from 0, for `from`, to 1, for `to`.
 * @return The fog.
 * @par Threading Thread-safe.
 */
TB_API tb_fog tb_fog_mix(const tb_fog *from, const tb_fog *to, float share);

#endif
