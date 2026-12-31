/* Dependencies: the checksum of a package's source, the same on every
 * platform for the same tree. */
#include "dependencies_internal.h"

#include "badger/assert.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/size.h"
#include "badger/sort.h"
#include "badger/str.h"

#include <string.h>

/* Bytes git looks at to tell a binary file from a text. */
#define TB_DEPENDENCIES_TEXT_PROBE 8000u

/* What a checksum's text begins with. */
#define TB_DEPENDENCIES_CHECKSUM_PREFIX "sha256:"

void tb_dependencies_hash_content(const void *bytes, size_t length, uint8_t digest[TB_SHA256_SIZE])
{
    const unsigned char *const data = (const unsigned char *)bytes;
    const size_t probe = length < TB_DEPENDENCIES_TEXT_PROBE ? length : TB_DEPENDENCIES_TEXT_PROBE;
    tb_sha256_state hash = TB_ZERO;
    size_t begin = 0;

    TB_ASSERT(bytes != NULL || length == 0);
    TB_ASSERT(digest != NULL);
    if (length == 0 || memchr(data, 0, probe) != NULL)
    {
        tb_sha256(bytes, length, digest);
        return;
    }
    /* A text: every "\r\n" is hashed as "\n", by leaving out each '\r' that
     * a '\n' follows. */
    tb_sha256_init(&hash);
    for (size_t index = 0; index + 1u < length; index++)
    {
        if (data[index] == '\r' && data[index + 1u] == '\n')
        {
            tb_sha256_update(&hash, data + begin, index - begin);
            begin = index + 1u;
        }
    }
    tb_sha256_update(&hash, data + begin, length - begin);
    tb_sha256_final(&hash, digest);
}

static int tb_dependencies_compare_files(const void *left, const void *right, void *context)
{
    (void)context;
    return tb_str_compare(((const tb_dependency_file *)left)->path,
                          ((const tb_dependency_file *)right)->path);
}

/* Whether a path of a listing is relative, uses `/`, and keeps the listing's
 * lines whole. */
static bool tb_dependencies_listing_path(const char *path)
{
    const size_t length = tb_str_length(path);
    return length > 0 && path[0] != '/' &&
           tb_str_find_any(path, 0, length, "\\\r\n") == TB_STR_NOT_FOUND;
}

/* Writes 32 bytes as 64 hexadecimal digits, terminated. */
static void tb_dependencies_hex(const uint8_t digest[TB_SHA256_SIZE], char *text)
{
    static const char digits[] = "0123456789abcdef";
    for (size_t index = 0; index < TB_SHA256_SIZE; index++)
    {
        text[index * 2u] = digits[digest[index] >> 4];
        text[index * 2u + 1u] = digits[digest[index] & 0x0fu];
    }
    text[TB_SHA256_SIZE * 2u] = '\0';
}

tb_dependencies_result tb_dependencies_checksum_files(
    tb_dependency_file *files, size_t count, char checksum[TB_DEPENDENCIES_CHECKSUM_CAPACITY])
{
    tb_sha256_state hash = TB_ZERO;
    uint8_t digest[TB_SHA256_SIZE] = {0};
    char hex[TB_SHA256_SIZE * 2u + 1u] = {0};

    TB_ASSERT(files != NULL || count == 0);
    TB_ASSERT(checksum != NULL);
    for (size_t index = 0; index < count; index++)
    {
        TB_ASSERT(files[index].path != NULL);
        if (!tb_dependencies_listing_path(files[index].path))
        {
            return TB_DEPENDENCIES_INVALID;
        }
    }
    if (count > 1)
    {
        tb_sort(files, count, sizeof(*files), tb_dependencies_compare_files, NULL);
    }
    tb_sha256_init(&hash);
    for (size_t index = 0; index < count; index++)
    {
        if (index > 0 && tb_str_equal(files[index - 1u].path, files[index].path))
        {
            return TB_DEPENDENCIES_INVALID;
        }
        tb_dependencies_hex(files[index].digest, hex);
        tb_sha256_update(&hash, hex, TB_SHA256_SIZE * 2u);
        tb_sha256_update(&hash, files[index].executable ? " x " : " - ", 3);
        tb_sha256_update(&hash, files[index].path, tb_str_length(files[index].path));
        tb_sha256_update(&hash, "\n", 1);
    }
    tb_sha256_final(&hash, digest);
    tb_dependencies_hex(digest, hex);
    (void)tb_fmt_buffer(checksum, TB_DEPENDENCIES_CHECKSUM_CAPACITY, "%s%s",
                        TB_DEPENDENCIES_CHECKSUM_PREFIX, hex);
    return TB_DEPENDENCIES_OK;
}

