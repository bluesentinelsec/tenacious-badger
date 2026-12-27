/** @file model.h
 * @brief 3D models in memory: meshes, materials, images, a hierarchy of
 * nodes, skins and animations, and reading them from glTF 2.0 files.
 *
 * @code
 * tb_model *hero = NULL;
 * tb_model_error error = {0};
 * if (tb_model_load(NULL, "models/hero.glb", NULL, NULL, &hero, &error) != TB_MODEL_OK)
 * {
 *     tb_log_error(log, "%s", error.message); // models/hero.glb: no such file
 * }
 * const tb_model_contents *const contents = tb_model_contents_of(hero);
 * for (size_t mesh = 0; mesh < contents->mesh_count; mesh++) { ... }
 * tb_model_destroy(hero);
 * @endcode
 *
 * This is the primitive layer: plain data on the CPU, which knows nothing of
 * a GPU, a renderer or a scene. A caller draws it, bakes it, collides with it
 * or writes it to a format of its own.
 *
 * **Nodes are a skeleton.** Every node of the file is a joint of one
 * skeleton (badger/anim.h), numbered parents first, and every animation is a
 * clip that plays on it. A model whose parts move and a model with skin are
 * posed the same way: sample a clip, make the model matrices, and node `n`
 * is at matrix `n`.
 *
 * **Space and units** are glTF's, which are the engine's: right-handed, Y
 * up, meters, triangles counter-clockwise from the front, texture
 * coordinates from the image's top left.
 *
 * **What a file holds and a model does not** is said, never dropped in
 * silence: see #tb_model_left_out.
 *
 * @par Threading
 * Thread-safe: every function may be called from any thread, on models of
 * its own, and a model does not change once made, so that any number of
 * threads read one. Destroying it is externally synchronized with its use.
 */
#ifndef TB_MODEL_H
#define TB_MODEL_H

#include "badger/allocator.h"
#include "badger/anim.h"
#include "badger/api.h"
#include "badger/bitmap.h"
#include "badger/math.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct tb_vfs;

/** @brief The index of nothing: a node without a mesh, a material without a texture. */
#define TB_MODEL_NONE UINT32_MAX

/** @brief What of a file a model leaves out. A combination of these is in
 * tb_model_contents::left_out, for a caller to say or to refuse. */
typedef enum tb_model_left_out
{
    TB_MODEL_LEFT_OUT_MORPH_TARGETS = 1u << 0, /**< Shapes that vertices blend toward. */
    TB_MODEL_LEFT_OUT_CAMERAS = 1u << 1,       /**< Cameras. */
    TB_MODEL_LEFT_OUT_VERTEX_COLORS = 1u << 2, /**< Colors at the vertices. */
    /** A texture read by other coordinates than the first set. */
    TB_MODEL_LEFT_OUT_TEXTURE_SETS = 1u << 3,
    TB_MODEL_LEFT_OUT_TEXTURE_CLAMPING = 1u << 4, /**< A texture that does not repeat. */
    TB_MODEL_LEFT_OUT_TEXTURE_ROTATION = 1u << 5, /**< A texture turned by its transform. */
    TB_MODEL_LEFT_OUT_EXTENSIONS = 1u << 6,       /**< An optional extension not read. */
    TB_MODEL_LEFT_OUT_MORE_JOINTS = 1u << 7,      /**< More than four joints a vertex. */
    /** A texture of how much light goes through, or how thick a material is. */
    TB_MODEL_LEFT_OUT_TRANSMISSION_TEXTURES = 1u << 8
} tb_model_left_out;

/** @brief How a material's alpha is meant. */
typedef enum tb_model_alpha
{
    TB_MODEL_ALPHA_OPAQUE, /**< Alpha is ignored. */
    TB_MODEL_ALPHA_MASK,   /**< Below the cutoff there is nothing; else it is opaque. */
    TB_MODEL_ALPHA_BLEND   /**< Seen through by its alpha. */
} tb_model_alpha;

/** @brief An image of a model. */
typedef struct tb_model_image
{
    const char *name;        /**< The file's name for it; "" for none. */
    const tb_bitmap *bitmap; /**< Its pixels, RGBA8. */
} tb_model_image;

/** @brief A surface, by glTF's metallic-roughness model. Its textures are
 * indices of images, or #TB_MODEL_NONE. */
