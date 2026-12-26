#include "render_model_sample.h"

#include "badger/str.h"
#include "tb_test.h"

#include <string.h>

typedef struct sample_binary
{
    float positions[4][3]; /* at 0 */
    uint32_t indices[6];   /* at 48 */
    uint8_t joints[4][4];  /* at 72 */
    float weights[4][4];   /* at 88 */
    float times[2];        /* at 152 */
    float moves[2][3];     /* at 160 */
} sample_binary;

static const sample_binary binary = {
    .positions = {{-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, 1, 0}},
    .indices = {0, 1, 2, 0, 2, 3},
    .weights = {{1, 0, 0, 0}, {1, 0, 0, 0}, {1, 0, 0, 0}, {1, 0, 0, 0}},
    .times = {0, 2},
    .moves = {{0.7f, 0, 0}, {0.7f, 40, 0}}};

/* The hidden node's mesh is never made; the blended material is cut out at
 * one half, which its alpha passes. */
static const char document[] =
    "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0,1,2]}],"
    "\"nodes\":[{\"mesh\":0,\"translation\":[-0.7,0,0],\"scale\":[0.3,0.3,1]},"
    "{\"name\":\"joint\",\"translation\":[0.7,0,0],\"scale\":[0.3,0.3,1]},"
    "{\"mesh\":1,\"skin\":0,\"translation\":[50,0,0]},"
    "{\"name\":\"hidden\",\"mesh\":0}],"
    "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1,\"material\":0}]},"
    "{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"JOINTS_0\":2,\"WEIGHTS_0\":3},"
    "\"indices\":1,\"material\":1}]}],"
    "\"materials\":[{\"name\":\"red\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[1,0,0,1]},"
    "\"extensions\":{\"KHR_materials_unlit\":{}}},"
    "{\"name\":\"green\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[0,1,0,0.75]},"
    "\"alphaMode\":\"BLEND\",\"extensions\":{\"KHR_materials_unlit\":{}}}],"
    "\"skins\":[{\"joints\":[1]}],"
    "\"animations\":[{\"name\":\"go\",\"channels\":[{\"sampler\":0,\"target\":"
    "{\"node\":1,\"path\":\"translation\"}}],\"samplers\":[{\"input\":4,\"output\":5}]}],"
    "\"accessors\":["
    "{\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"},"
    "{\"bufferView\":1,\"componentType\":5125,\"count\":6,\"type\":\"SCALAR\"},"
    "{\"bufferView\":2,\"componentType\":5121,\"count\":4,\"type\":\"VEC4\"},"
    "{\"bufferView\":3,\"componentType\":5126,\"count\":4,\"type\":\"VEC4\"},"
    "{\"bufferView\":4,\"componentType\":5126,\"count\":2,\"type\":\"SCALAR\"},"
    "{\"bufferView\":5,\"componentType\":5126,\"count\":2,\"type\":\"VEC3\"}],"
    "\"bufferViews\":["
    "{\"buffer\":0,\"byteLength\":48},"
    "{\"buffer\":0,\"byteOffset\":48,\"byteLength\":24},"
    "{\"buffer\":0,\"byteOffset\":72,\"byteLength\":16},"
    "{\"buffer\":0,\"byteOffset\":88,\"byteLength\":64},"
    "{\"buffer\":0,\"byteOffset\":152,\"byteLength\":8},"
    "{\"buffer\":0,\"byteOffset\":160,\"byteLength\":24}],"
    "\"buffers\":[{\"byteLength\":184}]}";

static void put_word(uint8_t *bytes, size_t at, size_t word)
{
    for (size_t byte = 0; byte < 4; byte++)
    {
        bytes[at + byte] = (uint8_t)(word >> (8u * byte));
    }
}

tb_model *render_model_sample(void)
{
    const size_t text_length = tb_str_length(document);
    const size_t padded = (text_length + 3u) / 4u * 4u;
    const size_t total = 28u + padded + sizeof(binary);
    uint8_t file[4096] = {0};
    tb_model *model = NULL;
    tb_model_error error = {0};

    TB_TEST_REQUIRE_UINT(total, <=, sizeof(file));
    memcpy(file, "glTF", 4);
    put_word(file, 4, 2);
    put_word(file, 8, total);
    put_word(file, 12, padded);
    memcpy(file + 16, "JSON", 4);
    memset(file + 20, ' ', padded);
    memcpy(file + 20, document, text_length);
    put_word(file, 20 + padded, sizeof(binary));
    memcpy(file + 24 + padded, "BIN\0", 4);
    memcpy(file + 28 + padded, &binary, sizeof(binary));
    TB_TEST_REQUIRE_UINT(tb_model_decode(file, total, NULL, NULL, NULL, &model, &error), ==,
                         TB_MODEL_OK);
    TB_TEST_EXPECT_STRING(error.message, ==, "");
    return model;
}
