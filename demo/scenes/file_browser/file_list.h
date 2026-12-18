/* The entries a file browser shows: a directory of the disk, or generated
 * entries that are on no disk, with their order, their text in columns,
 * and the rules of renaming and moving them. It knows nothing of the GUI:
 * a table and an icon grid ask it for what they draw. */
#ifndef DEMO_FILE_LIST_H
#define DEMO_FILE_LIST_H

#include "badger/text.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* What a list view shows of an entry, in the order of its columns. */
typedef enum file_column
{
    FILE_COLUMN_NAME,
    FILE_COLUMN_SIZE,
    FILE_COLUMN_MODIFIED,
    FILE_COLUMN_KIND,
    FILE_COLUMN_COUNT
} file_column;

#define FILE_NAME_SIZE 128
#define FILE_PATH_SIZE 1024

typedef struct file_entry
{
    char name[FILE_NAME_SIZE];
    bool directory;
    uint64_t size;    /* bytes; 0 for a directory */
    int64_t modified; /* seconds since 1970, in UTC */
} file_entry;

typedef struct file_list
{
    file_entry *entries;
    size_t count;
    size_t capacity;
    /* The directory read; "" for generated entries, which are renamed and
     * moved in the list alone. */
    char path[FILE_PATH_SIZE];
    size_t skipped; /* entries whose names were too long to hold */
} file_list;

const char *file_column_name(file_column column);

/* Read a directory's entries, folders first and then by name. false
 * leaves the list as it was and says why. */
bool file_list_read(file_list *list, const char *path, const char **reason);

/* Make `count` entries that are on no disk, the same for the same seed. */
void file_list_generate(file_list *list, size_t count, uint64_t seed);
void file_list_free(file_list *list);

/* What an entry is, by its name: "Folder", "Image", "Source", "Text",
 * "Data" or "File". */
const char *file_entry_kind(const file_entry *entry);

/* A cell's text. A size is in bytes, KB, MB or GB; a time is
 * "2026-12-17 14:05", in UTC. */
tb_text file_list_cell(const file_list *list, size_t row, file_column column, char *buffer,
                       size_t capacity);

/* The order of two rows by a column. Folders come before files by name. */
int file_list_compare(const file_list *list, size_t left, size_t right, file_column column);

/* The path of an entry, or of the directory above the list's; false when
 * it does not fit, or the list is of generated entries or has no parent. */
bool file_list_path_of(const file_list *list, size_t row, char *buffer, size_t capacity);
bool file_list_parent(const file_list *list, char *buffer, size_t capacity);

/* Rename an entry, on the disk when the list is of a directory. false
 * changes nothing and says why: a name is not empty, has no separator, is
 * not "." or "..", is not another entry's, and fits. */
bool file_list_rename(file_list *list, size_t row, tb_text name, const char **reason);

/* Move an entry into a folder of the same list, on the disk when the list
 * is of a directory: it leaves the list. false changes nothing and says
 * why: the target is a folder, and not the entry itself. */
bool file_list_move(file_list *list, size_t row, size_t into, const char **reason);

/* A size as a person reads it, and a time as a date, written to a buffer. */
void file_size_text(uint64_t size, char *buffer, size_t capacity);
void file_time_text(int64_t seconds, char *buffer, size_t capacity);

#endif
