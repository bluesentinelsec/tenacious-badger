/* glTF 2.0 files: the binary container, the document, its extensions, and the
 * files it names. What the document describes is read by the sources beside
 * this one. The format is Khronos's, "glTF 2.0 Specification". */
#include "badger/arena.h"
#include "badger/base64.h"
#include "badger/fmt.h"
#include "badger/path.h"
#include "badger/str.h"
#include "model_internal.h"

#include <math.h>
#include <string.h>

/* A .glb: a header of three words, then chunks of a length, a kind and bytes. */
#define TB_GLB_MAGIC 0x46546C67u  /* "glTF" */
#define TB_GLB_JSON 0x4E4F534Au   /* "JSON" */
#define TB_GLB_BINARY 0x004E4942u /* "BIN" */
#define TB_GLB_VERSION 2u
#define TB_GLB_HEADER_BYTES 12u
#define TB_GLB_CHUNK_BYTES 8u
/* Bytes of a document's arena at a time. */
#define TB_GLTF_ARENA_BYTES ((size_t)64 << 10)
/* The largest number a size may be: products of two stay in 64 bits. */
#define TB_GLTF_MOST_SIZE ((uint64_t)1 << 40)

/* Extensions a file may require: those that change what a reader must do and
 * that this one does. */
static const char *const tb_gltf_extensions[] = {
    "KHR_materials_unlit",   "KHR_materials_emissive_strength", "KHR_texture_transform",
    "KHR_mesh_quantization", "KHR_materials_transmission",      "KHR_materials_ior",
    "KHR_materials_volume"};

/* ---------------------------------------------------------------------------
 * Members.
 * ------------------------------------------------------------------------- */

const tb_json_value *tb_gltf_get(const tb_json_value *object, const char *key)
{
    return object != NULL ? tb_json_find(object, key, tb_str_length(key)) : NULL;
}

const tb_json_value *tb_gltf_array(const tb_json_value *object, const char *key, size_t *count)
{
    const tb_json_value *const array = tb_gltf_get(object, key);

    *count = 0;
    if (array == NULL || tb_json_type_of(array) != TB_JSON_ARRAY)
    {
        return NULL;
    }
    *count = tb_json_count(array);
    return array;
}

bool tb_gltf_index(const tb_json_value *object, const char *key, size_t count, uint32_t *index)
{
    const tb_json_value *const value = tb_gltf_get(object, key);
    uint64_t number = 0;

    *index = TB_MODEL_NONE;
    if (value == NULL)
    {
        return true;
    }
    if (!tb_json_as_uint64(value, &number) || number >= count || number >= TB_MODEL_NONE)
    {
        return false;
    }
    *index = (uint32_t)number;
    return true;
}

bool tb_gltf_size(const tb_json_value *object, const char *key, size_t fallback, size_t *size)
{
    const tb_json_value *const value = tb_gltf_get(object, key);
    uint64_t number = 0;

    *size = fallback;
    if (value == NULL)
    {
        return true;
    }
    if (!tb_json_as_uint64(value, &number) || number > TB_GLTF_MOST_SIZE || number > SIZE_MAX)
    {
        return false;
    }
    *size = (size_t)number;
    return true;
}

/* A number as a finite float. */
static bool tb_gltf_float(const tb_json_value *value, float *number)
{
    double wide = 0.0;

    if (!tb_json_as_double(value, &wide))
    {
        return false;
    }
    *number = (float)wide;
    return isfinite(*number);
}

bool tb_gltf_floats(const tb_json_value *object, const char *key, float *values, size_t count)
{
    const tb_json_value *const value = tb_gltf_get(object, key);

    if (value == NULL)
    {
        return true;
    }
    if (count == 1)
    {
        return tb_gltf_float(value, values);
    }
    if (tb_json_type_of(value) != TB_JSON_ARRAY || tb_json_count(value) != count)
    {
        return false;
    }
    for (size_t index = 0; index < count; index++)
    {
        if (!tb_gltf_float(tb_json_at(value, index), &values[index]))
        {
            return false;
        }
    }
    return true;
}

bool tb_gltf_flag(const tb_json_value *object, const char *key)
{
    const tb_json_value *const value = tb_gltf_get(object, key);
    bool flag = false;

    return value != NULL && tb_json_as_bool(value, &flag) && flag;
}

/* Whether a value is a string equal to `text`. */
static bool tb_gltf_equals(const tb_json_value *value, const char *text)
{
    size_t length = 0;

    if (value == NULL || tb_json_type_of(value) != TB_JSON_STRING)
    {
        return false;
    }
    const char *const found = tb_json_as_text(value, &length);
    return length == tb_str_length(text) && memcmp(found, text, length) == 0;
}

