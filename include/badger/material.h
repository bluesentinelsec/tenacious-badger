/** @file material.h
 * @brief Textures and materials for meshes: base color, normal, roughness
 * and metallic, from data a caller gives, mipmapped on the GPU and filtered
 * anisotropically.
 *
 * @code
 * uint8_t pixels[256 * 256 * 4] = {0};
 * tb_image_fill_checkerboard(pixels, sizeof(pixels), 256, 256, 32, (tb_vec4){1, 1, 1, 1},
 *                            (tb_vec4){0.1f, 0.1f, 0.1f, 1});
 * tb_texture *const checker = tb_texture_create(
 *     renderer, &(tb_texture_desc){.width = 256, .height = 256}, pixels, sizeof(pixels));
 *
 * tb_material_desc desc = TB_MATERIAL_DESC_INIT;
 * desc.base_color = checker;
 * desc.roughness = 0.6f;
 * tb_material *const floor = tb_material_create(renderer, &desc);
 *
 * // each frame, between tb_renderer_begin_frame() and tb_renderer_end_frame()
 * tb_renderer_draw_mesh_material(renderer, plane, tb_mat4_identity(), floor);
 * @endcode
 *
 * **Textures** are RGBA, 8 bits a channel, made from pixels in memory, rows
 * from the top. What they hold decides how they are read: colors
 * (#TB_TEXTURE_COLOR) are in sRGB and read as linear, as images are
 * authored; data and normals are read as they are. Every level of a
 * texture's mip chain is made on the GPU when it is created, by a compute
 * shader that halves each level into the next, averaging colors in linear
 * light and renormalizing normals.
 *
 * **Materials** are the textures and factors of a surface, after glTF's
 * metallic-roughness model: a base color (a texture times a factor), a
 * tangent-space normal map, and roughness and metallic (green and blue of a
 * texture, times factors). Each texture is optional. A material borrows its
 * textures: they outlive it.
 *
 * **Lighting.** A material is lit by the scene's lights (badger/light.h)
 * and its sky, with Unreal's default lit model: its normal map bends the
 * surface, and its roughness and metallic shape its diffuse and specular
 * light.
 *
 * **What is seen through.** A `blended` material is drawn over the scene once
 * the scene is lit, by its alpha. Meshes are sorted whole, so two that pass
 * through each other, or one that folds over itself, may show in the wrong
 * order: cut such a mesh in parts, or cut it out by `alpha_cutoff` instead.
 *
 * **Filtering.** Materials are sampled trilinearly, repeating, and
 * anisotropically as the renderer's options and tb_renderer_set_anisotropy()
 * say: what the `graphics.anisotropic_filtering` setting holds.
 *
 * @par Layer
 * Primitive: textures and materials are made from what the caller gives, kept until the
 * caller destroys them, and looked up by nobody. The productivity layer is
 * badger/render_model.h, which makes a model's textures and materials from its file, and
 * tb_sky_load() (badger/sky.h) for the texture of a sky. tb_texture_from_rhi() takes one
 * that was made through badger/rhi.h.
 *
 * @par Threading
 * Stage-owned: every function is called on the thread that renders, as the
 * renderer's are, except those marked thread-safe.
 */
#ifndef TB_MATERIAL_H
#define TB_MATERIAL_H

#include "badger/api.h"
#include "badger/math.h"
#include "badger/renderer.h"
#include "badger/rhi.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief A texture that materials and skies sample. Made by
 * tb_texture_create(), tb_texture_create_cube() or tb_texture_from_rhi(); owned by the caller;
 * destroyed by tb_texture_destroy() after the materials that use it, before its renderer. */
typedef struct tb_texture tb_texture;

/** @brief A material. Made by tb_material_create(); owned by the caller;
 * destroyed by tb_material_destroy() before its renderer. */
typedef struct tb_material tb_material;

