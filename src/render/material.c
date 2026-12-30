/* Textures and materials: pixels uploaded and their mip chains made by a
 * compute shader, the sampler that filters them as the settings say, and
 * the pipeline that draws a mesh into the G-buffer with a material's
 * textures, reached by their bindless indices. */
#include "renderer_internal.h"
#include "srgb.h"

#include "badger/assert.h"
#include "badger/fatal.h"
#include "badger/hdr.h"
#include "badger/log.h"
#include "badger/memory.h"

#include <math.h>
#include <string.h>

/* The anisotropy a renderer filters with unless its options say. */
#define TB_MATERIAL_DEFAULT_ANISOTROPY 8u
/* The most texels a sample blends along a slope. */
#define TB_MATERIAL_MAX_ANISOTROPY 16u
/* A plain material's index of refraction, whose reflection is 0.04. */
#define TB_MATERIAL_INDEX_OF_REFRACTION 1.5f
/* Texels a side of the group of threads that makes a level. */
#define TB_MIP_GROUP 8u

struct tb_texture
{
    tb_renderer_source source;
    uint8_t *pixels; /* packed base level, all faces; or every level's blocks */
    bool compressed;
    tb_texture_content content;
    bool owned; /* made here, not borrowed from a caller */
    bool cube;  /* six faces, sampled as a TextureCube */
    uint32_t width;
    uint32_t height;
    uint32_t mips;
    uint32_t index; /* the texture's bindless index */
};

struct tb_material
{
    uint32_t base_color; /* bindless indices of its textures */
    uint32_t normal;
    uint32_t metallic_roughness;
    float base_color_side; /* the longer side of the base color's, in texels */
    tb_vec4 base_color_factor;
    float normal_scale;
    float roughness;
    float metallic;
    tb_vec2 uv_scale;
    tb_vec2 uv_offset;
    uint32_t occlusion;
    uint32_t emissive;
    tb_vec3 emissive_factor;
    float occlusion_strength;
    float alpha_cutoff;
    bool double_sided;
    bool unlit;
    bool no_decals;
    bool blended;
    float transmission;
    float index_of_refraction;
    float thickness;
    tb_vec3 attenuation_color;
    float attenuation_distance;
    uint32_t detail_normal; /* a bindless index, where there is one */
    bool detailed;
    float detail_normal_scale;
    tb_vec2 detail_uv_scale;
    tb_vec2 detail_uv_offset;
};

/* A draw's constants, as the material shader's MaterialConstants lays
 * them out. */
typedef struct tb_material_constants
{
    tb_mat4 clip;         /* from the world, jittered */
    tb_mat4 previous;     /* the last frame's, unjittered */
    tb_vec4 color;        /* the base color factor */
    tb_vec4 surface;      /* roughness, metallic, normal scale, and 1 for lit or 0 for unlit */
    tb_vec4 uv;           /* the scale of the texture coordinates, then their offset */
    uint32_t textures[4]; /* base color, normal, metallic-roughness, sampler */
    tb_vec4 emissive;     /* the emissive factor, and the alpha cutoff */
    tb_vec4 extra;        /* the occlusion's strength, and the jitter of `clip` */
    uint32_t more[4];     /* occlusion, emissive, the draw's flags, and detail normals */
    tb_vec4 through;      /* transmission, index of refraction, thickness, attenuation's distance */
    tb_vec4 attenuation;  /* its color, and the detail normals' scale */
    tb_vec4 detail_uv;    /* the scale of the detail normals' coordinates, then their offset */
    uint32_t instances[4]; /* the frame's uploads, and where in them its batch's list is */
} tb_material_constants;

/* The flags of `more`, as the material shader's FLAG_ macros. */
#define TB_MATERIAL_FLAG_TWO_SIDED 1u
#define TB_MATERIAL_FLAG_MIRRORED 2u
#define TB_MATERIAL_FLAG_DETAILED 4u
#define TB_MATERIAL_FLAG_BLENDED 8u
#define TB_MATERIAL_FLAG_NO_DECALS 16u

TB_STATIC_ASSERT(sizeof(tb_material_constants) <= 2u * TB_RHI_CONSTANT_ALIGNMENT,
                 "a draw's constants in two alignments");

/* A level's making, as the mip shader's MipConstants lays it out. */
typedef struct tb_mip_constants
{
    uint32_t source; /* the storage index of the level before */
    uint32_t dest;   /* the storage index of the level made */
    uint32_t width;  /* of the level made */
    uint32_t height;
    uint32_t source_width;
    uint32_t source_height;
    uint32_t content; /* a tb_texture_content */
    uint32_t array;   /* 1 when the texture has layers, and is written as an array */
} tb_mip_constants;

/* ---------------------------------------------------------------------------
 * Textures.
 * ------------------------------------------------------------------------- */

static bool tb_texture_can_make_mips(const tb_renderer *renderer)
{
    return renderer->mip_pipeline.generation != 0 ||
           (renderer->info.features & TB_RHI_FEATURE_RASTER_ONLY) != 0;
}

/* Make each level after the first from the one before. The texture is in
 * TB_RHI_STATE_STORAGE, and stays there. */
