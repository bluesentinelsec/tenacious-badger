/** @file picture.h
 * @brief The picture: what a lens does to a scene's light on its way to the screen, as
 * the makers of a game want it to look: bloom, the blur of what is out of focus and of what moves,
 * the grading of its colors, a vignette, film grain and the fringes of a lens.
 *
 * @code
 * tb_picture picture = TB_PICTURE_INIT;
 * picture.bloom = 0.05f;
 * picture.temperature = 0.2f; // warmer
 * picture.vignette = 0.3f;
 * tb_renderer_set_picture(renderer, &picture); // from the next frame on, until set again
 * @endcode
 *
 * **Bloom** is the glow about what is bright: a lens spreads a small share of every
 * light over the picture, which is seen where the light is many times brighter than
 * what is around it. Nothing says what is bright enough to glow, and no light is added:
 * what a lamp's surroundings gain, the lamp loses. So a scene that is lit evenly looks
 * the same with it, and an emissive surface glows by how far past white it is.
 *
 * **Depth of field** is what a lens leaves sharp: what is as far away as it is focused, and
 * less and less of what is nearer and farther, whose every point it spreads over a disc. A
 * lens is given as a camera's is, by how wide its opening is and how far away it is focused,
 * and the angle of the view does the rest: a narrower one blurs more. A camera with no
 * perspective has none. What is seen through glass, and particles, are as sharp as the solid
 * surface behind them.
 *
 * **Motion blur** is what a camera sees of something that moves while its shutter is open: it
 * is drawn along its way. The time the shutter is open is given in seconds, so that a game
 * looks the same at any frame rate. The way of each pixel comes from what the renderer knows
 * of the camera, of the transforms and the bones of the meshes, and of particles; a frame
 * after a cut (tb_renderer_camera_cut()) has none.
 *
 * **Grading** changes the light before it is made into what a display shows, so that what
 * is brighter than white keeps its color, and the same grade serves a display in high
 * dynamic range. In order: the balance (tb_picture::temperature, tb_picture::tint),
 * contrast, saturation, and the tints of the dark and of the bright. Every one of them is
 * 0 for no change.
 *
 * **Moods.** tb_picture_mix() goes from one picture to another: into a cold cellar, or
 * into what a wounded player sees.
 *
 * **Whose it is.** A picture is the game's, of a scene or a mood. What a player may
 * turn off, and what a slow device leaves out, is the quality's
 * (tb_renderer_quality::bloom, tb_renderer_quality::depth_of_field_samples,
 * tb_renderer_quality::motion_blur_samples,
 * tb_renderer_quality::chromatic_aberration and tb_renderer_quality::film_grain), which the
 * settings give.
 *
 * It is drawn at the output's size, after anti-aliasing and upscaling, before the
 * canvas and the debug lines, which it leaves alone. Of no effect on a device without
 * bindless resources.
 *
 * @par Layer
 * The primitive layer: it is off until it is set. #TB_PICTURE_FILM_INIT is a picture ready
 * to use, and a place to start from.
 *
 * @par Threading
 * Stage-owned: called on the thread that renders, as the renderer's functions are.
 */
#ifndef TB_PICTURE_H
#define TB_PICTURE_H

#include "badger/api.h"
#include "badger/renderer.h"

/** @brief The widest a lens opens (tb_picture::aperture), in millimeters. */
#define TB_PICTURE_MAX_APERTURE 1000.0f
/** @brief The longest a shutter is open (tb_picture::shutter), in seconds. */
#define TB_PICTURE_MAX_SHUTTER 0.1f

