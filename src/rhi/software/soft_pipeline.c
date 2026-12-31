/* The software backend's shaders, which are the engine's own, found by what they were
 * compiled to, and its pipelines, which join a vertex shader to a pixel shader. */
#include "shaders/soft_shaders.h"
#include "soft_internal.h"

#include "badger/hash.h"
#include "badger/memory.h"

/* A shader made: which of those built in it is. */
typedef struct soft_shader
{
    const tb_soft_shader *built;
} soft_shader;

/* ---------------------------------------------------------------------------
 * Shaders.
 * ------------------------------------------------------------------------- */

static const tb_soft_shader *find(const tb_soft_shader *const *shaders, size_t count, uint64_t hash)
{
    for (size_t index = 0; index < count; index++)
    {
        if (shaders[index]->hash == hash)
        {
            return shaders[index];
        }
    }
    return NULL;
}

void tb_soft_add_shaders(soft_device *device, const tb_soft_shader *const *shaders, size_t count)
{
    device->shaders = shaders;
    device->shader_count = count;
}

tb_rhi_result tb_soft_shader_create(void *state, const tb_rhi_shader_desc *desc, void **object,
                                    tb_rhi_error *error)
{
    const soft_device *const device = (const soft_device *)state;

    if (desc->stage == TB_RHI_STAGE_COMPUTE)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                           "the software renderer has no compute shaders");
    }
    const uint64_t hash = tb_hash_bytes(desc->code, desc->size);
    const tb_soft_shader *built = find(tb_soft_shaders, TB_SOFT_SHADER_COUNT, hash);
    if (built == NULL)
    {
        built = find(device->shaders, device->shader_count, hash);
    }
    if (built == NULL)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                           "the software renderer draws with the shaders the engine was built "
                           "with, and %s %s is none of them; if it is the engine's, build the "
                           "target badger_soft_shaders",
                           desc->name == NULL ? "a shader" : desc->name,
                           desc->entry == NULL ? "" : desc->entry);
    }
    soft_shader *const shader = TB_NEW(soft_shader);
    shader->built = built;
    *object = shader;
    return TB_RHI_OK;
}

void tb_soft_shader_destroy(void *state, void *object)
{
    (void)state;
    tb_free(object);
}

/* ---------------------------------------------------------------------------
 * Semantics.
 * ------------------------------------------------------------------------- */

/* A semantic as its name and the number that ends it: "TEXCOORD1" is TEXCOORD and 1. */
typedef struct semantic
{
    const char *name;
    size_t length;
    uint32_t index;
} semantic;

static semantic read_semantic(const char *text)
{
    semantic made = {.name = text};
    size_t length = 0;
    uint32_t place = 1;

    while (text[length] != '\0')
    {
        length++;
    }
    while (length > 1 && text[length - 1] >= '0' && text[length - 1] <= '9' && place < 100000u)
    {
        made.index += (uint32_t)(text[length - 1] - '0') * place;
        place *= 10u;
        length--;
    }
    made.length = length;
    return made;
}

static char upper(char letter)
{
    return letter >= 'a' && letter <= 'z' ? (char)(letter - 'a' + 'A') : letter;
}

/* Whether two are the same, their letters' case aside, as in HLSL. */
static bool same(const semantic *a, const semantic *b)
{
    bool equal = a->length == b->length && a->index == b->index;

    for (size_t at = 0; equal && at < a->length; at++)
    {
        equal = upper(a->name[at]) == upper(b->name[at]);
    }
    return equal;
}

static bool is(const semantic *a, const char *text)
{
    const semantic other = read_semantic(text);

    return same(a, &other);
}

/* ---------------------------------------------------------------------------
 * Pipelines.
 * ------------------------------------------------------------------------- */

/* The pipeline's attribute of a semantic, or NULL. */
static const tb_rhi_vertex_attribute *find_attribute(const tb_rhi_graphics_pipeline_desc *desc,
                                                     const semantic *name)
{
    for (uint32_t index = 0; index < desc->attribute_count; index++)
    {
        semantic other = read_semantic(desc->attributes[index].semantic);
        other.index += desc->attributes[index].semantic_index;
        if (same(name, &other))
        {
            return &desc->attributes[index];
        }
    }
    return NULL;
}

/* Find where each part of what the vertex shader takes comes from; NULL, or the one
 * that comes from nowhere. */
static const char *link_attributes(soft_pipeline *pipeline)
{
    const tb_soft_shader *const shader = pipeline->vertex;

    for (size_t index = 0; index < shader->input_part_count; index++)
    {
        const tb_soft_part *const part = &shader->inputs[index];
        const semantic name = read_semantic(part->semantic);
        soft_attribute *const made = &pipeline->attributes[index];
        made->count = part->count;
        if (is(&name, "SV_VertexID"))
        {
            made->source = SOFT_FROM_VERTEX_ID;
            continue;
        }
        if (is(&name, "SV_InstanceID"))
        {
            made->source = SOFT_FROM_INSTANCE_ID;
            continue;
        }
        const tb_rhi_vertex_attribute *const given = find_attribute(&pipeline->desc, &name);
        if (given == NULL)
        {
            return part->semantic;
        }
        const tb_rhi_vertex_buffer_layout *const layout = &pipeline->desc.buffers[given->buffer];
        made->source = SOFT_FROM_BUFFER;
        made->format = given->format;
        made->buffer = given->buffer;
        made->offset = given->offset;
        made->stride = layout->stride;
        made->per_instance = layout->step == TB_RHI_STEP_INSTANCE;
    }
    pipeline->attribute_count = (uint32_t)shader->input_part_count;
    return NULL;
}

