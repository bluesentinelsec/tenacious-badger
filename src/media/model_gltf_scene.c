/* A glTF file's nodes as one skeleton, parents first; its skins; and its
 * animations as clips that play on the skeleton. */
#include "badger/fmt.h"
#include "model_internal.h"

#include <math.h>
#include <string.h>

/* Sets of values of a cubic key: the tangent in, the value, the tangent out. */
#define TB_GLTF_CUBIC_SETS 3u

/* ---------------------------------------------------------------------------
 * Nodes.
 * ------------------------------------------------------------------------- */

/* Split a matrix into a translation, a rotation and a scale. */
static tb_anim_transform tb_gltf_split_matrix(const float m[16])
{
    tb_vec3 axes[3] = {{m[0], m[1], m[2]}, {m[4], m[5], m[6]}, {m[8], m[9], m[10]}};
    tb_vec3 scale = {tb_vec3_length(axes[0]), tb_vec3_length(axes[1]), tb_vec3_length(axes[2])};
    tb_anim_transform transform = TB_ANIM_TRANSFORM_INIT;

    transform.translation = TB_LITERAL(tb_vec3){m[12], m[13], m[14]};
    if (tb_vec3_dot(tb_vec3_cross(axes[0], axes[1]), axes[2]) < 0.0f)
    {
        scale.x = -scale.x; /* a mirror: one axis takes it */
    }
    transform.scale = scale;
    if (scale.x == 0.0f || scale.y == 0.0f || scale.z == 0.0f)
    {
        return transform; /* flat: no rotation can be told */
    }
    axes[0] = tb_vec3_scale(axes[0], 1.0f / scale.x);
    axes[1] = tb_vec3_scale(axes[1], 1.0f / scale.y);
    axes[2] = tb_vec3_scale(axes[2], 1.0f / scale.z);
    transform.rotation = tb_quat_normalize(
        tb_quat_from_mat3(TB_LITERAL(tb_mat3){.columns = {axes[0], axes[1], axes[2]}}));
    return transform;
}