/* -------------------------------------------------------------------------
 * A directory.
 * ------------------------------------------------------------------------- */

/* The files of a directory, gathered for a checksum. */
typedef struct tb_dependencies_walk
{
    const char *root;
    tb_dependency_executable_function *executable;
    void *context;
    tb_dependency_file *files;
    char **paths; /* What each file's path points to, owned here. */
    size_t count;
    size_t capacity;
    char *message;
    size_t message_capacity;
} tb_dependencies_walk;

static void tb_dependencies_walk_release(tb_dependencies_walk *walk)
{
    for (size_t index = 0; index < walk->count; index++)
    {
        tb_str_free(NULL, walk->paths[index]);
    }
    tb_free(walk->files);
    tb_free(walk->paths);
    walk->files = NULL;
    walk->paths = NULL;
    walk->count = 0;
    walk->capacity = 0;
}

static tb_dependencies_result tb_dependencies_walk_file(tb_dependencies_walk *walk,
                                                        const char *full, const char *relative)
{
    tb_fs_buffer buffer = {0};
    tb_fs_result read = TB_FS_OK;
    tb_dependency_file *file = NULL;

    read = tb_fs_read_file(tb_path_from_string(full), NULL, TB_DEPENDENCIES_FILE_LIMIT, &buffer);
    if (read != TB_FS_OK)
    {
        return tb_dependencies_say(TB_DEPENDENCIES_OS_ERROR, walk->message, walk->message_capacity,
                                   "could not read %s: %s", full, tb_fs_result_name(read));
    }
    if (walk->count == walk->capacity)
    {
        size_t capacity = 0;
        if (!tb_size_grow(walk->capacity, walk->count + 1u, sizeof(*walk->files), &capacity))
        {
            /* coverage-off: more files than memory holds */
            tb_fs_buffer_free(&buffer);
            return TB_DEPENDENCIES_TOO_LARGE;
            /* coverage-on */
        }
        walk->files =
            (tb_dependency_file *)tb_realloc_array(walk->files, capacity, sizeof(*walk->files));
        walk->paths = (char **)tb_realloc_array(walk->paths, capacity, sizeof(*walk->paths));
        walk->capacity = capacity;
    }
    file = &walk->files[walk->count];
    *file = TB_LITERAL(tb_dependency_file){0};
    walk->paths[walk->count] = tb_str_dup(NULL, relative);
    file->path = walk->paths[walk->count];
    file->executable = walk->executable != NULL ? walk->executable(walk->context, relative) : false;
    tb_dependencies_hash_content(buffer.data, buffer.length, file->digest);
    walk->count++;
    tb_fs_buffer_free(&buffer);
    return TB_DEPENDENCIES_OK;
}

/* Gathers every file under `relative` (empty for the root), leaving out
 * each directory named `.git`. */
static tb_dependencies_result tb_dependencies_walk_directory(tb_dependencies_walk *walk,
                                                             const char *relative);

/* The paths one level of a walk names, kept on the heap: a walk recurses
 * once a directory deep, and four paths a level would fill the stack. */
typedef struct tb_dependencies_walk_paths
{
    char full[TB_DEPENDENCIES_PATH_CAPACITY];
    char name[TB_DEPENDENCIES_PATH_CAPACITY];
    char child[TB_DEPENDENCIES_PATH_CAPACITY];
    char child_full[TB_DEPENDENCIES_PATH_CAPACITY];
} tb_dependencies_walk_paths;