static void tb_texture_record_mips(tb_renderer_upload_target target, tb_rhi_command_list *list,
                                   const tb_texture *texture, tb_texture_content content,
                                   uint32_t layers)
{
    tb_rhi_cmd_pipeline(list, target.mip_pipeline);
    for (uint32_t mip = 1; mip < texture->mips; mip++)
    {
        const tb_mip_constants constants = {
            .source =
                tb_rhi_texture_storage_mip_index(target.device, texture->source.texture, mip - 1),
            .dest = tb_rhi_texture_storage_mip_index(target.device, texture->source.texture, mip),
            .width = tb_rhi_mip_size(texture->width, mip),
            .height = tb_rhi_mip_size(texture->height, mip),
            .source_width = tb_rhi_mip_size(texture->width, mip - 1),
            .source_height = tb_rhi_mip_size(texture->height, mip - 1),
            .content = (uint32_t)content,
            .array = layers > 1 ? 1u : 0u};
        tb_rhi_cmd_push_constants(list, &constants, sizeof(constants));
        tb_rhi_cmd_dispatch(list, (constants.width + TB_MIP_GROUP - 1u) / TB_MIP_GROUP,
                            (constants.height + TB_MIP_GROUP - 1u) / TB_MIP_GROUP, layers);
        /* The next level reads what this one wrote. */
        tb_rhi_cmd_barrier(list, TB_TEMPORARY(tb_rhi_barrier, .texture = texture->source.texture,
                                              .before = TB_RHI_STATE_STORAGE,
                                              .after = TB_RHI_STATE_STORAGE));
    }
}

/* The raster-only path uses the same clamped 2x2 footprint, color transfer
 * and normal renormalization as GenerateMips.hlsl. The previous level has
 * already been quantized, just as a storage texture would have been. */
void tb_texture_shrink_rows(const tb_texture_level *from, tb_texture_content content, uint8_t *next,
                            size_t next_pitch, uint32_t first, uint32_t count)
{
    const uint8_t *const previous = from->pixels;
    const size_t pitch = from->pitch;
    const uint32_t width = from->width;
    const uint32_t height = from->height;
    float linear[256] = {0};

    for (unsigned level = 0; level < 256u && content == TB_TEXTURE_COLOR; level++)
    {
        const float v = (float)level / 255.0f;
        linear[level] = tb_srgb_decode(v);
    }
    for (uint32_t y = first; y < first + count; y++)
    {
        for (uint32_t x = 0; x < tb_rhi_mip_size(width, 1); x++)
        {
            float value[4] = {0};
            for (unsigned sample = 0; sample < 4; sample++)
            {
                const uint32_t sx = x * 2 + (sample & 1u), sy = y * 2 + (sample >> 1);
                const uint8_t *const pixel = previous + (sy < height ? sy : height - 1) * pitch +
                                             4u * (sx < width ? sx : width - 1);
                for (unsigned c = 0; c < 4; c++)
                {
                    float v = (float)pixel[c] / 255.0f;
                    if (c < 3 && content == TB_TEXTURE_COLOR)
                    {
                        v = linear[pixel[c]];
                    }
                    if (c < 3 && content == TB_TEXTURE_NORMAL)
                    {
                        v = v * 2.0f - 1.0f;
                    }
                    value[c] += v * 0.25f;
                }
            }
            if (content == TB_TEXTURE_NORMAL)
            {
                const float length =
                    sqrtf(value[0] * value[0] + value[1] * value[1] + value[2] * value[2]);
                for (unsigned c = 0; c < 3; c++)
                {
                    value[c] =
                        (length > 0 ? value[c] / length : (c == 2 ? 1.0f : 0.0f)) * 0.5f + 0.5f;
                }
            }
            for (unsigned c = 0; c < 4; c++)
            {
                float v = fminf(1.0f, fmaxf(0.0f, value[c]));
                if (c < 3 && content == TB_TEXTURE_COLOR)
                {
                    v = tb_srgb_encode(v);
                }
                next[y * next_pitch + x * 4u + c] = (uint8_t)lroundf(v * 255.0f);
            }
        }
    }
}

/* A level of light from the one before, averaged: four halves a texel, which
 * the mip shader's storage views do not write on every backend. */
static void downsample_light(const uint8_t *previous, size_t pitch, uint32_t width, uint32_t height,
                             uint8_t *next, size_t next_pitch)
{
    for (uint32_t y = 0; y < tb_rhi_mip_size(height, 1); y++)
    {
        for (uint32_t x = 0; x < tb_rhi_mip_size(width, 1); x++)
        {
            float sum[4] = {0};
            uint16_t texel[4] = {0};
            for (unsigned sample = 0; sample < 4; sample++)
            {
                const uint32_t across = x * 2u + (sample & 1u);
                const uint32_t down = y * 2u + (sample >> 1);
                const size_t row = down < height ? down : height - 1u;
                const size_t column = across < width ? across : width - 1u;
                memcpy(texel, previous + row * pitch + column * sizeof(texel), sizeof(texel));
                for (unsigned channel = 0; channel < 4; channel++)
                {
                    sum[channel] += tb_half_to_float(texel[channel]);
                }
            }
            for (unsigned channel = 0; channel < 4; channel++)
            {
                texel[channel] = tb_half_from_float(sum[channel] * 0.25f);
            }
            memcpy(next + y * next_pitch + x * sizeof(texel), texel, sizeof(texel));
        }
    }
}

static void downsample(const uint8_t *previous, size_t pitch, uint32_t width, uint32_t height,
                       tb_texture_content content, uint8_t *next, size_t next_pitch)
{
    if (content == TB_TEXTURE_LIGHT)
    {
        downsample_light(previous, pitch, width, height, next, next_pitch);
        return;
    }
    tb_texture_shrink_rows(TB_TEMPORARY(tb_texture_level, previous, pitch, width, height), content,
                           next, next_pitch, 0, tb_rhi_mip_size(height, 1));
}

/* Bytes of a texel: four halves of light, or four bytes. */
static size_t tb_texture_texel_bytes(tb_texture_content content)
{
    return content == TB_TEXTURE_LIGHT ? 4u * sizeof(uint16_t) : 4u;
}

/* Copy each layer's pixels into the texture's first level, make the levels
 * after, and leave it to be sampled. The copy is submitted at once, before
 * any frame that draws it. */