typedef struct tb_model_material
{
    const char *name;            /**< "" for none. */
    uint32_t base_color;         /**< Color in sRGB, and alpha. */
    uint32_t metallic_roughness; /**< Roughness in green, metallic in blue. */
    uint32_t normal;             /**< Tangent-space normals. */
    uint32_t occlusion;          /**< Ambient occlusion in red. */
    uint32_t emissive;           /**< Light it gives, in sRGB. */
    tb_vec4 base_color_factor;   /**< Multiplies the base color; linear. */
    tb_vec3 emissive_factor;     /**< Multiplies the emissive color; linear, and may be over 1. */
    float metallic;              /**< Multiplies the texture's metallic. */
    float roughness;             /**< Multiplies the texture's roughness. */
    float normal_scale;          /**< How strongly the normals bend. */
    float occlusion_strength;    /**< How much of the occlusion applies, from 0 to 1. */
    tb_model_alpha alpha;        /**< How its alpha is meant. */
    float alpha_cutoff;          /**< For #TB_MODEL_ALPHA_MASK. */
    /** Multiplies the texture coordinates: the base color's transform, or
     * that of the first texture there is. */
    tb_vec2 uv_scale;
    tb_vec2 uv_offset;          /**< Added to the texture coordinates, after the scale. */
    bool double_sided;          /**< Seen from behind too. */
    bool unlit;                 /**< Its base color is what is seen, whatever the light. */
    float transmission;         /**< How much light goes through it, from 0 to 1. */
    float index_of_refraction;  /**< How much light bends in it; 1.5 unless the file says. */
    float thickness;            /**< How deep it is, in the mesh's own units; 0 for a thin wall. */
    tb_vec3 attenuation_color;  /**< What white light is after `attenuation_distance`; linear. */
    float attenuation_distance; /**< In meters; 0 for a material that takes no light. */
} tb_model_material;

/** @brief A part of a mesh: triangles of one material. Its arrays hold
 * `vertex_count` entries each. */
typedef struct tb_model_primitive
{
    uint32_t material;        /**< An index of the model's materials; never none. */
    uint32_t vertex_count;    /**< At least 1. */
    uint32_t index_count;     /**< Three a triangle. */
    const tb_vec3 *positions; /**< Never NULL. */
    /** Of length 1; made from the triangles when the file has none. */
    const tb_vec3 *normals;
    const tb_vec2 *uvs;          /**< Zero when the file has none. */
    const uint16_t (*joints)[4]; /**< Indices of the skin's joints; NULL without skin. */
    const float (*weights)[4];   /**< Their weights, which sum to 1; NULL without skin. */
    const uint32_t *indices;     /**< Each below `vertex_count`. */
    tb_vec3 low;                 /**< The least corner of its positions. */
    tb_vec3 high;                /**< The greatest. */
} tb_model_primitive;

/** @brief A mesh: its parts, each of one material. */
typedef struct tb_model_mesh
{
    const char *name;                     /**< "" for none. */
    const tb_model_primitive *primitives; /**< Its parts. */
    size_t primitive_count;               /**< At least 1. */
} tb_model_mesh;

/** @brief A skin: which nodes move a mesh's vertices, and where each was
 * when the mesh was bound. */
typedef struct tb_model_skin
{
    const char *name;            /**< "" for none. */
    const uint32_t *joints;      /**< Indices of nodes. */
    const tb_mat4 *inverse_bind; /**< One for each joint. */
    size_t joint_count;          /**< At least 1. */
} tb_model_skin;

/** @brief A node: a place in the hierarchy, and what is there. Its name, its
 * parent and its transform at rest are its joint's in the skeleton. */
typedef struct tb_model_node
{
    uint32_t mesh; /**< An index of the model's meshes, or #TB_MODEL_NONE. */
    /** What moves the mesh, or #TB_MODEL_NONE. A skinned mesh is placed by its
     * joints alone, not by its node. */
    uint32_t skin;
    bool shown; /**< Whether it is in the file's scene, and so to be drawn. */
} tb_model_node;

/** @brief All a model holds: views of its memory, valid until it is destroyed. */
typedef struct tb_model_contents
{
    const tb_model_image *images;       /**< Its images. */
    size_t image_count;                 /**< How many. */
    const tb_model_material *materials; /**< Its materials; the last is glTF's default. */
    size_t material_count;              /**< At least 1. */
    const tb_model_mesh *meshes;        /**< Its meshes. */
    size_t mesh_count;                  /**< How many. */
    const tb_model_skin *skins;         /**< Its skins. */
    size_t skin_count;                  /**< How many. */
    const tb_model_node *nodes;         /**< Its nodes, parents first. */
    size_t node_count;                  /**< At least 1. */
    const tb_skeleton *skeleton;        /**< A joint for each node, of the same index. */
    tb_anim_clip *const *clips;         /**< Its animations, which play on the skeleton. */
    size_t clip_count;                  /**< How many. */
    tb_vec3 low;                        /**< The least corner of what is shown, at rest. */
    tb_vec3 high;                       /**< The greatest. */
    unsigned left_out;                  /**< A combination of #tb_model_left_out. */
} tb_model_contents;

/** @brief A model. Made by tb_model_decode() or tb_model_load(); owned by the
 * caller; destroyed by tb_model_destroy(). */
typedef struct tb_model tb_model;

