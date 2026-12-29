/* A program that carries its files inside it, and reads them as it would read
 * files on disk: through a VFS, by their names. */
#include "badger/fmt.h"
#include "badger/stream.h"
#include "badger/vfs.h"

#include <stdlib.h>

/* What CMakeLists.txt packs: badger_target_files() defines it. */
extern const tb_vfs_archive carried_files_archive;

int main(void)
{
    static const char name[] = "texts/greeting.txt";
    tb_vfs *const vfs = tb_vfs_create(NULL);
    tb_stream file = {0};
    char text[128] = {0};
    size_t length = 0;
    int status = EXIT_FAILURE;

    tb_vfs_result result = tb_vfs_mount_archive_memory(vfs, "", 0, carried_files_archive.bytes,
                                                       carried_files_archive.size, NULL, 0);
    if (result == TB_VFS_OK)
    {
        result = tb_vfs_open(vfs, name, sizeof(name) - 1, NULL, &file);
    }
    if (result != TB_VFS_OK)
    {
        (void)tb_fmt_print_error("%s: %s\n", name, tb_vfs_result_name(result));
        goto cleanup;
    }
    if (tb_stream_read(&file, text, sizeof(text) - 1, &length) == TB_STREAM_OK)
    {
        (void)tb_fmt_print("%s: %s", name, text);
        status = EXIT_SUCCESS;
    }
    (void)tb_stream_close(&file);

cleanup:
    tb_vfs_destroy(vfs);
    return status;
}
