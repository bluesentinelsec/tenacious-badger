/* A storage of the tests' own, in memory: the save store's escape hatch for
 * where its files are kept. It lets a case damage a file, see which files
 * there are, and have a write refused as a full disk refuses it, none of
 * which a real directory does on demand. */
#ifndef SAVE_FIXTURE_H
#define SAVE_FIXTURE_H

#include "badger/save.h"

#include <stdbool.h>
#include <stddef.h>

#define MEMORY_FILES_MOST 32
#define MEMORY_NAME_CAPACITY 96

typedef struct memory_file
{
    char name[MEMORY_NAME_CAPACITY];
    unsigned char *bytes;
    size_t length;
} memory_file;

typedef struct memory_storage
{
    memory_file files[MEMORY_FILES_MOST];
    size_t count;
    /* What the next stores of a name ending in `refuse_suffix` return, in
     * place of storing; TB_FS_OK stores. */
    tb_fs_result refuse;
    const char *refuse_suffix;
    size_t stores; /* Files stored. */
    size_t loads;  /* Files loaded. */
} memory_storage;

/* The table of a memory storage, for tb_save_store_options. */
tb_save_storage memory_storage_table(memory_storage *storage);

/* A file by name, or NULL. */
memory_file *memory_storage_find(memory_storage *storage, const char *name);

/* Put a file of the test's own in the storage, in place of one of its name;
 * false when the storage has no room for another file. */
bool memory_storage_put(memory_storage *storage, const char *name, const void *bytes,
                        size_t length);

/* Release every file. */
void memory_storage_free(memory_storage *storage);

#endif
