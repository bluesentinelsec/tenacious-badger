/* Models read from glTF 2.0: a file of an art tool, from a pack and from the
 * disk; a small document whose every value is known; and that document
 * damaged in each way that a reader must refuse. */
#include "badger/allocator.h"
#include "badger/bitmap.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/model.h"
#include "badger/path.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/test.h"
#include "badger/vfs.h"
#include "badger/zip.h"
#include "test_allocator.h"
#include "test_data.h"

#include <math.h>
#include <string.h>

extern const tb_test_file tb_gltf_files[];
extern const size_t tb_gltf_files_count;

/* -------------------------------------------------------------------------
 * A document of known values: a square of two joints that waves.
 * ------------------------------------------------------------------------- */

/* Its binary chunk; every member begins at a multiple of 4. */
typedef struct sample_binary
{
    float positions[4][3]; /* at 0 */
    uint16_t indices[6];   /* at 48 */
    uint8_t joints[4][4];  /* at 60 */
    float weights[4][4];   /* at 76 */
    float times[2];        /* at 140 */
    float turns[2][4];     /* at 148 */
    float inverse[2][16];  /* at 180 */
    uint8_t sparse[4];     /* at 308 */
    float moved[3];        /* at 312 */
    int8_t small[4][4];    /* at 324 */
} sample_binary;

static const sample_binary binary = {
    .positions = {{-1, 0, 0}, {1, 0, 0}, {1, 2, 0}, {-1, 2, 0}},
    .indices = {0, 1, 2, 0, 2, 3},
    .joints = {{0, 0, 0, 0}, {0, 1, 0, 0}, {1, 0, 0, 0}, {1, 0, 0, 0}},
    .weights = {{2, 0, 0, 0}, {0.5f, 0.5f, 0, 0}, {1, 0, 0, 0}, {0, 0, 0, 0}},
    .times = {0, 2},
    .turns = {{0, 0, 0, 1}, {0, 0, 1, 0}},
    .inverse = {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1},
                {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -1, 0, 1}},
    .sparse = {2, 0, 0, 0},
    .moved = {5, 6, 7},
    .small = {{127, 0, 0, 0}, {0, 127, 0, 0}, {0, 0, -127, 0}, {0, 0, -128, 0}}};

static const char document[] =
    "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[2]}],"
    "\"nodes\":[{\"name\":\"tip\",\"translation\":[0,1,0]},"
    "{\"name\":\"body\",\"mesh\":0,\"skin\":0},"
    "{\"name\":\"root\",\"children\":[3,1]},"
    "{\"name\":\"arm\",\"children\":[0]},"
    "{\"name\":\"hidden\",\"mesh\":0,\"translation\":[100,0,0]}],"
    "\"meshes\":[{\"name\":\"square\",\"primitives\":[{\"attributes\":"
    "{\"POSITION\":0,\"JOINTS_0\":2,\"WEIGHTS_0\":3},\"indices\":1,\"material\":0}]}],"
    "\"materials\":[{\"name\":\"paint\",\"pbrMetallicRoughness\":"
    "{\"baseColorFactor\":[0.5,0.25,1,0.75],\"metallicFactor\":0.25,\"roughnessFactor\":0.5},"
    "\"emissiveFactor\":[1,0.5,0],\"alphaMode\":\"MASK\",\"alphaCutoff\":0.25,"
    "\"doubleSided\":true,\"extensions\":{\"KHR_materials_emissive_strength\":"
    "{\"emissiveStrength\":4},\"KHR_materials_unlit\":{}}}],"
    "\"skins\":[{\"name\":\"rig\",\"joints\":[3,0],\"inverseBindMatrices\":6}],"
    "\"animations\":[{\"name\":\"wave\",\"channels\":[{\"sampler\":0,\"target\":"
    "{\"node\":0,\"path\":\"rotation\"}}],\"samplers\":[{\"input\":4,\"output\":5}]}],"
    "\"accessors\":["
    "{\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"},"
    "{\"bufferView\":1,\"componentType\":5123,\"count\":6,\"type\":\"SCALAR\"},"
    "{\"bufferView\":2,\"componentType\":5121,\"count\":4,\"type\":\"VEC4\"},"
    "{\"bufferView\":3,\"componentType\":5126,\"count\":4,\"type\":\"VEC4\"},"
    "{\"bufferView\":4,\"componentType\":5126,\"count\":2,\"type\":\"SCALAR\"},"
    "{\"bufferView\":5,\"componentType\":5126,\"count\":2,\"type\":\"VEC4\"},"
    "{\"bufferView\":6,\"componentType\":5126,\"count\":2,\"type\":\"MAT4\"}],"
    "\"bufferViews\":["
    "{\"buffer\":0,\"byteLength\":48},"
    "{\"buffer\":0,\"byteOffset\":48,\"byteLength\":12},"
    "{\"buffer\":0,\"byteOffset\":60,\"byteLength\":16},"
    "{\"buffer\":0,\"byteOffset\":76,\"byteLength\":64},"
    "{\"buffer\":0,\"byteOffset\":140,\"byteLength\":8},"
    "{\"buffer\":0,\"byteOffset\":148,\"byteLength\":32},"
    "{\"buffer\":0,\"byteOffset\":180,\"byteLength\":128},"
    "{\"buffer\":0,\"byteOffset\":308,\"byteLength\":4},"
    "{\"buffer\":0,\"byteOffset\":312,\"byteLength\":12},"
    "{\"buffer\":0,\"byteOffset\":324,\"byteLength\":16,\"byteStride\":4}],"
    "\"buffers\":[{\"byteLength\":340}]}";

/* Room for a document changed by a test, and for its file. */
#define TEXT_CAPACITY 8192u
#define FILE_CAPACITY (TEXT_CAPACITY + sizeof(sample_binary) + 64u)

static void put_word(uint8_t *bytes, size_t at, size_t word)
{
    for (size_t byte = 0; byte < 4; byte++)
    {
        bytes[at + byte] = (uint8_t)(word >> (8u * byte));
    }
}

/* Write a .glb of a text and the sample's binary chunk; return its length. */
static size_t write_glb(uint8_t file[FILE_CAPACITY], const char *text)
{
    const size_t text_length = tb_str_length(text);
    const size_t padded = (text_length + 3u) / 4u * 4u;
    const size_t total = 12u + 8u + padded + 8u + sizeof(binary);

    TB_TEST_REQUIRE_UINT(text_length, <, TEXT_CAPACITY);
    memcpy(file, "glTF", 4);
    put_word(file, 4, 2);
    put_word(file, 8, total);
    put_word(file, 12, padded);
    memcpy(file + 16, "JSON", 4);
    memset(file + 20, ' ', padded);
    memcpy(file + 20, text, text_length);
    put_word(file, 20 + padded, sizeof(binary));
    memcpy(file + 24 + padded, "BIN\0", 4);
    memcpy(file + 28 + padded, &binary, sizeof(binary));
    return total;
}

