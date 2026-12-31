/* The lock of an open file (badger/file.h), by flock(), which goes with the handle and not
 * with the process as POSIX's own fcntl() locks do. It is of BSD, so this file asks for no
 * POSIX version, which would hide it on macOS. */
#include "badger/assert.h"
#include "badger/file.h"
#include "fs.h"

#include <errno.h>
#include <limits.h>
#include <sys/file.h>

tb_fs_result tb_file_try_lock(tb_file *file)
{
    int result = 0;

    TB_ASSERT(file != NULL && file->value > 0 && file->value - 1 <= INT_MAX);
    do
    {
        result = flock((int)(file->value - 1), LOCK_EX | LOCK_NB);
    } while (result != 0 && errno == EINTR);
    if (result == 0)
    {
        return TB_FS_OK;
    }
    return errno == EWOULDBLOCK ? TB_FS_ACCESS : tb_native_fs_errno(errno);
}