static tb_rhi_result tb_texture_upload(tb_renderer_upload_target target, const tb_texture *texture,
                                       tb_texture_content content, uint32_t layers,
                                       const uint8_t *pixels, tb_rhi_error *error)
{
    const size_t texel = tb_texture_texel_bytes(content);
    const size_t row = (size_t)texture->width * texel;
    const bool mips =
        texture->mips > 1 && target.mip_pipeline.generation != 0 && content != TB_TEXTURE_LIGHT;
    const uint32_t copied = mips ? 1 : texture->mips;
    size_t pitches[TB_RHI_MAX_MIPS] = {0}, offsets[TB_RHI_MAX_MIPS] = {0}, layer_bytes = 0;
    for (uint32_t mip = 0; mip < copied; mip++)
    {
        const size_t packed = (size_t)tb_rhi_mip_size(texture->width, mip) * texel;
        pitches[mip] = (packed + TB_RHI_TEXTURE_COPY_PITCH_ALIGNMENT - 1u) &
                       ~(size_t)(TB_RHI_TEXTURE_COPY_PITCH_ALIGNMENT - 1u);
        offsets[mip] = layer_bytes;
        layer_bytes += (pitches[mip] * tb_rhi_mip_size(texture->height, mip) +
                        TB_RHI_TEXTURE_COPY_OFFSET_ALIGNMENT - 1u) &
                       ~(size_t)(TB_RHI_TEXTURE_COPY_OFFSET_ALIGNMENT - 1u);
    }
    uint8_t *staged = (uint8_t *)tb_calloc(layers, layer_bytes);
    tb_rhi_buffer staging = {0};
    tb_rhi_command_list *list = NULL;
    for (uint32_t layer = 0; layer < layers; layer++)
    {
        uint8_t *const face = staged + layer_bytes * layer;
        for (uint32_t y = 0; y < texture->height; y++)
        {
            memcpy(face + pitches[0] * y, &pixels[row * ((size_t)texture->height * layer + y)],
                   row);
        }
        for (uint32_t mip = 1; mip < copied; mip++)
        {
            downsample(face + offsets[mip - 1], pitches[mip - 1],
                       tb_rhi_mip_size(texture->width, mip - 1),
                       tb_rhi_mip_size(texture->height, mip - 1), content, face + offsets[mip],
                       pitches[mip]);
        }
    }
    const tb_rhi_result result = tb_rhi_buffer_create(
        target.device,
        TB_TEMPORARY(tb_rhi_buffer_desc, .size = (uint64_t)layer_bytes * layers,
                     .memory = TB_RHI_MEMORY_UPLOAD, .name = "texture pixels"),
        &staging, error);
    if (result != TB_RHI_OK)
    {
        tb_free(staged);
        return result;
    }
    tb_rhi_buffer_write(target.device, staging, 0, staged, layer_bytes * layers);
    tb_free(staged);
    list = tb_rhi_command_list_begin(target.device);
    tb_rhi_cmd_barrier(list, TB_TEMPORARY(tb_rhi_barrier, .texture = texture->source.texture,
                                          .before = TB_RHI_STATE_COMMON,
                                          .after = TB_RHI_STATE_COPY_DEST));
    for (uint32_t layer = 0; layer < layers; layer++)
    {
        for (uint32_t mip = 0; mip < copied; mip++)
        {
            tb_rhi_cmd_copy_buffer_to_texture(
                list, TB_TEMPORARY(tb_rhi_texture_copy, .buffer = staging,
                                   .offset = layer_bytes * layer + offsets[mip],
                                   .row_pitch = (uint32_t)pitches[mip],
                                   .texture = texture->source.texture, .mip = mip, .layer = layer));
        }
    }
    tb_rhi_cmd_barrier(
        list, TB_TEMPORARY(tb_rhi_barrier, .texture = texture->source.texture,
                           .before = TB_RHI_STATE_COPY_DEST,
                           .after = mips ? TB_RHI_STATE_STORAGE : TB_RHI_STATE_SHADER_READ));
    if (mips)
    {
        tb_texture_record_mips(target, list, texture, content, layers);
        tb_rhi_cmd_barrier(list, TB_TEMPORARY(tb_rhi_barrier, .texture = texture->source.texture,
                                              .before = TB_RHI_STATE_STORAGE,
                                              .after = TB_RHI_STATE_SHADER_READ));
    }
    uint64_t submission = 0;
    const tb_rhi_result submitted = tb_rhi_submit(target.device, &list, 1, &submission);
    /* The staging buffer goes once the GPU has copied it. */
    tb_rhi_buffer_destroy(target.device, staging);
    return submitted;
}

static tb_rhi_result tb_texture_restore(tb_renderer_upload_target target,
                                        tb_renderer_source *source, tb_rhi_error *error)
{
    const tb_texture *const texture = TB_LIST_ENTRY(source, tb_texture, source);
    if (texture->compressed)
    {
        return tb_texture_blocks_upload(target.device, texture->source.texture, texture->content,
                                        texture->pixels, error);
    }
    return tb_texture_upload(target, texture, texture->content, texture->cube ? 6u : 1u,
                             texture->pixels, error);
}

static tb_rhi_format tb_texture_format(tb_texture_content content)
{
    switch (content)
    {
    case TB_TEXTURE_COLOR:
        return TB_RHI_FORMAT_R8G8B8A8_SRGB;
    case TB_TEXTURE_LIGHT:
        return TB_RHI_FORMAT_R16G16B16A16_FLOAT;
    case TB_TEXTURE_DATA:
    case TB_TEXTURE_NORMAL:
        break;
    }
    return TB_RHI_FORMAT_R8G8B8A8_UNORM;
}

/* Halve an image until neither side is over `most`: the pixels, to free, with `desc`'s
 * size theirs; NULL, and nothing changed, for one that is small enough. */
