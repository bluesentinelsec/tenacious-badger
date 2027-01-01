/* The files that belong to a program, wherever its build put them (badger/vfs.h):
 * inside it, in a file beside it, or in the directories they are written in. */
#include "vfs_internal.h"

#include "badger/assert.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/package.h"
#include "badger/path.h"
#include "badger/str.h"

/* Where macOS's bundles have a program's files, from the program's own directory. */
#define TB_VFS_BUNDLE_RESOURCES "../Resources"

static tb_path_view tb_vfs_view(const char *path)
{
    return TB_LITERAL(tb_path_view){path, tb_str_length(path)};
}

/* `name` in a directory that is itself `place` from another. The caller frees. */
static char *tb_vfs_file_in(const char *directory, const char *place, const char *name)
{
    const tb_path_style style = tb_fs_native_style();
    tb_path_result joined = TB_PATH_OK;
    char *const there =
        tb_path_join_new(NULL, style, tb_vfs_view(directory), tb_vfs_view(place), &joined);
    TB_ASSERT(there != NULL);
    char *const file =
        tb_path_join_new(NULL, style, tb_vfs_view(there), tb_vfs_view(name), &joined);
    TB_ASSERT(file != NULL);
    tb_str_free(NULL, there);
    return file;
}

/* A file of the program's directory, or of its bundle's Resources where only that has it.
 * The caller frees; NULL when the system does not say where the program is. */
static char *tb_vfs_beside_program(const char *name)
{
    size_t required = 0;
    tb_fs_info info = TB_ZERO;
    char *found = NULL;

    (void)tb_fs_get_location(TB_FS_EXECUTABLE, NULL, 0, &required);
    char *const directory = (char *)tb_calloc(required + 1, 1);
    if (tb_fs_get_location(TB_FS_EXECUTABLE, directory, required + 1, &required) == TB_FS_OK)
    {
        found = tb_vfs_file_in(directory, ".", name);
        char *const bundled = tb_vfs_file_in(directory, TB_VFS_BUNDLE_RESOURCES, name);
        if (tb_fs_query(tb_vfs_view(found), &info) != TB_FS_OK &&
            tb_fs_query(tb_vfs_view(bundled), &info) == TB_FS_OK)
        {
            tb_str_free(NULL, found);
            found = tb_str_dup(NULL, bundled);
        }
        tb_str_free(NULL, bundled);
    }
    tb_free(directory);
    return found;
}

/* Copies what is said to where the caller wants it, and frees it. */
static void tb_vfs_say(char *problem, size_t capacity, char *said)
{
    if (problem != NULL && capacity > 0)
    {
        (void)tb_fmt_buffer(problem, capacity, "%s", said);
    }
    tb_str_free(NULL, said);
}

static tb_vfs_result tb_vfs_mount_beside(tb_vfs *vfs, const char *point, size_t point_length,
                                         const char *name, const uint8_t *key, int priority,
                                         char *problem, size_t capacity)
{
    char *const path = tb_vfs_beside_program(name);
    const tb_vfs_result result =
        path != NULL ? tb_vfs_mount_archive_file(vfs, point, point_length, path, key, priority)
                     : TB_VFS_INPUT_FAILED;

    if (result == TB_VFS_NOT_FOUND)
    {
        tb_vfs_say(problem, capacity,
                   tb_fmt_string(NULL,
                                 "%s is missing, which holds the program's files: keep it beside "
                                 "the program, as it came",
                                 name));
    }
    else if (result != TB_VFS_OK)
    {
        tb_vfs_say(problem, capacity,
                   tb_fmt_string(NULL,
                                 "%s, beside the program: %s; it is damaged, or another "
                                 "program's: get both again",
                                 name, tb_vfs_result_name(result)));
    }
    tb_str_free(NULL, path);
    return result;
}

/* A directory's own point: its name, beneath the point that all is mounted at. */
static tb_vfs_result tb_vfs_mount_live(tb_vfs *vfs, const char *point, size_t point_length,
                                       const tb_vfs_live_directory *directory, int priority)
{
    const size_t name_length = tb_str_length(directory->name);
    if (point_length == 0 || name_length == 0)
    {
        return tb_vfs_mount_directory(vfs, name_length == 0 ? point : directory->name,
                                      name_length == 0 ? point_length : name_length,
                                      directory->path, priority);
    }
    char *const whole = tb_fmt_string(NULL, "%.*s/%s", (int)point_length, point, directory->name);
    const tb_vfs_result result =
        tb_vfs_mount_directory(vfs, whole, tb_str_length(whole), directory->path, priority);
    tb_str_free(NULL, whole);
    return result;
}

tb_vfs_result tb_vfs_mount_carried(tb_vfs *vfs, const char *point, size_t point_length,
                                   const tb_vfs_archive *archive, int priority, char *problem,
                                   size_t capacity)
{
    uint8_t made[TB_PACKAGE_KEY_SIZE] = {0};
    volatile uint8_t *const wiped = made;
    const uint8_t *key = NULL;
    tb_vfs_result result = TB_VFS_OK;

    TB_ASSERT(vfs != NULL && archive != NULL);
    TB_ASSERT(archive->bytes != NULL || archive->size == 0);
    TB_ASSERT(archive->directories != NULL || archive->directory_count == 0);
    key = archive->key;
    if (key == NULL && archive->key_function != NULL)
    {
        archive->key_function(made);
        key = made;
    }
    if (archive->size > 0)
    {
        result = tb_vfs_mount_archive_memory(vfs, point, point_length, archive->bytes,
                                             archive->size, key, priority);
        if (result != TB_VFS_OK)
        {
            tb_vfs_say(problem, capacity,
                       tb_fmt_string(NULL, "what is inside it: %s; it is damaged: get it again",
                                     tb_vfs_result_name(result)));
        }
    }
    if (result == TB_VFS_OK && archive->file != NULL)
    {
        result = tb_vfs_mount_beside(vfs, point, point_length, archive->file, key, priority,
                                     problem, capacity);
    }
    for (size_t index = 0; result == TB_VFS_OK && index < archive->directory_count; index++)
    {
        const tb_vfs_live_directory *const directory = &archive->directories[index];
        result = tb_vfs_mount_live(vfs, point, point_length, directory, priority);
        if (result != TB_VFS_OK)
        {
            tb_vfs_say(problem, capacity,
                       tb_fmt_string(NULL,
                                     "%s: %s; this build is for development, and reads its files "
                                     "where they are written: badger package makes a program that "
                                     "takes them with it",
                                     directory->path, tb_vfs_result_name(result)));
        }
    }
    for (size_t index = 0; index < sizeof(made); index++)
    {
        wiped[index] = 0;
    }
    return result;
}
