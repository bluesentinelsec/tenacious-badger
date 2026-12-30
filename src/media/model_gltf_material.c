/* A glTF file's images and materials. A texture of the file is an image and a
 * sampler; a model keeps the image, since the engine samples every material
 * alike: repeating, trilinear and anisotropic. */
#include "badger/fmt.h"
#include "model_internal.h"

#include <math.h>
#include <string.h>

/* The wrap mode a sampler has unless it says, by OpenGL's number: repeat. */
#define TB_GLTF_REPEAT 10497u

/* The transform of a material's textures: the first there is, base color
 * first, is the material's. */
typedef struct tb_gltf_transform
{
    tb_vec2 scale;
    tb_vec2 offset;
} tb_gltf_transform;

/* ---------------------------------------------------------------------------
 * Images.
 * ------------------------------------------------------------------------- */

static tb_model_result tb_gltf_result_of_bitmap(tb_bitmap_result result)
{
    if (result == TB_BITMAP_NO_MEMORY)
    {
        return TB_MODEL_NO_MEMORY;
    }
    if (result == TB_BITMAP_TOO_LARGE)
    {
        return TB_MODEL_TOO_LARGE;
    }
    if (result == TB_BITMAP_UNKNOWN_FORMAT || result == TB_BITMAP_UNSUPPORTED)
    {
        return TB_MODEL_UNSUPPORTED;
    }
    return TB_MODEL_MALFORMED;
}

static tb_model_result tb_gltf_read_image(tb_gltf *gltf, const tb_json_value *image, size_t index,
                                          tb_model_image *made)
{
    const tb_json_value *const uri = tb_gltf_get(image, "uri");
    const uint8_t *bytes = NULL;
    size_t length = 0;
    uint32_t view = TB_MODEL_NONE;
    tb_bitmap_error why = TB_ZERO;

    made->name = tb_gltf_name(gltf, image);
    if (made->name == NULL)
    {
        return tb_gltf_no_memory(gltf);
    }
    if (uri != NULL)
    {
        const tb_model_result read = tb_gltf_read_uri(gltf, "images", index, uri, &bytes, &length);
        if (read != TB_MODEL_OK)
        {
            return read;
        }
    }
    else if (tb_gltf_index(image, "bufferView", gltf->view_count, &view) && view != TB_MODEL_NONE)
    {
        bytes = gltf->views[view].bytes;
        length = gltf->views[view].length;
    }
    else
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "images", index, "it has no bytes");
    }
    const tb_bitmap_result decoded = tb_bitmap_decode(bytes, length, NULL, &gltf->model->allocator,
                                                      &gltf->model->bitmaps[index], &why);
    if (decoded != TB_BITMAP_OK)
    {
        return tb_gltf_fail(gltf, tb_gltf_result_of_bitmap(decoded), "images", index, why.message);
    }
    made->bitmap = gltf->model->bitmaps[index];
    return TB_MODEL_OK;
}

tb_model_result tb_gltf_read_images(tb_gltf *gltf)
{
    size_t count = 0;
    const tb_json_value *const images = tb_gltf_array(gltf->root, "images", &count);

    if (gltf->no_images || count == 0)
    {
        return TB_MODEL_OK;
    }
    tb_model_image *const made =
        (tb_model_image *)tb_model_alloc(gltf->model, count, sizeof(*made));
    gltf->model->bitmaps =
        (tb_bitmap **)tb_model_alloc(gltf->model, count, sizeof(*gltf->model->bitmaps));
    if (made == NULL || gltf->model->bitmaps == NULL)
    {
        return tb_gltf_no_memory(gltf);
    }
    gltf->model->contents.images = made;
    gltf->model->contents.image_count = count;
    for (size_t index = 0; index < count; index++)
    {
        const tb_model_result result =
            tb_gltf_read_image(gltf, tb_json_at(images, index), index, &made[index]);
        if (result != TB_MODEL_OK)
        {
            return result;
        }
    }
    return TB_MODEL_OK;
}

/* ---------------------------------------------------------------------------
 * Materials.
 * ------------------------------------------------------------------------- */

/* Note a sampler that does not repeat. */
static void tb_gltf_check_sampler(tb_gltf *gltf, const tb_json_value *texture)
{
    size_t count = 0;
    uint32_t sampler = TB_MODEL_NONE;
    size_t wrap[2] = {TB_GLTF_REPEAT, TB_GLTF_REPEAT};
    const tb_json_value *const samplers = tb_gltf_array(gltf->root, "samplers", &count);

    if (!tb_gltf_index(texture, "sampler", count, &sampler) || sampler == TB_MODEL_NONE)
    {
        return;
    }
    (void)tb_gltf_size(tb_json_at(samplers, sampler), "wrapS", TB_GLTF_REPEAT, &wrap[0]);
    (void)tb_gltf_size(tb_json_at(samplers, sampler), "wrapT", TB_GLTF_REPEAT, &wrap[1]);
    if (wrap[0] != TB_GLTF_REPEAT || wrap[1] != TB_GLTF_REPEAT)
    {
        gltf->model->contents.left_out |= TB_MODEL_LEFT_OUT_TEXTURE_CLAMPING;
    }
}

