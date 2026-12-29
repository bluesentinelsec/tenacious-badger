/** @file sky.h
 * @brief The sky behind a renderer's scene: a procedural sky of a gradient
 * and a sun, computed in a shader with no texture, or a cube map a caller
 * fills.
 *
 * @code
 * tb_sky sky = TB_SKY_PROCEDURAL_INIT;
 * sky.sun_direction = (tb_vec3){0.4f, 0.5f, -1.0f};
 * tb_renderer_set_sky(renderer, &sky); // from the next frame on, until changed
 * @endcode
 *
 * **Where it is drawn.** The sky is drawn after the meshes are lit and
 * after the custom draws, before the debug lines, on the pixels nothing
 * covered: a triangle over the whole view at the far plane (depth 0, as
 * depth is reversed), tested against the depth the scene wrote and writing
 * none. Pixels the scene covered fail the test before they are shaded, so
 * the sky costs what it shows, and the frame's clear color is behind
 * nothing. Without a sky the clear color shows, as before.
 *
 * **Directions** are the world's (Y up). A cube map's texel for a direction
 * is Direct3D's: the face of the direction's largest component, +X, -X, +Y,
 * -Y, +Z, -Z, each face laid out as Direct3D lays it (tb_texture_create_cube()).
 *
 * **From a file.** tb_sky_load() makes a cube map of a photographed
 * panorama, and a light of its sun.
 *
 * **Colors** are linear RGB, light that the output transform maps as the
 * scene's.
 *
 * **Lighting.** The sky lights the scene too: its colors, or its cube
 * map's lower levels, are the ambient light of every surface, and what
 * smooth surfaces reflect (badger/light.h).
 *
 * A device without bindless resources draws no sky: the clear color shows.
 *
 * @par Layer
 * tb_renderer_set_sky() is the primitive: it draws the sky it is given. tb_sky_load() is the
 * productivity layer over it: it reads an image of light from a file, makes its cube map, and
 * finds the sun in it.
 *
 * @par Threading
 * Stage-owned: called on the thread that renders, as the renderer's
 * functions are.
 */
#ifndef TB_SKY_H
#define TB_SKY_H

#include "badger/api.h"
#include "badger/bitmap.h"
#include "badger/light.h"
#include "badger/material.h"
#include "badger/math.h"
#include "badger/renderer.h"

/** @brief What a sky is made of. */
typedef enum tb_sky_kind
{
    TB_SKY_NONE,       /**< No sky: the frame's clear color. */
    TB_SKY_PROCEDURAL, /**< A gradient from the horizon to the zenith, a ground, and a sun. */
    TB_SKY_CUBE        /**< A cube map. */
} tb_sky_kind;

/** @brief A sky. Start from #TB_SKY_PROCEDURAL_INIT, or zero for none. */
typedef struct tb_sky
{
    tb_sky_kind kind; /**< Which of the fields below it uses. */
    /** Procedural: the color straight up. */
    tb_vec3 zenith;
    /** Procedural: the color at the horizon, from above and below. */
    tb_vec3 horizon;
    /** Procedural: the color below the horizon, which it reaches a little
     * below it. */
    tb_vec3 ground;
    /** Procedural: the way toward the sun, from anywhere in the world; need
     * not be of unit length. Zero for no sun. */
    tb_vec3 sun_direction;
    tb_vec3 sun_color; /**< Procedural: the color of the sun's disc. */
    /** Procedural: the sun's angular radius, in radians: 0.0047 is the real
     * sun's; a game's is usually larger. 0 for no sun. */
    float sun_radius;
    /** Cube: a texture of tb_texture_create_cube(), alive while it is the
     * sky. */
    const tb_texture *cube;
} tb_sky;

/** @brief A clear day: blue overhead, pale at the horizon, a dusty
 * ground, and a sun high to the south-west. */
