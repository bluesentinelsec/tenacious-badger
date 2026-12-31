/* A glTF file's meshes: their vertices, one array for each attribute, and
 * their triangles, whatever form the file has them in. */
#include "badger/fmt.h"
#include "model_internal.h"

#include <math.h>
#include <string.h>

/* The forms of a primitive that are triangles, by OpenGL's numbers. */
#define TB_GLTF_TRIANGLES 4u
#define TB_GLTF_TRIANGLE_STRIP 5u
#define TB_GLTF_TRIANGLE_FAN 6u

/* Floats of a vertex's position and normal, texture coordinates, and weights. */
#define TB_GLTF_VECTOR 3u
#define TB_GLTF_UV 2u
#define TB_GLTF_JOINTS 4u

/* A primitive being read: what is made, and where it is for messages. */
typedef struct tb_gltf_primitive
{
    const tb_json_value *attributes;
    size_t mesh;
    size_t accessor_count;
    tb_model_primitive *made;
} tb_gltf_primitive;

static tb_model_result tb_gltf_primitive_fail(tb_gltf *gltf, const tb_gltf_primitive *primitive,
                                              tb_model_result result, const char *reason)
{
    return tb_gltf_fail(gltf, result, "meshes", primitive->mesh, reason);
}

/* An attribute's accessor; false for a broken one. */
static bool tb_gltf_attribute(const tb_gltf_primitive *primitive, const char *name,
                              uint32_t *accessor)
{
    return tb_gltf_index(primitive->attributes, name, primitive->accessor_count, accessor);
}

/* Read an attribute of floats with an element for each vertex; `values` stays
 * NULL when there is none. */
static tb_model_result tb_gltf_read_attribute(tb_gltf *gltf, const tb_gltf_primitive *primitive,
                                              const char *name, unsigned components, float **values)
{
    uint32_t accessor = TB_MODEL_NONE;
    size_t count = 0;

    if (!tb_gltf_attribute(primitive, name, &accessor))
    {
        return tb_gltf_primitive_fail(gltf, primitive, TB_MODEL_MALFORMED, "a broken attribute");
    }
    if (accessor == TB_MODEL_NONE)
    {
        return TB_MODEL_OK;
    }
    const tb_model_result result =
        tb_gltf_read_floats(gltf, gltf->model, accessor, components, values, &count);
    if (result == TB_MODEL_OK && count != primitive->made->vertex_count)
    {
        return tb_gltf_primitive_fail(gltf, primitive, TB_MODEL_MALFORMED,
                                      "attributes of different lengths");
    }
    return result;
}

static tb_model_result tb_gltf_read_positions(tb_gltf *gltf, const tb_gltf_primitive *primitive)
{
    tb_model_primitive *const made = primitive->made;
    uint32_t accessor = TB_MODEL_NONE;
    float *values = NULL;
    size_t count = 0;

    if (!tb_gltf_attribute(primitive, "POSITION", &accessor) || accessor == TB_MODEL_NONE)
    {
        return tb_gltf_primitive_fail(gltf, primitive, TB_MODEL_MALFORMED, "it has no positions");
    }
    const tb_model_result result =
        tb_gltf_read_floats(gltf, gltf->model, accessor, TB_GLTF_VECTOR, &values, &count);
    if (result != TB_MODEL_OK)
    {
        return result;
    }
    if (count >= UINT32_MAX / TB_GLTF_VECTOR)
    {
        return tb_gltf_primitive_fail(gltf, primitive, TB_MODEL_TOO_LARGE,
                                      "more vertices than indices reach");
    }
    const tb_vec3 *const positions = (const tb_vec3 *)values;
    made->positions = positions;
    made->vertex_count = (uint32_t)count;
    made->low = positions[0];
    made->high = positions[0];
    for (size_t vertex = 1; vertex < count; vertex++)
    {
        made->low = tb_vec3_min(made->low, positions[vertex]);
        made->high = tb_vec3_max(made->high, positions[vertex]);
    }
    return TB_MODEL_OK;
}

/* A strip's or a fan's triangles, from its run of vertices. */
static tb_model_result tb_gltf_split(tb_gltf *gltf, const tb_gltf_primitive *primitive, size_t form,
                                     const uint32_t *run, size_t count)
{
    const size_t triangles = count - 2u;
    uint32_t *const indices =
        (uint32_t *)tb_model_alloc(gltf->model, triangles * TB_GLTF_VECTOR, sizeof(*indices));

    if (indices == NULL)
    {
        return tb_gltf_no_memory(gltf);
    }
    for (size_t triangle = 0; triangle < triangles; triangle++)
    {
        const bool fan = form == TB_GLTF_TRIANGLE_FAN;
        /* Every other triangle of a strip winds the other way. */
        const size_t odd = fan ? 0u : triangle % 2u;
        indices[triangle * 3u] = fan ? run[0] : run[triangle];
        indices[triangle * 3u + 1u] = run[triangle + 1u + odd];
        indices[triangle * 3u + 2u] = run[triangle + 2u - odd];
    }
    primitive->made->indices = indices;
    primitive->made->index_count = (uint32_t)(triangles * TB_GLTF_VECTOR);
    return TB_MODEL_OK;
}

