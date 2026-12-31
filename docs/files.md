# Native files

`badger/file.h` defines synchronous binary access, metadata, directory iteration,
temporary objects, and per-user locations. Windows uses native wide-character
APIs; Linux and macOS use POSIX file descriptors. All three run the same tests.
The standard-C default reports `platform.files`, the called function, and
`not implemented`, then terminates. No supported platform has a stub.

File and directory tokens start zeroed, have one owner, and must be closed.
Copying a token does not duplicate ownership. Individual handles are externally
synchronized; distinct handles may be used concurrently. Native buffers and
iterator state return `TB_FS_NO_MEMORY` on allocation/resource exhaustion. These
small native allocations sit beneath the core allocator and are not counted by
its debugging wrapper; standalone sanitizer tests cover their lifetimes.

Open modes are explicit. Create requires write access, exclusive requires
create, and truncate requires write. POSIX files use mode 0600 and directories
0700, subject to the process umask. Windows shares read, write, and delete so an
open reader can retain an old file across replacement. No implicit locks are
acquired. Read and write can complete short; always use the transferred count.
EOF is a successful read of zero bytes. Positions are 64-bit, nonnegative, and
at most INT64_MAX. Seeking beyond EOF does not allocate or extend a file.
Close consumes a handle even on error and must not be retried.

`tb_file_read_at` and `tb_file_write_at` name an offset instead of using the
cursor. They are the one exception to external synchronization: any number of
them may run at once on one handle, which is how many loading jobs read one
mounted package. Each has the short-transfer and end-of-file rules of its cursor
counterpart; an offset above INT64_MAX is `TB_FS_INVALID`, and a write that
cannot place a byte before INT64_MAX is `TB_FS_TOO_LARGE`. Writing past the end
extends the file with zeros. Linux and macOS use `pread`/`pwrite`, which leave
the cursor alone; Windows uses `ReadFile`/`WriteFile` with an `OVERLAPPED`
offset on the synchronous handle, which moves it, so the cursor is unspecified
after a positional call and a caller seeks before its next `tb_file_read` or
`tb_file_write`. Windows serializes positional calls on one synchronous handle
inside the system, so they are safe together but do not overlap on the disk.

Paths are bounded UTF-8 without embedded NUL. POSIX byte names that are not
Unicode are rejected. Enumeration reports an invalid name and then advances,
so a caller can continue. A too-small output buffer retains the current entry;
measurement also retains it. No enumeration ordering or snapshot is promised.
Queries inspect the final symlink/reparse point itself; file opens follow links.
Removal never recurses. These operations are not a filesystem sandbox.

On Windows, ordinary paths are resolved once with `GetFullPathNameW`, then use
an extended-length prefix so paths beyond MAX_PATH work without changing the
machine registry. Existing extended drive and UNC prefixes are accepted. Device
names (`NUL`, `CON`, `COM1`, etc.), alternate streams, wildcard characters, and
ambiguous trailing dots/spaces are rejected. Drive-relative paths follow native
Windows resolution. The process working directory must remain stable during
relative operations; prefer absolute names across threads.

Errors map to a small engine enum. `NOT_FOUND` means absent; an access failure
must not be treated as absence. Native systems sometimes classify malformed
parent paths differently (`NOT_DIRECTORY` versus `NOT_FOUND`). Other native
failures map to `IO`. File flush requests the platform's storage guarantee;
a handle opened only to read has nothing to flush, and its flush succeeds and
does nothing on every platform, as `SDL_FlushIO` does. A size the system
reports as negative is `TOO_LARGE` on every platform. Rename within a
filesystem provides replacement visibility, not a guarantee of
survival after power loss. Cross-filesystem moves fail instead of copying.

**Taking turns.** `tb_file_try_lock()` locks an open file against every other handle that asks,
in any process, without waiting. The lock goes when the handle is closed or its process ends,
so that a program that was stopped holds nobody up. It binds only those who ask: reads and
writes go on. Leave the file in place, for the next to lock the same one.

`tb_fs_set_read_only` makes a regular file read-only, or writable again, as
the cache of fetched packages keeps its sources ([dependencies](dependencies.md)).
Linux and macOS clear every write permission with `chmod`, and give the
owner's back; Windows sets or clears `FILE_ATTRIBUTE_READONLY` with
`SetFileAttributesW`, and refuses to remove a file that has it, so a caller
that removes one makes it writable first.