static uint8_t *tb_texture_shrink(tb_texture_desc *desc, const uint8_t *pixels, uint32_t most)
{
    uint8_t *made = NULL;

    while (desc->width > most || desc->height > most)
    {
        const tb_texture_level from = {made != NULL ? made : pixels, (size_t)desc->width * 4u,
                                       desc->width, desc->height};
        const uint32_t width = tb_rhi_mip_size(desc->width, 1);
        const uint32_t height = tb_rhi_mip_size(desc->height, 1);
        uint8_t *const next = (uint8_t *)tb_malloc((size_t)width * height * 4u);
        tb_texture_shrink_rows(&from, desc->content, next, (size_t)width * 4u, 0, height);
        tb_free(made);
        made = next;
        desc->width = width;
        desc->height = height;
    }
    return made;
}

/* Make a texture of `layers` square or flat images, as a 2D texture or a
 * cube, from pixels laid out one layer after another. */
static tb_texture *tb_texture_make(tb_renderer *renderer, const tb_texture_desc *desc,
                                   tb_rhi_texture_kind kind, uint32_t layers, const uint8_t *pixels,
                                   size_t size)
{
    tb_texture *texture = NULL;
    tb_rhi_texture_desc made = TB_ZERO;
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    TB_ASSERT(renderer != NULL && desc != NULL && pixels != NULL);
    const size_t texel = tb_texture_texel_bytes(desc->content);
    const bool light = desc->content == TB_TEXTURE_LIGHT;
    TB_ASSERT_MSG(desc->width > 0 && desc->height > 0 &&
                      desc->width <= renderer->info.max_texture_size &&
                      desc->height <= renderer->info.max_texture_size,
                  "a texture of a size the device makes");
    TB_ASSERT_MSG((size_t)desc->width * desc->height <= SIZE_MAX / texel / layers &&
                      size == (size_t)desc->width * desc->height * texel * layers,
                  "width * height pixels of the content's size for each layer");
    texture = (tb_texture *)tb_calloc(1, sizeof(*texture));
    texture->owned = true;
    texture->cube = kind == TB_RHI_TEXTURE_CUBE;
    texture->width = desc->width;
    texture->height = desc->height;
    texture->compressed = tb_texture_blocks_fit(renderer, desc);
    texture->content = desc->content;
    /* The levels of light and of blocks are made on the CPU, whatever the device does. */
    const bool on_cpu = light || texture->compressed;
    texture->mips = desc->no_mipmaps || (!on_cpu && !tb_texture_can_make_mips(renderer))
                        ? 1u
                        : tb_rhi_mip_count(desc->width, desc->height);
    made.kind = kind;
    made.format = texture->compressed ? tb_texture_blocks_format(desc->content)
                                      : tb_texture_format(desc->content);
    made.width = desc->width;
    made.height = desc->height;
    made.layers = layers;
    made.mips = texture->mips;
    made.usage =
        TB_RHI_TEXTURE_SAMPLED | (texture->mips > 1 && !on_cpu ? TB_RHI_TEXTURE_STORAGE : 0u);
    made.name = desc->name != NULL ? desc->name : "texture";
    if (tb_rhi_texture_create(renderer->device, &made, &texture->source.texture, &error) !=
        TB_RHI_OK)
    {
        tb_fatal("renderer: no memory for a texture: %s", error.message);
    }
    texture->index = tb_rhi_texture_index(renderer->device, texture->source.texture);
    if (texture->compressed)
    {
        texture->pixels = tb_texture_blocks_make(desc, texture->mips, layers, pixels);
    }
    else
    {
        texture->pixels = (uint8_t *)tb_malloc(size);
        memcpy(texture->pixels, pixels, size);
    }
    texture->source.mipmapped = texture->mips > 1 && !on_cpu;
    texture->source.upload = tb_texture_restore;
    if (tb_texture_restore(
            TB_LITERAL(tb_renderer_upload_target){renderer->device, renderer->mip_pipeline},
            &texture->source, &error) != TB_RHI_OK)
    {
        tb_fatal("renderer: no memory for a texture's pixels: %s", error.message);
    }
    tb_list_push_back(&renderer->sources, &texture->source.link);
    return texture;
}

tb_texture *tb_texture_create(tb_renderer *renderer, const tb_texture_desc *desc,
                              const uint8_t *pixels, size_t size)
{
    tb_texture_desc fitted = {0};
    tb_texture *texture = NULL;
    uint8_t *smaller = NULL;

    TB_ASSERT(renderer != NULL && desc != NULL && pixels != NULL);
    const uint32_t most = renderer->quality_asked.texture_side;
    if (most == 0 || desc->no_mipmaps || desc->content == TB_TEXTURE_LIGHT)
    {
        return tb_texture_make(renderer, desc, TB_RHI_TEXTURE_2D, 1, pixels, size);
    }
    TB_ASSERT_MSG(size == (size_t)desc->width * desc->height * 4u,
                  "width * height pixels of 4 bytes");
    fitted = *desc;
    smaller = tb_texture_shrink(&fitted, pixels, most);
    texture =
        tb_texture_make(renderer, &fitted, TB_RHI_TEXTURE_2D, 1, smaller != NULL ? smaller : pixels,
                        (size_t)fitted.width * fitted.height * 4u);
    tb_free(smaller);
    return texture;
}

tb_texture *tb_texture_create_cube(tb_renderer *renderer, const tb_texture_desc *desc,
                                   const uint8_t *pixels, size_t size)
{
    TB_ASSERT(desc != NULL);
    TB_ASSERT_MSG(desc->width == desc->height, "a cube's faces are square");
    return tb_texture_make(renderer, desc, TB_RHI_TEXTURE_CUBE, 6, pixels, size);
}