/* Gathers one entry of a directory: a file, or a directory walked in turn. */
static tb_dependencies_result tb_dependencies_walk_entry(tb_dependencies_walk *walk,
                                                         const char *relative,
                                                         tb_dependencies_walk_paths *paths)
{
    tb_fs_info info = TB_ZERO;
    const bool named =
        relative[0] == '\0'
            ? tb_fmt_buffer(paths->child, sizeof(paths->child), "%s", paths->name) <
                  sizeof(paths->child)
            : tb_dependencies_join(paths->child, sizeof(paths->child), relative, paths->name);

    if (!named || !tb_dependencies_join(paths->child_full, sizeof(paths->child_full), walk->root,
                                        paths->child))
    {
        return TB_DEPENDENCIES_TOO_LARGE;
    }
    if (tb_fs_query(tb_path_from_string(paths->child_full), &info) != TB_FS_OK)
    {
        return TB_DEPENDENCIES_OK;
    }
    if (info.kind == TB_FS_DIRECTORY)
    {
        if (tb_str_equal(paths->name, ".git"))
        {
            return TB_DEPENDENCIES_OK;
        }
        return tb_dependencies_walk_directory(walk, paths->child);
    }
    if (info.kind == TB_FS_REGULAR || info.kind == TB_FS_LINK)
    {
        return tb_dependencies_walk_file(walk, paths->child_full, paths->child);
    }
    return TB_DEPENDENCIES_OK;
}

static tb_dependencies_result tb_dependencies_walk_directory(tb_dependencies_walk *walk,
                                                             const char *relative)
{
    tb_dependencies_walk_paths *const paths =
        (tb_dependencies_walk_paths *)tb_calloc(1, sizeof(*paths));
    tb_directory directory = {0};
    size_t required = 0;
    tb_fs_result opened = TB_FS_OK;
    tb_dependencies_result result = TB_DEPENDENCIES_OK;

    if (!tb_dependencies_join(paths->full, sizeof(paths->full), walk->root, relative))
    {
        result = TB_DEPENDENCIES_TOO_LARGE;
        goto cleanup;
    }
    opened = tb_directory_open(tb_path_from_string(paths->full), &directory);
    if (opened != TB_FS_OK)
    {
        result = tb_dependencies_say(opened == TB_FS_NOT_FOUND ? TB_DEPENDENCIES_NOT_FOUND
                                                               : TB_DEPENDENCIES_OS_ERROR,
                                     walk->message, walk->message_capacity, "could not list %s: %s",
                                     paths->full, tb_fs_result_name(opened));
        goto cleanup;
    }
    while (result == TB_DEPENDENCIES_OK &&
           tb_directory_next(&directory, paths->name, sizeof(paths->name), &required) == TB_FS_OK)
    {
        result = tb_dependencies_walk_entry(walk, relative, paths);
    }
    (void)tb_directory_close(&directory);
cleanup:
    tb_free(paths);
    return result;
}

tb_dependencies_result tb_dependencies_checksum_directory(
    const char *directory, tb_dependency_executable_function *executable, void *context,
    char checksum[TB_DEPENDENCIES_CHECKSUM_CAPACITY], char *message, size_t message_capacity)
{
    tb_dependencies_walk walk = {0};
    tb_dependencies_result result = TB_DEPENDENCIES_OK;

    TB_ASSERT(directory != NULL && checksum != NULL);
    walk.root = directory;
    walk.executable = executable;
    walk.context = context;
    walk.message = message;
    walk.message_capacity = message_capacity;
    result = tb_dependencies_walk_directory(&walk, "");
    if (result == TB_DEPENDENCIES_OK)
    {
        result = tb_dependencies_checksum_files(walk.files, walk.count, checksum);
        if (result != TB_DEPENDENCIES_OK)
        {
            (void)tb_dependencies_say(result, message, message_capacity,
                                      "%s holds a file whose name a listing cannot hold",
                                      directory);
        }
    }
    tb_dependencies_walk_release(&walk);
    return result;
}
