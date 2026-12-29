/** @file particles.h
 * @brief Particles: many small pictures that face the camera, which together are smoke,
 * fire, sparks, rain or dust.
 *
 * @code
 * tb_particle_effect smoke = TB_PARTICLE_SMOKE_INIT;
 * tb_particles *chimney = tb_particles_create(&smoke, NULL);
 * tb_particles_place(chimney, (tb_vec3){0, 4, 0}, tb_quat_identity());
 *
 * tb_particles_update(chimney, seconds); // each tick
 * tb_particles_draw(chimney, renderer);  // each frame
 * @endcode
 *
 * **How they are drawn.** After the solid scene, with what is seen through, the farthest
 * first. They fade where they meet a surface, so that smoke has no edge along the ground,
 * and right before the camera. Lit ones take the light of the sky, the sun and every lamp
 * that reaches them, with their shadows, and all of them are behind the scene's fog
 * (badger/fog.h). They work on every backend whose device has bindless resources, and are
 * not drawn on another.
 *
 * @par Layer
 * tb_renderer_draw_particles() is the primitive: it draws the particles it is given, where
 * they are, and keeps none, so a caller moves them as it likes. A #tb_particles is the
 * productivity layer over it: an effect described once, which gives birth to particles,
 * moves them, and draws them through the primitive.
 *
 * @par Threading
 * Drawing is stage-owned: called on the thread that renders. A #tb_particles is externally
 * synchronized: one thread at a time, whichever it is, updates it.
 */
#ifndef TB_PARTICLES_H
#define TB_PARTICLES_H

#include "badger/allocator.h"
#include "badger/api.h"
#include "badger/material.h"
#include "badger/math.h"
#include "badger/renderer.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief One particle, as it is drawn. */
typedef struct tb_particle
{
    tb_vec3 position; /**< Its middle, in the world. */
    float size;       /**< Meters across; more than 0. */
    /** Linear light, over 1 for what glows; the alpha is how much of it there is. */
    tb_vec4 color;
    /** Meters a second: which way it is drawn out, and by tb_particle_look::moved, how
     * temporal passes follow it. */
    tb_vec3 velocity;
    float turn;  /**< Radians it is turned by about the way to the camera. */
    float frame; /**< Of the picture's frames, from 0; between two, a blend of them. */
} tb_particle;

/** @brief How particles drawn together look. Start from #TB_PARTICLE_LOOK_INIT. */
typedef struct tb_particle_look
{
    /** Their picture, which the particle's color multiplies; NULL for a soft round dot.
     * Borrowed: it outlives the frame. */
    const tb_texture *texture;
    /** The frames of the picture across and down, played left to right, then down; at
     * least 1 each. Leave each a clear edge of a few texels, or its neighbors show there. */
    uint32_t columns;
    uint32_t rows; /**< See `columns`. */
    /** From 0, where a particle covers what is behind it, as smoke does, to 1, where it
     * only adds its light, as a spark does; fire is between. */
    float additive;
    /** From 0, where its color is its light, to 1, where it is lit by the scene's. */
    float lit;
    /** Meters before a surface over which it fades; 0 for an edge where it meets one. */
    float softness;
    /** Seconds of its velocity that it is drawn out along: a spark's streak; 0 for none,
     * and then it is turned by tb_particle::turn. */
    float streak;
    /** Seconds they have moved for since the last frame: 0 for what stands still, as in a
     * pause. Temporal passes follow them by it. tb_particles_draw() fills it in. */
    float moved;
} tb_particle_look;

/** @brief Soft round dots that cover, lit by the scene, soft over a quarter of a meter. */
#define TB_PARTICLE_LOOK_INIT {.columns = 1u, .rows = 1u, .lit = 1.0f, .softness = 0.25f}

/**
 * @brief Draw particles this frame, sorted among themselves by how far they are, and as
 * one among what else is seen through, by the middle of them all.
 * @param renderer Required; inside a frame.
 * @param look Required; copied.
 * @param particles `count` of them; copied. NULL for none.
 * @param count How many. Those that do not fit in the frame's uploads, some 200,000 with
 * nothing else in it, are not drawn, all of a call's or none.
 * @par Threading Stage-owned. Call on the presentation thread.
 */
TB_API void tb_renderer_draw_particles(tb_renderer *renderer, const tb_particle_look *look,
                                       const tb_particle *particles, size_t count);

/** @brief An effect: how particles are born, move, change and look. A member of two values,
 * `least` and `most`, is chosen between them for each particle. Start from one of the
 * `TB_PARTICLE_..._INIT` below. */
