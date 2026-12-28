/** @file picture.h
 * @brief The picture: what a lens does to a scene's light on its way to the screen, as
 * the makers of a game want it to look. Today that is bloom.
 *
 * @code
 * tb_picture picture = TB_PICTURE_INIT;
 * picture.bloom = 0.05f;
 * tb_renderer_set_picture(renderer, &picture); // from the next frame on, until set again
 * @endcode
 *
 * **Bloom** is the glow about what is bright: a lens spreads a small share of every
 * light over the picture, which is seen where the light is many times brighter than
 * what is around it. Nothing says what is bright enough to glow, and no light is added:
 * what a lamp's surroundings gain, the lamp loses. So a scene that is lit evenly looks
 * the same with it, and an emissive surface glows by how far past white it is.
 *
 * **Whose it is.** A picture is the game's, of a scene or a mood. What a player may
 * turn off, and what a slow device leaves out, is the quality's
 * (tb_renderer_quality::bloom), which the settings give.
 *
 * It is drawn at the output's size, after anti-aliasing and upscaling, before the
 * canvas and the debug lines, which it leaves alone. Of no effect on a device without
 * bindless resources.
 *
 * @par Layer
 * The primitive layer: it is off until it is set.
 *
 * @par Threading
 * Stage-owned: called on the thread that renders, as the renderer's functions are.
 */
#ifndef TB_PICTURE_H
#define TB_PICTURE_H

#include "badger/api.h"
#include "badger/renderer.h"

/** @brief How the scene is pictured. Start from #TB_PICTURE_INIT. */
typedef struct tb_picture
{
    /** The share of every light that is spread about it, from 0, for none, to 1. A clean
     * lens is about 0.04; a dream, 0.2. */
    float bloom;
    /** How wide it is spread, from 0, closely about the light, to 1, across the whole
     * picture. */
    float bloom_width;
} tb_picture;

/** @brief The scene as it is lit, with nothing done to it. */
#define TB_PICTURE_INIT {.bloom = 0.0f, .bloom_width = 0.8f}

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

#endif
