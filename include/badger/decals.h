/** @file decals.h
 * @brief Decals: materials projected on what a scene is made of. Bullet holes, blood,
 * footprints, scorched ground, puddles, signs and cracks, with no change to the meshes
 * they are on.
 *
 * @code
 * // One that a level has, drawn each frame:
 * tb_decal sign = TB_DECAL_INIT;
 * sign.material = painted;
 * sign.transform = tb_decal_on(hit, normal, 0.0f, (tb_vec3){2, 1, 0.2f});
 * tb_renderer_draw_decal(renderer, &sign);
 *
 * // Marks that a game makes, of which the oldest go:
 * tb_decals *holes = tb_decals_create(256, NULL);
 * tb_decals_add(holes, &hole, 30.0f);
 * tb_decals_update(holes, seconds); // each tick
 * tb_decals_draw(holes, renderer);  // each frame
 * @endcode
 *
 * **What one is.** A box, whose material is seen on every surface in it, as if a projector
 * at its +Z face shone it toward -Z. It takes the place of the surface's color, roughness
 * and metal, and bends its normal, as much as its alpha says, before the scene is lit: so
 * it is lit, shadowed and reflected in as the surface is, in every lighting mode. What
 * light it gives of its own is added.
 *
 * **What it is on.** Everything solid drawn by its frame, but for materials whose
 * tb_material_desc::no_decals is set, as those of what moves through a scene should be: a
 * character that walks over a stain does not wear it. What is seen through has none, and
 * rays that meet a surface do not find those on it.
 *
 * @par Layer
 * tb_renderer_draw_decal() is the primitive: it draws the decal it is given, for a frame. A
 * #tb_decals is the productivity layer over it: marks that are kept, fade and make room.
 *
 * @par Threading
 * Drawing is stage-owned: called on the thread that renders. A #tb_decals is externally
 * synchronized.
 */
#ifndef TB_DECALS_H
#define TB_DECALS_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/material.h"
#include "badger/math.h"
#include "badger/renderer.h"

#include <stddef.h>

/** @brief A decal. Start from #TB_DECAL_INIT. */
typedef struct tb_decal
{
    /** From the box, a cube of 1 about 0, to the world. The material's picture is across X,
     * with its top toward +Y, and falls toward -Z. tb_decal_on() makes one. */
    tb_mat4 transform;
    /** Required; borrowed until the frame ends. Its base color, normal, metallic and
     * roughness, emissive light, offsets and alpha cutoff are used. Where its alpha is 0
     * there is nothing of it. */
    const tb_material *material;
    float opacity; /**< Multiplies its alpha; from 0 to 1. */
    /** Radians between the way to the projector and the way a surface faces, past which
     * there is none of it, and it fades before: what keeps it from smearing down the sides
     * of a step. More than 0, and pi for every surface in the box. */
    float angle;
} tb_decal;

/** @brief A decal of no material yet, whole, on surfaces that face it within 70 degrees. */
#define TB_DECAL_INIT                                                                              \
    {.transform = {.columns = {{1.0f, 0.0f, 0.0f, 0.0f},                                           \
                               {0.0f, 1.0f, 0.0f, 0.0f},                                           \
                               {0.0f, 0.0f, 1.0f, 0.0f},                                           \
                               {0.0f, 0.0f, 0.0f, 1.0f}}},                                         \
     .opacity = 1.0f,                                                                              \
     .angle = 1.22f}

/**
 * @brief Where a decal is that lies on a surface: tb_decal::transform.
 * @param position On the surface: a ray's hit.
 * @param normal The way the surface faces; a length of 1.
 * @param turn Radians to turn it about the normal, counterclockwise as it is seen. At 0 its
 * top is toward the world's +Y, or toward -Z on a floor or a ceiling.
 * @param size Meters across, up, and through the surface, half of it to each side: enough
 * to hold the surface's bumps, and less than reaches what is behind a wall.
 * @return The transform, by value.
 * @par Threading Thread-safe.
 */
TB_API tb_mat4 tb_decal_on(tb_vec3 position, tb_vec3 normal, float turn, tb_vec3 size);

/**
 * @brief Draw a decal this frame, over those drawn before it. One too small to see, as
 * tb_renderer_quality::decal_pixels says, is not drawn, and a device without bindless
 * resources draws none.
 * @param renderer Required; inside a frame.
 * @param decal Required; copied.
 * @par Threading Stage-owned. Call on the presentation thread.
 */
TB_API void tb_renderer_draw_decal(tb_renderer *renderer, const tb_decal *decal);

/** @brief Marks on a scene, the oldest of which make room for new ones. Opaque; made by
 * tb_decals_create(). */
typedef struct tb_decals tb_decals;

/**
 * @brief Make room for marks.
 * @param most The most there are at once; at least 1. One more takes the oldest's place.
 * @param allocator Where they live, or NULL for the heap.
 * @return The marks, the caller's to destroy with tb_decals_destroy(); never NULL. Running
 * out of memory ends the process.
 * @par Threading Thread-safe.
 */
TB_API tb_decals *tb_decals_create(size_t most, const tb_allocator *allocator);

/**
 * @brief Destroy the marks.
 * @param decals The marks, or NULL for nothing.
 * @par Threading Externally synchronized.
 */
TB_API void tb_decals_destroy(tb_decals *decals);

/**
 * @brief Add a mark.
 * @param decals Required.
 * @param decal Required; copied. Its material is borrowed until the mark is gone.
 * @param seconds How long it stays, fading over the last quarter; 0 until its place is
 * taken.
 * @par Threading Externally synchronized.
 */
TB_API void tb_decals_add(tb_decals *decals, const tb_decal *decal, float seconds);

/**
 * @brief Let time pass for the marks.
 * @param decals Required.
 * @param seconds 0 or more.
 * @par Threading Externally synchronized.
 */
TB_API void tb_decals_update(tb_decals *decals, float seconds);

/**
 * @brief Draw the marks this frame, the oldest first, as tb_renderer_draw_decal() does.
 * @param decals Required.
 * @param renderer Required; inside a frame.
 * @par Threading Stage-owned. Call on the presentation thread.
 */
TB_API void tb_decals_draw(const tb_decals *decals, tb_renderer *renderer);

/**
 * @brief Take every mark away: a new level.
 * @param decals Required.
 * @par Threading Externally synchronized.
 */
TB_API void tb_decals_clear(tb_decals *decals);

/**
 * @brief How many marks there are.
 * @param decals Required.
 * @return The number.
 * @par Threading Externally synchronized.
 */
TB_API size_t tb_decals_count(const tb_decals *decals);

/**
 * @brief One of the marks, as it is drawn now, faded as it is.
 * @param decals Required.
 * @param index From 0, the oldest, to one less than tb_decals_count().
 * @return The mark, by value.
 * @par Threading Externally synchronized.
 */
TB_API tb_decal tb_decals_at(const tb_decals *decals, size_t index);

#endif
