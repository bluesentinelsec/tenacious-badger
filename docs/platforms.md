# Platform interfaces and bootstrap scope

The binding architecture is in [AGENTS.md](../AGENTS.md). The sections below
describe the implemented platform interfaces and the native services behind
them.

Every interface is implemented on Windows, Linux, and macOS.
[Any other platform](#unsupported-platforms) stops the build, and reports
"not implemented" if it is built anyway.

## Clock

Public declaration: `include/badger/platform.h`,
`tb_platform_clock_nanoseconds(void)`. Returns a reading of a monotonic clock
in nanoseconds. The clock counts from a moment that is fixed while the process
runs and otherwise unspecified, so only the difference between two readings
means anything. It never goes backward, and a change to the date or the time
of day does not move it. It owns no resources and is safe to call from any
thread.

| Platform | Selected implementation | Native clock | While the system is suspended |
| --- | --- | --- | --- |
| Windows | `src/platform/win32/time.c` | `QueryPerformanceCounter`, converted with `QueryPerformanceFrequency` | Keeps counting |
| Linux / Steam Deck | `src/platform/linux/time.c` | `clock_gettime(CLOCK_MONOTONIC)` | Stops |
| macOS | `src/platform/macos/time.c` | `clock_gettime_nsec_np(CLOCK_UPTIME_RAW)`, the counter that `mach_absolute_time` reads | Stops |

The benchmarks time with it everywhere, and each adapter is one call to the
system. A native clock that cannot be read ends the process with a diagnostic that
names the interface (`platform.time`), the function, and the platform.

Only the Windows counter has a frequency of its own, 10 MHz on current
systems, so only that adapter converts. The conversion is exact for as long as
the nanoseconds fit in 64 bits, which is more than 500 years; multiplying a
count by a billion before dividing it would overflow half an hour after the
system starts. A counter faster than 18 GHz cannot be converted this way and
is refused with a diagnostic.

CTest runs the adapter's tests on every platform: readings never go backward,
they advance, and an interval measured with the clock is as long as the C
library's clock says, within a tenth. On Windows the conversion is also
checked against 128-bit arithmetic, at the frequencies counters have had and
at random ones.

### The time of day

`tb_platform_utc_nanoseconds(void)` reads the time of day, in nanoseconds
since 1970 began in UTC, without leap seconds, as POSIX time counts. It is
the clock to say when something happened, as a log record's `{time}` does
([logging](logging.md)). It follows the system's date and time, so it jumps,
even backward, when they are set; to measure a length of time, use the
monotonic clock.

| Platform | Native clock |
| --- | --- |
| Windows | `GetSystemTimePreciseAsFileTime`, in 100-nanosecond ticks from 1601 |
| Linux / Steam Deck | `clock_gettime(CLOCK_REALTIME)` |
| macOS | `clock_gettime_nsec_np(CLOCK_REALTIME)` |

Its test checks it against the C library's `timespec_get` on every platform.

### Sleeping and pacing

Two functions make a thread wait for time to pass, and they differ in what
they spend to be exact.

| Need | Use |
| --- | --- |
| Let time pass and use no processor meanwhile | `tb_platform_sleep(nanoseconds)` |
| Reach a moment exactly, as a frame loop must | `tb_platform_wait_until(deadline)` |

`tb_platform_sleep` sleeps for at least the time asked and wakes when the
system gets round to it. `tb_platform_wait_until` waits for a reading of the
clock: it sleeps until shortly before, and then runs, watching the clock, to
the moment itself. A frame loop adds the length of a frame to a deadline each
frame and waits for it, so that a frame that wakes late does not make the
next one late:

```c
uint64_t deadline = tb_platform_clock_nanoseconds();

for (;;)
{
    run_a_frame();
    deadline += frame_nanoseconds;
    tb_platform_wait_until(deadline);
}
```

| `tb_bench time`, what asking for a length of time gives | `tb_platform_sleep` | `tb_platform_wait_until` |
| --- | --- | --- |
| 100 microseconds | 551 to 571 µs | 100.000 µs |
| 1 millisecond | 1.51 to 1.61 ms | 1.000000 ms |
| A frame at 60 a second, 16.667 ms | 17.01 to 17.04 ms | 16.66701 ms |

Release, MSVC 19.50, i9-14900HX, Windows 11; each figure is the average of 60.
A sleep on Windows wakes about half a millisecond late whatever its length. A
wait is as exact as the clock, and pays for it with a processor for the last
stretch before its moment.

| Platform | Sleep | How long a wait spends awake before its moment |
| --- | --- | --- |
| Windows | A waitable timer of high resolution, which is not bound to the 15.6 ms timer interrupt as `Sleep` is | 1 ms |
| Linux / Steam Deck | `clock_nanosleep` to a moment on `CLOCK_MONOTONIC`, so that a signal does not shorten it | 200 µs |
| macOS | `nanosleep`, repeated while the clock says there is time left; a wait uses a critical timer of a kernel queue in its place | 250 µs |

macOS gathers the timers of ordinary threads so that they fire together, and a
`nanosleep` of a frame at 60 a second wakes 2 to 4 ms late. That saves power, so
`tb_platform_sleep` keeps it. A timer that is `NOTE_CRITICAL` wakes within a tenth of
a millisecond, mostly, and leaves the thread's own scheduling as it was.

**A sleep cannot be ended early.** A thread that may have to be woken, such as
a worker that must stop when the program does, waits on a condition or a
semaphore with a time limit.

**Pacing is the platform's wait and nothing more.** The engine has no pacer
object: a deadline is a number that its owner adds to.

The tests check that a sleep lasts at least as long as asked, that a wait
never ends early, and that 120 paced frames end when 120 frame lengths have
passed. They allow two seconds of lateness, because a hosted CI machine can
keep a thread waiting for a processor that long; the figures above are what a
machine with nothing else to do gives.

CMake selects exactly one adapter. All OS-specific headers and native symbols
stay in that adapter. The public visibility header is generated from the selected
platform template; core code and public interfaces do not detect the OS.
Windows consumers import the DLL API, and the library exports it. Only documented
API symbols have default visibility on Linux/macOS.

The adapters are the layer beneath the foundation modules and use none of
them. Their tests (`tb_platform_tests`) are built from the selected adapter's
sources alone, which keeps that true and lets a test call a function that is
private to an adapter.

What an adapter takes from above is two reports. It states its contracts
with `TB_ASSERT`, and a failed one calls `tb_assert_fail`, which
`src/core/assert.c` defines. And a system call that it cannot do without, and
that failed, calls `tb_fatal_message`, which `src/core/fatal.c` defines. In
the adapters' tests `tests/support/platform_assert.c` defines both instead,
as traps of the test framework, so `TB_TEST_EXPECT_TRAP` works there as it
does everywhere else.

## Abnormal termination

Public declaration: `include/badger/platform.h`, `tb_platform_abort(void)`.
Ends the process at once after an unrecoverable failure has been reported; the
default assertion handler calls it. It stops in an attached debugger, never
waits on an error dialog, runs no exit handlers, and does not return.

| Platform | Selected implementation | Current behavior |
| --- | --- | --- |
| Windows | `src/platform/win32/abort.c` | Breaks into an attached debugger, then terminates the process with exit status 3. The C runtime's `abort()` is avoided because its debug build opens a modal error window. |
| Linux / Steam Deck | `src/platform/linux/abort.c` | Calls `abort()`: `SIGABRT`, and a core dump where the system is configured for one. |
| macOS | `src/platform/macos/abort.c` | Calls `abort()`: `SIGABRT`, and a crash report where the system is configured for one. |

Reporting any failure needs a way to end the process, so this is also the one
function that the [default adapter](#unsupported-platforms) implements. On Linux and macOS it
restores the system's handling of `SIGABRT` before calling `abort()`, so that
a process that reported its failure and is ending is not reported again as a
crash by [`tb_crash_catch`](#crashes).

A child process checks in CI that a failed assertion reports its location and
ends the process promptly on every platform.

## Call stacks

Public declaration: `include/badger/stack.h`. `tb_stack_capture` records where
the calling thread is and how it got there, as the addresses that its calls
return to, innermost first. `tb_stack_describe` says what one address is part
of: the function, the module and the offset within it, and the source file
and line. Capturing is cheap and allocates nothing; describing is for a
report that someone will read.

| Platform | Selected implementation | Capture | What an address can be given |
| --- | --- | --- | --- |
| Windows | `src/platform/win32/stack.c` | `RtlCaptureStackBackTrace` | Module always; function, file and line from the program's `.pdb` files, through DbgHelp |
| Linux / Steam Deck | `src/platform/posix/stack.c` | `backtrace` | Module and offset always; the function when the module exports it or kept its name |
| macOS | `src/platform/posix/stack.c` | `backtrace` | The same |

What cannot be named is left empty, never guessed. The module and offset are
what `addr2line` or `atos` need to name the rest afterwards.

DbgHelp is part of Windows. It is loaded when the first address is described,
so a program that never describes one does not load it, and one lock
serializes every call into it, because it is not safe to use from two
threads.

[Fatal errors](#fatal-errors) are the first user: every report of one carries
the stack that led to it.

## Fatal errors

Public declaration: `include/badger/fatal.h`. A condition that no caller can
handle ends the process, and every such condition in the engine ends it in
one place: `tb_fatal`.

```c
tb_fatal("render: the built-in shaders could not be loaded (%s)", reason);
```

By default the message and the call stack are written to stderr, and the
process ends with `tb_platform_abort`:

```
render: the built-in shaders could not be loaded (file not found)
    #0 tb_fatal (badger.dll+0x112d0) src\core\fatal.c:116
    #1 start_renderer (game.exe+0x2f1c) renderer.c:212
    #2 main (game.exe+0x1108) main.c:40
```

`tb_fatal_set_handler` replaces that, for an application that wants the
report in its log, in a dialog, or sent somewhere. A handler that only wants
to add something writes its own part and calls `tb_fatal_write` for the rest.

| What goes wrong | How it arrives |
| --- | --- |
| A failed `TB_ASSERT` | Through the handler of `assert.h`; here when none is installed |
| Exhausted memory | Through the handler of `memory.h`; here when none is installed |
| A fault found by the checking memory functions | Through the handler of `memory_debug.h`; here when none is installed |
| A system call that an adapter cannot do without, such as starting a thread | Here |
| More unfinished jobs than the scheduler can hold | Here |
| A crash the system raises, after `tb_crash_catch` | Here, through `tb_fatal_with_stack` (see [Crashes](#crashes)) |

The platform adapters are beneath the foundation modules and use none of
them, with exceptions that are all reports: a broken contract goes to
`tb_assert_fail`, a system call that failed to `tb_fatal_message`, and a crash
to `tb_fatal_with_stack`.
In the adapters' own tests both are traps of the test framework.

The default adapter for an unsupported platform is the exception: it reports
"not implemented" with nothing but standard C, because on such a platform
there is no stack to capture.

**A report allocates nothing of the engine's**, so exhausted memory can be
reported like anything else. Naming the frames does allocate inside the
system's library on Windows. Each line is written with
`tb_platform_write_error`, the system's own call (`WriteFile`, `write`),
which takes no lock of the C library's.

## Crashes

Public declaration: `include/badger/crash.h`. After `tb_crash_catch`, a crash
that the system raises is reported as a fatal error is: to the fatal handler,
or to stderr as a line that says what happened and where, then the stack of
the code that crashed. Then the process ends. `badger` calls it first thing,
in `tb_host_main()`.

```
crash: access violation writing 0x0000000000000000, at 0x00007ff7070b7d39
    #0 crash_probe_write_through_null (tb_probe.exe+0x7d39) crash_probe.c:25
    #1 tb_test_body_crash_probe__a_null_pointer_is_reported_with_its_stack (tb_probe.exe+0x7dc4) crash_probe.c:51
```

| Platform | Source | What is caught | The stack |
| --- | --- | --- | --- |
| Windows | `src/platform/win32/crash.c` | Any exception no handler of the program's handles (`SetUnhandledExceptionFilter`), and `abort()` (a handler of `SIGABRT`) | Unwound from the registers of the code that raised it (`RtlVirtualUnwind`, on x64) |
| Linux / Steam Deck | `src/platform/posix/crash.c` | `SIGSEGV`, `SIGBUS`, `SIGILL`, `SIGFPE`, `SIGABRT` (`sigaction`) | `backtrace` in the handler, from the instruction that raised the signal |
| macOS | `src/platform/posix/crash.c` | The same | The same |

**What a crash handler may do.** The heap may be damaged and the crashed
thread may hold any lock, so a report allocates nothing, formats its first
line with code of the adapter's own, and writes without the C library.
Naming the frames asks the system: on Windows through DbgHelp, whose lock a
thread that crashed holding it skips, reporting its stack without names.

- **Running out of stack.** On Linux and macOS the thread that called
  `tb_crash_catch` reports on a stack of its own (`sigaltstack`); other
  threads that run out of stack are not reported. On Windows that thread is
  guaranteed 64 KiB for the report (`SetThreadStackGuarantee`).
- **Installed only when asked.** A library must not take over a program's
  crashes, so nothing is caught until the program calls `tb_crash_catch`.
- **`abort()` and the C library.** A handler of `SIGABRT` belongs to one copy
  of the C library. The engine's DLL is built with MSVC's static runtime, so
  a program's `abort()` reaches the program's own copy, and the program also
  calls `signal(SIGABRT, tb_crash_report_abort)` when it calls `abort()`
  itself.
- **Crash dumps.** After `tb_crash_write_dumps`, a crash on Windows also
  writes a minidump (`MiniDumpWriteDump`, from DbgHelp, loaded at run time)
  to the directory given, or to the system's temporary one, named after the
  program and the process (`badger-1234.dmp`). The report's first line ends
  with `; dump: ` and the path. A thread cannot reliably dump itself, so a
  thread that `tb_crash_write_dumps` starts waits to write it, and the
  crashed thread hands it the exception and waits up to a minute. Only the
  first crash is dumped. The dump holds every thread's stack, the memory
  they point at, and the loaded and unloaded modules: a few hundred
  kilobytes, which Visual Studio and WinDbg open beside the program's
  symbols. On Linux and macOS the function returns false: the system writes
  a core file where its settings allow (`ulimit -c`, and on Linux
  `/proc/sys/kernel/core_pattern`). `badger` asks for dumps.
- **Not done:** a stack for each block of the checking memory functions,
  left optional by the issue that asked for crash reports.

`tests/core/crash_probe.c` crashes on purpose in child processes, and
`tests/ExpectCrashReport.cmake` checks each report: a null pointer, `abort()`,
a crash on another thread, a crash inside a log's sink while the log holds
its lock, and a fatal error after `tb_crash_catch`, which is reported once
and not again as a crash. Two more crash after `tb_crash_write_dumps`, by a
null pointer and by `abort()`: on Windows the report names the dump, and the
file there is a minidump (it begins `MDMP`), which the script then deletes;
elsewhere the report mentions no dump.

## Atomic values

Public declaration: `include/badger/platform.h`. A value that any thread may
read and write without a lock. Every operation is one indivisible step, and
all of them are sequentially consistent: the threads agree on one order in
which they happened.

| Type | Holds | Operations |
| --- | --- | --- |
| `tb_platform_atomic_size` | A `size_t` | `_add`, `_subtract`, `_load`, `_store`, `_exchange`, `_compare_exchange` |
| `tb_platform_atomic_u32` | A `uint32_t` | `_load`, `_store`, `_exchange`, `_compare_exchange` |
| `tb_platform_atomic_pointer` | A `void *` | `_load`, `_store`, `_exchange`, `_compare_exchange` |

Zero-initialize one, then touch it only through its functions once it is
shared. The allocation functions count live blocks with the first.

**Compare and exchange** writes a value only where the caller's expected value
still is, and otherwise reports what it found. It is the strong form: it fails
only when the value differs. With pointers, finding the expected address does
not prove that nothing happened in between, because an object can be released
and another allocated in its place.

**The pointer functions move a pointer and nothing else.** When the object it
points to may be released, while another thread may still be reading it, is
for the caller to arrange.

| Platform | Selected implementation | Current behavior |
| --- | --- | --- |
| Windows | `src/platform/win32/atomic.c` | Interlocked operations from the Windows API, and its acquire reads for the loads. |
| Linux / Steam Deck | `src/platform/linux/atomic.c` | The compiler's atomic builtins (GCC and Clang). |
| macOS | `src/platform/macos/atomic.c` | The compiler's atomic builtins (AppleClang). |

It is a platform interface because MSVC does not offer C11 `<stdatomic.h>` in
C17 mode without an experimental switch. Every allocation depends on it. Weaker orderings, and arithmetic on
the 32-bit value, wait for the code that needs them.

**A load is a read, and writes nothing.** That is so on every platform, and on
Windows it had to be made so. An interlocked operation that changes nothing,
such as adding zero, returns the right value, but it is a write to the
processor: it takes the value's cache line away from every other thread that
is reading it. Threads that only look at a value then get in each other's way
as much as threads that change it, which matters to a thief that looks at the
ends of every other worker's queue. The Windows adapter reads with
`ReadSizeTAcquire`, `ReadAcquire`, and `ReadPointerAcquire`: a plain read on
x86, and a read with a barrier on Arm. Every other operation there is
interlocked, which is a full barrier, so a read stays in step with them.

## Threads, mutexes, and condition variables

Semaphores, values that each thread has for itself, and the hint for a loop
that waits are in the same header, and described at the end of this section.

Public declaration: `include/badger/thread.h`.

| | Functions |
| --- | --- |
| A thread | `tb_thread_create`, `tb_thread_create_with_options`, `tb_thread_join`, `tb_thread_current_id`, `tb_thread_current_name` |
| A mutex | `tb_mutex_lock`, `tb_mutex_try_lock`, `tb_mutex_unlock` |
| A condition variable | `tb_condition_wait`, `tb_condition_wait_for`, `tb_condition_wake_one`, `tb_condition_wake_all` |

**A mutex and a condition variable are plain objects.** The caller puts one in
a structure or makes it a global, zero-initializes it, and uses it. They hold
no system resource, so there is nothing to create or destroy, and a global one
is ready before any code runs. The engine's allocator can therefore guard
itself with one.

```c
static tb_mutex table_lock = {0};

tb_mutex_lock(&table_lock);
/* ... */
tb_mutex_unlock(&table_lock);
```

**A mutex is not recursive.** A thread that locks one it already holds has
broken the contract. There is no reader/writer form yet.

**Contracts are checked in builds with assertions**, the same on every
platform. Each of these fails a `TB_ASSERT` before anything is changed, where
the system's own answer is undefined and ranges from a corrupted lock to a
thread that never returns:

| Violation | Assertion that fails |
| --- | --- |
| A null pointer where one is required, in any thread or atomic function | `mutex != NULL`, and its like |
| Unlocking a mutex that nobody holds, or that another thread holds | the calling thread holds the mutex |
| Locking a mutex that the calling thread holds | the calling thread does not hold the mutex already |
| Waiting on a condition without holding the mutex | the calling thread holds the mutex |
| Joining a thread that was never created, or twice | the thread was created and is not joined yet |
| Creating a thread over one that is not joined | the thread object holds no thread that is not joined |

To check them, a mutex records which thread holds it. No system says, so the
record is a word of the `tb_mutex`, written as one step because threads that
do not hold the mutex read it. A build without assertions keeps the word and
never touches it: a `tb_mutex` is the same size in Debug and Release, which
one generated header for both requires. Trying a mutex that the caller holds
is allowed, and is refused like any other attempt on a held mutex.

Not checked: a thread that joins itself, a mutex or condition that is moved
while in use, and threads that wait on one condition with different mutexes.

**A wait can end with nobody having woken it.** Look at the state the mutex
guards, in a loop, before going on. `tb_condition_wait_for` adds a time limit,
counted on the engine's [clock](#clock): it reports the limit only when at
least that long has passed, whatever the system's own timer does.

**A variable for each thread is `TB_THREAD_LOCAL`, the C keyword `_Thread_local`.** MSVC, GCC,
Clang, and AppleClang all provide it, so it needs no interface of its own. It
starts at zero in every new thread. Nothing runs when a thread ends: a thread
that gives its variable something to release must release it before it
returns.

**A thread has the system's default stack** unless it asks for another: usually
1 MB on Windows, 8 MB on Linux, and 512 KB on macOS.

**A thread can be given a name, a stack size, and a priority** when it is
created, with `tb_thread_create_with_options`:

```c
const tb_thread_options options = {.name = "badger-worker-3",
                                   .stack_size = TB_THREAD_STACK_SIZE_DEFAULT,
                                   .priority = TB_THREAD_PRIORITY_BACKGROUND};

tb_thread_create_with_options(&thread, &options, run_worker, worker);
```

| Option | Asks for nothing when | What the thread gets |
| --- | --- | --- |
| `name` | `NULL` or empty | A name that debuggers, profilers, and crash reports show. |
| `stack_size` | `0` | At least that many bytes of stack. `TB_THREAD_STACK_SIZE_DEFAULT` is 1 MiB, the same on every platform. |
| `priority` | `TB_THREAD_PRIORITY_NORMAL` | The system's nearest to `TB_THREAD_PRIORITY_BACKGROUND` or `TB_THREAD_PRIORITY_HIGH`. |

The thread gives itself its name and priority before it runs its function,
because macOS names only the calling thread. The name is copied into the
`tb_thread`, so the caller's text may go away.

**A stack size is always honored; a name and a priority are requests.** The
system rounds a stack size up to its page size and its own minimum. A name
or a priority that the system does not grant is not an error, and the thread
runs without it.

| Platform | Name | Bytes of a name the system keeps | `BACKGROUND` | `HIGH` |
| --- | --- | --- | --- | --- |
| Windows | `SetThreadDescription` | All 31 that the engine keeps | `THREAD_PRIORITY_BELOW_NORMAL` | `THREAD_PRIORITY_ABOVE_NORMAL` |
| Linux / Steam Deck | `pthread_setname_np` | 15 | Niceness 10 | Niceness -5, where the process may raise a priority; most may not, and the thread stays normal |
| macOS | `pthread_setname_np` | All 31 | `QOS_CLASS_UTILITY` | `QOS_CLASS_USER_INTERACTIVE` |

**A name is cut between characters.** The engine keeps the first 31 bytes of
a name, and Linux the first 15. A cut that would fall inside a UTF-8
character drops the whole character.

`tb_thread_current_name` reads the calling thread's name back from the
system, which is the name a debugger shows. A thread that was given none has
what the system gives it: nothing on Windows and macOS, and the program's name
on Linux.

On macOS the class a thread is given also decides which kind of core it runs
on, where the machine has two: utility work goes to the efficiency cores.

A thread can be confined to some processors with
`tb_thread_options::processors`; see [Confining a thread](#confining-a-thread).

| Platform | Selected implementation | Thread | Mutex | Condition variable |
| --- | --- | --- | --- | --- |
| Windows | `src/platform/win32/thread.c` | `CreateThread` | Slim reader/writer lock, held exclusively | `SleepConditionVariableSRW` |
| Linux / Steam Deck | `src/platform/posix/thread.c`, `src/platform/linux/condition.c` | `pthread_create` | `pthread_mutex_t` | `pthread_cond_t` on `CLOCK_MONOTONIC` |
| macOS | `src/platform/posix/thread.c`, `src/platform/macos/condition.c` | `pthread_create` | `pthread_mutex_t` | `pthread_cond_t`, timed with `pthread_cond_timedwait_relative_np` |

Linux and macOS share one implementation of POSIX threads. They differ only in
how a condition variable waits for a limited time by a clock that is never
set, and each supplies that part.

The Windows objects are ready when they are all zeros. The POSIX ones have to
be made by a function, so on Linux and macOS the first word of a `tb_mutex` or
`tb_condition` records whether that has happened, and the first thread to use
the object makes it. That is why the two types are larger there: 80 and 56
bytes, against 16 and 8 on Windows, the record of who holds the mutex
included. `badger/thread_storage.h`, which the build
selects as it selects `badger/api.h`, tells the public header the size.

A system call that fails, such as one that cannot start another thread, ends
the process with a diagnostic that names the interface (`platform.thread`),
the function, and the platform. Joining a thread twice does the same in a
build without assertions.

On Linux the thread functions must be part of the C library, as they are from
glibc 2.34 on; the build links no separate thread library. That is the oldest
glibc a program made with the engine starts on, whatever it was built on:
`src/platform/linux/math_versions.c` binds the math functions that have a newer
version to the one each began with, and `tools/check_glibc.py` checks the built
programs.

### Semaphores

A `tb_semaphore` is a count of signals. `tb_semaphore_signal` adds to it and
`tb_semaphore_wait` takes one, waiting while there is none. Unlike a
condition, it remembers a signal that nobody was waiting for, which makes it
the way to hand units of work to a thread, or to share a pool of a few things
between many threads.

```c
tb_semaphore work = {0}; /* No signals yet. */

/* A producer, for each unit of work: */
tb_semaphore_signal(&work, 1);

/* A consumer: */
tb_semaphore_wait(&work);
```

| Need | Use |
| --- | --- |
| Add signals | `tb_semaphore_signal(semaphore, count)` |
| Take one, waiting for it | `tb_semaphore_wait(semaphore)` |
| Take one if there is one | `tb_semaphore_try_wait(semaphore)` |
| Take one, waiting a limited time | `tb_semaphore_wait_for(semaphore, nanoseconds)` |

Like a mutex and a condition, a semaphore is ready when it is all zeros and
needs no destruction. That is why it is built from those two, once, in
`src/platform/shared/semaphore.c`, and not from each system's own semaphore:
every one of those must be destroyed, and macOS has none that can live inside
another object. The cost is a lock for each signal and each wait.

### Values that each thread has for itself

`TB_THREAD_LOCAL` gives every thread its own copy of a variable, and is what to
use when the variable is known as the program is compiled. A `tb_thread_local`
is for the two things it cannot do: a place that is made at run time, and a
value that needs something done with it when its thread ends.

```c
static tb_thread_local scratch = {0};

tb_thread_local_create(&scratch, release_scratch); /* Once, at startup. */

/* On any thread: */
if (tb_thread_local_get(&scratch) == NULL)
{
    tb_thread_local_set(&scratch, make_scratch());
}
```

`release_scratch` is called with a thread's value as the thread ends, on that
thread, when the value is not NULL. It runs for a thread that
`tb_thread_create` started and whose function returned; for other threads the
systems differ. Destroy a place only when no thread has a value in it.

| Platform | Implementation |
| --- | --- |
| Windows | Fiber-local storage, `FlsAlloc`: the only kind on Windows that calls a function with a thread's value as the thread ends |
| Linux, macOS | `pthread_key_create` |

### Waiting without sleeping

A loop that waits for another thread to change something calls
`tb_thread_relax` each time round. It is the processor's own instruction for
this (`pause` on x86, `yield` on ARM): the loop uses less power, takes less
from a thread that shares its core, and leaves faster when the wait is over.
`tb_thread_yield` gives up the rest of the thread's turn to another thread
that is ready, for a loop that has waited longer than that.

The job scheduler's search for work calls `tb_thread_relax` between two looks
at queues that were empty. Submitting a job and waiting for it went from 208
to 243 nanoseconds to 177 to 202 with it (`tb_bench jobs`, Release, MSVC
19.50, i9-14900HX); the other cases did not change by more than they vary.

## Processors

Public declaration: `include/badger/system.h`,
`tb_system_get_processors(tb_system_processors *)`. It counts the processors
that the process may run on, which is what a pool of worker threads is sized
from.

| Field | Counts |
| --- | --- |
| `logical_count` | Logical processors: what the system schedules a thread on. |
| `core_count` | Cores that have at least one of them. A core may present two logical processors. |
| `performance_core_count` | Cores of the fastest kind, on a machine that has several kinds. |

```c
tb_system_processors processors = {0};

tb_system_get_processors(&processors);
```

| Machine | `logical_count` | `core_count` | `performance_core_count` |
| --- | --- | --- | --- |
| The development laptop: 8 fast cores of two threads, 16 efficient cores | 32 | 24 | 8 |
| A Steam Deck: 4 cores of two threads | 8 | 4 | 4 |
| An Apple M1 Max: 8 fast cores, 2 efficient | 10 | 10 | 8 |

**The counts are of what the process may use.** A process that the system
confines to some processors counts only those, and a core counts when at
least one of its logical processors is allowed. When none of the fast cores
is allowed, the cores that are allowed are the fastest the process has, and
all of them are performance cores.

**Every count is at least one**, and
`performance_core_count <= core_count <= logical_count`. Where the system
does not say which logical processors share a core, each is a core. Where it
does not say which cores are fast, all of them are.

**A limit on processor time is not counted.** A container given half the time
of four processors has four.

### The list of processors

`tb_system_list_processors` lists the same processors, one entry each: the
core it is part of, numbered from zero, and whether that core is of the
fastest kind. A processor is known by its place in that list. That is the
engine's name for it, and the one a thread is confined by; the systems' own
numbers stay in the adapters, and so do Windows' groups of 64.

```c
tb_system_processor list[256] = {{0}};
size_t count = 0;

if (tb_system_list_processors(list, 256, &count) != TB_SYSTEM_OK)
{
    /* More than 256 of them: count says how many, and nothing was written. */
}
```

It fills the caller's array as every list of this header does: see
[lists](#lists-that-fill-an-array).

On the development laptop the list is 16 processors of the fast kind, two to
a core (cores 0 to 7), then 16 efficient ones, a core each (cores 8 to 23).
The list agrees with the counts asked at the same moment: as many entries, as
many distinct cores, as many distinct fast cores. Each adapter builds the list
and counts it, so the described machines that test the counting test the
list too.

macOS says how many processors of each kind there are, but not which is
which. There each processor is listed as a core of its own, of the fast kind,
and since threads cannot be confined there, nothing is lost.

### Confining a thread

```c
const size_t first_fast_core[] = {0};
const tb_thread_options options = {.processors = first_fast_core, .processor_count = 1};

tb_thread_create_with_options(&thread, &options, run, argument);
```

| Platform | How | Where the thread is |
| --- | --- | --- |
| Windows | Created suspended, given a group and a mask with `SetThreadGroupAffinity`, then started | `GetCurrentProcessorNumberEx` |
| Linux / Steam Deck | `pthread_attr_setaffinity_np` on the attributes it is created with | `sched_getcpu` |
| macOS | Not possible: `tb_thread_can_be_confined` is false and the option is ignored | `tb_thread_current_processor` says it does not know |

A place that is not in the list when the thread is made is left out, and with
none left the thread runs where it would have anyway. On Windows a thread runs
within one group, that of the first processor named.

**The job system does not confine its workers.** The system's scheduler knows
which processors are busy, which are fast, and which are about to sleep, and
moving a thread between them is cheap. A worker that may run on only one
processor waits whenever that one is taken. Confinement is offered for the
cases where something else has to be kept off a processor, and should be
measured where it is used.

**The system is asked on every call**, because a processor can be taken
offline and a process can be confined while it runs. Read the counts once
where they are needed.

| Platform | Selected implementation | Which processors | Cores and their kinds |
| --- | --- | --- | --- |
| Windows | `src/platform/win32/system.c` | The process's affinity mask | `GetLogicalProcessorInformationEx`: one record for each core, with its efficiency class |
| Linux / Steam Deck | `src/platform/linux/system.c`, `processors.c` | `sched_getaffinity` of the process's first thread | The kernel's files under `/sys/devices/system/cpu`: `thread_siblings_list` for cores, then `/sys/devices/cpu_core/cpus` or `cpu_capacity` for the fast ones |
| macOS | `src/platform/macos/system.c` | Every available one; macOS confines no process | `sysctl`: `hw.logicalcpu`, `hw.physicalcpu`, `hw.perflevel0.physicalcpu` |

Linux confines threads, not processes, so the first thread of the process
stands for it: a limit set by a container or a launcher is its limit, and
every thread starts with it. A thread that the engine pins later does not
change the answer.

On a Windows machine with more than 64 logical processors the system divides
them into groups. A process confined to one group is counted within it; one
that spans groups may run anywhere in them, and all are counted.

On Linux a file that is missing or cannot be understood is something the
system does not say, never an error: a container without `/sys` has cores of
one kind. A machine with more than 1,024 logical processors is counted from
the number that are online.

The counting is apart from the calls that ask the system, on Windows and on
Linux, and takes a description of a machine. The tests give it the
development laptop, an Arm machine with three kinds of core, a virtual
machine that says nothing, processes confined in several ways, and files that
are malformed. A second test confines the real process, asks the real system,
and gives the process back what it had.

## The system and its processes

Public declaration: `include/badger/system.h`, beside the
[processors](#processors). It reads what the machine is doing: its memory,
how busy its processors are, what this process uses, the processes that run,
the operating system, and how long the system has been up.

**Every function is a primitive** (principle 10). It asks the system one
thing, reports what the system said, and keeps nothing between calls. None
decides what a number means. A load, a share of memory, a process that uses
too much and what to do about it are the caller's to make of its readings.
The header has no productivity layer: a system monitor, and the bound a
service puts on its own use, are programs built from these functions.

| To learn | Call | Gives |
| --- | --- | --- |
| The machine's memory | `tb_system_get_memory` | `total_bytes`, `available_bytes` |
| What this process uses | `tb_system_get_process_usage` | `id`, `resident_bytes`, `peak_resident_bytes`, `user_nanoseconds`, `system_nanoseconds`, `running_nanoseconds` |
| How busy the processors are, together | `tb_system_get_processor_times` | `user_nanoseconds`, `system_nanoseconds`, `idle_nanoseconds` |
| How busy each processor is | `tb_system_list_processor_times` | The same, one entry for each |
| The processes that run | `tb_system_list_processes` | `id`, `parent_id`, `name`, `resident_bytes`, `user_nanoseconds`, `system_nanoseconds`, and `known` |
| The operating system | `tb_system_get_os` | `name`, `version`, `major`, `minor`, `patch`, `distribution` |
| How long the system has been up | `tb_system_get_uptime` | Nanoseconds |

Each returns a `tb_system_result`, which `tb_system_result_name` names:

| Result | Meaning |
| --- | --- |
| `TB_SYSTEM_OK` | The reading was taken. |
| `TB_SYSTEM_BUFFER_TOO_SMALL` | The caller's array cannot hold the list. Nothing was written, and the count says how many entries there are. |
| `TB_SYSTEM_UNAVAILABLE` | This system does not say: a Linux without `/proc`, an `ntdll.dll` without the function. Asking again gets the same answer. |
| `TB_SYSTEM_ACCESS` | The system refused this process the whole answer, as a sandbox may. One process whose details are refused is not this; see [the processes](#the-processes). |
| `TB_SYSTEM_NO_MEMORY` | The system ran out of memory or of handles while answering. |
| `TB_SYSTEM_OS_ERROR` | A failure that no other result names. |

What a call was to fill is unchanged when it fails. Every function is
thread-safe, allocates nothing that outlives the call, and needs no setup.

### Lists that fill an array

Three functions fill an array of the caller's: the processors, their times,
and the processes. Each takes the array's capacity and a place for a count.

- **An array with room** is filled, and the count is how many entries were
  written.
- **An array that is too small** is `TB_SYSTEM_BUFFER_TOO_SMALL`. The count
  is how many entries there are, and nothing is written: half a list of
  processes looks like a whole one.
- **No array, with a capacity of 0**, is how a caller counts.

```c
size_t count = 0;

(void)tb_system_list_processes(NULL, 0, &count);    /* Too small: count is set. */
tb_system_process *list = tb_calloc(count + 64, sizeof(*list));

while (tb_system_list_processes(list, count + 64, &count) == TB_SYSTEM_BUFFER_TOO_SMALL)
{
    list = tb_realloc(list, (count + 64) * sizeof(*list));
}
```

Processes start between the count and the list, so the array is given more
room than the count, and the call is made again while it is too small. A
program that reads the list every second keeps its array.

### Memory

```c
tb_system_memory memory = {0};

if (tb_system_get_memory(&memory) == TB_SYSTEM_OK)
{
    const uint64_t in_use = memory.total_bytes - memory.available_bytes;
}
```

`total_bytes` is the physical memory the system manages, a little less than
what is installed. `available_bytes` is what programs can still be given
without the system writing other programs' memory to disk: memory that is
free, and memory that holds what the system can drop or read again, such as
its cache of files. It is never more than the total.

**The numbers are of the machine.** A limit that a container puts on its
processes' memory is not counted, as a limit on processor time is not
counted among the [processors](#processors).

### This process

```c
tb_system_process_usage usage = {0};

if (tb_system_get_process_usage(&usage) == TB_SYSTEM_OK && usage.resident_bytes > limit)
{
    /* The service is over its bound: what it does about it is its own. */
}
```

| Field | Is |
| --- | --- |
| `id` | The system's number for the process, as the list of processes names it |
| `resident_bytes` | The physical memory it holds now: the working set on Windows, the resident set on Linux and macOS. Memory shared with other processes is counted in each. |
| `peak_resident_bytes` | The most that has been; never less than `resident_bytes` |
| `user_nanoseconds`, `system_nanoseconds` | Processor time its threads have spent in its own code, and that the system has spent for it. Counters: see [processor time](#processor-time). |
| `running_nanoseconds` | How long ago it started |

`running_nanoseconds` says how old the process is, and is not a clock. On
Windows and macOS it is the difference of two times of day, and jumps when
the clock is set; on Linux it is counted in ticks of 10 milliseconds. Time
something with [`tb_platform_clock_nanoseconds`](#clock).

### Processor time

The times are counters since the system started, in nanoseconds. One
reading says little. The difference of two says what happened between them:

```c
tb_system_processor_times before = {0};
tb_system_processor_times after = {0};

tb_system_get_processor_times(&before);
/* ... a second later ... */
tb_system_get_processor_times(&after);

const uint64_t busy = (after.user_nanoseconds - before.user_nanoseconds) +
                      (after.system_nanoseconds - before.system_nanoseconds);
uint64_t idle = 0;
if (after.idle_nanoseconds > before.idle_nanoseconds)
{
    idle = after.idle_nanoseconds - before.idle_nanoseconds;
}
/* The load is busy / (busy + idle), when the sum is not zero. */
```

| Field | Time spent | Windows | Linux, from `/proc/stat` | macOS |
| --- | --- | --- | --- | --- |
| `user_nanoseconds` | In programs' own code, at any priority | User time | `user` and `nice` | `CPU_STATE_USER` and `CPU_STATE_NICE` |
| `system_nanoseconds` | In the system's code, interrupts included | Kernel time less idle time | `system`, `irq` and `softirq` | `CPU_STATE_SYSTEM` |
| `idle_nanoseconds` | Doing nothing, waiting for a disk included | Idle time | `idle` and `iowait` | `CPU_STATE_IDLE` |

- **The total is the sum over the processors**: a second on a machine of
  eight processors adds eight seconds across the three counters.
- **The times are of the whole machine**, not only of the processors this
  process may use. `tb_system_list_processor_times` has an entry for each
  logical processor that is online, in the system's order. That is not the
  [list of processors](#the-list-of-processors), which holds only those the
  process may use, in the engine's order: there are at least as many entries
  here, and exactly as many where nothing confines the process.
- **The systems count in steps**: Windows in 100 nanoseconds, updated about
  every 16 milliseconds; Linux and macOS in ticks of 10 milliseconds. Two
  readings closer together than a step may be equal.
- **A counter does not go backwards**, with two exceptions, so a caller
  takes a difference only of a later reading that is not less.
  - Windows estimates the idle time and corrects its estimate. Read as
    fast as it can be, on the development laptop while it built, the idle
    time of all 32 processors was behind the reading before it 361 times in
    59,285, by up to a quarter of a second; the user's and the system's
    time never were. No counter stepped back on Linux in 229,384 readings
    of a Raspberry Pi, nor on macOS in 1,152,602 of the MacBook Pro.
  - macOS keeps each counter as a 32-bit count of ticks, which starts again
    from zero after 497 days of one kind of work on one processor.
- **Time that a hypervisor gave to another guest** (`steal` on Linux) is in
  none of the three, so on a crowded host they add up to less than the time
  that passed.
- **Linux's `iowait` alone may go backwards**, as the kernel documents; its
  sum with `idle` does not, which is why they are one counter here.

The same arithmetic on `tb_system_process_usage`, over the time between two
readings, is how many processors this process kept busy.

### The processes

```c
static tb_system_process list[4096];
size_t count = 0;

if (tb_system_list_processes(list, 4096, &count) == TB_SYSTEM_OK)
{
    for (size_t index = 0; index < count; index++)
    {
        if ((list[index].known & TB_SYSTEM_PROCESS_MEMORY) != 0)
        {
            show(list[index].name, list[index].resident_bytes);
        }
    }
}
```

The list is every process the system shows this one, at one moment, in the
system's order, unsorted and unfiltered. A process that ends while its
details are read is left out.

**A process whose details are refused is still listed.** Systems guard the
processes of other users and of the system itself. Such an entry has its
`id` and whatever else the system gave; `known` has a bit for each fact that
it gave, and a fact it withheld is zero, or an empty name. A zero whose bit
is set is a zero that the system reported. A refused process is never a
failure of the call, and is never left out.

| Bit of `known` | Fact | Windows | Linux | macOS |
| --- | --- | --- | --- | --- |
| `TB_SYSTEM_PROCESS_NAME` | `name` | Always | Always, unless the process gave itself an empty one | Always: from the kernel's table of processes where `libproc` refuses |
| `TB_SYSTEM_PROCESS_PARENT` | `parent_id` | Always | Always | As the name |
| `TB_SYSTEM_PROCESS_MEMORY` | `resident_bytes` | Refused for protected processes, and for the idle process | Always | Refused for other users' processes, unless this one is privileged |
| `TB_SYSTEM_PROCESS_TIMES` | `user_nanoseconds`, `system_nanoseconds` | As memory | Always | As memory |

On the development laptop 321 of 322 processes give everything. On the
MacBook, asked by an ordinary user, 342 of 1,079 give only a name and a
parent.

- **`name`** is the program's file name, without a directory, in UTF-8. The
  systems keep names of different lengths: Windows the whole file name,
  Linux 15 bytes, macOS 32, or 16 of a process whose details it refuses. A
  name too long for the entry is cut between characters. A process may name
  itself with bytes that are not text; each such byte, and each control
  character, is given as `?`.
- **`id`** names a process only while it lives. The system gives the number
  to another afterwards.
- **`parent_id`** is 0 for a process that has none. On Windows the parent
  may have ended, and its number may be another process's by now.
- **What a system hides altogether is not listed**, and cannot be: a Linux
  whose `/proc` is mounted with `hidepid` shows a process only its user's.

### The operating system

| System | `name` | `version` | `major`.`minor`.`patch` | `distribution` |
| --- | --- | --- | --- | --- |
| The development laptop, Windows 11 | `Windows` | `10.0.26300` | 10.0.26300 | empty |
| The MacBook Pro | `macOS` | `27.3` | 27.3.0 | empty |
| A Raspberry Pi, Debian 13 | `Linux` | `6.18.65+rpt-rpi-v8` | 6.18.65 | `Debian GNU/Linux 13 (trixie)` |

- **`name`** is the family, the same for every version: `Windows`, `macOS`
  or `Linux`.
- **`version`** is as the system writes it, and the three numbers are those
  it begins with. On Windows it is the kernel's version and build, in which
  Windows 11 is 10.0 with a build of 22000 or more. On macOS it is the
  product's version. On Linux it is the kernel's release.
- **`distribution`** is, on Linux, what `/etc/os-release` (or
  `/usr/lib/os-release`) names the distribution for people: its
  `PRETTY_NAME`, else its `NAME`. It is empty where neither file is there,
  and on Windows and macOS.

**Windows is asked through `RtlGetVersion`.** The functions of `kernel32.dll`
that give a version answer by the program's manifest: to a program that does
not declare the Windows it was written for, `GetVersionExW` says Windows 8
(6.2). The engine does not call them. Where `ntdll.dll` cannot be had,
`version` is empty and the numbers are zero, and the call still succeeds
with the name.

**The system is the one that runs the process.** A Windows program under
Wine or Proton is told the Windows that they present, not the Linux beneath.
To choose a code path, ask for the capability and not for the version.

### Uptime

`tb_system_get_uptime` gives how long ago the system started, the time it
spent asleep included. On Windows a shutdown with fast startup is not a
start, and the count goes on from the last restart. On macOS it is the
difference of two times of day, so it jumps when the clock is set. It is not
a clock either: time something with
[`tb_platform_clock_nanoseconds`](#clock).

### Where the readings come from

| Reading | Windows | Linux / Steam Deck | macOS |
| --- | --- | --- | --- |
| Memory | `GlobalMemoryStatusEx` | `/proc/meminfo`: `MemTotal`, `MemAvailable` | `sysctl` `hw.memsize`; `host_statistics64` (`HOST_VM_INFO64`): free and inactive pages |
| This process | `K32GetProcessMemoryInfo`, `GetProcessTimes` | `/proc/self/status`: `VmRSS`, `VmHWM`; `getrusage`; `/proc/self/stat` and `CLOCK_BOOTTIME` for its age | `task_info` (`MACH_TASK_BASIC_INFO`); `getrusage`; `proc_pidinfo` (`PROC_PIDTBSDINFO`) for its age |
| Processor times, together | `GetSystemTimes` | The first line of `/proc/stat` | The sum of each processor's |
| Processor times, each | `NtQuerySystemInformationEx` (`SystemProcessorPerformanceInformation`), for each processor group | The `cpuN` lines of `/proc/stat` | `host_processor_info` (`PROCESSOR_CPU_LOAD_INFO`) |
| Processes | A Toolhelp snapshot; then `OpenProcess` with `PROCESS_QUERY_LIMITED_INFORMATION`, `K32GetProcessMemoryInfo` and `GetProcessTimes` for each | The numbered directories of `/proc`; then `/proc/<id>/stat` for each | `proc_listallpids`; then `proc_pidinfo` (`PROC_PIDTBSDINFO`, `PROC_PIDTASKINFO`) for each, and `sysctl` `KERN_PROC_PID` for one the first refuses |
| Operating system | `RtlGetVersion` | `uname`; `/etc/os-release` | `sysctl` `kern.osproductversion` |
| Uptime | `GetTickCount64` | `clock_gettime(CLOCK_BOOTTIME)` | `sysctl` `kern.boottime`, and the time of day |
| Selected implementation | `src/platform/win32/system_info.c` | `src/platform/linux/system_info.c`, `system_proc.c` | `src/platform/macos/system_info.c` |

**No library is linked for any of it.** On Windows the functions of
`kernel32.dll` are the base system's; `ntdll.dll`'s are found through
[`badger/library.h`](#shared-libraries) at each call that needs them, and the
library is closed again. On macOS `libproc` and the Mach calls are part of
`libSystem`. On Linux everything is a file or a system call.

| What is missing | Then |
| --- | --- |
| `ntdll.dll` lacks `NtQuerySystemInformationEx`, as an emulator's may | The older `NtQuerySystemInformation` is asked, which says it for the one processor group there is. On a machine of several groups, each processor's times are `TB_SYSTEM_UNAVAILABLE`; the total is still read. |
| Linux has no `/proc`, as a `chroot` may not | Memory, processor times, this process's usage and the processes are `TB_SYSTEM_UNAVAILABLE`. The operating system and the uptime are still read. |
| A Linux kernel before 3.14, which writes no `MemAvailable` | Available memory is `MemFree`, `Buffers` and `Cached` together. |
| Linux has no `/etc/os-release` | `distribution` is empty. |
| A macOS before 10.13.4, which keeps no `kern.osproductversion` | `version` is empty and the numbers are zero. |

**Units become nanoseconds and bytes in one place.** Windows counts time in
units of 100 nanoseconds; Linux and macOS count processors' time in ticks,
whose length `sysconf(_SC_CLK_TCK)` gives; Linux counts memory in kilobytes
and pages. macOS keeps the times of other processes in the units of its
clock, which on Apple silicon are not nanoseconds: they are converted with
`mach_timebase_info`. A count is multiplied without overflow on the way,
and an answer too large for 64 bits is the largest there is
(`src/platform/shared/system_text.c`).

**What Linux writes is read apart from the reading of it.** The text of
`/proc/stat`, `/proc/meminfo`, `/proc/<id>/stat`, `/proc/<id>/status` and
`/etc/os-release` goes to functions that touch no system
(`src/platform/linux/system_proc.c`), so `tests/platform/system_text_test.c`
gives them, on every platform, text that no machine on a desk writes: a
process named `a) S 99 (b`, a kernel that writes four kinds of work, a file
cut where its buffer ended. A process's name is between the first `(` of its
line and the last `)`, since a process may put anything in its own name.

`tests/platform/system_info_test.c` asks the real system on each platform
and checks what holds on any machine: memory that is some and no more than
there is, counters of work that do not go backwards and that move while the
case works, a list of processes that has the asking process in it under its
own id, entries that say what is known of them, lists that leave an array
that is too small alone, and eight threads asking at once.

## Random bytes

Public declaration: `include/badger/random.h`, `tb_random_bytes(void *,
size_t)`. It fills a buffer with bytes from the system's generator for
cryptography, for keys, nonces, and salts: what no one may guess or repeat.

| Platform | Source |
| --- | --- |
| Windows | `BCryptGenRandom` with the system's preferred generator, from `bcrypt.dll`, loaded through `badger/library.h` the first time it is needed so no program links `bcrypt.lib` |
| Linux | `getrandom`, which waits only until the kernel's generator is seeded at boot |
| macOS | `arc4random_buf`, which cannot fail |
| Other | "not implemented": standard C has no source fit for a key |

An empty request succeeds. If the generator is unavailable or reports an
error, the call returns false and the caller must discard the buffer.
It is thread-safe and needs no setup.

These bytes cannot be seeded, so nothing that must repeat (a test, a
simulation, a replay) may use them; those use a [generator](random.md) and
record its seed.

## Command-line arguments

Public declaration: `include/badger/process.h`. `tb_process_get_arguments`
gives a program its arguments as UTF-8, the program's name first, and
`tb_process_release_arguments` lets them go.

| Platform | Source |
| --- | --- |
| Windows | `GetCommandLineW`, split by `CommandLineToArgvW` and converted from UTF-16; an unpaired surrogate becomes U+FFFD |
| Linux, macOS | `main`'s own `argc` and `argv`, unchanged: the bytes the program was started with, which for a file name need not be UTF-8 |
| Other | "not implemented" |

On Windows the C runtime gives `main` its arguments in the ANSI code page,
so a name outside it arrives as question marks; this is the way around that.
`CommandLineToArgvW` splits quotes and backslashes as the C runtime does in
all but rare cases. A program passes the result to `tb_cli_parse()`
([command lines](command-line.md)), as `tb_host_main()` does.

### Output to a file

`tb_process_write_output_to` sends standard output and standard error to a
file for the rest of the process, for a program whose streams nothing reads
([logging](logging.md#writing-the-log-to-a-file)). It moves the C runtime's
`stdout` and `stderr` and the system's own streams together, so a crash
report lands in the same file, in order, and it leaves both unbuffered.

| Platform | How |
| --- | --- |
| Windows | `CreateFileW`, shared for reading and writing, made a C runtime descriptor and duplicated onto the C standard streams with `_dup2`, reopening detached streams first; `SetStdHandle` for the standard handles |
| Linux, macOS | `open`, duplicated onto descriptors 1 and 2 with `dup2` |
| Other | "not implemented" |

### Standard streams

`tb_process_write` writes UTF-8 to standard output or standard error, and
`tb_process_read_input` reads standard input. A command-line tool's `STDIN`,
`STDOUT` and `STDERR` are these ([tools](tools.md)). Writes go to the
system's stream at once, beneath the C runtime's buffers, so a caller that
also prints with `tb_fmt_print` calls `tb_fmt_flush` first, as the script
console does; a process with no stream, started detached, writes nowhere.

| Platform | How |
| --- | --- |
| Windows | A console is written with `WriteConsoleW` and read with `ReadConsoleW`, as UTF-16, so it shows UTF-8 whatever its code page; a line typed ends in `"\n"`, and Ctrl+Z at a line's start ends the input. A file or a pipe is written with `WriteFile` and read with `ReadFile`, byte for byte; a pipe's writer closing it is its end |
| Linux, macOS | `write` on descriptors 1 and 2, and `read` on descriptor 0, each again when a signal interrupts it |
| Other | "not implemented" |

### The working directory and the terminal

`tb_process_current_directory` gives the process's working directory as an
absolute UTF-8 path, measured first when the buffer is too small, and
`tb_process_set_current_directory` changes it, as `go -C` and `git -C` do
before they run a command. `tb_process_input_is_terminal` says whether a
person can be typing at standard input, so that a command asks its
questions only then, as `npm init` does, and takes its defaults otherwise;
`tb_process_output_is_terminal` says whether one is reading standard
output, so that a command colors it only then. `tb_process_is_discarded`
says whether what is written to a stream is lost, as a program started from
a desktop finds, so that a game keeps its log in a file only then.

| Platform | Directory | Terminal | Discarded |
| --- | --- | --- | --- |
| Windows | `GetCurrentDirectoryW` and `SetCurrentDirectoryW` | A character device with a console mode: `GetFileType` and `GetConsoleMode`, so `NUL` is not one | No standard handle, or a character device without a console mode |
| Linux, macOS | `getcwd` and `chdir` | `isatty` | The descriptor is closed, or is `/dev/null` by `fstat` |
| Other | "not implemented" | "not implemented" | "not implemented" |

## Running another program

Public declaration: `include/badger/process.h`. `tb_process_run` runs
another program and waits for it to end, as `badger new` runs `git` and
`badger build` will run CMake and the compiler. A `tb_process_command`
names:

- **the program**: a name such as `git`, looked for in `PATH`'s directories
  and nowhere else, never the current directory; or a path, used as it is;
- **its arguments**, a list, never one string for a shell to split: each
  reaches the child exactly, spaces, quotes and backslashes included;
- **the directory it starts in**, and its **whole environment**, or the
  parent's;
- **each standard stream**: the parent's own (`INHERIT`), kept for the
  outcome (`CAPTURE`, for output and error), or nothing (`NULL`);
- **a time limit**, past which the child is ended.

The outcome says how it ended: it **exited**, with its exit code; it was
**not found**; it **could not be started**; it ran **past its time**; or
**waiting failed**. Captured output is read while the child runs, so a child
that writes much to both streams never blocks on a full pipe, and comes back
terminated, for `tb_process_outcome_release` to free.

A child is given its three standard streams and nothing else of its
parent's: no other handle or descriptor leaks into it.

| Platform | How |
| --- | --- |
| Windows | `CreateProcessW`, with a command line quoted so that `CommandLineToArgvW` and the C runtime give back each argument exactly; a name without an extension is looked for with `.exe`; the three handles passed in a `PROC_THREAD_ATTRIBUTE_HANDLE_LIST`; captured pipes read by a thread each; `TerminateProcess` past the time limit |
| Linux | `posix_spawn`, with `posix_spawn_file_actions_addclosefrom_np` and `posix_spawn_file_actions_addchdir_np`; captured pipes read with `poll`; `SIGKILL` past the time limit. A child ended by a signal exits with 128 plus the signal, as a shell says |
| macOS | The same, with `POSIX_SPAWN_CLOEXEC_DEFAULT` and `posix_spawn_file_actions_addinherit_np` in place of closing from descriptor 3. A build whose minimum macOS is 26 or later changes directory with the standard `posix_spawn_file_actions_addchdir`, which replaces the `_np` form there |
| Other | "not implemented" |

The tests run `tb_process_child`, a program in standard C built beside them,
with arguments full of spaces, quotes and backslashes, exit codes, captured
and discarded streams, a megabyte on each stream at once, a directory, an
environment, empty input and a time limit. On Windows they also split every
command line back with `CommandLineToArgvW`; on Linux and macOS they check
a signal's exit code and that no descriptor leaks.

## A message box

Public declaration: `include/badger/message_box.h`. `tb_message_box_show` shows a
message in the system's own box with one button and waits for its user, with no window
system, window or renderer: what a game can still do when it could not start.
`tb_message_box_tell_failure`, its productivity layer, shows a failure only where
standard output and error are both discarded, as those of a program started from a
desktop are, and so holds up no script, service or test.

| Platform | Source |
| --- | --- |
| Windows | `MessageBoxW`, from `user32.dll` loaded when a box is shown; unavailable to a service, whose window station has no screen |
| macOS | `CFUserNotificationDisplayAlert`, from CoreFoundation loaded when a box is shown, which needs neither an application object nor the main thread |
| Linux | The desktop's dialog program, given the message as an argument with no shell between: `kdialog` first on KDE, else `zenity`, then the other; unavailable with neither, or with no `WAYLAND_DISPLAY` or `DISPLAY` |
| Other | "not implemented": standard C has only its streams |

The application runner shows one once everything is closed, when a failure ended a
window's run (`tb_app_desc::no_message_box` turns it off), and so does
`tb_host_play()` for a game (`tb_host_game::no_message_box`), naming the `log.txt`
that holds the rest.

## The environment

Public declaration: `include/badger/environment.h`. A program reads, sets,
removes and lists its environment variables, as UTF-8 on every platform.

| Function | What it does |
| --- | --- |
| `tb_environment_get` | Reads a variable into the caller's buffer, and says how long it is when the buffer is too small or absent |
| `tb_environment_get_string` | Reads it into a string from an allocator, for a value of unknown length |
| `tb_environment_set` | Sets a variable; an empty value sets it to nothing, which is not the same as removing it |
| `tb_environment_unset` | Removes one; removing what is not set succeeds |
| `tb_environment_visit` | Calls a function with each name and value, until it returns false |

All of it is the **primitive layer**. Its productivity counterpart is a
command line's declaration: an option that names a variable takes its value
from it ([command lines](command-line.md#environment-and-config-files)).

Not set is a result, `TB_ENVIRONMENT_NOT_SET`, and not a failure. A name
that is empty or holds `=` is `TB_ENVIRONMENT_INVALID`, and changes
nothing.

| Platform | How |
| --- | --- |
| Windows | UTF-16 in the system, converted at the boundary; a name is matched whatever its case, and text that is not UTF-8 is refused. Read with `GetEnvironmentVariableW` and listed with `GetEnvironmentStringsW`, without the entries the system keeps for itself, whose names begin with `=`. Changed with `_wputenv_s`, which changes the C runtime's copy and the system's together, so that `getenv` agrees; a variable set to nothing is the system's alone, since the runtime cannot hold one |
| Linux, macOS | The C library's `getenv`, `setenv`, `unsetenv` and `environ`: bytes, passed on as they are, with names matched exactly |
| Other | "not implemented" |

**Threading.** Reading is thread-safe with reading. Changing the
environment is externally synchronized with every other use of it in the
process, the C library's `getenv` included: on Linux and macOS the C
library's environment has no lock, so a program sets its variables at its
start, before it has other threads. A program that links the shared library
with a C runtime of its own on Windows, as the static runtime is, has a
`getenv` of its own, which reads the copy its runtime made at startup; the
library's own readers see every change.

## Being asked to stop

Public declaration: `include/badger/shutdown.h`. Ctrl+C, a request to
terminate, a terminal that hangs up, a console that is closed and a session
that ends each end a process where it stands. A program that holds this
interface is told instead, and stops in its own time: it finishes a file,
ends a child, removes a lock.

```c
if (tb_shutdown_acquire() != TB_SHUTDOWN_OK) { ... }
while (tb_shutdown_requested() == TB_SHUTDOWN_NONE)
{
    ...one piece of work...
}
...put things away...
tb_shutdown_release();
```

| Function | What it does |
| --- | --- |
| `tb_shutdown_acquire`, `tb_shutdown_release` | Hold the interface and give it up. It is counted, so a library and its program each hold it; the first holder installs the handlers and the last puts back those that were there |
| `tb_shutdown_requested` | The reason of the first request, or `TB_SHUTDOWN_NONE`: one atomic load, for a loop to ask each time round |
| `tb_shutdown_request_count` | How many requests have come |
| `tb_shutdown_wait` | Waits for a request, or for a time: what a daemon's main thread does |
| `tb_shutdown_request` | Asks the program itself to stop, as though the system had: for a quit command, and for tests |
| `tb_shutdown_clear` | Forgets the requests, for a program that hears one and goes on |
| `tb_shutdown_set_limit` | How many of the system's requests are taken before one is given back to it: with 1, a second Ctrl+C ends a program that has not stopped |
| `tb_shutdown_listen`, `tb_shutdown_unlisten` | A function called for each request as it is delivered, never in a signal's handler |

All of it is the **primitive layer**: it records a request and wakes who
waits, and stops nothing. Its productivity counterpart is
`tb_cancel_create_for_shutdown()` ([streams](streams.md#cancellation)),
which makes a token that a request cancels, and sets the limit to 1. An
application runner that turns a request into its own quit asks
`tb_shutdown_requested()` once a frame.

| Reason | Linux, macOS | Windows |
| --- | --- | --- |
| `TB_SHUTDOWN_INTERRUPT` | `SIGINT` | `CTRL_C_EVENT` |
| `TB_SHUTDOWN_TERMINATE` | `SIGTERM` | `CTRL_BREAK_EVENT` |
| `TB_SHUTDOWN_HANGUP` | `SIGHUP` | `CTRL_CLOSE_EVENT` |
| `TB_SHUTDOWN_SESSION_END` | none: the system sends `SIGTERM` | `CTRL_LOGOFF_EVENT`, `CTRL_SHUTDOWN_EVENT` |
| `TB_SHUTDOWN_REQUESTED` | `tb_shutdown_request()` | `tb_shutdown_request()` |

| Platform | How |
| --- | --- |
| Windows | `SetConsoleCtrlHandler`. The system calls the handler on a thread it makes, which records the request, wakes the waiters and calls the listeners itself. A program with no console hears nothing here: its window's close is the window system's |
| Linux, macOS | `sigaction` for the three signals, each saved. The handler stores to atomics and writes one byte to a pipe, and nothing else; a thread that runs while the interface is held reads the pipe, wakes the waiters and calls the listeners. A call the signal interrupts is restarted (`SA_RESTART`), since the program goes on |
| Other | "not implemented" |

**What cannot be heard.** `SIGKILL`, and ending a process from the Task
Manager, reach no program. `SIGQUIT` is left alone on purpose, so that it
still ends a program that does not stop.

**Windows ends the process anyway** after a console is closed, a user logs
off or the system shuts down: when the control handler returns, and about
five seconds after the event whatever it does. The handler therefore holds
its thread for `TB_SHUTDOWN_WINDOWS_GRACE_MILLISECONDS` (four seconds), in
which the program stops and returns from `main` with a status of its own,
and then returns to the handlers registered before it. A program still
running after that is ended by the system.

**It keeps the handlers that were there.** A signal that was ignored when
the interface was acquired stays ignored, as `nohup` expects. A request past
the limit goes to the handler that was there before, which ends the process
unless the program set one. When another handler was installed over the
interface's and the interface is released, that handler is left in place,
and the interface's own, if it is called on, passes the signal to the one it
replaced.

**With a raw terminal.** A [terminal](terminal.md) in raw mode has handlers
of its own, which put its mode back before the process is ended. Both may
be installed, in either order: a request is recorded and the process goes
on. Where the terminal went raw after the interface was acquired, its
handler runs first: the terminal is cooked again by the time the program
hears of the request. Where the terminal went raw first, it is still raw,
and the program leaves raw mode as it stops. On Windows the system calls
the handlers itself, the last registered first, and the console's modes are
put back by the terminal's handler once this one returns, or as the
process exits. The [crash handler](#crashes) catches other signals, and
neither disturbs the other.

The tests raise requests through `tb_shutdown_request()` on every platform;
raise `SIGINT`, `SIGTERM` and `SIGHUP` at their own process on Linux and
macOS, with a handler of their own before and after the interface's and
with a raw pseudo-terminal in both orders; and call the control handler
with each console event on Windows.

## Shared libraries

Public declaration: `include/badger/library.h`. `tb_library_open` loads a
shared library at run time, `tb_library_find_function` and
`tb_library_find_data` find what it exports, `tb_library_bind` fills a table
of functions at once, and `tb_library_close` lets it go.

**What goes through it.** The engine calls the platform's graphics,
windowing, and audio libraries (Direct3D, DXGI, Vulkan, OpenGL, Metal, X11,
Wayland, PipeWire, and others) through this interface rather than linking
them, and later the vendor libraries (DLSS, FSR, XeSS, Reflex). Most of
these are part of the system already, so the engine ships none of them, and
a program that links the engine starts on a machine that lacks one: the
backend that needs it reports itself unavailable, and the engine falls back.
The foundation check (`tools/check_foundation.py`) refuses `LoadLibrary`,
`GetProcAddress`, `dlopen`, and `dlsym` outside `src/platform/`.

**Every load says where it looks**, and none uses the system's default
search order:

| Search | Windows | Linux | macOS |
| --- | --- | --- | --- |
| `TB_LIBRARY_SEARCH_SYSTEM` | The system directory, by full path | The dynamic linker's search, by a file name such as `libX11.so.6` | `/usr/lib/<name>`, or `/System/Library/Frameworks/<Name>.framework/<Name>` |
| `TB_LIBRARY_SEARCH_APPLICATION` | The executable's directory, by full path | The same | The same |
| `TB_LIBRARY_SEARCH_PATH` | One absolute path | The same | The same |

- **No planted library is loaded.** A name is never looked for in the
  working directory or `PATH`. On Windows every load is by full path, so a
  module of the same name already loaded from elsewhere is not taken for the
  one meant; the libraries the loaded one depends on come from beside it or
  from the system directory. A relative path is refused.
- **Linux names libraries by their major version.** `libX11.so.6` is the
  library a player's system has; `libX11.so` belongs to the development
  packages, and may be a version the engine was not written for. The
  dynamic linker's search includes `LD_LIBRARY_PATH`, as the Steam runtime
  expects.
- **A library is complete or not loaded.** Linux and macOS open with
  `RTLD_NOW`, so a symbol the library needs and no loaded library has fails
  the open, not a call in the middle of a frame; and with `RTLD_LOCAL`, so
  its symbols do not take the place of another library's. Windows shows no
  dialog box for a damaged library.
- **An exact path is exact.** Windows adds `.dll` to a name without an
  extension; the adapter prevents it.

**Every failure is the caller's to handle.** Nothing in the interface ends
the process. A call returns a `tb_library_result` and, when asked, fills a
`tb_library_error` with a message that names the library or symbol and gives
the system's reason:

| Result | Meaning |
| --- | --- |
| `TB_LIBRARY_INVALID` | The name cannot be used with its search; nothing was looked for |
| `TB_LIBRARY_UNAVAILABLE` | The library is missing, or there but unusable: another architecture, a missing dependency, an unresolved symbol |
| `TB_LIBRARY_SYMBOL_MISSING` | The library does not export the symbol; `tb_library_bind` names every required one that is missing |
| `TB_LIBRARY_NO_MEMORY` | The system ran out of memory or another resource |

```
libwayland-client.so.0: missing wl_proxy_marshal_flags, wl_proxy_get_version
```

Functions and data are found by separate calls, because standard C converts
neither kind of pointer to the other. A function comes back as
`tb_library_function`, which the caller converts to the function's real
type.

Opening and finding are thread-safe; the system counts the opens of a
library, and each is closed. What was found in a library stays valid until
it is closed. The tests load a library the build puts beside them
(`tests/platform/library_fixture.c`) on every platform, and one of the
system's on each.

## DXC

Public declaration: `include/badger/dxc.h`. DXC, Microsoft's HLSL compiler,
is the only compiler that writes DXIL, the bytecode D3D12 runs.
`tb_dxc_open` loads it, `tb_dxc_compile` compiles HLSL into a signed DXIL
container, `tb_dxc_release` lets a compile's output go, and `tb_dxc_close`
unloads it. `tb_dxc_version` names the DXC loaded, its compiler's version and
commit and its validator's version, as `IDxcVersionInfo2` tells them
(`dxcompiler 1.8 (4792, 23992152) dxil 1.8`): the
[shader cache](shader-cache.md) keys on it. The shader module compiles for D3D12 through it (see
[Shaders](shaders.md#compiling-for-d3d12-dxil)); most code calls
`tb_shader_compile` instead.

| Platform | Selected implementation | Behavior |
| --- | --- | --- |
| Windows | `src/platform/win32/dxc.c` | Loads `dxcompiler.dll` and `dxil.dll` at run time, and calls `IDxcCompiler3` through COM's C binding |
| Linux / Steam Deck | `src/platform/posix/dxc.c` | Unavailable: DXIL runs only on D3D12 |
| macOS | `src/platform/posix/dxc.c` | The same |

**Where Windows finds DXC.** DXC is not part of Windows, and the engine does
not ship it. Both libraries come from one directory, the first that has both:

1. the executable's directory (`TB_LIBRARY_SEARCH_APPLICATION`), where a game
   or a tool puts a copy of its own;
2. the Windows SDK's redistributable directory, `Redist\D3D\x64` (`arm64` on
   ARM) under the SDK's root, by its full path. The root is the registry's
   `KitsRoot10` value of `HKLM\SOFTWARE\Microsoft\Windows Kits\Installed
   Roots`, read with `RegGetValueW` from `advapi32.dll`, itself loaded from
   the system directory.

`dxil.dll` is loaded first. `dxcompiler.dll` loads it by name to sign what it
compiles, and so finds the one already loaded, from the same directory.
D3D12 refuses DXIL that is not signed. Development builds therefore compile
shaders at run time wherever the Windows SDK is installed. A shipped game,
whose shaders are compiled when it is built, needs no DXC.

**Unavailable, never fatal.** A machine without DXC, or a directory with one
library and not the other, gives `TB_DXC_UNAVAILABLE`. Its message says where
DXC was looked for and what to do, and the renderer falls back to a backend
that needs no DXIL. On Linux and macOS DXC is always unavailable, and this is
not "not implemented": DXIL runs only on D3D12, which only Windows has. Those
systems lack the capability; no work is missing, as for DLSS on macOS. (DXC
builds for Linux too; compiling DXIL there, to cook a Windows game, can come
later.)

**The COM interface from C.** The Windows SDK's `dxcapi.h` declares DXC's
interfaces only for C++. `src/platform/win32/dxc_api.h` declares the part the
engine calls for C, as COM does: a struct whose first member points to the
table of functions, in the order of `dxcapi.h`, with its GUIDs.

**A compile** makes a compiler of its own, so compiles run on any number of
threads with one `tb_dxc`. It reads no file (its source has no `#include`)
and is always HLSL 2021. It is optimized (`-O3`), or with `TB_DXC_DEBUG`
unoptimized, with the debug information embedded (`-Od -Zi -Qembed_debug`).
The output holds the container and DXC's messages until it is released.

## D3DCompiler

Public declaration: `include/badger/d3dcompiler.h`. D3DCompiler, the HLSL
compiler that is part of Windows, compiles HLSL of Shader Model 5 into DXBC,
the bytecode D3D11 runs. `tb_d3dcompiler_open` loads it,
`tb_d3dcompiler_compile` compiles HLSL into a DXBC container,
`tb_d3dcompiler_release` lets a compile's output go, and
`tb_d3dcompiler_close` unloads it. `tb_d3dcompiler_version` names the library
loaded by its file version (`d3dcompiler_47 10.0.26100.1`), which the
[shader cache](shader-cache.md) keys on. The shader module compiles for
D3D11 through it (see [Shaders](shaders.md#compiling-for-d3d11-dxbc)); most
code calls `tb_shader_compile` instead.

| Platform | Selected implementation | Behavior |
| --- | --- | --- |
| Windows | `src/platform/win32/d3dcompiler.c` | Loads `D3DCompiler_47.dll` from the system directory at run time, and calls its `D3DCompile` |
| Linux / Steam Deck | `src/platform/posix/d3dcompiler.c` | Unavailable: DXBC runs only on D3D11 |
| macOS | `src/platform/posix/d3dcompiler.c` | The same |

**Where Windows finds it.** `D3DCompiler_47.dll` is part of every Windows
since 8.1, and is loaded from the system directory alone
(`TB_LIBRARY_SEARCH_SYSTEM`): the engine ships no copy, and a copy beside the
executable is never looked at. Its version is read from the version
resource of the module that holds `D3DCompile`, in place, so nothing more is
loaded to name it. The SDK's `d3dcompiler.h` does not compile as C with every
warning on, so the adapter declares the entry point and the flags it passes.

**Unavailable, never fatal.** A system directory without the library gives
`TB_D3DCOMPILER_UNAVAILABLE`, which the renderer reports and falls back
from. On Linux and macOS it is always unavailable, and this is not "not
implemented": DXBC runs only on D3D11, which only Windows has.

**A compile** is thread-safe, and reads no file (its source has no
`#include`). It is strict (`D3DCOMPILE_ENABLE_STRICTNESS`) and optimized
(`/O3`), or with `TB_D3DCOMPILER_DEBUG` unoptimized with debug information
(`/Od /Zi`). The output holds the container and the compiler's messages,
`name(line,column): error X3004: ...`, until it is released.

## Windows and gamepads

Two interfaces are built on the foundation modules rather than beneath
them, and each has a page of its own: [windows and displays](windows.md)
(`window.h`) and [gamepads](gamepad.md) (`gamepad.h`). Each is a shared
front, `src/platform/shared/window.c` and `gamepad.c`, over a backend of each
adapter: Win32, and XInput with raw HID, on Windows; Wayland, X11 and evdev on
Linux; Cocoa and the GameController framework on macOS.

## Terminals

The terminal interface (`terminal.h`) is built on the foundation modules too,
and has a page of its own: [terminals](terminal.md). Its front,
`src/terminal/terminal.c`, holds the decoder of what terminals send and the
virtual terminal, over a driver of each adapter: the Console API on Windows
(`src/platform/win32/terminal.c`), and termios on Linux and macOS
(`src/platform/posix/terminal.c`).

## Audio output

The audio device interface pulls interleaved float samples from the game.
It uses WASAPI on Windows, PipeWire or ALSA on Linux, and Core Audio on macOS.
See [audio devices](audio.md) for device selection, callback lifetime and latency.

## Directory watching

Public declarations: `include/badger/watch.h` (the platform interface) and
`include/badger/watcher.h` (the watcher over it).

A watch is one directory, or one directory and everything beneath it. The
system records what is created, modified, removed and renamed there, and the
caller reads the records as events when it chooses to:

```c
tb_watch *watch = NULL;
tb_watch_event event = {0};
const tb_watch_options options = {.recursive = true};

if (tb_watch_open(directory, &options, &watch) == TB_WATCH_OK)
{
    while (tb_watch_next(watch, TB_WATCH_WAIT_FOREVER, &event) == TB_WATCH_OK)
    {
        note_change(event.kind, event.path.data);
    }
    tb_watch_close(watch);
}
```

| Function | Layer | What it does |
| --- | --- | --- |
| `tb_watch_open`, `tb_watch_close` | Primitive | Start and stop watching a directory. |
| `tb_watch_next` | Primitive | The next event, waiting up to a time for one; with a time of zero, a poll. |
| `tb_watcher_open`, `tb_watcher_close` | Productivity | The same directory, reported as settled changes. |
| `tb_watcher_next` | Productivity | The next path that has been quiet for the quiet period. |
| `tb_watcher_pending_count` | Productivity | How many paths have not settled yet. |
| `tb_watcher_is_pending` | Productivity | Whether one path has changed and not settled yet. |

**No thread is started.** The thread that calls `tb_watch_next` reads from
the system and waits as long as it is told to. A program with a loop of its
own polls once in each turn; a service gives a thread to it, or polls from a
[job that repeats](jobs.md#jobs-that-run-later-and-again).

**Events.** A path is relative to the watched directory, UTF-8, with `/`
between names on every system, and valid until the next call that names the
watch.

| Kind | Meaning |
| --- | --- |
| `TB_WATCH_CREATED` | A file or a directory appeared: made, or moved in from outside. |
| `TB_WATCH_MODIFIED` | A file's contents or size changed. A directory is never reported modified. |
| `TB_WATCH_REMOVED` | A file or a directory is gone: removed, or moved out. |
| `TB_WATCH_RENAMED` | A new name inside the watched directories; `old_path` is the name it had. |
| `TB_WATCH_OVERFLOW` | Changes were lost: scan the directory again. |

**An overflow says to scan again.** Every system keeps what it has not
handed over in a buffer of limited size. When more happens than it holds,
changes are lost and the system says so. `buffer_size` makes the buffer
larger; reading more often empties it sooner.

**When the watched directory itself is removed**, `tb_watch_next` gives the
events that were read before, then returns `TB_WATCH_NOT_FOUND`, and goes on
returning it.

| | Windows | Linux and Steam Deck | macOS |
| --- | --- | --- | --- |
| Native API | `ReadDirectoryChangesW`, overlapped, on the directory's handle | inotify | FSEvents, through CoreServices and CoreFoundation loaded at run time |
| How the caller's thread waits | `WaitForSingleObject` on the read's event | `poll` on the inotify descriptor | A condition variable that the stream's callback wakes |
| Beneath the directory | Asked of the system | A watch for each directory, added as directories appear | Always; filtered when not asked for |
| A rename as one event | Always | When one read hands over both halves, which is the rule | When the two names are reported one after the other |
| An overflow is | A read that completes empty, or `ERROR_NOTIFY_ENUM_DIR` | `IN_Q_OVERFLOW` | `MustScanSubDirs`, or the watch's own buffer filling |
| `buffer_size` is | The buffer of `ReadDirectoryChangesW` | What one read takes | What the watch keeps while the caller does not read |

What the systems do differently, and the interface does not hide:

- **Linux watches one directory at a time.** A recursive watch adds a watch
  for each subdirectory, and for each that appears. What is made in a new
  directory before its watch is in place raises no event, so the adapter
  lists the directory once it is watched and reports what it finds as
  created: a file may be reported created twice, and one that came and went
  in that moment is never reported. A subdirectory that the process may not
  read is not watched. The system limits the watches of a user
  (`fs.inotify.max_user_watches`): opening a tree that needs more fails with
  `TB_WATCH_NO_MEMORY`, and a directory that appears later and cannot be
  watched is reported as an overflow.
- **macOS delivers on a dispatch queue of the system's.** The engine starts
  no thread, and what the system delivers waits in the watch until the
  caller reads it. FSEvents merges what happened to one path within a
  moment, so a file that is modified soon after it was made may be reported
  created again. Events arrive within about 20 ms.
- **Windows reports a change of a file's times alone** as a modification;
  the others do not. It may name a file by its short (8.3) name when the
  change was made through that name.
- **How many `TB_WATCH_MODIFIED` one write makes** differs: one for each
  write on Linux, one or more on Windows, one for a burst on macOS.

### The watcher

Most programs do not want every event. An editor that saves a file writes it
several times, or writes another file and renames it over the first. A
`tb_watcher` waits until a path has been left alone for the **quiet period**
and then says once what became of it: `TB_WATCHER_CHANGED`, it is there, new
or with new contents; `TB_WATCHER_REMOVED`, it is gone; or
`TB_WATCHER_RESCAN`, changes were lost.

It is built from `tb_watch_open`, `tb_watch_next` and a clock, and from
nothing else, so a program that wants another policy writes it over the same
primitives. Its opinions are fields of `tb_watcher_options`:

| Opinion | Default | Replaced by |
| --- | --- | --- |
| A path is reported once it has been quiet for a time | 100 ms | `quiet_nanoseconds` |
| Time is the engine's monotonic clock | | `clock`, which is how the tests move time by hand |
| No more than so many paths wait at once; one more, and all are dropped for a rescan | 16,384 | `pending_limit` |
| A rename is the old path gone and the new path changed | | Use `tb_watch_next` |

`tb_settings_watch_file()` is built on it: see
[a file that is followed](settings.md#a-file-that-is-followed).

**How it is tested.** `tests/platform/watch_test.c` and
`tests/core/watcher_test.c` use a temporary directory and real files. A case
waits for the event it expects among whatever else comes, for up to twenty
seconds, and none asserts that a fixed wait has passed. The watcher's cases
give it a clock that the case moves, so no case waits for a quiet period.

## Unsupported platforms

Windows, Linux, and macOS are the supported platforms, and each implements
every interface above. Any other platform fails in two places.

**The build stops.** Configuring for another system ends with an error that
names it and says what to do:

```
Tenacious Badger does not support the platform 'Haiku'. It supports Windows,
Linux, and macOS.

To port it, add a platform adapter in src/platform/<name>/ that implements
every platform interface, and choose it in cmake/PlatformAdapter.cmake;
docs/platforms.md describes the interfaces.

To build before the adapter is finished, configure with
-DTB_USE_DEFAULT_PLATFORM_ADAPTER=ON. Every function of the default adapter
reports "not implemented" and ends the process.
```

**The default adapter reports "not implemented".** `src/platform/default/`
holds every function of every platform interface, in standard C, so it
compiles anywhere. Each one prints the interface, the function, the platform,
and the next step to the standard error stream, then ends the process with a
failure status:

```
platform.thread: tb_mutex_lock on Haiku: not implemented; add a platform adapter for Haiku under src/platform/
```

A port starts from it. The engine then builds for the new platform at once,
and runs until the first call that the port has not written yet, which says
which one it was. None of the functions pretends: a lock that did nothing
would let every thread in, and an atomic operation written in plain C would
work until two threads met in it.

`tb_platform_abort` is the exception. Standard C can end a process, and the
report of every other function depends on it, so the default adapter
implements it with `_Exit`.

| | With the default adapter |
| --- | --- |
| Selected by | `-DTB_USE_DEFAULT_PLATFORM_ADAPTER=ON`, on any system |
| `badger/api.h` | `TB_API` adds nothing; a port that builds a shared library supplies its own |
| `tb_mutex`, `tb_condition` | One pointer-sized word each, unused |

CTest probes the default adapter on every supported platform
(`tests/platform/default_probe.c`, `tests/ExpectPlatformDefault.cmake`). The
script reads the functions from the public headers and runs each in a child
process, so a function that is added to an interface without its default, or
without a probe, fails the test. A function the engine implements once for
every platform, as a result's name or `gamepad.h`'s buttons made from
values, needs nothing of an adapter and is left out: the script is given the
sources that define them (`src/core/gamepad.c`). `tests/ExpectPlatformSelection.cmake` checks
which adapter each system gets, and that any other system stops the build
with the message above. CI also builds the engine with the default adapter on
Linux.

## Future interfaces and capabilities

For each new platform interface, add in one change:

- its public contract, in a header under `include/badger/`;
- an implementation in all three adapters, `src/platform/win32/`,
  `src/platform/linux/`, and `src/platform/macos/`, with tests that run on
  each;
- each function in the default adapter, `src/platform/default/`, with a case
  in `tests/platform/default_probe.c`;
- a new header in `TB_PLATFORM_INTERFACE_HEADERS` in `tests/CMakeLists.txt`,
  which is the list the default adapter is checked against.

No interface is implemented on fewer than the three platforms. Planned
services include asynchronous files and system information. Each loads the system libraries it needs through
`badger/library.h`.
Native APIs and future RHI backends are catalogued in the binding vision.

A rendering backend or a vendor plugin is not a platform interface. One that
is not written yet reports "not implemented" when it is selected, in the same
form, on a platform that is otherwise supported. An optional hardware
capability or missing vendor redistributable must instead report itself
unavailable and allow the engine's documented fallback. Do not introduce vendor headers,
redistributables, SDKs, or platform packages without the author's approval.

## Builds

Use the cross-platform commands in [README.md](../README.md). Windows requires
MSVC's C compiler and the Windows SDK. Linux uses GCC or Clang, and macOS uses
AppleClang with its native SDK. Building on Linux or macOS requires no
Vulkan, Metal, Wayland, X11, or audio development packages. CI compiles the shared
library and executable, runs the core tests, and checks the selected adapter on
every platform in Debug and Release. Standalone sanitizer tests run separately.