/** @brief What a texture's pixels hold, which decides how they are read. */
typedef enum tb_texture_content
{
    /** Colors in sRGB, as images are authored: read as linear, and averaged
     * in linear light into each level. Base colors. */
    TB_TEXTURE_COLOR,
    /** Values read as they are: roughness, metallic, masks. */
    TB_TEXTURE_DATA,
    /** Tangent-space normals, each channel from -1 at 0 to 1 at 255, +Z out
     * of the surface (0.5, 0.5, 1 is flat): renormalized in each level. Red and green are
     * read, and the third part is what is left of a unit length. */
    TB_TEXTURE_NORMAL,
    /** Light: linear color with no upper limit, each channel 16 bits of
     * floating point (tb_half_from_float()), 8 bytes a texel in the machine's
     * order. Skies, from panoramas (badger/hdr.h). */
    TB_TEXTURE_LIGHT
} tb_texture_content;

/** @brief A texture to make. Zero-initialize, then set what differs. */
typedef struct tb_texture_desc
{
    uint32_t width;             /**< Texels; more than 0. */
    uint32_t height;            /**< Texels; more than 0. */
    tb_texture_content content; /**< What its pixels hold. */
    bool no_mipmaps;            /**< Keep the first level alone; else make the full chain. */
    const char *name;           /**< For debuggers; may be NULL; copied. */
    /** Compress it in blocks (badger/block_compression.h), which take a quarter of the GPU's
     * memory, and of what a lost device is restored from, for a little detail lost and the time
     * compressing takes. It is left plain, which tb_texture_is_compressed() says, where it is
     * #TB_TEXTURE_LIGHT, a side is no multiple of 4, or the device samples no blocks. Leave
     * out pixel art and what a surface shows as large as the image. */
    bool compressed;
    /** What compresses it on several threads; NULL for the calling one alone. */
    struct tb_jobs *jobs;
} tb_texture_desc;

/**
 * @brief Make a texture from RGBA pixels, 8 bits a channel, rows from the
 * top, and make its mip chain on the GPU. The texture is ready for the
 * frames after: its uploads are submitted before them.
 * @param renderer Required.
 * @param desc Required; a size the device makes.
 * @param pixels Required; `width * height * 4` bytes, or twice that for #TB_TEXTURE_LIGHT; copied.
 * @param size Bytes of `pixels`.
 * @return The texture, the caller's to destroy with tb_texture_destroy(); never NULL. Running out
 * of GPU memory is fatal, as it is for meshes and images. It is smaller than asked for where
 * the renderer's quality has a most (tb_renderer_quality::texture_side); tb_texture_size()
 * says its size.
 */
TB_API tb_texture *tb_texture_create(tb_renderer *renderer, const tb_texture_desc *desc,
                                     const uint8_t *pixels, size_t size);

/**
 * @brief Make a cube map from six square faces of RGBA pixels, one after
 * another in Direct3D's order: +X, -X, +Y, -Y, +Z, -Z. Each face is laid
 * out as Direct3D lays it, rows from the top, seen from the cube's middle:
 * the texel at (u, v), each from -1 at the face's left or top edge to 1 at
 * its right or bottom, is the direction (1, -v, -u) on +X, (-1, -v, u) on
 * -X, (u, 1, v) on +Y, (u, -1, -v) on -Y, (u, -v, 1) on +Z and (-u, -v, -1)
 * on -Z. Its mip chain is made on the GPU, as a texture's is: skies
 * (badger/sky.h), and reflections later.
 * @param renderer Required.
 * @param desc Required; `width` equal to `height`.
 * @param pixels Required; `width * height * 4 * 6` bytes, or twice that for #TB_TEXTURE_LIGHT;
 * copied.
 * @param size Bytes of `pixels`.
 * @return The texture, the caller's to destroy with tb_texture_destroy(); never NULL. Running out
 * of GPU memory is fatal, as it is for a texture.
 */
TB_API tb_texture *tb_texture_create_cube(tb_renderer *renderer, const tb_texture_desc *desc,
                                          const uint8_t *pixels, size_t size);

/**
 * @brief Make a texture of one a caller made through the RHI, for what the
 * renderer does not make itself: render targets, textures filled by the
 * caller's own shaders. The texture is borrowed: the caller keeps it alive
 * while the texture and its materials are, and destroys it after.
 * @param renderer Required.
 * @param texture Of the renderer's device; #TB_RHI_TEXTURE_SAMPLED, in
 * #TB_RHI_STATE_SHADER_READ whenever a frame that samples it is drawn. Its
 * format says whether it holds sRGB.
 * @return The texture, the caller's to destroy with tb_texture_destroy(); never NULL.
 * @par Errors Running out of memory ends the process.
 */