/* The vertices in the order they are drawn: the file's indices, or each in
 * turn. */
static tb_model_result tb_gltf_read_run(tb_gltf *gltf, const tb_json_value *object,
                                        const tb_gltf_primitive *primitive, uint32_t **run,
                                        size_t *count)
{
    const uint32_t vertices = primitive->made->vertex_count;
    uint32_t accessor = TB_MODEL_NONE;

    if (!tb_gltf_index(object, "indices", primitive->accessor_count, &accessor))
    {
        return tb_gltf_primitive_fail(gltf, primitive, TB_MODEL_MALFORMED, "broken indices");
    }
    if (accessor != TB_MODEL_NONE)
    {
        const tb_model_result result =
            tb_gltf_read_integers(gltf, gltf->model, accessor, 1, run, count);
        if (result != TB_MODEL_OK)
        {
            return result;
        }
        for (size_t index = 0; index < *count; index++)
        {
            if ((*run)[index] >= vertices)
            {
                return tb_gltf_primitive_fail(gltf, primitive, TB_MODEL_MALFORMED,
                                              "an index past its vertices");
            }
        }
        return TB_MODEL_OK;
    }
    *run = (uint32_t *)tb_model_alloc(gltf->model, vertices, sizeof(**run));
    if (*run == NULL)
    {
        return tb_gltf_no_memory(gltf);
    }
    for (uint32_t vertex = 0; vertex < vertices; vertex++)
    {
        (*run)[vertex] = vertex;
    }
    *count = vertices;
    return TB_MODEL_OK;
}

static tb_model_result tb_gltf_read_triangles(tb_gltf *gltf, const tb_json_value *object,
                                              const tb_gltf_primitive *primitive)
{
    size_t form = 0;
    uint32_t *run = NULL;
    size_t count = 0;

    if (!tb_gltf_size(object, "mode", TB_GLTF_TRIANGLES, &form))
    {
        return tb_gltf_primitive_fail(gltf, primitive, TB_MODEL_MALFORMED, "a broken mode");
    }
    if (form < TB_GLTF_TRIANGLES || form > TB_GLTF_TRIANGLE_FAN)
    {
        return tb_gltf_primitive_fail(gltf, primitive, TB_MODEL_UNSUPPORTED,
                                      "points or lines, which are not read");
    }
    const tb_model_result result = tb_gltf_read_run(gltf, object, primitive, &run, &count);
    if (result != TB_MODEL_OK)
    {
        return result;
    }
    if (count < TB_GLTF_VECTOR || count >= UINT32_MAX / TB_GLTF_VECTOR ||
        (form == TB_GLTF_TRIANGLES && count % TB_GLTF_VECTOR != 0))
    {
        return tb_gltf_primitive_fail(gltf, primitive, TB_MODEL_MALFORMED,
                                      "indices that make no whole triangles");
    }
    if (form != TB_GLTF_TRIANGLES)
    {
        return tb_gltf_split(gltf, primitive, form, run, count);
    }
    primitive->made->indices = run;
    primitive->made->index_count = (uint32_t)count;
    return TB_MODEL_OK;
}

/* Bring normals to length 1; a zero one points up. */
static void tb_gltf_normalize(tb_vec3 *normals, size_t count)
{
    for (size_t vertex = 0; vertex < count; vertex++)
    {
        const float length = tb_vec3_length(normals[vertex]);
        normals[vertex] = length > 1e-20f ? tb_vec3_scale(normals[vertex], 1.0f / length)
                                          : TB_LITERAL(tb_vec3){0.0f, 1.0f, 0.0f};
    }
}

/* Copy an attribute so that each corner of each triangle has its own. */
static void *tb_gltf_unshare(tb_gltf *gltf, const tb_model_primitive *made, const void *values,
                             size_t size)
{
    uint8_t *const copy = (uint8_t *)tb_model_alloc(gltf->model, made->index_count, size);

    for (size_t corner = 0; copy != NULL && corner < made->index_count; corner++)
    {
        memcpy(copy + corner * size, (const uint8_t *)values + made->indices[corner] * size, size);
    }
    return copy;
}

/* Give a primitive without normals flat ones, as the format says: each
 * triangle's own, so no vertex is shared. */