bool tb_gltf_is(const tb_json_value *object, const char *key, const char *text)
{
    return tb_gltf_equals(tb_gltf_get(object, key), text);
}

const char *tb_gltf_name(tb_gltf *gltf, const tb_json_value *object)
{
    const tb_json_value *const value = tb_gltf_get(object, "name");
    size_t length = 0;
    char *copy = NULL;

    if (value == NULL || tb_json_type_of(value) != TB_JSON_STRING)
    {
        return "";
    }
    const char *const text = tb_json_as_text(value, &length);
    copy = (char *)tb_model_alloc(gltf->model, length + 1u, 1);
    if (copy == NULL)
    {
        return NULL;
    }
    memcpy(copy, text, length);
    return copy;
}

/* ---------------------------------------------------------------------------
 * URIs.
 * ------------------------------------------------------------------------- */

static bool tb_gltf_begins(const char *text, size_t length, const char *prefix)
{
    const size_t wanted = tb_str_length(prefix);

    return length >= wanted && memcmp(text, prefix, wanted) == 0;
}

/* A data URI's bytes: what follows its comma, in base64. */
static tb_model_result tb_gltf_read_data_uri(tb_gltf *gltf, const char *where, size_t index,
                                             const char *uri, size_t uri_length,
                                             const uint8_t **bytes, size_t *length)
{
    static const char marker[] = ";base64";
    const char *const comma = (const char *)memchr(uri, ',', uri_length);
    const size_t marker_length = sizeof(marker) - 1u;
    uint8_t *decoded = NULL;

    if (comma == NULL || (size_t)(comma - uri) < marker_length ||
        memcmp(comma - marker_length, marker, marker_length) != 0)
    {
        return tb_gltf_fail(gltf, TB_MODEL_UNSUPPORTED, where, index,
                            "a data URI that is not base64");
    }
    const char *const text = comma + 1;
    const size_t text_length = uri_length - (size_t)(text - uri);
    const size_t capacity = tb_base64_decoded_size_bound(text_length);
    decoded = (uint8_t *)tb_model_alloc(gltf->scratch, capacity, 1);
    if (decoded == NULL)
    {
        return tb_gltf_no_memory(gltf);
    }
    if (tb_base64_decode(text, text_length, 0, decoded, capacity, length, NULL) != TB_BASE64_OK)
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, where, index, "a data URI of broken base64");
    }
    *bytes = decoded;
    return TB_MODEL_OK;
}

static int tb_gltf_hex(char digit)
{
    if (digit >= '0' && digit <= '9')
    {
        return digit - '0';
    }
    if (digit >= 'a' && digit <= 'f')
    {
        return digit - 'a' + 10;
    }
    if (digit >= 'A' && digit <= 'F')
    {
        return digit - 'A' + 10;
    }
    return -1;
}

/* Undo a URI's percent escapes in place; false for a broken one, or a NUL. */
static bool tb_gltf_unescape(char *text, size_t *length)
{
    size_t written = 0;

    for (size_t read = 0; read < *length; read++)
    {
        char byte = text[read];
        if (byte == '%')
        {
            const int high = *length - read > 2u ? tb_gltf_hex(text[read + 1]) : -1;
            const int low = high >= 0 ? tb_gltf_hex(text[read + 2]) : -1;
            if (low < 0)
            {
                return false;
            }
            byte = (char)(high * 16 + low);
            read += 2;
        }
        if (byte == '\0')
        {
            return false;
        }
        text[written] = byte;
        written++;
    }
    text[written] = '\0';
    *length = written;
    return true;
}

/* A file's path: beside the document, as its URI says. The document's
 * directory is kept as its caller wrote it; a name of the VFS is brought to
 * its one form, so that "../textures" is found. */