/* The document with one part of it replaced. */
static void change(char text[TEXT_CAPACITY], const char *from, const char *to)
{
    char before[TEXT_CAPACITY] = {0};

    (void)tb_fmt_buffer(before, sizeof(before), "%s", text[0] != '\0' ? text : document);
    const size_t found = tb_str_find(before, 0, TB_STR_END, from);
    TB_TEST_REQUIRE_UINT(found, !=, TB_STR_NOT_FOUND);
    (void)tb_fmt_buffer(text, TEXT_CAPACITY, "%.*s%s%s", (int)found, before, to,
                        before + found + tb_str_length(from));
}

static tb_model_result decode(const char *text, const tb_model_decode_options *options,
                              tb_model **model, tb_model_error *error)
{
    uint8_t file[FILE_CAPACITY] = {0};
    const size_t length = write_glb(file, text);
    return tb_model_decode(file, length, NULL, options, NULL, model, error);
}

static tb_model *decode_well(const char *text)
{
    tb_model *model = NULL;
    tb_model_error error = TB_ZERO;
    TB_TEST_REQUIRE_UINT(decode(text, NULL, &model, &error), ==, TB_MODEL_OK);
    TB_TEST_EXPECT_STRING(error.message, ==, "");
    TB_TEST_REQUIRE_POINTER(model, !=, NULL);
    return model;
}

/* The width of a model's first image. */
static uint32_t image_width(const tb_model_contents *contents)
{
    tb_bitmap_info info = {0};
    tb_bitmap_info_of(contents->images[0].bitmap, &info);
    return info.width;
}

static void expect_vec3(tb_vec3 actual, float x, float y, float z)
{
    TB_TEST_EXPECT_FLOAT_NEAR(actual.x, x, 1e-5f);
    TB_TEST_EXPECT_FLOAT_NEAR(actual.y, y, 1e-5f);
    TB_TEST_EXPECT_FLOAT_NEAR(actual.z, z, 1e-5f);
}

/* -------------------------------------------------------------------------
 * What a document holds.
 * ------------------------------------------------------------------------- */

/* Nodes are numbered parents first, whatever the file's order, and only what
 * the scene names is shown. */
TB_TEST(model, nodes_are_a_skeleton_with_parents_first)
{
    tb_model *const model = decode_well(document);
    const tb_model_contents *const contents = tb_model_contents_of(model);

    TB_TEST_REQUIRE_UINT(contents->node_count, ==, 5);
    TB_TEST_REQUIRE_UINT(tb_skeleton_joint_count(contents->skeleton), ==, 5);
    const uint32_t root = tb_skeleton_find(contents->skeleton, "root");
    const uint32_t arm = tb_skeleton_find(contents->skeleton, "arm");
    const uint32_t tip = tb_skeleton_find(contents->skeleton, "tip");
    const uint32_t body = tb_skeleton_find(contents->skeleton, "body");
    const uint32_t hidden = tb_skeleton_find(contents->skeleton, "hidden");
    TB_TEST_EXPECT_UINT(tb_skeleton_parent(contents->skeleton, tip), ==, arm);
    TB_TEST_EXPECT_UINT(tb_skeleton_parent(contents->skeleton, arm), ==, root);
    TB_TEST_EXPECT_UINT(tb_skeleton_parent(contents->skeleton, root), ==, TB_SKELETON_NO_PARENT);
    TB_TEST_EXPECT(root < arm && arm < tip);
    expect_vec3(tb_skeleton_rest_pose(contents->skeleton)[tip].translation, 0, 1, 0);
    TB_TEST_EXPECT(contents->nodes[root].shown && contents->nodes[tip].shown);
    TB_TEST_EXPECT(!contents->nodes[hidden].shown);
    TB_TEST_EXPECT_UINT(contents->nodes[body].mesh, ==, 0);
    TB_TEST_EXPECT_UINT(contents->nodes[body].skin, ==, 0);
    TB_TEST_EXPECT_UINT(contents->nodes[root].mesh, ==, TB_MODEL_NONE);
    TB_TEST_EXPECT_UINT(contents->left_out, ==, 0);
    tb_model_destroy(model);
}

/* A skin's joints are the model's nodes, weights are brought to a sum of 1,
 * and the bounds are of the skinned square, not of the hidden one. */
TB_TEST(model, a_skin_names_nodes_and_its_weights_sum_to_one)
{
    tb_model *const model = decode_well(document);
    const tb_model_contents *const contents = tb_model_contents_of(model);

    TB_TEST_REQUIRE_UINT(contents->skin_count, ==, 1);
    const tb_model_skin *const skin = &contents->skins[0];
    TB_TEST_EXPECT_STRING(skin->name, ==, "rig");
    TB_TEST_REQUIRE_UINT(skin->joint_count, ==, 2);
    TB_TEST_EXPECT_UINT(skin->joints[0], ==, tb_skeleton_find(contents->skeleton, "arm"));
    TB_TEST_EXPECT_UINT(skin->joints[1], ==, tb_skeleton_find(contents->skeleton, "tip"));
    TB_TEST_EXPECT_FLOAT(skin->inverse_bind[1].columns[3].y, ==, -1.0f);
    const tb_model_primitive *const square = &contents->meshes[0].primitives[0];
    TB_TEST_REQUIRE(square->joints != NULL && square->weights != NULL);
    for (size_t vertex = 0; vertex < square->vertex_count; vertex++)
    {
        const float *const weight = square->weights[vertex];
        TB_TEST_EXPECT_FLOAT_NEAR(weight[0] + weight[1] + weight[2] + weight[3], 1.0f, 1e-6f);
    }
    expect_vec3(contents->low, -1, 0, 0);
    expect_vec3(contents->high, 1, 2, 0);
    tb_model_destroy(model);
}