#define TB_SKY_PROCEDURAL_INIT                                                                     \
    {.kind = TB_SKY_PROCEDURAL,                                                                    \
     .zenith = {0.10f, 0.25f, 0.60f},                                                              \
     .horizon = {0.60f, 0.70f, 0.80f},                                                             \
     .ground = {0.25f, 0.22f, 0.20f},                                                              \
     .sun_direction = {0.4f, 0.6f, 0.7f},                                                          \
     .sun_color = {1.0f, 0.95f, 0.85f},                                                            \
     .sun_radius = 0.03f}

/**
 * @brief Set the sky drawn behind every frame from the next on, until it is
 * set again. The sky is kept, not the description: a cube map is borrowed
 * until another sky replaces it. A cube map is filtered on the GPU for the
 * surfaces it lights, once, when it becomes the sky. One of
 * tb_texture_from_rhi() is filtered each time it is set, so that a caller who
 * draws another sky into it sets it again.
 * @param renderer Required.
 * @param sky The sky, copied; NULL, or of #TB_SKY_NONE, for none.
 */
TB_API void tb_renderer_set_sky(tb_renderer *renderer, const tb_sky *sky);

/** @brief How tb_sky_load() loads. Zero-initialize for the defaults. */
typedef struct tb_sky_load_options
{
    tb_bitmap_decode_options decode; /**< How the file is decoded, and its limits. */
    /** Texels a side of a face of the cube map; 0 for a quarter of the
     * panorama's width, at most 1024. */
    uint32_t side;
    float brightness; /**< What the light is multiplied by; 0 for 1. */
    /** Leave the sun in the picture and give no light for it: for a renderer
     * that finds the sun by tracing rays to the sky. */
    bool keep_sun;
    /** Radians to turn the sky about up, counterclockwise from above, so that
     * its sun shines where the scene wants it; to the nearest pixel. */
    float turn;
} tb_sky_load_options;

/** @brief A sky made from a panorama. Made by tb_sky_load(); its texture is
 * released by tb_sky_unload(). */
typedef struct tb_sky_image
{
    tb_sky sky;       /**< For tb_renderer_set_sky(). */
    bool has_sun;     /**< Whether the panorama had a sun, taken out of it. */
    tb_light sun;     /**< The sun as a directional light, for tb_renderer_add_light(). */
    tb_texture *cube; /**< The sky's cube map, which this owns. */
} tb_sky_image;

/**
 * @brief Load a panorama of light, a Radiance HDR file, as a sky and its sun:
 * the productivity layer over badger/hdr.h and tb_texture_create_cube(). The
 * scene is lit by the sky once it is set, and by the sun once it is added.
 *
 * @code
 * tb_sky_image noon = {0};
 * if (tb_sky_load(renderer, vfs, "skies/noon.hdr", NULL, &noon, &error) == TB_BITMAP_OK)
 * {
 *     tb_renderer_set_sky(renderer, &noon.sky);
 *     if (noon.has_sun)
 *     {
 *         sun = tb_renderer_add_light(renderer, &noon.sun);
 *     }
 * }
 * @endcode
 * @param renderer Required.
 * @param vfs The VFS `path` names a file of; NULL for the file system.
 * @param path Required; UTF-8.
 * @param options How to load, or NULL for the defaults.
 * @param[out] image Required; the sky on OK, the caller's to release with
 * tb_sky_unload(); zero on failure.
 * @param[out] error Why it failed; NULL when nobody asks.
 * @return As tb_hdr_load(). Running out of GPU memory is fatal, as it is for a texture.
 */
TB_API tb_bitmap_result tb_sky_load(tb_renderer *renderer, struct tb_vfs *vfs, const char *path,
                                    const tb_sky_load_options *options, tb_sky_image *image,
                                    tb_bitmap_error *error);

/** @brief Release a sky's cube map, once another sky is set.
 * @param renderer Required; the renderer it was loaded with.
 * @param image Required; a sky of tb_sky_load(), or zero to do nothing; zero after. */
TB_API void tb_sky_unload(tb_renderer *renderer, tb_sky_image *image);

#endif
