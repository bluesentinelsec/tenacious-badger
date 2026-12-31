/** @file file.h
 * @brief Native synchronous binary files and directories.
 *
 * Paths are bounded UTF-8 without embedded NUL; NULL is valid only at length
 * zero, which is an invalid filename. Native path rules apply. No process
 * working directory is changed. Relative paths require callers to keep it
 * stable. Handles are move-only values: copying does not duplicate ownership.
 * Zero means closed. Native resource exhaustion is returned as
 * TB_FS_NO_MEMORY.
 *
 * @par Threading
 * A function that takes paths and no handle is thread-safe. A handle is
 * externally synchronized: the caller serializes every call that names the
 * same file or directory handle, its cursor included, and closing a handle
 * must not race any other use of it. Different handles are independent.
 * tb_file_read_at() and tb_file_write_at() are the exception: they use no
 * cursor, and run together on one handle.
 */
#ifndef TB_FILE_H
#define TB_FILE_H
#include "badger/api.h"
#include "badger/path.h"
#include <stdint.h>

/** @brief Portable filesystem failure categories. */
typedef enum tb_fs_result
{
    TB_FS_OK,               /**< Success. */
    TB_FS_NOT_FOUND,        /**< A name or parent does not exist. */
    TB_FS_EXISTS,           /**< Exclusive creation found an existing name. */
    TB_FS_ACCESS,           /**< Permission denied, read-only filesystem, or sharing violation. */
    TB_FS_NOT_DIRECTORY,    /**< A required directory is a different kind. */
    TB_FS_IS_DIRECTORY,     /**< A regular file was required. */
    TB_FS_NOT_EMPTY,        /**< Directory removal found children. */
    TB_FS_INVALID,          /**< Malformed UTF-8, path, flags, or offset. */
    TB_FS_NO_SPACE,         /**< Disk full or quota exhausted. */
    TB_FS_BUFFER_TOO_SMALL, /**< The caller's buffer cannot hold the result. */
    TB_FS_NO_MEMORY,        /**< Native resource allocation failed. */
    TB_FS_TOO_LARGE,        /**< Path, size, or offset exceeds a native limit. */
    TB_FS_OS_ERROR,         /**< A native failure that no other result names. */
    TB_FS_END               /**< Enumeration exhausted; not a read error. */
} tb_fs_result;
/** @brief Owned native file token. Initialize to zero; do not inspect value. */
typedef struct tb_file
{
    uintptr_t value; /**< Private token; zero is closed. */
} tb_file;
/** @brief Owned directory iterator. Initialize to zero; do not copy while open. */
typedef struct tb_directory
{
    void *state; /**< Private iterator state. */
} tb_directory;
/** @brief File opening flags. Read/write may be combined; create requires write. */
typedef enum tb_file_flags
{
    TB_FILE_READ = 1,      /**< Read access. */
    TB_FILE_WRITE = 2,     /**< Write access. */
    TB_FILE_CREATE = 4,    /**< Create if missing. */
    TB_FILE_EXCLUSIVE = 8, /**< With CREATE, fail if name exists. */
    TB_FILE_TRUNCATE = 16  /**< With WRITE, truncate after opening. */
} tb_file_flags;
/** @brief Seek origin; negative resulting positions are errors. */
typedef enum tb_file_origin
{
    TB_FILE_START,   /**< Beginning. */
    TB_FILE_CURRENT, /**< Cursor. */
    TB_FILE_END      /**< Current end. */
} tb_file_origin;
/** @brief Filesystem object kind; queries do not follow symlinks/reparse points. */
typedef enum tb_fs_kind
{
    TB_FS_REGULAR,   /**< Regular file. */
    TB_FS_DIRECTORY, /**< Directory. */
    TB_FS_LINK,      /**< Link or reparse point. */
    TB_FS_OTHER      /**< Another native kind. */
} tb_fs_kind;
/** @brief Metadata snapshot; later operations may observe changes. */
typedef struct tb_fs_info
{
    tb_fs_kind kind;               /**< Object kind. */
    uint64_t size;                 /**< Bytes for regular files, unspecified for other kinds. */
    int64_t modified_seconds;      /**< UTC seconds since Unix epoch. */
    uint32_t modified_nanoseconds; /**< Fractional seconds, in [0, 1000000000). */
} tb_fs_info;
/** @brief A per-user base directory or the directory containing this executable. */
typedef enum tb_fs_location
{
    TB_FS_EXECUTABLE,  /**< Executable directory. */
    TB_FS_USER_DATA,   /**< Persistent application data base. */
    TB_FS_USER_CONFIG, /**< Configuration base. */
    TB_FS_USER_CACHE,  /**< Disposable cache base. */
    TB_FS_TEMP         /**< Temporary directory base. */
} tb_fs_location;

