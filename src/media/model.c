/* Models: their memory, their results, and reading their files. */
#include "badger/model.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/str.h"
#include "badger/stream.h"
#include "badger/vfs.h"
#include "model_internal.h"

#include <stdalign.h>

/* Bytes a block's data is aligned to: enough for anything a model holds. */
#define TB_MODEL_ALIGNMENT 16u

struct tb_model_block
{
    alignas(TB_MODEL_ALIGNMENT) tb_model_block *next;
    size_t size; /* bytes of the header and what follows */
};

static const char *const tb_model_result_names[] = {
    "ok",          "invalid argument", "out of memory", "too large",   "unknown format",
    "unsupported", "malformed",        "not found",     "input failed"};

const char *tb_model_result_name(tb_model_result result)
{
    const size_t count = sizeof(tb_model_result_names) / sizeof(tb_model_result_names[0]);

    if ((size_t)result >= count)
    {
        return "unknown result";
    }
    return tb_model_result_names[result];
}

void *tb_model_alloc(tb_model *model, size_t count, size_t size)
{
    tb_model_block *block = NULL;

    if (count != 0 && size > (SIZE_MAX - sizeof(*block)) / count)
    {
        return NULL;
    }
    const size_t bytes = sizeof(*block) + count * size;
    block =
        (tb_model_block *)tb_allocator_try_calloc(&model->allocator, 1, bytes, TB_MODEL_ALIGNMENT);
    if (block == NULL)
    {
        return NULL;
    }
    block->size = bytes;
    block->next = model->blocks;
    model->blocks = block;
    return block + 1;
}

void tb_model_free_blocks(tb_model *model)
{
    while (model->blocks != NULL)
    {
        tb_model_block *const block = model->blocks;
        model->blocks = block->next;
        tb_allocator_free(&model->allocator, block, block->size, TB_MODEL_ALIGNMENT);
    }
}

void tb_model_destroy(tb_model *model)
{
    if (model == NULL)
    {
        return;
    }
    for (size_t clip = 0; clip < model->contents.clip_count; clip++)
    {
        tb_anim_clip_destroy(model->clips[clip]);
    }
    tb_skeleton_destroy(model->skeleton);
    for (size_t image = 0; image < model->contents.image_count; image++)
    {
        tb_bitmap_destroy(model->bitmaps[image]);
    }
    tb_model_free_blocks(model);
    const tb_allocator allocator = model->allocator;
    TB_ALLOCATOR_DELETE(&allocator, tb_model, model);
}

const tb_model_contents *tb_model_contents_of(const tb_model *model)
{
    TB_ASSERT(model != NULL);
    return &model->contents;
}

uint32_t tb_model_find_clip(const tb_model *model, const char *name)
{
    TB_ASSERT(model != NULL && name != NULL);
    for (size_t clip = 0; clip < model->contents.clip_count; clip++)
    {
        const char *const found = tb_anim_clip_name(model->clips[clip]);
        if (found != NULL && tb_str_equal(found, name))
        {
            return (uint32_t)clip;
        }
    }
    return TB_MODEL_NONE;
}

tb_model_result tb_gltf_fail(tb_gltf *gltf, tb_model_result result, const char *where, size_t index,
                             const char *reason)
{
    char place[96] = {0};
    const bool named = gltf->name != NULL;

    if (where != NULL)
    {
        (void)tb_fmt_buffer(place, sizeof(place), "%s[%zu]: ", where, index);
    }
    gltf->error->result = result;
    (void)tb_fmt_buffer(gltf->error->message, sizeof(gltf->error->message), "%s%s%s%s",
                        named ? gltf->name : "", named ? ": " : "", place, reason);
    return result;
}

tb_model_result tb_gltf_no_memory(tb_gltf *gltf)
{
    return tb_gltf_fail(gltf, TB_MODEL_NO_MEMORY, NULL, 0, "no memory for what the file holds");
}

/* ---------------------------------------------------------------------------
 * Files.
 * ------------------------------------------------------------------------- */

/* Open a file of the VFS, or of the file system when there is none. */
static tb_model_result tb_model_open(const tb_gltf *gltf, const char *path, tb_stream *stream)
{
    const size_t length = tb_str_length(path);

    if (gltf->vfs != NULL)
    {
        const tb_vfs_result opened =
            tb_vfs_open(gltf->vfs, path, length, &gltf->scratch->allocator, stream);
        if (opened == TB_VFS_OK)
        {
            return TB_MODEL_OK;
        }
        return opened == TB_VFS_NOT_FOUND || opened == TB_VFS_NOT_A_FILE || opened == TB_VFS_INVALID
                   ? TB_MODEL_NOT_FOUND
                   : TB_MODEL_INPUT_FAILED;
    }
    const tb_fs_result opened = tb_stream_open_file((tb_path_view){path, length}, TB_FILE_READ,
                                                    &gltf->scratch->allocator, stream);
    if (opened == TB_FS_OK)
    {
        return TB_MODEL_OK;
    }
    return opened == TB_FS_NOT_FOUND || opened == TB_FS_IS_DIRECTORY ||
                   opened == TB_FS_NOT_DIRECTORY || opened == TB_FS_INVALID
               ? TB_MODEL_NOT_FOUND
               : TB_MODEL_INPUT_FAILED;
}