tb_texture *tb_texture_from_rhi(tb_renderer *renderer, tb_rhi_texture texture)
{
    tb_rhi_texture_desc desc = TB_ZERO;
    tb_texture *made = NULL;

    TB_ASSERT(renderer != NULL);
    tb_rhi_texture_desc_of(renderer->device, texture, &desc);
    TB_ASSERT_MSG((desc.usage & TB_RHI_TEXTURE_SAMPLED) != 0, "a texture shaders sample");
    made = (tb_texture *)tb_calloc(1, sizeof(*made));
    made->source.texture = texture;
    made->width = desc.width;
    made->height = desc.height;
    made->mips = desc.mips;
    made->cube = desc.kind == TB_RHI_TEXTURE_CUBE;
    made->index = tb_rhi_texture_index(renderer->device, texture);
    return made;
}

void tb_texture_destroy(tb_renderer *renderer, tb_texture *texture)
{
    TB_ASSERT(renderer != NULL);
    if (texture == NULL)
    {
        return;
    }
    if (texture->owned)
    {
        tb_list_remove(&texture->source.link);
        tb_free(texture->pixels);
        tb_rhi_texture_destroy(renderer->device, texture->source.texture);
    }
    tb_free(texture);
}

tb_rhi_texture tb_texture_rhi(const tb_texture *texture)
{
    return texture->source.texture;
}

uint32_t tb_texture_bindless_index(const tb_texture *texture)
{
    return texture->index;
}

bool tb_texture_is_borrowed(const tb_texture *texture)
{
    return !texture->owned;
}

bool tb_texture_is_compressed(const tb_texture *texture)
{
    TB_ASSERT(texture != NULL);
    return texture->compressed;
}

bool tb_texture_is_cube(const tb_texture *texture)
{
    return texture->cube;
}

void tb_texture_size(const tb_texture *texture, uint32_t *width, uint32_t *height, uint32_t *mips)
{
    TB_ASSERT(texture != NULL && width != NULL && height != NULL);
    *width = texture->width;
    *height = texture->height;
    if (mips != NULL)
    {
        *mips = texture->mips;
    }
}

/* ---------------------------------------------------------------------------
 * Materials.
 * ------------------------------------------------------------------------- */

static uint32_t tb_material_index(const tb_texture *texture, const tb_texture *otherwise)
{
    return texture != NULL ? texture->index : otherwise->index;
}

tb_material *tb_material_create(tb_renderer *renderer, const tb_material_desc *desc)
{
    tb_material *material = NULL;

    TB_ASSERT(renderer != NULL && desc != NULL);
    material = (tb_material *)tb_calloc(1, sizeof(*material));
    material->base_color = tb_material_index(desc->base_color, renderer->material_white);
    if (desc->base_color != NULL)
    {
        const tb_texture *const base = desc->base_color;
        material->base_color_side =
            (float)(base->width > base->height ? base->width : base->height);
    }
    material->normal = tb_material_index(desc->normal, renderer->material_flat);
    material->metallic_roughness =
        tb_material_index(desc->metallic_roughness, renderer->material_white);
    material->base_color_factor = desc->base_color_factor;
    material->normal_scale = desc->normal_scale;
    material->roughness = desc->roughness;
    material->metallic = desc->metallic;
    material->uv_scale = desc->uv_scale;
    material->uv_offset = desc->uv_offset;
    material->occlusion = tb_material_index(desc->occlusion, renderer->material_white);
    material->occlusion_strength = desc->occlusion_strength;
    material->emissive = tb_material_index(desc->emissive, renderer->material_white);
    material->emissive_factor = desc->emissive_factor;
    material->alpha_cutoff = desc->alpha_cutoff;
    material->double_sided = desc->double_sided;
    material->unlit = desc->unlit;
    material->no_decals = desc->no_decals;
    material->blended = desc->blended;
    material->transmission = desc->transmission;
    material->index_of_refraction = desc->index_of_refraction;
    material->thickness = desc->thickness;
    material->attenuation_color = desc->attenuation_color;
    material->attenuation_distance = desc->attenuation_distance;
    material->detail_normal = tb_material_index(desc->detail_normal, renderer->material_flat);
    material->detailed = desc->detail_normal != NULL;
    material->detail_normal_scale = desc->detail_normal_scale;
    material->detail_uv_scale = desc->detail_uv_scale;
    material->detail_uv_offset = desc->detail_uv_offset;
    return material;
}

void tb_material_set_offsets(tb_material *material, tb_vec2 uv_offset, tb_vec2 detail_uv_offset)
{
    TB_ASSERT(material != NULL);
    material->uv_offset = uv_offset;
    material->detail_uv_offset = detail_uv_offset;
}

void tb_material_destroy(tb_renderer *renderer, tb_material *material)
{
    TB_ASSERT(renderer != NULL);
    tb_free(material);
}

bool tb_material_cutout(const tb_material *material, uint32_t *texture, tb_vec4 *uv, float *cutoff)
{
    if (material == NULL || material->alpha_cutoff <= 0.0f)
    {
        return false;
    }
    *texture = material->base_color;
    *uv = TB_LITERAL(tb_vec4){material->uv_scale.x, material->uv_scale.y, material->uv_offset.x,
                              material->uv_offset.y};
    *cutoff = material->alpha_cutoff;
    return true;
}

tb_renderer_draw tb_renderer_material_draw(const tb_mesh *mesh, tb_mat4 transform,
                                           const tb_material *material)
{
    return TB_LITERAL(tb_renderer_draw){.mesh = mesh,
                                        .material = material,
                                        .transform = transform,
                                        .color = material->base_color_factor,
                                        .shading = material->unlit ? TB_MESH_FLAT : TB_MESH_LIT};
}

