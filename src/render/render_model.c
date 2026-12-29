/* Models on the GPU: the productivity layer over the model reader, the
 * animation module and the renderer's meshes and materials. Everything here
 * is written with their public functions, as a caller of the library would
 * write it. */
#include "badger/render_model.h"

#include "badger/assert.h"
#include "badger/bitmap.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/mesh_levels.h"
#include "badger/rhi.h"
#include "badger/skinning.h"

#include <string.h>

/* The ways an image is read: tb_texture_content's values. */
#define TB_RENDER_MODEL_READINGS 3u

/* A part of a mesh, made for how the nodes that show it place it. */
typedef struct tb_render_model_part
{
    tb_mesh *rigid;           /* for nodes without a skin; NULL when there are none */
    tb_skinned_mesh *skinned; /* for nodes with one; likewise */
    uint32_t material;
} tb_render_model_part;

struct tb_render_model
{
    tb_model *owned; /* what tb_render_model_load() read; NULL for a borrowed model */
    const tb_model *source;
    const tb_model_contents *contents;
    tb_texture **textures; /* by image, then by reading; NULL where none is */
    tb_material **materials;
    tb_render_model_part *parts; /* of every mesh, one mesh after another */
    size_t part_count;
    size_t *first_parts; /* by mesh, an index of `parts` */
    /* What a draw poses the model in, kept between draws. */
    tb_anim_transform *local;
    tb_mat4 *pose;
    tb_mat4 *joints; /* as many as the skin with the most has */
};

/* ---------------------------------------------------------------------------
 * Making.
 * ------------------------------------------------------------------------- */

/* The largest texture a renderer's device makes, on a side. */
static uint32_t tb_render_model_most_side(tb_renderer *renderer)
{
    tb_rhi_device_info info = {0};

    tb_rhi_device_info_of(tb_renderer_device(renderer), &info);
    return info.max_texture_size;
}

/* Whether the device can make all a model holds; else why not. */
static tb_model_result tb_render_model_check(tb_renderer *renderer,
                                             const tb_model_contents *contents,
                                             tb_model_error *error)
{
    const uint32_t most = tb_render_model_most_side(renderer);
    tb_model_error why = {.result = TB_MODEL_TOO_LARGE};

    for (size_t image = 0; image < contents->image_count; image++)
    {
        tb_bitmap_info info = {0};
        tb_bitmap_info_of(contents->images[image].bitmap, &info);
        if (info.width > most || info.height > most)
        {
            (void)tb_fmt_buffer(why.message, sizeof(why.message),
                                "images[%zu]: %u by %u pixels, over this device's %u a side", image,
                                info.width, info.height, most);
            goto failed;
        }
    }
    for (size_t node = 0; node < contents->node_count; node++)
    {
        const tb_model_node *const placed = &contents->nodes[node];
        if (placed->mesh == TB_MODEL_NONE || placed->skin == TB_MODEL_NONE)
        {
            continue;
        }
        const tb_model_mesh *const mesh = &contents->meshes[placed->mesh];
        for (size_t part = 0; part < mesh->primitive_count; part++)
        {
            if (mesh->primitives[part].vertex_count > TB_SKINNED_MESH_MAX_VERTICES)
            {
                (void)tb_fmt_buffer(why.message, sizeof(why.message),
                                    "meshes[%u]: a skinned part of %u vertices, over %u",
                                    placed->mesh, mesh->primitives[part].vertex_count,
                                    TB_SKINNED_MESH_MAX_VERTICES);
                goto failed;
            }
        }
    }
    return TB_MODEL_OK;

failed:
    if (error != NULL)
    {
        *error = why;
    }
    return why.result;
}

/* The texture of an image read one way, made when first asked for; NULL for
 * no image. */
static const tb_texture *tb_render_model_texture(tb_renderer *renderer, tb_render_model *model,
                                                 const tb_render_model_options *options,
                                                 uint32_t image, tb_texture_content content)
{
    if (image == TB_MODEL_NONE)
    {
        return NULL;
    }
    tb_texture **const slot =
        &model->textures[(size_t)image * TB_RENDER_MODEL_READINGS + (size_t)content];
    if (*slot != NULL)
    {
        return *slot;
    }
    const tb_model_image *const source = &model->contents->images[image];
    /* The model's bitmaps are RGBA8; a copy packs their rows. */
    tb_bitmap *const packed = tb_bitmap_convert(source->bitmap, TB_BITMAP_RGBA8, NULL);
    tb_bitmap_info info = {0};
    tb_bitmap_info_of(packed, &info);
    *slot =
        tb_texture_create(renderer,
                          &(tb_texture_desc){.width = info.width,
                                             .height = info.height,
                                             .content = content,
                                             .name = source->name,
                                             .compressed = !options->plain_textures,
                                             .jobs = options->jobs},
                          tb_bitmap_const_pixels(packed), (size_t)info.width * info.height * 4u);
    tb_bitmap_destroy(packed);
    return *slot;
}