/* Without normals, each triangle gets its own: no vertex is shared. */
TB_TEST(model, triangles_without_normals_are_flat)
{
    tb_model *const model = decode_well(document);
    const tb_model_mesh *const mesh = &tb_model_contents_of(model)->meshes[0];
    const tb_model_primitive *const square = &mesh->primitives[0];

    TB_TEST_EXPECT_STRING(mesh->name, ==, "square");
    TB_TEST_REQUIRE_UINT(square->vertex_count, ==, 6);
    TB_TEST_REQUIRE_UINT(square->index_count, ==, 6);
    for (uint32_t vertex = 0; vertex < 6; vertex++)
    {
        const float *const expected = binary.positions[binary.indices[vertex]];
        TB_TEST_EXPECT_UINT(square->indices[vertex], ==, vertex);
        expect_vec3(square->normals[vertex], 0, 0, 1);
        expect_vec3(square->positions[vertex], expected[0], expected[1], expected[2]);
        TB_TEST_EXPECT_UINT(square->joints[vertex][0], ==,
                            binary.joints[binary.indices[vertex]][0]);
    }
    tb_model_destroy(model);
}

TB_TEST(model, a_material_keeps_its_factors)
{
    tb_model *const model = decode_well(document);
    const tb_model_contents *const contents = tb_model_contents_of(model);

    TB_TEST_REQUIRE_UINT(contents->material_count, ==, 2);
    const tb_model_material *const paint = &contents->materials[0];
    TB_TEST_EXPECT_STRING(paint->name, ==, "paint");
    TB_TEST_EXPECT_FLOAT(paint->base_color_factor.y, ==, 0.25f);
    TB_TEST_EXPECT_FLOAT(paint->base_color_factor.w, ==, 0.75f);
    TB_TEST_EXPECT_FLOAT(paint->metallic, ==, 0.25f);
    TB_TEST_EXPECT_FLOAT(paint->roughness, ==, 0.5f);
    expect_vec3(paint->emissive_factor, 4, 2, 0);
    TB_TEST_EXPECT_UINT(paint->alpha, ==, TB_MODEL_ALPHA_MASK);
    TB_TEST_EXPECT_FLOAT(paint->alpha_cutoff, ==, 0.25f);
    TB_TEST_EXPECT(paint->double_sided && paint->unlit);
    TB_TEST_EXPECT_UINT(paint->base_color, ==, TB_MODEL_NONE);
    /* The last is what the format gives a primitive that names none. */
    TB_TEST_EXPECT_FLOAT(contents->materials[1].metallic, ==, 1.0f);
    TB_TEST_EXPECT(!contents->materials[1].double_sided);
    tb_model_destroy(model);
}

/* Clips play on the model's skeleton. */
TB_TEST(model, an_animation_moves_its_node)
{
    tb_model *const model = decode_well(document);
    const tb_model_contents *const contents = tb_model_contents_of(model);
    const uint32_t tip = tb_skeleton_find(contents->skeleton, "tip");
    tb_anim_transform pose[5] = TB_ZERO;

    TB_TEST_EXPECT_UINT(tb_model_find_clip(model, "wave"), ==, 0);
    TB_TEST_EXPECT_UINT(tb_model_find_clip(model, "walk"), ==, TB_MODEL_NONE);
    TB_TEST_REQUIRE_UINT(contents->clip_count, ==, 1);
    TB_TEST_EXPECT_FLOAT(tb_anim_clip_duration(contents->clips[0]), ==, 2.0f);
    tb_anim_clip_sample(contents->clips[0], contents->skeleton, 1.0f, TB_ANIM_CLAMP, pose, 5);
    TB_TEST_EXPECT_FLOAT_NEAR(pose[tip].rotation.z, sqrtf(0.5f), 1e-5f);
    expect_vec3(pose[tip].translation, 0, 1, 0);
    tb_model_destroy(model);
}

/* -------------------------------------------------------------------------
 * The forms data comes in.
 * ------------------------------------------------------------------------- */

TB_TEST(model, strips_and_fans_become_triangles)
{
    static const struct
    {
        const char *mode;
        uint32_t indices[12];
    } forms[] = {/* The run is 0 1 2 0 2 3: four triangles, every other one turned. */
                 {"\"mode\":5,\"indices\":1", {0, 1, 2, 1, 0, 2, 2, 0, 2, 0, 3, 2}},
                 {"\"mode\":6,\"indices\":1", {0, 1, 2, 0, 2, 0, 0, 0, 2, 0, 2, 3}}};

    for (size_t form = 0; form < TB_TEST_COUNT_OF(forms); form++)
    {
        char text[TEXT_CAPACITY] = {0};
        change(text, "\"indices\":1", forms[form].mode);
        change(text, "\"POSITION\":0,", "\"POSITION\":0,\"NORMAL\":0,");
        tb_model *const model = decode_well(text);
        const tb_model_primitive *const made =
            &tb_model_contents_of(model)->meshes[0].primitives[0];
        TB_TEST_REQUIRE_UINT(made->index_count, ==, 12);
        TB_TEST_EXPECT_UINT(made->vertex_count, ==, 4);
        TB_TEST_EXPECT_BYTES(made->indices, forms[form].indices, sizeof(forms[form].indices));
        tb_model_destroy(model);
    }
}

/* Vertices without indices are drawn in turn. */
TB_TEST(model, vertices_without_indices_are_drawn_in_turn)
{
    char text[TEXT_CAPACITY] = {0};
    change(text, "\"indices\":1,", "\"mode\":5,");
    tb_model *const model = decode_well(text);
    TB_TEST_EXPECT_UINT(tb_model_contents_of(model)->meshes[0].primitives[0].index_count, ==, 6);
    tb_model_destroy(model);
}

/* A sparse accessor replaces some elements of a dense one, or of zeros. */
TB_TEST(model, a_sparse_accessor_replaces_elements)
{
    static const char *const bases[] = {"\"bufferView\":0,", ""};
    static const char sparse[] =
        "\"sparse\":{\"count\":1,\"indices\":{\"bufferView\":7,\"componentType\":5121},"
        "\"values\":{\"bufferView\":8}},\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"";

    for (size_t base = 0; base < TB_TEST_COUNT_OF(bases); base++)
    {
        char text[TEXT_CAPACITY] = {0};
        char accessor[TEXT_CAPACITY] = {0};
        (void)tb_fmt_buffer(accessor, sizeof(accessor), "%s%s", bases[base], sparse);
        change(text, "\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"",
               accessor);
        change(text, "\"POSITION\":0,", "\"POSITION\":0,\"NORMAL\":0,");
        tb_model *const model = decode_well(text);
        const tb_model_primitive *const made =
            &tb_model_contents_of(model)->meshes[0].primitives[0];
        TB_TEST_REQUIRE_UINT(made->vertex_count, ==, 4);
        expect_vec3(made->positions[2], 5, 6, 7);
        expect_vec3(made->positions[1], base == 0 ? 1.0f : 0.0f, 0, 0);
        /* A normal of no length points up. */
        expect_vec3(made->normals[0], base == 0 ? -1.0f : 0.0f, base == 0 ? 0.0f : 1.0f, 0);
        tb_model_destroy(model);
    }
}