void tb_renderer_draw_mesh_material(tb_renderer *renderer, const tb_mesh *mesh, tb_mat4 transform,
                                    const tb_material *material)
{
    tb_renderer_draw draw = {0};

    TB_ASSERT(renderer != NULL && mesh != NULL && material != NULL);
    draw = tb_renderer_material_draw(mesh, transform, material);
    tb_renderer_add_draw(renderer, &draw);
}

bool tb_material_is_transparent(const tb_material *material)
{
    return material != NULL && (material->blended || material->transmission > 0.0f);
}

bool tb_material_is_transmissive(const tb_material *material)
{
    return material != NULL && material->transmission > 0.0f;
}

bool tb_material_is_glossy(const tb_material *material)
{
    return tb_material_is_transparent(material) && !material->unlit &&
           material->roughness < TB_TRANSPARENT_ROUGHEST;
}

bool tb_material_is_cut_out(const tb_material *material)
{
    return material->alpha_cutoff > 0.0f;
}

tb_ray_record tb_renderer_material_record(const tb_renderer *renderer, const tb_renderer_draw *draw)
{
    const tb_material *const material = draw->material;
    tb_ray_record record = {.flags = draw->shading == TB_MESH_LIT ? 1u : 0u,
                            .base_color = renderer->material_white->index,
                            .metallic_roughness = renderer->material_white->index,
                            .emissive = renderer->material_white->index,
                            .sampler =
                                tb_rhi_sampler_index(renderer->device, renderer->material_sampler),
                            .color = draw->color,
                            .surface = {1.0f, 0.0f, 0.0f, 0.0f},
                            .uv = {1.0f, 1.0f, 0.0f, 0.0f}};

    if (material == NULL)
    {
        return record;
    }
    record.base_color = material->base_color;
    record.metallic_roughness = material->metallic_roughness;
    record.emissive = material->emissive;
    record.surface = TB_LITERAL(tb_vec4){material->roughness, material->metallic,
                                         material->base_color_side, 0.0f};
    record.uv = TB_LITERAL(tb_vec4){material->uv_scale.x, material->uv_scale.y,
                                    material->uv_offset.x, material->uv_offset.y};
    record.emissive_factor =
        TB_LITERAL(tb_vec4){material->emissive_factor.x, material->emissive_factor.y,
                            material->emissive_factor.z, material->alpha_cutoff};
    return record;
}

tb_decal_look tb_material_decal_look(const tb_material *material)
{
    return TB_LITERAL(tb_decal_look){
        .base_color = material->base_color,
        .normal = material->normal,
        .metallic_roughness = material->metallic_roughness,
        .emissive = material->emissive,
        .color = material->base_color_factor,
        .roughness = material->roughness,
        .metallic = material->metallic,
        .normal_scale = material->normal_scale,
        .uv = {material->uv_scale.x, material->uv_scale.y, material->uv_offset.x,
               material->uv_offset.y},
        .emissive_color = {material->emissive_factor.x, material->emissive_factor.y,
                           material->emissive_factor.z, material->alpha_cutoff}};
}

bool tb_transform_mirrors(const tb_mat4 *transform)
{
    const tb_vec4 *const columns = transform->columns;
    const tb_vec3 x = {columns[0].x, columns[0].y, columns[0].z};
    const tb_vec3 y = {columns[1].x, columns[1].y, columns[1].z};
    const tb_vec3 z = {columns[2].x, columns[2].y, columns[2].z};

    return tb_vec3_dot(tb_vec3_cross(x, y), z) < 0.0f;
}

tb_rhi_pipeline tb_renderer_material_pipeline(const tb_renderer *renderer,
                                              const tb_renderer_draw *draw)
{
    const tb_material *const material = draw->material;
    const bool two_sided = material != NULL && material->double_sided;
    const bool cut_out = material != NULL && material->alpha_cutoff > 0.0f;

    if (cut_out || (!two_sided && tb_transform_mirrors(&draw->transform)))
    {
        return renderer->masked_pipeline;
    }
    return two_sided ? renderer->two_sided_pipeline : renderer->material_pipeline;
}

bool tb_material_is_double_sided(const tb_material *material)
{
    return material != NULL && material->double_sided;
}