/** @brief What reading a model came to. */
typedef enum tb_model_result
{
    TB_MODEL_OK,             /**< Done. */
    TB_MODEL_INVALID,        /**< An option is malformed. */
    TB_MODEL_NO_MEMORY,      /**< There is no memory for what the file holds. */
    TB_MODEL_TOO_LARGE,      /**< The file, or what it holds, is over the limits. */
    TB_MODEL_UNKNOWN_FORMAT, /**< The bytes are not of any model format the engine reads. */
    TB_MODEL_UNSUPPORTED,    /**< glTF, in a form the engine does not read. */
    TB_MODEL_MALFORMED,      /**< The file is damaged; the error says where and why. */
    TB_MODEL_NOT_FOUND,      /**< The file, or one it names, is not there. */
    TB_MODEL_INPUT_FAILED    /**< A file could not be read. */
} tb_model_result;

/** @brief The most bytes of a file, and of each it names, when the options
 * give none: 1 GiB. */
#define TB_MODEL_DEFAULT_MAX_BYTES ((uint64_t)1 << 30)

/** @brief The most numbers read out of a file's buffers when the options
 * give none: 256 Mi, a scene of some ten million vertices. */
#define TB_MODEL_DEFAULT_MAX_VALUES ((uint64_t)1 << 28)

/** @brief How to read. Zero-initialize for the defaults. */
typedef struct tb_model_decode_options
{
    /** Bytes the file, and each file it names, may hold; 0 for the default. */
    uint64_t max_bytes;
    /** Numbers its vertices, indices and keys may come to in all, which a
     * small file can claim many of; 0 for the default. */
    uint64_t max_values;
    /** The file's path, for messages, and for tb_model_decode() what the
     * files it names are found beside; NULL for none. */
    const char *name;
    /** Leave its images out: every texture is #TB_MODEL_NONE. For a server, or
     * a tool that wants the shapes alone. */
    bool no_images;
} tb_model_decode_options;

/** @brief Bytes of the message of #tb_model_error. */
#define TB_MODEL_ERROR_CAPACITY 320

/** @brief Why reading a model failed, and where. */
typedef struct tb_model_error
{
    tb_model_result result; /**< As the function returned. */
    /** All of it, for a log: "hero.glb: accessors[3]: reads past its buffer view". */
    char message[TB_MODEL_ERROR_CAPACITY];
} tb_model_error;

/**
 * @brief Decode a model file held in memory: glTF 2.0, as text (`.gltf`) or
 * binary (`.glb`), recognized by its bytes.
 * @param bytes The file; NULL only at length 0. Not kept.
 * @param length Bytes of the file.
 * @param vfs Where the buffers and images it names are; NULL for the file
 * system. A file that holds all of its own opens nothing.
 * @param options How to decode, or NULL for the defaults.
 * @param allocator Where the model and its bitmaps live, or NULL for the
 * heap. Its skeleton and its clips live on the heap.
 * @param[out] model Required; the model on OK, the caller's to destroy with
 * tb_model_destroy(); NULL on failure.
 * @param[out] error Why it failed; NULL when nobody asks.
 * @return OK, UNKNOWN_FORMAT, UNSUPPORTED, MALFORMED, TOO_LARGE, NO_MEMORY,
 * NOT_FOUND or INPUT_FAILED for a file it names, or INVALID for bad options.
 */
TB_API tb_model_result tb_model_decode(const void *bytes, size_t length, struct tb_vfs *vfs,
                                       const tb_model_decode_options *options,
                                       const tb_allocator *allocator, tb_model **model,
                                       tb_model_error *error);

/**
 * @brief Load a model file, as tb_model_decode() decodes it.
 * @param vfs The VFS `path` names a file of; NULL for the file system.
 * @param path Required; UTF-8. The files it names are found beside it.
 * @param options As tb_model_decode(); its name is not read.
 * @param allocator As tb_model_decode().
 * @param[out] model As tb_model_decode(). @param[out] error As tb_model_decode().
 * @return As tb_model_decode().
 */
TB_API tb_model_result tb_model_load(struct tb_vfs *vfs, const char *path,
                                     const tb_model_decode_options *options,
                                     const tb_allocator *allocator, tb_model **model,
                                     tb_model_error *error);

/** @brief Destroy a model and all it holds. @param model A model, or NULL to do nothing. */
TB_API void tb_model_destroy(tb_model *model);

/**
 * @brief What a model holds.
 * @param model Required.
 * @return Its contents, the model's: valid until it is destroyed. Never NULL.
 */
TB_API const tb_model_contents *tb_model_contents_of(const tb_model *model);

/**
 * @brief The first clip of a name.
 * @param model Required.
 * @param name Required.
 * @return The clip's index, or #TB_MODEL_NONE when no clip has the name.
 */
TB_API uint32_t tb_model_find_clip(const tb_model *model, const char *name);

/**
 * @brief Name a result, for a log or a message: "not found", "malformed".
 * @param result Any value; one that is no result is named "unknown result".
 * @return A string with static storage duration; never NULL.
 */
TB_API const char *tb_model_result_name(tb_model_result result);

#endif
