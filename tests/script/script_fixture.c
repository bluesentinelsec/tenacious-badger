/* A VFS over the embedded files of tests/data/script (script_fixture.h). */
#include "script_fixture.h"

#include "badger/test.h"
#include "test_data.h"

#include "badger/memory.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

extern const tb_test_file tb_script_test_files[];
extern const size_t tb_script_test_files_count;

/* Bytes of a VFS name, and of a file's name, at most. */
#define SCRIPT_FIXTURE_MOST_NAME 256

typedef struct script_mount
{
    const char *directory;
    const char *prefix;
} script_mount;

const char *script_fixture_text(const char *name, size_t *length)
{
    for (size_t index = 0; index < tb_script_test_files_count; index++)
    {
        if (tb_str_equal(tb_script_test_files[index].name, name))
        {
            *length = tb_script_test_files[index].length;
            return (const char *)tb_script_test_files[index].bytes;
        }
    }
    return NULL;
}

/* The embedded file of a VFS name under the mount's prefix; NULL for none. */
static const char *script_mount_find(const script_mount *mount, const char *name, size_t length,
                                     size_t *text_length)
{
    const size_t prefix = tb_str_length(mount->prefix);
    if (length <= prefix + 1 || memcmp(name, mount->prefix, prefix) != 0 || name[prefix] != '/')
    {
        return NULL;
    }
    char file[SCRIPT_FIXTURE_MOST_NAME] = {0};
    const size_t rest = length - prefix - 1;
    const size_t directory = tb_str_length(mount->directory);
    if (directory + 1 + rest >= sizeof(file))
    {
        return NULL;
    }
    memcpy(file, mount->directory, directory);
    file[directory] = '/';
    memcpy(file + directory + 1, name + prefix + 1, rest);
    return script_fixture_text(file, text_length);
}

static tb_vfs_result script_mount_open(void *state, const char *name, size_t length,
                                       const tb_allocator *allocator, tb_stream *stream)
{
    size_t text_length = 0;
    const char *text = script_mount_find((const script_mount *)state, name, length, &text_length);
    if (text == NULL)
    {
        return TB_VFS_NOT_FOUND;
    }
    tb_stream_open_memory(text, text_length, allocator, stream);
    return TB_VFS_OK;
}

static tb_vfs_result script_mount_query(void *state, const char *name, size_t length,
                                        tb_vfs_info *info)
{
    size_t text_length = 0;
    if (script_mount_find((const script_mount *)state, name, length, &text_length) == NULL)
    {
        return TB_VFS_NOT_FOUND;
    }
    *info = TB_LITERAL(tb_vfs_info){.kind = TB_VFS_FILE, .size = text_length};
    return TB_VFS_OK;
}

static tb_vfs_result script_mount_list(void *state, const char *directory, size_t length,
                                       tb_vfs_list_function *function, void *context)
{
    (void)state;
    (void)directory;
    (void)length;
    (void)function;
    (void)context;
    return TB_VFS_NOT_FOUND;
}

static void script_mount_release(void *state)
{
    tb_free(state);
}

static const tb_vfs_source_functions script_mount_functions = {
    script_mount_open, script_mount_query, script_mount_list, script_mount_release};

void script_fixture_mount(tb_vfs *vfs, const char *directory, const char *prefix)
{
    script_mount *mount = TB_NEW(script_mount);
    mount->directory = directory;
    mount->prefix = prefix;
    TB_TEST_REQUIRE_UINT(
        tb_vfs_mount(vfs, "", 0, TB_LITERAL(tb_vfs_source){&script_mount_functions, mount}, 0), ==,
        TB_VFS_OK);
}