/* A shader's first lane of outputs of a semantic, or none. */
static uint32_t find_output(const tb_soft_shader *shader, const semantic *name, uint32_t *count)
{
    uint32_t lane = 0;

    for (size_t index = 0; index < shader->output_part_count; index++)
    {
        const semantic other = read_semantic(shader->outputs[index].semantic);
        if (same(name, &other))
        {
            *count = shader->outputs[index].count;
            return lane;
        }
        lane += shader->outputs[index].count;
    }
    *count = 0;
    return TB_SOFT_NO_LANE;
}

/* Where one component of a part that the pixel shader takes comes from: `lane` is the
 * vertex shader's, or none. */
static soft_varying link_varying(soft_pipeline *pipeline, const semantic *name, uint32_t lane,
                                 uint32_t component, bool flat)
{
    if (is(name, "SV_Position"))
    {
        return TB_LITERAL(soft_varying){SOFT_VARYING_POSITION, component};
    }
    if (is(name, "SV_IsFrontFace"))
    {
        return TB_LITERAL(soft_varying){SOFT_VARYING_FRONT, 0};
    }
    if (lane == TB_SOFT_NO_LANE)
    {
        return TB_LITERAL(soft_varying){SOFT_VARYING_NONE, 0};
    }
    const soft_varying made = {flat ? SOFT_VARYING_FLAT : SOFT_VARYING_SMOOTH,
                               pipeline->kept_count};
    pipeline->kept[pipeline->kept_count] = lane;
    pipeline->kept_count++;
    return made;
}

/* Find where each component of what the pixel shader takes comes from, and which
 * target each of its colors is. */
static void link_pixel(soft_pipeline *pipeline)
{
    const tb_soft_shader *const shader = pipeline->pixel;
    uint32_t lane = 0;

    for (size_t index = 0; index < shader->input_part_count; index++)
    {
        const tb_soft_part *const part = &shader->inputs[index];
        const semantic name = read_semantic(part->semantic);
        uint32_t count = 0;
        const uint32_t from = find_output(pipeline->vertex, &name, &count);
        for (uint32_t component = 0; component < part->count; component++)
        {
            pipeline->varyings[pipeline->varying_count] = link_varying(
                pipeline, &name, component < count ? from + component : TB_SOFT_NO_LANE, component,
                part->flat);
            pipeline->varying_count++;
        }
    }
    for (size_t index = 0; index < shader->output_part_count; index++)
    {
        const semantic name = read_semantic(shader->outputs[index].semantic);
        const semantic target = {.name = "SV_Target", .length = 9, .index = name.index};
        if (same(&name, &target) && name.index < TB_RHI_COLOR_TARGETS)
        {
            pipeline->colors[name.index] = lane;
            pipeline->color_parts[name.index] = shader->outputs[index].count;
        }
        lane += shader->outputs[index].count;
    }
}

/* Whether a pipeline can be made of what it is described with, saying why not. */
static tb_rhi_result check(const tb_rhi_graphics_pipeline_desc *desc, const tb_soft_shader *vertex,
                           const tb_soft_shader *pixel, const char *name, tb_rhi_error *error)
{
    if (desc->samples > 1)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                           "the software renderer draws one sample a pixel, not pipeline %s's %u",
                           name, desc->samples);
    }
    if (vertex->pixel || (pixel != NULL && !pixel->pixel))
    {
        return tb_rhi_fail(error, TB_RHI_SYSTEM_ERROR,
                           "a shader of pipeline %s is of another stage", name);
    }
    if (vertex->input_part_count > TB_SOFT_VERTEX_PARTS ||
        (pixel != NULL && pixel->input_count > TB_SOFT_VARYINGS))
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                           "a shader of pipeline %s takes more than the software renderer gives",
                           name);
    }
    return TB_RHI_OK;
}

tb_rhi_result tb_soft_pipeline_create(void *state, const tb_rhi_graphics_pipeline_ref *ref,
                                      void **object, tb_rhi_error *error)
{
    const char *missing = NULL;
    const tb_soft_shader *const vertex = ((const soft_shader *)ref->vertex)->built;
    const tb_soft_shader *const pixel =
        ref->pixel == NULL ? NULL : ((const soft_shader *)ref->pixel)->built;
    const char *const name = ref->desc->name == NULL ? "" : ref->desc->name;
    const semantic position = read_semantic("SV_Position");
    uint32_t parts = 0;

    (void)state;
    tb_rhi_result result = check(ref->desc, vertex, pixel, name, error);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    soft_pipeline *const made = TB_NEW(soft_pipeline);
    made->vertex = vertex;
    made->pixel = pixel;
    made->desc = *ref->desc;
    for (uint32_t index = 0; index < TB_RHI_COLOR_TARGETS; index++)
    {
        made->colors[index] = TB_SOFT_NO_LANE;
    }
    made->position = find_output(vertex, &position, &parts);
    if (parts != 4)
    {
        result = tb_rhi_fail(error, TB_RHI_SYSTEM_ERROR,
                             "the vertex shader of pipeline %s gives no SV_Position", name);
        goto failed;
    }
    missing = link_attributes(made);
    if (missing != NULL)
    {
        result = tb_rhi_fail(error, TB_RHI_SYSTEM_ERROR,
                             "the vertex shader of pipeline %s takes %s, which no attribute is",
                             name, missing);
        goto failed;
    }
    if (pixel != NULL)
    {
        link_pixel(made);
    }
    /* The attributes and the name are the caller's. */
    made->desc.attributes = NULL;
    made->desc.name = NULL;
    *object = made;
    return TB_RHI_OK;
failed:
    tb_free(made);
    return result;
}

void tb_soft_pipeline_destroy(void *state, void *object)
{
    (void)state;
    tb_free(object);
}