static tb_model_result tb_gltf_make_normals(tb_gltf *gltf, tb_model_primitive *made)
{
    const size_t corners = made->index_count;
    uint32_t *const indices = (uint32_t *)tb_model_alloc(gltf->model, corners, sizeof(*indices));
    tb_vec3 *const normals = (tb_vec3 *)tb_model_alloc(gltf->model, corners, sizeof(*normals));
    const tb_vec3 *const positions =
        (const tb_vec3 *)tb_gltf_unshare(gltf, made, made->positions, sizeof(*made->positions));
    const tb_vec2 *const uvs =
        (const tb_vec2 *)tb_gltf_unshare(gltf, made, made->uvs, sizeof(*made->uvs));

    if (indices == NULL || normals == NULL || positions == NULL || uvs == NULL)
    {
        return tb_gltf_no_memory(gltf);
    }
    if (made->joints != NULL)
    {
        made->joints =
            (const uint16_t (*)[4])tb_gltf_unshare(gltf, made, made->joints, sizeof(*made->joints));
        made->weights =
            (const float (*)[4])tb_gltf_unshare(gltf, made, made->weights, sizeof(*made->weights));
        if (made->joints == NULL || made->weights == NULL)
        {
            return tb_gltf_no_memory(gltf);
        }
    }
    for (size_t corner = 0; corner < corners; corner++)
    {
        const size_t first = corner - corner % 3u;
        const tb_vec3 along = tb_vec3_sub(positions[first + 1u], positions[first]);
        const tb_vec3 across = tb_vec3_sub(positions[first + 2u], positions[first]);
        normals[corner] = tb_vec3_cross(along, across);
        indices[corner] = (uint32_t)corner;
    }
    tb_gltf_normalize(normals, corners);
    made->positions = positions;
    made->uvs = uvs;
    made->normals = normals;
    made->indices = indices;
    made->vertex_count = made->index_count;
    return TB_MODEL_OK;
}

/* Joints and weights, four a vertex, the weights brought to a sum of 1. */
static tb_model_result tb_gltf_read_weights(tb_gltf *gltf, const tb_gltf_primitive *primitive)
{
    tb_model_primitive *const made = primitive->made;
    uint32_t accessor = TB_MODEL_NONE;
    uint32_t more = TB_MODEL_NONE;
    uint32_t *wide = NULL;
    float *weights = NULL;
    size_t count = 0;

    if (!tb_gltf_attribute(primitive, "JOINTS_0", &accessor) ||
        !tb_gltf_attribute(primitive, "JOINTS_1", &more))
    {
        return tb_gltf_primitive_fail(gltf, primitive, TB_MODEL_MALFORMED, "a broken attribute");
    }
    if (accessor == TB_MODEL_NONE)
    {
        return TB_MODEL_OK;
    }
    if (more != TB_MODEL_NONE)
    {
        gltf->model->contents.left_out |= TB_MODEL_LEFT_OUT_MORE_JOINTS;
    }
    tb_model_result result =
        tb_gltf_read_integers(gltf, gltf->scratch, accessor, TB_GLTF_JOINTS, &wide, &count);
    if (result != TB_MODEL_OK)
    {
        return result;
    }
    result = tb_gltf_read_attribute(gltf, primitive, "WEIGHTS_0", TB_GLTF_JOINTS, &weights);
    if (result != TB_MODEL_OK)
    {
        return result;
    }
    if (weights == NULL || count != made->vertex_count)
    {
        return tb_gltf_primitive_fail(gltf, primitive, TB_MODEL_MALFORMED,
                                      "joints without as many weights");
    }
    uint16_t *const joints =
        (uint16_t *)tb_model_alloc(gltf->model, count * TB_GLTF_JOINTS, sizeof(*joints));
    if (joints == NULL)
    {
        return tb_gltf_no_memory(gltf);
    }
    for (size_t vertex = 0; vertex < count; vertex++)
    {
        float *const weight = &weights[vertex * TB_GLTF_JOINTS];
        const float sum = weight[0] + weight[1] + weight[2] + weight[3];
        for (size_t entry = 0; entry < TB_GLTF_JOINTS; entry++)
        {
            const uint32_t joint = wide[vertex * TB_GLTF_JOINTS + entry];
            joints[vertex * TB_GLTF_JOINTS + entry] = (uint16_t)(joint & 0xFFFFu);
            weight[entry] = sum > 1e-6f ? weight[entry] / sum : (entry == 0 ? 1.0f : 0.0f);
        }
    }
    made->joints = (const uint16_t (*)[TB_GLTF_JOINTS])joints;
    made->weights = (const float (*)[TB_GLTF_JOINTS])weights;
    return TB_MODEL_OK;
}