/* A texture of a material: its image. `transform` is set by the first texture
 * that has one, when it is not NULL. */
static bool tb_gltf_read_texture(tb_gltf *gltf, const tb_json_value *object, const char *key,
                                 tb_gltf_transform *transform, uint32_t *image)
{
    const tb_json_value *const reference = tb_gltf_get(object, key);
    const tb_json_value *const moved =
        tb_gltf_get(tb_gltf_get(reference, "extensions"), "KHR_texture_transform");
    size_t texture_count = 0;
    size_t image_count = 0;
    size_t set = 0;
    uint32_t texture = TB_MODEL_NONE;
    float scale[2] = {1.0f, 1.0f};
    float offset[2] = {0.0f, 0.0f};
    float rotation = 0.0f;
    const tb_json_value *const textures = tb_gltf_array(gltf->root, "textures", &texture_count);

    *image = TB_MODEL_NONE;
    if (reference == NULL)
    {
        return true;
    }
    (void)tb_gltf_array(gltf->root, "images", &image_count);
    if (!tb_gltf_index(reference, "index", texture_count, &texture) || texture == TB_MODEL_NONE ||
        !tb_gltf_index(tb_json_at(textures, texture), "source", image_count, image) ||
        !tb_gltf_size(reference, "texCoord", 0, &set) ||
        !tb_gltf_size(moved, "texCoord", set, &set) || !tb_gltf_floats(moved, "scale", scale, 2) ||
        !tb_gltf_floats(moved, "offset", offset, 2) ||
        !tb_gltf_floats(moved, "rotation", &rotation, 1))
    {
        return false;
    }
    if (set != 0)
    {
        gltf->model->contents.left_out |= TB_MODEL_LEFT_OUT_TEXTURE_SETS;
    }
    if (rotation != 0.0f)
    {
        gltf->model->contents.left_out |= TB_MODEL_LEFT_OUT_TEXTURE_ROTATION;
    }
    tb_gltf_check_sampler(gltf, tb_json_at(textures, texture));
    if (moved != NULL && transform->scale.x == 0.0f && transform->scale.y == 0.0f)
    {
        transform->scale = TB_LITERAL(tb_vec2){scale[0], scale[1]};
        transform->offset = TB_LITERAL(tb_vec2){offset[0], offset[1]};
    }
    if (gltf->no_images)
    {
        *image = TB_MODEL_NONE;
    }
    return true;
}

/* glTF's material when a file gives none. */
static tb_model_material tb_gltf_default_material(void)
{
    const tb_model_material material = {.name = "",
                                        .base_color = TB_MODEL_NONE,
                                        .metallic_roughness = TB_MODEL_NONE,
                                        .normal = TB_MODEL_NONE,
                                        .occlusion = TB_MODEL_NONE,
                                        .emissive = TB_MODEL_NONE,
                                        .base_color_factor = {1.0f, 1.0f, 1.0f, 1.0f},
                                        .metallic = 1.0f,
                                        .roughness = 1.0f,
                                        .normal_scale = 1.0f,
                                        .occlusion_strength = 1.0f,
                                        .alpha_cutoff = 0.5f,
                                        .uv_scale = {1.0f, 1.0f},
                                        .index_of_refraction = 1.5f,
                                        .attenuation_color = {1.0f, 1.0f, 1.0f}};
    return material;
}

