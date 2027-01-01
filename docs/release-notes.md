Development release of Tenacious Badger, a dependency-free C17 rapid
application development suite: a runtime as shared and static libraries, and
`badger`, its toolchain and studio. It makes video games, game tools,
multi-media applications, and command-line programs and daemons. This
project is under construction.

Windows builds now automatically create/reuse a local signing identity and sign
project-owned executables and DLLs after linking. An existing certificate can be
selected by thumbprint, and signing can be disabled explicitly. CI verifies
signatures, rejects tampering, and checks both controls.

The engine now provides developer assertions in `badger/assert.h`: `TB_ASSERT`
and `TB_ASSERT_MSG` for invariants that are checked in Debug and compiled out of
Release, `TB_STATIC_ASSERT` for build-time checks, and a replaceable failure
handler.

Memory allocation goes through `badger/memory.h`. `tb_malloc`, `tb_calloc`,
`tb_realloc`, and `tb_aligned_alloc` never return NULL: running out of memory
ends the process through a replaceable handler. The `tb_try_*` forms return NULL
for callers that can recover. An application can supply its own allocator with
`tb_memory_set_functions`.

Optional checking memory functions in `badger/memory_debug.h` detect invalid
frees and damaged guard bytes, report live allocations by module and annotated
source location, and count current and peak bytes and blocks. They compose
with a caller's allocator and serialize bookkeeping across threads.

Sizes are computed safely with `badger/size.h`: `tb_size_add` and
`tb_size_multiply` report overflow instead of wrapping, and `tb_size_grow`
chooses the next capacity of a buffer that grows by doubling.

Objects that share a lifetime can be allocated from an arena with
`badger/arena.h` and released together. An arena grows in chunks or lives in a
caller's buffer, can be reset for reuse or rewound to a mark, and follows the
same fail-fast rule as the other allocation functions. Builds with assertions
fill released memory with a recognizable byte, and AddressSanitizer reports any
use of it.

Reserved arenas keep a stable virtual address range and commit pages on demand,
with a final guard page and configurable reset trimming. The native virtual
memory interface supports reserve, commit, decommit, release, and optional large
pages on Windows, Linux, and macOS.

Modules that report failure with a result now name the same condition the
same way, and can name a result for a log: `tb_fs_result_name`,
`tb_path_result_name`, `tb_vm_result_name`, and `tb_log_result_name`. Three
results were renamed to the shared names, and one was split:

| Was | Is |
| --- | --- |
| `TB_FS_IO` | `TB_FS_OS_ERROR` |
| `TB_PATH_OVERFLOW` | `TB_PATH_TOO_LARGE` |
| `TB_PATH_NO_SPACE` | `TB_PATH_BUFFER_TOO_SMALL` |
| `TB_FS_NO_SPACE`, for a buffer that is too small | `TB_FS_BUFFER_TOO_SMALL` |

`TB_FS_NO_SPACE` now means only a full disk or an exhausted quota. The
conventions are written down in `docs/conventions.md`.

Where one object gets its memory is chosen with `badger/allocator.h`. An
allocator is a function and a context pointer, passed to the object that uses
it: NULL selects the engine's heap, `tb_arena_allocator` an arena, and an
application can supply its own.

The first collections are in place, each taking the allocator it uses:

- `badger/array.h`: a dynamic array that stores elements of one type by value,
  contiguously, and grows by doubling.
- `badger/bit.h`: a bit vector of fixed length with range changes, searches for
  the next set or clear bit, and the set operations.
- `badger/ring.h`: a queue that adds and removes at both ends in constant time,
  with indexed access and rotation.
- `badger/list.h`: an intrusive doubly linked list, whose elements join and
  leave in constant time without allocation.
- `badger/table.h`: a hash table from keys to values, with atoms, integers,
  strings, or keys of the caller's own kind.
- `badger/set.h`: an unordered set with the same kinds of member, and union,
  intersection, difference, and symmetric difference as new sets.

Strings are UTF-8, handled as bytes without decoding:

- `badger/str.h`: searching, comparing, and building NUL-terminated strings,
  with zero-based half-open ranges and results allocated from any allocator.
- `badger/text.h`: a text is a length and a pointer, so a substring copies
  nothing; it needs no terminator and can be formatted with `%T`.
- `badger/fmt.h`: printf-style formatting to a buffer, a new string, the
  standard streams, or any function, with the same output on every platform
  and conversions an application can add. Floating-point conversions are
  correctly rounded and the same everywhere; `badger/decimal.h` writes the
  shortest text that reads back as the same `double`, and reads text back.
- `badger/atom.h`: atoms are strings stored once, so that equal names are the
  same pointer and compare in one step. `badger/hash.h` has the hash functions
  behind them: XXH64 for bytes and the SplitMix64 finalizer for integers and
  addresses.

The foundation modules were measured with `tb_bench` and made faster where the
measurements showed waste:

- Adding a key to a hash table or a set hashes the key and searches for it
  once, not twice: about 1.7 times as fast for a table with room, more for
  string keys.
- Bytes are hashed with XXH64 in place of FNV-1a, several bytes at a step: an
  identifier hashes in less than half the time and a long key in a fifteenth,
  which makes every table and set keyed by strings, and every atom, faster.
  The values of `tb_hash_bytes` and `tb_hash_string` changed with it.
- An atom table carves its atoms from shared blocks and searches once for a
  new name: interning a new name is 1.6 to 3 times as fast, and destroying a
  table of 100,000 atoms 16 times.
- Formatting an integer divides by a constant and takes decimal digits two
  at a time, and `tb_fmt_string` formats short text once, not twice: both are
  1.7 times as fast. A custom conversion is now called once for a new string
  shorter than 256 bytes.
- Searching text for a pattern looks for the pattern's rarest byte, not its
  first, and no text makes it slow: six times as fast when the first byte is
  common, as a space is. Searching backward for a byte is five times as fast,
  and trimming a short line twice.
- `tb_bit_next_set` steps through the set bits of a bit vector with a cursor
  that keeps its place, 1.7 to 4.4 times as fast as searching from each
  result, and combining two bit vectors is 2.3 times as fast.
- Inserting into the middle of a ring, or removing from it, moves the elements
  as blocks of memory: 33 times as fast among 4,096 elements.
- The count of live blocks is kept in a piece for each thread, so threads that
  allocate at the same time no longer wait for one another to update it:
  eight threads allocating at once are ten times as fast.
- Release builds of the shared library are optimized across source files at
  link time where the toolchain supports it, which makes small operations
  that cross modules 15% to 80% faster. It is automatic.

Code is held to the foundation layer. `tools/check_foundation.py`, run as a CI
job and with the tests, fails on any use of a C library function that a
foundation module replaces, such as `malloc`, `printf`, `strlen`, `assert`, or
a native clock, and names the replacement. The engine, the benchmarks, and
the tests were converted to pass it: failed assertions and exhausted memory
are now reported through `badger/fmt.h`. `tb_fmt_flush` delivers what has been
printed to the standard streams, which the program's own `fflush` cannot do
where the engine is a shared library with a C library of its own.

The engine has a clock on every platform. `tb_platform_clock_nanoseconds`
reads a monotonic clock in nanoseconds on Windows, Linux, and macOS. It
replaces `tb_platform_ticks`, whose ticks had no stated length and which ended
the process on Linux and macOS. `tb_bench` times with it.

Code can now run on several threads. `badger/thread.h` starts and joins
threads and provides a mutex and a condition variable, on Windows, Linux, and
macOS. A mutex or a condition variable is a plain object that is ready when it
is zero-initialized and needs no destruction, so one can be a global or a
field of any structure. A wait can be given a time limit. For code that must
not lock, `badger/platform.h` adds an atomic 32-bit value and an atomic
pointer, each with load, store, exchange, and compare-and-exchange.

Windows, Linux, and macOS each implement every platform interface. Any other
platform now fails by design: configuring the build stops with a message that
names the platform and says how to port to it, and a default adapter, built
only on request with `-DTB_USE_DEFAULT_PLATFORM_ADAPTER=ON`, reports "not
implemented" from every function and ends the process.

The tests run under ThreadSanitizer in CI, on Linux with GCC and Clang and on
macOS, so a data race in the engine or in a platform adapter fails the build
whether or not it did harm on that run. `-DTB_ENABLE_THREAD_SANITIZER=ON`, or
the `thread-sanitizer` preset, builds them locally. MSVC has no
ThreadSanitizer, so the Windows adapter is not covered.

The thread and atomic functions check their contracts in builds with
assertions, the same on every platform. A null pointer, unlocking a mutex
that the calling thread does not hold, locking one twice, waiting on a
condition without holding the mutex, and joining a thread that is not there
each fail an assertion where they were undefined behavior before. A mutex
records which thread holds it for this, and is one pointer larger in every
build.

The engine can count the processors it may run on. `tb_system_get_processors`
in `badger/system.h` reports the logical processors, the cores, and the cores
of the fastest kind, on Windows, Linux, and macOS, for the process as the
system confines it.

A thread can be given a name, a stack size, and a priority.
`tb_thread_create_with_options` takes them, and `tb_thread_current_name`
reads a thread's name back from the system. Debuggers and crash reports show
the name. A `tb_thread` is 40 bytes larger than before, for the name
it carries to its thread.

`tb_bench` can run a case on several threads at once, and measures what was
only known from experiments that were not kept: a mutex with and without
contention, a turn passed between two threads, the atomic operations, and
allocation from eight threads at once beside the C library's.

Reading an atomic value on Windows no longer writes to it. A load took 6
nanoseconds, and took the value's cache line from every other thread that
was reading it, so that eight threads reading one value each waited 70 to
165 nanoseconds. A load now takes 0.8 nanoseconds, and 1.3 with eight
threads reading at once.

The engine has a job system. `badger/jobs.h` runs jobs on a pool of worker
threads: a job is a function and an argument, can wait for other jobs, and is
foreground or background. Waiting for a job runs other jobs meanwhile, so a
job may wait for the jobs it submitted. A handle to a job that has finished
is harmless, and nothing has to release one. Workers keep their jobs in
queues of their own, with no lock, and idle workers steal from them. An
atomic size can now be stored, exchanged, and compared-and-exchanged, which
those queues need. `tb_jobs_for` runs the iterations of a loop on every
thread, handing out ranges of them as threads become free.

`badger/thread.h` gains three things. A semaphore, `tb_semaphore`, counts
signals and remembers one that nobody was waiting for; like a mutex it is
ready when zeroed and is never destroyed. `tb_thread_local` is a place where
each thread keeps a value of its own, made at run time, with a function that
is given a thread's value as the thread ends. And `tb_thread_relax` and
`tb_thread_yield` are for loops that wait: the job scheduler now calls the
first while it looks for work, which made submitting a job and waiting for it
about a sixth faster. A chain of small jobs, each waiting for the one before,
no longer wakes a sleeping worker for every link, and costs 185 to 225
nanoseconds a job where it cost 450 to 520.

Every fatal error now says how the program got there. A failed assertion,
exhausted memory, a memory fault, and a system call that the engine cannot do
without each used to write a line of its own to stderr and end the process.
They all go through `tb_fatal` in `badger/fatal.h` now, which writes the
message and the call stack, and whose handler an application can replace to
put the report in its own log. `badger/stack.h` is what captures the stack
and names its addresses: functions, files and lines on Windows where the
`.pdb` files are present, modules and exported functions on Linux and macOS.

`tb_system_list_processors` lists the processors that the process may use,
with the core of each and whether it is of the fastest kind, and a thread can
be confined to some of them by their places in that list
(`tb_thread_options::processors`), on Windows and Linux.
`tb_thread_current_processor` says where a thread is running. macOS decides
for itself where a thread runs; `tb_thread_can_be_confined` says so.

A thread can wait for time to pass. `tb_platform_sleep` sleeps for at least a
number of nanoseconds, and `tb_platform_wait_until` waits for a reading of
the clock as exactly as the clock is, which is what holds a frame loop to a
rate. On Windows a sleep no longer has anything to do with the 15.6
millisecond timer interrupt: it wakes about half a millisecond late, and a
wait wakes on time.

A table of atoms can be shared between threads.
`tb_atom_table_create_shared` makes one that synchronizes itself: equal bytes
give the same pointer whichever threads intern them. A name that is already
an atom is found without a lock, at the cost it has in a table that is not
shared, so threads that look names up do not wait for one another; only a new
name takes the table's lock. Interning a new name into a small table that is
not shared costs about a nanosecond more than it did.

Included foundations:

- `badger` dynamic library and `badger_static` static library with the same
  documented, overflow-checked C17 module API.
- `badger`, the studio and toolchain, a separate consumer, and an in-house test harness.
- `tb_bench`, an in-house benchmark of the foundation modules, run at a small
  size by the tests on every platform.
- A monotonic clock in nanoseconds, native on Windows, Linux, and macOS.
- Threads, mutexes, and condition variables, native on the same three.
- Debug/Release CI, formatting, and standalone sanitizer tests on all three OSes.
- Native desktop exports with icons, metadata, relative library paths, and
  extraction-and-launch checks in CI.

Downloads:

- **Windows x86_64:** extract the ZIP and run `badger.exe` for the studio, or in a
  terminal with a command (`badger.exe help`).
  Windows 10 or newer; the standard C runtime is statically linked. The executable
  is Authenticode-signed with a self-created local code-signing certificate.
  The public certificate and signing metadata are included; no public trust is implied.
- **macOS Apple silicon:** extract the ZIP and open `Badger.app`, or run
  `Badger.app/Contents/MacOS/badger` in Terminal with a command. Requires macOS
  13 or newer. The app is ad-hoc signed, without Developer ID signing or Apple
  notarization; macOS may require explicit approval for a downloaded app.
- **Linux x86_64:** extract the tarball and run `./badger`. Built on Ubuntu 26.04;
  the archive's `BUILD-INFO.json` records the libc baseline. Desktop entry,
  AppStream metadata, and icons are included for optional desktop integration.