static tb_model_result tb_gltf_uri_path(tb_gltf *gltf, const char *where, size_t index,
                                        const char *file, size_t file_length, char **path)
{
    const char *const name = gltf->name != NULL ? gltf->name : "";
    size_t directory = tb_str_length(name);
    size_t needed = 0;
    char *joined = NULL;

    while (directory > 0 && name[directory - 1] != '/' && name[directory - 1] != '\\')
    {
        directory--;
    }
    joined = (char *)tb_model_alloc(gltf->scratch, directory + file_length + 1u, 1);
    if (joined == NULL)
    {
        return tb_gltf_no_memory(gltf);
    }
    memcpy(joined, name, directory);
    memcpy(joined + directory, file, file_length);
    *path = joined;
    if (gltf->vfs == NULL)
    {
        return TB_MODEL_OK;
    }
    const tb_path_view whole = {joined, directory + file_length};
    if (tb_path_normalize(TB_PATH_POSIX, whole, NULL, 0, &needed) != TB_PATH_OK)
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, where, index, "a URI that is no path");
    }
    *path = (char *)tb_model_alloc(gltf->scratch, needed, 1);
    if (*path == NULL)
    {
        return tb_gltf_no_memory(gltf);
    }
    (void)tb_path_normalize(TB_PATH_POSIX, whole, *path, needed, &needed);
    return TB_MODEL_OK;
}

tb_model_result tb_gltf_read_uri(tb_gltf *gltf, const char *where, size_t index,
                                 const tb_json_value *uri, const uint8_t **bytes, size_t *length)
{
    size_t text_length = 0;
    char *file = NULL;
    char *path = NULL;

    if (tb_json_type_of(uri) != TB_JSON_STRING)
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, where, index, "a URI that is no string");
    }
    const char *const text = tb_json_as_text(uri, &text_length);
    if (tb_gltf_begins(text, text_length, "data:"))
    {
        return tb_gltf_read_data_uri(gltf, where, index, text, text_length, bytes, length);
    }
    /* A scheme or a root would leave the document's directory: a model reads
     * what lies beside it, and nothing of the network. */
    if (text_length == 0 || text[0] == '/' || text[0] == '\\' ||
        memchr(text, ':', text_length) != NULL)
    {
        return tb_gltf_fail(gltf, TB_MODEL_UNSUPPORTED, where, index,
                            "a URI that is not a relative path");
    }
    file = (char *)tb_model_alloc(gltf->scratch, text_length + 1u, 1);
    if (file == NULL)
    {
        return tb_gltf_no_memory(gltf);
    }
    memcpy(file, text, text_length);
    if (!tb_gltf_unescape(file, &text_length))
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, where, index, "a URI of broken escapes");
    }
    const tb_model_result placed = tb_gltf_uri_path(gltf, where, index, file, text_length, &path);
    return placed == TB_MODEL_OK ? tb_model_read_file(gltf, path, bytes, length) : placed;
}

/* ---------------------------------------------------------------------------
 * The container and the document.
 * ------------------------------------------------------------------------- */

static uint32_t tb_glb_word(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 |
           (uint32_t)bytes[3] << 24;
}

/* Find a .glb's document and binary chunk. */
static tb_model_result tb_glb_read(tb_gltf *gltf, const uint8_t *bytes, size_t length,
                                   const char **text, size_t *text_length)
{
    size_t position = TB_GLB_HEADER_BYTES;

    if (length < TB_GLB_HEADER_BYTES)
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, NULL, 0, "the header ends early");
    }
    if (tb_glb_word(bytes + 4) != TB_GLB_VERSION)
    {
        return tb_gltf_fail(gltf, TB_MODEL_UNSUPPORTED, NULL, 0,
                            "a binary glTF of another version than 2");
    }
    const size_t total = tb_glb_word(bytes + 8);
    if (total > length || total < TB_GLB_HEADER_BYTES)
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, NULL, 0, "the file ends early");
    }
    for (size_t chunk = 0; total - position >= TB_GLB_CHUNK_BYTES; chunk++)
    {
        const size_t size = tb_glb_word(bytes + position);
        const uint32_t kind = tb_glb_word(bytes + position + 4);
        position += TB_GLB_CHUNK_BYTES;
        if (size > total - position)
        {
            return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "chunk", chunk, "it ends early");
        }
        if (chunk == 0 && kind == TB_GLB_JSON)
        {
            *text = (const char *)(bytes + position);
            *text_length = size;
        }
        else if (chunk == 1 && kind == TB_GLB_BINARY)
        {
            gltf->binary = bytes + position;
            gltf->binary_length = size;
        }
        position += size;
    }
    if (*text == NULL)
    {
        return tb_gltf_fail(gltf, TB_MODEL_MALFORMED, "chunk", 0, "it is not the document");
    }
    return TB_MODEL_OK;
}

/* Refuse a file that requires what the reader does not do, and note what it
 * uses that is left out. */
