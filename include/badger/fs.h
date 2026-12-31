/** @file fs.h
 * @brief Allocator-aware whole-file helpers over the native file interface.
 *
 * No filesystem snapshot or containment is implied. Handles and temporary
 * objects are owned only during a call. Runtime errors are returned, including
 * allocation failure.
 *
 * @par Threading
 * Thread-safe, when each call has an output of its own and the allocator it
 * is given is thread-safe. Two calls that write the same path at the same
 * time each succeed or fail as a whole, in an order the file system chooses.
 */
#ifndef TB_FS_H
#define TB_FS_H
#include "badger/allocator.h"
#include "badger/file.h"

/** @brief Owned binary data with a convenience NUL after its last byte.
 * Initialize to zero, do not copy ownership, and release with tb_fs_buffer_free.
 */
typedef struct tb_fs_buffer
{
    unsigned char *data;    /**< Owned bytes; NULL only when uninitialized or freed. */
    size_t length;          /**< Payload bytes, excluding the convenience NUL. */
    size_t capacity;        /**< Private allocation size, including NUL; do not modify. */
    tb_allocator allocator; /**< Private allocator copy; its context must outlive data. */
} tb_fs_buffer;
/** @brief Read until EOF, bounded by a caller's resource limit.
 *
 * A primitive: it tries once and reports what happened. On Windows a read
 * begun while tb_fs_replace_file() renames a new file over the name may find
 * no file (#TB_FS_NOT_FOUND) or be refused (#TB_FS_ACCESS), and succeeds
 * when tried again; this function does not try again. Its counterpart in the
 * productivity layer, tb_fs_read_changed_file(), does, and is what a program
 * that reads a file because it changed calls.
 * @param path Borrowed UTF-8 filename.
 * @param allocator Result allocator, or NULL for the engine heap.
 * @param maximum Maximum payload bytes; zero accepts only an empty file.
 * @param[out] output Required zero-initialized buffer; unchanged on error.
 * @return Status. TOO_LARGE means the limit or representation was exceeded.
 * A concurrently modified file is not a snapshot. Empty files still own a
 * one-byte NUL buffer. Allocation failures return NO_MEMORY after closing.
 */
TB_API tb_fs_result tb_fs_read_file(tb_path_view path, const tb_allocator *allocator,
                                    size_t maximum, tb_fs_buffer *output);

/** @brief How long tb_fs_read_changed_file() keeps trying a file that cannot
 * be read, unless its options say otherwise, and tb_fs_replace_file() one
 * that cannot be replaced: a tenth of a second. */
#define TB_FS_RETRY_TOTAL_DEFAULT UINT64_C(100000000)

/** @brief How long tb_fs_read_changed_file() waits between two tries, unless
 * its options say otherwise: a hundredth of a second. */
#define TB_FS_RETRY_INTERVAL_DEFAULT UINT64_C(10000000)

/** @brief How tb_fs_read_changed_file() tries again. Zero-initialized, it
 * asks for the defaults. */
typedef struct tb_fs_retry_options
{
    /** How long after the first try, in nanoseconds, another may still
     * begin, or 0 for #TB_FS_RETRY_TOTAL_DEFAULT. Any other value is taken
     * as it is. */
    uint64_t total_nanoseconds;
    /** How long to wait between two tries, in nanoseconds, or 0 for
     * #TB_FS_RETRY_INTERVAL_DEFAULT. */
    uint64_t interval_nanoseconds;
} tb_fs_retry_options;

/**
 * @brief Read a file that has just changed, trying again for a moment while
 * it is out of reach.
 *
 * A program that reads a file because a watcher said it changed may read it
 * while it is still being replaced. On Windows a replacement by rename is
 * not atomic to a thread that looks the name up at that instant: the read
 * finds no file, or is refused, for a few microseconds. This function reads
 * as tb_fs_read_file() does, and when that finds no file (#TB_FS_NOT_FOUND)
 * or is refused (#TB_FS_ACCESS), waits and tries again, until it succeeds,
 * fails for another reason, or its time is up; then it reports what the last
 * try came to. A file that is really gone, or really locked, is reported
 * after that time, on every platform.
 *
 * Of the productivity layer: it is built from tb_fs_read_file(), its
 * primitive, and tb_platform_sleep(). Its opinions are the fields of
 * tb_fs_retry_options; a program that wants another policy calls the
 * primitive.
 *
 * @param path Borrowed UTF-8 filename, for the call.
 * @param allocator Result allocator, or NULL for the engine heap.
 * @param maximum Maximum payload bytes, as for tb_fs_read_file().
 * @param options How to try again, or NULL for the defaults. Borrowed for
 * the call.
 * @param[out] output Required zero-initialized buffer, the caller's to
 * release with tb_fs_buffer_free() on #TB_FS_OK; unchanged on error.
 * @return As tb_fs_read_file(): #TB_FS_OK, or the result of the last try,
 * #TB_FS_NOT_FOUND or #TB_FS_ACCESS when the file stayed out of reach for
 * the whole time.
 * @par Threading Thread-safe, as tb_fs_read_file(). It blocks the calling
 * thread for at most `total_nanoseconds` and one interval, beyond the time
 * the reads take.
 */