/* The alpha a model's material is cut out below; 0 for a solid one. */
static float tb_render_model_cutoff(const tb_model_material *source)
{
    switch (source->alpha)
    {
    case TB_MODEL_ALPHA_MASK:
        return source->alpha_cutoff;
    case TB_MODEL_ALPHA_BLEND:
    case TB_MODEL_ALPHA_OPAQUE:
        break;
    }
    return 0.0f;
}

static tb_material *tb_render_model_material(tb_renderer *renderer, tb_render_model *model,
                                             const tb_model_material *source,
                                             const tb_render_model_options *options)
{
    tb_material_desc desc = TB_MATERIAL_DESC_INIT;

    desc.base_color =
        tb_render_model_texture(renderer, model, options, source->base_color, TB_TEXTURE_COLOR);
    desc.metallic_roughness = tb_render_model_texture(renderer, model, options,
                                                      source->metallic_roughness, TB_TEXTURE_DATA);
    desc.normal =
        tb_render_model_texture(renderer, model, options, source->normal, TB_TEXTURE_NORMAL);
    desc.occlusion =
        tb_render_model_texture(renderer, model, options, source->occlusion, TB_TEXTURE_DATA);
    desc.emissive =
        tb_render_model_texture(renderer, model, options, source->emissive, TB_TEXTURE_COLOR);
    desc.base_color_factor = source->base_color_factor;
    desc.emissive_factor = source->emissive_factor;
    desc.metallic = source->metallic;
    desc.roughness = source->roughness;
    desc.normal_scale = source->normal_scale;
    desc.occlusion_strength = source->occlusion_strength;
    desc.uv_scale = source->uv_scale;
    desc.uv_offset = source->uv_offset;
    desc.alpha_cutoff = tb_render_model_cutoff(source);
    desc.blended = source->alpha == TB_MODEL_ALPHA_BLEND;
    desc.transmission = source->transmission;
    desc.index_of_refraction = source->index_of_refraction;
    desc.thickness = source->thickness;
    desc.attenuation_color = source->attenuation_color;
    desc.attenuation_distance = source->attenuation_distance;
    desc.double_sided = source->double_sided;
    desc.unlit = source->unlit;
    desc.name = source->name;
    /* What moves would pass under the decals of the ground it is on. */
    desc.no_decals = model->contents->skin_count > 0 || model->contents->clip_count > 0;
    if (options->material != NULL)
    {
        options->material(options->context, source, &desc);
    }
    return tb_material_create(renderer, &desc);
}

static tb_mesh *tb_render_model_rigid(tb_renderer *renderer, const tb_model_primitive *source,
                                      bool full)
{
    tb_mesh_levels levels = TB_MESH_LEVELS_INIT;
    tb_mesh *mesh = NULL;
    tb_mesh_vertex *const vertices = tb_calloc(source->vertex_count, sizeof(*vertices));

    for (size_t index = 0; index < source->vertex_count; index++)
    {
        vertices[index] = (tb_mesh_vertex){.position = source->positions[index],
                                           .normal = source->normals[index],
                                           .uv = source->uvs[index]};
    }
    if (full)
    {
        mesh = tb_mesh_create(renderer, vertices, source->vertex_count, source->indices,
                              source->index_count);
    }
    else
    {
        tb_mesh_levels_make(vertices, source->vertex_count, source->indices, source->index_count,
                            &levels);
        mesh = tb_mesh_create_levels(renderer, vertices, source->vertex_count, levels.levels,
                                     levels.count);
        tb_mesh_levels_release(&levels);
    }
    tb_free(vertices);
    return mesh;
}

static tb_skinned_mesh *tb_render_model_skinned(tb_renderer *renderer,
                                                const tb_model_primitive *source)
{
    tb_skinned_vertex *const vertices = tb_calloc(source->vertex_count, sizeof(*vertices));

    for (size_t index = 0; index < source->vertex_count; index++)
    {
        vertices[index] = (tb_skinned_vertex){.position = source->positions[index],
                                              .normal = source->normals[index],
                                              .uv = source->uvs[index]};
        memcpy(vertices[index].joints, source->joints[index], sizeof(vertices[index].joints));
        memcpy(vertices[index].weights, source->weights[index], sizeof(vertices[index].weights));
    }
    tb_skinned_mesh *const mesh = tb_skinned_mesh_create(renderer, vertices, source->vertex_count,
                                                         source->indices, source->index_count);
    tb_free(vertices);
    return mesh;
}

