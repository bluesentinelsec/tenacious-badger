/* A file is read with no application runner: the file system and paths
 * are all this program names. It reads the note the build put beside it,
 * which it finds from where it is itself, as a shipped program finds its
 * data. */
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/path.h"
#include "badger/str.h"

#include <stdlib.h>

#define PATH_CAPACITY 4096
/* The most bytes of a note this program will read. */
#define NOTE_MAXIMUM 4096
#define NOTE_NAME "isolation_file.data/note.txt"
#define NOTE_TEXT "A file read with no application runner.\n"

int main(void)
{
    char directory[PATH_CAPACITY] = {0};
    char path[PATH_CAPACITY] = {0};
    size_t required = 0;
    tb_fs_buffer note = {0};
    tb_fs_result result = TB_FS_OK;
    int status = EXIT_FAILURE;

    result = tb_fs_get_location(TB_FS_EXECUTABLE, directory, sizeof(directory), &required);
    if (result != TB_FS_OK)
    {
        (void)tb_fmt_print_error("isolation_file: where the program is: %s\n",
                                 tb_fs_result_name(result));
        goto cleanup;
    }
    if (tb_path_join(tb_fs_native_style(), (tb_path_view){directory, tb_str_length(directory)},
                     (tb_path_view){NOTE_NAME, tb_str_length(NOTE_NAME)}, path, sizeof(path),
                     &required) != TB_PATH_OK)
    {
        (void)tb_fmt_print_error("isolation_file: the note's path is too long\n");
        goto cleanup;
    }
    result = tb_fs_read_file((tb_path_view){path, tb_str_length(path)}, NULL, NOTE_MAXIMUM, &note);
    if (result != TB_FS_OK)
    {
        (void)tb_fmt_print_error("isolation_file: %s: %s\n", path, tb_fs_result_name(result));
        goto cleanup;
    }
    if (note.length != tb_str_length(NOTE_TEXT) ||
        !tb_str_equal((const char *)note.data, NOTE_TEXT))
    {
        (void)tb_fmt_print_error("isolation_file: %s does not hold what was written to it\n", path);
        goto cleanup;
    }
    (void)tb_fmt_print("isolation_file: read %zu bytes\n", note.length);
    status = EXIT_SUCCESS;

cleanup:
    tb_fs_buffer_free(&note);
    return status;
}