/** @brief Open a regular file; output must be zero and stays zero on failure.
 * @param path Borrowed UTF-8 filename.
 * @param flags Bitwise TB_FILE_* combination; no implicit locking or append.
 * @param[out] file Required owned output. Close with tb_file_close.
 * @return OK; INVALID for flags that make no sense together (none of READ and WRITE, CREATE or
 * TRUNCATE without WRITE, EXCLUSIVE without CREATE), a malformed path, or a name that is neither a
 * regular file nor a directory; IS_DIRECTORY for a directory; NOT_FOUND, EXISTS, ACCESS and the
 * other native failures, as the result that names each. Windows shares read, write and delete;
 * POSIX uses no advisory locks. Handles are non-inheritable. Newly created POSIX files use 0600.
 * Existing links are followed by open; use trusted paths for sensitive I/O.
 */
TB_API tb_fs_result tb_file_open(tb_path_view path, unsigned flags, tb_file *file);
/** @brief Read up to capacity bytes; EOF succeeds with zero bytes.
 * @param file Required open readable handle; cursor advances by bytes read.
 * @param bytes Output buffer, NULL only at capacity zero.
 * @param capacity Maximum bytes to read.
 * @param[out] transferred Required; always receives bytes completed, even on error.
 * @return Status; short reads are allowed. Buffer prefix is valid on error.
 */
TB_API tb_fs_result tb_file_read(tb_file *file, void *bytes, size_t capacity, size_t *transferred);
/** @brief Write up to length bytes; caller must handle short writes.
 * @param file Required open writable handle; cursor advances by completed bytes.
 * @param bytes Borrowed input, NULL only at length zero.
 * @param length Input bytes.
 * @param[out] transferred Required; completed prefix length even on error.
 * @return OK; ACCESS for a handle that was not opened to write; NO_SPACE for a full disk or an
 * exhausted quota; otherwise a native failure, as the result that names it. Data is not durable
 * until a successful flush. */
TB_API tb_fs_result tb_file_write(tb_file *file, const void *bytes, size_t length,
                                  size_t *transferred);
/** @brief Read up to capacity bytes starting at an offset, without using the cursor.
 *
 * Many threads can read one open file this way at once, each at an offset of
 * its own, as loading jobs read one mounted package. An offset at or past the
 * end succeeds with zero bytes.
 * @param file Required open readable handle.
 * @param offset Byte offset from the start of the file; above INT64_MAX is INVALID.
 * @param bytes Output buffer, NULL only at capacity zero.
 * @param capacity Maximum bytes to read.
 * @param[out] transferred Required; always receives bytes completed, even on error.
 * @return Status; short reads are allowed. Buffer prefix is valid on error.
 * The cursor is unspecified afterwards: POSIX leaves it, Windows moves it.
 * Seek before the next tb_file_read or tb_file_write.
 * @par Threading
 * Thread-safe with other tb_file_read_at and tb_file_write_at calls on the same
 * handle. Externally synchronized with every other call that names the handle.
 * Writes that overlap a read or another write leave unspecified bytes there.
 */
TB_API tb_fs_result tb_file_read_at(tb_file *file, uint64_t offset, void *bytes, size_t capacity,
                                    size_t *transferred);
/** @brief Write up to length bytes starting at an offset, without using the cursor.
 *
 * Writing past the end extends the file; bytes skipped over read as zero.
 * @param file Required open writable handle.
 * @param offset Byte offset from the start of the file; above INT64_MAX is INVALID.
 * @param bytes Borrowed input, NULL only at length zero.
 * @param length Input bytes. A write that would end past INT64_MAX is shortened,
 * and one that can write nothing there returns TOO_LARGE.
 * @param[out] transferred Required; completed prefix length even on error.
 * @return OK; INVALID for an offset above INT64_MAX; TOO_LARGE as `length` says; otherwise as
 * tb_file_write(). Caller must handle short writes. Data is not durable until a successful flush.
 * The cursor is unspecified afterwards, as for tb_file_read_at.
 * @par Threading
 * As tb_file_read_at. */
TB_API tb_fs_result tb_file_write_at(tb_file *file, uint64_t offset, const void *bytes,
                                     size_t length, size_t *transferred);
