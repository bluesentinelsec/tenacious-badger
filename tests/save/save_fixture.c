/* The tests' storage in memory: see save_fixture.h. */
#include "save_fixture.h"

#include "badger/memory.h"
#include "badger/str.h"

#include <string.h>

memory_file *memory_storage_find(memory_storage *storage, const char *name)
{
    for (size_t index = 0; index < storage->count; index++)
    {
        if (tb_str_equal(storage->files[index].name, name))
        {
            return &storage->files[index];
        }
    }
    return NULL;
}

bool memory_storage_put(memory_storage *storage, const char *name, const void *bytes, size_t length)
{
    memory_file *file = memory_storage_find(storage, name);

    /* No check of the test framework's here: a store runs this on a worker,
     * and the framework's checks are the test thread's alone. */
    if (file == NULL)
    {
        if (storage->count >= MEMORY_FILES_MOST || tb_str_length(name) >= MEMORY_NAME_CAPACITY)
        {
            return false;
        }
        file = &storage->files[storage->count];
        storage->count++;
        memcpy(file->name, name, tb_str_length(name) + 1);
        file->bytes = NULL;
    }
    tb_free(file->bytes);
    file->bytes = (unsigned char *)(length > 0 ? tb_malloc(length) : NULL);
    file->length = length;
    if (length > 0)
    {
        memcpy(file->bytes, bytes, length);
    }
    return true;
}

void memory_storage_free(memory_storage *storage)
{
    for (size_t index = 0; index < storage->count; index++)
    {
        tb_free(storage->files[index].bytes);
    }
    *storage = TB_LITERAL(memory_storage) TB_ZERO;
}

static tb_fs_result memory_load(void *context, const char *name, size_t maximum, void **bytes,
                                size_t *length)
{
    memory_storage *const storage = (memory_storage *)context;
    const memory_file *const file = memory_storage_find(storage, name);

    if (file == NULL)
    {
        return TB_FS_NOT_FOUND;
    }
    if (file->length > maximum)
    {
        return TB_FS_TOO_LARGE;
    }
    storage->loads++;
    *bytes = file->length > 0 ? tb_malloc(file->length) : NULL;
    *length = file->length;
    if (file->length > 0)
    {
        memcpy(*bytes, file->bytes, file->length);
    }
    return TB_FS_OK;
}

static tb_fs_result memory_store(void *context, const char *name, const void *bytes, size_t length)
{
    memory_storage *const storage = (memory_storage *)context;

    if (storage->refuse != TB_FS_OK &&
        (storage->refuse_suffix == NULL || tb_str_ends_with(name, storage->refuse_suffix)))
    {
        return storage->refuse;
    }
    if (!memory_storage_put(storage, name, bytes, length))
    {
        return TB_FS_NO_SPACE;
    }
    storage->stores++;
    return TB_FS_OK;
}

static tb_fs_result memory_erase(void *context, const char *name)
{
    memory_storage *const storage = (memory_storage *)context;
    memory_file *const file = memory_storage_find(storage, name);

    if (file == NULL)
    {
        return TB_FS_NOT_FOUND;
    }
    tb_free(file->bytes);
    *file = storage->files[storage->count - 1];
    storage->count--;
    return TB_FS_OK;
}

static tb_fs_result memory_list(void *context, tb_save_storage_visit_function *visit,
                                void *visit_context)
{
    memory_storage *const storage = (memory_storage *)context;

    for (size_t index = 0; index < storage->count; index++)
    {
        visit(visit_context, storage->files[index].name);
    }
    return TB_FS_OK;
}

tb_save_storage memory_storage_table(memory_storage *storage)
{
    return TB_LITERAL(tb_save_storage){.load = memory_load,
                                       .store = memory_store,
                                       .erase = memory_erase,
                                       .list = memory_list,
                                       .context = storage};
}
