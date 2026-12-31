/* A glTF file's buffers, the views of them, and accessors: typed arrays in a
 * view, dense or sparse. Every read is checked against its view before it is
 * made, and counted against the reading's limit, since a few bytes of a
 * document can claim any number of elements. */
#include "badger/assert.h"
#include "model_internal.h"

#include <math.h>
#include <string.h>

/* The types a component may have, by OpenGL's numbers. */
#define TB_GLTF_BYTE 5120u
#define TB_GLTF_UNSIGNED_BYTE 5121u
#define TB_GLTF_SHORT 5122u
#define TB_GLTF_UNSIGNED_SHORT 5123u
#define TB_GLTF_UNSIGNED_INT 5125u
#define TB_GLTF_FLOAT 5126u
/* The most bytes from an element of a view to the next. */
#define TB_GLTF_MOST_STRIDE 252u

/* An accessor, checked: where its elements are, or NULL for zeros. */
typedef struct tb_gltf_accessor
{
    const uint8_t *bytes;
    size_t stride;
    size_t count;
    unsigned components;
    size_t type; /* of a component */
    bool normalized;
    const tb_json_value *sparse; /* or NULL */
} tb_gltf_accessor;

static size_t tb_gltf_type_bytes(size_t type)
{
    switch (type)
    {
    case TB_GLTF_BYTE:
    case TB_GLTF_UNSIGNED_BYTE:
        return 1;
    case TB_GLTF_SHORT:
    case TB_GLTF_UNSIGNED_SHORT:
        return 2;
    case TB_GLTF_UNSIGNED_INT:
    case TB_GLTF_FLOAT:
        return 4;
    default:
        return 0;
    }
}

static unsigned tb_gltf_shape_components(const tb_json_value *accessor)
{
    static const struct
    {
        const char *name;
        unsigned components;
    } shapes[] = {{"SCALAR", 1}, {"VEC2", 2}, {"VEC3", 3}, {"VEC4", 4}, {"MAT4", 16}};

    for (size_t shape = 0; shape < TB_GLTF_COUNT_OF(shapes); shape++)
    {
        if (tb_gltf_is(accessor, "type", shapes[shape].name))
        {
            return shapes[shape].components;
        }
    }
    return 0;
}

unsigned tb_gltf_components(const tb_gltf *gltf, uint32_t accessor)
{
    size_t count = 0;
    const tb_json_value *const accessors = tb_gltf_array(gltf->root, "accessors", &count);

    return accessor < count ? tb_gltf_shape_components(tb_json_at(accessors, accessor)) : 0u;
}

/* ---------------------------------------------------------------------------
 * Buffers and views.
 * ------------------------------------------------------------------------- */

static tb_model_result tb_gltf_read_buffer(tb_gltf *gltf, const tb_json_value *buffer, size_t index)
{
    tb_gltf_span *const span = &gltf->buffers[index];
    const tb_json_value *const uri = tb_gltf_get(buffer, "uri");
    size_t length = 0;

    if (!tb_gltf_size(buffer, "byteLength", 0, &length) || length == 0)
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "buffers", index, "it has no byte length");
    }
    if (uri != NULL)
    {
        const tb_model_result read =
            tb_gltf_read_uri(gltf, "buffers", index, uri, &span->bytes, &span->length);
        if (read != TB_MODEL_OK)
        {
            return read;
        }
    }
    else if (index == 0 && gltf->binary != NULL)
    {
        span->bytes = gltf->binary;
        span->length = gltf->binary_length;
    }
    else
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "buffers", index, "it has no bytes");
    }
    if (span->length < length)
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "buffers", index,
                            "its bytes end before its length");
    }
    span->length = length;
    return TB_MODEL_OK;
}

static tb_model_result tb_gltf_read_view(tb_gltf *gltf, const tb_json_value *view, size_t index)
{
    uint32_t buffer = TB_MODEL_NONE;
    size_t offset = 0;
    size_t length = 0;
    size_t stride = 0;

    if (!tb_gltf_index(view, "buffer", gltf->buffer_count, &buffer) || buffer == TB_MODEL_NONE ||
        !tb_gltf_size(view, "byteOffset", 0, &offset) ||
        !tb_gltf_size(view, "byteLength", 0, &length) ||
        !tb_gltf_size(view, "byteStride", 0, &stride) || stride > TB_GLTF_MOST_STRIDE)
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "bufferViews", index, "a broken member");
    }
    const tb_gltf_span *const whole = &gltf->buffers[buffer];
    if (offset > whole->length || length > whole->length - offset)
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "bufferViews", index,
                            "it reads past its buffer");
    }
    gltf->views[index] = TB_LITERAL(tb_gltf_span){whole->bytes + offset, length, stride};
    return TB_MODEL_OK;
}