static bool tb_gltf_read_transform(const tb_json_value *node, tb_anim_transform *transform)
{
    float matrix[16] = {0};
    float translation[3] = {0.0f, 0.0f, 0.0f};
    float rotation[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float scale[3] = {1.0f, 1.0f, 1.0f};

    if (tb_gltf_get(node, "matrix") != NULL)
    {
        if (!tb_gltf_floats(node, "matrix", matrix, 16))
        {
            return false;
        }
        *transform = tb_gltf_split_matrix(matrix);
        return true;
    }
    if (!tb_gltf_floats(node, "translation", translation, 3) ||
        !tb_gltf_floats(node, "rotation", rotation, 4) || !tb_gltf_floats(node, "scale", scale, 3))
    {
        return false;
    }
    const tb_quat turned = {rotation[0], rotation[1], rotation[2], rotation[3]};
    *transform = TB_LITERAL(tb_anim_transform){
        .translation = {translation[0], translation[1], translation[2]},
        .rotation =
            tb_quat_dot(turned, turned) > 0.0f ? tb_quat_normalize(turned) : tb_quat_identity(),
        .scale = {scale[0], scale[1], scale[2]}};
    return true;
}

/* Find each node's parent, in the file's numbers; false for a node with two,
 * or a child that is not there. */
static bool tb_gltf_find_parents(const tb_json_value *nodes, size_t count, uint32_t *parents)
{
    for (size_t node = 0; node < count; node++)
    {
        parents[node] = TB_MODEL_NONE;
    }
    for (size_t node = 0; node < count; node++)
    {
        size_t child_count = 0;
        const tb_json_value *const children =
            tb_gltf_array(tb_json_at(nodes, node), "children", &child_count);
        for (size_t entry = 0; entry < child_count; entry++)
        {
            uint64_t child = 0;
            if (!tb_json_as_uint64(tb_json_at(children, entry), &child) || child >= count ||
                parents[child] != TB_MODEL_NONE)
            {
                return false;
            }
            parents[child] = (uint32_t)node;
        }
    }
    return true;
}

/* Number the nodes parents first: the roots, then the children of each in
 * turn. `order` holds the file's node of each of the model's. Returns how many
 * were reached: fewer than all when some are in a cycle. */
static size_t tb_gltf_order_nodes(const tb_json_value *nodes, size_t count, const uint32_t *parents,
                                  uint32_t *order, uint32_t *index)
{
    size_t reached = 0;

    for (size_t node = 0; node < count; node++)
    {
        if (parents[node] == TB_MODEL_NONE)
        {
            order[reached] = (uint32_t)node;
            index[node] = (uint32_t)reached;
            reached++;
        }
    }
    for (size_t place = 0; place < reached; place++)
    {
        size_t child_count = 0;
        const tb_json_value *const children =
            tb_gltf_array(tb_json_at(nodes, order[place]), "children", &child_count);
        for (size_t entry = 0; entry < child_count; entry++)
        {
            uint64_t child = 0;
            (void)tb_json_as_uint64(tb_json_at(children, entry), &child);
            order[reached] = (uint32_t)child;
            index[child] = (uint32_t)reached;
            reached++;
        }
    }
    return reached;
}

/* Mark what the file's scene shows: its roots, and all below them. A file
 * without a scene shows everything. */
static bool tb_gltf_mark_shown(const tb_gltf *gltf, const uint32_t *parents, const uint32_t *order,
                               tb_model_node *nodes, size_t count)
{
    size_t scene_count = 0;
    size_t root_count = 0;
    uint32_t scene = TB_MODEL_NONE;
    const tb_json_value *const scenes = tb_gltf_array(gltf->root, "scenes", &scene_count);

    if (!tb_gltf_index(gltf->root, "scene", scene_count, &scene))
    {
        return false;
    }
    if (scene_count == 0)
    {
        for (size_t node = 0; node < count; node++)
        {
            nodes[node].shown = true;
        }
        return true;
    }
    const tb_json_value *const roots = tb_gltf_array(
        tb_json_at(scenes, scene != TB_MODEL_NONE ? scene : 0u), "nodes", &root_count);
    for (size_t entry = 0; entry < root_count; entry++)
    {
        uint64_t root = 0;
        if (!tb_json_as_uint64(tb_json_at(roots, entry), &root) || root >= count)
        {
            return false;
        }
        nodes[gltf->node_index[root]].shown = true;
    }
    for (size_t node = 0; node < count; node++)
    {
        const uint32_t parent = parents[order[node]];
        if (parent != TB_MODEL_NONE && nodes[gltf->node_index[parent]].shown)
        {
            nodes[node].shown = true;
        }
    }
    return true;
}

/* Fill the model's nodes and its skeleton's joints from the file's. */
static tb_model_result tb_gltf_fill_nodes(tb_gltf *gltf, const tb_json_value *file,
                                          const uint32_t *parents, const uint32_t *order,
                                          tb_model_node *nodes, tb_skeleton_joint *joints)
{
    size_t skin_count = 0;

    (void)tb_gltf_array(gltf->root, "skins", &skin_count);
    for (size_t node = 0; node < gltf->node_count; node++)
    {
        const tb_json_value *const object = tb_json_at(file, order[node]);
        const uint32_t parent = parents[order[node]];
        if (!tb_gltf_index(object, "mesh", gltf->model->contents.mesh_count, &nodes[node].mesh) ||
            !tb_gltf_index(object, "skin", skin_count, &nodes[node].skin) ||
            !tb_gltf_read_transform(object, &joints[node].rest))
        {
            return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "nodes", order[node], "a broken member");
        }
        joints[node].parent =
            parent == TB_MODEL_NONE ? TB_SKELETON_NO_PARENT : gltf->node_index[parent];
        joints[node].name = tb_gltf_name(gltf, object);
        if (joints[node].name == NULL)
        {
            return tb_gltf_no_memory(gltf);
        }
        if (joints[node].name[0] == '\0')
        {
            joints[node].name = NULL;
        }
    }
    return TB_MODEL_OK;
}