TB_API tb_fs_result tb_fs_read_changed_file(tb_path_view path, const tb_allocator *allocator,
                                            size_t maximum, const tb_fs_retry_options *options,
                                            tb_fs_buffer *output);
/** @brief Release and zero an owned buffer; already-zero buffers are accepted.
 * @param buffer Required, exclusively owned buffer from tb_fs_read_file. */
TB_API void tb_fs_buffer_free(tb_fs_buffer *buffer);
/** @brief Create/truncate and write a complete binary file, then flush and close.
 * @param path Borrowed filename. @param bytes Input, NULL only at length zero.
 * @param length Payload bytes. @return Status; failure may leave a partial file.
 * Parents must exist. Use tb_fs_replace_file when the previous file must survive. */
TB_API tb_fs_result tb_fs_write_file(tb_path_view path, const void *bytes, size_t length);
/** @brief Write a file as tb_fs_write_file() does, but leave the bytes in the
 * system's cache, for the system to put on the disk later.
 *
 * A program that reads the file after this returns, this one or another,
 * reads the bytes written. A loss of power before the system writes them may
 * lose them. That suits a cache, a log, or a tool writing many files that it
 * can write again; a save game or a setting the player chose wants
 * tb_fs_write_file() or tb_fs_replace_file(). Writing 4 KiB takes about a
 * tenth of the time.
 * @param path Borrowed filename. @param bytes Input, NULL only at length zero.
 * @param length Payload bytes. @return As tb_fs_write_file(). */
TB_API tb_fs_result tb_fs_write_file_cached(tb_path_view path, const void *bytes, size_t length);
/** @brief Replace a file after a complete write, flush, and close in its directory.
 * @param path Borrowed filename; must have a non-dot final component.
 * @param bytes Input, NULL only at length zero. @param length Payload bytes.
 * @return Status. Until rename succeeds the old name remains unchanged.
 * New files use native creation permissions, not old permissions/metadata.
 * Readers see the old or new file, whole, and never part of either or a mix.
 * On Windows the system's rename is not atomic to a thread that looks the
 * name up at that instant: a read begun then may find no file
 * (#TB_FS_NOT_FOUND) or be refused (#TB_FS_ACCESS), and succeeds when tried
 * again, as tb_fs_read_changed_file() does. The system also refuses the rename
 * while the old file is being read at that instant, so a refusal is tried
 * again for #TB_FS_RETRY_TOTAL_DEFAULT before #TB_FS_ACCESS is returned:
 * a file that may not be replaced at all is reported that much later, on every
 * platform, and one that is read without a pause may still be refused. tb_fs_rename(), the
 * primitive, tries once. No power-loss durability for the directory entry is promised. On failure
 * cleanup is attempted; permission changes may prevent removal of a temporary file named tb-*. No
 * directory is created.
 */
TB_API tb_fs_result tb_fs_replace_file(tb_path_view path, const void *bytes, size_t length);
/** @brief Replace a file as tb_fs_replace_file() does, but leave the new
 * bytes in the system's cache, for the system to put on the disk later.
 *
 * If the program ends, however it ends, readers see the old file or the new
 * one, whole. If the power is lost before the system writes the bytes, the
 * new file may be found empty or partly written: use tb_fs_replace_file()
 * for anything that must survive that.
 * @param path Borrowed filename; must have a non-dot final component.
 * @param bytes Input, NULL only at length zero. @param length Payload bytes.
 * @return As tb_fs_replace_file(). */
TB_API tb_fs_result tb_fs_replace_file_cached(tb_path_view path, const void *bytes, size_t length);
/** @brief Create missing directories, accepting directories already present.
 * @param path Borrowed UTF-8 directory. Native host syntax is used.
 * Ordinary dot components are normalized lexically before creation.
 * @return OK; INVALID for an empty, malformed or verbatim path; NOT_DIRECTORY where a component
 * is a file; otherwise as tb_fs_make_directory() and tb_fs_query() fail. Partial directory
 * creation remains on failure. Existing directory symlinks/reparse points are followed as native
 * directory aliases. This is a convenience operation, not a race-free security boundary. */
TB_API tb_fs_result tb_fs_make_directories(tb_path_view path);
/** @brief Name a result, for a log or a message: "not found", "access denied".
 * @param result Any value; one that is no result is named "unknown result".
 * @return A string with static storage duration; never NULL.
 * @par Threading Thread-safe. */
TB_API const char *tb_fs_result_name(tb_fs_result result);
#endif