TB_API tb_texture *tb_texture_from_rhi(tb_renderer *renderer, tb_rhi_texture texture);

/** @brief Destroy a texture, after the materials that use it and outside a
 * frame that draws them. A texture of tb_texture_from_rhi() leaves the
 * RHI's texture to its caller. NULL is ignored.
 * @param renderer Required; the renderer the texture was made with.
 * @param texture The texture, or NULL to do nothing. */
TB_API void tb_texture_destroy(tb_renderer *renderer, tb_texture *texture);

/**
 * @brief A texture's size, and its levels.
 * @param texture Required.
 * @param width Required; receives the texels across.
 * @param height Required; receives the texels down.
 * @param mips May be NULL; receives the levels of its mip chain.
 */
TB_API void tb_texture_size(const tb_texture *texture, uint32_t *width, uint32_t *height,
                            uint32_t *mips);

/** @brief Whether a texture was made of compressed blocks, as tb_texture_desc::compressed asks.
 * @param texture Required.
 * @return false for one left plain, and one of tb_texture_from_rhi(). One that was stays so
 * while its renderer is on a device that samples no blocks, where it takes a plain one's
 * memory. */
TB_API bool tb_texture_is_compressed(const tb_texture *texture);

/** @brief A material to make. Start from #TB_MATERIAL_DESC_INIT, whose
 * factors are those of a plain white, rough surface, then set what differs. */
typedef struct tb_material_desc
{
    /** Its color: a texture of #TB_TEXTURE_COLOR, or NULL for white. */
    const tb_texture *base_color;
    /** Multiplies the base color: linear RGB, and alpha, which `blended`
     * and `alpha_cutoff` go by. */
    tb_vec4 base_color_factor;
    /** Its tangent-space normals: a texture of #TB_TEXTURE_NORMAL, or NULL
     * for none. The tangents follow the mesh's texture coordinates, worked
     * out for each pixel. */
    const tb_texture *normal;
    /** How strongly the normal map bends the surface: 0 flat, 1 as made. */
    float normal_scale;
    /** Roughness in green and metallic in blue, as glTF has them: a texture
     * of #TB_TEXTURE_DATA, or NULL for white. */
    const tb_texture *metallic_roughness;
    float roughness;   /**< Multiplies the texture's roughness: 0 a mirror, 1 matte. */
    float metallic;    /**< Multiplies the texture's metallic: 0 dielectric, 1 metal. */
    tb_vec2 uv_scale;  /**< Multiplies the mesh's texture coordinates: tiling. */
    tb_vec2 uv_offset; /**< Added to the texture coordinates, after the scale. */
    /** How much of the sky's light reaches it, in red: a texture of
     * #TB_TEXTURE_DATA, or NULL for all of it. */
    const tb_texture *occlusion;
    float occlusion_strength; /**< How much of the occlusion applies: 0 none, 1 all. */
    /** The light it gives, whatever falls on it: a texture of
     * #TB_TEXTURE_COLOR, or NULL for white, which the factor multiplies. */
    const tb_texture *emissive;
    /** Multiplies the emissive color: linear RGB, over 1 for a bright lamp;
     * 0, as it is unless set, gives no light. It lights no other surface. */
    tb_vec3 emissive_factor;
    /** Where the base color's alpha is below this there is nothing: leaves,
     * fences, grates. 0 cuts out nothing. */
    float alpha_cutoff;
    bool double_sided; /**< Seen, and lit, from behind too: cloth, leaves, paper. */
    /** What is behind it is seen through it, as its base color's alpha says: 0
     * leaves nothing of it, 1 nothing of what is behind. It is lit as any
     * other, and drawn after everything solid, the farthest first by the
     * middles of the meshes. It casts no shadow, and rays do not find it.
     * Smoke, screens, and what fades in or out. False draws it solid. */
    bool blended;
    /** How much of the light that a surface does not reflect goes through it,
     * from 0, none, to 1, all: glass, water, ice. What is behind is seen in its
     * base color, blurred by its roughness, and its reflections stay whole. A
     * material that has any is drawn as a `blended` one is, by its alpha only
     * if it is `blended` too, and does not show what else is seen through. */
    float transmission;
    /** How much light bends as it enters, and how much it reflects: 1 for air,
     * 1.33 for water, 1.5 for glass. At least 1. */
    float index_of_refraction;
    /** The most meters light goes through before it leaves, less where the
     * scene behind is nearer: a solid's depth, or more than a pool's. 0 for a
     * pane, which bends nothing. */
    float thickness;
    /** The color that white light has left after `attenuation_distance`. */
    tb_vec3 attenuation_color;
    float attenuation_distance; /**< In meters; 0 for a material that takes no light. */
    /** More normals over `normal`'s, with texture coordinates of their own: a
     * texture of #TB_TEXTURE_NORMAL, or NULL. Fine grain on a wide surface;
     * ripples that cross others. */
    const tb_texture *detail_normal;
    float detail_normal_scale; /**< How strongly they bend the surface. */
    tb_vec2 detail_uv_scale;   /**< Multiplies the mesh's texture coordinates for them. */
    tb_vec2 detail_uv_offset;  /**< Added to those, after the scale. */
    /** Decals (badger/decals.h) do not show on it: for what moves through a scene, which
     * would pass under them. */
    bool no_decals;
    /** Draw its base color alone, unlit, as #TB_MESH_FLAT draws a color:
     * screens, signs, and tests that read exact texels. */
    bool unlit;
    const char *name; /**< For debuggers; may be NULL. */
} tb_material_desc;