Six SDK downloads provide Debug and Release libraries for all three desktop
platforms, including dynamic/static binaries, public headers, CMake package
metadata, and available debug symbols. Each configuration passes Python ctypes
invocation, external static linking, and FetchContent consumption checks. See
[consumption instructions](https://github.com/bluesentinelsec/tenacious-badger/blob/v0.1.0/docs/consuming.md).

Archives include Apache-2.0 licensing, personal attribution to `bluesentinelsec`,
launch instructions, and build metadata. Verify downloads using `SHA256SUMS`.
Browser, Android, and iOS exports are planned for later milestones.

Bounded UTF-8 validation, scalar navigation, and strict UTF-16 conversion are
available through `badger/utf8.h`, without allocation or locale dependencies.

Pure UTF-8 path manipulation in `badger/path.h` supports Windows and POSIX
syntax on every host, bounded and owned results, and lexical containment for
rooted joins. See [path contracts](paths.md) before using it with external names.

Native binary files and directories are available through `badger/file.h` on
all desktop platforms. `badger/fs.h` adds bounded whole-file reads with custom
allocators, recursive directory creation, and atomic replacement that preserves
existing readers. See [file contracts](files.md) for ownership and durability.
`tb_file_read_at` and `tb_file_write_at` read and write at an offset without
the cursor, so many threads can read one open file at once.

Bytes can be read and written through one interface, `badger/stream.h`, whatever
holds them: borrowed memory, a buffer that grows, a file, or a window of another
stream. Streams offer only what they can do, short transfers are looped by
helpers, a copy stops at a limit, and reads at an offset run together from many
threads. See [streams](streams.md).

Random bytes for keys and nonces come from the operating system's generator
for cryptography through `badger/random.h`, on Windows, Linux, and macOS. See
[platforms](platforms.md#random-bytes).

SHA-256 and HMAC-SHA256 are in `badger/sha256.h`, in one call or in pieces,
for turning passwords into keys and naming content. See
[codecs](codecs.md#sha-256).

ChaCha20 (RFC 8439) is in `badger/chacha20.h`, from any byte of its
keystream, and as a stream that obfuscates what it writes and restores what it
reads, for packages. See [codecs](codecs.md#chacha20).

A game's package key is compiled in hidden with the CMake function
`tb_add_package_key`, from a key file it makes and keeps or from a password,
using nothing but CMake. The key is never stored whole: three parts in arrays
of their own are put together when it is asked for, so `strings` and a search
of the executable do not find it. See [packages](packages.md).

Packages, the engine's own archive of cooked assets, write and read with
`badger/package.h`. Each entry is compressed on its own or stored, names are
found in O(log n), and entries are read at their offsets from many threads at
once. A package written with the game's key is obfuscated whole with
ChaCha20, under a key of its own from a random salt, and a wrong key is told
from damage. The whole index is checked before any entry is read. See
[packages](packages.md).

The virtual file system, `badger/vfs.h`, mounts directories (read live),
archive files, and archives in memory (such as one embedded in the
executable) into one namespace of game files: packages, ZIP, and TAR are
recognized by their bytes. Mounts have priorities, so mods replace the base
game's files, and directories list every mount's names once. Names that could
leave a mount are refused, archives with such names are not mounted, and links
on disk are not followed. Many threads read at once. See [vfs](vfs.md).

JSON reads with `badger/json.h`, as a stream of events or as a document in an
arena with indexed lookups. Untrusted text cannot exhaust the stack, and every
error reports its line, column, and reason. A writer writes it back, compact or
indented, with integers exact and doubles as their shortest round-trip text.
See [serialization](serialization.md).

CRC-32 and Adler-32, the checksums of ZIP, gzip, PNG, and zlib, are in
`badger/checksum.h`, in one call or in pieces of any size. See [codecs](codecs.md).

Base64 in both alphabets, with or without padding, is in `badger/base64.h`.
Decoding is strict and reports where malformed text goes wrong.

DEFLATE streams, raw or in zlib or gzip framing, decompress with
`badger/deflate.h`: in one call, in pieces of any size, or as a stream that
reads another. The decoder is built for untrusted input: fixed memory, output
bounded by the caller, and every malformed stream reported as a result.
Compression is there too, at levels 0 to 9, in the same three forms; the same
input compresses to the same bytes however it is split, and zlib reads them.

TAR archives read and write with `badger/tar.h`, in order through streams, so
`.tar.gz` is a TAR reader or writer over the gzip streams. The reader reads
ustar, pax, and GNU long names, checks every header, bounds every extended
header, and reports hostile names as they are for a rooted join to refuse. The
writer keeps the permissions and times it is given and nothing of the host, so
the same entries make the same bytes. See [archives](archives.md).

ZIP archives open with `badger/zip.h` from any stream that reads at an
offset: entries are listed, found by name, and read as streams that inflate
and check their CRC-32, from many threads at once. The central directory is
checked whole before any entry is read: overlapping entries, impossible
expansion, disagreeing headers, and duplicate names are refused. A writer
writes entries stored or deflated, with ZIP64 when it is needed, that zipfile,
Info-ZIP, libarchive, and .NET read. See [archives](archives.md).

Unsigned integers of any fixed length can be added, subtracted, multiplied,
divided, shifted, compared, and converted to and from text in bases 2 to 36
with `badger/xp.h`, in arrays of 32-bit digits that the caller supplies and
without allocation. Signed integers that grow as needed are in `badger/ap.h`:
arithmetic, powers with an optional modulus, shifts, comparison, and text,
with division that rounds toward negative infinity and a conversion for the
formatter. See [arithmetic](arithmetic.md).

Thread-safe synchronous logging now supports severity/category filters and
replaceable callbacks, with stderr and native-file sinks. Sink failures and
recursive logging are reported explicitly. See [logging](logging.md).

Games and applications are data with `badger/data.h`: a project of scenes,
scenes of nested actors, actors carrying components, each a JSON file. A
registry of types, which the engine, a game module and scripts extend at run
time, describes every field's kind, default, requirement, range and choices,
and drives loading, checking, writing, migrating and schema export. A load
reports every error at once, each with its file, line, column and JSON path;
what is required depends on whether a file is edited, run or exported.
Files are written in full, every key with its default, deterministically, and
components whose type is not registered are kept as written. `badger-data`
checks and formats files and writes their JSON Schemas. See [the data
model](data-model.md).

A game or an application boots from its project with `badger/project.h`:
`project.json` loaded from its directory, its content mounted, its defaults
of settings put under the player's by build, and the scene it starts in.
`badger-data project --stage export` checks a project and every scene it
reaches.

Scenes run with `badger/scene.h`: a scene file made into one tree of actors
in order, the scenes it places as prefabs put under their actors with their
overrides applied, and the scene it extends merged in by ID, with handles to
actors that go stale when they are removed. A stack holds the scenes that
run, an overlay pausing what is under it, and a project's flow moves between
its scenes on events and timeouts, with each transition's fade.

Games script the engine in Ruby, with `badger/script.h`: mruby, carried as
the engine's own code, runs scripts read through the VFS. Script actors are
classes of `Badger::Actor` whose properties register as types of the data
model, and a scene runs them: behaviors attached to its actors' components
enter top down and are made ready children first, are updated each tick and
frame, told when they are enabled, disabled, paused and resumed, given input
events until one consumes them, and leave in reverse, as Godot's nodes are,
while actors are removed and scenes spawned under them at run time. A hook's
value is never used. The Ruby API is defined in C and written in plain Ruby,
which a check of its own holds the project's Ruby to, and
`docs/ruby-cheatsheet.md` lists it on one page. `badger`'s *Scripted
Fireflies* is a scene of Ruby actors.

`badger-demo` is now `badger`, the studio, and everything it did is the
runtime's: `badger/host.h` runs the scenes registered with it from a home
screen of cards and a list of categories, with fades between them and the
same pause, options, return home and exit around every one, from its own
command line (`tb_host_main()`). `badger/host_kit.h` is the kit the
engine's developer demos draw with: a fly camera, an inspector of every
setting, the fonts of the catalog's roles and a shader compiler. The
executable holds its `main` and the list of demos the build registered.
`badger-sandbox` is retired: `badger --demo NAME --card` plays a demo by
itself. See [the studio](demo.md).

`badger` is a program of commands, `badger <command> <arguments>...`, as
`go` and `cargo` are. `badger/command.h` holds a program's commands in a
registry that accepts them at build time and while it runs, with `help` and
`version` built in, an unknown command answered with the nearest, and Go's
exit codes. `badger` with no command opens the studio, and its options keep
working where they were; `badger studio` names it, `badger demos` lists the
demos in place of `badger list`, and `--log-file` before any command sends
that command's output to a file. `tb_cli_finish_to()` finishes a command
line to the caller's own streams. See [the badger command line](badger.md).

`badger/process.h` runs other programs and waits for them: `tb_process_run()`
finds a program on `PATH`, never in the current directory, passes it a list
of arguments that arrive exactly as given, never a string for a shell,
starts it in a directory and environment of the caller's choosing, and
inherits, captures or discards each of its standard streams, ending it past
a time limit. The process's working directory can be read and changed, and
`tb_process_input_is_terminal()` says whether a person is at standard input.
See [platforms](platforms.md#running-another-program).

`badger new`, and `badger init`, make a command-line tool project, as
`docs/badger-new.md` specifies: every value a named flag; at a terminal,
each mandatory one asked for with a default that Enter accepts, then a
summary to edit; with `--yes` or no terminal, nothing asked; `--dry-run` to
see what it would make. It writes a version 2 manifest through the data
model, `src/main.rb` with `main(args)`, a test, a README and an ignore file,
beside the destination and then moved into place, and makes a git
repository through `badger/vcs.h`. Its rules are runtime APIs of their own:
`badger/naming.h` makes a binary of a display name ("Weather Report"
becomes `Weather-Report`) and checks identifiers and module paths,
`badger/semver.h` reads semantic versions, and `badger/license.h` checks
SPDX licenses and suggests the nearest. Project files are now version 2:
`kind` is `type`, a game is an `app`, and version 1 files migrate. `badger`
takes `-C DIR`, `--quiet`, `--verbose` and `--color` before any command.

`badger run` runs the tool project in the current directory, as `go run .`
and `cargo run --` do: its manifest and layout checked first, only the
features it declares granted, and `main(args)` called with everything after
`--args`, word for word, as gdb's `--args` gives them: `badger/command.h`
declares `--args` for every command that runs a program, and refuses a word
or a `--` before it. Its standard streams are badger's, and its exit code
is badger's;
`badger -C DIR run` runs one elsewhere. See [the badger command
line](badger.md#badger-run).

A tool project is laid out as decision 0011 says, as Go's are: one
`main.rb` at its root, a thin entry point that runs the application;
`lib/` for its public code, with the command-line application in
`lib/cli/app.rb`; `internal/` for code only the project may require; and
each `*_test.rb` beside the code it tests. Requires are rooted at the
project, `require("lib/cli/app")`, and `tb_tool_run()` runs the root
`main.rb`. `badger new` writes the layout with example modules in `lib/`
and `internal/`, which `--no-scaffold` leaves out, and
`tb_name_namespace()` makes the project's Ruby namespace from its name.

`badger test` runs a tool project's tests, as `go test` and `cargo test` do:
every `*_test.rb` in the project, beside the code it tests, each in a
script state of its own, headless and granted only the features the
project declares. `Badger::Test`, the test library, is Ruby defined in C: a
test is a class under it and each of its `test_` methods, with
`assert_equal`, `assert_true`, `assert_false`, `assert_includes` and
`assert_raises`, a failure naming the file and line of the assertion; and
`run_main(args)` runs a tool's `main(args)` with the console captured,
returning its exit code, standard output and standard error. `--run`
selects tests by name, and `--json` reports for a program; it exits 0 when
every test passes, and 1 otherwise. The tests `badger new` writes pass.
`tb_tool_test()` (`badger/tool.h`) is the runtime API, and
`tb_script_test_count()` and `tb_script_test_run()` (`badger/script.h`) run
the tests a state defines. A tool's manifest is now checked as it is to
run, and a project whose `type` is not `tool` is refused by `badger run`
and `badger test`; `tb_project_type()` says it. See [the badger command
line](badger.md#badger-test).

The Ruby formatter (`badger/ruby_format.h`) writes one spelling of each
thing, as gofmt does for Go (decision 0013): it rewrites `unless` as `if
!`, modifiers and statement ternaries as `if` blocks, `and` and `or` as
`&&` and `||`, single quotes as double, `%w` lists as arrays, hash
rockets as labels, and gives calls and defs their parentheses, among the
rest of the style's forms. A rewrite is kept only where mruby compiles the
result to the same program, and mruby's own suites pass as the formatter
writes them; what it cannot rewrite, such as `x rescue y` or `||=`, it
reports. See [the Ruby formatter](ruby-format.md#one-form-for-each-thing).

A project's Ruby is documented as Go's is, and the runtime reads it:
`badger/doc.h` parses a project with the engine's own parser into an index
of its modules, classes, methods, constants, attributes, properties and
signals, each with its doc comment, file and line, and whether it is
exported. A doc comment is the plain `#` lines directly above a
declaration, its first sentence the summary, with no tags (decision 0012).
Names are looked up in go doc's forms (`Greeting`, `Cli::App`,
`Greeting.greet`, `App#run`), case first and then without it, with the
candidates of an ambiguous name; private methods and `internal/` show only
when asked for. The index renders as go doc's text, wrapped to a width, or
as JSON for a GUI. See [doc](doc.md).

`badger doc` shows it in the terminal, as `go doc` does: the project with
no flag, or a symbol (`badger doc --symbol Greeting.greet`, `badger doc -s
App#run`), with `--unexported` (`-u`), `--all` (`-a`) and `--src` for go
doc's `-u`, `-all` and `-src`, and `--json` for a program. Every argument
of badger is a named flag, and any flag may have a one-letter abbreviation
(decision 0014). See [badger-doc](badger-doc.md).

`tb_ruby_format_tree()` formats a project's tree, as `go/format` and
`gofmt -l`, `-d` and `-w` do: each `.rb` file under the root that is not
hidden or under `out/`, tests included, with whether it is formatted, its
diagnostics and a unified diff (`tb_ruby_format_diff()`), and each changed
file written back whole, atomically. See [the Ruby
formatter](ruby-format.md#a-projects-tree).

`badger format`, or `badger fmt`, formats the Ruby of the project in the
current directory, as `go fmt` and `cargo fmt` do: in place by default,
listing the files it changed; `--check` lists the files that are not
formatted and `--diff` shows how, each changing nothing and exiting 1 when
there is one, for CI. What the formatter cannot fix is reported as
`file:line:column: error: message [rule]` and fails the command. See
[badger format](badger-format.md).

The project's Ruby is now held to its style by the runtime's formatter, in
place of `tools/check_ruby_style.py`, which is gone: the `ruby_style` tests
of every build check that each `.rb` file the project owns is formatted and
breaks no rule, and so is each ```` ```ruby ```` block of the docs and
`@code{.rb}` block of a public header. `badger new`'s test checks what it
writes with `badger format --check`.

`badger new` says what became of the project's repository. When git is not
found it still makes the project, then warns on standard error and says how
to add a repository later; asking for `--vcs git` without git is an error that
makes nothing. When `git init` fails, git's reason is a warning and the
project is kept without the half-made repository. Inside an existing
repository, one line says none was made. The `.gitignore` it writes is short
and commented: badger's own `/.badger/` and `/out/`, `.DS_Store` and
`Thumbs.db`, and editors' swap files. See [badger new](badger-new.md#9-version-control).

Console messages are colored, on Windows, macOS and Linux alike (decision
0019): diagnostics with a red `error:`, a yellow `warning:` and a dim
`note:`; help with bold headings and picked-out names; `badger test` with a
green `PASS`, a red `FAIL` and a yellow `ERROR`; `badger format --diff` with
red and green lines; and `badger new`. One policy in `badger/color.h`
decides for standard output and standard error each on its own: `--color
auto`, the default, colors only a real terminal, and honors `NO_COLOR`,
`FORCE_COLOR`, `CLICOLOR_FORCE` and a `dumb` `TERM`; `--color never` and
`--color always` win over all of it, wherever on the command line they are
given. On Windows it turns on the console's virtual-terminal processing,
through the new `tb_process_enable_escapes()`, and falls back to plain text
where the console refuses. `tb_process_error_is_terminal()` asks of standard
error what `tb_process_output_is_terminal()` asks of standard output.
`tb_command_style`'s `color` is now `--color`'s choice, a `tb_color_when`,
in place of a `bool`, and `tb_command_colors()` answers for a call's stream;
`tb_tool_options` and `tb_tool_test_options` take a `color` too.

Every command of `badger`, and every program built on `badger/cli.h`, shows
its help on `--help` or `-h` in any case (`--HELP`, `-H`), wherever it is
given: after other flags and after a mistake, writing the help alone, to
standard output, with status 0, and never asking a question or writing a
file (decision 0017). `badger help COMMAND` writes the same text. A wrong
command line ends with where to learn more, `Run 'badger new --help' for
more.`, and the examples in a command's help keep their lines. See [the
badger command line](badger.md#help) and [command lines](command-line.md).

The desktop exports are now of `badger`, the studio and toolchain, in place
of Burrow: `badger.exe` with its version resources and icon on Windows;
`Badger.app` on macOS, assembled around the build's executable, so that
`Badger.app/Contents/MacOS/badger` takes every command from a terminal; and
a desktop entry and AppStream metadata on Linux. The application identifier
is `io.github.bluesentinelsec.badger`. `badger selftest` checks that badger is
whole: its runtime loads, and its screens build from its content. What
Burrow had that any game needs is the runtime's: the world grid texture
(`tb_image_fill_world_grid()`), a first-person controller
(`badger/first_person.h`), and `tb_renderer_check_device()`, which proves
that a switch, a recreation, a stage or a recovery of the graphics device
keeps the frame, and which badger runs at a demo's first pause with
`--switch-renderer-on-pause` and its kin. See [releasing](releasing.md).

Burrow, the graybox first-person shooter that was the engine's showcase game,
is retired ([decision 0016](decisions/0016-retire-burrow.md)): its executable,
its game library, its content and its demo in the studio are gone, and with
them `TB_BUILD_BURROW`. The project's outputs are `badger` and the runtime. A
first-person demo written in Ruby is to take its place (#552).

Logging follows Python's `logging` (decision 0020). `tb_log_get("app.net")`
gives a named logger in a hierarchy, and `tb_log_info(log, "loaded %s",
name)` writes to it, with the caller's file and line; `tb_log_debug`,
`tb_log_warning`, `tb_log_error`, and `tb_log_log` for TRACE, FATAL and a
program's own levels, registered with `tb_log_add_level`. A record goes to
its logger's handlers and up to its ancestors', each handler with a level
and a format of fields in braces (`{time}`, `{level}`, `{name}`,
`{message}`, `{file}`, `{line}`, `{thread}`), writing to standard error,
standard output, a file or a function. With nothing configured, the root
logger writes everything from DEBUG up to standard error. Threads may log
and configure at once; each handler gets whole records. This replaces the
earlier `tb_log_create`, `tb_log_configure` and its category filter, and
`tb_log_printf`; see [logging](logging.md). At a terminal, a level is
colored through the console color policy. `tb_platform_utc_nanoseconds`
reads the time of day.

When a handler fails to write or flush, logging continues to deliver records
to the other handlers. The first failure is reported on standard error, with
further reports limited to one per handler every 10 seconds.
`tb_log_handler_failures()` in C and `handler.failures` in Ruby return the
number of failed writes and flushes.

Ruby logs through the same loggers: `log = Badger::Log.get("app.net")`, then
`log.info("connected to #{host}")`, `log.debug`, `log.warning`, `log.error`,
and `log.log(:audit, "...")` for any level, with
`Badger::Log.add_level(25, :audit)`; a logger's level and propagation, and
standard error and standard output handlers with their levels and formats,
are set from Ruby. An invalid argument raises `Badger::Log::Error`. `Badger.log`,
`Badger.warn` and `Badger.error` are gone: a script logs one way.

`badger build`, also `badger package` and `badger dist`, ships a tool
project as one native program that needs nothing installed
([badger build](badger-build.md), decision 0022). Its Ruby goes as bytecode
and its `data/` as a package, compiled into the program or in
`<binary>.bpk` beside it (`--data archive`), optionally obfuscated
(`--obfuscate`) with a key from `.badger/package.key`, a password, or a
fresh random key, compiled in hidden. The runtime is linked statically with
only the features the project declares, built once and cached. It writes
`out/dist/<binary>-<version>-<os>-<arch>/` with LICENSE, NOTICES and
README.md, its `.zip` or `.tar.gz`, a `.sha256` and a dist manifest:
Windows programs carry version resources, an icon and a signature, macOS
programs are signed ad hoc, and Linux programs need only the C library.
It needs a C compiler and CMake 3.25 or later, and says what to install
when either is missing. Scripts read their data with `Badger::Data.read`
and `Badger::Data.exist?`, the same in `badger run` as shipped; the
manifest's `"build"` holds the defaults; and `tb_script_compile()` and
`tb_tool_run_package()` are the runtime's side of it.

The retained GUI (`badger/gui.h`) has looks: named families of themes with
a light and a dark appearance, switched while a program runs with
`tb_gui_set_look()` and `tb_gui_set_appearance()`. `badger` is the engine's
own, `solarized` is Solarized Light and Dark, and `classic` is the earlier
flat look; the settings `interface.look` and `interface.appearance` hold a
player's choice, and an interface is dark where none was made. New kinds
make an application's windows: `separator`, `labelframe`, `switch`,
`segmented`, tool bars and status bars, and
`surface`, a rectangle of the GUI the renderer draws the 3D scene in
(`tb_renderer_set_camera_rect()`, `tb_camera_ray()`). Widgets drag and
drop (`tb_widget_drag()`, `tb_drag_source()`). The studio's Level Designer
demo shows all of it: actors dragged into a scene, a terrain sculpted with
a brush, and the level played.

One entry runs every kind of program (`badger/app.h`). An application
profile is the defaults of one kind: `desktop`, a resizable window laid
out in logical pixels; `game`, borderless fullscreen at a design of 1920 by
1080; `console`, no window; `console_gui`, a terminal's screen; and `web`
and `mobile`, which are stubs that no platform runs yet and that
`simulate` shows in a desktop window. `tb_app_run()` opens what the
profile needs, runs the application's callbacks, and hands it the window,
the renderer, the GUI, the loop and the settings it opened. A design turns
with the frame where the application permits the orientation
(`tb_viewport_policy_oriented()`). C code extends the runtime as a native
module (`badger/module.h`): one descriptor, linked in or loaded from a
shared library beside the executable, built either way by
`badger_add_module()` and fetched at configure time by
`badger_fetch_module()`. See [applications](applications.md) and
[modules](modules.md).

The retained GUI keeps its layout: a widget is measured and placed when it
changed, scrolling moves widgets instead of arranging them, and text is
measured once. An update of an editor's window fell from 0.19 ms to
0.04 ms, a complex HUD's from 0.07 ms to 0.014 ms, and a scroll frame of
ten thousand widgets scrolled every frame from 6.9 ms to 0.9 ms.
`tb_gui_stats` reports an update's time and allocations, `tb_bench gui`
times the scenes of the GUI's budgets, and `tb_widget_request_layout()` is
how a kind of a game's own asks to be laid out again. Edges are put on
pixels with halves going up, so a widget keeps its size as it scrolls past
its frame's top at a scale of 1.5. `tb_memory_allocations_made()` counts
the allocations ever made, and `tb_font_serial()` names an open font. See
[performance](gui.md#performance).

The retained GUI animates. A widget has an `opacity`, a `shift` and a
`scale` that drawing and the mouse follow and layout does not;
`tb_widget_animate()` moves them, or any property of a kind that is a
number, a pair or a color, over a time with an easing curve, with delays,
repeats and sequences; and `tb_gui_transition_between()` takes a game from
one screen of its menus to the next by a fade, a slide or a zoom.
Animations advance by the seconds an update is given, so they take the
same time at any frame rate. A style's `transition` eases a control's
colors to those of its next state, which the `badger` and `solarized`
looks do in 0.12 seconds. See [animation](gui.md#animation).

The retained GUI is worked by the keyboard alone. Edits to text are taken
back with Control+Z and made again with Control+Y (`tb_widget_undo()`,
`tb_widget_redo()`), a run of typing at a time. A menu bar fires its
items' accelerators, so an item that shows "Ctrl+S" is chosen by that
key anywhere in its window (`tb_gui_parse_accelerator()`,
`tb_gui_invoke_accelerator()`, and the `accelerators` property to turn it
off); Alt opens the bar, alone or with a title's mnemonic; and the widget
the focus rests on shows its tooltip without a mouse.

A tool's panel of properties is made from a table. `tb_inspector()` builds
a row for each field of an object, a check button, a spin box, an entry, a
combo box, a vector field or a color button by the field's type, under
headings that fold; it follows the object as it changes
(`tb_inspector_refresh()`), writes the user's edits back, and shows a
widget's own properties the same way (`tb_inspector_show_widget()`). Its
kinds stand alone: `expander`, `vector`, `colorpicker` and `colorbutton`,
with `tb_color_parse()` and `tb_color_format()` for a color's text.
`badger/history.h` is the undo of a tool: actions taken back and made
again, grouped, merged over a gesture, with a mark for what was saved; the
inspector pushes its edits into one. See
[the inspector](gui.md#the-inspector) and
[history](collections.md#history).

A canvas widget, and a kind of a game's own, paints what a node graph and
a timeline are made of: `tb_gui_paint_circle()`, `tb_gui_paint_polyline()`
and `tb_gui_paint_curve()`, and through a view (`tb_gui_paint_set_view()`)
that zooms and pans content drawn at its own coordinates, with
`tb_gui_paint_view_bounds()` to cull by and `tb_paint_view_zoom_about()`
for the wheel.
The retained GUI shows data it does not hold. A `table` (`tb_table()`) draws
the rows of a data source, a `tb_table_source` of the application's
functions, asking only for the cells in view: its headings sort and resize
its columns, `tb_table_set_filter_text()` and `tb_table_set_filter()` leave
rows out, rows are chosen as a list box's are, and a cell is edited in
place with the source free to refuse the text. `tb_table_model` is rows of
text the engine holds, for a table with no callbacks. An `iconview`
(`tb_iconview()`) shows a source's items as pictures over labels in cells
that wrap, and drags an item out. A tree view moves its items
(`tb_treeview_move()`), lets the user drag them to another parent where it
is `reorderable`, and renames one in place (`tb_treeview_edit()`, F2), each
with a command that may refuse. A tree's and a list box's items take
colors of their own (`tb_treeview_set_item_color()`,
`tb_listbox_set_item_color()`), and a tree's a picture. See
[tables](gui.md#tables) and [icon grids](gui.md#icon-grids).
The retained GUI has a dock (`tb_dock()`): panels, each a child widget with
an id, held as tabs of groups in a tree of splits, or floating in front.
Its user drags a tab onto marks to put a panel among another's tabs, on a
side of a group, along the dock's edge, or floating; resizes splits and
floating groups; and closes panels, which are shown again where they were.
The arrangement is a workspace, written as versioned JSON by
`tb_dock_save()` and read all or nothing by `tb_dock_load()`, and
`tb_dock_keep()` keeps it in a file of the user's configuration between
runs. The Level Designer's panels are a dock's, with a Window menu. See
[docks and workspaces](gui.md#docks-and-workspaces).
The retained GUI makes a game's whole interface. A radial indicator
(`tb_radial()`) is a ring filled as far as its value, for a cooldown, over
a new arc primitive (`tb_gui_paint_arc()`). Toasts (`tb_toasts()`,
`tb_toast()`) come, stay and go by themselves. A tooltip is a card of
widgets, filled by its command for the widget it is shown for. What is
dragged is drawn as a picture, and is carried without a mouse
(`tb_widget_carry()`): it follows the focus, Accept puts it down, and Back
lets it go. An animation that waits for another of the same property no
longer replaces it, and a widget made visible takes the focus at once.
The studio's RPG Interface demo is a small game's menus, heads-up display,
inventory, skill tree, journal and conversation, by mouse, keyboard or
gamepad. See [the GUI](gui.md#radial-indicators-and-toasts) and
[the demo](demo.md#the-rpg-interface).

The studio's Level Designer is now a game engine's editor in miniature: a
scene with an outline, handles and a gizmo over it, a hierarchy of actors
that may be in one another, the GUI's inspector over each kind's fields,
an asset browser, a console, a timeline and a profiler, each a panel of
its dock; every edit undone and redone; and a level saved and opened as
JSON. See [the level designer](demo.md#the-level-designer). The GUI gained
what it found missing: timers called from the update (`tb_gui_after()`,
`tb_gui_every()`); a surface that paints over its scene
(`tb_surface_set_draw()`), places a point of the scene in the GUI
(`tb_surface_place()`), and lays widgets out over it
(`tb_surface_overlay()`); a menu item renamed
(`tb_menu_set_item_label()`); a table's rows copied
(`tb_table_copy_rows()`, Control+C); a menu's plain accelerators with the
focus in a list, a tree, a canvas or a surface
(`TB_WIDGET_CLASS_NOT_TYPED`); and Tab offered to the focus's own bindings
before it moves the focus. See
[what a tool is built with](gui.md#what-a-tool-is-built-with).

Every widget of the retained GUI says what it is. A kind declares a role
(`tb_gui_role`: a button, a text field, a list, a dialog), and
`tb_widget_accessible()` describes a widget by its role, its name (its own
text, the label before it, or one given with
`tb_widget_set_accessible_name()`), its value, its tooltip and its states.
`tb_gui_accessible_walk()` reads a window out as it is drawn. It is what a
bridge to an operating system's accessibility API will be written over.
See [accessibility](gui.md#accessibility).

A text box is now what a code editor is made of. It keeps its rows and
mends them at each edit, so a file of 5,000 lines is typed in as a line is;
an application colors ranges of it through a highlighter
(`tb_text_box_set_highlighter()`), and builds a gutter of line numbers, a
scroll bar, and Find and Replace from `tb_text_box_lines()`,
`tb_text_box_scroll()`, `tb_gui_find_text()` and `tb_widget_edit_text()`.
Tab may type spaces and Enter keep a line's indent. The space bar no longer
breaks the line in a text box, nor presses a dialog's button from an entry.
See [a text box in an editor](gui.md#a-text-box-in-an-editor).

The GUI has a file browser and file dialogs of its own. `tb_file_browser()`
shows a directory as a list or as icons, read a part an update so that
10,000 entries hold no frame up, filtered, sorted, renamed in place and
gone into; `tb_gui_file_dialog()` opens a file, saves one, or chooses a
folder, the same on every platform. See
[file browsers and file dialogs](gui.md#file-browsers-and-file-dialogs).

The studio has a Text Editor demo, a desktop application in the shape of
Notepad++: documents in tabs, C and JSON in colors, Find and Replace, the
file dialogs, and preferences that are kept. See
[the text editor](demo.md#the-text-editor).

The studio gains four tools built with the retained GUI, each a benchmark
of what the GUI makes. The Data Browser is a data management application:
100,000 records in a table that holds none of them, sorted by a heading,
searched, edited in place by each field's rule, and exported to and
imported from a file. The Graph Editor is a node graph editor the GUI has
no kind for, made from a canvas widget and a paint view: 1,000 nodes
dragged, joined by curves, zoomed, panned, selected by a band, copied and
grouped, and worked out as they are edited. The File Browser shows 10,000
entries, or any folder of the disk, as a list in columns or a grid of
icons over one list: searched, renamed in place, and dragged onto folders.
Settings is a preferences window whose pages the inspector makes from one
table of fields, each edit checked, with Defaults, Cancel and Apply, a
file they are kept in, and a look that changes when it is applied. See
[the data browser](demo.md#the-data-browser),
[the graph editor](demo.md#the-graph-editor),
[the file browser](demo.md#the-file-browser) and
[the settings window](demo.md#the-settings-window).

A command-line program stops cleanly. `badger/shutdown.h` tells a program
that Ctrl+C, a request to terminate, a hang-up, a closed console or a
session's end asked it to stop, and by which, in place of ending it where
it stands. `badger/cancel.h` adds cancellation tokens: cancelled with a
reason, asked with one atomic load, waited on, and linked to a parent;
`tb_cancel_create_for_shutdown()` makes one that a request to stop cancels.
`tb_stream_copy_with()` copies with a token and a progress function, and
says which stream failed. `badger/environment.h` reads, sets, removes and
lists environment variables as UTF-8. `tb_stream_open_standard()` opens
standard input, output and error as streams that pass bytes as they are.
`tb_path_from_string()` views a C string as a path. `badger/progress.h`
draws a progress line on a terminal, plain lines for a log, or nothing.

**Breaking:** `tb_stream_result` gains `TB_STREAM_CANCELLED` before
`TB_STREAM_OS_ERROR`, whose value moves: a `switch` over every result names
one more, and a number kept from an older build no longer means the same.

Programs that consume the library as an outside project does now have a
place, `examples/`, each built in the tree and alone against an installed
SDK, with the static library and with the shared one. `minimal_console` is
the smallest meaningful console program, and `file_transform` a file
transformation utility that puts gigabytes through in bounded memory. See
[examples](examples.md).

A running program can ask the library which version and ABI it loaded, and
whether it was built for it: `tb_runtime_check()` and the
`tb_runtime_version_*` queries in the new `badger/runtime.h`, with
`TB_VERSION_MAJOR`, `TB_VERSION_MINOR` and `TB_VERSION_PATCH` in
`badger/version.h`. The SDK now installs the engine's shader libraries in
`bin/Shaders`, and `badger_target_shaders(<target>)` copies them beside a
program that draws, from an installed SDK or from FetchContent with
`TB_BUILD_SHADERS` on; a renderer with neither a library nor a compiler
names the file it looked for. Programs built into one directory may be given
them at the same time, as a parallel build does. `docs/api-symbols.txt`
lists every exported function, so that a change to the interface is a line of
a diff. See [consuming](consuming.md).

**Breaking:** `TB_MODULE_ABI` is removed. There is one ABI version,
`TB_ABI_VERSION`, in `badger/runtime.h`, which `badger/module.h` includes.

Native modules extend every registry, and give back what they add.
`tb_module_host` lends the data model (`data`), the scenes that run
(`scenes`) and the program's commands (`commands`) beside the GUI and the
profiles. New removals: `tb_gui_unregister_class()`,
`tb_gui_unregister_look()`, `tb_data_remove_format()` and
`tb_scene_stack_remove_behavior()`, each refused while its entry is in use;
`tb_gui_class_widget_count()` says how many widgets of a kind exist.
`tb_module_registry_reload()` unloads a module and takes it again. The
`module` example is a module from outside the tree, built against the
installed SDK. See [modules](modules.md).

**Breaking:** `TB_ABI_VERSION` is 2, so build modules again. A module's
`unload` is now `bool unload(tb_module_host *host, char *error, size_t
capacity)`: return true once everything is removed, or false with a reason,
having removed nothing, where the host still uses what the module added.
`tb_module_registry_unload()` takes a third argument, a `tb_module_error *`
or NULL, and may return `TB_MODULE_BUSY`. `tb_module_registry_destroy()`
returns how many modules refused to unload. `tb_scene_result` has a new
value, `TB_SCENE_IN_USE`.

The system's clipboard. `tb_clipboard_write()`, `tb_clipboard_read()`,
`tb_clipboard_query()` and `tb_clipboard_change_count()` reach the clipboard
through a window system on Windows, macOS, X11 and Wayland; a format is a
name, with `TB_CLIPBOARD_TEXT`, `TB_CLIPBOARD_PNG` and any format of a
program's own. `tb_gui_use_system_clipboard(gui, system)` has a GUI's text
widgets copy to and paste from it, falling back to the GUI's own clipboard
when the system's cannot be used; `tb_gui_set_clipboard_functions()` gives a
GUI any clipboard as two functions. See [windows](windows.md).

**Breaking:** `tb_gui_clipboard()` and `tb_ui_clipboard()` take a non-const
pointer and return what Paste would insert, which is the given clipboard's
text once one is given: pass a non-const `tb_gui *` or `tb_ui *`.

The 2D kit. `tb_image_load()` loads an image from the file system or a VFS
in one call and says what failed and for which file; `tb_image_load_sheet()`
and `tb_image_load_grid()` load a sprite sheet with its image; a
`tb_sprite_player` plays an animation by the seconds it is given, and
`tb_canvas_draw_sprite_frame()` draws its frame by its trimming and pivot.
`badger/camera2d.h` adds a 2D camera with following, clamping, pixel
snapping and a seeded shake. `badger/collision2d.h` adds overlap, contact,
ray and sweep queries for boxes, circles, capsules and convex polygons, a
grid of tiles, a broad phase, and `tb_move_and_slide2d()`. `badger/fade.h`
adds a frame's fade and a transition. `tb_input_map_action()`,
`tb_input_map_axis()` and `tb_input_pressed()` map and read an action in two
calls, and `tb_input_recording_save()`, `_load()` and `_check()` keep a
recording in a file. An image widget takes a `path`. See
[the 2D kit](game-2d.md).

Sound, saved games and structures. `badger/audio.h` is new:
`tb_audio_open()` opens the audio system, the default device and a mixer
wired to it, and runs silent where there is no device; `tb_audio_play()`
plays a sound file by its path, decoded once into a bounded cache;
`tb_audio_play_music()` streams a track from its file, looping and
crossfading; volumes follow the settings, and a pause holds a game's
sounds. The mixer gains streams (`tb_mixer_stream_create()` and its kin),
`tb_mixer_pause()`, `tb_mixer_set_pan()`, `tb_mixer_set_pitch()` and
`tb_mixer_set_bus_paused()`. `badger/save.h` is new: a save store of named
slots written in one step with a backup and a checksum, and `tb_save_games`
over it, where a save is a document that migrates on load, with autosaves,
"continue" and writes on a worker. `badger/data.h` gains `tb_data_member`,
one table of a C structure's members, with `tb_data_struct_save_file()`,
`tb_data_struct_load_file()`, `tb_data_struct_defaults()`,
`tb_data_struct_equal()` and `tb_data_add_members()`. **Breaking:** the
inspector's `tb_inspector_field`, `tb_inspector_type` and
`tb_inspector_value` are removed; write `tb_data_member`, `tb_data_kind`
(`TB_INSPECTOR_TEXT` is `TB_DATA_KIND_STRING`, and `.type` is `.kind`) and
`tb_data_value` (a color is its `vector`), and `TB_DATA_MEMBER(type,
member)` for a row's offset and size. See [audio](audio.md),
[saves](saves.md) and [the data model](data-model.md#c-structures).

What a service needs. `badger/watch.h` watches a directory, or a tree, and
reports what changed as events read by the caller's thread;
`badger/watcher.h` reports one settled change for a burst.
`tb_settings_reload_file()` loads a settings file whole or not at all and
names what changed, and `tb_settings_watch_file()` follows the file. Jobs
can be cancelled (`tb_jobs_cancel()`, or a shared flag in `cancel_request`),
delayed and repeated (`delay_nanoseconds`, `interval_nanoseconds`), waited
for with a limit (`tb_jobs_wait_for()`, `tb_jobs_wait_all_for()`), bounded
(`pending_limit`, `tb_jobs_try_submit()`), and report how they ended
(`tb_job_outcome`, `tb_job_report()`). Log records carry fields, handlers
format as text, JSON lines or `key=value`, and a file handler rotates at a
size. `badger/system.h` reads memory, processor times, processes, the
operating system and uptime. **Breaking:** `tb_jobs_wait_for_all()` is
`tb_jobs_wait_all()`; `tb_log_write()`, `tb_log_format()` and
`tb_log_vformat()` take the call's fields (`NULL, 0` for none);
`tb_log_handler_open_file()` takes options in place of `append` (`NULL` to
add, `&(tb_log_file_options){.truncate = true}` to empty);
`tb_system_list_processors()` returns a result and gives the count through
a pointer.

Benchmarks. `tb_bench` now prints, for every case, the median and the 95th
and 99th percentiles beside the fastest run, operations a second,
allocations an operation, the processors busy and the process's peak
memory. Its default output is an aligned table; `--json` prints one record
a line, which replaces the four tab-separated fields: a script that parsed
those reads `--json` instead. `--memory` counts the bytes of every
allocation. New modules measure the platform's mutex, clock, thread, file
and virtual memory beside the system's own (`native`), the heap beside
`malloc` across sizes (`memory`), and mapped actions, the game loop, the
canvas and a layout file beside their primitives (`layers`). `--scale` runs
workloads at the library benchmarks' sizes. `tools/compare_benchmarks.py`
compares medians and 95th percentiles, reports a case only when it moved
beyond its learned noise, and writes and compares baselines
(`--write-baseline`, `--baseline`), which belong to a machine and are not
kept in the repository. No public API of the library changed.

A reference of every public function. The comments of 97 public headers now
say, for each function, what every parameter may be, what comes back, how
the call fails, and who releases what it gives and for how long it lasts,
each written from the function's source; no declaration changed.
`tools/check_api_docs.py` checks it in the suite, with a baseline of
findings per header that can only go down, and `docs/conventions.md` says
where a comment answers each question. `docs/c-cheatsheet.md` is new: every
public function on one page, by header and by task, opening with the calls
each common task takes. A change to a public header runs
`python tools/c_cheatsheet.py`, and
`python tools/check_api_docs.py --lower-baseline` when it documents a
function.

The comments of nineteen public functions in `renderer.h`, `rhi.h`,
`script.h`, `terminal.h`, `gui.h`, `module.h`, `save.h`, `sprite.h` and
`host.h` now name results, ranges and preconditions they left out: the
frame a draw must be inside, the results of `tb_script_create()`,
`tb_terminal_open()`, `tb_save_games_open()` and of staging resources for a
window, the focus properties every widget has, and every command a host
registers. No declaration and no behavior changed.

A game's menus. `badger/game_menus.h` makes a main menu, a pause menu, the
options, lists of saves to load and to save in, the prompt for a gamepad
that went, fades between screens and the sounds of moving and choosing,
from one description: `tb_game_menus_create()`, or
`tb_game_menus_create_for_app()` on the application runner. Only the GUI is
required; what a missing dependency would need is left out and reported.
Every layout (`layouts`, `tb_game_menus_set_screen_widget()`), item
(`hidden`, `tb_game_menus_custom_item`), question (`unasked`), string
(`strings`, `texts`) and choice (`callbacks`) is replaced alone. The
options menu is usable alone: `tb_options_menu_layout()` gives its screen,
`tb_options_menu_strings` its text, `back_options` is a command of its own,
and given an input its Controls tab lists a game's bindings and rebinds
them (`rebound` tells the game to save them). Changed in
`badger/options_menu.h`: `tb_options_menu_desc` has new fields, and without
an `input` the Controls tab's `bindings` and `bindings_heading` are hidden.
See [menus](menus.md).

A subsystem takes an allocator when it is made: `tb_gui_options`,
`tb_ui_options`, `tb_audio_options`, `tb_jobs_options` and
`tb_input_options` gain an `allocator` field, NULL for the heap, and what a
subsystem makes inherits it. **Breaking:** three calls change.
`tb_mixer_create(format, voices)` is now
`tb_mixer_create(format, voices, allocator)`: pass NULL for what it did.
`tb_data_registry_create()` is now `tb_data_registry_create(allocator)`:
pass NULL. A decoder's `begin` function (`tb_audio_decoder_begin_function`)
takes the facade's allocator after its source, for the decoder's state. A
scheduler's allocator must be thread-safe, and so must an audio facade's
when it is given a scheduler. An arena's chunks are still the heap's, so a
GUI's frame arena and the contents of a data document do not move yet.

A native module now gives Ruby its classes, defined in C. A program lends
its modules a registry of native libraries (`tb_module_host::ruby`,
`tb_script_libraries`) and gives its script states the same registry
(`tb_script_config::libraries`); `require("github.com/someone/weather")`
then runs that library's definitions once in the state.
`tb_script_define_class()`, `tb_script_define_error()` and the
`tb_script_call_*` and `tb_script_return_*` helpers define classes whose
methods are C functions without mruby's headers, and never jump through a
module's code. A library a living state required cannot be removed, so a
module refuses to unload until the state is destroyed. **Breaking:**
`TB_ABI_VERSION` is 3, so rebuild modules; `tb_script_result` gains
`TB_SCRIPT_DUPLICATE` and `TB_SCRIPT_IN_USE`; `tb_script_config` and
`TB_SCRIPT_CONFIG_INIT` gain `libraries`; the LoadError of a missing
`require` now names what was asked.

A project's packages are resolved by the runtime (`badger/dependencies.h`,
decision 0036), with no command line yet: the manifest's dependencies,
test-only and per-platform dependencies, libraries, engine version,
retractions and replacements; versions from git tags (`v1.2.0`, or
`audio/v1.2.0` for a package that releases alone); minimal version
selection over Ruby and native packages together, refusing two major
versions of one package and naming both dependents; `badger.lock`, which
pins every package to a commit and a checksum of its source; and a
read-only cache under `BADGER_HOME`. Sources are fetched by the developer's
own `git`. `tb_dependencies_resolve()` does all of it in one call.
**Breaking:** the `badger-project` format is version 3, which `badger new`
writes; versions 1 and 2 are read and migrated. `tb_vcs_backend` gains four
optional members.

Memory-safety faults found while documenting the headers are fixed (#720):
uses after free when an edit's callback destroyed its tree view, table or
model; out-of-bounds reads for the largest sash index and for more than 64
Vulkan command lists; offsets from NULL for bitmaps and texts with no bytes;
a data race in `tb_build_host_target`; and assertions placed after the
dereference they guard. `tb_aabb_from_points()` now takes zero points.
`tb_renderer_set_anisotropy()` takes 1, 2, 4, 8 or 16 and nothing else.

Failures that public functions swallowed are now returned (#721).
**Breaking:** `tb_rhi_submit()` and `tb_render_graph_execute()` return a
`tb_rhi_result` and give the submission's number through an out parameter;
`tb_scene_stack_push()` and `tb_scene_stack_replace()` return a
`tb_scene_result`, `TB_SCENE_TOO_LARGE` for a scene with no room for the
stack's behaviors. `tb_scene_load()` and `tb_scene_spawn()` report errors
that only the merged scene has; removing or clearing a log handler whose
last flush fails returns `TB_LOG_IO`; a refused swap chain resize keeps its
images; released clips are no longer dropped past 64; and
`tb_doc_render_json()` writes U+FFFD for text that is not UTF-8. Functions
now do what their comments say (#722): radio menu items, nine-slice
painting under a view, a palette's appearance, sliders that only clamp,
`tb_script_defines()`, a spin box's caret, and stale handles that give
false. The reference check accepts only a function's own result names in
`@return` (#740).

Scripts behave as Ruby does in more places (#457): Integer bit operations
refuse what is not an Integer; rounding an Integer to negative digits is
right; `pow` with a modulus no longer overflows; `%e`, `%f`, `%g` and
`Float#to_s` are exact, padded and signed as in Ruby; implicit `super`
passes keyword arguments; `block_given?` inside `define_method` asks the
scope the body was written in; `nil&.attr += x` is nil; `begin ... end
while` runs its body first; `"\u12"` is an error; and `$-w` is a global.

The questions the header sweep left open follow what shipped engines do
(decision 0037). **Breaking:** `tb_setting_parse()` and `tb_settings_set()`
take a final `tb_setting_error *error`, which says why a value was refused;
pass NULL for the old behavior. The host's `--set`, the runner's
`--NAME=VALUE` and a project's settings defaults print the reason. Shader
bytes a backend refuses are `TB_RHI_SYSTEM_ERROR` on every backend; Vulkan
and OpenGL used to say `TB_RHI_UNAVAILABLE`. `tb_widget_state()` no longer
reports `TB_WIDGET_DISABLED` for a widget that is only hidden; ask
`tb_widget_visible()`. A ray of direction 0 hits nothing in
`tb_ray_intersect_aabb()`, as in the other tests; `tb_mat4_look_at()`
accepts a short `up` or line of sight; `TB_SAVE_MOST_AUTOSAVES` is public; a
destroyed pane leaves no gap; and `tb_toasts_count()` counts only toasts.
`tb_renderer_create()` holds its options to the anisotropies the setting
offers (0, 1, 2, 4, 8 or 16), as `tb_renderer_set_anisotropy()` does (#754).

Files: the new `tb_fs_read_changed_file()`, the productivity layer over
`tb_fs_read_file()`, tries a changed file again while it is not found or
refused (100 ms by default, set by `tb_fs_retry_options`), and the followed
settings file reads through it (`tb_settings_watch_options.retry`). A
followed settings file that is still being written is never loaded: a retry
could meet it empty and give every setting its default. The new
`tb_watcher_is_pending()` says whether a path has changed and not settled.
`tb_file_flush()` on a handle opened only to read succeeds and does nothing
on every platform; Windows used to fail. `tb_file_size()` reports a
negative system size as `TB_FS_TOO_LARGE` on Windows too.
`tb_process_get_arguments()` and `tb_host_main()` assert on Windows, as on
POSIX, that they are given `main`'s own arguments.

Ruby follows CRuby more closely. Block parameters ending in a comma (`|a,|`)
take an Array apart while the arity stays 1. `"#@name"`, `"#$name"` and
`"#@@name"` interpolate; the style check asks for `#{@name}` instead.
Floats keep every bit of their double (`0.1 + 0.2 == 0.30000000000000004`,
and `5e-324` is no longer 0), and text is read to the nearest double.
Values are now NaN-boxed: Float arithmetic is about 20% faster, while an
Integer outside the 32-bit range is allocated, so arithmetic on such
Integers takes about twice as long. A native module that read
`mrb_value.w` reads `mrb_value.u`. Two mruby states opened on two threads at
once no longer race on shared symbol tables (#458).

Strings are held to the benchmarks of a competent string library (decision
0038, benchmark R of the scorecard). The new `badger/text_builder.h` is a
string that grows: appends, formatting and replacement in place, with
geometric growth from any allocator or an arena, terminated at every moment,
and handed over as a `tb_text` or a C string. `text.h` gains
`tb_text_split()` and `tb_text_split_next()`, which give the parts between
separators as views; `tb_text_cut()`; `tb_text_replace()`, once, `n` times
or of all (`TB_TEXT_ALL`); `tb_text_lower()` and `tb_text_upper()`; and
`tb_text_compare_ascii_case()` and `tb_text_equal_ascii_case()`. UTF-8
validation and counting take ASCII 64 bytes at a time and check other text
with SSE2 on x64 and NEON on 64-bit ARM: on an M1 Max, ASCII is validated
faster than `memchr` finds a byte, and other text about five times faster
than before. Nothing changes in what they answer. `tb_bench strings`
measures it all against the C library at 16 bytes to 1 MiB, and
`examples/text_search` is a console program built on it. Nothing breaks.

Regular expressions are held to the benchmarks of a competent regex library
(decision 0039, benchmark S of the scorecard). The new `badger/regex.h`
compiles a pattern once into an immutable `tb_regex` that threads share,
and matches with a `tb_regex_matcher` that each thread keeps and that
allocates nothing once warm. Matches are byte spans that become `tb_text`
views. The syntax is the common core of Perl, RE2 and Rust: classes,
`\d \w \s`, `\p{...}` with Unicode's categories and sixteen scripts,
greedy and lazy counted repetition, anchors, numbered and named groups,
lookahead of bounded length, and the `i`, `m`, `s` and `u` flags, with case
ignored by Unicode's simple folding. Backreferences, lookbehind, recursion,
conditionals and possessive forms are refused when a pattern is compiled,
with the offset and the reason. Matching is a Pike VM, leftmost-first,
in time linear in the text for every pattern: `(a*)*b` on a megabyte of
`a` takes as long per byte as on sixteen. `tb_regex_iterate()`,
`tb_regex_replace()` and `tb_regex_search()` are the productivity layer.
`tb_bench regex` measures it beside `memchr`, `strstr` and the system's
`regexec`, and `examples/regex_search` is a console program built on it.
The engine now carries tables from the Unicode Character Database, under
the Unicode License (NOTICE). Nothing breaks.

The primitives of a REPL are in place (decision 0040, benchmark T of the
scorecard), apart from any terminal, so that a terminal, a GUI and a test
drive them alike. `badger/edit_buffer.h` is text edited at a cursor, by
grapheme, code point, word, line and the whole, with a kill ring, undo and
redo that put back the cursor, the change since it was drawn, and a
highlighter. `badger/line_history.h` is the lines entered, with eviction,
incremental search both ways, and a file of a line an entry.
`badger/keymap.h` binds sequences of keystrokes such as `C-x C-s` to named
actions, refuses a binding that would shadow a longer one, rebinds while it
runs, and writes its own help. `badger/completion.h` finds the word at the
cursor, asks a program's sources for candidates, matches them by prefix,
ignoring case or as a subsequence, ranks them and lays them out.
`badger/edit_actions.h` joins them in an edit context and defines the
standard actions of a line editor with Emacs's keys; `badger/vt.h` writes
the VT sequences a part of the screen is drawn with. `tb_bench edit`
measures them, and `examples/mini_repl` is a REPL wired from them.

`badger repl` evaluates Ruby as it is typed, as irb does (decision 0041;
[repl](repl.md) is its guide). Each entry's value is printed with
`inspect` and its locals are kept for the next; `_` is the last value; an
open `def`, block or string goes on to a new line, as the parser says; an
error is printed with its backtrace. Tab completes locals, methods,
constants, keywords, a receiver's methods, a module's constants and the
scripts a `require` names, without running any code. The entry is colored
by Ruby's own tokenizer, the history is kept in `~/.badger/repl_history`,
and `.help`, `.keys`, `.ls`, `.history` and `.exit` are its commands. It
reads a terminal, a pipe, or keys given with `--keys`. It is a runtime API
first: `badger/ruby_repl.h` is the REPL, which a program embeds as its
console (`examples/ruby_console`), and `tb_script_session_*` in
`badger/script.h` is the primitive under it, evaluating entries with their
locals kept and reading them without running them. `tb_bench repl`
measures it. Nothing breaks.

Ctrl+C now stops an entry that runs, as irb's does: the entry raises
`Interrupt` where it is, its backtrace is printed, and the REPL goes on
with its locals. `tb_script_interrupt()` is the primitive: it asks the Ruby
running in a state to stop, from any thread or a signal's handler, at its
next loop's turn or block or method entry, at no measurable cost.
`Interrupt` is an `Exception` and no `StandardError`, so
`rescue => error` lets it through. A window's keys and text are now made
the keystrokes a keymap takes (`badger/window_keys.h`), once a press, with
Alt as Meta or as typing and AltGr typing its character, so that a GUI is
driven by the same keymaps and edit actions as a terminal. Nothing breaks.

The Ruby REPL now runs in a window too: `badger/ruby_repl_view.h` is a
widget a program places in its own GUI, a transcript over an input. The
input is the REPL's, with its keys, completion listed under it, Ctrl+R and a
paste taken whole; the transcript is a read-only text box, colored by
Ruby's tokens and what the REPL wrote, kept to its end as output comes.
Entries run on a thread of the view's own, so the window goes on while one
runs, Ctrl+C interrupts it, keys typed meanwhile wait for it, and `gets`
reads a line typed into the input. `examples/ruby_desktop` is a desktop
application of one. Beneath it, the REPL gives what it writes of its own to
an output function a styled run at a time (`tb_ruby_repl_options.output`),
`tb_widget_put_text()` puts the program's text in a text box, read-only or
not, laying out only the lines it touches, and a kind of widget takes Tab
with `TB_WIDGET_CLASS_TAKES_TAB`. One behavior changes:
`tb_ruby_repl_submit()` no longer clears an interrupt asked for before it
began, which now stops the entry as it begins, so that a Ctrl+C sent while
an entry is handed to another thread is not lost; a program that interrupts
a REPL from another thread calls `tb_script_interrupt_clear()` before it
hands over the next entry, as `badger repl` and the view do.

The studio now takes native plugins, and its first is the Ruby REPL in a
window: `badger repl --gui` opens it, and the home screen shows it in a new
Plugins row. A native plugin is written in C as a static library under
`plugins/`, which the build finds and links into `badger` with no list to
edit. It is described by a `tb_host_plugin` (`badger/host.h`): the ABI it
was built for, its name, version and title, what it reads and writes, and a
host scene with the usual lifecycle. The host refuses to start with a
plugin of another ABI, one missing a field, or a name another scene has,
and says which. `badger plugins` lists them, and `badger studio --plugin
NAME` opens one by itself. A plugin is a tool, so it is not paused when its
window loses the focus (`tb_host_entry.tool`). A native plugin is replaced
by building the host again; Ruby is what reloads while it runs (decision
0042, [plugins](plugins.md)). Nothing breaks.

The studio is now drawn by the look the player chooses, in the engine's
embedded fonts: Badger, the engine's own after Apple's interfaces;
Solarized; or Classic; each light or dark, from a new Interface tab of the
options. The home screen, the pause menu, the options, the load's progress
and every plugin follow the choice as it is made, so the studio looks the
same wherever it is, and its old bronze-and-gold theme is gone (decision
0043). Behind the home screen the look's window color is shown exactly,
and a menu over a plugin dims it. A plugin gets the studio's GUI in three
calls, `tb_host_context_create_gui()`, `tb_host_context_draw_gui()` and
`tb_host_context_destroy_gui()` ([plugins](plugins.md#its-gui)), and any
program follows the look settings with `tb_gui_follow_look_settings()`,
which the application runner now calls; it no longer makes the look again
every frame when the settings name one its GUI lacks. Nothing breaks.

The ground behind a GUI is now its look's color exactly, in the studio and
in every program `tb_app_run()` opens: Solarized Dark's #002b36 had shown as
about #006474, since a frame's clear color is a color of the scene and is
tone mapped as the sky is. `tb_renderer_display_clear()` gives the clear
that shows as a color named, and the runner and the studio clear with it;
the studio no longer paints its ground. The developer kit's inspector now
follows the player's look too, its colors from `tb_gui_engine_look()`, which
gives the engine's own looks with no GUI. Nothing breaks: a clear passed to
`tb_app_set_clear()` or `tb_renderer_begin_frame()` means what it did.

The line editor is now built on these, and edits entries of several lines,
draws a highlighter's colors, searches forward with Ctrl+S, undoes with
Ctrl+_, and takes a keymap, a history and a completion of the caller's. This
breaks its history and completion functions, which are replaced by the
primitives:

| Was | Write instead |
| --- | --- |
| `tb_line_editor_add_history(editor, line)` | Nothing: an entry taken is added; or `tb_line_history_add(tb_line_editor_history(editor), text, time)` with `manual_history` |
| `tb_line_editor_history_count()`, `tb_line_editor_history_line()` | `tb_line_history_count()`, `tb_line_history_at()` on `tb_line_editor_history(editor)` |
| `tb_line_editor_clear_history()` | `tb_line_history_clear()` |
| `tb_line_editor_load_history()`, `tb_line_editor_save_history()` | `tb_line_history_load_file()`, `tb_line_history_save_file()`; the file now escapes `\`, line feeds and carriage returns |
| The options' `complete` and `complete_context`, `tb_line_completions_add()` | A `tb_completion_source` added to `tb_line_editor_completion(editor)`, which calls `tb_completion_add()` |
| `tb_line_completions_replace_from()` | `tb_completion_set_start()` |

The options menu no longer offers a choice of upscaler: DLSS, FSR, XeSS and
MetalFX were listed, and every one of them drew with the engine's own. The
row returns with the first vendor's upscaler, listing what the machine has.
The upscaler's quality stays. A settings file that names one still loads.

A file in a package or a ZIP archive now knows its size when it is opened,
compressed or not. Sprite sheets, GUI layouts, input files and scenes ask for
it before they read, so none of them loaded from a compressed pack; they do
now, as they do from a directory.

The engine reads 3D models. `tb_model_load()` (`badger/model.h`) reads a glTF
2.0 file, text or binary, from a directory, a pack or memory, into its
meshes, materials, images, nodes, skins and animations, as plain data; its
animations are clips that play on a skeleton of its nodes
([models](media.md#models)). A clip's channel may now follow a cubic spline,
`TB_ANIM_CUBIC`, as glTF's do.

A model file is loaded and drawn in two calls: `tb_render_model_load()` and
`tb_renderer_draw_model()` (`badger/render_model.h`), posed by its own clips
([drawing models](renderer.md#models)). Materials gain an occlusion texture,
an emissive color and texture, an alpha cutoff, a second side, and an offset
of their texture coordinates; start a description from `TB_MATERIAL_DESC_INIT`,
whose defaults draw as before. A mesh scaled more one way than another is now
lit by the right normals, and one a transform mirrors shows its front.

On OpenGL and Metal, a shader's index of a matrix, `Model[1]`, now names its
row, as HLSL's does, and a matrix made of vectors is made of rows; both took
columns. Writing part of a matrix is refused on those backends. A pixel shader
may ask there which face it is of, by `SV_IsFrontFace`.

Radiance HDR files, photographs of light, are read by `badger/hdr.h`, and
`tb_sky_load()` makes a sky of one in a call: a cube map that keeps light past
white, and the sun, taken out of the picture, as a directional light
([images of light](media.md#images-of-light)). Textures of light are made
with the content `TB_TEXTURE_LIGHT`.

JPEG files are read wherever images are, baseline and progressive
([JPEG files](media.md#jpeg-files)): by the bitmaps, the canvas, the GUI and
models.

What moves stays sharp under temporal anti-aliasing: `tb_renderer_set_object()`
names the object that the draws after it are of, and each of its pixels is then
followed from where it was in the last frame, skinned meshes' too
([resolution and anti-aliasing](renderer.md#resolution-and-anti-aliasing)).

The sun casts shadows, by cascaded shadow maps ([lighting](renderer.md#lighting)):
the brightest directional light whose new `casts_shadow` is set, as
`TB_LIGHT_INIT` sets it. `tb_renderer_quality` gains `shadow_size` and
`shadow_distance`, which `graphics.shadow_quality` now sets, and the new
`graphics.shadows` turns off; a quality or a light written without its `_INIT`
macro has none. On OpenGL and Metal, a pixel shader may give no color and only
discard, and on Apple's OpenGL a pipeline may have no pixel shader.

The shader compiler knows HLSL's ray tracing constants (`RAY_FLAG_NONE`,
`COMMITTED_TRIANGLE_HIT` and the rest), with DXC's values. A shader that
defines one of them as a macro still compiles; one that declares it as a
global of its own no longer does, as in DXC.

The GPU's work is timed: `tb_render_graph_timings()` says how long each pass of
the last finished frame took, and `tb_rhi_cmd_timestamp()` writes the GPU's
clock from a command list ([how long passes take](render-graph.md#how-long-passes-take)).
D3D12 alone has them today. The inspector over the demos (F1) shows them.

The studio's new demo, `badger --demo courtyard`, compares the levels of
shadows and upscaling at 4K, with what each pass costs the GPU
([the courtyard demo](demo.md#the-courtyard-demo)). `tb_sky_load()` can turn a
photographed sky about up, so that its sun shines where a scene wants it.

A renderer takes upscalers beside its own: `badger/upscaler.h` describes one,
`tb_renderer_add_upscaler()` gives it, and `tb_renderer_quality` names it by its
new `upscaler` and `upscaler_mode`
([other upscalers](renderer.md#other-upscalers)). `badger/rhi_native.h` gives
D3D12's own objects behind the RHI's
([the graphics API's own objects](rhi.md#the-graphics-apis-own-objects)).

DLSS Super Resolution draws the output's frame from a smaller one on a GeForce
RTX: `tb_upscaler_dlss()`, or `graphics.upscaler=dlss`
([NVIDIA DLSS](renderer.md#nvidia-dlss)). NVIDIA's libraries are not part of the
engine: `tools/fetch_streamline.py` fetches them, they are loaded while the
program runs, and without them the engine's own upscaler draws and says why. The
courtyard demo turns it on and off with D.

Rays are traced on D3D12: `badger/rhi_rays.h` makes and builds acceleration
structures, which shaders find by index and trace through with `RayQuery`
([acceleration structures](rhi.md#acceleration-structures)). A device says it
has them by `TB_RHI_FEATURE_RAY_QUERY`. `TB_RHI_STATE_GEOMETRY` is the state of
vertices and indices that draws, shaders and builds all read. A scene is built
of one instance or more, since not every device survives the build of none:
where there is nothing to trace, place one with a `mask` of 0.

The hybrid lighting mode traces rays on D3D12: the lights' shadows, reflections
of the scene, and the light that bounces between surfaces, each denoised and
each turned on by itself, by `ray_shadows`, `ray_reflections` and `ray_bounce`
of `tb_renderer_quality`, or by `graphics.lighting=hybrid` and the new
`graphics.ray_traced_*` settings ([ray tracing](renderer.md#ray-tracing)).
`tb_renderer_capabilities` says whether a device can, and why not. `tb_light`
gains `source_radius` and `source_angle`, the size of a light, which soften its
traced shadows; a light written without `TB_LIGHT_INIT` has the sharpest.
`tb_rhi_ray_instance` gains `cut_out`. A line of a shader manifest may name the
one backend its shader is for, as `@d3d12`. The courtyard demo turns rays on
and off with R.

Path tracing draws in real time on D3D12: `path_tracing` of
`tb_renderer_quality`, or `graphics.lighting=path_tracing`, which until now drew
as `hybrid`. Reflections and bounced light are followed from surface to surface
([ray tracing](renderer.md#ray-tracing)). It is the courtyard demo's "ultra"
level of ray tracing.

DLSS Ray Reconstruction denoises what rays trace, where DLSS runs
([NVIDIA DLSS](renderer.md#nvidia-dlss)); `ray_reconstruction` of
`tb_renderer_quality`, or `graphics.ray_reconstruction`, turns it off. An
upscaler of a program's own can do the same: a `tb_upscaler` whose new
`denoises` says so is given frames that are `noisy`, with what each surface is.
Run `tools/fetch_streamline.py` again for its two libraries. The courtyard demo
turns it on and off with N.

The courtyard demo compares two sets of levels with C, and measures ray tracing
and DLSS at every level with M: a picture of each and a table of what the GPU
took, in `courtyard-results`
([The courtyard demo](demo.md#the-courtyard-demo)).

Frames show newer input: with low latency on, a frame begins when the GPU is
about to be free for it, on any GPU ([low latency](renderer.md#low-latency)).
`graphics.low_latency` is now `on` by default, and was read by nothing before. A
program with its own renderer calls `tb_renderer_set_latency()`, and
`tb_renderer_wait_for_input()` before it reads its input; the game loop has a new
`begin` callback for it, first of `tb_game_loop_callbacks`: initialize that
structure by its fields' names. `tb_renderer_latency_status_of()` says how long a
frame takes from its input, which the courtyard demo shows. A vendor's library
takes the pacing's place as a `tb_latency_reducer` (`badger/latency.h`).

NVIDIA Reflex paces frames on a GeForce through D3D12, in the engine's place,
where its libraries are: `tb_latency_reflex()`, or `graphics.low_latency`
([NVIDIA Reflex](renderer.md#nvidia-reflex)). Run `tools/fetch_streamline.py`
again for them. `tb_upscaler_frame` has a new `frame`, the frame's number, which
a program that calls DLSS without the engine's renderer must fill in with one
more for each frame.

Renderers can show generated frames between those they render, by a generator
they are given: `badger/frame_generator.h` and `tb_renderer_set_frame_generation()`
([frame generation](renderer.md#frame-generation)). The setting
`graphics.frame_generation` was a boolean that nothing read, and is now `off`,
`2x`, `3x`, `4x`, `5x`, `6x` or `auto`: write `2x` for `true`.

NVIDIA DLSS Frame Generation shows a frame between each two rendered on a GeForce
RTX 40, and more on newer ones, through D3D12: `tb_frame_generator_dlss()`, or
`graphics.frame_generation`
([NVIDIA DLSS Frame Generation](renderer.md#nvidia-dlss-frame-generation)). Run
`tools/fetch_streamline.py` again for its two libraries. A frame generator's
`most` is now given the window's size, and answers 0 for one too small: a
generator of your own takes two more parameters. A `tb_rhi_swap_chain_hook` has a
new `make`, called with what makes a swap chain before one is made; leave it
`NULL` where you have no use for it.

The courtyard demo turns frame generation on and off with G and goes through the
low latency modes with L. Its panel says how many frames a second are rendered
and how many are shown.

Frames can be shown in high dynamic range on D3D12, on a display in its HDR mode:
`display.hdr`, which nothing read before, or `tb_renderer_set_hdr_output()`
([high dynamic range](renderer.md#high-dynamic-range)), with `display.hdr_white`
and `display.hdr_peak` for its levels. It is on the options menu's Graphics tab
where the display shows it, and on O in the courtyard demo. Under it, a
`tb_rhi_swap_chain_desc` has a `color_space`, and `tb_rhi_display_of()` tells of a
window's display.

The options menu has ray tracing, the upscaler, frame generation and low latency
on its Graphics tab, and offers only what can run on the player's machine
([what the machine can do](menus.md#what-the-machine-can-do)). A layout file of
your own that has an `upscaler` list binds it to `upscaler_position`, a second
variable, in place of `upscaler`. `tb_renderer_latency_reducer_available()` and
`tb_renderer_frame_generation_most()` answer the same for a menu of your own.

Materials can be seen through: `blended` of `tb_material_desc`, by the base
color's alpha ([what is seen through](renderer.md#what-is-seen-through)). They
are lit as solid ones are, and drawn over them from the farthest to the nearest.
A model's materials that glTF marks `BLEND` are drawn so, where they were cut
out at one half: a model that relied on that sets `blended` to false and
`alpha_cutoff` to 0.5 in the options' `material` function.

Glass and water: `transmission`, `index_of_refraction`, `thickness` and
`attenuation_color` of `tb_material_desc` bend, blur and tint what is seen
through a material, and glTF's `KHR_materials_transmission`,
`KHR_materials_ior` and `KHR_materials_volume` are read into them. A material
has a second layer of normals, `detail_normal`, and `tb_material_set_offsets()`
moves its textures, for water that flows. The courtyard demo has a pool and
three pieces of glass.

With ray traced shadows, every light that casts shadows has them, where only
the first four had ([many shadowed lights](renderer.md#many-shadowed-lights)):
a light past them that should cast none sets `casts_shadow` to false. The
courtyard demo has eight lamps, where it had three.

In the hybrid mode, glass, water and blended surfaces reflect the scene, where
they reflected the sky alone, and every light's shadow falls on them, where only
the sun's did ([what is seen through](renderer.md#what-is-seen-through)).

The engine's own upscaler, which every backend has, is much sharper, above all in
motion. It fills in what was just uncovered at once, keeps detail thinner than a
pixel, and leaves less of a trail. It takes a program nothing to have it; frames
upscaled look different, so golden images of them are taken again. It keeps a
second texture of the output's size, and costs more of the GPU's time than before.

The Vulkan backend times the GPU, as D3D12's does: it has
`TB_RHI_FEATURE_TIMESTAMPS`, and the render graph gives each pass's time.

`graphics.sharpening` sharpens the scene, by `tb_renderer_quality::sharpening`,
where temporal anti-aliasing or an upscaler softened it. It is half by default for
a program that draws by the engine's settings, and 0 in
`TB_RENDERER_QUALITY_INIT`.

`graphics.dynamic_resolution` holds a frame rate by drawing the scene smaller
while the GPU is too slow for it, by `tb_renderer_quality::target_frame_rate` and
`lowest_render_scale` ([dynamic resolution](renderer.md#resolution-and-anti-aliasing)).
It works on D3D12 and Vulkan, which time the GPU, and
`tb_renderer_capabilities::dynamic_resolution` says whether it can.

`TB_ABI_VERSION` is 4, so rebuild modules and programs that link the shared
library: structures of the renderer, the engine's settings, materials and
animations have new fields. A module built for 3 is refused, with the reason.

`graphics.upscaler` is `auto` by default: a vendor's upscaler where one runs, and
the engine's own elsewhere. The options menu names the one it takes.
`TB_UPSCALER_AUTOMATIC` asks a renderer for the same, and
`tb_renderer_upscaler_automatic()` says which it would be. **Breaking:** the choices
of the setting are numbered from `auto`, so code that sets it by index, and a layout
of the options menu that lists the upscalers, take `Automatic` as the first.

Graphics presets (`badger/graphics_presets.h`) are one choice between frame rate
and picture: performance holds 60 frames a second, balanced 40, and quality 30,
each at the nearest rate the display shows evenly. The options menu offers them as
the profile, and calls settings that are none of them custom. A game replaces them
with its own. `graphics.lowest_render_scale` is the least dynamic resolution goes
down to, and `tb_gui_find_setting_var()` finds the variable bound to a setting. A
layout of the options menu gains the row by a list and a variable named `preset`
([menus](menus.md#graphics-presets)).

The courtyard demo has a fair, on F: 112 lanterns, 48 visitors, hills beyond the
wall and more glass, a load to measure the renderer with. V draws it by the
settings of the options menu, its Profile among them.

A pixel is lit by the lights that may reach it, and no longer by every light of the
frame, so many lights of short range cost little: on a Steam Deck a scene of 121
takes less than half as long, and is the same picture
([lights](renderer.md#lighting)). The performance preset shades up to 64 lights,
where it shaded 16, and the balanced one 256, where it shaded 64. Shaders for Metal and OpenGL may use `log2` and `firstbitlow`.

On macOS, Metal is told of a frame's resources once a pass, where it was told of
them all at every draw, and the CPU prepares a frame while the GPU draws the one
before, as on the other backends. A frame of many draws is several times faster: on
an M1 Max the courtyard's fair takes 8 ms at the lowest quality, where it took 50.

Corners, and the ground under what stands on it, are darker, as less of the sky's
light reaches them: ambient occlusion, on every backend and without ray tracing
([ambient occlusion](renderer.md#ambient-occlusion)).
`graphics.directional_occlusion_quality` sets it, and `low` turns it off, as do 0
`occlusion_slices` in a `tb_renderer_quality`. The courtyard demo turns it on and off
on A.

Smooth surfaces reflect what is on the screen, and not the sky alone, on every backend
and without ray tracing ([reflections of the screen](renderer.md#reflections-of-the-screen)).
`graphics.reflection_quality` sets how finely, and `low` has none, as do 0
`reflection_steps` in a `tb_renderer_quality`. The courtyard demo turns them on and off
on E.

A sky's cube map now lights a scene by what each surface faces: the renderer filters
it once, for the light that arrives and for reflections at each roughness, where both
were read from its averaged mip levels ([lighting](renderer.md#lighting)). A cube map of
`tb_texture_from_rhi()` that its caller draws again is set again with
`tb_renderer_set_sky()`. On OpenGL, cube maps no longer show the edges of their
faces.

`tb_renderer_set_exposure()` shows a scene brighter or darker by a number of stops, and,
where `automatic` is set, finds the exposure from the scene and follows it as a camera
does ([exposure](renderer.md#exposure)). Both are off until asked for. The courtyard
demo has it on, and X turns it on and off.

`tb_renderer_check_device()` takes a frame for the same when it is off by no more than a
GPU's rounding, one step of a channel for each hundred thousand pixels, where it asked
for it to be equal.

Vulkan traces rays, on Windows and Linux, the Steam Deck's GPU included: the hybrid and
path tracing lighting modes run there as they do on D3D12
([ray tracing](renderer.md#ray-tracing)), and `badger/rhi_rays.h` has its acceleration
structures. The shader compiler writes `RayQuery` for Vulkan.

A shader manifest keeps a shader to several backends, as `@d3d12,vulkan`. So
`tb_shader_manifest_entry` has `backends` and `backend_count` in place of `backend`;
instead of comparing that, ask `tb_shader_manifest_entry_is_for()`.

The quality preset draws with the hybrid lighting where rays can be traced, and holds 30
frames a second with it on the Steam Deck ([presets](settings.md#graphics)). The other
two set the raster lighting. So a preset now sets `graphics.lighting`, and
`TB_GRAPHICS_PRESET_VALUES` is two more. A game's own table of presets says so by the new
members `ray_tracing` and `ray_spacing` of `tb_graphics_preset`; left out, a preset draws
without rays, where before it left the lighting as the player had it.

`ray_spacing` of `tb_renderer_quality`, or `graphics.ray_spacing`, at 2 traces bounced
light and the lesser lights' shadows for one pixel of four
([rays that pixels share](renderer.md#shared-rays)).

Rays cost less without a visible change: a skinned mesh's acceleration structure is
fitted to its new vertices and not built each frame, and what is seen through traces a
shadow only for a light that would be seen on it.

The studio begins with the balanced preset on an integrated GPU, a Steam Deck's among
them, until its user chooses. A game does with `tb_app_desc::device_preset`, or by
`tb_graphics_preset_for_device()` and `tb_graphics_preset_begin()`
([presets](settings.md#graphics)). `tb_rhi_device_info` says whether a GPU is
`integrated`.

Vulkan shows high dynamic range, on Windows and Linux, the Steam Deck included, where
the display is in such a mode ([high dynamic range](renderer.md#high-dynamic-range)).

The Metal backend times the GPU, on Apple's own: it has `TB_RHI_FEATURE_TIMESTAMPS`, so
`graphics.dynamic_resolution` and the graphics presets hold their frame rates on a Mac,
and the render graph gives each pass's time.

On Metal, a program may record more than 64 command lists before it submits any. The 65th
waited forever.

Frames are paced evenly on macOS: `tb_platform_wait_until()`, and with it a game's frame
limit, woke up to some 3 ms late there, because the system gathers timers.

The performance and balanced presets look better, in time they left unused: performance has
every quality group at medium and balanced at high, and both draw the scene at the output's
size where the GPU has time for it. A game that wants them as they were gives its options
menu a table of its own.

Apple's MetalFX upscales on a Mac where `graphics.upscaler=metalfx` asks for it
([MetalFX](renderer.md#apple-metalfx)); a renderer of a program's own is given
`tb_upscaler_metalfx()`. `auto` leaves a Mac to the engine's own upscaler, as it does for
any whose new member `by_name_only` is set. `badger/rhi_native.h` gives Metal's own
objects.

The studio begins with the quality preset on a Mac, and so does a game that asks for its
device's (`tb_app_desc::device_preset`).

Metal traces rays: `badger/rhi_rays.h`, a shader's `RayQuery`, and the hybrid and path
tracing modes run on an Apple GPU with macOS 14 ([ray tracing](renderer.md#ray-tracing)).
`tb_rhi_device_info::rays_in_shaders` says of a GPU that it has no hardware for them, as a
Mac's has none before the M3. The graphics presets draw without rays there, so
`tb_graphics_preset_values()`, `_apply()`, `_begin()` and `_current()` take the device's
information after the settings: give `&info` of `tb_rhi_device_info_of()`, or NULL for a
device that does all a preset asks.

`TB_RHI_RAY_INSTANCE_BYTES` is 72, the most an instance takes, and how many it does take is
the backend's own. Instances are read one after another only where one call of
`tb_rhi_ray_instances_write()` wrote them.

`tb_rhi_ray_instance::counter_clockwise` was taken the wrong way round on every backend: a
ray that culls by the winding, or asks for a triangle's front, saw the engine's meshes
inside out. It means what it says now. A program that set it to the contrary to be right
sets it as its triangles are wound.

A shader for Metal or OpenGL may call `Load2`, `Load3` and `Load4` of a byte buffer, `frac`,
`step`, `ceil`, `trunc`, `distance`, `log`, `transpose` and the functions of angles, and may
have arrays and matrices that are not square in its functions; and for Metal `Store2`,
`Store3`, `Store4`, `asfloat`, `asint` and `asuint`.

Direct3D 11 and OpenGL time the GPU: they have `TB_RHI_FEATURE_TIMESTAMPS`, so
`graphics.dynamic_resolution` and the graphics presets hold their frame rates there, and
the render graph gives each pass's time. Apple's OpenGL has no clock to read; Metal does.

OpenGL draws a heavy scene several times faster: it no longer waits for the GPU at the end
of each submission, nor sets again what is set. A command the driver refuses is named in
the log only with validation on; without it, the log names the submission.

Direct3D 11 shows high dynamic range, as Direct3D 12 does, on a display in its HDR mode.

The shader compiler writes C: `TB_SHADER_TARGET_C` gives a vertex or a pixel shader as a
portable C function that runs it for four pixels or vertices at once, for the software
renderer to be built with, and `badger-shaderc --backend software --sources` writes a
manifest's shaders as C files
([compiling for the software renderer](shaders.md#compiling-for-the-software-renderer)).

The engine draws with no GPU: `graphics.renderer` takes `software`, on every platform, and
`auto` comes to it where nothing else can draw. It draws with the engine's own shaders,
lit scenes, text and interfaces alike
([the software renderer](rhi.md#the-software-renderer)). An export carries
`Shaders/software.tbsl` for it. It begins with the performance preset, and every preset
asks a third of its rate of it: 20, 13 or 10 frames a second.

A scene of many meshes costs the processor less, with nothing to change in a game: draws of
one mesh in one material go out as one call, and the camera and each light draw only what
they see ([how it draws](renderer.md#how-it-draws)). 10,000 meshes, most of them alike, take
between a third and a fifth of the time they did.

Meshes can have [levels of detail](renderer.md#levels-of-detail), and a model's do unless
`tb_render_model_options::full_meshes` is set: far away, fewer triangles are drawn, no more
than a pixel off. `graphics.geometry_quality`, which did nothing, says how many pixels.
`badger/mesh_levels.h` makes the levels of any mesh, and `tb_mesh_create_levels()` a mesh of
them. A model takes a little longer to load. The shapes that go round, of
`tb_mesh_generate()`, now end exactly where they begin.

Textures can be [compressed](renderer.md#materials), to a quarter of their memory, and a
model's are unless `tb_render_model_options::plain_textures` is set. Compressing takes time
while a model loads: give `tb_render_model_options::jobs` a job system to do it on every
thread. A normal map's blue is no longer read, since red and green say all of a normal's
direction. A map made to rely on its blue, with normals not of unit length, looks different: make them
of unit length. `badger/block_compression.h` compresses images by itself.

Depth of field: `tb_picture::aperture` and `tb_picture::focus` open a lens so wide, in
millimeters, and focus it so far away, in meters; what is nearer and farther is out of focus,
on every backend ([depth of field](renderer.md#depth-of-field)). `graphics.depth_of_field`,
which did nothing, turns it off, and `graphics.shading_quality` says how finely it is drawn.

Motion blur: `tb_picture::shutter` says for how many seconds a camera's shutter is open, and
what moves is drawn along its way for that long, at any frame rate and on every backend
([motion blur](renderer.md#motion-blur)). `TB_PICTURE_FILM_INIT` has a little of it.
`graphics.motion_blur`, which did nothing, says how finely, or `off`, and is `medium` unless
a player says otherwise. `tb_renderer_set_frame_seconds()` is for a program that draws
frames at a pace of its own.

Marks on surfaces: `badger/decals.h` projects a material on what a scene is made of, for
bullet holes, blood, footprints, puddles and signs, lit as the surface is, on every backend
([decals](renderer.md#decals)). `tb_renderer_draw_decal()` draws one, `tb_decal_on()` lays
it on a surface, and a `tb_decals` keeps marks that fade and make room for new ones. What
should wear none sets `tb_material_desc::no_decals`, which a model with a skin or clips has
from the start. `graphics.decal_quality`, which did nothing, says how small one is still
drawn, by `tb_renderer_quality::decal_pixels`. The `courtyard` demo has them on the key Z.

A shader's `SampleGrad` compiles for OpenGL, Metal and the software renderer too.

Smoke, fire, sparks and dust: `badger/particles.h` draws particles on every backend, lit by
the scene's lights and shadows, soft where they meet a surface and behind its fog
([particles](renderer.md#particles)). A `tb_particles` is an effect that gives birth to them
and moves them, with four ready to use, and `tb_renderer_draw_particles()` draws those a
program moves itself. The `courtyard` demo has a brazier, on the key I.

A demo's files are copied beside `badger` again when one of them changes.

A scene has fog: `tb_renderer_set_fog()` in the new `badger/fog.h` thickens the air with
distance and thins it with height, on every backend, and lights show in it as beams that
stop at what is in their way ([fog](renderer.md#fog)). `TB_FOG_MIST_INIT` is a mist ready to
use, and `tb_fog_mix()` goes from one fog to another. The setting
`graphics.volumetric_quality`, which did nothing, says how finely lights show in it;
`tb_renderer_quality` has `fog_slices` for it, which a quality written out without
`TB_RENDERER_QUALITY_INIT` leaves at none.

Water, glass and smooth blended materials reflect what is on the screen without ray
tracing, as solid surfaces do ([reflections of the screen](renderer.md#reflections-of-the-screen)),
where `tb_renderer_quality::reflection_steps` asks for it.

Point and spot lights cast shadows without ray tracing, on every backend that casts the
sun's ([lighting](renderer.md#lighting)): the largest in the view, as many as
`graphics.shadow_quality` allows, each map drawn again only when something in it moves.
`tb_renderer_quality` gains `light_shadows` and `light_shadow_size`; a quality written out
without `TB_RENDERER_QUALITY_INIT` has none. What is within a light's `source_radius`
casts no shadow from it, so a light inside a lamp's glass needs the glass's radius. A light
that should cast none sets `casts_shadow` to false.

A game grades its picture: `tb_picture` (`badger/picture.h`) has a temperature, a tint,
contrast, saturation, tints of the shadows and the highlights, a vignette, film grain and
chromatic aberration, on every backend and in high dynamic range, and `tb_picture_mix()`
goes from one picture to another ([the picture](renderer.md#the-picture)).
`TB_PICTURE_FILM_INIT` is one ready to use. The settings `graphics.film_grain` and
`graphics.chromatic_aberration`, which did nothing, now do what they say;
`tb_renderer_quality` has a member for each, which a quality written out without
`TB_RENDERER_QUALITY_INIT` leaves off.

What is bright glows: `tb_renderer_set_picture()` in `badger/picture.h` gives a scene bloom,
as much and as wide as it asks for, on every backend, and `graphics.bloom` lets a player
turn it off ([bloom](renderer.md#bloom)). `tb_renderer_quality` has a member `bloom` for it:
a quality written out without `TB_RENDERER_QUALITY_INIT` has none.

A window shows an image that the processor drew, with no graphics API:
`tb_window_present_pixels()` in `badger/window.h`, on Windows, X11, Wayland and
macOS.

Frames are shown in high dynamic range on Metal too, on a Mac whose display goes past
white, as a MacBook Pro's does ([high dynamic range](renderer.md#high-dynamic-range)).

A program can be one file: `badger_target_files()` in CMake packs its data and the engine's
shader libraries and links them into it, and `tb_app_desc::archive` reads them as files
beside the executable ([a program that is one file](consuming.md#a-program-that-is-one-file)).
The SDK carries the tool that packs them, `badger-pack`.

The studio has a map to walk through: `badger studio --demo=foundry`, corridors and halls
over lava, lit by lamps, with fog, shadows, water, glass, embers and marks, on every backend
([the foundry demo](demo.md#the-foundry-demo)).

The foundry is also a program of its own, one executable that needs nothing beside it:
`foundry`, a project in C that `badger package` releases
([a program of one file](releasing.md#a-program-of-one-file)). A game of one scene has the
same `main`: `tb_host_play()` in `badger/host.h`, with the host's pause and options, and the
scene's files inside the program or beside it. `tb_host_options` has `archive` and `title`
for a program that runs the host itself. `tb_process_is_discarded()` says whether what a
program writes is lost, as when it is started from a desktop.

`--navigate` given with `--demo` no longer loses its first action while the scene loads.

Every graphics setting of a game's options does what it says. `display.brightness` is of all
that is shown, on every backend and in high dynamic range ([brightness](renderer.md#brightness));
`graphics.texture_quality` is the most texels a side of the textures made from then on;
`graphics.particle_quality` is the part of an effect's particles that are drawn; and
`graphics.water_quality` is how finely water and glass reflect the screen. They are the members
`brightness`, `texture_side`, `particle_share` and `seen_through_steps` of `tb_renderer_quality`.
A quality written out without `TB_RENDERER_QUALITY_INIT` has no reflections in what is seen
through until it sets `seen_through_steps`, which was `reflection_steps` before.

A demo drawn on a fixed clock (`--card`) blurs motion and adapts its exposure by that clock, so
that a capture is the same on a fast machine and on a slow one. An automatic exposure goes by
`tb_renderer_set_frame_seconds()`, as motion blur does.

`graphics.anti_aliasing` no longer has `fxaa`, which did nothing: it is `off` or `taa`.

The SDK carries the unit test framework this project tests itself with, for a project's own
tests: `badger/test.h`, the library `TenaciousBadger::badger_test`, and
`badger_add_test_executable()`, which finds a project's cases and gives them to CTest
([testing your program](consuming.md#testing-your-program)).

`badger new` makes projects in C, and does so unless it is told otherwise: a game, or with
`--type tool` a command-line tool, that builds, runs and passes its first tests with CMake, a
C compiler and an installed badger ([a project in C](projects.md)). **What changed:** a tool in
Ruby, which `badger new` made before, is `badger new --language ruby`. A project's `project.json`
is of version 4 and names its `language`; an older file is read as a project in Ruby. Every new
project has a `.gitattributes`. A version-control backend names that file in
`tb_vcs_backend.attributes_file`.

`badger_project()`, in the SDK's CMake package, builds such a project from its `project.json`:
it finds its sources, its tests and its data. `badger_target_files()` takes `EMPTY`, for an
archive that may have nothing in it yet, and `badger-pack` writes one when it is given no files.

`badger build`, `badger run` and `badger test` serve a project in C
([building, running and testing it](projects.md#building-running-and-testing-it)). `build` writes
the path of the program it built, `run` builds before it runs, and `test` builds and runs every
`*_test.c`; `--release` asks each for an optimized build. They run CMake on the project's own
`CMakeLists.txt`, with the compiler they find. In C they are `tb_project_build()`,
`tb_project_run()` and `tb_project_test()`, in `badger/project_build.h`.

A project in C fetches the engine and compiles it with itself, so it needs a C compiler and
CMake, and no badger installed ([the badger it is built with](projects.md#the-badger-it-is-built-with)).
`engine` in `project.json` says which: `latest`, the newest release when it is fetched, which
`badger new` writes; a release, as `badger new --engine 0.14.0` writes; a commit; or a directory.
It stays as it was fetched until `badger upgrade`, in C `tb_project_upgrade()`, moves the project
to the newest. `--engine` builds, runs, tests or packages it with another for once, and
`tb_project_build_options.engine` and `tb_project_package_options.engine` do so in C. The desktop
export no longer carries a compiled engine in `Engine/`. A project that `badger new` made before
this has `find_package(TenaciousBadger REQUIRED CONFIG)` in its `CMakeLists.txt`: put
`include(cmake/badger.cmake)` in its place, with that file from a new project.

`latest` is a branch of the repository, which the release job moves to each release it publishes.

`tb_engine_version_read()`, in `badger/engine_version.h`, reads what names an engine. In a
package's manifest, `engine` may say `latest`, a commit or a directory, which ask for no version.

A project made with `--no-scaffold` has a test too, of what is left.

`tb_command_check_args()` takes the command as well as the call, so that an option before
`--args` may have its value after a space: write `tb_command_check_args(call, &command)`.

A project in C carries its icon, name, version, publisher and copyright in its program on
Windows, from its manifest, with every build. On macOS its program runs on the oldest system
that the engine does, or the manifest's `minimum_os` where that is later, and a Release build
is stripped. `tb_icon_write()`, in `badger/icon.h`, writes a picture as an `.ico`, an
`.icns` or Linux's PNG, and the SDK has the tool `badger-icon`, which does so from a build.

`badger package` makes what people download of a project in C, in one archive: the program,
signed on Windows and macOS, its icon and metadata as its system's desktop reads them, its
licenses and a README. It then unpacks the archive, runs the program, and warns of any library
that other machines may lack ([packaging it](projects.md#packaging-it)). In C it is
`tb_project_package()`, in `badger/project_build.h`.

A `badger build` that was stopped no longer holds up the next one: builds take turns by
`tb_file_try_lock()`, a lock on an open file that the system releases with the process.

`badger new --type library` makes a shared library in C or C++, with badger inside it, that
programs link with no badger of their own ([a shared library](projects.md#a-shared-library)).
`badger build`, `test`, `package` and `upgrade` serve it as they do the others, and
`badger_project()` builds it. `badger run` and `badger test` take `--debug` too, which is what they
do unless told otherwise. The static library's functions are hidden from the users of a
shared library that carries it, and its objects can be linked into one on every platform.

`badger package --debug` packages the debug build with its symbols, in an archive whose name
ends in `-debug`: a `.pdb` on Windows, a `.dSYM` on macOS, and in the program on Linux. A release
build with debug symbols is not packaged. In C it is `tb_project_package_options.debug`. The
JSON file beside an archive says its `configuration`. `badger build --debug` names what it makes
of a tool in Ruby the same way.

An application's description has a `version`: `tb_app_run()` answers a command line of
`--version` alone with it, and opens nothing. A project that `badger new` made before this
adds `description.version = PROJECT_VERSION;` to its `main.c` to be packaged.

`badger_project(SCREENS)`, and `SCREENS` of `badger_target_files()`, put the engine's screens in
a program, for a game that `tb_host_play()` runs; the SDK carries them. An app made by `badger
new` asks a Windows laptop with two GPUs for the faster one.

`badger new --github` puts the project it makes on GitHub, privately, or with `--github public`
for everyone, and `--ci github` writes a workflow that builds, tests and packages it on Windows,
macOS and Linux ([on GitHub](projects.md#on-github)). Neither is done unasked. In C they are
`TB_PROJECT_FIELD_GITHUB`, `TB_PROJECT_FIELD_CI` and `tb_project_plan_publish()`, over
`badger/forge.h`, a table that another service may fill. A version-control backend that commits
has `tb_vcs_backend.commit_all`.

An option of a command line may be given without its value, where `tb_cli_option.alone` says
what it is then.

The public headers are C++ as well as C17 ([from C++](consuming.md#from-c)): a program in C++
includes them as they are, and so does a test. `badger/language.h` spells what the two languages
write differently.

The whole project compiles as C++20 with MSVC, GCC and Clang, and passes its tests: the libraries,
the tools, the studio, the demos and the tests. `-DTB_BUILD_AS_CPP=ON`, or the `cpp` preset,
builds it so ([the project as C++](development.md#the-project-as-c)), and CI does on each desktop
platform. The project stays C17 and is built as C. `badger/language.h` has five more spellings for
code that is both: `TB_TEMPORARY_ZERO`, `TB_TEMPORARY_ARRAY`, `TB_ENTRY`, `TB_EXTERN` and what
`TB_EXTERN_C` says of an object. `TB_LOG_FIELDS()` works in C++ with MSVC, which refused it.

A demo's scene and a native plugin's description are defined as `TB_EXTERN_C const tb_host_scene`
and `TB_EXTERN_C const tb_host_plugin`. One written as before still builds as C.

The graphics options of the GUI demo read one entry past their list of anti-aliasing modes.

`badger new --language cpp` makes a game or a tool in C++20, which `badger build`, `run`, `test`
and `package` serve as they do one in C ([in C++](projects.md#in-c)). C and C++ files mix in one
project. `badger_project()` finds `.cpp` files too, and refuses one in a project that has not
enabled C++, which CMake would have left out without a word.

`badger/gui.h` could not be included beside `badger/table.h` or `badger/progress.h`, which
defined the same names. The GUI's have changed. What breaks, and what to write instead:

| Was | Is |
| --- | --- |
| `tb_table()`, `tb_table_desc` and every other `tb_table_*` of the GUI's table but its models | `tb_table_view()`, `tb_table_view_desc`, `tb_table_view_*`. `tb_table_model` and its functions are as they were, and so is the container of `badger/table.h` |
| `tb_progress_mode` of a progress bar | `tb_progress_bar_mode` |
| `tb_script_feature.requires`, `.require_count` | `.needs`, `.need_count` |

`badger new` writes the project's `LICENSE` for the licenses it has the text of: MIT, ISC, 0BSD,
the two BSD ones, Zlib, Apache-2.0 and `proprietary`. For another it warns that the file is yours to
add. `badger package` ships it.

`badger-shaderc --warnings-as-errors` fails on a shader that compiles with a warning, and the
engine's own build asks for it. A shader with a warning is no longer kept in the shader cache, which
holds code alone and hid the warning from every compile after the first.

`accessibility.color_blind_mode` and `accessibility.color_blind_strength` correct the colors of all
that is shown for a player who does not tell red from green, or blue from green
(`tb_renderer_quality::color_vision`), on every graphics backend. Both options menus show them.

`accessibility.reduce_flashing` holds back what flashes, for a player whom that harms
(`tb_renderer_quality::reduce_flashing`): any part of the picture may flash once, and once more a
second, by the measure of WCAG 2.2, where the guideline allows three. Both options menus show it.

A game or an application that is started from a desktop and cannot start says why in the system's
own message box: `tb_app_run()` and `tb_host_play()` show it once their window is closed, where
nothing reads standard output or error, and `no_message_box` turns it off. The box is
`badger/message_box.h`: `tb_message_box_show()`, and `tb_message_box_tell_failure()` over it.

`tb_app_desc::renderer` is refused, with `TB_APP_INVALID`, when it names no backend, as `--renderer`
is. It was ignored, and the application opened with whatever the settings said.

`tb_fs_replace_file()` and `tb_fs_replace_file_cached()` try again for a tenth of a second when
Windows refuses to put the new file in place, as it does while another program reads the old one. A
settings file or a saved game could fail to be written because something was reading it.

A project may be named anything. `badger new --name 2048` makes `App-2048`, and one written in
another script is told by a hash of its name, where both were refused before. `tb_name_binary_for()`
is the rule, and takes the place of `tb_name_suggest()`, which is gone.

The engine installs nothing of its own where it is built inside another project (`TB_INSTALL_SDK`,
off there), so a package that `badger package` makes holds the project alone. A project that
installs the engine's headers and libraries too sets it to `ON` before it adds the engine.

A project in C or C++ says how its files ship, in `project.json`: `"directories"` under
`"build"` names those besides `data`, `"data": "archive"` puts them in one `.bpk` file beside the
program in place of inside it, and `"obfuscate": true` hides them by a password from
`BADGER_PACKAGE_PASSWORD`, or by a key that is made once. `badger build` and `badger package`
take `--data`, `--obfuscate`, `--password-file` and the rest for one build. A debug build has
none of them: it reads the directories themselves, so that a file that changes needs no build
([its files](https://github.com/bluesentinelsec/tenacious-badger/blob/main/docs/projects.md#its-files)).
`badger pack` packs any directories into one such file. A program without the application runner
mounts its files with `tb_vfs_mount_carried()`, and `badger/pack.h` packs from C.

Of the C API, `tb_build_options` has its data and key fields in one structure, `files`, which
`tb_project_build_options` and `tb_project_package_options` have too: write `options.files.password`
for `options.password`. A key that is given asks for obfuscation by itself.

`badger release` releases a project: it tags the version in `project.json` and pushes the tag. The
workflows that `badger new --ci github` writes now test and package both the release build and the
debug build on Windows, macOS and Linux, and publish the packages with their checksums when such a
tag comes
([releasing it](https://github.com/bluesentinelsec/tenacious-badger/blob/main/docs/projects.md#releasing-it)).
A new project's README says how to build, change, test, package and release it. From C it is
`badger/project_release.h`, and `tb_vcs_backend` and `tb_forge` have the operations under it.

**Breaking:** `badger new --type app`, the default, makes a desktop application: a window with
menus, a button, keys of its own and light and dark. The game that it made before is
`badger new --type game`
([the kinds](https://github.com/bluesentinelsec/tenacious-badger/blob/main/docs/projects.md#the-kinds)).
The manifest of either says `app`, and a project that is made already does not change.

`badger test` chooses among the tests of a project in C or C++: `--list`, `--exact`, `--skip`,
`--failed`, `--fail-fast`, `--repeat`, `--jobs`, and `--junit` for a report that CI systems read
([choosing tests](https://github.com/bluesentinelsec/tenacious-badger/blob/main/docs/projects.md#choosing-tests)).
**Breaking:** `tb_project_test()` takes a `tb_project_test_options` for the text it took: write
`&(tb_project_test_options){.run = text}` for `text`.