/* Quantized normals: signed bytes, normalized, in a view with a stride. */
TB_TEST(model, normalized_integers_become_floats)
{
    char text[TEXT_CAPACITY] = {0};
    change(text, "\"type\":\"MAT4\"}],",
           "\"type\":\"MAT4\"},{\"bufferView\":9,\"componentType\":5120,\"normalized\":true,"
           "\"count\":4,\"type\":\"VEC3\"}],\"extensionsRequired\":[\"KHR_mesh_quantization\"],");
    change(text, "\"POSITION\":0,", "\"POSITION\":0,\"NORMAL\":7,");
    tb_model *const model = decode_well(text);
    const tb_model_primitive *const made = &tb_model_contents_of(model)->meshes[0].primitives[0];
    expect_vec3(made->normals[0], 1, 0, 0);
    expect_vec3(made->normals[1], 0, 1, 0);
    expect_vec3(made->normals[2], 0, 0, -1);
    expect_vec3(made->normals[3], 0, 0, -1);
    tb_model_destroy(model);
}

/* A node's matrix is split into what a pose holds, a mirror included. */
TB_TEST(model, a_nodes_matrix_is_split)
{
    static const struct
    {
        const char *matrix;
        tb_vec3 scale;
    } cases[] = {{"\"matrix\":[0,2,0,0,-3,0,0,0,0,0,4,0,7,8,9,1]", {2, 3, 4}},
                 {"\"matrix\":[0,-2,0,0,-3,0,0,0,0,0,4,0,7,8,9,1]", {-2, 3, 4}},
                 {"\"matrix\":[1,0,0,0,0,0,0,0,0,0,1,0,7,8,9,1]", {1, 0, 1}}};

    for (size_t index = 0; index < TB_TEST_COUNT_OF(cases); index++)
    {
        char text[TEXT_CAPACITY] = {0};
        change(text, "\"translation\":[0,1,0]", cases[index].matrix);
        tb_model *const model = decode_well(text);
        const tb_model_contents *const contents = tb_model_contents_of(model);
        const uint32_t tip = tb_skeleton_find(contents->skeleton, "tip");
        const tb_anim_transform *const rest = &tb_skeleton_rest_pose(contents->skeleton)[tip];
        expect_vec3(rest->translation, 7, 8, 9);
        expect_vec3(rest->scale, cases[index].scale.x, cases[index].scale.y, cases[index].scale.z);
        if (index < 2)
        {
            /* The Y axis lands on -X, three times as long. */
            expect_vec3(tb_quat_rotate(rest->rotation, TB_LITERAL(tb_vec3){0, 1, 0}), -1, 0, 0);
        }
        tb_model_destroy(model);
    }
}

/* Textures: an image in a data URI, and one transform for the material. */
TB_TEST(model, a_material_names_its_images)
{
    /* One pixel of 0x40, 0x80, 0xC0. */
    static const char image[] =
        "{\"asset\":{\"version\":\"2.0\"},\"nodes\":[{}],\"cameras\":[{}],"
        "\"extensionsUsed\":[\"VENDOR_unknown\"],"
        "\"images\":[{\"name\":\"dot\",\"uri\":\"data:image/png;base64,"
        "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAIAAACQd1PeAAAADElEQVR42mNwaDgAAAKEAYEYanSHAAAAAElFTkSu"
        "QmCC\"}],\"samplers\":[{\"wrapS\":33071}],\"textures\":[{\"source\":0,\"sampler\":0},"
        "{\"source\":0}],"
        "\"materials\":[{\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":0,"
        "\"extensions\":{\"KHR_texture_transform\":{\"scale\":[2,3],\"offset\":[0.5,0.25],"
        "\"rotation\":1}}},\"metallicRoughnessTexture\":{\"index\":1}},"
        "\"normalTexture\":{\"index\":1,\"scale\":0.5,\"texCoord\":1},"
        "\"occlusionTexture\":{\"index\":1,\"strength\":0.75},\"emissiveTexture\":{\"index\":1},"
        "\"alphaMode\":\"BLEND\"}]}";
    tb_model *model = decode_well(image);
    const tb_model_contents *contents = tb_model_contents_of(model);
    const tb_model_material *material = &contents->materials[0];

    TB_TEST_REQUIRE_UINT(contents->image_count, ==, 1);
    TB_TEST_EXPECT_STRING(contents->images[0].name, ==, "dot");
    TB_TEST_REQUIRE_UINT(image_width(contents), ==, 1);
    TB_TEST_EXPECT_UINT(material->base_color, ==, 0);
    TB_TEST_EXPECT_UINT(material->metallic_roughness, ==, 0);
    TB_TEST_EXPECT_UINT(material->normal, ==, 0);
    TB_TEST_EXPECT_UINT(material->occlusion, ==, 0);
    TB_TEST_EXPECT_UINT(material->emissive, ==, 0);
    TB_TEST_EXPECT_FLOAT(material->normal_scale, ==, 0.5f);
    TB_TEST_EXPECT_FLOAT(material->occlusion_strength, ==, 0.75f);
    TB_TEST_EXPECT_FLOAT(material->uv_scale.y, ==, 3.0f);
    TB_TEST_EXPECT_FLOAT(material->uv_offset.x, ==, 0.5f);
    TB_TEST_EXPECT_UINT(material->alpha, ==, TB_MODEL_ALPHA_BLEND);
    TB_TEST_EXPECT_HEX(contents->left_out, ==,
                       TB_MODEL_LEFT_OUT_CAMERAS | TB_MODEL_LEFT_OUT_EXTENSIONS |
                           TB_MODEL_LEFT_OUT_TEXTURE_CLAMPING | TB_MODEL_LEFT_OUT_TEXTURE_ROTATION |
                           TB_MODEL_LEFT_OUT_TEXTURE_SETS);
    /* A file without scenes shows everything. */
    TB_TEST_EXPECT(contents->nodes[0].shown);
    tb_model_destroy(model);

    /* For a server: the same without its images. */
    model = NULL;
    TB_TEST_REQUIRE_UINT(
        decode(image, TB_TEMPORARY(tb_model_decode_options, .no_images = true), &model, NULL), ==,
        TB_MODEL_OK);
    contents = tb_model_contents_of(model);
    TB_TEST_EXPECT_UINT(contents->image_count, ==, 0);
    TB_TEST_EXPECT_UINT(contents->materials[0].base_color, ==, TB_MODEL_NONE);
    tb_model_destroy(model);
}

