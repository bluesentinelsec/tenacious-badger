# Streams

`badger/stream.h` is one interface for a source or a sink of bytes. The
codecs, archives, packages, and virtual file system that follow it all read
and write through it, so they can be stacked: a package file, a range of it
that is one entry, that entry decompressed. A stream is a value: a pointer to
a constant table of functions, and a pointer to the state they work on. That
is the shape of an [allocator](memory.md#choosing-the-allocator-of-one-object),
and a new kind of stream is added the same way, by filling in a table, without
changing the interface.

## The operations

| Operation | Meaning |
| --- | --- |
| `tb_stream_read` | Up to a number of bytes at the position. Zero bytes, with success, is the end. |
| `tb_stream_write` | Up to a number of bytes at the position; at least one, or a failure. |
| `tb_stream_seek`, `tb_stream_tell` | Move or report the position, from 0 to `INT64_MAX`. |
| `tb_stream_size` | The size in bytes. |
| `tb_stream_read_at` | Up to a number of bytes at an offset, without moving the position. |
| `tb_stream_flush` | Pass written bytes on, to storage or to the stream below a codec. |
| `tb_stream_close` | Release the stream and what it owns, once. |

Each member of the table except `release` may be NULL. A stream offers what it
can do, and asking it for anything else returns `TB_STREAM_UNSUPPORTED`: a
memory stream cannot be written, and a decompressor will not seek. A flush of
a stream that keeps nothing back succeeds.

Transfers can be short, as for files. The helpers loop for a caller that wants
the whole length:

- `tb_stream_read_exact` and `tb_stream_read_exact_at` read exactly a length,
  and return `TB_STREAM_END` when the stream ends first.
- `tb_stream_write_all` writes all of a buffer.
- `tb_stream_copy` copies until the source ends, through a buffer of the
  caller's, and stops with `TB_STREAM_TOO_LARGE` after a limit. A limit is how
  a caller stops a stream built to expand without end, such as a hostile
  compressed entry.

The operations check what an implementation returns as well as what the caller
passes: a stream that reports more bytes than it was asked for, or a write
that reports success and transfers nothing, fails an assertion where it does
so, not later in the caller.

## The streams of this header

| Opened by | Reads | Writes | Seeks, size | Reads at an offset |
| --- | --- | --- | --- | --- |
| `tb_stream_open_memory` | borrowed bytes | no | yes | yes, thread-safe |
| `tb_stream_open_buffer` | what was written | grows; gaps are zeros | yes | yes |
| `tb_stream_open_file` | with `TB_FILE_READ` | with `TB_FILE_WRITE` | yes | with `TB_FILE_READ`, thread-safe |
| `tb_stream_open_range` | a window of its parent | no | yes | as thread-safe as its parent |

Each one allocates its state from the allocator it is given, or the engine's
heap, and `tb_stream_close` releases it. Without memory for it a range is
`TB_STREAM_NO_MEMORY`, and `tb_stream_try_open_memory` returns false; the
others fail fast, as allocation does. A buffer stream's bytes are data, not state: a write that
needs more memory than there is returns `TB_STREAM_NO_MEMORY` and writes
nothing. `tb_stream_buffer_bytes` borrows them until the next write or close.

A file stream owns its handle and keeps a position of its own. It reads and
writes with `tb_file_read_at` and `tb_file_write_at` ([files](files.md)), so
the handle's cursor plays no part: reads at an offset do not disturb the
position, and many threads can read one file stream at once. Its `open`
returns the `tb_fs_result` of opening the file, so a caller can tell a missing
file from a refused one; its operations afterwards return stream results.

A range borrows its parent, which must stay open until the range is closed,
and reads only through the parent's reads at an offset. It needs no seek of
the parent, so any number of ranges can share one parent: one per entry of
an archive, each with its own position. Its window is not checked against the
parent's size; where the parent ends first, so does the range.

## The standard streams

`tb_stream_open_standard` opens the process's standard input, standard
output or standard error as a stream, so that a program reads `tool < in`
and `tool in` through the same code, and copies either with
`tb_stream_copy`.

| Stream | Reads | Writes, flushes | Seeks, size |
| --- | --- | --- | --- |
| `TB_STREAM_STANDARD_INPUT` | yes | no | no |
| `TB_STREAM_STANDARD_OUTPUT`, `TB_STREAM_STANDARD_ERROR` | no | yes | no |

- **Bytes pass as they are** where the stream is a pipe or a file, on every
  platform: no line ending is translated on Windows, and no byte ends the
  input. `examples/file_transform` proves it with a carriage return, a line
  feed, an end-of-file character and a zero sent through both.
- **A terminal is text.** Where the stream is a Windows console, UTF-8 is
  written as UTF-16 and what is typed is read as UTF-8.
- **Nothing is buffered**, so a flush has nothing to do, and a write is in
  the system's hands when it returns. `tb_fmt_print` buffers in the C
  runtime: a program that writes through both calls `tb_fmt_flush` between
  them.
- **Closing one releases nothing** and leaves the process's stream open. It
  allocates nothing either.
- `tb_stream_standard_is_terminal` says whether a person is at one.

They are built on `tb_process_read_input` and `tb_process_write`
([platforms](platforms.md#standard-streams)), which are the layer below:
both are primitives.

## Copying, with a token and its progress

`tb_stream_copy` copies until the source ends. `tb_stream_copy_with` takes
its buffer, its limit and two things more in a `tb_stream_copy_options`:

- **a cancellation token**, asked before each block is read. A cancelled
  token ends the copy with `TB_STREAM_CANCELLED`, within one block and never
  in the middle of a write, so a copy of gigabytes ends promptly when its
  user gives up;
- **a progress function**, called after each block is written with the
  bytes copied so far, which is what a [progress line](command-line.md#progress)
  is given.

It fills a `tb_stream_copy_outcome` with the bytes copied and with which
stream failed, the source or the destination: what a program needs to say
"cannot read" or "cannot write". A read or a write that the system blocks
in is not interrupted: the token is asked between them.

## Cancellation

Public declaration: `include/badger/cancel.h`. A token is how work that
takes long is told to stop, from any thread. Whoever may want the work
stopped makes the token and gives it to the work; the work asks it between
one piece and the next.

| Function | What it does |
| --- | --- |
| `tb_cancel_create`, `tb_cancel_destroy` | Make a token, from an allocator and with a parent if the options name them, and release it |
| `tb_cancel_request` | Cancels it, and every token made from it, with a reason; the first reason is kept |
| `tb_cancel_is_cancelled`, `tb_cancel_reason_of` | Ask it: one atomic load. No token at all, `NULL`, is one that is never cancelled |
| `tb_cancel_wait` | Waits until it is cancelled, or for a time: how a thread sleeps and still stops at once |
| `tb_cancel_create_for_shutdown` | Makes a token that is cancelled when the program is asked to stop |

**Tokens nest.** A token made with a parent is cancelled when its parent
is, with the parent's reason, and may be cancelled alone: a program has one
token for its shutdown and a child of it for each operation its user may
cancel. A child is destroyed before its parent.

**Reasons** are `TB_CANCEL_REQUESTED`, `TB_CANCEL_SHUTDOWN`,
`TB_CANCEL_TIMEOUT` and `TB_CANCEL_FAILED`, and an application's own from
`TB_CANCEL_APPLICATION` up.

**The layers.** Everything but the last function is the primitive layer.
`tb_cancel_create_for_shutdown` is the productivity layer: it holds the
[shutdown interface](platforms.md#being-asked-to-stop), listens to it,
cancels its token on Ctrl+C, a request to terminate or a hang-up, and sets
the interface's limit so that a second request ends a program that has not
stopped. Each of those is an option, or a call a program makes itself with
`tb_shutdown_listen` and `tb_cancel_request`.

Cancelling tells; it interrupts nothing. Work stops where it asks, so a
read of standard input that waits for a person is not ended by a token:
the second request is what ends such a program.

## Results

`tb_stream_result` has the shared names of [the conventions](conventions.md)
and five of its own:

| Result | Named | Meaning |
| --- | --- | --- |
| `TB_STREAM_UNSUPPORTED` | `"not supported"` | The stream does not offer the operation. |
| `TB_STREAM_END` | `"unexpected end"` | The stream ended before the length that was required. |
| `TB_STREAM_NO_SPACE` | `"no space left"` | The sink is full. |
| `TB_STREAM_MALFORMED` | `"malformed data"` | The bytes are not a valid encoding. No stream of this header returns it; it is there so codecs report bad input the same way. |
| `TB_STREAM_CANCELLED` | `"cancelled"` | The operation's token was cancelled before it was done. |

`TB_STREAM_ACCESS` passes on a refusal from the system. Other failures of a
file pass on as `TB_STREAM_OS_ERROR`.

## Threading

A stream is externally synchronized: the caller serializes every call that
names it. Reads at an offset from the memory, file, and range streams of this
header are the exception: any number run together, as long as nothing writes,
seeks, or closes the stream meanwhile. That is what lets loading jobs share
one open package. Another implementation states whether its reads at an offset
are thread-safe. `tests/core/stream_test.c` reads every built-in kind from
eight threads at once, and ThreadSanitizer checks the claim on Linux and macOS.