/* Note what of a primitive is left out. */
static void tb_gltf_check_primitive(tb_gltf *gltf, const tb_json_value *object,
                                    const tb_gltf_primitive *primitive)
{
    if (tb_gltf_get(object, "targets") != NULL)
    {
        gltf->model->contents.left_out |= TB_MODEL_LEFT_OUT_MORPH_TARGETS;
    }
    if (tb_gltf_get(primitive->attributes, "COLOR_0") != NULL)
    {
        gltf->model->contents.left_out |= TB_MODEL_LEFT_OUT_VERTEX_COLORS;
    }
}

static tb_model_result tb_gltf_read_primitive(tb_gltf *gltf, const tb_json_value *object,
                                              size_t mesh, tb_model_primitive *made)
{
    tb_gltf_primitive primitive = {
        .attributes = tb_gltf_get(object, "attributes"), .mesh = mesh, .made = made};
    const size_t materials = gltf->model->contents.material_count;
    float *normals = NULL;
    float *uvs = NULL;

    (void)tb_gltf_array(gltf->root, "accessors", &primitive.accessor_count);
    if (!tb_gltf_index(object, "material", materials - 1u, &made->material))
    {
        return tb_gltf_primitive_fail(gltf, &primitive, TB_MODEL_MALFORMED, "a broken material");
    }
    if (made->material == TB_MODEL_NONE)
    {
        made->material = (uint32_t)(materials - 1u);
    }
    tb_gltf_check_primitive(gltf, object, &primitive);
    tb_model_result result = tb_gltf_read_positions(gltf, &primitive);
    if (result != TB_MODEL_OK)
    {
        return result;
    }
    result = tb_gltf_read_triangles(gltf, object, &primitive);
    if (result != TB_MODEL_OK)
    {
        return result;
    }
    result = tb_gltf_read_attribute(gltf, &primitive, "TEXCOORD_0", TB_GLTF_UV, &uvs);
    if (result != TB_MODEL_OK)
    {
        return result;
    }
    if (uvs == NULL)
    {
        uvs = (float *)tb_model_alloc(gltf->model, made->vertex_count, sizeof(tb_vec2));
        if (uvs == NULL)
        {
            return tb_gltf_no_memory(gltf);
        }
    }
    made->uvs = (const tb_vec2 *)uvs;
    result = tb_gltf_read_weights(gltf, &primitive);
    if (result != TB_MODEL_OK)
    {
        return result;
    }
    result = tb_gltf_read_attribute(gltf, &primitive, "NORMAL", TB_GLTF_VECTOR, &normals);
    if (result != TB_MODEL_OK)
    {
        return result;
    }
    if (normals == NULL)
    {
        return tb_gltf_make_normals(gltf, made);
    }
    tb_gltf_normalize((tb_vec3 *)normals, made->vertex_count);
    made->normals = (const tb_vec3 *)normals;
    return TB_MODEL_OK;
}

static tb_model_result tb_gltf_read_mesh(tb_gltf *gltf, const tb_json_value *mesh, size_t index,
                                         tb_model_mesh *made)
{
    size_t count = 0;
    const tb_json_value *const primitives = tb_gltf_array(mesh, "primitives", &count);

    if (count == 0)
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "meshes", index, "it has no primitives");
    }
    made->name = tb_gltf_name(gltf, mesh);
    tb_model_primitive *const parts =
        (tb_model_primitive *)tb_model_alloc(gltf->model, count, sizeof(*parts));
    if (made->name == NULL || parts == NULL)
    {
        return tb_gltf_no_memory(gltf);
    }
    made->primitives = parts;
    made->primitive_count = count;
    for (size_t part = 0; part < count; part++)
    {
        const tb_model_result result =
            tb_gltf_read_primitive(gltf, tb_json_at(primitives, part), index, &parts[part]);
        if (result != TB_MODEL_OK)
        {
            return result;
        }
    }
    return TB_MODEL_OK;
}

tb_model_result tb_gltf_read_meshes(tb_gltf *gltf)
{
    size_t count = 0;
    const tb_json_value *const meshes = tb_gltf_array(gltf->root, "meshes", &count);
    tb_model_mesh *const made = (tb_model_mesh *)tb_model_alloc(gltf->model, count, sizeof(*made));

    if (made == NULL)
    {
        return tb_gltf_no_memory(gltf);
    }
    gltf->model->contents.meshes = made;
    gltf->model->contents.mesh_count = count;
    for (size_t index = 0; index < count; index++)
    {
        const tb_model_result result =
            tb_gltf_read_mesh(gltf, tb_json_at(meshes, index), index, &made[index]);
        if (result != TB_MODEL_OK)
        {
            return result;
        }
    }
    return TB_MODEL_OK;
}