/* Glass and water, by the three extensions that say how light goes through, and
 * what a material is that has none of them. */
TB_TEST(model, a_material_says_how_light_goes_through)
{
    static const char glass[] =
        "{\"asset\":{\"version\":\"2.0\"},\"nodes\":[{}],"
        "\"extensionsRequired\":[\"KHR_materials_transmission\",\"KHR_materials_ior\","
        "\"KHR_materials_volume\"],\"materials\":[{\"extensions\":{"
        "\"KHR_materials_transmission\":{\"transmissionFactor\":0.75,"
        "\"transmissionTexture\":{\"index\":0}},"
        "\"KHR_materials_ior\":{\"ior\":1.25},"
        "\"KHR_materials_volume\":{\"thicknessFactor\":2,\"attenuationDistance\":0.5,"
        "\"attenuationColor\":[0.25,0.5,1]}}},{}]}";
    tb_model *const model = decode_well(glass);
    const tb_model_contents *const contents = tb_model_contents_of(model);

    TB_TEST_EXPECT_FLOAT(contents->materials[0].transmission, ==, 0.75f);
    TB_TEST_EXPECT_FLOAT(contents->materials[0].index_of_refraction, ==, 1.25f);
    TB_TEST_EXPECT_FLOAT(contents->materials[0].thickness, ==, 2.0f);
    TB_TEST_EXPECT_FLOAT(contents->materials[0].attenuation_distance, ==, 0.5f);
    expect_vec3(contents->materials[0].attenuation_color, 0.25f, 0.5f, 1.0f);
    TB_TEST_EXPECT_FLOAT(contents->materials[1].transmission, ==, 0.0f);
    TB_TEST_EXPECT_FLOAT(contents->materials[1].index_of_refraction, ==, 1.5f);
    expect_vec3(contents->materials[1].attenuation_color, 1.0f, 1.0f, 1.0f);
    TB_TEST_EXPECT_HEX(contents->left_out, ==, TB_MODEL_LEFT_OUT_TRANSMISSION_TEXTURES);
    tb_model_destroy(model);
}

/* What is left out is said. */
TB_TEST(model, what_is_left_out_is_said)
{
    char text[TEXT_CAPACITY] = {0};
    change(text, "\"WEIGHTS_0\":3}",
           "\"WEIGHTS_0\":3,\"JOINTS_1\":2,\"COLOR_0\":3},\"targets\":[]");
    change(text, "\"channels\":[",
           "\"channels\":[{\"sampler\":0,\"target\":{\"node\":1,\"path\":\"weights\"}},"
           "{\"sampler\":0,\"target\":{\"path\":\"pointer\"}},");
    tb_model *const model = decode_well(text);
    TB_TEST_EXPECT_HEX(tb_model_contents_of(model)->left_out, ==,
                       TB_MODEL_LEFT_OUT_MORPH_TARGETS | TB_MODEL_LEFT_OUT_MORE_JOINTS |
                           TB_MODEL_LEFT_OUT_VERTEX_COLORS);
    TB_TEST_EXPECT_UINT(tb_model_contents_of(model)->clip_count, ==, 1);
    tb_model_destroy(model);
}

/* Steps hold, and a skin without matrices was bound where its joints are the
 * origin. */
TB_TEST(model, steps_and_a_skin_without_matrices)
{
    char text[TEXT_CAPACITY] = {0};
    tb_anim_transform pose[5] = TB_ZERO;
    change(text, "\"input\":4,", "\"interpolation\":\"STEP\",\"input\":4,");
    change(text, ",\"inverseBindMatrices\":6", "");
    tb_model *const model = decode_well(text);
    const tb_model_contents *const contents = tb_model_contents_of(model);
    const uint32_t tip = tb_skeleton_find(contents->skeleton, "tip");
    tb_anim_clip_sample(contents->clips[0], contents->skeleton, 1.9f, TB_ANIM_CLAMP, pose, 5);
    TB_TEST_EXPECT_FLOAT(pose[tip].rotation.w, ==, 1.0f);
    TB_TEST_EXPECT_FLOAT(contents->skins[0].inverse_bind[1].columns[3].y, ==, 0.0f);
    tb_model_destroy(model);
}

/* -------------------------------------------------------------------------
 * Files.
 * ------------------------------------------------------------------------- */

static const tb_test_file *fixture(const char *name)
{
    for (size_t index = 0; index < tb_gltf_files_count; index++)
    {
        if (tb_str_equal(tb_gltf_files[index].name, name))
        {
            return &tb_gltf_files[index];
        }
    }
    TB_TEST_REQUIRE(false);
    return NULL;
}

/* What the coin of Kenney's Platformer Kit holds. */
static void expect_coin(tb_model *model)
{
    const tb_model_contents *const contents = tb_model_contents_of(model);
    TB_TEST_REQUIRE_UINT(contents->image_count, ==, 1);
    TB_TEST_EXPECT_UINT(image_width(contents), ==, 512);
    TB_TEST_REQUIRE_UINT(contents->mesh_count, >=, 1);
    TB_TEST_EXPECT_UINT(contents->meshes[0].primitives[0].index_count, >, 100);
    TB_TEST_EXPECT_UINT(contents->materials[0].base_color, ==, 0);
    TB_TEST_EXPECT(contents->high.y > contents->low.y);
    TB_TEST_EXPECT_UINT(contents->left_out, ==, 0);
}