tb_model_result tb_gltf_read_buffers(tb_gltf *gltf)
{
    const tb_json_value *const buffers = tb_gltf_array(gltf->root, "buffers", &gltf->buffer_count);
    const tb_json_value *const views = tb_gltf_array(gltf->root, "bufferViews", &gltf->view_count);

    gltf->buffers =
        (tb_gltf_span *)tb_model_alloc(gltf->scratch, gltf->buffer_count, sizeof(*gltf->buffers));
    gltf->views =
        (tb_gltf_span *)tb_model_alloc(gltf->scratch, gltf->view_count, sizeof(*gltf->views));
    if (gltf->buffers == NULL || gltf->views == NULL)
    {
        return tb_gltf_no_memory(gltf);
    }
    for (size_t index = 0; index < gltf->buffer_count; index++)
    {
        const tb_model_result result = tb_gltf_read_buffer(gltf, tb_json_at(buffers, index), index);
        if (result != TB_MODEL_OK)
        {
            return result;
        }
    }
    for (size_t index = 0; index < gltf->view_count; index++)
    {
        const tb_model_result result = tb_gltf_read_view(gltf, tb_json_at(views, index), index);
        if (result != TB_MODEL_OK)
        {
            return result;
        }
    }
    return TB_MODEL_OK;
}

/* ---------------------------------------------------------------------------
 * Accessors.
 * ------------------------------------------------------------------------- */

/* The bytes of `count` elements of a view from an offset, or NULL when they
 * are not all there. */
static const uint8_t *tb_gltf_elements(const tb_gltf *gltf, const tb_json_value *object,
                                       size_t element, size_t count, size_t *stride)
{
    uint32_t view = TB_MODEL_NONE;
    size_t offset = 0;

    if (!tb_gltf_index(object, "bufferView", gltf->view_count, &view) || view == TB_MODEL_NONE ||
        !tb_gltf_size(object, "byteOffset", 0, &offset))
    {
        return NULL;
    }
    const tb_gltf_span *const span = &gltf->views[view];
    *stride = span->stride != 0 ? span->stride : element;
    /* The count is within the limit on values, and the stride is small: the
     * product does not overflow. */
    const uint64_t needed = (uint64_t)*stride * (count - 1u) + element;
    if (offset > span->length || needed > span->length - offset)
    {
        return NULL;
    }
    return span->bytes + offset;
}

/* Check an accessor, and count its values against the limit. */
static tb_model_result tb_gltf_open_accessor(tb_gltf *gltf, uint32_t index, unsigned components,
                                             tb_gltf_accessor *accessor)
{
    size_t total = 0;
    const tb_json_value *const accessors = tb_gltf_array(gltf->root, "accessors", &total);

    if (index >= total)
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "accessors", index, "there is no such one");
    }
    const tb_json_value *const object = tb_json_at(accessors, index);
    if (!tb_gltf_size(object, "count", 0, &accessor->count) || accessor->count == 0 ||
        !tb_gltf_size(object, "componentType", 0, &accessor->type) ||
        tb_gltf_type_bytes(accessor->type) == 0)
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "accessors", index, "a broken member");
    }
    accessor->components = tb_gltf_shape_components(object);
    if (accessor->components != components)
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "accessors", index,
                            "a type its use does not have");
    }
    accessor->normalized = tb_gltf_flag(object, "normalized");
    accessor->sparse = tb_gltf_get(object, "sparse");
    if (accessor->count > gltf->values_left / components)
    {
        return tb_gltf_fail(gltf, TB_MODEL_TOO_LARGE, "accessors", index,
                            "the file holds more than the limit");
    }
    gltf->values_left -= (uint64_t)accessor->count * components;
    if (tb_gltf_get(object, "bufferView") == NULL)
    {
        return TB_MODEL_OK; /* zeros, as the format says */
    }
    accessor->bytes =
        tb_gltf_elements(gltf, object, tb_gltf_type_bytes(accessor->type) * components,
                         accessor->count, &accessor->stride);
    if (accessor->bytes == NULL)
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "accessors", index,
                            "it reads past its buffer view");
    }
    return TB_MODEL_OK;
}

/* A little-endian component, as its bits. */
static uint32_t tb_gltf_bits(const uint8_t *bytes, size_t type)
{
    switch (tb_gltf_type_bytes(type))
    {
    case 1:
        return bytes[0];
    case 2:
        return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8;
    default:
        return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 |
               (uint32_t)bytes[3] << 24;
    }
}

static float tb_gltf_component(const uint8_t *bytes, size_t type, bool normalized)
{
    const uint32_t bits = tb_gltf_bits(bytes, type);
    float value = 0.0f;

    switch (type)
    {
    case TB_GLTF_BYTE:
        value = (float)(int8_t)bits;
        return normalized ? fmaxf(value / 127.0f, -1.0f) : value;
    case TB_GLTF_UNSIGNED_BYTE:
        return normalized ? (float)bits / 255.0f : (float)bits;
    case TB_GLTF_SHORT:
        value = (float)(int16_t)bits;
        return normalized ? fmaxf(value / 32767.0f, -1.0f) : value;
    case TB_GLTF_UNSIGNED_SHORT:
        return normalized ? (float)bits / 65535.0f : (float)bits;
    case TB_GLTF_FLOAT:
        memcpy(&value, &bits, sizeof(value));
        return value;
    default:
        return (float)bits;
    }
}