typedef struct tb_particle_effect
{
    float rate;       /**< Born a second, while it emits; 0 for tb_particles_burst() alone. */
    uint32_t most;    /**< Alive at once at most; no more are born then. At least 1. */
    float life_least; /**< Seconds each lives; more than 0. */
    float life_most;  /**< See `life_least`. */

    /** Meters each way from the effect's place, along its axes, in which they are born:
     * all 0 for a point. */
    tb_vec3 box;
    /** Radians about the effect's Y, up, within which they set out: 0 for straight along
     * it, pi for every way. */
    float spread;
    float speed_least; /**< Meters a second they set out at. */
    float speed_most;  /**< See `speed_least`. */

    /** Meters a second gained each second, in the world: 0, -9.8, 0 for what falls; up,
     * for what is hot. */
    tb_vec3 pull;
    /** The air's own velocity, in the world. */
    tb_vec3 wind;
    float swirl;      /**< Meters a second that eddies of the air add to `wind`. */
    float swirl_size; /**< Meters across an eddy; more than 0 where `swirl` is. */
    /** How fast they take the air's velocity: by a factor of e each 1 / `drag` seconds; 0
     * for not at all, as in a vacuum, where `wind` and `swirl` do nothing. */
    float drag;

    float size_least; /**< Meters across, when they are born. */
    float size_most;  /**< See `size_least`. */
    float grows;      /**< Of that size, what they are at their end: 1 for the same. */
    /** Their color when born, half way through and at their end, in a line between. */
    tb_vec4 colors[3];
    /** Radians a second they turn, either way, at most; not over 0 leaves them upright, as
     * they are born, and else they are born turned any way. */
    float spin;
    /** Play the look's frames once in a life; else each keeps one, any of them. */
    bool plays;
    tb_particle_look look; /**< How they are drawn. */
    uint64_t seed;         /**< Effects of one seed and the same updates are the same. */
} tb_particle_effect;

/** @brief Smoke that rises, spreads and thins, lit by the scene. */
#define TB_PARTICLE_SMOKE_INIT                                                                     \
    {.rate = 12.0f,                                                                                \
     .most = 128u,                                                                                 \
     .life_least = 3.0f,                                                                           \
     .life_most = 5.0f,                                                                            \
     .box = {0.1f, 0.0f, 0.1f},                                                                    \
     .spread = 0.3f,                                                                               \
     .speed_least = 0.5f,                                                                          \
     .speed_most = 0.9f,                                                                           \
     .pull = {0.0f, 0.3f, 0.0f},                                                                   \
     .swirl = 0.4f,                                                                                \
     .swirl_size = 2.0f,                                                                           \
     .drag = 0.6f,                                                                                 \
     .size_least = 0.4f,                                                                           \
     .size_most = 0.7f,                                                                            \
     .grows = 3.5f,                                                                                \
     .colors = {{0.3f, 0.3f, 0.3f, 0.0f}, {0.35f, 0.35f, 0.35f, 0.3f}, {0.4f, 0.4f, 0.4f, 0.0f}},  \
     .spin = 0.4f,                                                                                 \
     .look = {.columns = 1u, .rows = 1u, .lit = 1.0f, .softness = 0.5f}}

/** @brief Flames, white hot where they begin, that glow and end dark red. */
#define TB_PARTICLE_FIRE_INIT                                                                      \
    {.rate = 60.0f,                                                                                \
     .most = 96u,                                                                                  \
     .life_least = 0.5f,                                                                           \
     .life_most = 1.0f,                                                                            \
     .box = {0.15f, 0.0f, 0.15f},                                                                  \
     .spread = 0.25f,                                                                              \
     .speed_least = 0.6f,                                                                          \
     .speed_most = 1.4f,                                                                           \
     .pull = {0.0f, 1.0f, 0.0f},                                                                   \
     .swirl = 0.6f,                                                                                \
     .swirl_size = 0.8f,                                                                           \
     .drag = 1.5f,                                                                                 \
     .size_least = 0.25f,                                                                          \
     .size_most = 0.45f,                                                                           \
     .grows = 0.3f,                                                                                \
     .colors = {{9.0f, 5.0f, 1.8f, 0.0f}, {7.0f, 2.2f, 0.4f, 0.5f}, {2.0f, 0.2f, 0.02f, 0.0f}},    \
     .spin = 2.0f,                                                                                 \
     .look = {.columns = 1u, .rows = 1u, .additive = 0.85f, .softness = 0.2f}}