Known locations return bases without creating them. Windows uses Known Folders
(roaming application data for data/configuration, local application data for
cache). Linux honors absolute XDG base-directory variables and otherwise uses
`~/.local/share`, `~/.config`, and `~/.cache`. macOS uses the user's
`Library/Application Support`, `Library/Preferences`, and `Library/Caches`.
Append an application identifier before storing files. Environment-dependent
queries require a stable process environment. Executable-directory queries use
the native module path, `/proc/self/exe`, or `_NSGetExecutablePath`.

Temporary files and directories are exclusively created under a supplied
parent, or the system temporary directory. Their names are collision-resistant,
not secret. The caller closes file handles and explicitly removes objects.
Insufficient output capacity creates nothing and leaves the output untouched.

Native contracts: Microsoft's [CreateFileW](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-createfilew)
and [long-path rules](https://learn.microsoft.com/en-us/windows/win32/fileio/maximum-file-path-limitation),
and the Linux [fsync documentation](https://man7.org/linux/man-pages/man2/fsync.2.html).
Windows replacement uses `SetFileInformationByHandle(FileRenameInfoEx)` with
POSIX replacement semantics so existing readers retain the previous file and
new opens see the replacement. Filesystems that reject this information class
fall back to traditional native rename, which may require destination handles
to be closed. See Microsoft's [rename information contract](https://learn.microsoft.com/en-us/windows/win32/api/winbase/ns-winbase-file_rename_info).

Whole-file operations live above the native adapter in `badger/fs.h`.
`tb_fs_read_file` uses a supplied allocator, applies a maximum byte count, reads
through short reads, and adds a convenience NUL after the binary payload.
Release its owned result with `tb_fs_buffer_free`. A file that grows after the
initial size query is still bounded by the limit. Allocation failure closes the
handle, releases partial data, and leaves the output unchanged.

`tb_fs_read_file` is a primitive: it tries once and reports what happened, as
SDL's file calls do. On Windows a read begun while `tb_fs_replace_file`
renames over the name may find no file (`TB_FS_NOT_FOUND`) or be refused
(`TB_FS_ACCESS`) for a moment. Its counterpart in the productivity layer,
`tb_fs_read_changed_file`, is what reads a file because a watcher said it
changed (a followed settings file, hot reload): on those two results it waits
and tries again, every 10 ms for 100 ms unless its `tb_fs_retry_options` say
otherwise, then reports the last result. Any other failure is reported at
once.

`tb_fs_write_file` truncates immediately and can leave a partial file on error.
`tb_fs_replace_file` instead creates a unique file in the destination's original
parent directory, handles short writes, flushes and closes it, and only then
renames it over the destination. It preserves the parent's spelling because
lexically simplifying a symlink followed by `..` can change the directory.
Failure before publication leaves the old file in place and attempts temporary
cleanup. Windows refuses the rename while another program is reading the old
file at that instant, so a refusal is tried again for 100 ms before it is
reported; `tb_fs_rename`, the primitive, tries once. Replacement uses new-file permissions and does not preserve the old
file's permissions, timestamps, or other metadata. The containing directory is
not synced, so this provides atomic visibility, not power-loss durability.

Both wait for the system to put the bytes on the disk. `tb_fs_write_file_cached`
and `tb_fs_replace_file_cached` do the same work without that flush, leaving the
bytes in the system's cache to be written later. Any reader sees them at once,
and a cached replacement is still whole to readers if the program ends however
it ends; only a loss of power before the system writes the bytes can lose
them, or leave the replaced file empty or partly written. Use the cached forms
for caches, logs, and tools that write many files they could write again, and
the flushed forms for saves and settings. `tb_bench fs` measures the
difference (Release, MSVC, i9-14900HX, an NVMe disk):

| Write a file of 4 KiB | ms |
| --- | --- |
| `tb_fs_write_file` | 2.3 |
| `tb_fs_replace_file` | 2.7 |
| `tb_fs_write_file_cached` | 0.18 |
| `tb_fs_replace_file_cached` | 0.33 |
| `fopen`, `fwrite`, `fclose` | 0.13 |

`tb_fs_make_directories` normalizes ordinary dot components lexically, creates
missing prefixes, and accepts existing directories, including native directory
aliases such as macOS `/var`. Directory links are followed; directory races still require a separate containment design. It may
leave directories it already created on failure. Path-normalization scratch
storage follows the path module's fail-fast allocation contract.