/* An element into its place, as floats or as whole numbers. */
static void tb_gltf_put(const tb_gltf_accessor *accessor, const uint8_t *bytes, size_t element,
                        float *floats, uint32_t *integers)
{
    const size_t size = tb_gltf_type_bytes(accessor->type);

    for (size_t component = 0; component < accessor->components; component++)
    {
        const size_t place = element * accessor->components + component;
        if (floats != NULL)
        {
            floats[place] =
                tb_gltf_component(bytes + component * size, accessor->type, accessor->normalized);
        }
        else
        {
            integers[place] = tb_gltf_bits(bytes + component * size, accessor->type);
        }
    }
}

/* Write a sparse accessor's elements over the others. */
static tb_model_result tb_gltf_put_sparse(tb_gltf *gltf, uint32_t index,
                                          const tb_gltf_accessor *accessor, float *floats,
                                          uint32_t *integers)
{
    const tb_json_value *const indices = tb_gltf_get(accessor->sparse, "indices");
    const tb_json_value *const values = tb_gltf_get(accessor->sparse, "values");
    const size_t element = tb_gltf_type_bytes(accessor->type) * accessor->components;
    size_t count = 0;
    size_t type = 0;
    size_t index_stride = 0;
    size_t value_stride = 0;

    if (!tb_gltf_size(accessor->sparse, "count", 0, &count) || count == 0 ||
        count > accessor->count || !tb_gltf_size(indices, "componentType", 0, &type) ||
        (type != TB_GLTF_UNSIGNED_BYTE && type != TB_GLTF_UNSIGNED_SHORT &&
         type != TB_GLTF_UNSIGNED_INT))
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "accessors", index, "broken sparse members");
    }
    const uint8_t *const places =
        tb_gltf_elements(gltf, indices, tb_gltf_type_bytes(type), count, &index_stride);
    const uint8_t *const bytes = tb_gltf_elements(gltf, values, element, count, &value_stride);
    if (places == NULL || bytes == NULL)
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "accessors", index,
                            "its sparse elements read past their buffer view");
    }
    for (size_t entry = 0; entry < count; entry++)
    {
        const uint32_t place = tb_gltf_bits(places + entry * index_stride, type);
        if (place >= accessor->count)
        {
            return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "accessors", index,
                                "a sparse element past its end");
        }
        tb_gltf_put(accessor, bytes + entry * value_stride, place, floats, integers);
    }
    return TB_MODEL_OK;
}

/* Fill the elements of an open accessor. */
static tb_model_result tb_gltf_fill(tb_gltf *gltf, uint32_t index, const tb_gltf_accessor *accessor,
                                    float *floats, uint32_t *integers)
{
    if (accessor->bytes != NULL)
    {
        for (size_t element = 0; element < accessor->count; element++)
        {
            tb_gltf_put(accessor, accessor->bytes + element * accessor->stride, element, floats,
                        integers);
        }
    }
    return accessor->sparse != NULL ? tb_gltf_put_sparse(gltf, index, accessor, floats, integers)
                                    : TB_MODEL_OK;
}

tb_model_result tb_gltf_read_floats(tb_gltf *gltf, tb_model *owner, uint32_t index,
                                    unsigned components, float **values, size_t *count)
{
    tb_gltf_accessor accessor = {0};
    tb_model_result result = tb_gltf_open_accessor(gltf, index, components, &accessor);

    TB_ASSERT(components > 0);
    if (result != TB_MODEL_OK)
    {
        return result;
    }
    float *const read = (float *)tb_model_alloc(owner, accessor.count * components, sizeof(*read));
    if (read == NULL)
    {
        return tb_gltf_no_memory(gltf);
    }
    result = tb_gltf_fill(gltf, index, &accessor, read, NULL);
    if (result != TB_MODEL_OK)
    {
        return result;
    }
    for (size_t value = 0; value < accessor.count * components; value++)
    {
        if (!isfinite(read[value]))
        {
            return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "accessors", index,
                                "a number that is not finite");
        }
    }
    *values = read;
    *count = accessor.count;
    return TB_MODEL_OK;
}

tb_model_result tb_gltf_read_integers(tb_gltf *gltf, tb_model *owner, uint32_t index,
                                      unsigned components, uint32_t **values, size_t *count)
{
    tb_gltf_accessor accessor = {0};
    tb_model_result result = tb_gltf_open_accessor(gltf, index, components, &accessor);

    if (result != TB_MODEL_OK)
    {
        return result;
    }
    if (accessor.type != TB_GLTF_UNSIGNED_BYTE && accessor.type != TB_GLTF_UNSIGNED_SHORT &&
        accessor.type != TB_GLTF_UNSIGNED_INT)
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "accessors", index,
                            "indices that are not unsigned integers");
    }
    uint32_t *const read =
        (uint32_t *)tb_model_alloc(owner, accessor.count * components, sizeof(*read));
    if (read == NULL)
    {
        return tb_gltf_no_memory(gltf);
    }
    result = tb_gltf_fill(gltf, index, &accessor, NULL, read);
    if (result != TB_MODEL_OK)
    {
        return result;
    }
    *values = read;
    *count = accessor.count;
    return TB_MODEL_OK;
}