/** @brief Sparks thrown up and out, which fall in streaks. */
#define TB_PARTICLE_SPARKS_INIT                                                                    \
    {.rate = 30.0f,                                                                                \
     .most = 256u,                                                                                 \
     .life_least = 0.6f,                                                                           \
     .life_most = 1.4f,                                                                            \
     .spread = 0.9f,                                                                               \
     .speed_least = 2.0f,                                                                          \
     .speed_most = 5.0f,                                                                           \
     .pull = {0.0f, -9.8f, 0.0f},                                                                  \
     .drag = 0.4f,                                                                                 \
     .size_least = 0.015f,                                                                         \
     .size_most = 0.03f,                                                                           \
     .grows = 0.5f,                                                                                \
     .colors = {{40.0f, 22.0f, 8.0f, 1.0f}, {30.0f, 10.0f, 2.0f, 1.0f}, {8.0f, 1.0f, 0.1f, 0.0f}}, \
     .look = {.columns = 1u, .rows = 1u, .additive = 1.0f, .streak = 0.03f}}

/** @brief Dust that hangs in the air of a room 8 meters wide, seen where light falls. */
#define TB_PARTICLE_DUST_INIT                                                                      \
    {.rate = 40.0f,                                                                                \
     .most = 512u,                                                                                 \
     .life_least = 6.0f,                                                                           \
     .life_most = 12.0f,                                                                           \
     .box = {4.0f, 1.5f, 4.0f},                                                                    \
     .spread = 3.1415927f,                                                                         \
     .swirl = 0.08f,                                                                               \
     .swirl_size = 1.5f,                                                                           \
     .drag = 1.0f,                                                                                 \
     .size_least = 0.006f,                                                                         \
     .size_most = 0.015f,                                                                          \
     .grows = 1.0f,                                                                                \
     .colors = {{0.9f, 0.85f, 0.75f, 0.0f},                                                        \
                {0.9f, 0.85f, 0.75f, 0.8f},                                                        \
                {0.9f, 0.85f, 0.75f, 0.0f}},                                                       \
     .look = {.columns = 1u, .rows = 1u, .lit = 1.0f, .softness = 0.05f}}

/** @brief An effect at a place, with the particles it has alive. Opaque; made by
 * tb_particles_create(). */
typedef struct tb_particles tb_particles;

/**
 * @brief Make an effect, at the origin, emitting, with nothing born yet.
 * @param effect Required; copied. Its look's texture is borrowed until it is destroyed.
 * @param allocator Where it lives, or NULL for the heap.
 * @return The effect, the caller's to destroy with tb_particles_destroy(); never NULL.
 * Running out of memory ends the process.
 * @par Threading Thread-safe.
 */
TB_API tb_particles *tb_particles_create(const tb_particle_effect *effect,
                                         const tb_allocator *allocator);

/**
 * @brief Destroy an effect and its particles.
 * @param particles The effect, or NULL for nothing.
 * @par Threading Externally synchronized.
 */
TB_API void tb_particles_destroy(tb_particles *particles);

/**
 * @brief Put an effect where it is to be. What is alive stays where it is, and what is
 * born in the next update is spread over the way there from the last place, so that a
 * thing that moves fast leaves a trail and not puffs.
 * @param particles Required.
 * @param position Where particles are born, in the world.
 * @param orientation Which way its axes are.
 * @par Threading Externally synchronized.
 */
TB_API void tb_particles_place(tb_particles *particles, tb_vec3 position, tb_quat orientation);

/**
 * @brief Whether particles are born by the effect's rate, which they are from the start.
 * Those alive live on.
 * @param particles Required.
 * @param emitting Whether.
 * @par Threading Externally synchronized.
 */
TB_API void tb_particles_set_emitting(tb_particles *particles, bool emitting);

/**
 * @brief Give birth to many at once, now: an explosion, a footstep.
 * @param particles Required.
 * @param count How many; no more are born than the effect's `most` has room for.
 * @return How many were.
 * @par Threading Externally synchronized.
 */
TB_API size_t tb_particles_burst(tb_particles *particles, size_t count);

/**
 * @brief Move an effect on by a time: particles are born, move, age and die.
 * @param particles Required.
 * @param seconds 0 or more. A long time is one long step: call it a second at once, not a
 * minute, to begin with an effect under way.
 * @par Threading Externally synchronized. Effects are independent, so tasks may each update
 * their own.
 */
TB_API void tb_particles_update(tb_particles *particles, float seconds);

/**
 * @brief Draw an effect's particles this frame, as tb_renderer_draw_particles() does, having
 * moved for as long as the updates since they were last drawn.
 * @param particles Required.
 * @param renderer Required; inside a frame.
 * @par Threading Stage-owned. Call on the presentation thread.
 */
TB_API void tb_particles_draw(tb_particles *particles, tb_renderer *renderer);

/**
 * @brief The particles alive, as they would be drawn: to draw some of them, to count
 * them, or to find where they are.
 * @param particles Required.
 * @param count Required; receives how many.
 * @return Them, in no order that means anything; the effect's, until it is next changed. Never
 * NULL, though there be none.
 * @par Threading Externally synchronized.
 */
TB_API const tb_particle *tb_particles_alive(const tb_particles *particles, size_t *count);

#endif
