/* Paths, files and lists of strings for a build (build_internal.h): joined
 * natively, listed in a stable order, removed whole, and hashed. */
#include "build_internal.h"

#include "badger/assert.h"
#include "badger/file.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/path.h"
#include "badger/sha256.h"
#include "badger/sort.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Bytes of a file a build reads whole, at most: a data file or a license. */
#define TB_BUILD_MOST_FILE ((size_t)1 << 30)
/* Bytes of a name in a directory, at most. */
#define TB_BUILD_MOST_NAME 1024

static tb_path_view tb_build_view(const char *path)
{
    return TB_LITERAL(tb_path_view){path, tb_str_length(path)};
}

/* ---------------------------------------------------------------------------
 * Lists of strings.
 * ------------------------------------------------------------------------- */

void tb_build_strings_push_owned(tb_build_strings *strings, char *text)
{
    if (strings->count == strings->capacity)
    {
        size_t capacity = strings->capacity == 0 ? 8 : strings->capacity * 2;
        strings->items = (char **)tb_realloc(strings->items, capacity * sizeof(char *));
        strings->capacity = capacity;
    }
    strings->items[strings->count] = text;
    strings->count += 1;
}

void tb_build_strings_push(tb_build_strings *strings, const char *text)
{
    tb_build_strings_push_owned(strings, tb_str_dup(NULL, text));
}

static int tb_build_strings_compare(const void *left, const void *right, void *context)
{
    (void)context;
    const char *const *first = (const char *const *)left;
    const char *const *second = (const char *const *)right;
    return tb_str_compare(*first, *second);
}

void tb_build_strings_sort(tb_build_strings *strings)
{
    if (strings->count > 1)
    {
        tb_sort(strings->items, strings->count, sizeof(char *), tb_build_strings_compare, NULL);
    }
}

void tb_build_strings_release(tb_build_strings *strings)
{
    for (size_t index = 0; index < strings->count; index++)
    {
        tb_str_free(NULL, strings->items[index]);
    }
    tb_free(strings->items);
    *strings = TB_LITERAL(tb_build_strings){0};
}

/* ---------------------------------------------------------------------------
 * Paths.
 * ------------------------------------------------------------------------- */

char *tb_build_join(const char *first, const char *second)
{
    tb_path_result result = TB_PATH_OK;
    char *joined = tb_path_join_new(NULL, tb_fs_native_style(), tb_build_view(first),
                                    tb_build_view(second), &result);
    TB_ASSERT(joined != NULL);
    return joined;
}

char *tb_build_location(tb_fs_location location)
{
    size_t required = 0;
    (void)tb_fs_get_location(location, NULL, 0, &required);
    if (required == 0)
    {
        return NULL;
    }
    char *path = (char *)tb_malloc(required + 1);
    if (tb_fs_get_location(location, path, required + 1, &required) != TB_FS_OK)
    {
        tb_free(path);
        return NULL;
    }
    return path;
}

char *tb_build_executable_directory(void)
{
    return tb_build_location(TB_FS_EXECUTABLE);
}

/* A character of a path as Windows compares it, of those a name in ASCII has. */
static char tb_build_path_character(char character)
{
    if (character == '\\')
    {
        return '/';
    }
    return character >= 'A' && character <= 'Z' ? (char)(character - 'A' + 'a') : character;
}

bool tb_build_is_within(const char *directory, const char *parent)
{
    size_t length = tb_str_length(parent);
    while (length > 0 && tb_build_path_character(parent[length - 1]) == '/')
    {
        length--;
    }
    if (length == 0 || tb_str_length(directory) < length)
    {
        return false;
    }
    for (size_t index = 0; index < length; index++)
    {
        if (tb_build_path_character(directory[index]) != tb_build_path_character(parent[index]))
        {
            return false;
        }
    }
    return directory[length] == '\0' || tb_build_path_character(directory[length]) == '/';
}

bool tb_build_is_file(const char *path)
{
    tb_fs_info info = TB_ZERO;
    return tb_fs_query(tb_build_view(path), &info) == TB_FS_OK && info.kind == TB_FS_REGULAR;
}

bool tb_build_is_directory(const char *path)
{
    tb_fs_info info = TB_ZERO;
    return tb_fs_query(tb_build_view(path), &info) == TB_FS_OK && info.kind == TB_FS_DIRECTORY;
}

bool tb_build_make_directories(const char *path)
{
    return tb_fs_make_directories(tb_build_view(path)) == TB_FS_OK;
}