/* A model in a pack finds its texture in the pack, beside it. */
TB_TEST(model, a_model_loads_from_a_pack)
{
    static const char *const names[][2] = {
        {"coin-gold.glb", "models/coin-gold.glb"},
        {"Textures/colormap.png", "models/Textures/colormap.png"}};
    tb_stream buffer = {0};
    size_t length = 0;
    tb_model *model = NULL;
    tb_model_error error = TB_ZERO;
    tb_vfs *const vfs = tb_vfs_create(NULL);

    tb_stream_open_buffer(NULL, &buffer);
    tb_zip_writer *const writer = tb_zip_writer_create(&buffer, NULL);
    for (size_t index = 0; index < TB_TEST_COUNT_OF(names); index++)
    {
        const tb_test_file *const file = fixture(names[index][0]);
        const tb_zip_entry entry = {.name = names[index][1],
                                    .name_length = tb_str_length(names[index][1]),
                                    .type = TB_ZIP_FILE,
                                    .method = TB_ZIP_DEFLATED,
                                    .size = file->length};
        TB_TEST_REQUIRE_UINT(tb_zip_write_entry(writer, &entry, 6), ==, TB_ZIP_OK);
        TB_TEST_REQUIRE_UINT(tb_zip_write_data(writer, file->bytes, file->length), ==, TB_ZIP_OK);
    }
    TB_TEST_REQUIRE_UINT(tb_zip_writer_finish(writer), ==, TB_ZIP_OK);
    tb_zip_writer_destroy(writer);
    const unsigned char *const pack = tb_stream_buffer_bytes(&buffer, &length);
    TB_TEST_REQUIRE_UINT(tb_vfs_mount_archive_memory(vfs, "", 0, pack, length, NULL, 0), ==,
                         TB_VFS_OK);
    TB_TEST_REQUIRE_UINT(tb_model_load(vfs, "models/coin-gold.glb", NULL, NULL, &model, &error), ==,
                         TB_MODEL_OK);
    expect_coin(model);
    tb_model_destroy(model);
    TB_TEST_EXPECT_UINT(tb_model_load(vfs, "models/none.glb", NULL, NULL, &model, &error), ==,
                        TB_MODEL_NOT_FOUND);
    TB_TEST_EXPECT_POINTER(model, ==, NULL);
    TB_TEST_EXPECT_STRING(error.message, ==, "models/none.glb: no such file");
    /* From memory, the name says where the texture is. */
    const tb_test_file *const coin = fixture("coin-gold.glb");
    TB_TEST_REQUIRE_UINT(tb_model_decode(coin->bytes, coin->length, vfs,
                                         TB_TEMPORARY(tb_model_decode_options,
                                                      .name = "models/other/../coin-gold.glb"),
                                         NULL, &model, &error),
                         ==, TB_MODEL_OK);
    expect_coin(model);
    tb_model_destroy(model);
    TB_TEST_EXPECT_UINT(
        tb_model_decode(coin->bytes, coin->length, vfs,
                        TB_TEMPORARY(tb_model_decode_options, .name = "elsewhere/coin.glb"), NULL,
                        &model, &error),
        ==, TB_MODEL_NOT_FOUND);
    TB_TEST_EXPECT_STRING(error.message, ==,
                          "elsewhere/coin.glb: elsewhere/Textures/colormap.png: no such file");
    tb_vfs_destroy(vfs);
    (void)tb_stream_close(&buffer);
}

/* A model on the disk finds its texture on the disk. */
TB_TEST(model, a_model_loads_from_the_disk)
{
    static const char *const names[] = {"coin-gold.glb", "Textures/colormap.png"};
    static char root[32768];
    static char paths[2][33000];
    static char folder[33000];
    tb_model *model = NULL;
    tb_model_error error = TB_ZERO;

    TB_TEST_REQUIRE_UINT(tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, root, sizeof(root)), ==,
                         TB_FS_OK);
    (void)tb_fmt_buffer(folder, sizeof(folder), "%s/Textures", root);
    TB_TEST_REQUIRE_UINT(
        tb_fs_make_directories(TB_LITERAL(tb_path_view){folder, tb_str_length(folder)}), ==,
        TB_FS_OK);
    for (size_t index = 0; index < 2; index++)
    {
        const tb_test_file *const file = fixture(names[index]);
        (void)tb_fmt_buffer(paths[index], sizeof(paths[index]), "%s/%s", root, names[index]);
        TB_TEST_REQUIRE_UINT(
            tb_fs_write_file(TB_LITERAL(tb_path_view){paths[index], tb_str_length(paths[index])},
                             file->bytes, file->length),
            ==, TB_FS_OK);
    }
    TB_TEST_EXPECT_UINT(tb_model_load(NULL, paths[0], NULL, NULL, &model, &error), ==, TB_MODEL_OK);
    TB_TEST_EXPECT_STRING(error.message, ==, "");
    if (model != NULL)
    {
        expect_coin(model);
    }
    tb_model_destroy(model);
    TB_TEST_EXPECT_UINT(tb_model_load(NULL, folder, NULL, NULL, &model, &error), !=, TB_MODEL_OK);
    TB_TEST_EXPECT_UINT(tb_model_load(NULL, paths[0],
                                      TB_TEMPORARY(tb_model_decode_options, .max_bytes = 100), NULL,
                                      &model, &error),
                        ==, TB_MODEL_TOO_LARGE);
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){paths[1], tb_str_length(paths[1])});
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){folder, tb_str_length(folder)});
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){paths[0], tb_str_length(paths[0])});
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){root, tb_str_length(root)});
}

/* -------------------------------------------------------------------------
 * Refusals.
 * ------------------------------------------------------------------------- */

typedef struct damage
{
    const char *from;
    const char *to;
    tb_model_result result;
    const char *message; /* a part of it */
} damage;