/** @brief Seek a regular file; seeking beyond EOF does not extend it.
 * @param file Required open handle.
 * @param offset Signed byte displacement.
 * @param origin Starting point.
 * @param[out] position Required resulting offset; unchanged on failure.
 * @return OK; INVALID for an origin that is none, or a resulting position that is negative or
 * above INT64_MAX; otherwise a native failure, as the result that names it.
 */
TB_API tb_fs_result tb_file_seek(tb_file *file, int64_t offset, tb_file_origin origin,
                                 uint64_t *position);
/** @brief Read the cursor. Required output is unchanged on failure.
 * @param file Required open handle. @param[out] position Required cursor output.
 * @return OK; otherwise a native failure, as the result that names it. */
TB_API tb_fs_result tb_file_tell(tb_file *file, uint64_t *position);
/** @brief Query byte size without changing the cursor.
 * @param file Required open handle. @param[out] size Required; unchanged on failure.
 * @return OK; TOO_LARGE, on every platform, for a size the system reports as negative, which
 * the result cannot hold; otherwise a native failure, as the result that names it. */
TB_API tb_fs_result tb_file_size(tb_file *file, uint64_t *size);
/** @brief Flush file data and metadata to the OS storage contract.
 *
 * A handle opened only to read has nothing to flush: its flush succeeds and
 * does nothing, on every platform, as SDL_FlushIO does.
 * @param file Required open handle.
 * @return OK; NO_SPACE for a full disk or an exhausted quota; otherwise a native failure, as the
 * result that names it. Hardware may have weaker guarantees. */
TB_API tb_fs_result tb_file_flush(tb_file *file);
/** @brief Lock a file against every other handle that locks it, in this process or
 * another, without waiting.
 *
 * It is how programs take turns: the lock goes when the handle is closed, and with its
 * process however that ends, so that one that was stopped holds nobody up. It binds only
 * those who ask for it: reads and writes go on without. Leave the file where it is, since
 * one who opened it before it was removed would lock a file that nobody else finds.
 * @param file Required handle, opened to write; one that has the lock already keeps it on Linux
 * and macOS, and is refused on Windows.
 * @return OK; ACCESS while another handle has the lock; otherwise a native failure, as the
 * result that names it, such as on a network's file system that has no locks. */
TB_API tb_fs_result tb_file_try_lock(tb_file *file);
/** @brief Close and zero a handle even when close reports an error.
 * @param file Required; a zero handle is accepted. @return Status; never retry a failed close. */
TB_API tb_fs_result tb_file_close(tb_file *file);
/** @brief Query a path without following its final symlink/reparse point.
 * @param path Borrowed UTF-8 name. @param[out] info Required; unchanged on error.
 * @return OK; NOT_FOUND means absent; ACCESS does not imply absence; TOO_LARGE on POSIX for a size
 * the system reports as negative; otherwise a native failure, as the result that names it. */
TB_API tb_fs_result tb_fs_query(tb_path_view path, tb_fs_info *info);
/** @brief Create one directory, with POSIX mode 0700. Parents must exist.
 * @param path Borrowed UTF-8 name. @return EXISTS for any existing name. */
TB_API tb_fs_result tb_fs_make_directory(tb_path_view path);
/** @brief Remove one file/link, or one empty directory; never recurse.
 * @param path Borrowed UTF-8 name.
 * @return OK; INVALID for an empty or malformed path; NOT_FOUND for a name that is not there;
 * NOT_EMPTY for a directory with entries; ACCESS where the system refuses; otherwise a native
 * failure, as the result that names it. */
TB_API tb_fs_result tb_fs_remove(tb_path_view path);
/** @brief Atomically rename within one filesystem, replacing an existing file.
 * @param source Existing UTF-8 name. @param destination New UTF-8 name.
 * @return OK; INVALID for an empty or malformed name; NO_MEMORY where Windows has no memory
 * for the request; otherwise a native failure, as the result that names it: a move across devices
 * fails. It tries once: on Windows ACCESS is also what comes of a destination that is being read
 * at that instant, which tb_fs_replace_file() tries again. Directory replacement is not portable.
 * Atomic visibility is distinct from durability after
 * power loss. */