/* Make the skeleton. Its inverse bind matrices are given, as identities: a
 * node of scale 0 has none, and a skin has its own. */
static tb_model_result tb_gltf_make_skeleton(tb_gltf *gltf, const tb_skeleton_joint *joints)
{
    tb_mat4 *const inverse =
        (tb_mat4 *)tb_model_alloc(gltf->scratch, gltf->node_count, sizeof(*inverse));

    if (inverse == NULL)
    {
        return tb_gltf_no_memory(gltf);
    }
    for (size_t node = 0; node < gltf->node_count; node++)
    {
        inverse[node] = tb_mat4_identity();
    }
    gltf->model->skeleton =
        tb_skeleton_create(TB_TEMPORARY(tb_skeleton_desc, .joints = joints,
                                        .joint_count = gltf->node_count, .inverse_bind = inverse));
    if (gltf->model->skeleton == NULL)
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, NULL, 0, "nodes that make no hierarchy");
    }
    gltf->model->contents.skeleton = gltf->model->skeleton;
    return TB_MODEL_OK;
}

tb_model_result tb_gltf_read_nodes(tb_gltf *gltf)
{
    const tb_json_value *const file = tb_gltf_array(gltf->root, "nodes", &gltf->node_count);
    const size_t count = gltf->node_count;

    if (count == 0)
    {
        return tb_gltf_fail(gltf, TB_MODEL_UNSUPPORTED, NULL, 0, "a file without nodes");
    }
    if (count > TB_SKELETON_MAX_JOINTS)
    {
        return tb_gltf_fail(gltf, TB_MODEL_TOO_LARGE, NULL, 0, "more nodes than a skeleton has");
    }
    uint32_t *const parents = (uint32_t *)tb_model_alloc(gltf->scratch, count, sizeof(*parents));
    uint32_t *const order = (uint32_t *)tb_model_alloc(gltf->scratch, count, sizeof(*order));
    tb_skeleton_joint *const joints =
        (tb_skeleton_joint *)tb_model_alloc(gltf->scratch, count, sizeof(*joints));
    tb_model_node *const nodes =
        (tb_model_node *)tb_model_alloc(gltf->model, count, sizeof(*nodes));
    gltf->node_index = (uint32_t *)tb_model_alloc(gltf->scratch, count, sizeof(*gltf->node_index));
    if (parents == NULL || order == NULL || joints == NULL || nodes == NULL ||
        gltf->node_index == NULL)
    {
        return tb_gltf_no_memory(gltf);
    }
    if (!tb_gltf_find_parents(file, count, parents) ||
        tb_gltf_order_nodes(file, count, parents, order, gltf->node_index) != count)
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, NULL, 0, "nodes that make no tree");
    }
    gltf->model->contents.nodes = nodes;
    gltf->model->contents.node_count = count;
    const tb_model_result filled = tb_gltf_fill_nodes(gltf, file, parents, order, nodes, joints);
    if (filled != TB_MODEL_OK)
    {
        return filled;
    }
    if (!tb_gltf_mark_shown(gltf, parents, order, nodes, count))
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, NULL, 0, "a scene that names no node");
    }
    return tb_gltf_make_skeleton(gltf, joints);
}

/* ---------------------------------------------------------------------------
 * Skins.
 * ------------------------------------------------------------------------- */