static const damage damages[] = {
    {"\"2.0\"", "\"1.0\"", TB_MODEL_UNSUPPORTED, "another version"},
    {"{\"asset\"", "[{\"asset\"", TB_MODEL_MALFORMED, "line 1"},
    {"\"scene\":0", "\"scene\":7", TB_MODEL_MALFORMED, "a scene that names no node"},
    {"\"nodes\":[2]}", "\"nodes\":[9]}", TB_MODEL_MALFORMED, "a scene that names no node"},
    {"\"scene\":0", "\"extensionsRequired\":[\"KHR_draco_mesh_compression\"],\"scene\":0",
     TB_MODEL_UNSUPPORTED, "it requires KHR_draco_mesh_compression"},
    {"\"byteLength\":340", "\"byteLength\":341", TB_MODEL_MALFORMED, "buffers[0]: its bytes end"},
    {"\"byteLength\":340", "\"byteLength\":0", TB_MODEL_MALFORMED, "buffers[0]"},
    {"{\"byteLength\":340}", "{\"byteLength\":340},{\"byteLength\":4}", TB_MODEL_MALFORMED,
     "buffers[1]: it has no bytes"},
    {"{\"byteLength\":340}", "{\"byteLength\":4,\"uri\":\"data:,abcd\"}", TB_MODEL_UNSUPPORTED,
     "not base64"},
    {"{\"byteLength\":340}", "{\"byteLength\":4,\"uri\":\"data:;base64,a*b=\"}", TB_MODEL_MALFORMED,
     "broken base64"},
    {"{\"byteLength\":340}", "{\"byteLength\":4,\"uri\":\"https://example.com/a.bin\"}",
     TB_MODEL_UNSUPPORTED, "not a relative path"},
    {"{\"byteLength\":340}", "{\"byteLength\":4,\"uri\":\"/etc/a.bin\"}", TB_MODEL_UNSUPPORTED,
     "not a relative path"},
    {"{\"byteLength\":340}", "{\"byteLength\":4,\"uri\":\"a%2\"}", TB_MODEL_MALFORMED,
     "broken escapes"},
    {"{\"byteLength\":340}", "{\"byteLength\":4,\"uri\":\"a%00b\"}", TB_MODEL_MALFORMED,
     "broken escapes"},
    {"{\"byteLength\":340}", "{\"byteLength\":4,\"uri\":5}", TB_MODEL_MALFORMED, "no string"},
    {"{\"byteLength\":340}", "{\"byteLength\":4,\"uri\":\"no%20such.bin\"}", TB_MODEL_NOT_FOUND,
     "no such.bin: no such file"},
    {"\"byteOffset\":324,\"byteLength\":16", "\"byteOffset\":324,\"byteLength\":17",
     TB_MODEL_MALFORMED, "bufferViews[9]: it reads past its buffer"},
    {"\"byteOffset\":324", "\"byteOffset\":-1", TB_MODEL_MALFORMED, "bufferViews[9]"},
    {"\"byteStride\":4", "\"byteStride\":4096", TB_MODEL_MALFORMED, "bufferViews[9]"},
    {"\"count\":4,\"type\":\"VEC3\"", "\"count\":5,\"type\":\"VEC3\"", TB_MODEL_MALFORMED,
     "accessors[0]: it reads past its buffer view"},
    {"\"count\":4,\"type\":\"VEC3\"", "\"count\":0,\"type\":\"VEC3\"", TB_MODEL_MALFORMED,
     "accessors[0]"},
    {"\"count\":4,\"type\":\"VEC3\"", "\"count\":1000000000000,\"type\":\"VEC3\"",
     TB_MODEL_TOO_LARGE, "more than the limit"},
    {"\"count\":4,\"type\":\"VEC3\"", "\"count\":4,\"type\":\"VEC2\"", TB_MODEL_MALFORMED,
     "a type its use does not have"},
    {"\"count\":4,\"type\":\"VEC3\"", "\"count\":4,\"type\":\"MAT9\"", TB_MODEL_MALFORMED,
     "a type its use does not have"},
    {"\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"",
     "\"componentType\":5130,\"count\":4,\"type\":\"VEC3\"", TB_MODEL_MALFORMED, "accessors[0]"},
    {"\"componentType\":5123", "\"componentType\":5122", TB_MODEL_MALFORMED,
     "not unsigned integers"},
    {"\"count\":4,\"type\":\"VEC3\"", "\"count\":4,\"type\":\"VEC3\",\"sparse\":{\"count\":5}",
     TB_MODEL_MALFORMED, "broken sparse members"},
    {"\"count\":4,\"type\":\"VEC3\"",
     "\"count\":4,\"type\":\"VEC3\",\"sparse\":{\"count\":2,\"indices\":{\"bufferView\":7,"
     "\"componentType\":5121},\"values\":{\"bufferView\":8}}",
     TB_MODEL_MALFORMED, "sparse elements read past"},
    {"\"count\":4,\"type\":\"VEC3\"",
     "\"count\":2,\"type\":\"VEC3\",\"sparse\":{\"count\":1,\"indices\":{\"bufferView\":7,"
     "\"componentType\":5121},\"values\":{\"bufferView\":8}}",
     TB_MODEL_MALFORMED, "a sparse element past its end"},
    {"\"POSITION\":0,", "", TB_MODEL_MALFORMED, "meshes[0]: it has no positions"},
    {"\"POSITION\":0,", "\"POSITION\":0,\"NORMAL\":99,", TB_MODEL_MALFORMED, "a broken attribute"},
    {"\"POSITION\":0,", "\"POSITION\":0,\"TEXCOORD_0\":0,", TB_MODEL_MALFORMED,
     "a type its use does not have"},
    {"\"count\":4,\"type\":\"VEC3\"", "\"count\":3,\"type\":\"VEC3\"", TB_MODEL_MALFORMED,
     "an index past its vertices"},
    {",\"WEIGHTS_0\":3", "", TB_MODEL_MALFORMED, "joints without as many weights"},
    {"\"count\":6", "\"count\":5", TB_MODEL_MALFORMED, "no whole triangles"},
    {"\"indices\":1", "\"indices\":1,\"mode\":1", TB_MODEL_UNSUPPORTED, "points or lines"},
    {"\"indices\":1", "\"indices\":-1", TB_MODEL_MALFORMED, "broken indices"},
    {"\"indices\":1", "\"indices\":1,\"mode\":\"x\"", TB_MODEL_MALFORMED, "a broken mode"},
    {"\"material\":0", "\"material\":1", TB_MODEL_MALFORMED, "a broken material"},
    {"\"meshes\":[", "\"meshes\":[{\"primitives\":[]},", TB_MODEL_MALFORMED, "no primitives"},
    {"\"metallicFactor\":0.25", "\"metallicFactor\":\"much\"", TB_MODEL_MALFORMED, "materials[0]"},
    {"\"metallicFactor\":0.25", "\"baseColorTexture\":{\"index\":3}", TB_MODEL_MALFORMED,
     "materials[0]"},
    {"\"children\":[0]", "\"children\":[0,1]", TB_MODEL_MALFORMED, "no tree"},
    {"\"children\":[0]", "\"children\":[2]", TB_MODEL_MALFORMED, "no tree"},
    {"\"children\":[0]", "\"children\":[50]", TB_MODEL_MALFORMED, "no tree"},
    {"\"translation\":[0,1,0]", "\"translation\":[0,1]", TB_MODEL_MALFORMED, "nodes[0]"},
    {"\"translation\":[0,1,0]", "\"matrix\":[0,1]", TB_MODEL_MALFORMED, "nodes[0]"},
    {"\"translation\":[0,1,0]", "\"translation\":[0,1e300,0]", TB_MODEL_MALFORMED, "nodes[0]"},
    {"\"joints\":[3,0]", "\"joints\":[]", TB_MODEL_MALFORMED, "skins[0]"},
    {"\"joints\":[3,0]", "\"joints\":[3,77]", TB_MODEL_MALFORMED, "a joint that is no node"},
    {"\"joints\":[3,0]", "\"joints\":[3]", TB_MODEL_MALFORMED, "a vertex of a joint"},
    {"\"joints\":[3,0]", "\"joints\":[3,0,1]", TB_MODEL_MALFORMED, "fewer matrices"},
    {"\"path\":\"rotation\"", "\"path\":\"color\"", TB_MODEL_MALFORMED, "animations[0]"},
    {"\"channels\":[{\"sampler\":0", "\"channels\":[{\"sampler\":4", TB_MODEL_MALFORMED,
     "animations[0]"},
    {"\"input\":4", "\"interpolation\":\"CUBICSPLINE\",\"input\":4", TB_MODEL_MALFORMED,
     "fewer values than keys"},
    {"\"bufferView\":4,", "", TB_MODEL_MALFORMED, "times do not increase"},
};