uint64_t tb_renderer_material_upload(tb_renderer *renderer, const tb_renderer_draw *draw,
                                     const tb_renderer_view *view, uint64_t list)
{
    const tb_material *const material = draw->material;
    const float lit = draw->shading == TB_MESH_LIT ? 1.0f : 0.0f;
    tb_material_constants constants = TB_ZERO;

    constants.clip = view->clip;
    constants.previous = view->previous_clip;
    constants.instances[0] =
        tb_rhi_buffer_index(renderer->device, renderer->frames[renderer->slot].upload);
    constants.instances[1] = (uint32_t)list;
    constants.extra =
        TB_LITERAL(tb_vec4){0.0f, view->jitter.x, view->jitter.y, tb_renderer_mip_bias(renderer)};
    constants.color = draw->color;
    constants.textures[3] = tb_rhi_sampler_index(renderer->device, renderer->material_sampler);
    constants.more[0] = renderer->material_white->index;
    constants.more[1] = renderer->material_white->index;
    if (tb_transform_mirrors(&draw->transform))
    {
        constants.more[2] |= TB_MATERIAL_FLAG_MIRRORED;
    }
    if (material == NULL)
    {
        /* A color is drawn as a material of it with no textures would be:
         * rough, and not metal. */
        constants.surface = TB_LITERAL(tb_vec4){1.0f, 0.0f, 1.0f, lit};
        constants.more[3] = renderer->material_flat->index;
        constants.through.y = TB_MATERIAL_INDEX_OF_REFRACTION;
        constants.uv = TB_LITERAL(tb_vec4){1.0f, 1.0f, 0.0f, 0.0f};
        constants.textures[0] = renderer->material_white->index;
        constants.textures[1] = renderer->material_flat->index;
        constants.textures[2] = renderer->material_white->index;
        return tb_renderer_upload(renderer, &constants, sizeof(constants),
                                  TB_RHI_CONSTANT_ALIGNMENT);
    }
    constants.surface =
        TB_LITERAL(tb_vec4){material->roughness, material->metallic, material->normal_scale, lit};
    constants.uv = TB_LITERAL(tb_vec4){material->uv_scale.x, material->uv_scale.y,
                                       material->uv_offset.x, material->uv_offset.y};
    constants.emissive =
        TB_LITERAL(tb_vec4){material->emissive_factor.x, material->emissive_factor.y,
                            material->emissive_factor.z, material->alpha_cutoff};
    constants.extra.x = material->occlusion_strength;
    constants.more[0] = material->occlusion;
    constants.more[1] = material->emissive;
    if (material->double_sided)
    {
        constants.more[2] |= TB_MATERIAL_FLAG_TWO_SIDED;
    }
    constants.more[2] |= material->blended ? TB_MATERIAL_FLAG_BLENDED : 0u;
    constants.more[2] |= material->no_decals ? TB_MATERIAL_FLAG_NO_DECALS : 0u;
    constants.more[2] |= material->detailed ? TB_MATERIAL_FLAG_DETAILED : 0u;
    constants.more[3] = material->detail_normal;
    constants.through = TB_LITERAL(tb_vec4){material->transmission, material->index_of_refraction,
                                            material->thickness, material->attenuation_distance};
    constants.attenuation =
        TB_LITERAL(tb_vec4){material->attenuation_color.x, material->attenuation_color.y,
                            material->attenuation_color.z, material->detail_normal_scale};
    constants.detail_uv =
        TB_LITERAL(tb_vec4){material->detail_uv_scale.x, material->detail_uv_scale.y,
                            material->detail_uv_offset.x, material->detail_uv_offset.y};
    constants.textures[0] = material->base_color;
    constants.textures[1] = material->normal;
    constants.textures[2] = material->metallic_roughness;
    return tb_renderer_upload(renderer, &constants, sizeof(constants), TB_RHI_CONSTANT_ALIGNMENT);
}

/* ---------------------------------------------------------------------------
 * The renderer's part.
 * ------------------------------------------------------------------------- */

bool tb_renderer_anisotropy_offered(uint32_t anisotropy)
{
    return anisotropy >= 1 && anisotropy <= TB_MATERIAL_MAX_ANISOTROPY &&
           (anisotropy & (anisotropy - 1u)) == 0;
}

/* The anisotropy a renderer's options ask for, which tb_renderer_create()
 * checked: 0 is the setting's default. */
static uint32_t tb_material_anisotropy(uint32_t asked)
{
    if (asked == 0)
    {
        return TB_MATERIAL_DEFAULT_ANISOTROPY;
    }
    return asked;
}

static tb_rhi_result tb_material_sampler_create(tb_renderer *renderer, uint32_t anisotropy,
                                                tb_rhi_error *error)
{
    tb_rhi_result result = tb_rhi_sampler_create(
        renderer->device,
        TB_TEMPORARY(tb_rhi_sampler_desc, .anisotropy = anisotropy, .name = "materials"),
        &renderer->material_sampler, error);

    renderer->anisotropy = anisotropy;
    renderer->anisotropy_wanted = anisotropy;
    return result;
}

void tb_material_vertex_layout(tb_rhi_graphics_pipeline_desc *desc)
{
    static const tb_rhi_vertex_attribute attributes[4] = {
        {.semantic = "POSITION", .format = TB_RHI_FORMAT_R32G32B32_FLOAT},
        {.semantic = "NORMAL", .format = TB_RHI_FORMAT_R32G32B32_FLOAT, .offset = 12},
        {.semantic = "TEXCOORD", .format = TB_RHI_FORMAT_R32G32_FLOAT, .offset = 24},
        /* Where the vertex was in the last frame, from vertices of its own. */
        {.semantic = "PREVIOUS", .format = TB_RHI_FORMAT_R32G32B32_FLOAT, .buffer = 1}};

    desc->attributes = attributes;
    desc->attribute_count = 4;
    desc->buffers[0] = TB_LITERAL(tb_rhi_vertex_buffer_layout){.stride = sizeof(tb_mesh_vertex)};
    desc->buffers[1] = desc->buffers[0];
    desc->buffer_count = 2;
}