static tb_model_result tb_gltf_read_skin(tb_gltf *gltf, const tb_json_value *skin, size_t index,
                                         tb_model_skin *made)
{
    size_t count = 0;
    size_t accessor_count = 0;
    size_t matrix_count = 0;
    uint32_t accessor = TB_MODEL_NONE;
    float *matrices = NULL;
    const tb_json_value *const joints = tb_gltf_array(skin, "joints", &count);

    (void)tb_gltf_array(gltf->root, "accessors", &accessor_count);
    if (count == 0 || count > TB_SKELETON_MAX_JOINTS ||
        !tb_gltf_index(skin, "inverseBindMatrices", accessor_count, &accessor))
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "skins", index, "a broken member");
    }
    uint32_t *const nodes = (uint32_t *)tb_model_alloc(gltf->model, count, sizeof(*nodes));
    made->name = tb_gltf_name(gltf, skin);
    if (nodes == NULL || made->name == NULL)
    {
        return tb_gltf_no_memory(gltf);
    }
    for (size_t joint = 0; joint < count; joint++)
    {
        uint64_t node = 0;
        if (!tb_json_as_uint64(tb_json_at(joints, joint), &node) || node >= gltf->node_count)
        {
            return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "skins", index,
                                "a joint that is no node");
        }
        nodes[joint] = gltf->node_index[node];
    }
    if (accessor != TB_MODEL_NONE)
    {
        const tb_model_result result =
            tb_gltf_read_floats(gltf, gltf->model, accessor, 16, &matrices, &matrix_count);
        if (result != TB_MODEL_OK)
        {
            return result;
        }
        if (matrix_count < count)
        {
            return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "skins", index,
                                "fewer matrices than joints");
        }
        made->inverse_bind = (const tb_mat4 *)matrices;
    }
    else
    {
        tb_mat4 *const identities =
            (tb_mat4 *)tb_model_alloc(gltf->model, count, sizeof(*identities));
        if (identities == NULL)
        {
            return tb_gltf_no_memory(gltf);
        }
        for (size_t joint = 0; joint < count; joint++)
        {
            identities[joint] = tb_mat4_identity();
        }
        made->inverse_bind = identities;
    }
    made->joints = nodes;
    made->joint_count = count;
    return TB_MODEL_OK;
}

/* Whether a skin has every joint a mesh's vertices name. */
static bool tb_gltf_skin_fits(const tb_model_mesh *mesh, size_t joint_count)
{
    for (size_t part = 0; part < mesh->primitive_count; part++)
    {
        const tb_model_primitive *const primitive = &mesh->primitives[part];
        for (size_t vertex = 0; primitive->joints != NULL && vertex < primitive->vertex_count;
             vertex++)
        {
            for (size_t entry = 0; entry < 4u; entry++)
            {
                if (primitive->joints[vertex][entry] >= joint_count &&
                    primitive->weights[vertex][entry] > 0.0f)
                {
                    return false;
                }
            }
        }
    }
    return true;
}

tb_model_result tb_gltf_read_skins(tb_gltf *gltf)
{
    size_t count = 0;
    tb_model_contents *const contents = &gltf->model->contents;
    const tb_json_value *const skins = tb_gltf_array(gltf->root, "skins", &count);
    tb_model_skin *const made = (tb_model_skin *)tb_model_alloc(gltf->model, count, sizeof(*made));

    if (made == NULL)
    {
        return tb_gltf_no_memory(gltf);
    }
    contents->skins = made;
    contents->skin_count = count;
    for (size_t index = 0; index < count; index++)
    {
        const tb_model_result result =
            tb_gltf_read_skin(gltf, tb_json_at(skins, index), index, &made[index]);
        if (result != TB_MODEL_OK)
        {
            return result;
        }
    }
    for (size_t node = 0; node < contents->node_count; node++)
    {
        const tb_model_node *const placed = &contents->nodes[node];
        if (placed->skin != TB_MODEL_NONE && placed->mesh != TB_MODEL_NONE &&
            !tb_gltf_skin_fits(&contents->meshes[placed->mesh], made[placed->skin].joint_count))
        {
            return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "skins", placed->skin,
                                "a vertex of a joint it does not have");
        }
    }
    return TB_MODEL_OK;
}

/* ---------------------------------------------------------------------------
 * Bounds.
 * ------------------------------------------------------------------------- */

/* Widen the bounds by a primitive's vertices: each where its node is, or where
 * its joints take it. */