/** @brief How the scene is pictured. Start from #TB_PICTURE_INIT. */
typedef struct tb_picture
{
    /** The share of every light that is spread about it, from 0, for none, to 1. A clean
     * lens is about 0.04; a dream, 0.2. */
    float bloom;
    /** How wide it is spread, from 0, closely about the light, to 1, across the whole
     * picture. */
    float bloom_width;
    /** How wide the lens is open, in millimeters, from 0, for a picture that is sharp at
     * every distance, to #TB_PICTURE_MAX_APERTURE. An eye is about 4, and a camera's lens
     * of 50 mm at f/2.8 is 18. */
    float aperture;
    /** The meters from the camera, along its view, at which the picture is sharp, over 0. */
    float focus;
    /** The seconds that the shutter is open, from 0, for a picture with no motion blur, to
     * #TB_PICTURE_MAX_SHUTTER. A film's is open for 1/48; 1/120 smooths a game and leaves
     * what moves easy to follow. */
    float shutter;
    /** From -1, cold and blue, to 1, warm and orange. */
    float temperature;
    /** From -1, green, to 1, magenta. */
    float tint;
    /** From -1, flat, to 1, harsh, about a middle gray, which stays. */
    float contrast;
    /** From -1, for shades of gray, to 1, twice as colorful. */
    float saturation;
    /** What is added to each of red, green and blue where the picture is dark, as a share
     * of what is there, from -1 to 1: {-0.1, 0, 0.1} makes shadows blue. */
    tb_vec3 shadows;
    /** The same where it is bright. */
    tb_vec3 highlights;
    /** How much darker the picture grows toward its corners, from 0 to 1, where a corner
     * has a quarter of its light. */
    float vignette;
    /** How grainy it is, as film is, from 0 to 1. About 0.2 is seen only when looked for. */
    float film_grain;
    /** How far a lens parts the colors toward the corners, from 0 to 1. */
    float chromatic_aberration;
} tb_picture;

/** @brief The scene as it is lit, with nothing done to it. */
#define TB_PICTURE_INIT {.bloom = 0.0f, .bloom_width = 0.8f, .focus = 10.0f}

/** @brief The scene as a film camera would have it, a little of everything: what a game
 * with no wishes of its own may take as it is. */
#define TB_PICTURE_FILM_INIT                                                                       \
    {.bloom = 0.05f,                                                                               \
     .bloom_width = 0.8f,                                                                          \
     .focus = 10.0f,                                                                               \
     .shutter = 1.0f / 120.0f,                                                                     \
     .contrast = 0.1f,                                                                             \
     .saturation = 0.05f,                                                                          \
     .shadows = {-0.03f, 0.0f, 0.04f},                                                             \
     .highlights = {0.03f, 0.0f, -0.03f},                                                          \
     .vignette = 0.35f,                                                                            \
     .film_grain = 0.15f,                                                                          \
     .chromatic_aberration = 0.1f}

/**
 * @brief Set how the scene is pictured, from the next frame until it is set again.
 * @param renderer Required.
 * @param picture Copied; NULL for #TB_PICTURE_INIT.
 * @par Threading Stage-owned. Call on the presentation thread.
 */
TB_API void tb_renderer_set_picture(tb_renderer *renderer, const tb_picture *picture);

/**
 * @brief The picture as it was set, whatever of it the quality leaves out.
 * @param renderer Required.
 * @param picture Required; receives it.
 * @par Threading Stage-owned. Call on the presentation thread.
 */
TB_API void tb_renderer_picture_of(const tb_renderer *renderer, tb_picture *picture);

/**
 * @brief Say how much time passes in the scene from each frame to the next.
 *
 * Motion blur divides a frame's motion by it, and an automatic exposure adapts for so long.
 * The renderer measures it, which is right for a game shown as it is played. A program that draws frames at a pace of its own, to record a
 * film or to test, says it here instead.
 *
 * @param renderer Required.
 * @param seconds From one frame to the next, until it is said again; 0 to measure it, as a
 * renderer begins.
 * @par Threading Stage-owned. Call on the presentation thread.
 */
TB_API void tb_renderer_set_frame_seconds(tb_renderer *renderer, float seconds);

/**
 * @brief A picture between two, each of its members in a line from one's to the other's.
 * @param from Required.
 * @param to Required.
 * @param share How far to go, from 0, for `from`, to 1, for `to`.
 * @return The picture.
 * @par Threading Thread-safe.
 */
TB_API tb_picture tb_picture_mix(const tb_picture *from, const tb_picture *to, float share);

#endif