/* Whether a node that is shown places a part by a skin. A part without
 * joints is placed by its node, whatever skin the node names. */
static bool tb_render_model_is_skinned(const tb_model_node *node, const tb_model_primitive *part)
{
    return node->skin != TB_MODEL_NONE && part->joints != NULL;
}

static void tb_render_model_make_parts(tb_renderer *renderer, tb_render_model *model,
                                       bool full_meshes)
{
    const tb_model_contents *const contents = model->contents;

    model->first_parts = tb_calloc(contents->mesh_count + 1u, sizeof(*model->first_parts));
    for (size_t mesh = 0; mesh < contents->mesh_count; mesh++)
    {
        model->first_parts[mesh] = model->part_count;
        model->part_count += contents->meshes[mesh].primitive_count;
    }
    model->parts = tb_calloc(model->part_count + 1u, sizeof(*model->parts));
    for (size_t index = 0; index < contents->node_count; index++)
    {
        const tb_model_node *const node = &contents->nodes[index];
        if (!node->shown || node->mesh == TB_MODEL_NONE)
        {
            continue;
        }
        const tb_model_mesh *const mesh = &contents->meshes[node->mesh];
        for (size_t part = 0; part < mesh->primitive_count; part++)
        {
            const tb_model_primitive *const source = &mesh->primitives[part];
            tb_render_model_part *const made = &model->parts[model->first_parts[node->mesh] + part];
            made->material = source->material;
            if (tb_render_model_is_skinned(node, source))
            {
                made->skinned = made->skinned != NULL ? made->skinned
                                                      : tb_render_model_skinned(renderer, source);
                continue;
            }
            made->rigid = made->rigid != NULL
                              ? made->rigid
                              : tb_render_model_rigid(renderer, source, full_meshes);
        }
    }
}

static void tb_render_model_make_scratch(tb_render_model *model)
{
    const tb_model_contents *const contents = model->contents;
    size_t most = 1;

    for (size_t skin = 0; skin < contents->skin_count; skin++)
    {
        most = contents->skins[skin].joint_count > most ? contents->skins[skin].joint_count : most;
    }
    model->local = tb_calloc(contents->node_count, sizeof(*model->local));
    model->pose = tb_calloc(contents->node_count, sizeof(*model->pose));
    model->joints = tb_calloc(most, sizeof(*model->joints));
}

tb_model_result tb_render_model_create(tb_renderer *renderer, const tb_model *source,
                                       const tb_render_model_options *options,
                                       tb_render_model **model, tb_model_error *error)
{
    const tb_render_model_options defaults = {0};

    TB_ASSERT(renderer != NULL && source != NULL && model != NULL);
    *model = NULL;
    const tb_model_contents *const contents = tb_model_contents_of(source);
    const tb_model_result checked = tb_render_model_check(renderer, contents, error);
    if (checked != TB_MODEL_OK)
    {
        return checked;
    }
    tb_render_model *const made = tb_calloc(1, sizeof(*made));
    made->source = source;
    made->contents = contents;
    made->textures =
        tb_calloc(contents->image_count * TB_RENDER_MODEL_READINGS + 1u, sizeof(tb_texture *));
    made->materials = tb_calloc(contents->material_count, sizeof(tb_material *));
    for (size_t index = 0; index < contents->material_count; index++)
    {
        made->materials[index] = tb_render_model_material(
            renderer, made, &contents->materials[index], options != NULL ? options : &defaults);
    }
    tb_render_model_make_parts(renderer, made, options != NULL && options->full_meshes);
    tb_render_model_make_scratch(made);
    *model = made;
    return TB_MODEL_OK;
}

tb_model_result tb_render_model_load(tb_renderer *renderer, struct tb_vfs *vfs, const char *path,
                                     const tb_render_model_options *options,
                                     tb_render_model **model, tb_model_error *error)
{
    tb_model *read = NULL;
    tb_model_error why = {0};

    TB_ASSERT(renderer != NULL && path != NULL && model != NULL);
    *model = NULL;
    tb_model_result result =
        tb_model_load(vfs, path, options != NULL ? &options->decode : NULL, NULL, &read, error);
    if (result != TB_MODEL_OK)
    {
        return result;
    }
    result = tb_render_model_create(renderer, read, options, model, &why);
    if (result != TB_MODEL_OK)
    {
        if (error != NULL)
        {
            error->result = result;
            (void)tb_fmt_buffer(error->message, sizeof(error->message), "%s: %s", path,
                                why.message);
        }
        tb_model_destroy(read);
        return result;
    }
    (*model)->owned = read;
    return TB_MODEL_OK;
}