/** @brief A material description of a plain white, rough, non-metal
 * surface seen from its front, with no textures. */
#define TB_MATERIAL_DESC_INIT                                                                      \
    {.base_color_factor = {1.0f, 1.0f, 1.0f, 1.0f},                                                \
     .normal_scale = 1.0f,                                                                         \
     .roughness = 1.0f,                                                                            \
     .uv_scale = {1.0f, 1.0f},                                                                     \
     .occlusion_strength = 1.0f,                                                                   \
     .index_of_refraction = 1.5f,                                                                  \
     .attenuation_color = {1.0f, 1.0f, 1.0f},                                                      \
     .detail_normal_scale = 1.0f,                                                                  \
     .detail_uv_scale = {1.0f, 1.0f}}

/**
 * @brief Make a material.
 * @param renderer Required.
 * @param desc Required; its textures, if any, of this renderer, outliving
 * the material.
 * @return The material, the caller's to destroy with tb_material_destroy(); never NULL.
 * @par Errors Running out of memory ends the process.
 */
TB_API tb_material *tb_material_create(tb_renderer *renderer, const tb_material_desc *desc);

/**
 * @brief Move a material's textures over its surface: water that flows, a belt
 * that runs. It holds for the frame it is called in and those after.
 * @param material Required; every draw of a frame shows the last offsets it is given.
 * @param uv_offset In place of the description's `uv_offset`.
 * @param detail_uv_offset In place of its `detail_uv_offset`.
 */
TB_API void tb_material_set_offsets(tb_material *material, tb_vec2 uv_offset,
                                    tb_vec2 detail_uv_offset);

/** @brief Destroy a material, outside a frame that draws it. NULL is
 * ignored.
 * @param renderer Required.
 * @param material The material, or NULL to do nothing. */
TB_API void tb_material_destroy(tb_renderer *renderer, tb_material *material);

/**
 * @brief Draw a mesh with a material this frame. A device without
 * bindless resources draws it in the base color factor alone.
 * @param renderer Required.
 * @param mesh Required.
 * @param transform From the mesh's space to the world's.
 * @param material Required; alive until the frame ends.
 */
TB_API void tb_renderer_draw_mesh_material(tb_renderer *renderer, const tb_mesh *mesh,
                                           tb_mat4 transform, const tb_material *material);

/**
 * @brief Filter materials anisotropically from the next frame on, as the
 * `graphics.anisotropic_filtering` setting says
 * (tb_engine_settings_anisotropy()).
 * @param renderer Required.
 * @param anisotropy Texels a sample blends along a slope at most: 1 (off),
 * 2, 4, 8 or 16. Any other, 3 or 0 among them, violates the contract, which
 * an assertion catches.
 */
TB_API void tb_renderer_set_anisotropy(tb_renderer *renderer, uint32_t anisotropy);

#endif