/* Say that a file failed: the document itself, or one it names. */
static tb_model_result tb_model_file_fail(tb_gltf *gltf, tb_model_result result, const char *path,
                                          const char *reason)
{
    char message[TB_MODEL_ERROR_CAPACITY] = {0};

    if (path == gltf->name)
    {
        return tb_gltf_fail(gltf, result, NULL, 0, reason);
    }
    (void)tb_fmt_buffer(message, sizeof(message), "%s: %s", path, reason);
    return tb_gltf_fail(gltf, result, NULL, 0, message);
}

tb_model_result tb_model_read_file(tb_gltf *gltf, const char *path, const uint8_t **bytes,
                                   size_t *length)
{
    tb_stream stream = {0};
    uint64_t size = 0;
    uint8_t *buffer = NULL;
    tb_model_result result = tb_model_open(gltf, path, &stream);

    if (result != TB_MODEL_OK)
    {
        return tb_model_file_fail(gltf, result, path,
                                  result == TB_MODEL_NOT_FOUND ? "no such file"
                                                               : "the file cannot be opened");
    }
    if (tb_stream_size(&stream, &size) != TB_STREAM_OK)
    {
        result = tb_model_file_fail(gltf, TB_MODEL_INPUT_FAILED, path, "the file has no size");
        goto done;
    }
    if (size > gltf->max_bytes)
    {
        result = tb_model_file_fail(gltf, TB_MODEL_TOO_LARGE, path, "a file longer than the limit");
        goto done;
    }
    buffer = (uint8_t *)tb_model_alloc(gltf->scratch, (size_t)size, 1);
    if (buffer == NULL)
    {
        result = tb_model_file_fail(gltf, TB_MODEL_NO_MEMORY, path, "no memory for the file");
        goto done;
    }
    if (tb_stream_read_exact(&stream, buffer, (size_t)size) != TB_STREAM_OK)
    {
        result = tb_model_file_fail(gltf, TB_MODEL_INPUT_FAILED, path, "the file cannot be read");
        goto done;
    }
    *bytes = buffer;
    *length = (size_t)size;
done:
    (void)tb_stream_close(&stream);
    return result;
}

/* ---------------------------------------------------------------------------
 * Reading.
 * ------------------------------------------------------------------------- */

/* What tb_model_decode() and tb_model_load() share: read the document from
 * its name when `load`, and else from the bytes. */
static tb_model_result tb_model_make(const uint8_t *bytes, size_t length, bool load,
                                     const char *name, struct tb_vfs *vfs,
                                     const tb_model_decode_options *options,
                                     const tb_allocator *allocator, tb_model **model,
                                     tb_model_error *error)
{
    const tb_model_decode_options none = {0};
    const tb_model_decode_options *const given = options != NULL ? options : &none;
    tb_model_error ignored = TB_ZERO;
    tb_model scratch = {.allocator = tb_allocator_resolve(allocator)};
    tb_gltf gltf = {
        .scratch = &scratch,
        .vfs = vfs,
        .name = name,
        .max_bytes = given->max_bytes != 0 ? given->max_bytes : TB_MODEL_DEFAULT_MAX_BYTES,
        .values_left = given->max_values != 0 ? given->max_values : TB_MODEL_DEFAULT_MAX_VALUES,
        .no_images = given->no_images,
        .error = error != NULL ? error : &ignored};
    const uint8_t *file = bytes;
    size_t file_length = length;
    tb_model_result result = TB_MODEL_OK;

    *model = NULL;
    *gltf.error = (tb_model_error){.result = TB_MODEL_OK};
    if (gltf.max_bytes >= SIZE_MAX / 2u || gltf.values_left >= SIZE_MAX / sizeof(tb_mat4))
    {
        return tb_gltf_fail(&gltf, TB_MODEL_INVALID, NULL, 0, "limits over what memory can hold");
    }
    gltf.model =
        (tb_model *)tb_allocator_try_calloc(allocator, 1, sizeof(tb_model), alignof(tb_model));
    if (gltf.model == NULL)
    {
        return tb_gltf_no_memory(&gltf);
    }
    gltf.model->allocator = scratch.allocator;
    if (load)
    {
        result = tb_model_read_file(&gltf, name, &file, &file_length);
    }
    else if (length > gltf.max_bytes)
    {
        result = tb_gltf_fail(&gltf, TB_MODEL_TOO_LARGE, NULL, 0, "a file longer than the limit");
    }
    if (result == TB_MODEL_OK)
    {
        result = tb_gltf_read(&gltf, file, file_length);
    }
    tb_model_free_blocks(&scratch);
    if (result != TB_MODEL_OK)
    {
        tb_model_destroy(gltf.model);
        return result;
    }
    *model = gltf.model;
    return TB_MODEL_OK;
}

tb_model_result tb_model_decode(const void *bytes, size_t length, struct tb_vfs *vfs,
                                const tb_model_decode_options *options,
                                const tb_allocator *allocator, tb_model **model,
                                tb_model_error *error)
{
    TB_ASSERT(bytes != NULL || length == 0);
    TB_ASSERT(model != NULL);
    return tb_model_make((const uint8_t *)bytes, length, false,
                         options != NULL ? options->name : NULL, vfs, options, allocator, model,
                         error);
}

tb_model_result tb_model_load(struct tb_vfs *vfs, const char *path,
                              const tb_model_decode_options *options, const tb_allocator *allocator,
                              tb_model **model, tb_model_error *error)
{
    TB_ASSERT(path != NULL && model != NULL);
    return tb_model_make(NULL, 0, true, path, vfs, options, allocator, model, error);
}