void tb_render_model_destroy(tb_renderer *renderer, tb_render_model *model)
{
    TB_ASSERT(renderer != NULL);
    if (model == NULL)
    {
        return;
    }
    for (size_t index = 0; index < model->part_count; index++)
    {
        tb_mesh_destroy(renderer, model->parts[index].rigid);
        tb_skinned_mesh_destroy(renderer, model->parts[index].skinned);
    }
    for (size_t index = 0; index < model->contents->material_count; index++)
    {
        tb_material_destroy(renderer, model->materials[index]);
    }
    for (size_t index = 0; index < model->contents->image_count * TB_RENDER_MODEL_READINGS; index++)
    {
        tb_texture_destroy(renderer, model->textures[index]);
    }
    tb_free(model->parts);
    tb_free(model->first_parts);
    tb_free(model->materials);
    tb_free(model->textures);
    tb_free(model->local);
    tb_free(model->pose);
    tb_free(model->joints);
    tb_model_destroy(model->owned);
    tb_free(model);
}

const tb_model_contents *tb_render_model_contents(const tb_render_model *model)
{
    TB_ASSERT(model != NULL);
    return model->contents;
}

const tb_anim_clip *tb_render_model_clip(const tb_render_model *model, const char *name)
{
    TB_ASSERT(model != NULL && name != NULL);
    const uint32_t clip = tb_model_find_clip(model->source, name);

    return clip != TB_MODEL_NONE ? model->contents->clips[clip] : NULL;
}

/* ---------------------------------------------------------------------------
 * Drawing.
 * ------------------------------------------------------------------------- */

/* Each node's matrix to the model's space, as a draw poses it. */
static const tb_mat4 *tb_render_model_pose(const tb_render_model_draw *draw)
{
    const tb_render_model *const model = draw->model;
    const tb_anim_layer alone = {
        .clip = draw->clip, .time = draw->time, .wrap = TB_ANIM_LOOP, .weight = 1.0f};
    tb_anim_instance instance = {
        .skeleton = model->contents->skeleton, .local = model->local, .model = model->pose};

    if (draw->pose != NULL)
    {
        return draw->pose;
    }
    if (draw->layers != NULL)
    {
        instance.layers = draw->layers;
        instance.layer_count = draw->layer_count;
    }
    else if (draw->clip != NULL)
    {
        instance.layers = &alone;
        instance.layer_count = 1;
    }
    tb_anim_evaluate(&instance);
    return model->pose;
}

/* The skinning matrices of a skin's joints in a pose: how many. */
static size_t tb_render_model_skin(const tb_render_model *model, const tb_model_skin *skin,
                                   const tb_mat4 *pose)
{
    for (size_t joint = 0; joint < skin->joint_count; joint++)
    {
        model->joints[joint] = tb_mat4_mul(pose[skin->joints[joint]], skin->inverse_bind[joint]);
    }
    return skin->joint_count;
}

void tb_renderer_draw_model(tb_renderer *renderer, const tb_render_model_draw *draw)
{
    TB_ASSERT(renderer != NULL && draw != NULL && draw->model != NULL);
    const tb_render_model *const model = draw->model;
    const tb_model_contents *const contents = model->contents;
    const tb_mat4 *const pose = tb_render_model_pose(draw);

    for (size_t index = 0; index < contents->node_count; index++)
    {
        const tb_model_node *const node = &contents->nodes[index];
        size_t joint_count = 0;
        if (!node->shown || node->mesh == TB_MODEL_NONE)
        {
            continue;
        }
        const tb_model_mesh *const mesh = &contents->meshes[node->mesh];
        if (node->skin != TB_MODEL_NONE)
        {
            joint_count = tb_render_model_skin(model, &contents->skins[node->skin], pose);
        }
        for (size_t part = 0; part < mesh->primitive_count; part++)
        {
            const tb_render_model_part *const made =
                &model->parts[model->first_parts[node->mesh] + part];
            const tb_material *const material = model->materials[made->material];
            if (tb_render_model_is_skinned(node, &mesh->primitives[part]))
            {
                tb_renderer_draw_skinned(renderer, &(tb_skinned_draw){.mesh = made->skinned,
                                                                      .transform = draw->transform,
                                                                      .joints = model->joints,
                                                                      .joint_count = joint_count,
                                                                      .material = material});
                continue;
            }
            tb_renderer_draw_mesh_material(renderer, made->rigid,
                                           tb_mat4_mul(draw->transform, pose[index]), material);
        }
    }
}
