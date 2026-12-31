/* The file a file handler writes, and its rotation: the file is closed, the
 * files kept beside it move up a number, and a new one is opened. Nothing
 * here is synchronized; the logger calls it under its lock. */
#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/fs.h"
#include "badger/memory.h"
#include "badger/platform.h"
#include "badger/size.h"
#include "badger/str.h"
#include "log_internal.h"

/* How long after a rotation by size failed the next is tried: as often as a
 * handler's failure is said. Until then records go to the same file. */
#define TB_LOG_ROTATION_RETRY_NANOSECONDS UINT64_C(10000000000)
/* Room for a dot and the number of a kept file after a path. */
#define TB_LOG_KEPT_SUFFIX_CAPACITY 8

static tb_path_view tb_log_path_view(const char *path)
{
    return TB_LITERAL(tb_path_view){path, tb_str_length(path)};
}

/* Opens the state's path, emptied or to be written after what it holds. */
static bool tb_log_file_reopen(tb_log_file *state, bool truncate)
{
    tb_file file = {0};
    uint64_t end = {0};
    unsigned flags = TB_FILE_WRITE | TB_FILE_CREATE;
    TB_ASSERT(!state->is_open);
    if (truncate)
    {
        flags |= TB_FILE_TRUNCATE;
    }
    if (tb_file_open(tb_log_path_view(state->path), flags, &file) != TB_FS_OK)
    {
        return false;
    }
    if (!truncate && tb_file_seek(&file, 0, TB_FILE_END, &end) != TB_FS_OK)
    {
        (void)tb_file_close(&file);
        return false;
    }
    state->file = file;
    state->is_open = true;
    state->size = end;
    return true;
}

static void tb_log_file_shut(tb_log_file *state)
{
    if (!state->is_open)
    {
        return;
    }
    (void)tb_file_flush(&state->file);
    (void)tb_file_close(&state->file);
    state->file = TB_LITERAL(tb_file){0};
    state->is_open = false;
    state->size = 0;
}

tb_log_result tb_log_file_open(tb_log_file *state, const char *path,
                               const tb_log_file_options *options)
{
    const tb_log_file_options defaults = {0};
    const tb_log_file_options *const chosen = options != NULL ? options : &defaults;
    TB_ASSERT(state != NULL && path != NULL);
    *state = TB_LITERAL(tb_log_file) TB_ZERO;
    if (chosen->kept_files > TB_LOG_KEPT_FILES_MOST)
    {
        return TB_LOG_TOO_LARGE;
    }
    state->path = tb_str_dup(NULL, path);
    state->maximum_size = chosen->maximum_size;
    state->kept_files = chosen->kept_files;
    if (!tb_log_file_reopen(state, chosen->truncate))
    {
        tb_str_free(NULL, state->path);
        *state = TB_LITERAL(tb_log_file) TB_ZERO;
        return TB_LOG_OS_ERROR;
    }
    return TB_LOG_OK;
}

/* The name of the kept file of a number, or the file's own for 0. */
static void tb_log_kept_name(const tb_log_file *state, size_t number, char *name, size_t capacity)
{
    if (number == 0)
    {
        (void)tb_fmt_buffer(name, capacity, "%s", state->path);
        return;
    }
    (void)tb_fmt_buffer(name, capacity, "%s.%zu", state->path, number);
}

/* Moves each kept file up a number, the oldest replaced, and the file itself
 * to the first. A file that is not there is passed over: an earlier rotation
 * that failed half way leaves such a gap, and it closes by itself. */
static bool tb_log_file_shift(const tb_log_file *state)
{
    size_t capacity = {0};
    char *source = NULL;
    char *destination = NULL;
    bool shifted = true;
    if (!tb_size_add(tb_str_length(state->path), TB_LOG_KEPT_SUFFIX_CAPACITY, &capacity))
    {
        return false;
    }
    source = (char *)tb_malloc(capacity);
    destination = (char *)tb_malloc(capacity);
    for (size_t number = state->kept_files; number >= 1; number--)
    {
        tb_fs_result result = TB_FS_OK;
        tb_log_kept_name(state, number - 1, source, capacity);
        tb_log_kept_name(state, number, destination, capacity);
        result = tb_fs_rename(tb_log_path_view(source), tb_log_path_view(destination));
        if (result != TB_FS_OK && result != TB_FS_NOT_FOUND)
        {
            shifted = false;
            break;
        }
    }
    tb_free(source);
    tb_free(destination);
    return shifted;
}

bool tb_log_file_rotate(tb_log_file *state)
{
    bool rotated = false;
    TB_ASSERT(state != NULL && state->path != NULL);
    tb_log_file_shut(state);
    rotated = tb_log_file_shift(state) && tb_log_file_reopen(state, true);
    if (!rotated)
    {
        /* Nothing is lost: the same file, after what it holds. */
        (void)tb_log_file_reopen(state, false);
    }
    state->rotation_failed = !rotated;
    state->rotation_failed_at = tb_platform_clock_nanoseconds();
    return rotated;
}

/* Whether a record of a length must rotate the file before it is written. */
static bool tb_log_file_is_full_for(const tb_log_file *state, size_t length)
{
    if (state->maximum_size == 0 || state->size == 0)
    {
        return false;
    }
    if (state->size < state->maximum_size && length <= state->maximum_size - state->size)
    {
        return false;
    }
    /* After a rotation failed, not at every record: the file is closed and
     * opened for each try. */
    return !state->rotation_failed || tb_platform_clock_nanoseconds() - state->rotation_failed_at >=
                                          TB_LOG_ROTATION_RETRY_NANOSECONDS;
}

bool tb_log_file_write(tb_log_file *state, const char *bytes, size_t length, bool *rotation_failed)
{
    size_t offset = {0};
    TB_ASSERT(state != NULL && rotation_failed != NULL);
    *rotation_failed = false;
    if (tb_log_file_is_full_for(state, length) && !tb_log_file_rotate(state))
    {
        *rotation_failed = true;
    }
    if (!state->is_open && !tb_log_file_reopen(state, false))
    {
        return false;
    }
    while (offset < length)
    {
        size_t written = {0};
        const tb_fs_result result =
            tb_file_write(&state->file, bytes + offset, length - offset, &written);
        state->size += written;
        if (result != TB_FS_OK || written == 0)
        {
            return false;
        }
        offset += written;
    }
    return tb_file_flush(&state->file) == TB_FS_OK;
}

bool tb_log_file_flush(tb_log_file *state)
{
    TB_ASSERT(state != NULL);
    return !state->is_open || tb_file_flush(&state->file) == TB_FS_OK;
}

bool tb_log_file_close(tb_log_file *state)
{
    bool closed = true;
    TB_ASSERT(state != NULL);
    if (state->is_open)
    {
        closed = tb_file_close(&state->file) == TB_FS_OK;
    }
    tb_str_free(NULL, state->path);
    *state = TB_LITERAL(tb_log_file) TB_ZERO;
    return closed;
}
