/** @file render_model.h
 * @brief 3D models on the GPU: a file loaded, uploaded and drawn, posed by its
 * own animations.
 *
 * @code
 * tb_render_model *hero = NULL;
 * tb_model_error error = {0};
 * if (tb_render_model_load(renderer, NULL, "art/hero.glb", NULL, &hero, &error) != TB_MODEL_OK)
 * {
 *     tb_log_error(log, "%s", error.message); // art/hero.glb: no such file
 * }
 *
 * // each frame
 * tb_renderer_draw_model(renderer, &(tb_render_model_draw){
 *                                      .model = hero,
 *                                      .transform = transform,
 *                                      .clip = tb_render_model_clip(hero, "walk"),
 *                                      .time = seconds});
 *
 * tb_render_model_destroy(renderer, hero);
 * @endcode
 *
 * **The two layers.** This is the productivity layer of drawing models. Under
 * it are the model reader (badger/model.h), which knows nothing of the GPU;
 * the animation module (badger/anim.h); and the renderer's meshes, skinned
 * meshes and materials (badger/renderer.h, badger/skinning.h,
 * badger/material.h), which it is written with and which a caller may use in
 * its place. Each thing it decides is replaced by itself: the materials by
 * #tb_render_model_options::material, the pose by
 * #tb_render_model_draw::pose, the file's reading by giving a model that is
 * already read to tb_render_model_create().
 *
 * **What is drawn** is what the file's scene shows. Each mesh is placed by its
 * node, and a skinned mesh by its joints; one clip moves both, since every
 * node is a joint of the model's skeleton. An image is uploaded once for each
 * way it is read. Surfaces whose alpha the file blends are cut out at one half
 * until the renderer draws what is seen through.
 *
 * @par Threading
 * Stage-owned: called on the thread that renders, as the renderer's functions
 * are. Reading a model with tb_model_load() may be done on any thread, and the
 * model then given to tb_render_model_create().
 */
#ifndef TB_RENDER_MODEL_H
#define TB_RENDER_MODEL_H

#include "badger/anim.h"
#include "badger/api.h"
#include "badger/material.h"
#include "badger/math.h"
#include "badger/model.h"
#include "badger/renderer.h"

#include <stddef.h>
#include <stdint.h>

struct tb_vfs;

/** @brief A model on the GPU. Made by tb_render_model_load() or
 * tb_render_model_create(); owned by the caller; destroyed by
 * tb_render_model_destroy() before its renderer. */
typedef struct tb_render_model tb_render_model;

/**
 * @brief Change a material of a model before it is made: its roughness, a
 * texture of the caller's, whether it is lit.
 * @param context #tb_render_model_options::context.
 * @param source The material as the file has it; valid for the call.
 * @param desc What will be made of it, to change. A texture put here outlives
 * the model.
 */
typedef void tb_render_model_material_function(void *context, const tb_model_material *source,
                                               tb_material_desc *desc);

/** @brief How to make a model for drawing. Zero-initialize for the defaults. */
typedef struct tb_render_model_options
{
    tb_model_decode_options decode; /**< How tb_render_model_load() reads the file. */
    /** Called for each material before it is made; NULL makes them as the
     * file has them. Those of a model with a skin or clips, which moves, take no
     * decals (tb_material_desc::no_decals) unless this says otherwise. */
    tb_render_model_material_function *material;
    void *context; /**< Given to `material`. */
    /** Leave its textures plain. They are compressed otherwise, where they can be
     * (tb_texture_desc::compressed). */
    bool plain_textures;
    /** Draw its meshes in full however far away they are. They have levels of detail
     * otherwise (badger/mesh_levels.h), but for those that a skin moves. */
    bool full_meshes;
    /** What compresses them on several threads; NULL for the calling one alone. */
    struct tb_jobs *jobs;
} tb_render_model_options;

/**
 * @brief Read a model file and make it for drawing.
 * @param renderer Required; it outlives the model.
 * @param vfs The VFS `path` names a file of; NULL for the file system.
 * @param path Required; UTF-8.
 * @param options How, or NULL for the defaults.
 * @param[out] model Required; the model on OK, the caller's to destroy with
 * tb_render_model_destroy(); NULL on failure.
 * @param[out] error Why it failed; NULL when nobody asks.
 * @return As tb_model_load(); and TOO_LARGE for an image larger than the
 * device's largest texture, or a skinned part of more than
 * #TB_SKINNED_MESH_MAX_VERTICES vertices.
 * @par Errors Running out of GPU memory ends the process.
 */
TB_API tb_model_result tb_render_model_load(tb_renderer *renderer, struct tb_vfs *vfs,
                                            const char *path,
                                            const tb_render_model_options *options,
                                            tb_render_model **model, tb_model_error *error);

/**
 * @brief Make a model that is already read for drawing.
 * @param renderer Required; it outlives the model.
 * @param source Required; borrowed: it outlives the model made, which plays its clips.
 * @param options How, or NULL for the defaults; its `decode` is not read.
 * @param[out] model As tb_render_model_load(). @param[out] error As tb_render_model_load().
 * @return OK, or TOO_LARGE as tb_render_model_load() says.
 * @par Errors Running out of GPU memory ends the process.
 */
TB_API tb_model_result tb_render_model_create(tb_renderer *renderer, const tb_model *source,
                                              const tb_render_model_options *options,
                                              tb_render_model **model, tb_model_error *error);

/** @brief Destroy a model, outside a frame that draws it, and the file's
 * contents with it when tb_render_model_load() read them. NULL is ignored.
 * @param renderer Required; the renderer the model was made with.
 * @param model The model, or NULL to do nothing. */
TB_API void tb_render_model_destroy(tb_renderer *renderer, tb_render_model *model);

/**
 * @brief What a model holds: its nodes, clips, materials and bounds.
 * @param model Required.
 * @return The contents, valid until the model is destroyed; never NULL.
 */
TB_API const tb_model_contents *tb_render_model_contents(const tb_render_model *model);

/**
 * @brief The first of a model's clips of a name.
 * @param model Required.
 * @param name Required.
 * @return The clip, the model's: valid until it is destroyed. NULL when no
 * clip has the name; a draw given it stands at rest.
 */
TB_API const tb_anim_clip *tb_render_model_clip(const tb_render_model *model, const char *name);

/** @brief A draw of a model. Zero-initialize, then fill in. Its pose is the
 * first there is of `pose`, `layers` and `clip`; with none, the file's own. */
typedef struct tb_render_model_draw
{
    const tb_render_model *model; /**< Required. */
    tb_mat4 transform;            /**< From the model's space to the world's. */
    const tb_anim_clip *clip;     /**< Played alone, looping, at `time`; may be NULL. */
    float time;                   /**< Seconds into `clip`. */
    /** Clips to blend, as tb_anim_evaluate() blends them; may be NULL. */
    const tb_anim_layer *layers;
    size_t layer_count; /**< How many of `layers`. */
    /** Each node's matrix to the model's space, `node_count` of them, for a
     * pose the caller made; may be NULL. */
    const tb_mat4 *pose;
} tb_render_model_draw;

/**
 * @brief Draw a model this frame.
 * @param renderer Required; inside a frame.
 * @param draw Required; copied, with what it points at. The model lives until
 * the frame ends.
 */
TB_API void tb_renderer_draw_model(tb_renderer *renderer, const tb_render_model_draw *draw);

#endif