TB_API tb_fs_result tb_fs_rename(tb_path_view source, tb_path_view destination);
/** @brief Make a regular file read-only, or writable again, as a cache of
 * fetched sources keeps its files.
 *
 * On Linux and macOS a read-only file has every write permission cleared,
 * and a writable one has its owner's given back; on Windows its read-only
 * attribute is set or cleared, and Windows refuses to remove a file that has
 * it, so make it writable before tb_fs_remove().
 * @param path Borrowed UTF-8 name of a regular file; a link is followed.
 * @param read_only Whether it may no longer be written.
 * @return OK; INVALID for an empty or malformed path; NOT_FOUND for a name that is not there;
 * ACCESS where the system refuses; otherwise a native failure, as the result that names it. */
TB_API tb_fs_result tb_fs_set_read_only(tb_path_view path, bool read_only);
/** @brief Begin directory enumeration; output must be zero.
 * @param path UTF-8 directory. @param[out] directory Required owned iterator.
 * @return OK; INVALID for an empty or malformed path; NOT_FOUND for a name that is not there;
 * NOT_DIRECTORY for one that is not a directory; ACCESS where the system refuses; NO_MEMORY;
 * otherwise a native failure, as the result that names it. The iterator stays zero on failure.
 * Order is unspecified and concurrent mutations are unspecified. Iterator does not follow entries.
 * Close with tb_directory_close. */
TB_API tb_fs_result tb_directory_open(tb_path_view path, tb_directory *directory);
/** @brief Read the next name, excluding dot and dot-dot.
 * @param directory Required open iterator.
 * @param name Output buffer or NULL with zero capacity to measure.
 * @param capacity Bytes available including NUL.
 * @param[out] required Required bytes including NUL, zero on END or other errors.
 * @return OK consumes entry, except measurement retains it. BUFFER_TOO_SMALL retains
 * entry and leaves buffer untouched. Invalid native Unicode returns INVALID
 * and consumes that entry so enumeration can continue. */
TB_API tb_fs_result tb_directory_next(tb_directory *directory, char *name, size_t capacity,
                                      size_t *required);
/** @brief Close and zero an iterator; zero is accepted.
 * @param directory Required owned iterator. @return Status; consumed even on error. */
TB_API tb_fs_result tb_directory_close(tb_directory *directory);
/** @brief Get an absolute UTF-8 base path without creating it.
 * @param location Location to query. @param destination Output or NULL to measure.
 * @param capacity Bytes including NUL. @param[out] required Required bytes
 * including NUL on OK/BUFFER_TOO_SMALL, zero otherwise. Output unchanged on error.
 * @return OK; INVALID for a location that is none, or a path that is not valid UTF-8;
 * BUFFER_TOO_SMALL when a destination is given and `capacity` is less than `*required`; NOT_FOUND
 * on POSIX for a user with no home directory; otherwise a native failure, as the result that names
 * it. Environment-dependent locations require stable environment. Append an application identifier
 * with tb_path_rooted_join before use. */
TB_API tb_fs_result tb_fs_get_location(tb_fs_location location, char *destination, size_t capacity,
                                       size_t *required);
/** @brief Create a unique empty file in a supplied existing directory.
 * @param directory Existing directory; NULL/zero selects system temp directory.
 * @param path Output path; must be non-NULL.
 * @param capacity Bytes available including NUL; at least directory bytes+64
 * (or 32768 for the system default) is recommended. No object created on BUFFER_TOO_SMALL.
 * @param[out] file Required zero handle, owned on success. Remove path separately.
 * @return OK; INVALID for a directory that is not valid UTF-8; NOT_FOUND for one that is not
 * there; BUFFER_TOO_SMALL when `capacity` cannot hold the path; EXISTS when every name tried was
 * taken; otherwise a native failure, as the result that names it. On failure `path` is not written
 * and `file` stays zero. File is exclusively created; temporary is a lifetime convention. */
TB_API tb_fs_result tb_fs_temp_file(tb_path_view directory, char *path, size_t capacity,
                                    tb_file *file);
/** @brief Create a unique empty directory, removed explicitly by its owner.
 * @param directory Existing parent; NULL/zero selects system temp directory.
 * @param path Required output path. @param capacity Bytes including NUL, as temp_file.
 * @return Status; no object created on BUFFER_TOO_SMALL. */
TB_API tb_fs_result tb_fs_temp_directory(tb_path_view directory, char *path, size_t capacity);
/** @brief Return this adapter's native path syntax. Thread-safe, no resources.
 * @return TB_PATH_WINDOWS on Windows; TB_PATH_POSIX on Linux and macOS. */
TB_API tb_path_style tb_fs_native_style(void);
#endif