static tb_rhi_result tb_material_pipelines(tb_renderer *renderer, tb_rhi_error *error)
{
    tb_rhi_graphics_pipeline_desc desc = TB_ZERO;
    tb_rhi_result result = TB_RHI_OK;

    tb_material_vertex_layout(&desc);
    desc.cull = TB_RHI_CULL_BACK;
    desc.depth_test = true;
    desc.depth_write = true;
    desc.depth_compare = TB_RHI_COMPARE_GREATER;
    desc.colors[0] = TB_RENDERER_BASE_COLOR_FORMAT;
    desc.colors[1] = TB_RENDERER_NORMAL_FORMAT;
    desc.colors[2] = TB_RENDERER_SURFACE_FORMAT;
    desc.colors[3] = TB_RENDERER_EMISSIVE_FORMAT;
    desc.colors[TB_RENDERER_GBUFFER_MOTION] = TB_RENDERER_MOTION_FORMAT;
    desc.color_count = TB_RENDERER_GBUFFER_TARGETS;
    desc.depth = TB_RENDERER_DEPTH_FORMAT;
    desc.name = "material";
    result = tb_renderer_pipeline(renderer, "/Engine/Private/Material.hlsl", NULL, &desc,
                                  &renderer->material_pipeline, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    desc.cull = TB_RHI_CULL_NONE;
    desc.name = "material, two-sided";
    result = tb_renderer_pipeline(renderer, "/Engine/Private/Material.hlsl", NULL, &desc,
                                  &renderer->two_sided_pipeline, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    desc.name = "material, masked";
    result = tb_renderer_pipeline_of(renderer, "/Engine/Private/Material.hlsl", NULL,
                                     "MainMaskedPS", &desc, &renderer->masked_pipeline, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    return tb_renderer_create_mip_pipeline(renderer, error);
}

tb_rhi_result tb_renderer_create_library_mip_pipeline(tb_rhi_device *device,
                                                      const struct tb_shader_library *library,
                                                      tb_rhi_pipeline *pipeline,
                                                      tb_rhi_error *error)
{
    tb_rhi_shader mip = {0};
    tb_rhi_result result =
        tb_renderer_library_shader(device, library, "/Engine/Private/GenerateMips.hlsl", "MainCS",
                                   TB_RHI_STAGE_COMPUTE, &mip, error);
    if (result == TB_RHI_OK)
    {
        result = tb_rhi_compute_pipeline_create(
            device,
            TB_TEMPORARY(tb_rhi_compute_pipeline_desc, .compute = mip, .name = "generate mips"),
            pipeline, error);
    }
    tb_rhi_shader_destroy(device, mip);
    return result;
}

tb_rhi_result tb_renderer_create_mip_pipeline(tb_renderer *renderer, tb_rhi_error *error)
{
    if ((renderer->info.features & TB_RHI_FEATURE_RASTER_ONLY) != 0)
    {
        return TB_RHI_OK;
    }
    tb_rhi_shader mip = {0};
    tb_rhi_result result = tb_renderer_shader(renderer, "/Engine/Private/GenerateMips.hlsl", NULL,
                                              "MainCS", TB_RHI_STAGE_COMPUTE, &mip, error);
    if (result == TB_RHI_OK)
    {
        result = tb_rhi_compute_pipeline_create(
            renderer->device,
            TB_TEMPORARY(tb_rhi_compute_pipeline_desc, .compute = mip, .name = "generate mips"),
            &renderer->mip_pipeline, error);
    }
    tb_rhi_shader_destroy(renderer->device, mip);
    if (result == TB_RHI_UNAVAILABLE)
    {
        /* coverage-off: WARP and the GPUs the tests run on make mips */
        /* A device that cannot make mips on the GPU draws textures of one
         * level, as it says. */
        if (renderer->log != NULL)
        {
            (void)tb_log_warning(renderer->log, "textures have one level: %s", error->message);
        }
        return TB_RHI_OK;
        /* coverage-on */
    }
    return result;
}

tb_rhi_result tb_renderer_materials_create(tb_renderer *renderer, uint32_t anisotropy,
                                           tb_rhi_error *error)
{
    static const uint8_t white[4] = {UINT8_MAX, UINT8_MAX, UINT8_MAX, UINT8_MAX};
    /* A normal straight out of the surface. */
    static const uint8_t flat[4] = {128, 128, UINT8_MAX, UINT8_MAX};
    tb_rhi_result result =
        tb_material_sampler_create(renderer, tb_material_anisotropy(anisotropy), error);

    if (result != TB_RHI_OK)
    {
        return result;
    }
    if ((renderer->info.features & TB_RHI_FEATURE_HEAP_INDICES) != 0)
    {
        /* Materials reach their textures by index; without, a material
         * draws in its base color factor alone. */
        result = tb_material_pipelines(renderer, error);
        if (result != TB_RHI_OK)
        {
            return result;
        }
    }
    renderer->material_white =
        tb_texture_create(renderer,
                          TB_TEMPORARY(tb_texture_desc, .width = 1, .height = 1,
                                       .content = TB_TEXTURE_DATA, .name = "material white"),
                          white, sizeof(white));
    renderer->material_flat =
        tb_texture_create(renderer,
                          TB_TEMPORARY(tb_texture_desc, .width = 1, .height = 1,
                                       .content = TB_TEXTURE_NORMAL, .name = "material flat"),
                          flat, sizeof(flat));
    return TB_RHI_OK;
}

void tb_renderer_materials_destroy(tb_renderer *renderer)
{
    tb_texture_destroy(renderer, renderer->material_white);
    tb_texture_destroy(renderer, renderer->material_flat);
    renderer->material_white = NULL;
    renderer->material_flat = NULL;
    tb_rhi_pipeline_destroy(renderer->device, renderer->material_pipeline);
    tb_rhi_pipeline_destroy(renderer->device, renderer->two_sided_pipeline);
    tb_rhi_pipeline_destroy(renderer->device, renderer->masked_pipeline);
    tb_rhi_pipeline_destroy(renderer->device, renderer->mip_pipeline);
    tb_rhi_sampler_destroy(renderer->device, renderer->material_sampler);
}

void tb_renderer_set_anisotropy(tb_renderer *renderer, uint32_t anisotropy)
{
    TB_ASSERT(renderer != NULL);
    const bool offered = tb_renderer_anisotropy_offered(anisotropy);
    TB_ASSERT_MSG(offered, "an anisotropy of 1, 2, 4, 8 or 16");
    (void)offered;
    renderer->anisotropy_wanted = anisotropy;
}

void tb_renderer_materials_begin_frame(tb_renderer *renderer)
{
    tb_rhi_error error = TB_RHI_ERROR_INIT;

    if (renderer->anisotropy_wanted == renderer->anisotropy)
    {
        return;
    }
    /* The frames before were submitted with the old sampler, which goes
     * once the GPU has finished them. */
    tb_rhi_sampler_destroy(renderer->device, renderer->material_sampler);
    if (tb_material_sampler_create(renderer, renderer->anisotropy_wanted, &error) != TB_RHI_OK)
    {
        tb_fatal("renderer: no sampler for materials: %s", error.message);
    }
}