/* A damaged document is refused with what is wrong and where; nothing is made. */
TB_TEST(model, a_damaged_document_says_what_is_wrong)
{
    for (size_t index = 0; index < TB_TEST_COUNT_OF(damages); index++)
    {
        const damage *const how = &damages[index];
        char text[TEXT_CAPACITY] = {0};
        tb_model *model = NULL;
        tb_model_error error = TB_ZERO;
        change(text, how->from, how->to);
        const tb_model_result result =
            decode(text, TB_TEMPORARY(tb_model_decode_options, .name = "arm.glb"), &model, &error);
        if (result != how->result ||
            tb_str_find(error.message, 0, TB_STR_END, how->message) == TB_STR_NOT_FOUND)
        {
            /* Say which row, with what came of it. */
            TB_TEST_EXPECT_STRING(how->to, ==, "");
            TB_TEST_EXPECT_STRING(error.message, ==, how->message);
        }
        TB_TEST_EXPECT_UINT(error.result, ==, how->result);
        TB_TEST_EXPECT_POINTER(model, ==, NULL);
        tb_model_destroy(model);
    }
}

/* A file cut anywhere is refused, and never read past its end. */
TB_TEST(model, a_file_cut_short_is_refused)
{
    uint8_t file[FILE_CAPACITY] = {0};
    const size_t length = write_glb(file, document);
    tb_model *model = NULL;
    tb_model_error error = TB_ZERO;

    for (size_t cut = 0; cut < length; cut += cut < 40 ? 1 : 97)
    {
        uint8_t *const part = (uint8_t *)tb_malloc(cut + 1u);
        memcpy(part, file, cut);
        TB_TEST_EXPECT_UINT(tb_model_decode(part, cut, NULL, NULL, NULL, &model, &error), !=,
                            TB_MODEL_OK);
        /* As if the header told the truth of the cut. */
        if (cut >= 12)
        {
            put_word(part, 8, cut);
            TB_TEST_EXPECT_UINT(tb_model_decode(part, cut, NULL, NULL, NULL, &model, &error), !=,
                                TB_MODEL_OK);
        }
        tb_free(part);
    }
    put_word(file, 4, 1);
    TB_TEST_EXPECT_UINT(tb_model_decode(file, length, NULL, NULL, NULL, &model, NULL), ==,
                        TB_MODEL_UNSUPPORTED);
    put_word(file, 4, 2);
    memcpy(file + 16, "WHAT", 4);
    TB_TEST_EXPECT_UINT(tb_model_decode(file, length, NULL, NULL, NULL, &model, NULL), ==,
                        TB_MODEL_MALFORMED);
    TB_TEST_EXPECT_UINT(tb_model_decode("solid x", 7, NULL, NULL, NULL, &model, &error), ==,
                        TB_MODEL_UNKNOWN_FORMAT);
    TB_TEST_EXPECT_UINT(tb_model_decode(" [1]", 4, NULL, NULL, NULL, &model, &error), ==,
                        TB_MODEL_UNKNOWN_FORMAT);
}

TB_TEST(model, limits_are_kept)
{
    tb_model *model = NULL;
    tb_model_error error = TB_ZERO;

    TB_TEST_EXPECT_UINT(
        decode(document, TB_TEMPORARY(tb_model_decode_options, .max_bytes = 64), &model, NULL), ==,
        TB_MODEL_TOO_LARGE);
    TB_TEST_EXPECT_UINT(
        decode(document, TB_TEMPORARY(tb_model_decode_options, .max_values = 20), &model, &error),
        ==, TB_MODEL_TOO_LARGE);
    TB_TEST_EXPECT_UINT(decode(document,
                               TB_TEMPORARY(tb_model_decode_options, .max_values = UINT64_MAX),
                               &model, &error),
                        ==, TB_MODEL_INVALID);
}

/* With each request in turn refused, decoding fails cleanly, and once it
 * succeeds the model gives back all it took. */
TB_TEST(model, running_out_of_memory_leaks_nothing)
{
    static tb_test_allocator tracker;
    static uint8_t file[FILE_CAPACITY];
    const tb_allocator allocator = tb_test_allocator_start(&tracker);
    const size_t length = write_glb(file, document);
    tb_model *model = NULL;
    tb_model_result result = TB_MODEL_NO_MEMORY;
    size_t granted = 0;

    for (; result == TB_MODEL_NO_MEMORY && granted < 200; granted++)
    {
        tb_test_allocator_fail_after(&tracker, granted);
        result = tb_model_decode(file, length, NULL, NULL, &allocator, &model, NULL);
        TB_TEST_EXPECT(result == TB_MODEL_OK || tracker.live_block_count == 0);
    }
    tb_test_allocator_stop_failing(&tracker);
    TB_TEST_EXPECT_UINT(result, ==, TB_MODEL_OK);
    TB_TEST_EXPECT_UINT(granted, >, 20);
    tb_model_destroy(model);
    TB_TEST_EXPECT_UINT(tracker.live_block_count, ==, 0);
    TB_TEST_EXPECT_STRING(tracker.first_violation, ==, "none");
}

TB_TEST(model, results_have_names)
{
    for (unsigned result = 0; result <= TB_MODEL_INPUT_FAILED; result++)
    {
        TB_TEST_EXPECT_STRING(tb_model_result_name((tb_model_result)result), !=, "unknown result");
    }
    TB_TEST_EXPECT_STRING(tb_model_result_name(TB_MODEL_NOT_FOUND), ==, "not found");
    TB_TEST_EXPECT_STRING(tb_model_result_name((tb_model_result)99), ==, "unknown result");
    tb_model_destroy(NULL);
}