static void tb_gltf_measure_primitive(tb_model_contents *contents, const tb_mat4 *model,
                                      size_t node, const tb_model_primitive *primitive, bool *any)
{
    const uint32_t skin = contents->nodes[node].skin;

    for (size_t vertex = 0; vertex < primitive->vertex_count; vertex++)
    {
        tb_vec3 position = {0};
        if (skin == TB_MODEL_NONE || primitive->joints == NULL)
        {
            position = tb_mat4_transform_point(model[node], primitive->positions[vertex]);
        }
        else
        {
            const tb_model_skin *const bound = &contents->skins[skin];
            for (size_t entry = 0; entry < 4u; entry++)
            {
                const float weight = primitive->weights[vertex][entry];
                const size_t joint = primitive->joints[vertex][entry];
                if (weight > 0.0f)
                {
                    const tb_vec3 at = tb_mat4_transform_point(bound->inverse_bind[joint],
                                                               primitive->positions[vertex]);
                    position = tb_vec3_add(
                        position,
                        tb_vec3_scale(tb_mat4_transform_point(model[bound->joints[joint]], at),
                                      weight));
                }
            }
        }
        contents->low = *any ? tb_vec3_min(contents->low, position) : position;
        contents->high = *any ? tb_vec3_max(contents->high, position) : position;
        *any = true;
    }
}

tb_model_result tb_gltf_measure(tb_gltf *gltf)
{
    tb_model_contents *const contents = &gltf->model->contents;
    tb_mat4 *const model =
        (tb_mat4 *)tb_model_alloc(gltf->scratch, contents->node_count, sizeof(*model));
    bool any = false;

    if (model == NULL)
    {
        return tb_gltf_no_memory(gltf);
    }
    tb_anim_model_pose(contents->skeleton, tb_skeleton_rest_pose(contents->skeleton), model,
                       contents->node_count);
    for (size_t node = 0; node < contents->node_count; node++)
    {
        const tb_model_node *const placed = &contents->nodes[node];
        if (!placed->shown || placed->mesh == TB_MODEL_NONE)
        {
            continue;
        }
        const tb_model_mesh *const mesh = &contents->meshes[placed->mesh];
        for (size_t part = 0; part < mesh->primitive_count; part++)
        {
            tb_gltf_measure_primitive(contents, model, node, &mesh->primitives[part], &any);
        }
    }
    return TB_MODEL_OK;
}

/* ---------------------------------------------------------------------------
 * Animations.
 * ------------------------------------------------------------------------- */

/* Read one channel. `read` is false for one that is left out: of morph
 * weights, or of no node. */