static tb_model_result tb_gltf_check_extensions(tb_gltf *gltf)
{
    static const char *const lists[] = {"extensionsRequired", "extensionsUsed"};

    for (size_t list = 0; list < TB_GLTF_COUNT_OF(lists); list++)
    {
        size_t count = 0;
        const tb_json_value *const names = tb_gltf_array(gltf->root, lists[list], &count);
        for (size_t index = 0; index < count; index++)
        {
            bool known = false;
            for (size_t extension = 0; extension < TB_GLTF_COUNT_OF(tb_gltf_extensions);
                 extension++)
            {
                known = known ||
                        tb_gltf_equals(tb_json_at(names, index), tb_gltf_extensions[extension]);
            }
            if (!known && list == 0)
            {
                size_t length = 0;
                char reason[TB_MODEL_ERROR_CAPACITY] = {0};
                const char *const name = tb_json_as_text(tb_json_at(names, index), &length);
                (void)tb_fmt_buffer(reason, sizeof(reason), "it requires %.64s, which is not read",
                                    name != NULL ? name : "a broken extension");
                return tb_gltf_fail(gltf, TB_MODEL_UNSUPPORTED, NULL, 0, reason);
            }
            if (!known)
            {
                gltf->model->contents.left_out |= TB_MODEL_LEFT_OUT_EXTENSIONS;
            }
        }
    }
    return TB_MODEL_OK;
}

/* Read what the document describes, each part after those it names. */
static tb_model_result tb_gltf_read_parts(tb_gltf *gltf)
{
    static tb_model_result (*const parts[])(tb_gltf *) = {
        tb_gltf_check_extensions, tb_gltf_read_buffers, tb_gltf_read_images,
        tb_gltf_read_materials,   tb_gltf_read_meshes,  tb_gltf_read_nodes,
        tb_gltf_read_skins,       tb_gltf_measure,      tb_gltf_read_animations};
    size_t cameras = 0;

    if (!tb_gltf_is(tb_gltf_get(gltf->root, "asset"), "version", "2.0") &&
        !tb_gltf_is(tb_gltf_get(gltf->root, "asset"), "version", "2.1"))
    {
        return tb_gltf_fail(gltf, TB_MODEL_UNSUPPORTED, NULL, 0,
                            "a glTF document of another version than 2");
    }
    (void)tb_gltf_array(gltf->root, "cameras", &cameras);
    if (cameras > 0)
    {
        gltf->model->contents.left_out |= TB_MODEL_LEFT_OUT_CAMERAS;
    }
    for (size_t part = 0; part < TB_GLTF_COUNT_OF(parts); part++)
    {
        const tb_model_result result = parts[part](gltf);
        if (result != TB_MODEL_OK)
        {
            return result;
        }
    }
    return TB_MODEL_OK;
}

tb_model_result tb_gltf_read(tb_gltf *gltf, const uint8_t *bytes, size_t length)
{
    tb_json_error why = TB_ZERO;
    tb_arena *arena = NULL;
    const char *text = NULL;
    size_t text_length = 0;
    tb_model_result result = TB_MODEL_OK;

    if (length >= 4 && tb_glb_word(bytes) == TB_GLB_MAGIC)
    {
        result = tb_glb_read(gltf, bytes, length, &text, &text_length);
        if (result != TB_MODEL_OK)
        {
            return result;
        }
    }
    else
    {
        size_t first = 0;
        while (first < length && (bytes[first] == ' ' || bytes[first] == '\t' ||
                                  bytes[first] == '\r' || bytes[first] == '\n'))
        {
            first++;
        }
        if (first == length || bytes[first] != '{')
        {
            return tb_gltf_fail(gltf, TB_MODEL_UNKNOWN_FORMAT, NULL, 0,
                                "bytes of no model format the engine reads");
        }
        text = (const char *)bytes;
        text_length = length;
    }
    arena = tb_arena_create(TB_GLTF_ARENA_BYTES);
    if (tb_json_parse(text, text_length, NULL, arena, &gltf->root, &why) != TB_JSON_OK)
    {
        char reason[TB_MODEL_ERROR_CAPACITY] = {0};
        (void)tb_fmt_buffer(reason, sizeof(reason), "line %zu, column %zu: %s", why.line,
                            why.column, why.reason);
        result = tb_gltf_fail(gltf, TB_MODEL_MALFORMED, NULL, 0, reason);
        goto done;
    }
    if (tb_json_type_of(gltf->root) != TB_JSON_OBJECT)
    {
        result = tb_gltf_fail(gltf, TB_MODEL_MALFORMED, NULL, 0, "the document is no object");
        goto done;
    }
    result = tb_gltf_read_parts(gltf);
done:
    tb_arena_destroy(arena);
    return result;
}