/* A material's factors. */
static bool tb_gltf_read_factors(const tb_json_value *material, tb_model_material *made)
{
    const tb_json_value *const surface = tb_gltf_get(material, "pbrMetallicRoughness");
    const tb_json_value *const strong =
        tb_gltf_get(tb_gltf_get(material, "extensions"), "KHR_materials_emissive_strength");
    float color[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    float emissive[3] = {0.0f, 0.0f, 0.0f};
    float strength = 1.0f;

    if (!tb_gltf_floats(surface, "baseColorFactor", color, 4) ||
        !tb_gltf_floats(surface, "metallicFactor", &made->metallic, 1) ||
        !tb_gltf_floats(surface, "roughnessFactor", &made->roughness, 1) ||
        !tb_gltf_floats(material, "emissiveFactor", emissive, 3) ||
        !tb_gltf_floats(strong, "emissiveStrength", &strength, 1) ||
        !tb_gltf_floats(material, "alphaCutoff", &made->alpha_cutoff, 1) ||
        !tb_gltf_floats(tb_gltf_get(material, "normalTexture"), "scale", &made->normal_scale, 1) ||
        !tb_gltf_floats(tb_gltf_get(material, "occlusionTexture"), "strength",
                        &made->occlusion_strength, 1))
    {
        return false;
    }
    made->base_color_factor = TB_LITERAL(tb_vec4){color[0], color[1], color[2], color[3]};
    made->emissive_factor =
        tb_vec3_scale(TB_LITERAL(tb_vec3){emissive[0], emissive[1], emissive[2]}, strength);
    return true;
}

/* How light goes through a material. Its textures are left out: the factors
 * then hold for all of it. */
static bool tb_gltf_read_transmission(tb_gltf *gltf, const tb_json_value *material,
                                      tb_model_material *made)
{
    const tb_json_value *const extensions = tb_gltf_get(material, "extensions");
    const tb_json_value *const through = tb_gltf_get(extensions, "KHR_materials_transmission");
    const tb_json_value *const volume = tb_gltf_get(extensions, "KHR_materials_volume");
    float color[3] = {1.0f, 1.0f, 1.0f};

    if (!tb_gltf_floats(through, "transmissionFactor", &made->transmission, 1) ||
        !tb_gltf_floats(tb_gltf_get(extensions, "KHR_materials_ior"), "ior",
                        &made->index_of_refraction, 1) ||
        !tb_gltf_floats(volume, "thicknessFactor", &made->thickness, 1) ||
        !tb_gltf_floats(volume, "attenuationDistance", &made->attenuation_distance, 1) ||
        !tb_gltf_floats(volume, "attenuationColor", color, 3))
    {
        return false;
    }
    made->attenuation_color = TB_LITERAL(tb_vec3){color[0], color[1], color[2]};
    if (tb_gltf_get(through, "transmissionTexture") != NULL ||
        tb_gltf_get(volume, "thicknessTexture") != NULL)
    {
        gltf->model->contents.left_out |= TB_MODEL_LEFT_OUT_TRANSMISSION_TEXTURES;
    }
    return true;
}

static tb_model_result tb_gltf_read_material(tb_gltf *gltf, const tb_json_value *material,
                                             size_t index, tb_model_material *made)
{
    const tb_json_value *const surface = tb_gltf_get(material, "pbrMetallicRoughness");
    tb_gltf_transform transform = TB_ZERO;

    *made = tb_gltf_default_material();
    made->name = tb_gltf_name(gltf, material);
    if (made->name == NULL)
    {
        return tb_gltf_no_memory(gltf);
    }
    if (!tb_gltf_read_factors(material, made) || !tb_gltf_read_transmission(gltf, material, made) ||
        !tb_gltf_read_texture(gltf, surface, "baseColorTexture", &transform, &made->base_color) ||
        !tb_gltf_read_texture(gltf, surface, "metallicRoughnessTexture", &transform,
                              &made->metallic_roughness) ||
        !tb_gltf_read_texture(gltf, material, "normalTexture", &transform, &made->normal) ||
        !tb_gltf_read_texture(gltf, material, "occlusionTexture", &transform, &made->occlusion) ||
        !tb_gltf_read_texture(gltf, material, "emissiveTexture", &transform, &made->emissive))
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "materials", index, "a broken member");
    }
    if (transform.scale.x != 0.0f || transform.scale.y != 0.0f)
    {
        made->uv_scale = transform.scale;
        made->uv_offset = transform.offset;
    }
    if (tb_gltf_is(material, "alphaMode", "MASK"))
    {
        made->alpha = TB_MODEL_ALPHA_MASK;
    }
    else if (tb_gltf_is(material, "alphaMode", "BLEND"))
    {
        made->alpha = TB_MODEL_ALPHA_BLEND;
    }
    made->double_sided = tb_gltf_flag(material, "doubleSided");
    made->unlit = tb_gltf_get(tb_gltf_get(material, "extensions"), "KHR_materials_unlit") != NULL;
    return TB_MODEL_OK;
}

tb_model_result tb_gltf_read_materials(tb_gltf *gltf)
{
    size_t count = 0;
    const tb_json_value *const materials = tb_gltf_array(gltf->root, "materials", &count);
    tb_model_material *const made =
        (tb_model_material *)tb_model_alloc(gltf->model, count + 1u, sizeof(*made));

    if (made == NULL)
    {
        return tb_gltf_no_memory(gltf);
    }
    gltf->model->contents.materials = made;
    gltf->model->contents.material_count = count + 1u;
    made[count] = tb_gltf_default_material();
    for (size_t index = 0; index < count; index++)
    {
        const tb_model_result result =
            tb_gltf_read_material(gltf, tb_json_at(materials, index), index, &made[index]);
        if (result != TB_MODEL_OK)
        {
            return result;
        }
    }
    return TB_MODEL_OK;
}