static tb_model_result tb_gltf_read_channel(tb_gltf *gltf, const tb_json_value *animation,
                                            const tb_json_value *channel, size_t index,
                                            tb_anim_channel *made, bool *read)
{
    const tb_json_value *const target = tb_gltf_get(channel, "target");
    size_t sampler_count = 0;
    size_t accessor_count = 0;
    size_t value_count = 0;
    uint32_t sampler = TB_MODEL_NONE;
    uint32_t node = TB_MODEL_NONE;
    uint32_t input = TB_MODEL_NONE;
    uint32_t output = TB_MODEL_NONE;
    float *times = NULL;
    float *values = NULL;
    const tb_json_value *const samplers = tb_gltf_array(animation, "samplers", &sampler_count);

    *read = false;
    (void)tb_gltf_array(gltf->root, "accessors", &accessor_count);
    if (!tb_gltf_index(channel, "sampler", sampler_count, &sampler) || sampler == TB_MODEL_NONE ||
        !tb_gltf_index(target, "node", gltf->node_count, &node))
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "animations", index, "a broken channel");
    }
    if (tb_gltf_is(target, "path", "weights"))
    {
        gltf->model->contents.left_out |= TB_MODEL_LEFT_OUT_MORPH_TARGETS;
        return TB_MODEL_OK;
    }
    if (node == TB_MODEL_NONE)
    {
        return TB_MODEL_OK; /* an extension's target, which the format says to pass over */
    }
    const bool rotation = tb_gltf_is(target, "path", "rotation");
    const bool scale = tb_gltf_is(target, "path", "scale");
    const tb_json_value *const keys = tb_json_at(samplers, sampler);
    if ((!rotation && !scale && !tb_gltf_is(target, "path", "translation")) ||
        !tb_gltf_index(keys, "input", accessor_count, &input) || input == TB_MODEL_NONE ||
        !tb_gltf_index(keys, "output", accessor_count, &output) || output == TB_MODEL_NONE)
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "animations", index, "a broken channel");
    }
    tb_model_result result =
        tb_gltf_read_floats(gltf, gltf->scratch, input, 1, &times, &made->key_count);
    if (result != TB_MODEL_OK)
    {
        return result;
    }
    result =
        tb_gltf_read_floats(gltf, gltf->scratch, output, rotation ? 4u : 3u, &values, &value_count);
    if (result != TB_MODEL_OK)
    {
        return result;
    }
    made->interpolation = tb_gltf_is(keys, "interpolation", "STEP")          ? TB_ANIM_STEP
                          : tb_gltf_is(keys, "interpolation", "CUBICSPLINE") ? TB_ANIM_CUBIC
                                                                             : TB_ANIM_LINEAR;
    const size_t sets = made->interpolation == TB_ANIM_CUBIC ? TB_GLTF_CUBIC_SETS : 1u;
    if (value_count != made->key_count * sets)
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "animations", index,
                            "a channel of fewer values than keys");
    }
    made->joint = gltf->node_index[node];
    made->path = rotation ? TB_ANIM_ROTATION : (scale ? TB_ANIM_SCALE : TB_ANIM_TRANSLATION);
    made->times = times;
    made->values = values;
    *read = true;
    return TB_MODEL_OK;
}

static tb_model_result tb_gltf_read_animation(tb_gltf *gltf, const tb_json_value *animation,
                                              size_t index)
{
    size_t count = 0;
    size_t kept = 0;
    const char *const name = tb_gltf_name(gltf, animation);
    const tb_json_value *const channels = tb_gltf_array(animation, "channels", &count);
    tb_anim_channel *const made =
        (tb_anim_channel *)tb_model_alloc(gltf->scratch, count, sizeof(*made));

    if (made == NULL || name == NULL)
    {
        return tb_gltf_no_memory(gltf);
    }
    for (size_t channel = 0; channel < count; channel++)
    {
        bool read = false;
        const tb_model_result result = tb_gltf_read_channel(
            gltf, animation, tb_json_at(channels, channel), index, &made[kept], &read);
        if (result != TB_MODEL_OK)
        {
            return result;
        }
        if (read)
        {
            kept++;
        }
    }
    gltf->model->clips[index] = tb_anim_clip_create(
        TB_TEMPORARY(tb_anim_clip_desc, .channels = made, .channel_count = kept, .name = name));
    if (gltf->model->clips[index] == NULL)
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "animations", index,
                            "keys whose times do not increase, or two channels of one path");
    }
    return TB_MODEL_OK;
}

tb_model_result tb_gltf_read_animations(tb_gltf *gltf)
{
    size_t count = 0;
    const tb_json_value *const animations = tb_gltf_array(gltf->root, "animations", &count);

    gltf->model->clips =
        (tb_anim_clip **)tb_model_alloc(gltf->model, count, sizeof(*gltf->model->clips));
    if (gltf->model->clips == NULL)
    {
        return tb_gltf_no_memory(gltf);
    }
    gltf->model->contents.clips = gltf->model->clips;
    gltf->model->contents.clip_count = count;
    for (size_t index = 0; index < count; index++)
    {
        const tb_model_result result =
            tb_gltf_read_animation(gltf, tb_json_at(animations, index), index);
        if (result != TB_MODEL_OK)
        {
            return result;
        }
    }
    return TB_MODEL_OK;
}