/* The names in a directory, sorted; false when it cannot be read. */
static bool tb_build_names(const char *path, tb_build_strings *names)
{
    tb_directory directory = {0};
    if (tb_directory_open(tb_build_view(path), &directory) != TB_FS_OK)
    {
        return false;
    }
    char name[TB_BUILD_MOST_NAME] = {0};
    bool read = true;
    for (;;)
    {
        size_t required = 0;
        tb_fs_result next = tb_directory_next(&directory, name, sizeof(name), &required);
        if (next == TB_FS_END)
        {
            break;
        }
        if (next == TB_FS_INVALID)
        {
            continue;
        }
        if (next != TB_FS_OK)
        {
            read = false;
            break;
        }
        tb_build_strings_push(names, name);
    }
    (void)tb_directory_close(&directory);
    tb_build_strings_sort(names);
    return read;
}

bool tb_build_remove_tree(const char *path)
{
    tb_fs_info info = TB_ZERO;
    tb_fs_result queried = tb_fs_query(tb_build_view(path), &info);
    if (queried == TB_FS_NOT_FOUND)
    {
        return true;
    }
    if (queried != TB_FS_OK)
    {
        return false;
    }
    if (info.kind == TB_FS_DIRECTORY)
    {
        tb_build_strings names = {0};
        bool listed = tb_build_names(path, &names);
        for (size_t index = 0; listed && index < names.count; index++)
        {
            char *child = tb_build_join(path, names.items[index]);
            listed = tb_build_remove_tree(child);
            tb_str_free(NULL, child);
        }
        tb_build_strings_release(&names);
        if (!listed)
        {
            return false;
        }
    }
    return tb_fs_remove(tb_build_view(path)) == TB_FS_OK;
}

/* Lists the files under `path`, named from `prefix`. */
static bool tb_build_list_into(const char *path, const char *prefix, tb_build_skip_function *skip,
                               tb_build_strings *files, size_t *links)
{
    tb_build_strings names = {0};
    bool listed = tb_build_names(path, &names);
    for (size_t index = 0; listed && index < names.count; index++)
    {
        const char *name = names.items[index];
        char *child = tb_build_join(path, name);
        char *relative =
            prefix[0] == '\0' ? tb_str_dup(NULL, name) : tb_fmt_string(NULL, "%s/%s", prefix, name);
        tb_fs_info info = TB_ZERO;
        if (tb_fs_query(tb_build_view(child), &info) != TB_FS_OK)
        {
            listed = false;
        }
        else if (info.kind == TB_FS_DIRECTORY)
        {
            if (skip == NULL || !skip(name, true))
            {
                listed = tb_build_list_into(child, relative, skip, files, links);
            }
        }
        else if (info.kind == TB_FS_REGULAR)
        {
            if (skip == NULL || !skip(name, false))
            {
                tb_build_strings_push(files, relative);
            }
        }
        else
        {
            *links += 1;
        }
        tb_str_free(NULL, relative);
        tb_str_free(NULL, child);
    }
    tb_build_strings_release(&names);
    return listed;
}

bool tb_build_list_files(const char *directory, tb_build_skip_function *skip,
                         tb_build_strings *files, size_t *links)
{
    *links = 0;
    bool listed = tb_build_list_into(directory, "", skip, files, links);
    tb_build_strings_sort(files);
    return listed;
}

uint8_t *tb_build_read_file(const char *path, size_t *size)
{
    tb_fs_buffer buffer = {0};
    if (tb_fs_read_file(tb_build_view(path), NULL, TB_BUILD_MOST_FILE, &buffer) != TB_FS_OK)
    {
        *size = 0;
        return NULL;
    }
    uint8_t *bytes = (uint8_t *)tb_malloc(buffer.length == 0 ? 1 : buffer.length);
    memcpy(bytes, buffer.data, buffer.length);
    *size = buffer.length;
    tb_fs_buffer_free(&buffer);
    return bytes;
}

bool tb_build_write_file(const char *path, const void *bytes, size_t size)
{
    return tb_fs_replace_file(tb_build_view(path), bytes, size) == TB_FS_OK;
}

const char *tb_build_leaf(const char *path)
{
    const char *leaf = path;
    for (const char *at = path; *at != '\0'; at++)
    {
        if (*at == '/' || *at == '\\')
        {
            leaf = at + 1;
        }
    }
    return leaf;
}

void tb_build_sha256_hex(const void *bytes, size_t size, char hex[65])
{
    static const char digits[] = "0123456789abcdef";
    uint8_t digest[TB_SHA256_SIZE] = {0};
    tb_sha256(bytes, size, digest);
    for (size_t index = 0; index < TB_SHA256_SIZE; index++)
    {
        hex[index * 2] = digits[digest[index] >> 4];
        hex[index * 2 + 1] = digits[digest[index] & 0xf];
    }
    hex[TB_SHA256_SIZE * 2] = '\0';
}
